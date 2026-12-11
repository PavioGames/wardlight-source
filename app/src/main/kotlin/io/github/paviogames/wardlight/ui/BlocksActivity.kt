package io.github.paviogames.wardlight.ui

import android.annotation.SuppressLint
import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.PointerId
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.ClipEntry
import androidx.compose.ui.platform.LocalClipboard
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import io.github.paviogames.wardlight.AppLanguage
import io.github.paviogames.wardlight.BlocksConfig
import io.github.paviogames.wardlight.BlocksMods
import io.github.paviogames.wardlight.BlocksNetwork
import io.github.paviogames.wardlight.BlocksOptions
import io.github.paviogames.wardlight.BlocksProfile
import io.github.paviogames.wardlight.Craftable
import io.github.paviogames.wardlight.MainThreadWatch
import io.github.paviogames.wardlight.ModThings
import io.github.paviogames.wardlight.BlocksReport
import io.github.paviogames.wardlight.BlocksSession
import io.github.paviogames.wardlight.BlocksSettings
import io.github.paviogames.wardlight.BlocksStats
import io.github.paviogames.wardlight.BlocksWorld
import io.github.paviogames.wardlight.BlocksWorlds
import io.github.paviogames.wardlight.DayMode
import io.github.paviogames.wardlight.BlocksGroup
import io.github.paviogames.wardlight.BlocksPacks
import io.github.paviogames.wardlight.NativeGame
import io.github.paviogames.wardlight.PlayerTune
import io.github.paviogames.wardlight.PortalView
import io.github.paviogames.wardlight.BuildView
import io.github.paviogames.wardlight.R
import io.github.paviogames.wardlight.RunLogs
import io.github.paviogames.wardlight.SurvivorLines
import io.github.paviogames.wardlight.Recording
import io.github.paviogames.wardlight.VoiceChat
import io.github.paviogames.wardlight.VoiceGrammar
import io.github.paviogames.wardlight.VoicePlayerWords
import io.github.paviogames.wardlight.WorldVoice
import io.github.paviogames.wardlight.VoiceWriteRow
import io.github.paviogames.wardlight.VoiceIntents
import io.github.paviogames.wardlight.VoiceTalk
import io.github.paviogames.wardlight.TestRecord
import io.github.paviogames.wardlight.shareReport
import io.github.paviogames.wardlight.withoutMeters
import java.io.File
import kotlin.math.hypot
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Full-screen, landscape screen for Wardlight: the game draws into a
 * surface here ([NativeGame]), and touches go to it through [BlocksSession]
 * (or straight to the game when it draws its own screens).
 *
 * The game cannot follow the app into the background (its display goes away
 * with the surface), so leaving the screen ends the session; a saved world is
 * written on the way out.
 */
class BlocksActivity : ComponentActivity() {
    private lateinit var session: BlocksSession
    private lateinit var controller: ControllerInput
    private lateinit var mouse: MouseInput
    private lateinit var selection: BlockSelection
    private lateinit var inventory: Inventory
    private lateinit var pause: PauseMenu
    private lateinit var settingsStore: BlocksSettings
    private val settings = mutableStateOf<BlocksSettings.Values?>(null)

    /** The game runs natively in this process, which then must end with it (see NativeGame). */
    private var native = false

    /** The game draws its screens itself and gets the touches (see NativeGame.touch). */
    private var gameScreens = false
    /** This game holds a world others play in: it keeps going behind other apps (see onStop). */
    private var hosting = false

    /** The pointer was captured when a screen opened over the game: capture it again on closing. */
    private var recapture = false

    /** The menu key (Esc or Start) pressed while the menu is open; it acts when released. */
    private var menuKey = 0

    override fun attachBaseContext(newBase: android.content.Context) =
        super.attachBaseContext(io.github.paviogames.wardlight.AppLanguage.wrap(newBase))

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        // Use the area beside the camera cutout too, so the frame fills the screen.
        window.attributes = window.attributes.apply {
            layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        }
        WindowCompat.setDecorFitsSystemWindows(window, false)
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
        session = BlocksSession(this)
        val config = BlocksConfig.from(intent)
        settingsStore = BlocksSettings.of(this, config)
        settings.value = settingsStore.load()
        val sensitivity = { (settings.value?.sensitivityPercent ?: config.lookSensitivityPercent) / 100f }
        val store = worlds(this)
        val world = intent.getStringExtra(EXTRA_WORLD)?.let { store.get(it) }
        // Playing together: this game opens its world to others, or joins someone's.
        val join = intent.getStringExtra(EXTRA_JOIN)?.let { BlocksNetwork.cleanAddress(it) }
        val host = join == null && world != null && intent.getBooleanExtra(EXTRA_HOST, false)
        hosting = host
        // Quick games are creative, like before worlds could be survival ones.
        val creative = world?.creative ?: true
        selection = BlockSelection(
            initial = world?.hotbar.orEmpty(),
            creative = creative,
            send = { session.selectBlock(it) },
            onArranged = { slots -> world?.let { store.saveHotbar(it.id, slots) } },
        )
        inventory = Inventory(recipes = if (creative) 0 else Craftable.shown.size) { open ->
            // Stop walking and free the pointer while the inventory is up.
            controller.reset()
            pointerFor(open)
        }
        pause = PauseMenu { open ->
            // The world stands still and the pointer is free while the menu is up.
            session.setPaused(open)
            keepTipsSeen()
            controller.reset()
            pointerFor(open)
        }
        controller = ControllerInput(
            session, sensitivity, selection, inventory,
            craft = { i -> Craftable.shown.getOrNull(i)?.let { session.craft(it) } },
            onExit = { pause.show() },
            onInteract = {
                // A survivor's deal is on screen: free the pointer to press its buttons.
                if (dealShown.value && !dealing.value) {
                    dealing.value = true
                    controller.reset()
                    pointerFor(true)
                }
            },
        )
        mouse = MouseInput(
            session, sensitivity, selection,
            paused = { inventory.open.value || pause.open.value || dealing.value || chestShown.value },
        )
        settings.value?.let {
            session.applySettings(it)
            applyRefreshRate(it.fpsLimit)
        }
        session.tipsSeen = settingsStore.tipsSeen
        // Back: closes the inventory, steps back in the menu, or opens it.
        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                if (gameScreens) {
                    NativeGame.key(NativeGame.KEY_MENU) // the game's own menu
                    return
                }
                when {
                    inventory.open.value -> inventory.close()
                    pause.open.value -> pause.back()
                    else -> pause.show()
                }
            }
        })
        val heavy = intent.getBooleanExtra(EXTRA_HEAVY, false)
        val dayMode = DayMode.fromName(intent.getStringExtra(EXTRA_DAY_MODE))
        native = NativeGame.isAvailable
        // The game draws its own screens (touch controls, inventory, menu), as on PC.
        gameScreens = intent.getBooleanExtra(EXTRA_SCREENS, false)
        setContent {
            BlocksTheme {
                BlocksScreen(
                    onDealShown = { deal -> if (deal) dealShown.value = true else dealGone() },
                    onChestShown = { open ->
                        chestShown.value = open
                        controller.reset()
                        pointerFor(open)
                    },
                    session = session,
                    controller = controller,
                    mouse = mouse,
                    selection = selection,
                    inventory = inventory,
                    pause = pause,
                    settings = settings.value ?: settingsStore.load(),
                    onSettings = { changed -> changeSettings(changed) },
                    world = world,
                    lookSensitivity = sensitivity(),
                    renderScalePercent = config.renderScalePercent,
                    fpsLimit = config.fpsLimit,
                    versionLine = config.versionLine,
                    options = BlocksOptions(
                        dynamicResolution = config.dynamicResolution,
                        heavy = heavy,
                        world = world,
                        creative = creative,
                        peaceful = world?.peaceful ?: false,
                        cold = world?.cold ?: BlocksWorlds.COLD_SIMPLE,
                        fireSpreads = world?.fireSpreads ?: false,
                        furnacesBurn = world?.furnacesBurn ?: false,
                        society = world?.society.orEmpty(),
                        dayMode = dayMode,
                        creatures = if (heavy) 0 else NORMAL_CREATURES,
                        extraEnv = BlocksProfile.environment(
                            intent.getStringExtra(EXTRA_NAME).orEmpty(),
                            intent.getStringExtra(EXTRA_VOICE).orEmpty().also {
                                SurvivorLines.playerMale = it == BlocksProfile.Voice.MALE.code // "o novo" or "a nova"
                            },
                            intent.getLongExtra(EXTRA_ID, 0),
                        ) + (
                            // The game's own screens size their letters and buttons by the screen's density.
                            if (gameScreens) mapOf("WARDLIGHT_SCREENS" to "1", "WARDLIGHT_SCREEN_DP" to screenShortDp(this).toString())
                            else emptyMap()
                            ) +
                            (if (host) mapOf(
                                "WARDLIGHT_HOST" to BlocksNetwork.PORT.toString(),
                                "WARDLIGHT_MAX_PLAYERS" to BlocksNetwork.HOST_PLAYERS.toString(),
                                "WARDLIGHT_WORLD_NAME" to (world?.name ?: ""), // shown to the others on the same Wi-Fi
                            ) else emptyMap()) +
                            (if (join != null) mapOf(
                                "WARDLIGHT_JOIN" to join,
                                // The texture pack chosen for each server, kept here (game/net.c, net_pack_keep).
                                "WARDLIGHT_SERVER_PACKS" to java.io.File(filesDir, "server-packs.txt").absolutePath,
                            ) else emptyMap()) +
                            // The player's notebook of plans, theirs for any world (game/plans.c, notebook_profile_start):
                            // only the game's process writes it.
                            mapOf("WARDLIGHT_NOTEBOOK" to java.io.File(filesDir, "notebook.wnb").absolutePath) +
                            // Given to the game only for this join; the game proves it knows it without sending it (secret.c).
                            (intent.getStringExtra(EXTRA_JOIN_PASSWORD).orEmpty().let {
                                if (join != null && it.isNotEmpty()) mapOf("WARDLIGHT_JOIN_PASSWORD" to it) else emptyMap()
                            }),
                    ),
                    onClose = { finish() },
                    gameScreens = gameScreens,
                    shared = host || join != null,
                    onResetTips = { resetTips() },
                )
            }
        }
    }

    // Controllers and keyboards reach the activity before Compose, which would
    // otherwise use the d-pad to move focus. androidx marks its override of
    // this public Activity method as restricted, which lint flags wrongly.
    @SuppressLint("RestrictedApi")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        // The pause menu is an ordinary screen: Android and Compose take the
        // keys (a controller's A falls back to the d-pad centre, B to Back).
        if (::pause.isInitialized && pause.open.value) {
            val code = event.keyCode
            if (code == KeyEvent.KEYCODE_BUTTON_START || code == KeyEvent.KEYCODE_ESCAPE) {
                // Act on release of a press made with the menu open: the release of
                // the press that opened it, and held-key repeats, change nothing.
                if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
                    menuKey = code
                } else if (event.action == KeyEvent.ACTION_UP && menuKey == code) {
                    menuKey = 0
                    if (code == KeyEvent.KEYCODE_BUTTON_START) pause.resume() else pause.back()
                }
                return true
            }
            return super.dispatchKeyEvent(event)
        }
        menuKey = 0
        // Esc opens the menu straight away, captured pointer or not (the menu frees it).
        return controller.onKey(event) || super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
        mouse.onUncaptured(event) || controller.onMotion(event) || super.dispatchGenericMotionEvent(event)

    // A mouse click before capture arrives as a touch: it captures the pointer instead.
    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        // A finger's moves straight away, not held for the app's next frame: the app's own
        // screen changes only a few times a second over the game, and Android hands batched
        // moves over with a frame, so turning the camera went in steps (update 24, on an M12).
        val action = event.actionMasked
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) window.decorView.requestUnbufferedDispatch(event)
        return mouse.onUncaptured(event) || super.dispatchTouchEvent(event)
    }

    override fun onPointerCaptureChanged(hasCapture: Boolean) {
        super.onPointerCaptureChanged(hasCapture)
        mouse.onCaptureChanged(hasCapture)
    }

    /** A survivor's deal is on screen, and whether the player is dealing with it (pointer free, F). */
    private val dealShown = mutableStateOf(false)
    private val chestShown = mutableStateOf(false)
    private val dealing = mutableStateOf(false)

    private fun dealGone() {
        dealShown.value = false
        if (dealing.value) {
            dealing.value = false
            pointerFor(false)
        }
    }

    /** Frees the pointer while a screen is over the game, and captures it again after. */
    private fun pointerFor(open: Boolean) {
        if (open) {
            recapture = mouse.release() || recapture
        } else if (recapture && !inventory.open.value && !pause.open.value && !dealing.value && !chestShown.value) {
            recapture = false
            mouse.capture()
        }
    }

    private fun changeSettings(changed: BlocksSettings.Values) {
        val before = settings.value ?: return
        settings.value = changed
        settingsStore.save(before, changed)
        session.applySettings(changed)
        if (changed.fpsLimit != before.fpsLimit) applyRefreshRate(changed.fpsLimit)
    }

    /**
     * With no frame limit, asks the screen for its fastest mode at the same
     * size (90 Hz on a Galaxy M12): Android keeps a game at 60 unless it asks.
     * With a limit, leaves the choice to the system, since a 60 limit on a
     * 90 Hz screen would show frames unevenly.
     */
    private fun applyRefreshRate(fpsLimit: Int) {
        @Suppress("DEPRECATION")
        val display = windowManager.defaultDisplay ?: return
        val now = display.mode
        val fastest = if (fpsLimit != 0) null else display.supportedModes
            .filter { it.physicalWidth == now.physicalWidth && it.physicalHeight == now.physicalHeight }
            .maxByOrNull { it.refreshRate }
        window.attributes = window.attributes.apply { preferredDisplayModeId = fastest?.modeId ?: 0 }
    }

    /** Keeps which tips were shown, for every world. */
    private fun keepTipsSeen() {
        val seen = session.tipsSeen
        if (seen != settingsStore.tipsSeen) settingsStore.tipsSeen = seen
    }

    /** "Show tips again" in the settings. */
    private fun resetTips() {
        session.tipsSeen = 0
        settingsStore.tipsSeen = 0
    }

    override fun onStop() {
        super.onStop()
        keepTipsSeen()
        // A world others play in is not closed behind another app: the game waits
        // for its window, tells the others it stepped away and saves (game/net.c,
        // net_host_idle), and goes on when the player comes back.
        if (!isChangingConfigurations && !hosting) {
            session.stop()
            finish()
        }
    }

    override fun onDestroy() {
        session.close()
        super.onDestroy()
        // The native game's globals cannot be reset: the next game needs a fresh process.
        if (native && !isChangingConfigurations) android.os.Process.killProcess(android.os.Process.myPid())
    }

    companion object {
        private const val EXTRA_HEAVY = "heavy"
        private const val EXTRA_DAY_MODE = "day_mode"
        private const val EXTRA_WORLD = "world"
        private const val EXTRA_NAME = "player_name"
        private const val EXTRA_VOICE = "player_voice"
        private const val EXTRA_SCREENS = "game_screens"
        private const val EXTRA_ID = "player_id"
        private const val EXTRA_HOST = "host"
        private const val EXTRA_JOIN = "join"
        private const val EXTRA_JOIN_PASSWORD = "join_password"

        /** The game's exit code when it could not join the game it was sent to (blocks_main). */
        const val EXIT_NO_JOIN = 3
        /** A joined game ended because the host closed it (game/blocks.c). */
        const val EXIT_HOST_CLOSED = 4
        /** A joined game ended because the host was gone: the connection lost, or away too long. */
        const val EXIT_HOST_LOST = 5
        /** The game it was sent to is another version: the host said which (BlocksStats.hostUpdate). */
        const val EXIT_OTHER_VERSION = 6

        /** Creatures outside heavy mode: some life without the heavy load. */
        private const val NORMAL_CREATURES = 40

        /** Where the player's worlds are kept. */
        fun worlds(context: Context) = BlocksWorlds(File(context.filesDir, "blocks-worlds"))

        /**
         * Plays [world], loading and saving it, or a fresh unsaved world
         * without one. With [host], others on the local network may join
         * the world while it is played; with [join] (an address), this
         * game joins someone else's instead and [world] is not used.
         */
        fun start(
            context: Context,
            config: BlocksConfig,
            heavy: Boolean,
            world: BlocksWorld?,
            dayMode: DayMode = DayMode.CYCLE,
            gameScreens: Boolean = false,
            host: Boolean = false,
            join: String? = null,
            joinPassword: String = "",
        ) {
            // A world with mods shows its things and recipes in the game's own screens, unless
            // every mod asks for the app's (pack.txt: screens = app; ModThings brings them here);
            // so does a game joined, whose kind (creative or not) only the game itself learns.
            // And a game hosted: what the others say and mark is drawn by the game itself.
            val mods = world?.let { BlocksMods(it) }
            val screens = gameScreens || join != null || host ||
                (mods != null && mods.list().isNotEmpty() && !mods.wantsAppScreens())
            val profile = BlocksProfile(context)
            val intent = Intent(context, BlocksActivity::class.java).putExtra(EXTRA_HEAVY, heavy && join == null)
                .putExtra(EXTRA_WORLD, if (join == null) world?.id else null)
                .putExtra(EXTRA_ID, profile.id).putExtra(EXTRA_HOST, host).putExtra(EXTRA_JOIN, join)
                .putExtra(EXTRA_JOIN_PASSWORD, if (join != null) BlocksNetwork.cleanPassword(joinPassword) else "")
                .putExtra(EXTRA_DAY_MODE, dayMode.name)
                .putExtra(EXTRA_NAME, profile.name).putExtra(EXTRA_VOICE, profile.voice.code)
                .putExtra(EXTRA_SCREENS, screens)
            io.github.paviogames.wardlight.MenuLog.line(
                context,
                "game started: ${if (join != null) "joining" else if (host) "hosting" else "alone"}, world ${if (world != null) "kept" else "none"}, " +
                    "mods ${mods?.list()?.size ?: 0}, game screens $screens, name ${profile.name.length} letters",
            )
            context.startActivity(config.putInto(intent))
        }

    }
}

