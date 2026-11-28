package io.github.paviogames.wardlight

/**
 * The texture packs a player can choose from in a game played together, as
 * the game shows them to the app ([NativeGame.packsView], laid out by
 * net_packs_view in game/net.c): the world's packs on the host, or what the
 * host listed on a client. Only names and counts reach the app; the
 * pictures stay in the game. The app only shows this and asks
 * ([BlocksSession.packAsk]); the host decides what each player is sent.
 */
object BlocksPacks {
    /** The view's layout (its first byte). */
    const val VERSION = 2
    const val HEAD = 8
    const val ENTRY = 100
    const val NAME_BYTES = 48
    /** Packs a world lists, at most (MAX_TEXTURE_PACKS in game/texpacks.c). */
    const val MOST = 32
    /** Added to a choice by the host: everyone is shown that pack (TEXPACK_ASK_LOCK). */
    const val ASK_LOCK = 256

    const val ALONE = 0
    const val HOST = 1
    const val JOINED = 2

    data class Pack(val number: Int, val name: String, val author: String, val textures: Int, val resolution: Int = 16)

    /**
     * What the game told: the packs, the one shown and the one locked (from
     * 1; 0 none), whether one is on its way or the last was not taken, this
     * game's part and what this player asked for.
     */
    data class View(
        val packs: List<Pack> = emptyList(),
        val shown: Int = 0,
        val locked: Int = 0,
        val coming: Boolean = false,
        val refused: Boolean = false,
        val role: Int = ALONE,
        val asked: Int = 0,
    ) {
        /** This player may choose: there is something to choose, and the host has not locked one (the host always may). */
        val canChoose get() = packs.isNotEmpty() && (locked == 0 || role == HOST)
    }

    private fun text(bytes: ByteArray, from: Int): String {
        var end = from
        while (end < from + NAME_BYTES - 1 && bytes[end] != 0.toByte()) end++
        return String(bytes, from, end - from, Charsets.UTF_8).filter { !it.isISOControl() && it != '\uFFFD' }.trim()
    }

    /** The view from the game's bytes; anything that does not fit reads as no packs. */
    fun read(bytes: ByteArray?): View {
        if (bytes == null || bytes.size < HEAD || bytes[0].toInt() != VERSION) return View()
        val count = bytes[1].toInt() and 0xff
        if (count > MOST || bytes.size < HEAD + count * ENTRY) return View()
        val packs = (0 until count).map { i ->
            val at = HEAD + i * ENTRY
            fun short(from: Int) = (bytes[from].toInt() and 0xff) or ((bytes[from + 1].toInt() and 0xff) shl 8)
            Pack(i + 1, text(bytes, at).ifEmpty { "?" }, text(bytes, at + NAME_BYTES), short(at + 2 * NAME_BYTES), short(at + 2 * NAME_BYTES + 2))
        }
        fun pick(at: Int) = (bytes[at].toInt() and 0xff).let { if (it <= count) it else 0 }
        val state = bytes[4].toInt() and 0xff
        return View(packs, pick(2), pick(3), state == 1, state == 2, (bytes[5].toInt() and 0xff).coerceAtMost(JOINED), pick(6))
    }

    /** What SharedIo.pack_ask says for a choice (0: the game's own textures; n: pack n), locked for everyone or not. */
    fun ask(choice: Int, lock: Boolean = false) = choice.coerceIn(0, MOST) + if (lock && choice > 0) ASK_LOCK else 0
}
