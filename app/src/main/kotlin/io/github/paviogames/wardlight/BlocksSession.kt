package io.github.paviogames.wardlight

import android.content.Context
import android.media.MediaMetadataRetriever
import io.github.paviogames.wardlight.ui.BuildBlock
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit
import java.io.RandomAccessFile
import java.nio.ByteOrder
import java.nio.MappedByteBuffer
import java.nio.channels.FileChannel

/**
 * Runs Wardlight (game/ in this repository), built natively into
 * libblocks.so ([NativeGame]), drawing into the game screen's surface.
 *
 * Touch input and the game's statistics go through a small shared file (the
 * layout is SharedIo in blocks.c). Input setters can be called from any
 * thread; [run] blocks until the game exits.
 */
class BlocksSession(context: Context) : AutoCloseable, VoiceMessages {
    private val cacheDir: File = context.cacheDir
    private val gameLanguage = AppLanguage.gameCode(context) // the game's own screens speak as the app does
    private val languageChoice = AppLanguage.chosen(context)
    private val mediaDir = File(context.filesDir, "blocks-media")
    private val media = BlocksMedia(context.assets, mediaDir)
    private val ioFile = File(cacheDir, "wardlight-io.bin")
    private val io: MappedByteBuffer

    private var yaw = 0f
    private var pitch = 0f
    private var breaks = 0
    private var places = 0
    private var deals = 0

    init {
        RandomAccessFile(ioFile, "rw").use { file ->
            file.setLength(0)
            file.setLength(IO_SIZE.toLong())
            io = file.channel.map(FileChannel.MapMode.READ_WRITE, 0, IO_SIZE.toLong())
        }
        io.order(ByteOrder.LITTLE_ENDIAN)
        io.putInt(OFF_VERSION, 1)
        io.putInt(OFF_VOLUME, 100)
        io.putInt(OFF_BAGS + 12, -1) // no chest open: zero would read as chest 0 while the world loads
        io.putInt(OFF_MAGIC, MAGIC)
    }

    /** Joystick: [x] strafes (right is positive), [y] walks (forward is positive), both -1..1. */
    fun setMove(x: Float, y: Float) = synchronized(io) {
        io.putFloat(OFF_MOVE_X, x.coerceIn(-1f, 1f))
        io.putFloat(OFF_MOVE_Y, y.coerceIn(-1f, 1f))
    }

    private var lookCalls = 0
    private var touchLagMax = 0L

    /**
     * Turns the camera by [dYaw] (right is positive) and [dPitch] (up is positive), in radians.
     * [eventTime]: when the touch that asked for it happened ([android.os.SystemClock.uptimeMillis]
     * time; 0 unknown), for the test record's delay.
     */
    fun look(dYaw: Float, dPitch: Float, eventTime: Long = 0L) = synchronized(io) {
        lookCalls++
        if (eventTime > 0) touchLagMax = maxOf(touchLagMax, android.os.SystemClock.uptimeMillis() - eventTime)
        yaw += dYaw
        // Only the game clamps (at ±1.5, from wherever the world opened looking):
        // a second limit here, fixed, disagreed with it after a world opened
        // looking down, and the camera stuck short of looking up. What goes
        // past the game's limit it takes back, so turning back answers at once.
        pitch += if (invertLook) -dPitch else dPitch
        io.putFloat(OFF_LOOK_YAW, yaw)
        io.putFloat(OFF_LOOK_PITCH, pitch)
    }

    /**
     * For the test record, since the last call: how many times [look] turned the camera, and the
     * longest a touch waited from happening until the app took it (ms).
     */
    fun takeLookCounts(): Pair<Int, Int> = synchronized(io) {
        Pair(lookCalls, touchLagMax.toInt()).also { lookCalls = 0; touchLagMax = 0 }
    }

    /** Turns the camera continuously, in radians per second (a controller stick). */
    fun setLookRate(yaw: Float, pitch: Float) = synchronized(io) {
        io.putFloat(OFF_LOOK_RATE_YAW, yaw)
        io.putFloat(OFF_LOOK_RATE_PITCH, if (invertLook) -pitch else pitch)
    }

    fun setJump(held: Boolean) = synchronized(io) { io.putInt(OFF_JUMP, if (held) 1 else 0) }

    /** Breaks the block under the crosshair. */
    fun breakBlock() = synchronized(io) { io.putInt(OFF_BREAKS, ++breaks) }

    private var repeater: ScheduledExecutorService? = null
    private var held: ScheduledFuture<*>? = null
    private var heldBlows = 0

    /**
     * Holding the break action (a finger resting on the screen, the mouse's
     * button, a trigger or a key): a blow every [HOLD_REPEAT_MS] after the
     * first wait, as on PC, so blocks that take several blows break by
     * holding. Releasing returns how many blows the hold gave (a tap that
     * gave none still breaks once, on release, for touch).
     */
    fun holdBreak(on: Boolean): Int = synchronized(this) {
        if (on) {
            if (held == null) {
                heldBlows = 0
                val exec = repeater ?: Executors.newSingleThreadScheduledExecutor().also { repeater = it }
                held = exec.scheduleWithFixedDelay({
                    breakBlock()
                    synchronized(this) { heldBlows++ }
                }, HOLD_FIRST_MS, HOLD_REPEAT_MS, TimeUnit.MILLISECONDS)
            }
            0
        } else {
            held?.cancel(false)
            held = null
            heldBlows
        }
    }

    /** Places a block next to the one under the crosshair. */
    fun placeBlock() = synchronized(io) { io.putInt(OFF_PLACES, ++places) }

    private var buildAsks = 0
    private var buildZoom = 0

    /** Holds (or lets go of) a button of the build mode's bar ([BuildView] ASK_*). */
    fun setBuildAsk(ask: Int, held: Boolean) = synchronized(io) {
        buildAsks = if (held) buildAsks or ask else buildAsks and ask.inv()
        io.put(OFF_BUILD_ASKS, buildAsks.toByte())
    }

    /** The build mode's tool ([BuildView] TOOL_*). */
    fun setBuildTool(tool: Int) = synchronized(io) { io.put(OFF_BUILD_TOOL, tool.toByte()) }

    /** A pinch in the build mode: [blocks] nearer (or, less than zero, farther), summed for the game. */
    fun buildZoom(blocks: Int) = synchronized(io) {
        buildZoom = (buildZoom + blocks).toShort().toInt()
        io.putShort(OFF_BUILD_ZOOM, buildZoom.toShort())
    }

    /**
     * A tap at [x], [y] on a screen [width] by [height] in the build mode: where the tool points (from the middle, in
     * 1/8192 of half the height, up positive: game/drafts.c), then a place press (put, pick a corner) or, to [erase],
     * a break press.
     */
    fun buildTap(x: Float, y: Float, width: Float, height: Float, erase: Boolean) = synchronized(io) {
        val half = (height / 2).coerceAtLeast(1f)
        io.putShort(OFF_BUILD_TOUCH_X, ((x - width / 2) / half * TOUCH_UNIT).coerceIn(-32767f, 32767f).toInt().toShort())
        io.putShort(OFF_BUILD_TOUCH_Y, ((height / 2 - y) / half * TOUCH_UNIT).coerceIn(-32767f, 32767f).toInt().toShort())
        if (erase) io.putInt(OFF_BREAKS, ++breaks) else io.putInt(OFF_PLACES, ++places)
    }