/** The full screen's size in pixels, landscape (width >= height). */
/** The screen's short side in density-independent pixels: what the game's own screens are sized by. */
private fun screenShortDp(context: Context): Int =
    (landscapeScreen(context).second / context.resources.displayMetrics.density).toInt()

private fun landscapeScreen(context: Context): Pair<Int, Int> {
    val (w, h) = if (android.os.Build.VERSION.SDK_INT >= 30) {
        val bounds = context.getSystemService(WindowManager::class.java).maximumWindowMetrics.bounds
        bounds.width() to bounds.height()
    } else {
        context.resources.displayMetrics.let { it.widthPixels to it.heightPixels }
    }
    return maxOf(w, h) to minOf(w, h)
}

@Composable
private fun BlocksScreen(
    session: BlocksSession,
    controller: ControllerInput,
    mouse: MouseInput,
    selection: BlockSelection,
    inventory: Inventory,
    pause: PauseMenu,
    settings: BlocksSettings.Values,
    onSettings: (BlocksSettings.Values) -> Unit,
    world: BlocksWorld?,
    lookSensitivity: Float,
    renderScalePercent: Int,
    fpsLimit: Int,
    versionLine: String,
    options: BlocksOptions,
    onClose: () -> Unit,
    gameScreens: Boolean = false,
    /** Others play in this world too: a button to write to them and leave markers. */
    shared: Boolean = false,
    /** A survivor's line with a deal is on screen (true) or gone (false). */
    onDealShown: (Boolean) -> Unit = {},
    /** A chest's screen is up (true) or closed (false). */
    onChestShown: (Boolean) -> Unit = {},
    /** "Show tips again" in the settings. */
    onResetTips: () -> Unit = {},
) {
    // The shape the saw cuts into, while it is held (ShapePicker).
    val cutShape = remember { mutableStateOf(CutShape.HALF) }
    val context = androidx.compose.ui.platform.LocalContext.current
    var report by remember { mutableStateOf<BlocksReport?>(null) }
    val record = remember {
        TestRecord().apply {
            val app = context.applicationContext
            heat = {
                val battery = app.registerReceiver(null, android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED))
                    ?.getIntExtra(android.os.BatteryManager.EXTRA_TEMPERATURE, -1) ?: -1
                val thermal = if (android.os.Build.VERSION.SDK_INT >= 29) {
                    (app.getSystemService(android.content.Context.POWER_SERVICE) as android.os.PowerManager).currentThermalStatus
                } else -1
                Pair(battery, thermal)
            }
        }
    }
    var reportFile by remember { mutableStateOf<java.io.File?>(null) }
    // What the screens over the game draw from (without the per-frame numbers), and those numbers apart, for the
    // stats setting's lines only (StatsLines): neither is set again unless it changed.
    var stats by remember { mutableStateOf(BlocksStats()) }
    val meters = remember { mutableStateOf(BlocksStats()) }
    val showStatsNow by rememberUpdatedState(settings.showStats)
    var portals by remember { mutableStateOf(PortalView.EMPTY) }
    var build by remember { mutableStateOf(BuildView.EMPTY) }
    var buildTool by remember { mutableIntStateOf(BuildView.TOOL_BLOCK) }
    var buildErase by remember { mutableStateOf(false) }
    fun inputLines(finished: BlocksReport) = listOfNotNull(
        world?.let { "World: ${it.chunks}x${it.chunks} chunks, saved ${finished.stats.saves} times" },
        "Health: ${finished.stats.healthTenths / 10.0}, fainted ${finished.stats.deaths} times, " +
            "hurt ${finished.stats.hurts} times, peaceful: ${options.peaceful}",
        "Food: ${finished.stats.foodTenths / 10.0}, warmth: ${finished.stats.warmthTenths / 10.0}, " +
            "ate ${finished.stats.eats} times, picked up or hunted ${finished.stats.picks} times",
        "Mode: ${if (options.creative) "creative" else "survival"}, carrying " +
            BuildBlock.entries.mapIndexedNotNull { i, block ->
                finished.stats.counts.getOrElse(i) { 0 }.takeIf { it > 0 }?.let { "${block.name.lowercase()} $it" }
            }.ifEmpty { listOf("nothing") }.joinToString(),
        "Input devices used: " +
            (controller.deviceNames + mouse.deviceNames).ifEmpty { setOf("touch only") }.joinToString(),
        "Input devices connected: " +
            ControllerInput.connectedDevices().ifEmpty { listOf("none") }.joinToString(),
        "Input events: ${controller.motionEvents} controller motion, ${controller.keyEvents} " +
            "controller/keyboard keys, ${mouse.events} captured mouse",
    )

    LaunchedEffect(Unit) {
        val (screenW, screenH) = landscapeScreen(context)
        // Even sizes keep the scaled frame free of half-pixel seams.
        val width = (screenW * renderScalePercent / 100) and 1.inv()
        val height = (screenH * renderScalePercent / 100) and 1.inv()
        val log = RunLogs(context).start(
            "blocks",
            "Wardlight session\n" + deviceLines(versionLine) +
                "Heavy mode: ${options.heavy}, dynamic resolution: ${options.dynamicResolution}\n" +
                (world?.let { "World: ${it.chunks}x${it.chunks} chunks\n" } ?: ""),
        )
        record.log = log
        reportFile = log.file
        report = try {
            withContext(Dispatchers.IO) {
                session.run(width, height, fpsLimit, options, log)
                    .also { log.finish(it.toShareText(versionLine, inputLines(it), record)) }
            }
        } finally {
            record.log = null
            log.close()
        }
    }
    LaunchedEffect(Unit) {
        ModThings.clear() // a world before this one's mods: none until the game tells these
        var modsTold = false
        var modsAsked = 0
        var portalBytes = ByteArray(0)
        var buildBytes = ByteArray(0)
        while (report == null) {
            val now = session.stats
            val shown = now.withoutMeters()
            if (shown != stats) stats = shown
            if (showStatsNow && now != meters.value) meters.value = now
            if (!gameScreens && NativeGame.isAvailable) { // parsed again only when the game told something new
                val bytes = runCatching { NativeGame.portalView() }.getOrNull() ?: ByteArray(0)
                if (!bytes.contentEquals(portalBytes)) {
                    portalBytes = bytes
                    portals = PortalView.parse(bytes)
                }
                val told = runCatching { NativeGame.buildView() }.getOrNull() ?: ByteArray(0)
                if (!told.contentEquals(buildBytes)) {
                    buildBytes = told
                    build = BuildView.parse(told)
                }
            }
            // The world's mods' things and recipes, for these screens (their pack.txt asked for them), once told:
            // asked for until then, and in a world that has none, for its first minute only.
            if (!gameScreens && !modsTold && NativeGame.isAvailable && (modsAsked < 240 || !stats.ready)) {
                modsAsked++
                val view = runCatching { NativeGame.modsView() }.getOrNull() ?: ByteArray(0)
                modsTold = view.isNotEmpty() && ModThings.read(view, BuildBlock.entries.size)
            }
            delay(250)
        }
        ModThings.clear()
    }
    // How late the app's main thread runs what it was asked to (a short wait, measured): when it
    // is busy, a finger's moves wait too (the M12's camera). The longest each second, for the record.
    val mainLag = remember { longArrayOf(0) }
    LaunchedEffect(Unit) {
        while (report == null) {
            val asked = android.os.SystemClock.uptimeMillis()
            delay(8)
            mainLag[0] = maxOf(mainLag[0], android.os.SystemClock.uptimeMillis() - asked - 8)
        }
    }
    // The test record: the game's numbers once a second, kept with the report. Written (and the phone's warmth
    // read) away from the main thread; how the main thread spent the second, from MainThreadWatch.
    DisposableEffect(Unit) {
        MainThreadWatch.start()
        onDispose { MainThreadWatch.stop() }
    }
    LaunchedEffect(Unit) {
        while (report == null) {
            delay(1000)
            val (looks, touchLag) = session.takeLookCounts()
            val lag = mainLag[0].toInt()
            mainLag[0] = 0
            val (slowest, slowestWhat, frameWorst) = MainThreadWatch.take()
            val now = session.stats
            withContext(Dispatchers.IO) { record.take(now, looks, touchLag, lag, slowest, slowestWhat, frameWorst) }
        }
    }
    // A note picked up in the world opens at once.
    var notesSeen by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(stats.ready, stats.notesOpened) {
        if (!stats.ready || gameScreens) return@LaunchedEffect
        val seen = notesSeen
        if (seen != null && stats.notesOpened > seen) pause.showNote(stats.noteId)
        notesSeen = stats.notesOpened
    }
    // Using a workstation opens its recipes (the bag has only what is made by hand).
    var stationOpensSeen by remember { mutableStateOf<Int?>(null) }
    LaunchedEffect(stats.ready, stats.stationOpens) {
        if (!stats.ready || gameScreens) return@LaunchedEffect
        val seen = stationOpensSeen
        if (seen != null && stats.stationOpens != seen) Inventory.placeNumbered(stats.stationPlace)?.let { inventory.showAt(it) }
        stationOpensSeen = stats.stationOpens
    }
    // A language chosen on the game's own screens is the app's too.
    val appContext = LocalContext.current
    LaunchedEffect(stats.langChosen) {
        val tag = AppLanguage.choices.getOrNull(stats.langChosen - 1) ?: return@LaunchedEffect
        if (tag != AppLanguage.chosen(appContext)) AppLanguage.choose(appContext, tag)
    }
    // Survival: blocks just collected get a place in the hotbar.
    LaunchedEffect(stats.counts) { if (stats.ready && !gameScreens) selection.fill(stats.counts) }
    val chestUp = stats.chestOpen >= 0 && !gameScreens
    LaunchedEffect(chestUp) { onChestShown(chestUp) }
    // Speaking to the residents in the world (VoiceTalk.kt): the HUD's button, and the answer in the conversation panel.
    val voiceChat = remember { VoiceChat(appContext) }
    DisposableEffect(voiceChat) { onDispose { voiceChat.talk.close() } }
    val voiceRes = LocalResources.current
    LaunchedEffect(stats.memoryCut >= VoiceTalk.MEMORY_CUT_VOICE) { voiceChat.talk.prepare(stats.memoryCut) } // the models open ahead
    // Other players' says (game/voice.c), and alone the player's own if asked: said aloud in the residents' voice.
    LaunchedEffect(settings.voiceEcho) { runCatching { NativeGame.voiceEcho(settings.voiceEcho) } }
    // Played together, a fast device also hears with no list, for the other players (VoiceSpeed).
    LaunchedEffect(shared) { voiceChat.talk.together = shared }
    LaunchedEffect(voiceChat) {
        while (true) {
            PlayerTune.read(runCatching { NativeGame.playerSaid() }.getOrNull())?.let { voiceChat.talk.sayPlayer(it) }
            delay(150)
        }
    }
    fun voiceNames() = voiceRes.getStringArray(R.array.surv_cast_names).toList() to voiceRes.getStringArray(R.array.surv_names).toList()
    // What the game's own recognizer listens for besides the intentions: the names, the words the last one spoken to knows, the thing in hand.
    fun voiceWords(): List<String> {
        val (cast, drawn) = voiceNames()
        val known = runCatching { NativeGame.voiceView() }.getOrDefault(ByteArray(0)).map { (it.toInt() and 0xff) - 1 }
        return cast + drawn + (known + session.selected()).filter { it >= 0 }.map { Things.label(voiceRes, it) }
    }
    fun voiceSay(to: Int, intent: Int, pcm: ShortArray?, said: VoiceTalk.Said?) {
        // The recording first, for the ear (game/voice.c), tagged with the say it goes with;
        // then its words and when each was said, for the tune that goes with them to the other players.
        val tag = session.nextVoiceTag()
        if (pcm != null) NativeGame.hear(pcm, Recording.RATE, tag)
        if (said != null && said.text.isNotBlank()) NativeGame.spoken(tag, said.text, said.times ?: IntArray(0))
        session.say(to, intent)
    }

    Box(Modifier.fillMaxSize().background(Color.Black)) {
        AndroidView(
            factory = {
                val (screenW, screenH) = landscapeScreen(it)
                // The phone's scaler stretches the smaller frame to the screen for free.
                nativeSurface(
                    it,
                    (screenW * renderScalePercent / 100) and 1.inv(),
                    (screenH * renderScalePercent / 100) and 1.inv(),
                    touches = gameScreens,
                ).also { view -> mouse.attach(view) }
            },
            modifier = Modifier.fillMaxSize(),
        )
        val finished = report
        // Alone too (the author, 27/11): commands such as "/sociedade" have no other way in there.
        if (finished == null && stats.ready) ChatButton()
        if (shared && finished == null && stats.ready) GroupButton(stats.groupNames, onAsk = { what, seat -> session.groupAsk(what, seat) })
        if (shared && finished == null && stats.ready) PacksButton(stats.packsTold, onAsk = { choice, lock -> session.packAsk(choice, lock) })
        if (gameScreens) {
            // The game draws everything; only the report is the app's.
        } else if (finished == null && inventory.open.value) {
            InventoryPanel(
                inventory, selection, stats.counts, options.creative, stats.survivalFlags, onCraft = { session.craft(it) },
                baseCounts = stats.baseCounts, bagKinds = stats.bagKinds, notes = stats.notesRead,
            )
        } else if (finished == null && portals.at(portals.open)?.mine == true) {
            // One of the player's portals, open: its settings (game/portals.c).
            PortalPanel(
                portals, portals.at(portals.open)!!,
                onAsk = { what, value -> session.portalAsk(what, value) },
                onName = { NativeGame.say(NativeGame.SAY_PORTAL_NAME, it) },
            )
        } else if (finished == null && stats.chestOpen >= 0) {
            ChestPanel(
                stats.counts, stats.chestCounts, stats.bagKinds, stats.chestKinds,
                onMove = { thing, n -> session.chestMove(thing, n) },
                onClose = { session.chestClose() },
            )
        } else if (finished == null) {
            // The interface size setting: everything over the game is drawn bigger.
            val density = LocalDensity.current
            CompositionLocalProvider(
                LocalDensity provides Density(density.density * BlocksSettings.hudScale(settings.hudSize), density.fontScale),
            ) {
                val building = stats.building
                if (!pause.open.value) TouchControls(session, lookSensitivity, building = building, erase = buildErase)
                if (building) {
                    // The build mode (game/build.c, drafts.c): its bar instead of placing and jumping.
                    BuildBar(
                        build, session, buildTool, onTool = { buildTool = it; session.setBuildTool(it) },
                        erase = buildErase, onErase = { buildErase = it },
                    )
                } else {
                    Hud(stats, session, controller.used.value, mouse, settings.showStats, meters, onMenu = { pause.show() })
                }
                PlanOfferCard(build.offer) // a plan another player offers, anywhere they are
                Hotbar(
                    selection,
                    stats.counts, // only what the bag carries: the chests stay at home
                    options.creative,
                    onInventory = { inventory.show() },
                    cutShape = cutShape.value,
                    onCutShape = { cutShape.value = it; session.setCutShape(it.id) },
                    mouse = mouse,
                    modifier = Modifier.align(Alignment.BottomCenter).padding(bottom = 12.dp),
                )
                Column(
                    Modifier.align(Alignment.TopCenter).padding(top = 16.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    if (stats.ready && stats.away) {
                        Text(
                            stringResource(R.string.blocks_away),
                            color = Color(0xFFD9C8FF),
                            style = MaterialTheme.typography.labelLarge,
                            modifier = Modifier.background(Color.Black.copy(alpha = 0.45f), RoundedCornerShape(4.dp))
                                .padding(horizontal = 8.dp, vertical = 3.dp),
                        )
                    } else if (stats.ready && stats.inLab) {
                        Text(
                            if (stats.labDone) stringResource(R.string.blocks_lab_done)
                            else stringResource(R.string.blocks_lab, stats.labGenerators),
                            color = Color(0xFFBFE8FF),
                            style = MaterialTheme.typography.labelLarge,
                            modifier = Modifier.background(Color.Black.copy(alpha = 0.45f), RoundedCornerShape(4.dp))
                                .padding(horizontal = 8.dp, vertical = 3.dp),
                        )
                    } else if (stats.ready && stats.day > 0) {
                        Clock(stats)
                    }
                    if (stats.ready && stats.beacons > 0) BeaconCompass(stats)
                    if (stats.ready && stats.bagShown) BagCompass(stats)
                    if (stats.sheltered) {
                        Text(
                            stringResource(R.string.blocks_sheltered),
                            color = Color(0xFFFFE3A8),
                            style = MaterialTheme.typography.labelLarge,
                            modifier = Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp))
                                .padding(horizontal = 8.dp, vertical = 3.dp),
                        )
                    }
                    if (world != null) SavedNotice(stats.saves, Modifier)
                    EventNotice(stats.deaths, if (stats.bagAway) R.string.blocks_caught_away else R.string.blocks_fainted)
                    EventNotice(stats.bags, R.string.blocks_bag_back, Color(0xAA2E5A2E))
                    EventNotice(stats.bagFull, R.string.blocks_bag_full, Color(0xAA5A4A1E))
                    EventNotice(stats.portalWaits, R.string.blocks_portal_waits, Color(0xAA4A3A6E))
                    PortalNotice(stats.portalOpens, portals)
                    EventNotice(
                        stats.chestEvents,
                        when (stats.chestSaid) {
                            1 -> R.string.blocks_chest_not_empty
                            2 -> R.string.blocks_chest_full
                            else -> R.string.blocks_chest_too_many
                        },
                        Color(0xAA5A4A1E),
                    )
                    EventNotice(stats.takes, R.string.blocks_taken, Color(0xAA3A2466))
                    ThingNotice(stats.picks, stats.picked, R.string.blocks_picked, Color(0xAA2E5A2E))
                    ThingNotice(stats.needs, stats.needed, R.string.blocks_needs_tool, Color(0xAA5A4A1E))
                    AwayNotice(stats.ready, stats.away)
                    EventNotice(stats.labSlams, R.string.blocks_lab_slam)
                    EventNotice(stats.labPowers, R.string.blocks_lab_power, Color(0xAA1E4A5A))
                    EventNotice(stats.labCaught, R.string.blocks_lab_caught)
                    EventNotice(stats.labDones, R.string.blocks_lab_complete, Color(0xAA2E5A2E))
                    EventNotice(stats.labApart, R.string.blocks_lab_apart, Color(0xAA5A4A1E))
                }
                if (stats.tip > 0 && !pause.open.value) {
                    TipBanner(stats.tip, keys = mouse.captured.value, Modifier.align(Alignment.BottomCenter).padding(bottom = 92.dp))
                }
                if (stats.grabbed) GrabOverlay(stats.grabPercent)
                if (!options.creative) {
                    Row(
                        Modifier.align(Alignment.BottomCenter).padding(bottom = 96.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        HealthBar(stats.healthTenths, Modifier)
                        Meter(
                            stats.foodTenths, BlocksStats.MAX_FOOD_TENTHS, R.string.blocks_meter_food,
                            Color(0xFFE0A040), Color(0xFF4A3418), Color.White,
                        )
                        Meter(
                            stats.warmthTenths, BlocksStats.MAX_WARMTH_TENTHS, R.string.blocks_meter_warmth,
                            if (stats.cold) Color(0xFF7FC4FF) else Color(0xFFFF9A5A), Color(0xFF1E2E4A),
                            when {
                                stats.warming -> Color(0xFFFFC08A)
                                stats.cold -> Color(0xFFB8E0FF)
                                else -> Color.White
                            },
                        )
                    }
                    HurtFlash(stats.hurts)
                }
                if (stats.digPercent in 1..99) {
                    Box(
                        Modifier.align(Alignment.Center).padding(top = 40.dp).size(width = 44.dp, height = 4.dp)
                            .background(Color.Black.copy(alpha = 0.5f), RoundedCornerShape(2.dp)),
                    ) {
                        Box(Modifier.fillMaxHeight().fillMaxWidth(stats.digPercent / 100f).background(Color.White, RoundedCornerShape(2.dp)))
                    }
                }
                if (stats.aimingBeacon) {
                    Text(
                        if (options.creative) stringResource(R.string.blocks_beacon_aim_free)
                        else stringResource(
                            R.string.blocks_beacon_aim,
                            stats.counts.getOrElse(BuildBlock.LAMP.ordinal) { 0 },
                            stats.counts.getOrElse(BuildBlock.GLASS.ordinal) { 0 },
                        ),
                        color = Color.White,
                        style = MaterialTheme.typography.labelLarge,
                        modifier = Modifier.align(Alignment.Center).padding(top = 72.dp)
                            .background(Color.Black.copy(alpha = 0.5f), RoundedCornerShape(4.dp))
                            .padding(horizontal = 8.dp, vertical = 3.dp),
                    )
                }
                GoalDone(stats)
                StumbleAchievement(stats, Modifier.align(Alignment.TopCenter).padding(top = 72.dp))
                SurvivorSpeech(
                    stats, Modifier.align(Alignment.BottomCenter).padding(bottom = 140.dp),
                    onDeal = { index, trade -> session.deal(index, trade) },
                    onWork = { index, job -> session.askWork(index, job) },
                    onShown = onDealShown,
                    chat = voiceChat,
                    onWrite = { index, text ->
                        // Written for what was not understood: what was said aloud comes to mean it (game/voice.c, VOICE_WRITTEN).
                        session.say(index, VoiceIntents.WRITTEN or VoiceIntents.match(text))
                    },
                )
                if (!pause.open.value && stats.ready) {
                    WorldVoice(
                        voiceChat, settings.voiceRight, words = { voiceWords() }, names = { voiceNames() },
                        onListening = { session.duck(it) }, // the game's own sound low while the player speaks
                        onSay = { to, intent, pcm, said -> voiceSay(to, intent, pcm, said) },
                        modifier = Modifier.align(if (settings.voiceRight) Alignment.CenterEnd else Alignment.CenterStart)
                            .padding(horizontal = 16.dp),
                    )
                }
                portals.at(portals.aimed)?.takeIf { !stats.aimingBeacon }?.let { aimed ->
                    // A portal under the crosshair: its name in its colour, whose it is, and how to use it.
                    Column(
                        Modifier.align(Alignment.Center).padding(top = 72.dp)
                            .background(Color.Black.copy(alpha = 0.5f), RoundedCornerShape(4.dp))
                            .padding(horizontal = 8.dp, vertical = 3.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Text(
                            if (aimed.mine || aimed.owner.isEmpty()) aimed.name else stringResource(R.string.blocks_portal_of, aimed.name, aimed.owner),
                            color = PortalView.COLOURS[aimed.colour],
                            style = MaterialTheme.typography.labelLarge,
                        )
                        Text(stringResource(R.string.blocks_portal_aim_hint), color = Color.White, style = MaterialTheme.typography.labelMedium)
                    }
                }
                val aimingLab = stats.aimingGenerator || stats.aimingBenchOff || stats.aimingBenchOn || stats.stationAim > 0
                if ((stats.aimingNote || stats.aimingPickup || stats.aimingSurvivor || aimingLab) && !stats.aimingBeacon) {
                    Text(
                        stringResource(
                            when {
                                stats.aimingSurvivor -> R.string.blocks_talk_aim
                                stats.aimingNote -> R.string.blocks_note_aim
                                stats.aimingGenerator -> R.string.blocks_lab_generator_aim
                                stats.aimingBenchOff -> R.string.blocks_lab_bench_off_aim
                                stats.aimingBenchOn -> R.string.blocks_lab_bench_on_aim
                                stats.stationAim > 0 -> R.string.blocks_station_aim
                                else -> R.string.blocks_pickup_aim
                            },
                        ),
                        color = Color.White,
                        style = MaterialTheme.typography.labelLarge,
                        modifier = Modifier.align(Alignment.Center).padding(top = 72.dp)
                            .background(Color.Black.copy(alpha = 0.5f), RoundedCornerShape(4.dp))
                            .padding(horizontal = 8.dp, vertical = 3.dp),
                    )
                }
                if (pause.open.value) PausePanel(
                    pause, settings, onSettings, onSaveAndExit = { session.stop() }, notesFound = stats.notesFound, voices = session,
                    onResetTips = onResetTips, texturePacks = session.texturePacks, texturePack = session.texturePack,
                    onTexturePack = { session.chooseTexturePack(it) },
                )
            }
        }
        if (finished != null) {
            // The pointer works normally again on the report.
            LaunchedEffect(Unit) { mouse.stop() }
            ReportPanel(finished, versionLine, inputLines(finished), record, reportFile, onClose)
        }
    }
}

