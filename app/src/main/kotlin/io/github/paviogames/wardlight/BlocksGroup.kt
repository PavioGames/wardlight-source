package io.github.paviogames.wardlight

/**
 * The player's group in a game played together, as the game shows it to the
 * app's group panel ([NativeGame.groupView]): for each seat its GROUP_SEEN_*
 * flags (game/seats.c), whether they stay when their group goes, and their
 * name. The app only shows this and asks ([BlocksSession.groupAsk]); the
 * host decides.
 */
object BlocksGroup {
    /** Bytes for each seat in the view: flags, staying, then the name. */
    const val ENTRY = 2 + 24
    const val NAME_BYTES = 24

    const val PLAYS = 1
    const val YOU = 2
    const val WITH_YOU = 4
    const val LEADS = 8
    const val OTHER = 16
    const val WAITING = 32
    const val ASKS_YOU = 64
    const val INVITABLE = 128

    /** What the player asks the game (GROUP_ASK_* in game/seats.c). */
    const val ASK_INVITE = 1
    const val ASK_ACCEPT = 2
    const val ASK_DECLINE = 3
    const val ASK_LEAVE = 4
    /** Stay when the group goes (through a portal, down into a laboratory), and go with it again. */
    const val ASK_STAY = 5
    const val ASK_GO = 6

    /** One player as this one sees them. */
    data class Member(val seat: Int, val name: String, val flags: Int, val stays: Boolean = false) {
        val isYou get() = flags and YOU != 0
        val withYou get() = flags and WITH_YOU != 0
        val leads get() = flags and LEADS != 0
        val inOtherGroup get() = flags and OTHER != 0
        val waiting get() = flags and WAITING != 0
        val asksYou get() = flags and ASKS_YOU != 0
        val invitable get() = flags and INVITABLE != 0
    }

    /** A name of at most [NAME_BYTES] - 1 bytes from [from] in the game's bytes, as text only. */
    private fun name(bytes: ByteArray, from: Int): String {
        var end = from
        while (end < from + NAME_BYTES - 1 && bytes[end] != 0.toByte()) end++
        return String(bytes, from, end - from, Charsets.UTF_8).filter { !it.isISOControl() && it != '\uFFFD' }.trim()
    }

    /**
     * Who plays, in seat order, from the view the game gave (a name not told
     * reads as "?"). Whatever does not fit a whole seat is left out.
     */
    fun members(view: ByteArray?): List<Member> {
        if (view == null) return emptyList()
        return (0 until view.size / ENTRY).mapNotNull { seat ->
            val at = seat * ENTRY
            val flags = view[at].toInt() and 0xff
            if (flags and PLAYS == 0) null
            else Member(seat, name(view, at + 2).ifEmpty { "?" }, flags, view[at + 1] != 0.toByte())
        }
    }

    /** This player chose to stay when their group goes. */
    fun youStay(members: List<Member>): Boolean = members.any { it.isYou && it.stays }

    /** Whoever invites this player, if anyone. */
    fun inviter(members: List<Member>): Member? = members.firstOrNull { it.asksYou }

    /** This player is in a group with others. */
    fun inGroup(members: List<Member>): Boolean = members.any { it.withYou }

    /** What [BlocksSession.groupAsk] writes in SharedIo.group_ask. */
    fun ask(what: Int, seat: Int = 0): Int = what or (seat and 0xff shl 8)
}
