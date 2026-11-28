package io.github.paviogames.wardlight

import io.github.paviogames.wardlight.ui.BuildBlock
import io.github.paviogames.wardlight.ui.Things
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** A world's mods in the app's own screens: the game's bytes (mods_view, game/mods_net.c) and a mod's pack.txt. */
class ModThingsTest {
    private val base = BuildBlock.entries.size

    @After
    fun tearDown() = ModThings.clear()

    /** Bytes as mods_view writes them: one block and one food past the game's places, and recipes. */
    private fun view(gameBase: Int = base, recipes: List<ByteArray> = emptyList()): ByteArray {
        val b = ByteBuffer.allocate(9 + 2 * 144 + 4 + recipes.size * 10).order(ByteOrder.LITTLE_ENDIAN)
        b.put(1).putInt(gameBase).putInt(2)
        fun thing(number: Int, name: String, label: String, labelPt: String, color: Long, accent: Long, kind: Int) {
            b.putInt(number)
            for ((text, size) in listOf(name to 32, label to 48, labelPt to 48)) {
                val raw = text.toByteArray()
                b.put(raw)
                repeat(size - raw.size) { b.put(0) }
            }
            b.putInt(color.toInt()).putInt(accent.toInt()).putInt(kind)
        }
        thing(33, "glow_stone", "Glowing stone", "Pedra brilhante", 0xFFE0C860, 0xFF8A6A20, 0)
        thing(90, "roasted_berries", "Roasted berries", "", 0xFF8A2A3A, 0, 3)
        b.putInt(recipes.size)
        recipes.forEach { b.put(it) }
        return b.array()
    }

    private fun recipe(vararg v: Int) = ByteArray(10) { v[it].toByte() }

    @Test
    fun readsTheModsThingsAndRecipes() {
        val glow = base
        val berries = base + 1
        val made = recipe(BuildBlock.STONE.ordinal, BuildBlock.LAMP.ordinal, 2, 1, glow, 2, -1, BuildBlock.PICK.ordinal, 0, -1)
        val cooked = recipe(BuildBlock.BERRIES.ordinal, -1, 3, 0, berries, 1, BuildBlock.CAMPFIRE.ordinal, -1, 0, -1)
        val wrong = recipe(BuildBlock.STONE.ordinal, -1, 1, 0, base + 7, 1, -1, -1, 0, -1) // makes what is not in the palette
        assertTrue(ModThings.read(view(recipes = listOf(made, cooked, wrong)), base))
        assertEquals(listOf("glow_stone", "roasted_berries"), ModThings.things.map { it.name })
        assertEquals("Pedra brilhante", ModThings.things[0].labelPt)
        assertEquals("Roasted berries", ModThings.things[1].labelPt) // no Portuguese label: the English one
        assertEquals(0xFFE0C860, ModThings.things[0].color)
        // The screens see them past the game's own places.
        assertEquals(base + 2, Things.count)
        assertEquals(BuildBlock.Kind.BLOCK, Things.kind(glow))
        assertEquals(BuildBlock.Kind.FOOD, Things.kind(berries))
        assertTrue(Things.usable(glow) && Things.usable(berries) && Things.exists(berries) && !Things.exists(base + 2))
        assertNull(Things.block(glow))
        // The recipes are the game's as the mods left them; one that does not hold together is left out.
        val shown = Craftable.shown
        assertEquals(2, shown.size)
        assertEquals(Craftable(listOf(BuildBlock.STONE.ordinal to 2, BuildBlock.LAMP.ordinal to 1), glow, 2, -1, BuildBlock.PICK.ordinal), shown[0])
        assertEquals(BuildBlock.CAMPFIRE, shown[1].stationBlock)
        val counts = MutableList(64) { 0 }.apply { this[BuildBlock.BERRIES.ordinal] = 3 }
        assertTrue(shown[1].canMake(counts, BlocksStats.NEAR_CAMPFIRE))
        assertFalse(shown[1].canMake(counts, 0))
        assertFalse(shown[0].canMake(counts, 0))
    }

    @Test
    fun refusesWhatDoesNotHoldTogether() {
        assertFalse(ModThings.read(view(gameBase = base - 1), base)) // another game's palette
        assertFalse(ModThings.read(view().copyOf(20), base)) // cut short
        assertFalse(ModThings.read(byteArrayOf(2, 0, 0, 0, 0, 0, 0, 0, 0), base)) // another layout
        assertEquals(0, ModThings.things.size)
        assertEquals(BlocksRecipes.ALL.map(Craftable::of), Craftable.shown) // as without mods
    }

    @Test
    fun theGamesOwnRecipesAreTheSameByPlace() {
        for (r in BlocksRecipes.ALL) {
            val c = Craftable.of(r)
            assertEquals(r.output.ordinal, c.output)
            assertEquals(r.inputs.map { it.first.ordinal to it.second }, c.inputs)
            val counts = List(64) { 99 }
            assertEquals(r.canMake(counts, -1), c.canMake(counts, -1))
            assertEquals(r.canMake(counts, 0), c.canMake(counts, 0))
        }
    }

    @Test
    fun aModAsksForTheAppsScreens() {
        val dir = Files.createTempDirectory("blocks-mods").toFile()
        try {
            val mods = BlocksMods(BlocksWorld("w1", "World", 8, 1, 0L, File(dir, "w1.hpw")))
            assertFalse(mods.wantsAppScreens()) // no mods
            fun mod(name: String, packTxt: String?) {
                val folder = File(mods.directory, name).apply { mkdirs() }
                if (packTxt != null) File(folder, "pack.txt").writeText(packTxt)
            }
            mod("a", "name = A\nscreens = app\n")
            assertTrue(mods.wantsAppScreens())
            mod("b", "name = B\n") // says nothing: the game's own screens, as before
            assertFalse(mods.wantsAppScreens())
            mod("b", "screens = game\n")
            assertFalse(mods.wantsAppScreens())
            mod("b", "screens =  app \n")
            assertTrue(mods.wantsAppScreens())
            mod("c", null)
            assertFalse(mods.wantsAppScreens())
        } finally {
            dir.deleteRecursively()
        }
    }
}
