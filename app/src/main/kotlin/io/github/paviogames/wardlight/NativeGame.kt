package io.github.paviogames.wardlight

import android.view.Surface

/**
 * The game built natively for the phone (libblocks.so, from the same
 * game/blocks.c as the emulated program): no Box64 or VirGL in the
 * way. It talks to the app through the same shared input file and
 * environment as the emulated build; frames go straight to a [Surface].
 *
 * The game keeps its state in globals, so it runs once per process: the
 * game screen has a process of its own (see AndroidManifest.xml) that ends
 * after a native game.
 */
object NativeGame {
    private val loaded = runCatching { System.loadLibrary("blocks") }.isSuccess

    /** The library is in this APK for this phone's CPU. */
    val isAvailable: Boolean get() = loaded

    /** Runs the game until it exits and returns its exit code. Blocking; it waits for a [setSurface]. */
    @JvmStatic external fun run(args: Array<String>, environment: Array<String>, logPath: String): Int

    /** The window to draw into, or null while there is none (the app is in the background). */
    @JvmStatic external fun setSurface(surface: Surface?)

    /** A finger on the game's own screens: [action] 0 down, 1 move, 2 up; [x] and [y] from 0 to 1 across the view. */
    @JvmStatic external fun touch(action: Int, id: Int, x: Float, y: Float)

    /** A key for the game's own screens (BLOCKS_KEY_* in game/platform.h). */
    @JvmStatic external fun key(key: Int)

    /**
     * What the player tells the others in a game played together: [kind]
     * [SAY_TEXT] with the words in [text], or a marker left in the world
     * ([SAY_HERE], [SAY_DANGER], [SAY_COME]; SAY_* in game/net.c), or the
     * name of one of their portals ([SAY_PORTAL_NAME]).
     */
    @JvmStatic external fun say(kind: Int, text: String)

    /**
     * What the player said aloud to a survivor, as recorded ([pcm], mono, at
     * [rate]), for the survivors' ear (game/voice.c), which keeps only what
     * they learn of it; [tag] is the say it goes with
     * ([BlocksSession.nextVoiceTag]). The survivors hear it only playing alone; played together, only its tune is taken.
     */
    @JvmStatic external fun hear(pcm: ShortArray, rate: Int, tag: Int)

    /**
     * The words of say [tag], as the app's recognizer heard them, and when
     * each was said ([times]: start and end in ms from the recording's
     * start, two a word; empty when it does not say): what the game makes
     * the tune of the say from, for the other players (game/voice.c,
     * voice_tones). Only the words and their tune cross the network, never
     * the sound.
     */
    @JvmStatic external fun spoken(tag: Int, text: String, times: IntArray)

    /**
     * The oldest of the other players' says waiting to be said aloud
     * (PlayerTune.read: its gain, then the words and their tune), or null.
     */
    @JvmStatic external fun playerSaid(): ByteArray?

    /** Alone, the player's own says heard back as another player would hear them ([on]; the settings' "Me ouvir como outro jogador"). */
    @JvmStatic external fun voiceEcho(on: Boolean)

    /**
     * The things the survivor last spoken to knows the word for by ear
     * (game/voice.c), one byte each, palette index + 1: the app's own
     * recognizer listens for those words too ([VoiceGrammar]).
     */
    @JvmStatic external fun voiceView(): ByteArray

    /** What the game's own recognizer holds with its model open, in bytes (0: closed), for the memory ceiling (game/memory.c). */
    @JvmStatic external fun voiceMemory(bytes: Long)

    const val SAY_TEXT = 0
    const val SAY_HERE = 1
    const val SAY_DANGER = 2
    const val SAY_COME = 3

    /** The name for the player's open portal, in [text]: the host keeps it, and tells nobody (portals.c). */
    const val SAY_PORTAL_NAME = 4

    /** What the player tells their notebook, in [text] (game/drafts.c, build_notebook_said): the host keeps it, and tells nobody. */
    const val SAY_PLAN = 6

    /**
     * The build mode as this player has it, as the game last told it (read
     * with [BuildView.parse]): its flags, what may be undone, the notebook.
     * Empty bytes before it has told any.
     */
    @JvmStatic external fun buildView(): ByteArray

    /**
     * The players' portals as this player sees them, as the game last told
     * them (read with [PortalView.parse]). Empty bytes before it has told any.
     */
    @JvmStatic external fun portalView(): ByteArray

    /**
     * Everyone's group as this player sees it, as the game last told it:
     * [BlocksGroup.ENTRY] bytes for each seat (read with [BlocksGroup.members]).
     * Empty bytes before the game has told any.
     */
    @JvmStatic external fun groupView(): ByteArray

    /**
     * The texture packs to choose from in a game played together, as the
     * game last told them (read with [BlocksPacks.read]): names and counts,
     * never pictures. Empty bytes before the game has told any.
     */
    @JvmStatic external fun packsView(): ByteArray

    /**
     * The world's mods' things (the palette past the game's own) and the
     * game's recipes as the mods left them, for the app's own screens when
     * the world's mods ask for them (read with [ModThings.read]). Empty
     * bytes before the game has told any.
     */
    @JvmStatic external fun modsView(): ByteArray

    /** The choices a world is made with, as game/world_options.c lists them (WorldOptions.parse). */
    @JvmStatic external fun worldOptions(): String

    /** BLOCKS_KEY_MENU: open the menu, or go back. */
    const val KEY_MENU = 1

    /** Asks the game to stop waiting for a window; it quits when it sees the shared file's request. */
    @JvmStatic external fun stop()
}
