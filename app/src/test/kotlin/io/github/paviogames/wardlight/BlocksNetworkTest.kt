package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Random

class BlocksNetworkTest {
    @Test
    fun anAddressIsAHostAndMaybeAPort() {
        assertEquals("192.168.0.12", BlocksNetwork.cleanAddress(" 192.168.0.12 "))
        assertEquals("192.168.0.12:24910", BlocksNetwork.cleanAddress("192.168.0.12:24910"))
        assertEquals("ana-pc.local:7", BlocksNetwork.cleanAddress("ana-pc.local:0007"))
        assertEquals("10.0.0.2", BlocksNetwork.cleanAddress("wardlight://10.0.0.2/"))
    }

    @Test
    fun whatIsNotAnAddressIsRefused() {
        for (bad in listOf("", "   ", "a b", "192.168.0.12:", "192.168.0.12:0", "192.168.0.12:70000", "host:port", ":80",
            "a..b", ".a", "-a", "a.", "a;rm", "a/b", "é.local", "x".repeat(81), "1.2.3.4:123456")) {
            assertNull(bad, BlocksNetwork.cleanAddress(bad))
        }
    }

    @Test
    fun anInviteCodeNamesAnAddressAsTheGameDoes() {
        // The same two as game/tests/test_game.c prints (test_invites).
        assertEquals("1G58-0066-2KQE", BlocksNetwork.inviteCode("192.168.0.12", 24910))
        assertEquals("0S35-CSKG-00BN", BlocksNetwork.inviteCode("100.101.102.103", 1))
        assertEquals("192.168.0.12:24910", BlocksNetwork.readInvite("1G58-0066-2KQE"))
        assertEquals("192.168.0.12:24910", BlocksNetwork.readInvite(" lg58 oo66 2kqe "))
        assertEquals("192.168.0.12:24910", BlocksNetwork.cleanAddress("1g580066 2kqe"))
        val random = Random(3)
        repeat(500) {
            val address = List(4) { random.nextInt(256) }.joinToString(".")
            val port = 1 + random.nextInt(65535)
            val code = BlocksNetwork.inviteCode(address, port)!!
            assertEquals("$address:$port", BlocksNetwork.readInvite(code))
            // One symbol wrong is caught.
            val at = listOf(0, 1, 2, 3, 5, 6, 7, 8, 10, 11, 12, 13)[random.nextInt(12)]
            val wrong = code.replaceRange(at, at + 1, if (code[at] == 'Z') "Y" else "Z")
            assertNull(wrong, BlocksNetwork.readInvite(wrong))
        }
        for (bad in listOf("", "192.168.0.12", "ZZZZ-ZZZZ-ZZZZ", "0000-0000-000", "0000-0000-0000-0", "ana-pc.local")) {
            assertNull(bad, BlocksNetwork.readInvite(bad))
        }
        for (bad in listOf("192.168.0", "192.168.0.256", "192.168.0.12x", "ana-pc.local", "1.2.3.4.5", "1..2.3")) {
            assertNull(bad, BlocksNetwork.inviteCode(bad))
        }
        assertNull(BlocksNetwork.inviteCode("192.168.0.12", 0))
        assertNull(BlocksNetwork.inviteCode("192.168.0.12", 65536))
    }

    @Test
    fun addressesOthersCanReachAreListed() {
        fun at(a: String) = java.net.InetAddress.getByName(a) as java.net.Inet4Address
        for (yes in listOf("192.168.0.12", "10.0.0.7", "172.16.4.4", "100.64.0.1", "100.101.102.103", "100.127.255.254")) {
            assertTrue(yes, BlocksNetwork.joinable(at(yes)))
        }
        for (no in listOf("8.8.8.8", "100.63.0.1", "100.128.0.1", "127.0.0.1", "169.254.1.1")) {
            assertTrue(no, !BlocksNetwork.joinable(at(no)))
        }
    }

    @Test
    fun aPasswordFitsWhatTheGameTakes() {
        assertEquals("lanterna azul", BlocksNetwork.cleanPassword("lanterna azul"))
        assertEquals("ab", BlocksNetwork.cleanPassword("a\nb\u0007"))
        assertEquals("", BlocksNetwork.cleanPassword(""))
        assertEquals(64, BlocksNetwork.cleanPassword("x".repeat(200)).length)
        // Two bytes a letter: 32 of them, never half of one.
        assertEquals("é".repeat(32), BlocksNetwork.cleanPassword("é".repeat(40)))
        assertEquals("x" + "é".repeat(31), BlocksNetwork.cleanPassword("x" + "é".repeat(40)))
        val secret = java.io.File("../game/secret.c").readText()
        assertTrue(secret.contains("#define SECRET_MAX_PASSWORD ${BlocksNetwork.MAX_PASSWORD}\n"))
    }

    @Test
    fun aLineToTheOthersFitsWhatTheGameTakes() {
        assertEquals("vem cá", BlocksNetwork.cleanChat("  vem cá \n"))
        assertEquals("ab ", BlocksNetwork.cleanChat("a\tb ", trim = false))
        assertEquals(120, BlocksNetwork.cleanChat("x".repeat(500)).length)
        assertEquals("é".repeat(60), BlocksNetwork.cleanChat("é".repeat(80)))
        assertEquals("", BlocksNetwork.cleanChat(" \u0001 "))
        val net = java.io.File("../game/net.c").readText()
        assertTrue(net.contains("#define CHAT_TEXT ${BlocksNetwork.MAX_CHAT + 1} "))
    }

    @Test
    fun thePortIsTheGames() {
        val net = java.io.File("../game/net.c").readText()
        assertTrue(net.contains("#define NET_PORT ${BlocksNetwork.PORT}\n"))
    }

    @Test
    fun aPlayersNumberIsPositiveAndGoesToTheGame() {
        val random = Random(7)
        val ids = List(200) { BlocksProfile.newId(random) }
        assertTrue(ids.all { it > 0 })
        assertEquals(ids.size, ids.toSet().size)
        // A generator that starts with nothing still gives somebody.
        val zeroFirst = object : Random() {
            var calls = 0
            override fun nextLong(): Long = if (calls++ == 0) 0L else Long.MIN_VALUE + 5
        }
        assertEquals(5L, BlocksProfile.newId(zeroFirst))

        val env = BlocksProfile.environment("  Ana  ", "m", 42)
        assertEquals("42", env["WARDLIGHT_PLAYER_ID"])
        assertEquals("Ana", env["WARDLIGHT_PLAYER_NAME"])
        assertEquals("m", env["WARDLIGHT_VOICE"])
        assertNull(BlocksProfile.environment("Ana", "f").get("WARDLIGHT_PLAYER_ID"))
        assertNotEquals("0", BlocksProfile.environment("Ana", "f", 1)["WARDLIGHT_PLAYER_ID"])
    }
}