/** Left half: a joystick that appears where the thumb lands. Right half: drag to look, tap to break. */
@Composable
private fun TouchControls(session: BlocksSession, sensitivity: Float, building: Boolean = false, erase: Boolean = false) {
    val density = LocalDensity.current
    val radiusPx = with(density) { 56.dp.toPx() }
    val lookPerPx = 0.0045f / density.density * 1.6f * sensitivity
    val tapSlopPx = with(density) { 10.dp.toPx() }
    var stickCenter by remember { mutableStateOf<Offset?>(null) }
    var stickKnob by remember { mutableStateOf(Offset.Zero) }

    val zoomPx = with(density) { 24.dp.toPx() } // a pinch this much wider: the camera a block nearer
    Box(
        Modifier.fillMaxSize().pointerInput(lookPerPx, building, erase) {
            var stickPointer: PointerId? = null
            var pinchWas = -1f
            var pinchLeft = 0f
            val lookStart = mutableMapOf<PointerId, Offset>()
            val lookMoved = mutableMapOf<PointerId, Boolean>()
            awaitPointerEventScope {
                while (true) {
                    val event = awaitPointerEvent()
                    for (change in event.changes) {
                        val id = change.id
                        when {
                            change.pressed && !change.previousPressed -> {
                                if (change.position.x < size.width / 2 && stickPointer == null) {
                                    stickPointer = id
                                    stickCenter = change.position
                                    stickKnob = Offset.Zero
                                } else {
                                    lookStart[id] = change.position
                                    lookMoved[id] = false
                                    if (!building) session.holdBreak(true) // resting there digs, a blow at a time
                                }
                            }
                            change.pressed -> {
                                if (id == stickPointer) {
                                    val center = stickCenter ?: change.position
                                    var d = change.position - center
                                    val length = d.getDistance()
                                    if (length > radiusPx) d *= radiusPx / length
                                    stickKnob = d
                                    session.setMove(d.x / radiusPx, -d.y / radiusPx)
                                } else if (id in lookStart && building && lookStart.size >= 2) {
                                    // Two fingers in the build mode: a pinch brings the camera nearer or farther.
                                    val points = event.changes.filter { it.id in lookStart && it.pressed }.map { it.position }
                                    if (points.size >= 2) {
                                        val d = (points[0] - points[1]).getDistance()
                                        if (pinchWas >= 0) {
                                            pinchLeft += (d - pinchWas) / zoomPx
                                            val blocks = pinchLeft.toInt()
                                            if (blocks != 0) {
                                                session.buildZoom(blocks)
                                                pinchLeft -= blocks
                                            }
                                        }
                                        pinchWas = d
                                    }
                                    for (k in lookMoved.keys) lookMoved[k] = true // a pinch, not a tap
                                } else if (id in lookStart) {
                                    val delta = change.position - change.previousPosition
                                    session.look(delta.x * lookPerPx, -delta.y * lookPerPx, change.uptimeMillis)
                                    val start = lookStart.getValue(id)
                                    if (hypot(change.position.x - start.x, change.position.y - start.y) > tapSlopPx) {
                                        if (lookMoved[id] == false) session.holdBreak(false) // looking, not digging
                                        lookMoved[id] = true
                                    }
                                }
                            }
                            !change.pressed && change.previousPressed -> {
                                if (id == stickPointer) {
                                    stickPointer = null
                                    stickCenter = null
                                    stickKnob = Offset.Zero
                                    session.setMove(0f, 0f)
                                } else if (lookStart.remove(id) != null) {
                                    if (lookStart.size < 2) pinchWas = -1f
                                    if (building) {
                                        // In the build mode a tap uses the tool where the finger was.
                                        if (lookMoved.remove(id) == false) {
                                            session.buildTap(change.position.x, change.position.y, size.width.toFloat(), size.height.toFloat(), erase)
                                        }
                                    } else if (lookMoved.remove(id) == false && session.holdBreak(false) == 0) {
                                        // A tap is one blow; a hold already gave its own.
                                        session.breakBlock()
                                    }
                                }
                            }
                        }
                        change.consume()
                    }
                }
            }
        },
    ) {
        stickCenter?.let { center ->
            val stickSize = with(density) { (radiusPx * 2).toDp() }
            val knobSize = 44.dp
            Box(
                Modifier
                    .offset { IntOffset((center.x - radiusPx).roundToInt(), (center.y - radiusPx).roundToInt()) }
                    .size(stickSize)
                    .background(Color.White.copy(alpha = 0.15f), CircleShape),
            )
            val knobHalf = with(density) { knobSize.toPx() / 2 }
            Box(
                Modifier
                    .offset {
                        IntOffset(
                            (center.x + stickKnob.x - knobHalf).roundToInt(),
                            (center.y + stickKnob.y - knobHalf).roundToInt(),
                        )
                    }
                    .size(knobSize)
                    .background(Color.White.copy(alpha = 0.35f), CircleShape),
            )
        }
    }
}

