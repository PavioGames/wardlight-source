package io.github.paviogames.wardlight

import androidx.compose.ui.graphics.Color
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * The players' portals as this player sees them (game/portals.c), read from
 * the bytes the game tells the app (portal_show in game/blocks.c): each
 * portal's place in the game's list, whether it is this player's, its
 * colour, who may go through it, its name, where it leads and its owner,
 * which of the owner's Antessalas it opens into and how many they have;
 * and which one is under the crosshair and which one's settings are open.
 */
data class PortalView(val portals: List<Portal> = emptyList(), val aimed: Int = -1, val open: Int = -1) {
    data class Portal(
        val index: Int,
        val mine: Boolean,
        val colour: Int,
        val access: Int,
        val name: String,
        val target: String,
        val owner: String,
        val ante: Int = 0,
        val antessalas: Int = 1,
    )

    /** The portal at [index] in the game's list, or null. */
    fun at(index: Int): Portal? = portals.firstOrNull { it.index == index }

    companion object {
        val EMPTY = PortalView()

        /** Who may go through: its owner, their group while they play, anyone, the owner's friends (ACCESS_* in game/save.c). */
        const val ACCESS_OWNER = 0
        const val ACCESS_GROUP = 1
        const val ACCESS_ALL = 2
        const val ACCESS_FRIENDS = 3

        /** What happened at a portal (PORTAL_SAID_* in portals.c). */
        const val SAID_OPENED = 1
        const val SAID_NO_TARGET = 2
        const val SAID_NOT_ALLOWED = 3
        const val SAID_TOO_MANY = 4
        const val SAID_ONLY_WORLD = 5
        const val SAID_WENT = 6
        /** The pocket key (game/key.c): not here, not in the dense mist, stopped. */
        const val SAID_KEY_HERE = 7
        const val SAID_KEY_MIST = 8
        const val SAID_KEY_BROKEN = 9

        /** A beacon's (game/wards.c): the number in the index, not a portal. */
        const val SAID_BEACON_GREW = 10
        const val SAID_BEACON_PEOPLE = 11
        const val SAID_BEACON_OFFER = 12
        const val SAID_BEACON_TOP = 13
        /** Lay down on a cot (game/lab.c, Living there): the index is where they wake now, [LIVES_LAB] or not. */
        const val SAID_HOME = 14
        /** The Antessala key used (game/land.c): the index is how many they have now; 0, they had them all. */
        const val SAID_ANTE_KEY = 15
        const val LIVES_LAB = 1

        /** In a beacon notice's number: a Lamp-post's (WARD_SAID_LAMPPOST). */
        const val SAID_LAMPPOST = 0x4000

        /** A setting asked of the host (PORTAL_ASK_* in portals.c). */
        const val ASK_COLOUR = 1
        const val ASK_ACCESS = 2
        const val ASK_TARGET = 3
        const val ASK_GO = 4
        const val ASK_CLOSE = 5
        /** [ASK_TARGET]'s value for the owner's Antessala n: this + n. */
        const val ASK_ANTE_AT = 200

        /** The portals' colours, as the game's own screens show them (portal_colours in screens.c). */
        val COLOURS = listOf(
            Color(0xFF9E7AF2), Color(0xFF5AA9E6), Color(0xFF6CC56C), Color(0xFFF2D25A),
            Color(0xFFF29A4A), Color(0xFFE65A5A), Color(0xFFE67AC8), Color(0xFF9A9AA6),
        )

        private const val NAME = 24
        private const val OWNER = 16
        private const val ENTRY = 4 + 2 * NAME + OWNER + 2

        private fun text(bytes: ByteArray, from: Int, size: Int): String {
            var end = from
            while (end < from + size && bytes[end] != 0.toByte()) end++
            return String(bytes, from, end - from, Charsets.UTF_8)
        }

        /** The view in [bytes]; empty for bytes that are not one (none told yet, another version). */
        fun parse(bytes: ByteArray): PortalView {
            if (bytes.size < 6 || bytes[0] != 2.toByte()) return EMPTY
            val head = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val count = bytes[1].toInt() and 0xFF
            if (bytes.size < 6 + count * ENTRY) return EMPTY
            val portals = List(count) { k ->
                val at = 6 + k * ENTRY
                Portal(
                    index = bytes[at].toInt() and 0xFF,
                    mine = bytes[at + 1] != 0.toByte(),
                    colour = (bytes[at + 2].toInt() and 0xFF).coerceIn(0, COLOURS.size - 1),
                    access = bytes[at + 3].toInt() and 0xFF,
                    name = text(bytes, at + 4, NAME),
                    target = text(bytes, at + 4 + NAME, NAME),
                    owner = text(bytes, at + 4 + 2 * NAME, OWNER),
                    ante = (bytes[at + 4 + 2 * NAME + OWNER].toInt() and 0xFF).coerceIn(0, 2),
                    antessalas = (bytes[at + 5 + 2 * NAME + OWNER].toInt() and 0xFF).coerceIn(1, 3),
                )
            }
            return PortalView(portals, head.getShort(2).toInt(), head.getShort(4).toInt())
        }
    }
}