    private var crafts = 0
    private var portalAsks = 0

    /** Asks the host for a setting of the portal open on the screen ([PortalView] ASK_*, and a value). */
    fun portalAsk(what: Int, value: Int = 0) = synchronized(io) {
        portalAsks = portalAsks % 0xFFFF + 1
        io.putInt(OFF_LAB + 52, (portalAsks shl 16) or ((what and 0xFF) shl 8) or (value and 0xFF))
    }

    /** Asks the game to make [recipe] once; it does if the player carries the inputs and the tool, near the workstation. */
    fun craft(recipe: Recipe) = craft(Craftable.of(recipe))

    /** The same by palette places: the game's own recipes, or the mods' ([ModThings]). */
    fun craft(recipe: Craftable) = synchronized(io) {
        for (k in 0 until 2) {
            val input = recipe.inputs.getOrNull(k)
            io.put(OFF_CRAFT + k * 2, (input?.first ?: NONE).toByte())
            io.put(OFF_CRAFT + k * 2 + 1, (input?.second ?: 0).toByte())
        }
        io.put(OFF_CRAFT + 4, recipe.output.toByte())
        io.put(OFF_CRAFT + 5, recipe.count.toByte())
        io.put(OFF_CRAFT + 6, (if (recipe.machine) Recipe.MACHINE_STATION else recipe.station.takeIf { it >= 0 } ?: NONE).toByte())
        io.put(OFF_CRAFT + 7, (recipe.tool.takeIf { it >= 0 } ?: NONE).toByte())
        io.putInt(OFF_CRAFTS, ++crafts)
    }

    /**
     * Deals with the survivor who spoke last ([BlocksStats.talkIndex]): hands
     * over what they asked for ([trade] false) or makes their trade. The game
     * checks it can be done.
     */
    fun deal(survivor: Int, trade: Boolean) = synchronized(io) {
        io.putInt(OFF_DEAL_INDEX, survivor)
        io.putInt(OFF_DEAL_KIND, if (trade) 1 else 0)
        io.putInt(OFF_DEALS, ++deals)
    }

    /**
     * Asks the survivor who spoke last, one of the society's, to take up
     * [job] (1 food, 2 wood, 3 building, 4 watch, 5 cooking: society.c's
     * JOB_*); they may say no. The game answers through their next line.
     */
    fun askWork(survivor: Int, job: Int) = synchronized(io) {
        io.putInt(OFF_DEAL_INDEX, survivor)
        io.putInt(OFF_DEAL_KIND, DEAL_JOB + job)
        io.putInt(OFF_DEALS, ++deals)
    }

    private var voiceSays = 0

    /**
     * Says [intent] (a [VoiceIntents] number) aloud to [survivor] (the one
     * who spoke last, [BlocksStats.talkIndex]); they answer through their
     * next line (game/voice.c). Only the number goes to the game.
     */
    fun say(survivor: Int, intent: Int) = synchronized(io) {
        io.put(OFF_VOICE_INTENT, intent.toByte())
        io.putShort(OFF_VOICE_TO, survivor.toShort())
        voiceSays = (voiceSays + 1) and 0xff
        io.put(OFF_VOICE_SAYS, voiceSays.toByte())
    }

    private var volume = 100
    private var ducked = false

    /** While the player speaks ([on]), the game's own sound is low, so the microphone hears the player and not the game. */
    fun duck(on: Boolean) = synchronized(io) {
        ducked = on
        io.putInt(OFF_VOLUME, if (on) volume / DUCK else volume)
    }

    /** The count the next [say] goes out with: what [NativeGame.hear] tags its recording with. */
    fun nextVoiceTag(): Int = synchronized(io) { (voiceSays + 1) and 0xff }

    private var chestMoves = 0
    private var chestCloses = 0

    /** Moves [n] of the thing at palette index [thing] into the open chest, or out of it if [n] is negative. */
    fun chestMove(thing: Int, n: Int) = synchronized(io) {
        io.putInt(OFF_CHEST_MOVE_THING, thing)
        io.putInt(OFF_CHEST_MOVE_N, n)
        io.putInt(OFF_CHEST_MOVES, ++chestMoves)
    }

    /** Closes the chest screen. */
    fun chestClose() = synchronized(io) { io.putInt(OFF_CHEST_CLOSES, ++chestCloses) }

    private var voicePlays = 0
    private var voiceStops = 0

    /** Plays a phone's voice message (voice/[name].ogg) through the game's sound; returns the press it answers. */
    override fun playVoice(name: String): Int = synchronized(io) {
        val bytes = name.toByteArray(Charsets.US_ASCII).copyOf(VOICE_NAME_SIZE - 1)
        for (i in 0 until VOICE_NAME_SIZE) io.put(OFF_VOICE_NAME + i, if (i < bytes.size) bytes[i] else 0)
        io.putInt(OFF_VOICE_PLAYS, ++voicePlays)
        voicePlays
    }

    override fun stopVoice() {
        synchronized(io) { io.putInt(OFF_VOICE_STOPS, ++voiceStops) }
    }

    override fun voiceState(): VoiceMessages.State = synchronized(io) {
        VoiceMessages.State(io.getInt(OFF_VOICE_PLAYING), io.getInt(OFF_VOICE_POS_MS), io.getInt(OFF_VOICE_LENGTH_MS))
    }

    override fun hasVoice(name: String): Boolean = File(mediaDir, "voice/$name.ogg").isFile

    private val voiceLengths = HashMap<String, Float>()

