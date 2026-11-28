package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class BlocksPacksTest {
    /** A view as the game writes it (net_packs_view, game/net.c). */
    private fun view(vararg packs: Triple<String, String, Int>, shown: Int = 0, locked: Int = 0, state: Int = 0, role: Int = 2, asked: Int = 0, resolution: Int = 32): ByteArray {
        val out = ByteArray(BlocksPacks.HEAD + packs.size * BlocksPacks.ENTRY)
        out[0] = BlocksPacks.VERSION.toByte()
        out[1] = packs.size.toByte()
        out[2] = shown.toByte()
        out[3] = locked.toByte()
        out[4] = state.toByte()
        out[5] = role.toByte()
        out[6] = asked.toByte()
        packs.forEachIndexed { i, (name, author, textures) ->
            val at = BlocksPacks.HEAD + i * BlocksPacks.ENTRY
            name.toByteArray().copyInto(out, at)
            author.toByteArray().copyInto(out, at + BlocksPacks.NAME_BYTES)
            out[at + 96] = (textures and 0xff).toByte()
            out[at + 97] = (textures shr 8).toByte()
            out[at + 98] = (resolution and 0xff).toByte()
            out[at + 99] = (resolution shr 8).toByte()
        }
        return out
    }

    @Test
    fun theListAsTheGameTellsIt() {
        val v = BlocksPacks.read(view(Triple("Pedra escura", "Bia", 2), Triple("Claro", "", 300), shown = 2, asked = 2))
        assertEquals(listOf(BlocksPacks.Pack(1, "Pedra escura", "Bia", 2, 32), BlocksPacks.Pack(2, "Claro", "", 300, 32)), v.packs)
        assertEquals(2, v.shown)
        assertTrue(v.canChoose)
        assertFalse(v.coming || v.refused)
    }

    @Test
    fun aLockedPackIsChosenOnlyByTheHost() {
        val one = Triple("Pedra", "Bia", 2)
        assertFalse(BlocksPacks.read(view(one, shown = 1, locked = 1)).canChoose)
        assertTrue(BlocksPacks.read(view(one, shown = 1, locked = 1, role = BlocksPacks.HOST)).canChoose)
        assertTrue(BlocksPacks.read(view(one, state = 1)).coming)
        assertTrue(BlocksPacks.read(view(one, state = 2)).refused)
    }

    @Test
    fun whatDoesNotFitReadsAsNoPacks() {
        assertEquals(BlocksPacks.View(), BlocksPacks.read(null))
        assertEquals(BlocksPacks.View(), BlocksPacks.read(ByteArray(3)))
        val cut = view(Triple("a", "b", 1), Triple("c", "d", 1)).copyOf(BlocksPacks.HEAD + BlocksPacks.ENTRY)
        assertEquals(BlocksPacks.View(), BlocksPacks.read(cut))
        val wrong = view(Triple("a", "b", 1))
        wrong[0] = 1 // another layout (the one before resolutions)
        assertEquals(BlocksPacks.View(), BlocksPacks.read(wrong))
        val far = view(Triple("a", "b", 1), shown = 9, locked = 9)
        assertEquals(0, BlocksPacks.read(far).shown)
        assertEquals(0, BlocksPacks.read(far).locked)
    }

    @Test
    fun askingMatchesTheGame() {
        assertEquals(0, BlocksPacks.ask(0, lock = true)) // the game's own textures are never locked
        assertEquals(3, BlocksPacks.ask(3))
        assertEquals(3 + BlocksPacks.ASK_LOCK, BlocksPacks.ask(3, lock = true))
        val game = File("../game")
        val net = File(game, "net.c").readText()
        assertTrue(net.contains("#define TEXPACK_ASK_LOCK ${BlocksPacks.ASK_LOCK}\n"))
        assertTrue(net.contains("#define PACKS_VIEW_HEAD ${BlocksPacks.HEAD}\n"))
        assertTrue(File(game, "texpacks.c").readText().contains("#define MAX_TEXTURE_PACKS ${BlocksPacks.MOST}\n"))
        assertTrue(net.contains("sizeof(NetPackEntry) == ${BlocksPacks.ENTRY} "))
        assertTrue(net.contains("out[0] = ${BlocksPacks.VERSION};"))
        val io = File(game, "shared_io.h").readText()
        val session = File("src/main/kotlin/io/github/paviogames/wardlight/BlocksSession.kt").readText()
        for ((field, name) in listOf("pack_asks" to "OFF_PACK_ASKS", "pack_ask" to "OFF_PACK_ASK", "packs_told" to "OFF_PACKS_TOLD")) {
            val at = Regex("offsetof\\(SharedIo, $field\\) == (\\d+)").find(io)?.groupValues?.get(1)
            assertTrue("$field in shared_io.h", at != null && Regex("const val $name = $at\\b").containsMatchIn(session))
        }
    }
}
