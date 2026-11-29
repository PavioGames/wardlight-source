package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The build mode's view as game/blocks.c (build_show, version 3) tells it, the notebook's tags and its instructions. */
class BuildViewTest {
    private val tag = 48
    private val name = 24

    private fun entry(b: ByteBuffer, plan: String, sx: Int, tab: Int, tagged: String) {
        val at = b.position()
        b.put(plan.toByteArray()); b.position(at + name)
        b.putShort(sx.toShort()); b.putShort(1); b.putShort(1)
        b.put(tab.toByte())
        val t = b.position()
        b.put(tagged.toByteArray()); b.position(t + tag)
    }

    private val offer = 24 + name + 6
    private val village = 32

    private fun view(): ByteArray {
        val b = ByteBuffer.allocate(15 + tag + 3 * (name + 7 + tag) + offer + 1 + 3 * (1 + village)).order(ByteOrder.LITTLE_ENDIAN)
        b.put(3); b.put((1 or 32).toByte()); b.put(3); b.put(0); b.put(3); b.put(6); b.putShort(9)
        b.putShort(0); b.putShort(0); b.putShort(0)
        b.put(1)
        b.put("metal".toByteArray()); b.position(15 + tag)
        entry(b, "Casa", 5, BuildView.TAB_BUILDINGS, "")
        entry(b, "Cano", 1, BuildView.TAB_OBJECTS, "metal/cano")
        entry(b, "Motor", 2, BuildView.TAB_OBJECTS, "metal/motor/pequeno")
        b.position(b.position() + offer) // no plan offered
        b.put((1 or 4).toByte()) // taught: cooking and smithing
        val at = b.position()
        b.put(at, 6.toByte()) // the cook: the sixth drawn name
        "Vila Nova".toByteArray().forEachIndexed { k, c -> b.put(at + 1 + k, c) }
        b.put(at + 2 * (1 + village), 0.toByte()) // the smith: no one living remembers
        return b.array()
    }

    @Test
    fun readsTheNotebookWithTabsAndTags() {
        val v = BuildView.parse(view())
        assertTrue(v.open && v.profile)
        assertEquals(BuildView.TAB_OBJECTS, v.tab)
        assertEquals("metal", v.tag)
        assertEquals(listOf("Casa", "Cano", "Motor"), v.plans.map { it.name })
        assertEquals("metal/motor/pequeno", v.plans[2].tag)
        assertEquals(listOf("Cano", "Motor"), v.plansIn(BuildView.TAB_OBJECTS, "metal").map { it.name })
        assertEquals(listOf("metal/cano", "metal/motor"), v.tagsBelow(BuildView.TAB_OBJECTS, "metal"))
        assertEquals(listOf("metal"), v.tagsBelow(BuildView.TAB_OBJECTS, ""))
        assertEquals(listOf("Casa"), v.plansIn(BuildView.TAB_BUILDINGS, "").map { it.name })
    }

    @Test
    fun readsWhatResidentsTaught() {
        val v = BuildView.parse(view())
        assertEquals(
            listOf(BuildView.Taught(BuildView.CRAFT_COOK, 6, "Vila Nova"), BuildView.Taught(BuildView.CRAFT_SMITH, 0, "")),
            v.taught,
        )
        val lines = listOf("craft_heat|Too cold.", "teach_cook|Over the fire, never in it.", "teach_cook|Another.")
        assertEquals("Over the fire, never in it.", BuildView.taughtText(lines, "teach_cook"))
        assertEquals("", BuildView.taughtText(lines, "teach_glass"))
    }

    @Test
    fun anOlderViewIsNone() {
        val old = view().also { it[0] = 2 }
        assertEquals(BuildView.EMPTY, BuildView.parse(old))
    }

    @Test
    fun tagsAreCleanedAsTheGameKeepsThem() {
        assertEquals("metal/cano", BuildView.cleanTag(" metal / / cano/"))
        assertEquals("a/b/c/d", BuildView.cleanTag("a/b/c/d/e"))
        assertTrue(BuildView.under("metal/cano", "metal") && !BuildView.under("metalurgia", "metal"))
        assertEquals("m3:1:objeto/metal", BuildView.move(3, 1, "objeto/metal"))
    }
}