    override fun voiceSeconds(name: String): Float = voiceLengths.getOrPut(name) {
        val file = File(mediaDir, "voice/$name.ogg")
        if (!file.isFile) return@getOrPut 0f
        runCatching {
            val retriever = MediaMetadataRetriever()
            try {
                retriever.setDataSource(file.absolutePath)
                (retriever.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DURATION)?.toFloatOrNull() ?: 0f) / 1000f
            } finally {
                retriever.release()
            }
        }.getOrDefault(0f)
    }

    /** Holds the world still (the pause menu); it is still drawn, at 30 fps. */
    fun setPaused(paused: Boolean) = synchronized(io) { io.putInt(OFF_PAUSED, if (paused) 1 else 0) }

    /** Applies the in-game settings the game itself handles; they take effect on the next frame. */
    fun applySettings(settings: BlocksSettings.Values) = synchronized(io) {
        io.putInt(OFF_VIEW, settings.viewDistance)
        volume = settings.volumePercent
        io.putInt(OFF_VOLUME, if (ducked) volume / DUCK else volume)
        val kinds = intArrayOf(settings.ambientPercent, settings.effectsPercent, settings.residentsPercent, settings.playersPercent)
        for (k in kinds.indices) io.put(OFF_SOUND_DOWN + k, (100 - kinds[k].coerceIn(0, 100)).toByte())
        PiperVolume.residents = volume / 100f * settings.residentsPercent / 100f
        PiperVolume.players = volume / 100f * settings.playersPercent / 100f
        io.putInt(OFF_BRIGHTNESS, settings.brightnessPercent)
        io.putInt(OFF_FPS_SETTING, if (settings.fpsLimit == 0) -1 else settings.fpsLimit)
        io.putInt(OFF_SCALE_MAX, settings.scalePercent)
        io.putInt(OFF_DROP_ON_BREAK, if (settings.dropOnBreak) 1 else 0)
        io.putInt(OFF_CRAFT_BAG_FIRST, if (settings.craftBagFirst) 1 else 0)
        io.putInt(OFF_TIPS_OFF, if (settings.tips) 0 else 1)
        io.putInt(OFF_AUTO_JUMP, if (settings.autoJump) 1 else 0)
        io.putInt(OFF_FOV, settings.fov)
        io.putInt(OFF_GRAPHICS, settings.graphicsQuality)
        io.putInt(OFF_MIST_MORE, settings.mistMore)
        io.putInt(OFF_LIGHT_GLOW, settings.lightGlow)
        io.putInt(OFF_AIR_SHARP, settings.airSharp)
        io.put(OFF_DRAW_OPTIONS, (if (settings.landEdges) 0 else DRAW_LAND_EDGES_OFF).toByte())
        invertLook = settings.invertLook
    }

    /**
     * The world's texture packs (game/texpacks.c), folder name to the name
     * its pack.txt gives, in the order the game counts them; empty when
     * playing together (everyone sees the game's own textures, for now).
     */
    @Volatile var texturePacks: List<Pair<String, String>> = emptyList()
        private set

    /**
     * The pack shown, by folder name ("" the game's own): each world keeps
     * its own, which the game writes in <save>.textures/.chosen and starts
     * with, so this only follows it.
     */
    @Volatile var texturePack = ""
        private set

    /** Shows another of the world's packs ("" the game's own textures); the game keeps it for the world. */
    fun chooseTexturePack(folder: String) = synchronized(io) {
        texturePack = folder
        io.put(OFF_TEXTURE_PACK, (texturePacks.indexOfFirst { it.first == folder } + 1).toByte())
    }

    /** The "invert up and down" setting, applied to every way of looking. */
    @Volatile private var invertLook = false

    /** The tips already shown: set before the game starts (or to show them again), then kept up by the game. */
    var tipsSeen: Int
        get() = synchronized(io) { io.getInt(OFF_TIPS_SEEN) }
        set(value) = synchronized(io) { io.putInt(OFF_TIPS_SEEN, value) }

    /** Chooses the block [placeBlock] places: an index into the game's building palette. */
    fun selectBlock(index: Int) = synchronized(io) { io.putInt(OFF_SELECTED, index) }

    /** The palette place chosen ([selectBlock]): the thing in the player's hand, for what the voice listens for. */
    fun selected(): Int = synchronized(io) { io.getInt(OFF_SELECTED) }

    /** The shape the saw cuts the aimed block into (the break action cuts while it is held): a [io.github.paviogames.wardlight.ui.CutShape] id. */
    fun setCutShape(shape: Int) = synchronized(io) { io.putInt(OFF_CUT_SHAPE, shape) }

    /**
     * Asks the game about the player's group ([BlocksGroup.ASK_INVITE] with a
     * seat, or accept, decline, leave): counted on from what is there, since
     * the game's own menu asks through the same counter.
     */
    /** Shows the texture pack [choice] (0: the game's own textures); the host may [lock] it for everyone. */
    fun packAsk(choice: Int, lock: Boolean = false) = synchronized(io) {
        io.putInt(OFF_PACK_ASK, BlocksPacks.ask(choice, lock))
        io.putInt(OFF_PACK_ASKS, io.getInt(OFF_PACK_ASKS) + 1)
    }

    fun groupAsk(what: Int, seat: Int = 0) = synchronized(io) {
        io.putInt(OFF_GROUP_ASK, BlocksGroup.ask(what, seat))
        io.putInt(OFF_GROUP_ASKS, io.getInt(OFF_GROUP_ASKS) + 1)
    }

    /** What the game reports while it runs. */
    val stats: BlocksStats
        get() = synchronized(io) {
            BlocksStats(
                ready = io.getInt(OFF_READY) != 0,
                frames = io.getInt(OFF_FRAMES),
                fps = io.getFloat(OFF_FPS),
                frameMillis = io.getFloat(OFF_FRAME_MS),
                worstFrameMillis = io.getFloat(OFF_WORST_FRAME_MS),
                triangles = io.getInt(OFF_TRIANGLES),
                chunks = io.getInt(OFF_CHUNKS),
                buildMillis = io.getFloat(OFF_BUILD_MS),
                width = io.getInt(OFF_WIDTH),
                height = io.getInt(OFF_HEIGHT),
                scalePercent = io.getInt(OFF_SCALE),
                creatures = io.getInt(OFF_CREATURES),
                saves = io.getInt(OFF_SAVES),
                clockMinutes = io.getInt(OFF_CLOCK),
                day = io.getInt(OFF_DAY),
                counts = List(COUNTS) { count(OFF_ALL_COUNTS, OFF_ALL_COUNTS_MORE, it) },
                finished = io.getInt(OFF_FINISHED) != 0,
                healthTenths = io.getInt(OFF_HEALTH),
                deaths = io.getInt(OFF_DEATHS),
                hurts = io.getInt(OFF_HURTS),
                nightNear = io.getInt(OFF_NIGHT_NEAR),
                beacons = io.getInt(OFF_BEACONS),
                beaconsLit = io.getInt(OFF_BEACONS + 4),
                beaconAngle = io.getInt(OFF_BEACONS + 8),
                beaconDistance = io.getInt(OFF_BEACONS + 12),
                goalDone = io.getInt(OFF_BEACONS + 16) != 0,
                playSeconds = io.getInt(OFF_BEACONS + 20),
                doneSeconds = io.getInt(OFF_BEACONS + 24),
                mistPercent = io.getInt(OFF_BEACONS + 28),
                aimingBeacon = io.getInt(OFF_BEACONS + 32) != 0,
                storyFlags = io.getInt(OFF_STORY),
                grabPercent = io.getInt(OFF_STORY + 4),
                notesOpened = io.getInt(OFF_STORY + 8),
                noteId = io.getInt(OFF_STORY + 12),
                notesFound = io.getInt(OFF_STORY + 16),
                takes = io.getInt(OFF_STORY + 20),
                foodTenths = io.getInt(OFF_SURVIVAL),
                warmthTenths = io.getInt(OFF_SURVIVAL + 4),
                survivalFlags = io.getInt(OFF_SURVIVAL + 8),
                digPercent = io.getInt(OFF_SURVIVAL + 12),
                picks = io.getInt(OFF_SURVIVAL + 16),
                picked = io.getInt(OFF_SURVIVAL + 20),
                needs = io.getInt(OFF_SURVIVAL + 24),
                needed = io.getInt(OFF_SURVIVAL + 28),
                eats = io.getInt(OFF_SURVIVAL + 32),
                talks = io.getInt(OFF_TALK),
                talkWho = io.getInt(OFF_TALK + 4),
                talkKind = io.getInt(OFF_TALK + 8),
                talkVariant = io.getInt(OFF_TALK + 12),
                talkName = io.getInt(OFF_TALK + 16),
                talkTrade = io.getInt(OFF_TALK + 20),
                talkTemper = io.getInt(OFF_TALK + 24),
                talkBelief = io.getInt(OFF_TALK + 28),
                talkIndex = io.getInt(OFF_TALK + 32),
                talkRequest = List(2) { io.getInt(OFF_TALK + 36 + it * 4) },
                talkOffer = List(3) { io.getInt(OFF_TALK + 44 + it * 4) },
                voiceWord = io.get(OFF_VOICE_WORD).toInt() and 0xff,
                bags = io.getInt(OFF_BAGS),
                bagKinds = io.getInt(OFF_BAGS + 4),
                bagFull = io.getInt(OFF_BAGS + 8),
                chestOpen = io.getInt(OFF_BAGS + 12),
                chestEvents = io.getInt(OFF_BAGS + 16),
                chestSaid = io.getInt(OFF_BAGS + 20),
                chestKinds = io.getInt(OFF_BAGS + 24),
                baseCounts = List(COUNTS) { count(OFF_BASE_COUNTS, OFF_BASE_COUNTS_MORE, it) },
                chestCounts = List(COUNTS) { count(OFF_CHEST_COUNTS, OFF_CHEST_COUNTS_MORE, it) },
                tip = io.getInt(OFF_TIP),
                bagShown = io.getInt(OFF_BAG_SHOWN) != 0,
                bagAngle = io.getInt(OFF_BAG_SHOWN + 4),
                bagDistance = io.getInt(OFF_BAG_SHOWN + 8),
                memoryMb = io.getInt(OFF_MEMORY),
                memoryLimitMb = io.getInt(OFF_MEMORY + 4),
                memoryCut = io.getInt(OFF_MEMORY + 8),
                memoryView = io.getInt(OFF_MEMORY + 12),
                portalWaits = io.getInt(OFF_PORTAL_WAITS),
                groupNames = io.getInt(OFF_GROUP_NAMES),
                packsTold = io.getInt(OFF_PACKS_TOLD),
                hostUpdate = io.getInt(OFF_HOST_UPDATE),
                ownUpdate = io.getInt(OFF_HOST_UPDATE + 4),
                labFlags = io.getInt(OFF_LAB),
                labGenerators = io.getInt(OFF_LAB + 4),
                labSlams = io.getInt(OFF_LAB + 8),
                labPowers = io.getInt(OFF_LAB + 12),
                labCaught = io.getInt(OFF_LAB + 16),
                labDones = io.getInt(OFF_LAB + 20),
                labApart = io.getInt(OFF_LAB + 24),
                labNoise = io.getInt(OFF_LAB + 28),
                notesRead = io.getInt(OFF_LAB + 32),
                stationOpens = io.getInt(OFF_LAB + 36),
                stationPlace = io.getInt(OFF_LAB + 40),
                stationAim = io.getInt(OFF_LAB + 44),
                langChosen = io.getInt(OFF_LAB + 48),
                portalOpens = io.getInt(OFF_LAB + 56),
                netRole = io.getInt(OFF_NET),
                netPlayers = io.getInt(OFF_NET + 4),
                netPingMillis = io.getInt(OFF_NET + 8),
                netKbIn = io.getInt(OFF_NET + 12),
                netKbOut = io.getInt(OFF_NET + 16),
                netQueueKb = io.getInt(OFF_NET + 20),
                netStates = io.getInt(OFF_NET + 24),
                netLagCm = io.getInt(OFF_NET + 28),
                drawCalls = io.getInt(OFF_DRAW_CALLS),
                floorsDrawn = io.getShort(OFF_DRAW_CALLS + 4).toInt(),
                recRules = io.getShort(OFF_REC).toInt(),
                recMesh = io.getShort(OFF_REC + 2).toInt(),
                recDraw = io.getShort(OFF_REC + 4).toInt(),
                recWorstRules = io.getShort(OFF_REC + 6).toInt(),
                recWorstMesh = io.getShort(OFF_REC + 8).toInt(),
                recWorstDraw = io.getShort(OFF_REC + 10).toInt(),
                recYaw = io.getShort(OFF_REC + 12).toInt(),
                recPitch = io.getShort(OFF_REC + 14).toInt(),
                recLookMoves = io.getShort(OFF_REC + 16).toInt(),
                recCamSlips = io.getShort(OFF_REC + 18).toInt(),
                recScreen = io.get(OFF_REC + 20).toInt() and 0xFF,
            )
        }

    /**
     * Runs the game at [width] x [height] until [stop] is called, drawing
     * into the surface given to [NativeGame.setSurface]. Blocking: call it
     * from a background thread. The game's output goes to a file, then to
     * [log] and the report.
     */
    fun run(
        width: Int,
        height: Int,
        fpsLimit: Int,
        options: BlocksOptions = BlocksOptions(),
        log: RunLog? = null,
    ): BlocksReport {
        val together = "WARDLIGHT_JOIN" in options.extraEnv || "WARDLIGHT_HOST" in options.extraEnv
        texturePacks = options.world?.takeIf { !together }?.let { world ->
            val packs = BlocksMods(world, BlocksMods.TEXTURES_SUFFIX)
            packs.list().map { it to packs.packName(it) }
        }.orEmpty()
        texturePack = options.world?.takeIf { !together }?.let { world ->
            runCatching { File(world.saveFile.path + BlocksMods.TEXTURES_SUFFIX, ".chosen").readText().trim() }.getOrNull()
        }?.takeIf { chosen -> texturePacks.any { it.first == chosen } }.orEmpty()
        val env = buildMap {
            put("WARDLIGHT_INPUT_PATH", ioFile.absolutePath)
            put("WARDLIGHT_LANG", gameLanguage)
            // The game's own screens offer the same choice, and the phone's language for "System".
            put("WARDLIGHT_LANG_CHOICE", languageChoice)
            put("WARDLIGHT_SYSTEM_LANG", AppLanguage.systemGameCode())
            media.prepare()?.let { put("WARDLIGHT_MEDIA", it.absolutePath) }
            if (options.dynamicResolution) put("WARDLIGHT_DYNAMIC", "1")
            if (options.heavy) put("WARDLIGHT_HEAVY", "1")
            if (options.creative) put("WARDLIGHT_CREATIVE", "1")
            if (options.peaceful) put("WARDLIGHT_PEACEFUL", "1")
            put("WARDLIGHT_COLD", options.cold)
            if (options.fireSpreads) put("WARDLIGHT_FIRE", "spreads")
            if (options.furnacesBurn) put("WARDLIGHT_FURNACES", "burn")
            if (options.society.isNotBlank()) put("WARDLIGHT_SOCIETY", options.society)
            when (options.dayMode) {
                DayMode.CYCLE -> {}
                DayMode.FAST -> put("WARDLIGHT_DAY_SECONDS", DayMode.FAST_DAY_SECONDS.toString())
                DayMode.ALWAYS_DAY -> put("WARDLIGHT_TIME_LOCK", "0.5")
                DayMode.ALWAYS_NIGHT -> put("WARDLIGHT_TIME_LOCK", "0.0")
            }
            options.world?.let { world ->
                put("WARDLIGHT_SAVE", world.saveFile.absolutePath)
                put("WARDLIGHT_CHUNKS", world.chunks.toString())
                put("WARDLIGHT_SEED", world.seed.toString())
            }
            if (options.creatures > 0) put("WARDLIGHT_CREATURES", options.creatures.toString())
            putAll(options.extraEnv)
        }
        val output = File(cacheDir, "wardlight-game.log")
        val started = System.nanoTime()
        val code = NativeGame.run(
            arrayOf(width.toString(), height.toString(), fpsLimit.toString()),
            env.map { (name, value) -> "$name=$value" }.toTypedArray(),
            output.absolutePath,
        )
        val seconds = (System.nanoTime() - started) / 1e9
        val text = runCatching { output.readText() }.getOrDefault("")
        log?.section("game")
        text.lineSequence().forEach { log?.line(it) }
        return BlocksReport(
            ended = code == 0 && (stats.finished || text.contains("blocks: ok")),
            stats = stats,
            renderer = Regex("""blocks: GL_RENDERER (.*)""").find(text)?.groupValues?.get(1),
            exitCode = code,
            seconds = seconds,
            audioInfo = Regex("""blocks: audio (\d+ Hz.*)""").find(text)?.groupValues?.get(1) ?: "no audio",
            options = options,
            output = text,
        )
    }

    /** Asks the game to exit: it saves and ends on its next frame. */
    fun stop() {
        synchronized(io) { io.putInt(OFF_QUIT, 1) }
        if (NativeGame.isAvailable) NativeGame.stop()
    }

    override fun close() {
        stop()
        ioFile.delete()
    }

    // A count in palette order: places 0 to 47 at [first], the rest at [more] (SharedIo's IO_COUNT).
    private fun count(first: Int, more: Int, place: Int): Int =
        io.getShort(if (place < COUNTS_FIRST) first + place * 2 else more + (place - COUNTS_FIRST) * 2).toInt()

    private companion object {

        // Must match SharedIo in game/blocks.c.
        const val IO_SIZE = 1152
        const val MAGIC = 0x49425048
        const val OFF_MAGIC = 0
        const val OFF_VERSION = 4
        const val OFF_MOVE_X = 8
        const val OFF_MOVE_Y = 12
        const val OFF_LOOK_YAW = 16
        const val OFF_LOOK_PITCH = 20
        const val OFF_JUMP = 24
        const val OFF_BREAKS = 28
        const val OFF_PLACES = 32
        const val OFF_QUIT = 36
        const val OFF_LOOK_RATE_YAW = 40
        const val OFF_LOOK_RATE_PITCH = 44
        const val OFF_SELECTED = 48
        const val OFF_CRAFTS = 52
        const val OFF_CRAFT = 56
        const val NONE = 255
        const val OFF_READY = 64
        const val OFF_FRAMES = 68
        const val OFF_FPS = 72
        const val OFF_FRAME_MS = 76
        const val OFF_TRIANGLES = 80
        const val OFF_CHUNKS = 84
        const val OFF_BUILD_MS = 88
        const val OFF_WIDTH = 92
        const val OFF_HEIGHT = 96
        const val OFF_SCALE = 100
        const val OFF_CREATURES = 104
        const val OFF_SAVES = 108
        const val OFF_CLOCK = 112
        const val OFF_DAY = 116
        const val OFF_FINISHED = 120
        const val OFF_ALL_COUNTS = 256
        /** The palette's places the counts are read for: the game's own and, past them, the mods' (MAX_PALETTE). */
        const val COUNTS = 64
        const val OFF_HEALTH = 160
        const val OFF_DEATHS = 164
        const val OFF_HURTS = 168
        const val OFF_NIGHT_NEAR = 172
        const val OFF_PAUSED = 176
        const val OFF_VIEW = 180
        const val OFF_VOLUME = 184
        const val OFF_SOUND_DOWN = 1146 // four bytes: how far ambient, effects, residents and players are turned down
        const val OFF_FPS_SETTING = 188
        const val OFF_SCALE_MAX = 192
        const val OFF_BEACONS = 196
        const val OFF_STORY = 232
        const val OFF_SURVIVAL = 352
        const val OFF_BRIGHTNESS = 388
        /** Holding break: the first repeated blow after this, then one every [HOLD_REPEAT_MS] (as on PC). */
        const val HOLD_FIRST_MS = 300L
        const val HOLD_REPEAT_MS = 250L
        const val OFF_TALK = 392
        const val OFF_DEALS = 448
        const val OFF_DEAL_INDEX = 452
        const val OFF_DEAL_KIND = 456

        /** A deal's kind from here on asks for some work: DEAL_JOB + the job (survivors.c, DEAL_JOB). */
        const val DEAL_JOB = 2
        const val OFF_BAGS = 460
        const val OFF_VOICE_PLAYS = 696
        const val OFF_VOICE_NAME = 700
        const val VOICE_NAME_SIZE = 32
        const val OFF_VOICE_STOPS = 732
        const val OFF_VOICE_PLAYING = 736
        const val OFF_VOICE_POS_MS = 740
        const val OFF_VOICE_LENGTH_MS = 744
        const val OFF_DROP_ON_BREAK = 748
        const val OFF_CRAFT_BAG_FIRST = 752
        const val OFF_TIPS_OFF = 756
        const val OFF_TIPS_SEEN = 760
        const val OFF_TIP = 768
        const val OFF_AUTO_JUMP = 772
        const val OFF_FOV = 776
        const val OFF_BAG_SHOWN = 780
        const val OFF_PORTAL_WAITS = 792 // 792 to 851: playing together
        const val OFF_GROUP_ASKS = 796 // the group panel (and the game's own menu) asks about groups here
        const val OFF_GROUP_ASK = 800
        // 804 move_seq and 808 move_acked: the game's own, for showing the player moving at once when joined
        // 812 host_word: a joined game's word on its host (the game's own screens say it)
        // 816 (the first 8 seats' group flags) and 836 (who stays, by bit) are the game's for its own screens; the panel reads all seats with NativeGame.groupView
        const val OFF_GROUP_NAMES = 824 // goes up when the group panel changed: read it anew with NativeGame.groupView
        const val OFF_HOST_UPDATE = 828 // a host that refused this game for another version: its update, then this game's
        const val OFF_PACK_ASKS = 840 // the texture pack chosen: incremented to ask for what OFF_PACK_ASK says (BlocksPacks.ask)
        const val OFF_PACK_ASK = 844
        const val OFF_PACKS_TOLD = 848 // goes up when the texture packs to choose from changed: read them with NativeGame.packsView
        const val OFF_MEMORY = 852 // 852 to 911: memory (the game's count, the ceiling, the cut, the view it allows), then the saw
        const val OFF_CUT_ASKS = 868 // the saw: incremented to cut the aimed block into the shape at OFF_CUT_SHAPE
        const val OFF_CUT_SHAPE = 872
        const val OFF_GRAPHICS = 880 // the graphics quality (BlocksSettings.GRAPHICS_*), each end's own
        const val OFF_MIST_MORE = 884 // "Avançado": the mist thicker than the rules' (0-2), each end's own
        const val OFF_LIGHT_GLOW = 888 // "Avançado": the finest graphics' glow, percent
        const val OFF_AIR_SHARP = 892 // "Avançado": the finest graphics' air sharper (0, 1)
        const val OFF_NET = 972 // 972 to 1003: the integrating session's (how playing together goes)
        const val OFF_DRAW_CALLS = 1004 // 1004 to 1011: the Arte session's (draw calls, then floors drawn as a short)
        const val OFF_TEXTURE_PACK = 1010 // a byte: the texture pack shown playing alone (0 the game's own)
        const val OFF_DRAW_OPTIONS = 1011 // a byte: drawing choices of the settings (DRAW_* in game/shared_io.h)
        const val DRAW_LAND_EDGES_OFF = 1
        const val OFF_BUILD_ASKS = 1012 // 1012 to 1019, session C's: the build mode (game/build.c, drafts.c): the bar's held buttons
        const val OFF_BUILD_TOOL = 1013 // a byte: the tool
        const val OFF_BUILD_ZOOM = 1014 // a short: the pinch, summed
        const val OFF_BUILD_TOUCH_X = 1016 // shorts: where a tap was, from the middle, TOUCH_UNIT a half height
        const val OFF_BUILD_TOUCH_Y = 1018
        const val TOUCH_UNIT = 8192f
        const val OFF_WORST_FRAME_MS = 1020 // 1020 to 1023: the integrating session's
        // 1024 to 1151, the integrating session's: palette places 48 to 63 of the three counts.
        const val OFF_ALL_COUNTS_MORE = 1024
        const val OFF_BASE_COUNTS_MORE = 1056
        const val OFF_CHEST_COUNTS_MORE = 1088
        const val COUNTS_FIRST = 48
        // 1120 to 1140, the integrating session's: the test record's split of a frame, the camera and the screen.
        const val OFF_REC = 1120
        // 1141 to 1145, the Voz session's: what the player said aloud to a survivor (game/voice.c).
        const val DUCK = 8 // the game's sound while the player speaks: an eighth of the setting
        const val OFF_VOICE_INTENT = 1141 // a byte: VoiceIntents
        const val OFF_VOICE_TO = 1142 // a short: the survivor spoken to
        const val OFF_VOICE_SAYS = 1144 // a byte: counted up each time
        const val OFF_VOICE_WORD = 1145 // a byte, the game's: the thing a word learned or known means (palette index + 1)

        /** The laboratory (lab.c): bytes 912 to 971 of the shared block. */
        const val OFF_LAB = 912
        const val OFF_CHEST_MOVES = 488
        const val OFF_CHEST_MOVE_THING = 492
        const val OFF_CHEST_MOVE_N = 496
        const val OFF_CHEST_CLOSES = 500
        const val OFF_BASE_COUNTS = 504
        const val OFF_CHEST_COUNTS = 600

    }
}