/** The numbers of the stats setting (frames, memory, the network), from [meters]: read here, so that only these
 *  lines are drawn again when they change, four times a second, and not every screen over the game. */
@Composable
private fun StatsLines(meters: androidx.compose.runtime.State<BlocksStats>) {
    val stats = meters.value
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Text(
            stringResource(R.string.blocks_stats, stats.fps, stats.worstFrameMillis, stats.frameMillis, stats.triangles),
            color = Color.White,
            style = MaterialTheme.typography.bodySmall,
        )
        Text(
            stringResource(R.string.blocks_resolution, stats.width, stats.height, stats.scalePercent),
            color = Color.White,
            style = MaterialTheme.typography.bodySmall,
        )
        if (stats.memoryMb > 0) {
            Text(
                when {
                    stats.memoryLimitMb <= 0 -> stringResource(R.string.blocks_memory, stats.memoryMb)
                    stats.memoryView > 0 ->
                        stringResource(R.string.blocks_memory_view, stats.memoryMb, stats.memoryLimitMb, stats.memoryCut, stats.memoryView)
                    else -> stringResource(R.string.blocks_memory_cut, stats.memoryMb, stats.memoryLimitMb, stats.memoryCut)
                },
                color = Color.White,
                style = MaterialTheme.typography.bodySmall,
            )
        }
        if (stats.netRole != 0) {
            Text(
                stringResource(
                    if (stats.netRole == 1) R.string.blocks_net_hosting else R.string.blocks_net_joined,
                    stats.netPlayers,
                    if (stats.netPingMillis >= 0) stats.netPingMillis.toString() else "-",
                    stats.netKbIn,
                    stats.netKbOut,
                ),
                color = Color.White,
                style = MaterialTheme.typography.bodySmall,
            )
        }
        if (stats.creatures > 0) {
            Text(
                stringResource(R.string.blocks_creatures, stats.creatures),
                color = Color.White,
                style = MaterialTheme.typography.bodySmall,
            )
        }
    }
}

