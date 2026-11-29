package io.github.paviogames.wardlight

import android.app.ActivityManager
import android.content.Context
import android.content.SharedPreferences
import androidx.core.content.edit

/**
 * The settings changed from the game's own settings screen, kept in the
 * game's preferences. A setting never changed in the game follows the
 * defaults in [BlocksConfig].
 */
class BlocksSettings(
    private val prefs: SharedPreferences,
    private val config: BlocksConfig,
    /** A phone strong enough for the finest graphics ([GRAPHICS_FINE]); the PC always is. */
    val strong: Boolean = false,
) {

    data class Values(
        /** Camera speed; 100 is the default. */
        val sensitivityPercent: Int,
        /** Blocks; 0 for the mode's default (72, or 128 in heavy mode). */
        val viewDistance: Int,
        /** The 3D scene's resolution, as a share of the screen's (50-100). */
        val scalePercent: Int,
        val volumePercent: Int,
        /** How much the dark is lifted; 100 is the default. */
        val brightnessPercent: Int,
        /** 0: no limit. */
        val fpsLimit: Int,
        /** The frame rate and other figures in the corner. */
        val showStats: Boolean,
        /** What breaking gives lies on the ground, to walk over (off: straight to the bag). */
        val dropOnBreak: Boolean = false,
        /** Recipes take from the bag before the base's chests (off: chests first). */
        val craftBagFirst: Boolean = false,
        /** First-time tips on screen. */
        val tips: Boolean = true,
        /** Walking into a one-block step climbs it. */
        val autoJump: Boolean = false,
        /** Vertical field of view, in degrees. */
        val fov: Int = 70,
        /** Up and down turned around when looking. */
        val invertLook: Boolean = false,
        /** The interface over the game: 0 normal, 1 large, 2 larger. */
        val hudSize: Int = 0,
        /** "Qualidade gráfica": [GRAPHICS_LIGHT] (as the game has always looked), [GRAPHICS_MEDIUM] (the default: it costs nothing a frame), [GRAPHICS_FINE]. */
        val graphicsQuality: Int = GRAPHICS_MEDIUM,
        /** "Avançado": "Névoa mais densa", 0 as the world has it (the rules'), 1 thicker, 2 thickest; never thinner. */
        val mistMore: Int = 0,
        /** "Brilho das luzes" of the finest graphics, in percent of their own: one of [LIGHT_GLOWS]. */
        val lightGlow: Int = 100,
        /** "Nitidez do ar" of the finest graphics: 0 normal, 1 sharp (a heavier pass). */
        val airSharp: Int = 0,
        /** "Bordas das terras": the land's edges drawn, played together (game/land_draw.c). */
        val landEdges: Boolean = true,
        /** "Botão de falar": on the right of the screen (true) or the left (VoiceTalk.kt). */
        val voiceRight: Boolean = true,
        /** "Me ouvir como outro jogador": alone, each say heard back as another player would hear it (PlayerVoice.kt), to try the voice between players. */
        val voiceEcho: Boolean = false,
        /** Each kind of sound under [volumePercent], in percent (game/shared_io.h, sound_down): ambient, effects, residents, players. */
        val ambientPercent: Int = 100,
        val effectsPercent: Int = 100,
        val residentsPercent: Int = 100,
        val playersPercent: Int = 100,
    )

    fun load(): Values = Values(
        sensitivityPercent = prefs.getInt(KEY_SENSITIVITY, config.lookSensitivityPercent),
        viewDistance = prefs.getInt(KEY_VIEW, 0),
        scalePercent = prefs.getInt(KEY_SCALE, 100),
        volumePercent = prefs.getInt(KEY_VOLUME, 100),
        brightnessPercent = prefs.getInt(KEY_BRIGHTNESS, 100),
        fpsLimit = prefs.getInt(KEY_FPS, config.fpsLimit),
        showStats = prefs.getBoolean(KEY_STATS, true),
        dropOnBreak = prefs.getBoolean(KEY_DROPS, false),
        craftBagFirst = prefs.getBoolean(KEY_CRAFT_BAG, false),
        tips = prefs.getBoolean(KEY_TIPS, true),
        autoJump = prefs.getBoolean(KEY_AUTO_JUMP, false),
        fov = prefs.getInt(KEY_FOV, 70),
        invertLook = prefs.getBoolean(KEY_INVERT, false),
        hudSize = prefs.getInt(KEY_HUD, 0).coerceIn(0, 2),
        graphicsQuality = prefs.getInt(KEY_GRAPHICS, GRAPHICS_MEDIUM).coerceIn(GRAPHICS_LIGHT, GRAPHICS_FINE),
        mistMore = prefs.getInt(KEY_MIST_MORE, 0).coerceIn(0, MIST_MORE_LEVELS - 1),
        lightGlow = prefs.getInt(KEY_LIGHT_GLOW, 100).let { if (it in LIGHT_GLOWS) it else 100 },
        airSharp = prefs.getInt(KEY_AIR_SHARP, 0).coerceIn(0, 1),
        landEdges = prefs.getBoolean(KEY_LAND_EDGES, true),
        voiceRight = prefs.getBoolean(KEY_VOICE_RIGHT, true),
        voiceEcho = prefs.getBoolean(KEY_VOICE_ECHO, false),
        ambientPercent = prefs.getInt(KEY_AMBIENT, 100).coerceIn(0, 100),
        effectsPercent = prefs.getInt(KEY_EFFECTS, 100).coerceIn(0, 100),
        residentsPercent = prefs.getInt(KEY_RESIDENTS, 100).coerceIn(0, 100),
        playersPercent = prefs.getInt(KEY_PLAYERS, 100).coerceIn(0, 100),
    )

    /** Keeps only what differs from [before], so untouched settings keep following the app. */
    fun save(before: Values, after: Values) = prefs.edit {
        if (after.sensitivityPercent != before.sensitivityPercent) putInt(KEY_SENSITIVITY, after.sensitivityPercent)
        if (after.viewDistance != before.viewDistance) putInt(KEY_VIEW, after.viewDistance)
        if (after.scalePercent != before.scalePercent) putInt(KEY_SCALE, after.scalePercent)
        if (after.volumePercent != before.volumePercent) putInt(KEY_VOLUME, after.volumePercent)
        if (after.brightnessPercent != before.brightnessPercent) putInt(KEY_BRIGHTNESS, after.brightnessPercent)
        if (after.fpsLimit != before.fpsLimit) putInt(KEY_FPS, after.fpsLimit)
        if (after.showStats != before.showStats) putBoolean(KEY_STATS, after.showStats)
        if (after.dropOnBreak != before.dropOnBreak) putBoolean(KEY_DROPS, after.dropOnBreak)
        if (after.craftBagFirst != before.craftBagFirst) putBoolean(KEY_CRAFT_BAG, after.craftBagFirst)
        if (after.tips != before.tips) putBoolean(KEY_TIPS, after.tips)
        if (after.autoJump != before.autoJump) putBoolean(KEY_AUTO_JUMP, after.autoJump)
        if (after.fov != before.fov) putInt(KEY_FOV, after.fov)
        if (after.invertLook != before.invertLook) putBoolean(KEY_INVERT, after.invertLook)
        if (after.hudSize != before.hudSize) putInt(KEY_HUD, after.hudSize)
        if (after.graphicsQuality != before.graphicsQuality) putInt(KEY_GRAPHICS, after.graphicsQuality)
        if (after.mistMore != before.mistMore) putInt(KEY_MIST_MORE, after.mistMore)
        if (after.lightGlow != before.lightGlow) putInt(KEY_LIGHT_GLOW, after.lightGlow)
        if (after.airSharp != before.airSharp) putInt(KEY_AIR_SHARP, after.airSharp)
        if (after.landEdges != before.landEdges) putBoolean(KEY_LAND_EDGES, after.landEdges)
        if (after.voiceRight != before.voiceRight) putBoolean(KEY_VOICE_RIGHT, after.voiceRight)
        if (after.voiceEcho != before.voiceEcho) putBoolean(KEY_VOICE_ECHO, after.voiceEcho)
        if (after.ambientPercent != before.ambientPercent) putInt(KEY_AMBIENT, after.ambientPercent)
        if (after.effectsPercent != before.effectsPercent) putInt(KEY_EFFECTS, after.effectsPercent)
        if (after.residentsPercent != before.residentsPercent) putInt(KEY_RESIDENTS, after.residentsPercent)
        if (after.playersPercent != before.playersPercent) putInt(KEY_PLAYERS, after.playersPercent)
    }

    /** The first-time tips already shown (bit n: tip n), the same for every world. */
    var tipsSeen: Int
        get() = prefs.getInt(KEY_TIPS_SEEN, 0)
        set(value) = prefs.edit { putInt(KEY_TIPS_SEEN, value) }

    companion object {
        /** The game's own settings, written only by the game's process (the menu keeps its choices apart, BlocksHomeScreen). */
        const val PREFS = "wardlight"

        val SENSITIVITIES = listOf(50, 75, 100, 150, 200)
        val VIEW_DISTANCES = listOf(0, 48, 72, 96, 128)
        val SCALES = listOf(100, 85, 70, 50)
        val VOLUMES = listOf(0, 25, 50, 75, 100)
        val BRIGHTNESSES = listOf(50, 75, 100, 125, 150)
        val FPS_LIMITS = listOf(30, 45, 60, 0)
        val FOVS = listOf(60, 70, 80, 90, 100)
        val HUD_SIZES = listOf(0, 1, 2)
        const val GRAPHICS_LIGHT = 0
        const val GRAPHICS_MEDIUM = 1
        const val GRAPHICS_FINE = 2
        val GRAPHICS = listOf(GRAPHICS_LIGHT, GRAPHICS_MEDIUM, GRAPHICS_FINE)

        /**
         * Whether a phone is strong enough for the finest graphics: 8 GB of
         * memory or so, and not one the system calls low on memory. The
         * Galaxy M12 (up to 6 GB, a Mali-G52) is not.
         */
        fun strongPhone(totalMemory: Long, lowRam: Boolean) = !lowRam && totalMemory >= 7L * 1024 * 1024 * 1024

        /** How much bigger the interface is drawn for each [Values.hudSize]. */
        fun hudScale(size: Int) = when (size) { 1 -> 1.25f; 2 -> 1.5f; else -> 1f }

        private const val KEY_SENSITIVITY = "settings.sensitivity"
        private const val KEY_VIEW = "settings.view"
        private const val KEY_SCALE = "settings.scale"
        private const val KEY_VOLUME = "settings.volume"
        private const val KEY_BRIGHTNESS = "settings.brightness"
        private const val KEY_FPS = "settings.fps"
        private const val KEY_STATS = "settings.stats"
        private const val KEY_DROPS = "settings.drops"
        private const val KEY_CRAFT_BAG = "settings.craft_bag_first"
        private const val KEY_TIPS = "settings.tips"
        private const val KEY_TIPS_SEEN = "settings.tips_seen"
        private const val KEY_AUTO_JUMP = "settings.auto_jump"
        private const val KEY_FOV = "settings.fov"
        private const val KEY_INVERT = "settings.invert"
        private const val KEY_HUD = "settings.hud"
        private const val KEY_GRAPHICS = "settings.graphics"
        private const val KEY_MIST_MORE = "settings.mist_more"
        private const val KEY_LIGHT_GLOW = "settings.light_glow"
        private const val KEY_AIR_SHARP = "settings.air_sharp"
        private const val KEY_LAND_EDGES = "settings.land_edges"
        private const val KEY_VOICE_RIGHT = "settings.voice_right"
        private const val KEY_VOICE_ECHO = "settings.voice_echo"
        private const val KEY_AMBIENT = "settings.volume_ambient"
        private const val KEY_EFFECTS = "settings.volume_effects"
        private const val KEY_RESIDENTS = "settings.volume_residents"
        private const val KEY_PLAYERS = "settings.volume_players"

        /** "Avançado": how many steps "Névoa mais densa" has, and the glows "Brilho das luzes" offers. */
        const val MIST_MORE_LEVELS = 3
        val LIGHT_GLOWS = listOf(50, 100, 150, 200)

        /** What each of "Avançado" costs, to be said beside it: light, medium or heavy. */
        const val COST_LIGHT = 0
        const val COST_MEDIUM = 1
        const val COST_HEAVY = 2
        const val COST_MIST_MORE = COST_LIGHT
        const val COST_LIGHT_GLOW = COST_LIGHT
        const val COST_AIR_SHARP = COST_HEAVY

        /** [strongPhone] for this phone. */
        fun strongPhone(context: Context): Boolean {
            val am = context.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager ?: return false
            val info = ActivityManager.MemoryInfo().also { am.getMemoryInfo(it) }
            return strongPhone(info.totalMem, am.isLowRamDevice)
        }

        /** The graphics qualities a phone offers: all three on every phone, the M12 too (the author, 22/11); Medium is the default. */
        fun graphicsChoices(): List<Int> = GRAPHICS

        fun of(context: Context, config: BlocksConfig) =
            BlocksSettings(context.getSharedPreferences(PREFS, Context.MODE_PRIVATE), config, strongPhone(context))
    }
}