data class BlocksStats(
    /** True once the world is built and the first frame was shown. */
    val ready: Boolean = false,
    val frames: Int = 0,
    /** Frames per second over the last second. */
    val fps: Float = 0f,
    /** Time the game spent on one frame (CPU and GPU), over the last second. */
    val frameMillis: Float = 0f,
    /** The longest time between two frames shown over the last second: a hitch shows here. */
    val worstFrameMillis: Float = 0f,
    val triangles: Int = 0,
    val chunks: Int = 0,
    /** Time to generate and mesh the world. */
    val buildMillis: Float = 0f,
    val width: Int = 0,
    val height: Int = 0,
    /** Share of the width and height the 3D scene is drawn at (dynamic resolution). */
    val scalePercent: Int = 100,
    /** Creatures drawn in the last frame. */
    val creatures: Int = 0,
    /** Times the game wrote the world to its save file. */
    val saves: Int = 0,
    /** Time of day in the game, in minutes after midnight. */
    val clockMinutes: Int = 0,
    /** Days passed in the world, from 1 (0 until the game reports it). */
    val day: Int = 0,
    /** Blocks and items the player carries, by index into the palette ([BuildBlock]). */
    val counts: List<Int> = emptyList(),
    /** The game saved and exited normally. */
    val finished: Boolean = false,
    /** The player's health in tenths of a point: 0 to [MAX_HEALTH_TENTHS]. */
    val healthTenths: Int = MAX_HEALTH_TENTHS,
    /** Times the player fainted and woke up at the start. */
    val deaths: Int = 0,
    /** Times the player was hurt (it goes up by one each time). */
    val hurts: Int = 0,
    /** Night creatures within 24 blocks. */
    val nightNear: Int = 0,
    /** Beacons in the world (the goal) and how many are lit. */
    val beacons: Int = 0,
    val beaconsLit: Int = 0,
    /** Degrees from where the player looks to the nearest unlit beacon, right positive. */
    val beaconAngle: Int = 0,
    /** Blocks to the nearest unlit beacon. */
    val beaconDistance: Int = 0,
    /** Every beacon is lit. */
    val goalDone: Boolean = false,
    /** Time played in this world, and when the last beacon was lit. */
    val playSeconds: Int = 0,
    val doneSeconds: Int = 0,
    /** How thick the mist is where the player stands. */
    val mistPercent: Int = 0,
    /** The crosshair is on an unlit beacon. */
    val aimingBeacon: Boolean = false,
    /** The story's state: [GRABBED], [SHELTERED], [AIMING_NOTE] and [AWAY] bits. */
    val storyFlags: Int = 0,
    /** While grabbed: how far the player has got free, 0 to 100. */
    val grabPercent: Int = 0,
    /** Goes up each time the player opens a note; [noteId] is the one opened last. */
    val notesOpened: Int = 0,
    val noteId: Int = 0,
    /** One bit per note found (see StoryNotes). */
    val notesFound: Int = 0,
    /** Times the player was dragged away by a night creature. */
    val takes: Int = 0,
    /** How full the player is, in tenths: 0 to [MAX_FOOD_TENTHS]. */
    val foodTenths: Int = MAX_FOOD_TENTHS,
    /** How warm the player is, in tenths: 0 to [MAX_WARMTH_TENTHS]. */
    val warmthTenths: Int = MAX_WARMTH_TENTHS,
    /** Survival: the [NEAR_KILN], [NEAR_STOVE], [NEAR_CAMPFIRE], [COLD] and [WARMING] bits. */
    val survivalFlags: Int = 0,
    /** How far the aimed block is from breaking, 0 to 100 (0: not started). */
    val digPercent: Int = 0,
    /** Goes up each time something is picked up or hunted; [picked] is the last ([BuildBlock] index). */
    val picks: Int = 0,
    val picked: Int = 0,
    /** Goes up each time something needs a tool the player lacks; [needed] is that tool ([BuildBlock] index). */
    val needs: Int = 0,
    val needed: Int = 0,
    /** Goes up each time the player eats. */
    val eats: Int = 0,
    /** Goes up each time the player talks to a survivor; the rest says who and about what ([SurvivorLines]). */
    val talks: Int = 0,
    val talkWho: Int = 0,
    val talkKind: Int = 0,
    val talkVariant: Int = 0,
    val talkName: Int = 0,
    val talkTrade: Int = 0,
    val talkTemper: Int = 0,
    val talkBelief: Int = 0,
    /** Which survivor spoke, for [BlocksSession.deal]. */
    val talkIndex: Int = -1,
    /** What they ask for and what they trade (two wants, then what they give), as [SurvivorLines.Thing] codes. */
    val talkRequest: List<Int> = emptyList(),
    val talkOffer: List<Int> = emptyList(),
    /** The thing a word a survivor learned or knew by ear means ([talkKind] "learn" or "known"): palette index + 1, 0 none. */
    val voiceWord: Int = 0,
    /** Goes up each time the player takes back the bag left on fainting. */
    val bags: Int = 0,
    /** Different things in the bag (it takes [BlocksSession.BAG_KINDS]); goes up when something did not fit. */
    val bagKinds: Int = 0,
    val bagFull: Int = 0,
    /** Counts the times the portal stayed shut because someone of the group was far. */
    val portalWaits: Int = 0,
    /** The group panel: a count that goes up when it changed (read it with NativeGame.groupView). */
    val groupNames: Int = 0,
    /** The texture packs to choose from: a count that goes up when they changed (read them with NativeGame.packsView). */
    val packsTold: Int = 0,
    /** A host refused this game for another version: its update and this game's (0: it did not say). */
    val hostUpdate: Int = 0,
    val ownUpdate: Int = 0,
    /** The chest whose screen is up (-1: none), what it holds by palette index, and how many kinds. */
    val chestOpen: Int = -1,
    val chestCounts: List<Int> = emptyList(),
    /** The first-time tip on screen: its index in R.array.blocks_tips + 1, or 0. */
    val tip: Int = 0,
    /** The bag left on fainting lies in this world: how far and which way (degrees, right positive). */
    val bagShown: Boolean = false,
    val bagAngle: Int = 0,
    val bagDistance: Int = 0,
    /** What the game takes in memory, as it counts it, and the ceiling it keeps under (0: none). */
    val memoryMb: Int = 0,
    val memoryLimitMb: Int = 0,
    /** How much it is letting go of to keep under the ceiling: 0 (nothing) to 4. */
    val memoryCut: Int = 0,
    /** How far the screen may show because of that, in blocks (0: as the settings say). */
    val memoryView: Int = 0,
    val chestKinds: Int = 0,
    /** Goes up when something about a chest should be said: [chestSaid] 1 not empty, 2 full, 3 too many chests. */
    val chestEvents: Int = 0,
    val chestSaid: Int = 0,
    /** By palette index: the bag and the base's chests together, what recipes and building can use. */
    val baseCounts: List<Int> = emptyList(),
    /** The laboratory: the [IN_LAB], [LAB_DONE] and [AIMING_GENERATOR] bits, and how many of its 3 generators run. */
    val labFlags: Int = 0,
    val labGenerators: Int = 0,
    /**
     * Each goes up by one when it happens: the door slammed behind the player, a generator started, the
     * Porteiro caught them, the laboratory was completed, the stairs stayed shut because the group was apart.
     */
    val labSlams: Int = 0,
    val labPowers: Int = 0,
    val labCaught: Int = 0,
    val labDones: Int = 0,
    val labApart: Int = 0,
    /** How loud the player is to the Porteiro, 0 to 100. */
    val labNoise: Int = 0,
    /** The notes this player has read, bit n for note n: the recipes they know. */
    val notesRead: Int = 0,
    /** Counted up when the player opens a workstation's recipes by using it, and which: a STATION_PLACE_* (the bag has only what is made by hand). */
    val stationOpens: Int = 0,
    val stationPlace: Int = 0,
    /** The workstation under the crosshair, as a station place + 1 (0: none): place opens its recipes. */
    val stationAim: Int = 0,
    /** The language chosen on the game's own screens: 1 the system's, 2 Portuguese, 3 English (0: none chosen there). */
    val langChosen: Int = 0,
    /** What happened at a portal last: (count & 0xFFF) << 20 | said << 16 | (portal + 1); said a [PortalView] SAID_*. */
    val portalOpens: Int = 0,
    /** Playing together: 0 alone, 1 hosting, 2 joined. */
    val netRole: Int = 0,
    val netPlayers: Int = 0,
    /** There and back to the host (joined) or the slowest player's (hosting), in ms; -1 not measured yet. */
    val netPingMillis: Int = -1,
    val netKbIn: Int = 0,
    val netKbOut: Int = 0,
    val netQueueKb: Int = 0,
    /** States received (joined) or sent to each player (hosting) over the last second. */
    val netStates: Int = 0,
    /** Joined: how far the player shown was from the host's, at most, over the last second (cm). */
    val netLagCm: Int = 0,
    /** Draw calls in the last frame. */
    val drawCalls: Int = 0,
    /** Floors of chunks drawn in the last frame (8 blocks high each). */
    val floorsDrawn: Int = 0,
    /** For the test record, over the last second (SharedIo rec_*): a frame's rules, meshing and drawing on
     *  average and in the worst frame, in tenths of a millisecond. */
    val recRules: Int = 0,
    val recMesh: Int = 0,
    val recDraw: Int = 0,
    val recWorstRules: Int = 0,
    val recWorstMesh: Int = 0,
    val recWorstDraw: Int = 0,
    /** Where the camera looks (degrees), frames the look input moved, frames the camera did not follow it. */
    val recYaw: Int = 0,
    val recPitch: Int = 0,
    val recLookMoves: Int = 0,
    val recCamSlips: Int = 0,
    /** The game's screen open (its SCR_* number), 100 when paused (a screen of the app, a note), 0 none. */
    val recScreen: Int = 0,
) {
    val inLab: Boolean get() = labFlags and IN_LAB != 0
    val labDone: Boolean get() = labFlags and LAB_DONE != 0
    val aimingGenerator: Boolean get() = labFlags and AIMING_GENERATOR != 0
    val aimingBenchOff: Boolean get() = labFlags and AIMING_BENCH_OFF != 0
    val aimingBenchOn: Boolean get() = labFlags and AIMING_BENCH_ON != 0
    /** The bag waits on the other side, where the player was caught (game/survival.c). */
    val bagAway: Boolean get() = labFlags and BAG_AWAY != 0

    /** In the build mode (game/build.c), and its zone just gone, the mode closed by itself. */
    val building: Boolean get() = labFlags and IN_BUILD != 0
    val buildClosed: Boolean get() = labFlags and BUILD_CLOSED != 0
    val grabbed: Boolean get() = storyFlags and GRABBED != 0
    val sheltered: Boolean get() = storyFlags and SHELTERED != 0
    val aimingNote: Boolean get() = storyFlags and AIMING_NOTE != 0
    val away: Boolean get() = storyFlags and AWAY != 0
    val aimingPickup: Boolean get() = storyFlags and AIMING_PICKUP != 0

    /** The crosshair is on a survivor: the break action talks. */
    val aimingSurvivor: Boolean get() = storyFlags and AIMING_SURVIVOR != 0

    /** Someone in this world saw a Coletor stumble: the hidden achievement (game/creatures.c). */
    val stumbled: Boolean get() = storyFlags and STUMBLED != 0
    val cold: Boolean get() = survivalFlags and COLD != 0
    val warming: Boolean get() = survivalFlags and WARMING != 0

    companion object {
        const val MAX_HEALTH_TENTHS = 100

        // Must match STORY_* in blocks.c.
        const val GRABBED = 1
        const val SHELTERED = 2
        const val AIMING_NOTE = 4
        const val AWAY = 8
        const val AIMING_PICKUP = 16
        const val AIMING_SURVIVOR = 32
        const val STUMBLED = 64

        // Must match LAB_* in shared_io.h.
        const val IN_LAB = 1
        const val LAB_DONE = 2
        const val AIMING_GENERATOR = 4
        const val AIMING_BENCH_OFF = 8
        const val AIMING_BENCH_ON = 16
        const val BAG_AWAY = 32
        const val IN_BUILD = 64 // LAB_BUILD in game/shared_io.h
        const val BUILD_CLOSED = 128 // LAB_BUILD_CLOSED
        const val STATION_PLACE_HAND = 0
        const val STATION_PLACE_CAMPFIRE = 1
        const val STATION_PLACE_KILN = 2
        const val STATION_PLACE_STOVE = 3
        const val STATION_PLACE_MACHINE = 4
        const val STATION_PLACE_WORKBENCH = 5

        /** The bag's limit and a chest's, in different things (inventory.c, storage.c). */
        const val BAG_KINDS = 24
        const val CHEST_KINDS = 40

        const val MAX_FOOD_TENTHS = 100
        const val MAX_WARMTH_TENTHS = 100

        // Must match SURVIVAL_* in blocks.c.
        const val NEAR_KILN = 1
        const val NEAR_STOVE = 2
        const val NEAR_CAMPFIRE = 4
        const val NEAR_WORKBENCH = 64
        const val COLD = 8
        const val WARMING = 16
    }
}

