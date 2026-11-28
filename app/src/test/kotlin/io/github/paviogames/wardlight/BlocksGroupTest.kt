package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BlocksGroupTest {
    /** A view as the game writes it (group_show, game/blocks.c): flags, staying, name, for each seat. */
    private fun view(vararg seats: Triple<Int, Boolean, String>, size: Int = 8): ByteArray {
        val out = ByteArray(size * BlocksGroup.ENTRY)
        seats.forEachIndexed { seat, (flags, stays, name) ->
            val at = seat * BlocksGroup.ENTRY
            out[at] = flags.toByte()
            out[at + 1] = if (stays) 1 else 0
            val b = name.toByteArray(Charsets.UTF_8)
            b.copyInto(out, at + 2, 0, minOf(b.size, BlocksGroup.NAME_BYTES))
        }
        return out
    }

    private fun seat(flags: Int, name: String, stays: Boolean = false) = Triple(flags, stays, name)

    @Test
    fun namesAreTextOnly() {
        val p = BlocksGroup.PLAYS
        val bytes = view(seat(p, "Bia"), seat(p, ""), seat(p, ""), seat(p, ""), seat(p, "Caçador"))
        bytes[1 * BlocksGroup.ENTRY + 2] = 7 // a control character
        bytes[1 * BlocksGroup.ENTRY + 3] = 'x'.code.toByte()
        bytes[2 * BlocksGroup.ENTRY + 2] = 0xC3.toByte() // half a letter
        for (i in 0 until BlocksGroup.NAME_BYTES) bytes[3 * BlocksGroup.ENTRY + 2 + i] = 'z'.code.toByte() // no ending zero
        val n = BlocksGroup.members(bytes).map { it.name }
        assertEquals(listOf("Bia", "x", "?", "z".repeat(BlocksGroup.NAME_BYTES - 1), "Caçador"), n)
        assertEquals(emptyList<BlocksGroup.Member>(), BlocksGroup.members(null))
        assertEquals(emptyList<BlocksGroup.Member>(), BlocksGroup.members(ByteArray(5))) // not a whole seat
    }

    @Test
    fun membersAsTheGameSeesThem() {
        val v = view(
            seat(BlocksGroup.PLAYS or BlocksGroup.YOU or BlocksGroup.LEADS, "Ana"),
            seat(0, ""),
            seat(BlocksGroup.PLAYS or BlocksGroup.WITH_YOU, "Bia"),
            seat(BlocksGroup.PLAYS or BlocksGroup.INVITABLE, "Caco"),
            seat(BlocksGroup.PLAYS or BlocksGroup.WAITING, ""),
            seat(BlocksGroup.PLAYS or BlocksGroup.OTHER or BlocksGroup.LEADS, "Eva"),
        )
        val m = BlocksGroup.members(v)
        assertEquals(listOf(0, 2, 3, 4, 5), m.map { it.seat })
        assertEquals("?", m[3].name) // a name not told yet
        assertTrue(m[0].isYou && m[0].leads && !m[0].invitable)
        assertTrue(m[1].withYou && m[2].invitable && m[3].waiting && m[4].inOtherGroup && m[4].leads)
        assertTrue(BlocksGroup.inGroup(m))
        assertNull(BlocksGroup.inviter(m))
        val asked = BlocksGroup.members(view(seat(BlocksGroup.PLAYS or BlocksGroup.YOU, "Ana"), seat(BlocksGroup.PLAYS or BlocksGroup.ASKS_YOU or BlocksGroup.LEADS, "Bia")))
        assertEquals("Bia", BlocksGroup.inviter(asked)?.name)
        assertFalse(BlocksGroup.inGroup(asked))
    }

    @Test
    fun manySeats() {
        // A server of many: the hundredth seat is read like the first.
        val seats = Array(128) { seat(if (it == 0) BlocksGroup.PLAYS or BlocksGroup.YOU else if (it == 99) BlocksGroup.PLAYS or BlocksGroup.INVITABLE else 0, if (it == 99) "Zé 2" else "") }
        val m = BlocksGroup.members(view(*seats, size = 128))
        assertEquals(listOf(0, 99), m.map { it.seat })
        assertEquals("Zé 2", m[1].name)
        assertEquals(1 or (99 shl 8), BlocksGroup.ask(BlocksGroup.ASK_INVITE, m[1].seat))
    }

    @Test
    fun whoStays() {
        val lead = BlocksGroup.PLAYS or BlocksGroup.YOU or BlocksGroup.LEADS
        val with = BlocksGroup.PLAYS or BlocksGroup.WITH_YOU
        val none = BlocksGroup.members(view(seat(lead, "Ana"), seat(with, "Bia"), seat(with, "Caco")))
        assertFalse(none.any { it.stays } || BlocksGroup.youStay(none))
        val biaStays = BlocksGroup.members(view(seat(lead, "Ana"), seat(with, "Bia", true), seat(with, "Caco")))
        assertTrue(biaStays[1].stays && !biaStays[0].stays && !biaStays[2].stays && !BlocksGroup.youStay(biaStays))
        val iStay = BlocksGroup.members(view(seat(lead, "Ana", true), seat(with, "Bia"), seat(with, "Caco")))
        assertTrue(BlocksGroup.youStay(iStay))
        assertEquals(5, BlocksGroup.ask(BlocksGroup.ASK_STAY))
        assertEquals(6, BlocksGroup.ask(BlocksGroup.ASK_GO))
    }

    @Test
    fun asksAsTheGameReadsThem() {
        assertEquals(1 or (3 shl 8), BlocksGroup.ask(BlocksGroup.ASK_INVITE, 3))
        assertEquals(4, BlocksGroup.ask(BlocksGroup.ASK_LEAVE))
        assertEquals(1 or (0xff shl 8), BlocksGroup.ask(BlocksGroup.ASK_INVITE, -1)) // a seat the game turns down
    }
}
