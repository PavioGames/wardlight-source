package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class BlocksDiscoveryTest {
    private fun note(
        version: Int = BlocksDiscovery.PROTOCOL,
        port: Int = 24910,
        players: Int = 2,
        limit: Int = 4,
        flags: Int = 1,
        world: ByteArray = "Vale Azul".toByteArray(),
        host: ByteArray = "Caco".toByteArray(),
    ): ByteArray {
        val b = ByteBuffer.allocate(BlocksDiscovery.NOTE_SIZE).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(0x4E414C57).putInt(version).putInt(12345).putShort(port.toShort())
        b.put(players.toByte()).put(limit.toByte()).put(flags.toByte())
        b.position(20)
        b.put(world.copyOf(32))
        b.put(host.copyOf(24))
        return b.array()
    }

    @Test
    fun aNoteIsReadAsTheGameWritesIt() {
        val g = BlocksDiscovery.read(note(), BlocksDiscovery.NOTE_SIZE, "192.168.0.12")
        assertNotNull(g)
        assertEquals("192.168.0.12:24910", g!!.address)
        assertEquals("Vale Azul", g.world)
        assertEquals("Caco", g.host)
        assertEquals(2, g.players)
        assertEquals(4, g.limit)
        assertTrue(g.password)
        assertTrue(g.sameProtocol)
        assertFalse(BlocksDiscovery.read(note(version = 1), 76, "10.0.0.7")!!.sameProtocol)
        assertFalse(BlocksDiscovery.read(note(flags = 0xFE), 76, "10.0.0.7")!!.password)
    }

    @Test
    fun whatIsNotANoteIsRefused() {
        assertNull(BlocksDiscovery.read(note(), 75, "10.0.0.7"))
        assertNull(BlocksDiscovery.read(note().copyOf(77), 77, "10.0.0.7"))
        assertNull(BlocksDiscovery.read(note().also { it[0] = 0 }, 76, "10.0.0.7"))
        assertNull(BlocksDiscovery.read(note(players = 5), 76, "10.0.0.7"))
        assertNull(BlocksDiscovery.read(note(port = 0), 76, "10.0.0.7"))
        assertNull(BlocksDiscovery.read(note(limit = 0, players = 0), 76, "10.0.0.7"))
    }

    @Test
    fun aServerOfMany() {
        // A dedicated server may take up to 128 (and says so in a byte).
        val g = BlocksDiscovery.read(note(limit = 128, players = 100), 76, "10.0.0.7")
        assertEquals(128, g?.limit)
        assertEquals(100, g?.players)
    }

    @Test
    fun wordsAreCleaned() {
        val g = BlocksDiscovery.read(
            note(world = ByteArray(40) { 'w'.code.toByte() }, host = "Ca\nco\u0007".toByteArray() + byteArrayOf(0xC3.toByte())),
            76,
            "10.0.0.7",
        )!!
        assertEquals(32, g.world.length) // no ending zero: the room is the limit
        assertEquals("Caco", g.host) // no controls, no half a letter
    }

    @Test
    fun theNumbersAreTheGames() {
        val lan = java.io.File("../game/lan.c").readText()
        assertTrue(lan.contains("#define LAN_PORT ${BlocksDiscovery.PORT} "))
        assertTrue(lan.contains("sizeof(LanNote) == ${BlocksDiscovery.NOTE_SIZE}"))
        val net = java.io.File("../game/net.c").readText()
        assertTrue(net.contains("#define NET_VERSION ${BlocksDiscovery.PROTOCOL}\n"))
    }
}
