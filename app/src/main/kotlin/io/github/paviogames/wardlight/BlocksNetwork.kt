package io.github.paviogames.wardlight

import java.net.Inet4Address
import java.net.NetworkInterface

/**
 * Playing together (game/net.c): one game holds the world and the others
 * join it by its address, or by an invite code that names it. The game
 * does the talking; here are only what a player types and the addresses
 * this device has.
 */
object BlocksNetwork {
    /** The port a hosting game listens on (NET_PORT in game/net.c). */
    const val PORT = 24910

    /** How many play at once in a world a phone hosts, the host among them. */
    const val HOST_PLAYERS = 4

    /**
     * An address as the game takes it, "host" or "host:port", or null when
     * [text] cannot be one: an invite code, or a name or numbers with dots
     * and a port from 1 to 65535.
     */
    fun cleanAddress(text: String): String? {
        readInvite(text)?.let { return it }
        val t = text.trim().removePrefix("wardlight://").trimEnd('/')
        if (t.isEmpty() || t.length > 80) return null
        val host = t.substringBeforeLast(':', t)
        val port = if (t.contains(':')) t.substringAfterLast(':') else null
        if (host.isEmpty() || !host.all { it.isLetterOrDigit() && it.code < 128 || it == '.' || it == '-' }) return null
        if (host.startsWith('.') || host.startsWith('-') || host.endsWith('.') || host.contains("..")) return null
        if (port != null && (port.length > 5 || port.toIntOrNull()?.let { it in 1..65535 } != true)) return null
        return if (port == null) host else "$host:${port.toInt()}"
    }

    /** The most bytes a game's password has (SECRET_MAX_PASSWORD in game/secret.c). */
    const val MAX_PASSWORD = 64

    /**
     * A password as the game takes it: no line breaks or other control
     * characters, and at most [MAX_PASSWORD] bytes, never cut in the
     * middle of a letter.
     */
    fun cleanPassword(text: String): String {
        val out = StringBuilder()
        var bytes = 0
        var i = 0
        while (i < text.length) {
            val cp = text.codePointAt(i)
            i += Character.charCount(cp)
            if (cp < 32 || cp == 127) continue
            val size = String(Character.toChars(cp)).toByteArray(Charsets.UTF_8).size
            if (bytes + size > MAX_PASSWORD) break
            out.appendCodePoint(cp)
            bytes += size
        }
        return out.toString()
    }

    /** The most bytes a line written to the other players has (CHAT_TEXT - 1 in game/net.c). */
    const val MAX_CHAT = 120

    /**
     * A line as the game takes it: no control characters, at most
     * [MAX_CHAT] bytes and never half a letter; with [trim], no spaces at
     * the ends. The host cleans it again: this only keeps the field honest.
     */
    fun cleanChat(text: String, trim: Boolean = true): String {
        val out = StringBuilder()
        var bytes = 0
        var i = 0
        while (i < text.length) {
            val cp = text.codePointAt(i)
            i += Character.charCount(cp)
            if (cp < 32 || cp == 127 || cp in 0x80..0x9F) continue
            val size = String(Character.toChars(cp)).toByteArray(Charsets.UTF_8).size
            if (bytes + size > MAX_CHAT) break
            out.appendCodePoint(cp)
            bytes += size
        }
        return if (trim) out.toString().trim(' ') else out.toString()
    }

    private const val SYMBOLS = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

    /** The check at the end of an invite code (invite_check in game/net.c). */
    private fun inviteCheck(b: IntArray): Int {
        var h = 2166136261L
        for (v in b) h = ((h xor v.toLong()) * 16777619L) and 0xFFFFFFFFL
        return ((h xor (h shr 8) xor (h shr 16) xor (h shr 24)) and 0xFF).toInt()
    }

    /**
     * The invite code for [address] ("a.b.c.d") and [port]: twelve letters
     * and digits, XXXX-XXXX-XXXX, the same the game makes and reads
     * (net_invite_make in game/net.c). Null when [address] is not four
     * numbers or the port is none.
     */
    fun inviteCode(address: String, port: Int = PORT): String? {
        val parts = address.split('.')
        if (parts.size != 4 || port !in 1..65535) return null
        val a = parts.map { p -> p.takeIf { it.length in 1..3 && it.all(Char::isDigit) }?.toInt()?.takeIf { it <= 255 } ?: return null }
        val b = intArrayOf(a[0], a[1], a[2], a[3], port shr 8, port and 0xFF)
        var bits = 0L
        for (v in b) bits = (bits shl 8) or v.toLong()
        bits = (bits shl 8) or inviteCheck(b).toLong()
        return buildString {
            for (i in 0 until 12) {
                if (i > 0 && i % 4 == 0) append('-')
                append(SYMBOLS[((bits shr (55 - 5 * i)) and 31).toInt()])
            }
        }
    }

    /**
     * The address an invite code names, as "a.b.c.d:port", however it was
     * typed (small letters, spaces, no dashes, O for 0, I or L for 1); null
     * when [text] is not a code.
     */
    fun readInvite(text: String): String? {
        var bits = 0L
        var count = 0
        for (c in text) {
            var ch = c.uppercaseChar()
            if (ch == '-' || ch == ' ') continue
            if (ch == 'O') ch = '0'
            if (ch == 'I' || ch == 'L') ch = '1'
            val v = SYMBOLS.indexOf(ch)
            if (v < 0 || ++count > 12) return null
            bits = (bits shl 5) or v.toLong()
        }
        if (count != 12 || (bits ushr 56) != 0L) return null
        val b = IntArray(6) { ((bits shr (48 - 8 * it)) and 0xFF).toInt() }
        val port = (b[4] shl 8) or b[5]
        if (inviteCheck(b) != (bits and 0xFF).toInt() || port == 0) return null
        return "${b[0]}.${b[1]}.${b[2]}.${b[3]}:$port"
    }

    /**
     * Whether others can reach [a] where this device is: a home or office
     * network, or the range private networks over the internet use
     * (100.64.0.0/10: Tailscale and the like).
     */
    fun joinable(a: Inet4Address): Boolean {
        val b = a.address
        return a.isSiteLocalAddress || ((b[0].toInt() and 0xFF) == 100 && (b[1].toInt() and 0xC0) == 64)
    }

    /** This device's addresses others may join by, on its local networks and private ones over the internet. */
    fun localAddresses(): List<String> =
        runCatching {
            NetworkInterface.getNetworkInterfaces().asSequence()
                .filter { it.isUp && !it.isLoopback }
                .flatMap { it.inetAddresses.asSequence() }
                .filterIsInstance<Inet4Address>()
                .filter { joinable(it) }
                .mapNotNull { it.hostAddress }
                .distinct().sorted().toList()
        }.getOrDefault(emptyList())
}