/** What the game does beyond the defaults. */
data class BlocksOptions(
    /** Lower the 3D resolution while the GPU cannot keep up with the FPS limit. */
    val dynamicResolution: Boolean = false,
    /** A world four times larger, a longer view and 300 wandering creatures. */
    val heavy: Boolean = false,
    /** A saved world to load and save; without one, a fresh world nobody keeps. */
    val world: BlocksWorld? = null,
    /** How time passes: the normal day, a fast one, or held at noon or midnight (for testing). */
    val dayMode: DayMode = DayMode.CYCLE,
    /** No night creatures (they never attack); falls still hurt. */
    val peaceful: Boolean = false,
    /** How the cold goes (BlocksWorlds.COLDS); the simple one when there is no world. */
    val cold: String = BlocksWorlds.COLD_SIMPLE,
    /** Fire spreads through what burns. */
    val fireSpreads: Boolean = false,
    /** Kilns and stoves burn what they are fed (WARDLIGHT_FURNACES). */
    val furnacesBurn: Boolean = false,
    /** The society's choices, taken by the game only when the world is new (BlocksWorlds.cleanSociety). */
    val society: String = "",
    /** Unlimited blocks, nothing collected (quick games, and worlds made creative). */
    val creative: Boolean = true,
    /** Wandering creatures outside heavy mode (heavy mode always has 300). */
    val creatures: Int = 0,
    /** More environment for the game (the profile, the game's own screens). */
    val extraEnv: Map<String, String> = emptyMap(),
)