@Composable
private fun Hud(
    stats: BlocksStats,
    session: BlocksSession,
    controllerUsed: Boolean,
    mouse: MouseInput,
    showStats: Boolean,
    meters: androidx.compose.runtime.State<BlocksStats>,
    onMenu: () -> Unit,
) {
    val mouseCaptured = mouse.captured.value
    Box(Modifier.fillMaxSize().padding(16.dp)) {
        // A third of the width: the clock and the beacons' compass sit in the middle, and the lines wrap before them.
        Column(Modifier.align(Alignment.TopStart).fillMaxWidth(0.3f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            if (!stats.ready) {
                Text(stringResource(R.string.blocks_loading), color = Color.White)
            } else if (showStats) {
                StatsLines(meters)
            }
            val hint = when {
                mouseCaptured -> R.string.blocks_hint_mouse
                controllerUsed -> R.string.blocks_hint_controller
                else -> R.string.blocks_hint
            }
            Text(stringResource(hint), color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.bodySmall)
        }
        OutlinedButton(onClick = onMenu, modifier = Modifier.align(Alignment.TopEnd).mouseClickArea(mouse, "menu")) {
            Text(stringResource(R.string.blocks_menu), color = Color.White)
        }
        Row(Modifier.align(Alignment.BottomEnd), horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            // These sit above the touch layer, so pressing them does not turn the camera.
            HoldButton(stringResource(R.string.blocks_place), onPress = { session.placeBlock() }, onRelease = {})
            HoldButton(
                stringResource(R.string.blocks_jump),
                onPress = { session.setJump(true) },
                onRelease = { session.setJump(false) },
            )
        }
    }
}

/** The hotbar, the chosen block's name and count, and the inventory button. */
@Composable
private fun Hotbar(
    selection: BlockSelection,
    counts: List<Int>,
    creative: Boolean,
    onInventory: () -> Unit,
    cutShape: CutShape,
    onCutShape: (CutShape) -> Unit,
    mouse: MouseInput,
    modifier: Modifier,
) {
    val block = selection.block
    val carried = counts.getOrElse(selection.place) { 0 }
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        // The saw in hand: which shape it cuts into.
        if (block == BuildBlock.SAW) ShapePicker(cutShape, onCutShape, mouse, Modifier.padding(bottom = 4.dp))
        val name = Things.label(selection.place)
        Text(
            when {
                creative -> name
                carried > 0 -> stringResource(R.string.blocks_block_count, name, carried)
                else -> " " // an empty place: nothing to name
            },
            color = Color.White,
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp))
                .padding(horizontal = 6.dp, vertical = 2.dp),
        )
        Row(Modifier.padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            HotbarRow(selection, counts, creative)
            // Above the touch layer, so pressing it does not turn the camera.
            Box(
                Modifier.padding(start = 6.dp).size(width = 44.dp, height = 36.dp)
                    .background(Color.Black.copy(alpha = 0.45f), RoundedCornerShape(6.dp))
                    .mouseClickArea(mouse, "inventory")
                    .clickable(onClick = onInventory),
                contentAlignment = Alignment.Center,
            ) {
                Text(stringResource(R.string.blocks_inventory_short), color = Color.White, style = MaterialTheme.typography.labelMedium)
            }
        }
    }
}

/** Where the nearest dark beacon is: an arrow turned towards it, how many are lit and how far. */
@Composable
private fun BeaconCompass(stats: BlocksStats) {
    Row(
        Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp)).padding(horizontal = 8.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        if (stats.beaconsLit < stats.beacons) {
            Text(
                stringResource(R.string.blocks_compass_arrow),
                color = Color(0xFFBFF4FF),
                style = MaterialTheme.typography.titleMedium,
                modifier = Modifier.rotate(stats.beaconAngle.toFloat()),
            )
            Text(
                stringResource(R.string.blocks_beacons_far, stats.beaconsLit, stats.beacons, stats.beaconDistance),
                color = Color.White,
                style = MaterialTheme.typography.labelLarge,
            )
        } else {
            Text(pluralStringResource(R.plurals.blocks_beacons_all, stats.beacons, stats.beacons), color = Color(0xFFBFF4FF), style = MaterialTheme.typography.labelLarge)
        }
    }
}

