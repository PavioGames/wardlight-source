package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The graphics quality setting: what each phone offers, and what the game reads. */
class BlocksGraphicsTest {
    private val gb = 1024L * 1024 * 1024

    @Test
    fun everyPhoneOffersTheFinest() {
        assertFalse(BlocksSettings.strongPhone(4 * gb, false)) // a Galaxy M12
        assertFalse(BlocksSettings.strongPhone(6 * gb, false)) // its largest
        assertFalse(BlocksSettings.strongPhone(12 * gb, true)) // the system says it is low on memory
        assertTrue(BlocksSettings.strongPhone(8 * gb - 600L * 1024 * 1024, false)) // 8 GB, as the system reports it
        // Every phone offers all three, the M12 too: the finest is a choice there, never the default.
        assertEquals(listOf(0, 1, 2), BlocksSettings.graphicsChoices())
    }

    @Test
    fun mediumIsTheDefaultOnEveryPhone() {
        // It costs nothing a frame (the mesh only), so the Galaxy M12 has it too.
        assertEquals(BlocksSettings.GRAPHICS_MEDIUM, BlocksSettings.Values(100, 0, 100, 100, 100, 0, true).graphicsQuality)
        val settings = java.io.File("src/main/kotlin/io/github/paviogames/wardlight/BlocksSettings.kt").readText()
        assertTrue(settings.contains("prefs.getInt(KEY_GRAPHICS, GRAPHICS_MEDIUM)"))
    }

    @Test
    fun theNumbersAreTheGames() {
        val mesh = java.io.File("../game/mesh.c").readText()
        assertTrue(mesh.contains("enum { GRAPHICS_LIGHT, GRAPHICS_MEDIUM, GRAPHICS_FINE, GRAPHICS_LEVELS };"))
        assertEquals(listOf(BlocksSettings.GRAPHICS_LIGHT, BlocksSettings.GRAPHICS_MEDIUM, BlocksSettings.GRAPHICS_FINE), listOf(0, 1, 2))
        val io = java.io.File("../game/blocks.c").readText()
        val session = java.io.File("src/main/kotlin/io/github/paviogames/wardlight/BlocksSession.kt").readText()
        assertTrue(io.contains("__builtin_offsetof(SharedIo, graphics_quality) == 880"))
        assertTrue(session.contains("const val OFF_GRAPHICS = 880"))
        // "Avançado": the same bytes on both sides.
        assertTrue(io.contains("__builtin_offsetof(SharedIo, mist_more) == 884") && session.contains("const val OFF_MIST_MORE = 884"))
        assertTrue(io.contains("__builtin_offsetof(SharedIo, light_glow) == 888") && session.contains("const val OFF_LIGHT_GLOW = 888"))
        assertTrue(io.contains("__builtin_offsetof(SharedIo, air_sharp) == 892") && session.contains("const val OFF_AIR_SHARP = 892"))
    }

    @Test
    fun theAdvancedLookOnlyAddsAndSaysWhatItCosts() {
        val v = BlocksSettings.Values(100, 0, 100, 100, 100, 0, true)
        assertEquals(0, v.mistMore) // as the world has it
        assertEquals(100, v.lightGlow)
        assertEquals(0, v.airSharp)
        assertEquals(listOf(50, 100, 150, 200), BlocksSettings.LIGHT_GLOWS)
        assertEquals(BlocksSettings.COST_LIGHT, BlocksSettings.COST_MIST_MORE)
        assertEquals(BlocksSettings.COST_HEAVY, BlocksSettings.COST_AIR_SHARP)
        val settings = java.io.File("src/main/kotlin/io/github/paviogames/wardlight/BlocksSettings.kt").readText()
        assertTrue(settings.contains("prefs.getInt(KEY_MIST_MORE, 0).coerceIn(0, MIST_MORE_LEVELS - 1)")) // never below the rules' mist
    }
}
