package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The build mode's view as game/blocks.c (build_show, version 2) tells it, and the notebook's tags. */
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

    private fun view(): ByteArray {
        val b = ByteBuffer.allocate(15 + tag + 3 * (name + 7 + tag)).order(ByteOrder.LITTLE_ENDIAN)
        b.put(2); b.put((1 or 32).toByte()); b.put(3); b.put(0); b.put(3); b.put(6); b.putShort(9)
        b.putShort(0); b.putShort(0); b.putShort(0)
        b.put(1)
        b.put("metal".toByteArray()); b.position(15 + tag)
        entry(b, "Casa", 5, BuildView.TAB_BUILDINGS, "")
        entry(b, "Cano", 1, BuildView.TAB_OBJECTS, "metal/cano")
        entry(b, "Motor", 2, BuildView.TAB_OBJECTS, "metal/motor/pequeno")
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
    fun anOlderViewIsNone() {
        val old = view().also { it[0] = 1 }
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