/** Where the bag left on fainting lies: an arrow and how far. */
@Composable
private fun BagCompass(stats: BlocksStats) {
    val ways = stringArrayResource(R.array.blocks_directions)
    val a = stats.bagAngle
    val way = when {
        a in -45..45 -> 0
        a in 46..134 -> 1
        a in -134..-46 -> 3
        else -> 2
    }
    Row(
        Modifier.background(Color(0x99503A10), RoundedCornerShape(4.dp)).padding(horizontal = 8.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Text(
            stringResource(R.string.blocks_compass_arrow),
            color = Color(0xFFFFE3A8),
            style = MaterialTheme.typography.titleMedium,
            modifier = Modifier.rotate(a.toFloat()),
        )
        Text(stringResource(R.string.blocks_bag_way, stats.bagDistance, ways[way]), color = Color.White, style = MaterialTheme.typography.labelLarge)
    }
}

/** The hidden achievement, for a few seconds when it is won (not when a world that has it opens). */
@Composable
private fun StumbleAchievement(stats: BlocksStats, modifier: Modifier) {
    var seen by remember { mutableStateOf<Boolean?>(null) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(stats.ready, stats.stumbled) {
        if (!stats.ready) return@LaunchedEffect
        if (seen == null) seen = stats.stumbled else if (stats.stumbled && seen == false) {
            seen = true
            visible = true
            delay(6000)
            visible = false
        }
    }
    if (!visible) return
    Text(
        stringResource(R.string.blocks_achievement_stumble),
        color = Color(0xFFFFE3A8),
        style = MaterialTheme.typography.titleSmall,
        fontWeight = FontWeight.Bold,
        modifier = modifier.background(Color(0xCC1C1B1F), RoundedCornerShape(10.dp)).padding(horizontal = 14.dp, vertical = 8.dp),
    )
}

/** Once, when the last beacon is lit: the world is finished, with the time it took. */
@Composable
private fun GoalDone(stats: BlocksStats) {
    var seenDone by remember { mutableStateOf<Boolean?>(null) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(stats.ready, stats.goalDone) {
        if (!stats.ready) return@LaunchedEffect
        // A world finished before this session opens without the banner.
        if (seenDone == null) seenDone = stats.goalDone else if (stats.goalDone && seenDone == false) {
            seenDone = true
            visible = true
        }
    }
    if (!visible) return
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f)), contentAlignment = Alignment.Center) {
        Column(
            Modifier.background(Color(0xEE14303A), RoundedCornerShape(10.dp)).padding(24.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Text(stringResource(R.string.blocks_goal_done_title), color = Color.White, style = MaterialTheme.typography.headlineSmall)
            Text(
                stringResource(R.string.blocks_goal_done_text, formatDuration(stats.doneSeconds)),
                color = Color.White,
                style = MaterialTheme.typography.bodyMedium,
            )
            Button(onClick = { visible = false }) { Text(stringResource(R.string.blocks_keep_playing)) }
        }
    }
}

/** "1 h 05 min" or "12 min 30 s". */
@Composable
fun formatDuration(seconds: Int): String =
    if (seconds >= 3600) {
        stringResource(R.string.blocks_duration_hours, seconds / 3600, seconds % 3600 / 60)
    } else {
        stringResource(R.string.blocks_duration_minutes, seconds / 60, seconds % 60)
    }

/** The game's day and time, like "Day 2 · 18:40". */
@Composable
private fun Clock(stats: BlocksStats) {
    Text(
        stringResource(R.string.blocks_clock, stats.day, stats.clockMinutes / 60, stats.clockMinutes % 60),
        color = Color.White,
        style = MaterialTheme.typography.labelLarge,
        modifier = Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp))
            .padding(horizontal = 8.dp, vertical = 3.dp),
    )
}

/** Ten bars of health, red ones lost; it only shows when health is not full. */
@Composable
private fun HealthBar(tenths: Int, modifier: Modifier) {
    if (tenths >= BlocksStats.MAX_HEALTH_TENTHS) return
    Row(
        modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp)).padding(3.dp),
        horizontalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        repeat(BlocksStats.MAX_HEALTH_TENTHS / 10) { i ->
            val fill = ((tenths - i * 10) / 10f).coerceIn(0f, 1f)
            Box(Modifier.size(width = 14.dp, height = 8.dp).background(Color(0xFF5A1E1E), RoundedCornerShape(2.dp))) {
                Box(Modifier.fillMaxHeight().fillMaxWidth(fill).background(Color(0xFFE8574A), RoundedCornerShape(2.dp)))
            }
        }
    }
}

/**
 * A bar of [tenths] out of [max] with its name ([label], in [labelColor]); it
 * only shows when not full.
 */
@Composable
private fun Meter(tenths: Int, max: Int, label: Int, fill: Color, empty: Color, labelColor: Color) {
    if (tenths >= max) return
    Row(
        Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp)).padding(horizontal = 4.dp, vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Text(stringResource(label), color = labelColor, style = MaterialTheme.typography.labelSmall)
        Box(Modifier.size(width = 70.dp, height = 8.dp).background(empty, RoundedCornerShape(2.dp))) {
            Box(
                Modifier.fillMaxHeight().fillMaxWidth((tenths / max.toFloat()).coerceIn(0f, 1f))
                    .background(fill, RoundedCornerShape(2.dp)),
            )
        }
    }
}

/** Says for a few seconds [text] about a block or item ([thing], a [BuildBlock] index), each time [count] goes up. */
@Composable
private fun ThingNotice(count: Int, thing: Int, text: Int, background: Color) {
    var seen by remember { mutableIntStateOf(count) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(count) {
        if (count > seen) {
            seen = count
            visible = true
            delay(2500)
            visible = false
        }
    }
    if (!Things.exists(thing)) return
    if (visible) {
        Text(
            stringResource(text, Things.label(thing)),
            color = Color.White,
            style = MaterialTheme.typography.labelLarge,
            modifier = Modifier.background(background, RoundedCornerShape(4.dp)).padding(horizontal = 10.dp, vertical = 3.dp),
        )
    }
}

/**
 * What a survivor just said, for a few seconds, each time [BlocksStats.talks]
 * goes up: their name over the line (the words come from [SurvivorLines]),
 * and, when they ask for something or have a trade today, buttons to hand
 * it over or trade ([onDeal]: the survivor and whether it is the trade).
 */
@Composable
private fun SurvivorSpeech(
    stats: BlocksStats,
    modifier: Modifier,
    onDeal: (Int, Boolean) -> Unit,
    onWork: (Int, Int) -> Unit = { _, _ -> },
    onShown: (Boolean) -> Unit = {},
    chat: VoiceChat? = null,
    onWrite: (Int, String) -> Unit = { _, _ -> },
) {
    var seen by remember { mutableIntStateOf(stats.talks) }
    var shown by remember { mutableStateOf<Speech?>(null) }
    val res = LocalResources.current
    val appContext = LocalContext.current
    // Speaking aloud (VoiceTalk.kt): the HUD's button speaks; here the answer shows, and is said aloud.
    val voice = chat?.talk?.takeIf { it.available }
    // The game's memory cut (game/memory.c): the residents' voice gives its memory back while no conversation shows.
    val deep = stats.memoryCut >= VoiceTalk.MEMORY_CUT_VOICE
    LaunchedEffect(deep, shown == null) { if (deep && shown == null) chat?.talk?.letGo() }
    LaunchedEffect(stats.talks) {
        if (stats.talks > seen) {
            seen = stats.talks
            // Two of them talking to each other (game/society.c, Talk): overheard, never over the player's own conversation.
            val aside = SurvivorLines.aside(stats.talkVariant)
            if (aside && shown?.aside == false) return@LaunchedEffect
            val speech = Speech(
                SurvivorLines.speaker(res, stats), SurvivorLines.line(res, stats), stats.talkIndex,
                stats.talkRequest.mapNotNull { SurvivorLines.thing(it) }, stats.talkOffer.take(2).mapNotNull { SurvivorLines.thing(it) },
                stats.talkOffer.getOrNull(2)?.let { SurvivorLines.thing(it) },
                home = stats.talkKind == SurvivorLines.REUNION && stats.talkWho == SurvivorLines.CAIO,
                folk = stats.talkWho == SurvivorLines.FOLK,
                said = chat?.said,
                work = stats.talkWho == SurvivorLines.FOLK && stats.talkKind in SurvivorLines.NEED_WORKS &&
                    stats.talkRequest.all { SurvivorLines.thing(it) == null },
                kind = stats.talkKind,
                byVoice = !aside && chat?.byVoice == true,
                aside = aside,
            ).let { // "come closer", what they heard, or what is said between them, is no deal
                if (it.kind in SurvivorLines.NO_DEAL || it.aside) it.copy(request = emptyList(), wants = emptyList(), gives = null, folk = false, work = false) else it
            }
            // "Hm?" (not sure what was said, heard again): the answer that follows is to the same words, aloud too.
            val keep = aside || speech.kind == SurvivorLines.THINK
            if (!keep) chat?.said = null
            shown = speech
            // Said aloud: an answer to what was said aloud, and what they say to each other.
            if (speech.byVoice || speech.aside) chat?.talk?.say(speech.line, stats.talkWho, stats.talkName)
            if (!keep) chat?.byVoice = false
            val deal = speech.request.isNotEmpty() || speech.gives != null || speech.folk
            onShown(deal)
            try {
                delay(if (deal) DEAL_MILLIS else if (aside) ASIDE_MILLIS else SPEECH_MILLIS)
                while (chat?.listening == true) delay(250) // the panel stays while the player speaks
            } finally { // also when another line replaces it, or the panel leaves the screen
                shown = null
                onShown(false)
            }
        }
    }
    val speech = shown ?: return
    fun things(list: List<Pair<Int, Int>>) = list.joinToString(" + ") { (p, n) ->
        "$n " + Things.label(res, p)
    }
    fun affordable(list: List<Pair<Int, Int>>) = list.all { (p, n) -> stats.counts.getOrElse(p) { 0 } >= n }
    Column(
        modifier.widthIn(max = 520.dp).padding(horizontal = 16.dp)
            .background(Color(0xCC1C1B1F), RoundedCornerShape(10.dp))
            .border(1.dp, Color.White.copy(alpha = 0.15f), RoundedCornerShape(10.dp))
            .coverGame()
            .padding(horizontal = 14.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        if (speech.home) {
            Text(
                stringResource(R.string.blocks_talk_home),
                color = Color(0xFF9CCC65),
                style = MaterialTheme.typography.titleSmall,
                fontWeight = FontWeight.Bold,
            )
        }
        speech.said?.let { Text(stringResource(R.string.voice_you_said, it), color = Color.White.copy(alpha = 0.6f), style = MaterialTheme.typography.bodySmall) }
        Text(
            speech.who, color = if (speech.aside) Color(0xFFBFB59A) else Color(0xFFFFE3A8),
            style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold,
        )
        Text(speech.line, color = if (speech.aside) Color.White.copy(alpha = 0.75f) else Color.White, style = MaterialTheme.typography.bodyMedium)
        if (speech.byVoice && speech.kind == SurvivorLines.HUH) {
            // They did not understand: say it again, or write it, and what was said comes to mean it (game/voice.c).
            VoiceWriteRow { text ->
                chat?.said = text
                chat?.byVoice = true
                // What they wrote for what was not understood: the recognizer listens for those words from now on.
                VoicePlayerWords.learn(appContext, text.split(' '), VoiceGrammar.common(appContext, AppLanguage.gameCode(appContext) == "pt").toSet())
                onWrite(speech.index, text)
            }
        }
        if (speech.request.isNotEmpty()) {
            DealRow(stringResource(R.string.blocks_deal_ask, things(speech.request)), stringResource(R.string.blocks_deal_give), affordable(speech.request)) {
                onDeal(speech.index, false)
            }
        }
        if (speech.work) { // a work or an action they need: shown done to them
            DealRow(stringResource(R.string.blocks_deal_work), stringResource(R.string.blocks_deal_done), true) {
                onDeal(speech.index, false)
            }
        }
        if (speech.gives != null && speech.wants.isNotEmpty()) {
            DealRow(
                stringResource(R.string.blocks_deal_offer, things(speech.wants), things(listOf(speech.gives))),
                stringResource(R.string.blocks_deal_trade),
                affordable(speech.wants),
            ) { onDeal(speech.index, true) }
        }
        if (speech.folk) {
            // One of the society's: some work may be asked of them (society.c, JOB_FOOD to JOB_COOK).
            Text(stringResource(R.string.blocks_deal_job), color = Color.White.copy(alpha = 0.85f), style = MaterialTheme.typography.bodySmall)
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                stringArrayResource(R.array.soc_jobs).forEachIndexed { k, job ->
                    TextButton(onClick = { onWork(speech.index, k + 1) }, modifier = Modifier.weight(1f)) {
                        Text(job, color = Color.White, style = MaterialTheme.typography.labelSmall, maxLines = 1)
                    }
                }
            }
        }
    }
}

/** What a survivor said, as shown: who, the line, and what can be dealt. */
private data class Speech(
    val who: String,
    val line: String,
    val index: Int,
    val request: List<Pair<Int, Int>>,
    val wants: List<Pair<Int, Int>>,
    val gives: Pair<Int, Int>?,
    val home: Boolean,
    val folk: Boolean = false,
    /** What the player said aloud, that this answers. */
    val said: String? = null,
    val work: Boolean = false,
    /** The game's TALK_* kind ([SurvivorLines.KINDS]). */
    val kind: Int = 0,
    /** It answers what was said aloud. */
    val byVoice: Boolean = false,
    /** Said to another and overheard (game/society.c, Talk): shown greyer, nothing to deal. */
    val aside: Boolean = false,
)

/** One deal in the speech panel: what it is, and a button that is off when the player lacks the things. */
@Composable
private fun DealRow(text: String, button: String, enabled: Boolean, onClick: () -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        Text(text, color = Color.White.copy(alpha = 0.85f), style = MaterialTheme.typography.bodySmall, modifier = Modifier.weight(1f))
        OutlinedButton(onClick = onClick, enabled = enabled) {
            Text(button, color = if (enabled) Color.White else Color.White.copy(alpha = 0.4f))
        }
    }
}