/**
 * These stats without what changes every frame and only the stats setting
 * shows (frames, times, memory, the network, the test record's split): what
 * the screens over the game draw from. Equal from one look to the next while
 * nothing a screen shows changed (paused, standing still), so the screens are
 * not drawn again four times a second for nothing.
 */
fun BlocksStats.withoutMeters(): BlocksStats = copy(
    frames = 0, fps = 0f, frameMillis = 0f, worstFrameMillis = 0f, triangles = 0, chunks = 0, buildMillis = 0f,
    scalePercent = 100, creatures = 0, playSeconds = 0, memoryMb = 0, memoryLimitMb = 0, memoryCut = 0, memoryView = 0,
    netPingMillis = -1, netKbIn = 0, netKbOut = 0, netQueueKb = 0, netStates = 0, netLagCm = 0, drawCalls = 0, floorsDrawn = 0,
    recRules = 0, recMesh = 0, recDraw = 0, recWorstRules = 0, recWorstMesh = 0, recWorstDraw = 0, recScreen = 0,
    recYaw = 0, recPitch = 0, recLookMoves = 0, recCamSlips = 0,
)

/** How time passes in a game. Holding the time never changes the time kept in the world's save. */
enum class DayMode {
    /** A full day every 15 minutes. */
    CYCLE,

    /** A full day every [FAST_DAY_SECONDS] seconds, to see a day pass quickly. */
    FAST,

    /** Held at noon. */
    ALWAYS_DAY,

    /** Held at midnight, to test lamps and the night. */
    ALWAYS_NIGHT,
    ;

    companion object {
        const val FAST_DAY_SECONDS = 120

        fun fromName(name: String?): DayMode = entries.firstOrNull { it.name == name } ?: CYCLE
    }
}

data class BlocksReport(
    /** The game ran and closed normally (it saved and said so). */
    val ended: Boolean,
    /** The game's last statistics. */
    val stats: BlocksStats,
    val renderer: String? = null,
    val exitCode: Int? = null,
    val seconds: Double = 0.0,
    /** The sound the game opened, or "no audio". */
    val audioInfo: String = "",
    val options: BlocksOptions = BlocksOptions(),
    val output: String = "",
)
