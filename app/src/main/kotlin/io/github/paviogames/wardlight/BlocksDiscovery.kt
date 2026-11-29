package io.github.paviogames.wardlight

import android.content.Context
import android.net.wifi.WifiManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.isActive
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetSocketAddress
import java.net.SocketTimeoutException
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * The games on the same network, found without typing an address
 * (game/lan.c). Whoever hosts says, every two seconds, a note of 76 bytes:
 * the world's name, the host's name, how many play and may, whether a
 * password is asked for, and the protocol's version. Nothing else crosses;
 * the address is where the note came from. A note is checked as anything
 * from outside is: its size, its numbers and its words.
 */
object BlocksDiscovery {
    /** Where the notes are said (LAN_PORT in game/lan.c). */
    const val PORT = 24911

    /** The protocol's version (NET_VERSION in game/net.c): another one cannot be joined. */
    const val PROTOCOL = 15

    const val NOTE_SIZE = 76
    private const val MAGIC = 0x4E414C57
    private const val WORLD = 32
    private const val HOST = 24

    /** A game heard of. [address] is "a.b.c.d:port", as "Join a game" takes it. */
    data class Game(
        val address: String,
        val world: String,
        val host: String,
        val players: Int,
        val limit: Int,
        val password: Boolean,
        val sameProtocol: Boolean,
    )

    /** Reads a note that came from [from] ("a.b.c.d"), or null when it is not one. */
    fun read(bytes: ByteArray, length: Int, from: String): Game? {
        if (length != NOTE_SIZE || bytes.size < NOTE_SIZE) return null
        val b = ByteBuffer.wrap(bytes, 0, NOTE_SIZE).order(ByteOrder.LITTLE_ENDIAN)
        if (b.getInt(0) != MAGIC) return null
        val version = b.getInt(4)
        val port = b.getShort(12).toInt() and 0xFFFF
        val players = bytes[14].toInt() and 0xFF
        val limit = bytes[15].toInt() and 0xFF
        val flags = bytes[16].toInt() and 0xFF
        if (port == 0 || limit == 0 || players > limit) return null
        return Game(
            address = "$from:$port",
            world = text(bytes, 20, WORLD),
            host = text(bytes, 20 + WORLD, HOST),
            players = players,
            limit = limit,
            password = flags and 1 != 0,
            sameProtocol = version == PROTOCOL,
        )
    }

    /** Words of at most [size] bytes from [at], to their ending zero, cleaned. */
    private fun text(bytes: ByteArray, at: Int, size: Int): String {
        var end = at
        while (end < at + size && bytes[end] != 0.toByte()) end++
        return BlocksNetwork.cleanChat(String(bytes, at, end - at, Charsets.UTF_8).replace("�", ""))
    }

    /**
     * The games heard of on this network, again each time it changes, while
     * collected. Two notes a second from one address at most; a game not
     * heard of for seven seconds goes.
     */
    fun listen(context: Context): Flow<List<Game>> = callbackFlow {
        val wifi = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager
        val lock = wifi?.createMulticastLock("wardlight-find")?.apply { setReferenceCounted(false) }
        val socket = runCatching {
            DatagramSocket(null).apply {
                reuseAddress = true
                broadcast = true
                soTimeout = 500
                bind(InetSocketAddress(PORT))
            }
        }.getOrNull()
        if (socket == null) {
            trySend(emptyList())
            close()
            return@callbackFlow
        }
        runCatching { lock?.acquire() }
        val games = LinkedHashMap<String, Pair<Game, Long>>()
        val lastFrom = HashMap<String, Long>()
        val buffer = ByteArray(256)
        var shown: List<Game> = emptyList()
        while (isActive && !socket.isClosed) {
            val packet = DatagramPacket(buffer, buffer.size)
            val now = System.currentTimeMillis()
            try {
                socket.receive(packet)
                val from = packet.address?.hostAddress
                if (from != null && now - (lastFrom[from] ?: 0L) >= 500) {
                    lastFrom[from] = now
                    if (lastFrom.size > 64) lastFrom.clear()
                    read(buffer, packet.length, from)?.let { g ->
                        if (games.size < 16 || games.containsKey(g.address)) games[g.address] = g to now
                    }
                }
            } catch (_: SocketTimeoutException) {
            } catch (_: Exception) {
                break
            }
            games.entries.removeAll { now - it.value.second > 7000 }
            val list = games.values.map { it.first }.sortedBy { it.world.lowercase() }
            if (list != shown) {
                shown = list
                trySend(list)
            }
        }
        awaitClose {
            socket.close()
            runCatching { lock?.release() }
        }
    }.flowOn(Dispatchers.IO)
}