/** How long a line with a deal stays on screen. */
private const val DEAL_MILLIS = 12000L

/** How long a survivor's line stays on screen. */
private const val SPEECH_MILLIS = 7000L

/** How long a line two survivors say to each other stays on screen. */
private const val ASIDE_MILLIS = 4500L

/** A short red flash over the screen each time the player is hurt. */
@Composable
private fun HurtFlash(hurts: Int) {
    var seen by remember { mutableIntStateOf(hurts) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(hurts) {
        if (hurts > seen) {
            seen = hurts
            visible = true
            delay(250)
            visible = false
        }
    }
    if (visible) Box(Modifier.fillMaxSize().background(Color(0x55D02020)))
}

/** Says for a few seconds what happened, each time [count] goes up. */
/** A first-time tip, over the hotbar: the words for touch, or for a mouse and keyboard. */
@Composable
private fun TipBanner(tip: Int, keys: Boolean, modifier: Modifier) {
    val lines = stringArrayResource(if (keys) R.array.blocks_tips_pc else R.array.blocks_tips)
    val text = lines.getOrNull(tip - 1) ?: return
    Row(
        modifier.widthIn(max = 460.dp).background(Color(0xE0182028), RoundedCornerShape(8.dp))
            .border(1.dp, Color(0x66FFE3A8), RoundedCornerShape(8.dp)).padding(horizontal = 12.dp, vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text("?", color = Color(0xFF182028), style = MaterialTheme.typography.labelLarge,
            modifier = Modifier.background(Color(0xFFFFE3A8), RoundedCornerShape(50)).padding(horizontal = 7.dp))
        Text(text, color = Color.White, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(start = 10.dp))
    }
}

@Composable
private fun EventNotice(count: Int, text: Int, background: Color = Color(0xAA6E1A1A)) {
    var seen by remember { mutableIntStateOf(count) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(count) {
        if (count > seen) {
            seen = count
            visible = true
            delay(5000)
            visible = false
        }
    }
    if (visible) {
        Text(
            stringResource(text),
            color = Color.White,
            style = MaterialTheme.typography.titleSmall,
            modifier = Modifier.background(background, RoundedCornerShape(4.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
        )
    }
}

/** Says where the player woke up when they reach the other side, and when they get back. */
@Composable
private fun AwayNotice(ready: Boolean, away: Boolean) {
    var was by remember { mutableStateOf<Boolean?>(null) }
    var text by remember { mutableIntStateOf(0) }
    LaunchedEffect(ready, away) {
        if (!ready) return@LaunchedEffect
        val before = was
        was = away
        if (before == null || before == away) return@LaunchedEffect
        text = if (away) R.string.blocks_away_arrived else R.string.blocks_away_back
        delay(7000)
        text = 0
    }
    if (text != 0) {
        Text(
            stringResource(text),
            color = Color.White,
            style = MaterialTheme.typography.titleSmall,
            modifier = Modifier.background(Color(0xAA3A2466), RoundedCornerShape(4.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
        )
    }
}

/**
 * While a night creature drags the player: the screen closes in, and a bar
 * shows how far they have got free (each press of jump helps).
 */
@Composable
private fun GrabOverlay(percent: Int) {
    Box(
        Modifier.fillMaxSize().background(
            androidx.compose.ui.graphics.Brush.radialGradient(
                0.35f to Color.Transparent,
                1f to Color(0xE0100818),
            ),
        ),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.padding(top = 140.dp).background(Color.Black.copy(alpha = 0.55f), RoundedCornerShape(6.dp))
                .padding(horizontal = 12.dp, vertical = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Text(stringResource(R.string.blocks_grabbed), color = Color.White, style = MaterialTheme.typography.titleSmall)
            Box(Modifier.size(width = 160.dp, height = 8.dp).background(Color(0xFF3A2466), RoundedCornerShape(3.dp))) {
                Box(
                    Modifier.fillMaxHeight().fillMaxWidth((percent / 100f).coerceIn(0f, 1f))
                        .background(Color(0xFFD9C8FF), RoundedCornerShape(3.dp)),
                )
            }
        }
    }
}

/** A short "world saved" notice each time the game writes the save file. */
@Composable
private fun SavedNotice(saves: Int, modifier: Modifier) {
    var shownFor by remember { mutableIntStateOf(0) }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(saves) {
        if (saves > shownFor) {
            shownFor = saves
            visible = true
            delay(2000)
            visible = false
        }
    }
    if (visible) {
        Text(
            stringResource(R.string.blocks_saved),
            color = Color.White,
            style = MaterialTheme.typography.labelMedium,
            modifier = modifier.background(Color.Black.copy(alpha = 0.45f), RoundedCornerShape(4.dp))
                .padding(horizontal = 8.dp, vertical = 3.dp),
        )
    }
}

@Composable
private fun HoldButton(label: String, onPress: () -> Unit, onRelease: () -> Unit) {
    Box(
        Modifier
            .size(72.dp)
            .background(Color.White.copy(alpha = 0.25f), CircleShape)
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown().consume()
                    onPress()
                    waitForUpOrCancellation()?.consume()
                    onRelease()
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        Text(label, color = Color.White, style = MaterialTheme.typography.labelLarge)
    }
}

@Composable
private fun ReportPanel(
    report: BlocksReport,
    versionLine: String,
    inputLines: List<String>,
    record: TestRecord,
    file: java.io.File?,
    onClose: () -> Unit,
) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val clipboard = LocalClipboard.current
    val scope = rememberCoroutineScope()
    Column(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.85f)).padding(24.dp)
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(stringResource(R.string.blocks_report_title), color = Color.White, style = MaterialTheme.typography.titleMedium)
        Text(stringResource(if (report.ended) R.string.blocks_status_ended else R.string.blocks_status_failed), color = Color.White)
        if (report.exitCode == BlocksActivity.EXIT_NO_JOIN) Text(stringResource(R.string.blocks_join_failed), color = Color.White)
        if (report.exitCode == BlocksActivity.EXIT_OTHER_VERSION) Text(otherVersion(report.stats), color = Color.White)
        if (report.exitCode == BlocksActivity.EXIT_HOST_CLOSED) Text(stringResource(R.string.blocks_host_closed), color = Color.White)
        if (report.exitCode == BlocksActivity.EXIT_HOST_LOST) Text(stringResource(R.string.blocks_host_lost), color = Color.White)
        val averageFps = if (report.seconds > 0) report.stats.frames / report.seconds else 0.0
        Text(stringResource(R.string.blocks_summary, report.stats.frames, averageFps), color = Color.White)
        val first = remember { FocusRequester() }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(onClick = onClose, modifier = Modifier.focusRequester(first)) {
                Text(stringResource(R.string.blocks_back_to_worlds))
            }
            OutlinedButton(onClick = {
                scope.launch {
                    clipboard.setClipEntry(ClipEntry(ClipData.newPlainText("Wardlight report", report.toShareText(versionLine, inputLines, record))))
                }
            }) { Text(stringResource(R.string.blocks_copy_report), color = Color.White) }
            if (file != null) {
                OutlinedButton(onClick = { runCatching { shareReport(context, file) } }) {
                    Text(stringResource(R.string.blocks_share_report), color = Color.White)
                }
            }
        }
        LaunchedEffect(Unit) { runCatching { first.requestFocus() } }
    }
}

/** Plain-text report, in English, to paste into an issue. */
private fun BlocksReport.toShareText(versionLine: String, inputLines: List<String>, record: TestRecord): String = buildString {
    appendLine("Wardlight session")
    append(deviceLines(versionLine))
    appendLine("Ended normally: $ended")
    appendLine("Renderer: ${renderer ?: "-"}")
    appendLine("Resolution: ${stats.width}x${stats.height}, 3D at ${stats.scalePercent}% at the end")
    appendLine("World built in: %.0f ms".format(stats.buildMillis))
    appendLine("Heavy mode: ${options.heavy}, dynamic resolution: ${options.dynamicResolution}, creative: ${options.creative}, time: ${options.dayMode}")
    appendLine("Frames: ${stats.frames} in %.1f s".format(seconds))
    appendLine("Beacons: ${stats.beaconsLit} of ${stats.beacons} lit, goal done: ${stats.goalDone}, played ${stats.playSeconds} s")
    appendLine("Time in the game at the end: day ${stats.day}, %02d:%02d".format(stats.clockMinutes / 60, stats.clockMinutes % 60))
    appendLine("Exit code: ${exitCode ?: "-"}")
    appendLine("Audio: $audioInfo")
    inputLines.forEach { appendLine(it) }
    appendLine("--- game output ---")
    append(output)
    val table = record.table()
    if (table.isNotEmpty()) {
        if (!endsWith("\n")) appendLine()
        append(table)
    }
}

/** The native game's window: its surface goes to the game as it comes and goes. */
private fun nativeSurface(context: Context, width: Int, height: Int, touches: Boolean): android.view.SurfaceView =
    object : android.view.SurfaceView(context) {
        /** With the game's own screens, every finger goes to the game. */
        override fun onTouchEvent(event: MotionEvent): Boolean {
            if (!touches) return super.onTouchEvent(event)
            forwardTouches(this, event)
            if (event.actionMasked == MotionEvent.ACTION_UP) performClick()
            return true
        }

        override fun performClick(): Boolean = super.performClick()
    }.apply {
        holder.setFixedSize(width, height)
        holder.addCallback(object : android.view.SurfaceHolder.Callback {
            override fun surfaceCreated(holder: android.view.SurfaceHolder) = NativeGame.setSurface(holder.surface)

            override fun surfaceChanged(holder: android.view.SurfaceHolder, format: Int, width: Int, height: Int) =
                NativeGame.setSurface(holder.surface)

            override fun surfaceDestroyed(holder: android.view.SurfaceHolder) = NativeGame.setSurface(null)
        })
    }

/** Hands a touch screen's fingers to the native game, from 0 to 1 across the view. */
private fun forwardTouches(view: android.view.View, event: MotionEvent): Boolean {
    val w = view.width.coerceAtLeast(1).toFloat()
    val h = view.height.coerceAtLeast(1).toFloat()
    fun send(action: Int, index: Int) =
        NativeGame.touch(action, event.getPointerId(index), event.getX(index) / w, event.getY(index) / h)
    when (event.actionMasked) {
        MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> send(0, event.actionIndex)
        MotionEvent.ACTION_MOVE -> for (i in 0 until event.pointerCount) send(1, i)
        MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> send(2, event.actionIndex)
        MotionEvent.ACTION_CANCEL -> for (i in 0 until event.pointerCount) send(2, i)
    }
    return true
}


/** Which version the host that refused this game is, and which this one is. */
@Composable
private fun otherVersion(stats: BlocksStats): String = when {
    stats.hostUpdate <= 0 || stats.hostUpdate == stats.ownUpdate -> stringResource(R.string.blocks_join_failed)
    stats.hostUpdate > stats.ownUpdate -> stringResource(R.string.blocks_join_newer_host, stats.hostUpdate, stats.ownUpdate)
    else -> stringResource(R.string.blocks_join_older_host, stats.hostUpdate, stats.ownUpdate)
}

/**
 * In a game played together: a small button by the chat's that opens the
 * player's group (who is in it, who else plays, inviting, leaving), and an
 * invitation to answer when one comes. The game shows what it decided
 * ([BlocksGroup]); the panel only asks.
 */
@Composable
private fun GroupButton(viewCount: Int, onAsk: (what: Int, seat: Int) -> Unit) {
    val members = remember(viewCount) {
        BlocksGroup.members(if (NativeGame.isAvailable) runCatching { NativeGame.groupView() }.getOrNull() else null)
    }
    if (members.size < 2) return // alone in the game: no one to be a group with
    var open by remember { mutableStateOf(false) }
    val inviter = BlocksGroup.inviter(members)
    Box(Modifier.fillMaxSize().padding(top = 6.dp), contentAlignment = Alignment.TopCenter) {
        val label = stringResource(R.string.blocks_group)
        Box(
            Modifier.offset(x = 48.dp).size(40.dp)
                .background(if (inviter != null) Color(0xCC2E7D32) else Color(0x66000000), RoundedCornerShape(20.dp))
                .clickable { open = true }.semantics { contentDescription = label },
            contentAlignment = Alignment.Center,
        ) { Text("\uD83D\uDC65", color = Color.White) }
        if (inviter != null && !open) { // an invitation: answered here, or in the panel
            Row(
                Modifier.padding(top = 46.dp).background(Color(0xCC000000), RoundedCornerShape(8.dp)).padding(horizontal = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(stringResource(R.string.blocks_group_from, inviter.name), color = Color.White)
                TextButton(onClick = { onAsk(BlocksGroup.ASK_ACCEPT, 0) }) { Text(stringResource(R.string.blocks_group_accept)) }
                TextButton(onClick = { onAsk(BlocksGroup.ASK_DECLINE, 0) }) { Text(stringResource(R.string.blocks_group_decline)) }
            }
        }
    }
    if (!open) return
    AlertDialog(
        onDismissRequest = { open = false },
        title = { Text(stringResource(R.string.blocks_group)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                if (inviter != null) {
                    Text(stringResource(R.string.blocks_group_from, inviter.name))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        TextButton(onClick = { onAsk(BlocksGroup.ASK_ACCEPT, 0) }) { Text(stringResource(R.string.blocks_group_accept)) }
                        TextButton(onClick = { onAsk(BlocksGroup.ASK_DECLINE, 0) }) { Text(stringResource(R.string.blocks_group_decline)) }
                    }
                }
                for (m in members) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        val name = if (m.leads) stringResource(R.string.blocks_group_leader, m.name) else m.name
                        Text(name, Modifier.weight(1f), color = if (m.withYou || m.isYou && BlocksGroup.inGroup(members)) Color(0xFF2E7D32) else Color.Unspecified)
                        val state = when {
                            m.isYou -> if (m.stays && BlocksGroup.inGroup(members)) R.string.blocks_group_you_stay else R.string.blocks_group_you
                            m.withYou -> if (m.stays) R.string.blocks_group_staying else R.string.blocks_group_with_you
                            m.inOtherGroup -> R.string.blocks_group_other
                            m.waiting -> R.string.blocks_group_waiting
                            else -> null
                        }
                        when {
                            m.invitable -> TextButton(onClick = { onAsk(BlocksGroup.ASK_INVITE, m.seat) }) { Text(stringResource(R.string.blocks_group_invite)) }
                            state != null -> Text(stringResource(state))
                        }
                    }
                }
                Text(stringResource(R.string.blocks_group_hint))
            }
        },
        confirmButton = { TextButton(onClick = { open = false }) { Text(stringResource(R.string.blocks_close)) } },
        dismissButton = {
            if (BlocksGroup.inGroup(members)) Row {
                // Staying when the group goes through a portal or into a laboratory: it goes without this player.
                val stay = BlocksGroup.youStay(members)
                TextButton(onClick = { onAsk(if (stay) BlocksGroup.ASK_GO else BlocksGroup.ASK_STAY, 0) }) {
                    Text(stringResource(if (stay) R.string.blocks_group_go else R.string.blocks_group_stay))
                }
                TextButton(onClick = { onAsk(BlocksGroup.ASK_LEAVE, 0) }) { Text(stringResource(R.string.blocks_group_leave)) }
            }
        },
    )
}

/**
 * In a game played together where there are texture packs: a small button
 * at the top that opens the list (the host's, on a client), to see the game
 * with one of them or with the game's own textures; the host may also show
 * one to everyone. The game says what there is ([BlocksPacks]); the dialog
 * only asks.
 */
@Composable
private fun PacksButton(viewCount: Int, onAsk: (choice: Int, lock: Boolean) -> Unit) {
    val view = remember(viewCount) {
        BlocksPacks.read(if (NativeGame.isAvailable) runCatching { NativeGame.packsView() }.getOrNull() else null)
    }
    if (view.packs.isEmpty()) return
    var open by remember { mutableStateOf(false) }
    Box(Modifier.fillMaxSize().padding(top = 6.dp), contentAlignment = Alignment.TopCenter) {
        val label = stringResource(R.string.blocks_textures)
        Box(
            Modifier.offset(x = (-48).dp).size(40.dp).background(Color(0x66000000), RoundedCornerShape(20.dp))
                .clickable { open = true }.semantics { contentDescription = label },
            contentAlignment = Alignment.Center,
        ) { Text("\uD83C\uDFA8", color = Color.White) }
    }
    if (!open) return
    val host = view.role == BlocksPacks.HOST
    var lock by remember { mutableStateOf(view.locked != 0) }
    AlertDialog(
        onDismissRequest = { open = false },
        title = { Text(stringResource(R.string.blocks_textures)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                if (view.locked != 0 && !host) Text(stringResource(R.string.blocks_textures_locked))
                if (view.coming) Text(stringResource(R.string.blocks_textures_coming))
                if (view.refused) Text(stringResource(R.string.blocks_textures_refused))
                val choices = listOf(0 to stringResource(R.string.blocks_textures_game)) + view.packs.map {
                    it.number to stringResource(R.string.blocks_textures_pack, it.name, it.author.ifEmpty { "?" }, it.textures, it.resolution)
                }
                for ((number, name) in choices) {
                    val chosen = if (view.coming) view.asked == number else view.shown == number
                    Row(
                        Modifier.fillMaxWidth().clickable(enabled = view.canChoose) { onAsk(number, host && lock && number > 0) },
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        RadioButton(selected = chosen, onClick = null, enabled = view.canChoose)
                        Text(name, Modifier.padding(start = 6.dp))
                    }
                }
                if (host) Row(Modifier.fillMaxWidth().clickable {
                    lock = !lock
                    onAsk(view.shown, lock && view.shown > 0)
                }, verticalAlignment = Alignment.CenterVertically) {
                    Checkbox(checked = lock, onCheckedChange = null)
                    Text(stringResource(R.string.blocks_textures_lock), Modifier.padding(start = 6.dp))
                }
                Text(stringResource(R.string.blocks_textures_together_hint))
            }
        },
        confirmButton = { TextButton(onClick = { open = false }) { Text(stringResource(R.string.blocks_close)) } },
    )
}

/**
 * In a game played together: a small button at the top that opens the
 * three quick markers and a line to write to the others. The game itself
 * shows what everyone says (game/screens.c).
 */
@Composable
private fun ChatButton() {
    var open by remember { mutableStateOf(false) }
    var text by remember { mutableStateOf("") }
    Box(Modifier.fillMaxSize().padding(top = 6.dp), contentAlignment = Alignment.TopCenter) {
        val label = stringResource(R.string.blocks_chat)
        Box(
            Modifier.size(40.dp).background(Color(0x66000000), RoundedCornerShape(20.dp)).clickable { open = true }
                .semantics { contentDescription = label },
            contentAlignment = Alignment.Center,
        ) { Text("\uD83D\uDCAC", color = Color.White) }
    }
    if (!open) return
    fun send() {
        val clean = BlocksNetwork.cleanChat(text)
        if (clean.isNotEmpty()) NativeGame.say(NativeGame.SAY_TEXT, clean)
        text = ""
        open = false
    }
    AlertDialog(
        onDismissRequest = { open = false },
        title = { Text(stringResource(R.string.blocks_chat)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    for ((kind, name) in listOf(
                        NativeGame.SAY_HERE to R.string.blocks_mark_here,
                        NativeGame.SAY_DANGER to R.string.blocks_mark_danger,
                        NativeGame.SAY_COME to R.string.blocks_mark_come,
                    )) {
                        TextButton(onClick = { NativeGame.say(kind, ""); open = false }) { Text(stringResource(name)) }
                    }
                }
                OutlinedTextField(
                    value = text,
                    onValueChange = { text = BlocksNetwork.cleanChat(it, trim = false) },
                    label = { Text(stringResource(R.string.blocks_chat_field)) },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                    keyboardActions = KeyboardActions(onSend = { send() }),
                )
            }
        },
        confirmButton = { TextButton(onClick = { send() }) { Text(stringResource(R.string.blocks_chat_send)) } },
        dismissButton = { TextButton(onClick = { open = false }) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}
