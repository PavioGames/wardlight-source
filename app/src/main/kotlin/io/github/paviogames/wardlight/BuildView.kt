package io.github.paviogames.wardlight

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * The build mode as this player has it (game/drafts.c), read from the bytes
 * the game tells the app (build_show in game/blocks.c): whether a copy waits
 * to be pasted, a box is selected, an edit is still going into the world or
 * a corner is picked; how many edits may be undone and redone; the last
 * notice (BUILD_SAID_*) and how many there were; the copy's size; where the
 * notebook is looking (its tab and tag, where the next copy is kept); and
 * the notebook's plans, each its name, size, tab and tag. The notebook is
 * the player's profile's ([profile]: kept on the device, for any world).
 * Then a plan another player offers this one ([offer]), to take or not.
 * Last, the notebook's instructions ([taught]): what residents taught the
 * player of the crafts, read from the world they are in (game/plans.c).
 */
data class BuildView(
    val flags: Int = 0,
    val undos: Int = 0,
    val redos: Int = 0,
    val said: Int = 0,
    val saidCount: Int = 0,
    val copySize: Triple<Int, Int, Int> = Triple(0, 0, 0),
    val plans: List<Plan> = emptyList(),
    val tab: Int = TAB_BUILDINGS,
    val tag: String = "",
    val offer: Offer? = null,
    val taught: List<Taught> = emptyList(),
) {
    /**
     * A craft a resident taught ([craft]: [CRAFT_COOK], [CRAFT_GLASS] or
     * [CRAFT_SMITH]); [teacher] is 1 + their place in the list of drawn names
     * (0: no one living remembers), [village] their village's name (empty: none).
     */
    data class Taught(val craft: Int, val teacher: Int, val village: String)

    /** A plan [from] (a player's name) offers: its [name] and [size]. */
    data class Offer(val from: String, val name: String, val size: Triple<Int, Int, Int>)

    /** A plan of the notebook: [index] is its place, as the game counts them; [tag] a tree, "metal/pipe". */
    data class Plan(val index: Int, val name: String, val size: Triple<Int, Int, Int>, val tab: Int = TAB_BUILDINGS, val tag: String = "")

    val open: Boolean get() = flags and IN_MODE != 0
    val hasCopy: Boolean get() = flags and HAS_COPY != 0
    val selected: Boolean get() = flags and SELECTED != 0
    val busy: Boolean get() = flags and BUSY != 0
    val corner: Boolean get() = flags and CORNER != 0
    val profile: Boolean get() = flags and PROFILE != 0
    val survival: Boolean get() = flags and SURVIVAL != 0

    /** The plans in [tab] under [tag] (itself or deeper), in the notebook's order. */
    fun plansIn(tab: Int, tag: String): List<Plan> = plans.filter { it.tab == tab && under(it.tag, tag) }

    /** The tags one level below [tag] in [tab] that some plan has, sorted: the folders to open. */
    fun tagsBelow(tab: Int, tag: String): List<String> =
        plans.filter { it.tab == tab && under(it.tag, tag) && it.tag != tag }
            .map { val rest = it.tag.removePrefix(tag).removePrefix("/"); (if (tag.isEmpty()) "" else "$tag/") + rest.substringBefore('/') }
            .distinct().sorted()

    companion object {
        val EMPTY = BuildView()

        private const val IN_MODE = 1
        private const val HAS_COPY = 2
        private const val SELECTED = 4
        private const val BUSY = 8
        private const val CORNER = 16
        private const val PROFILE = 32
        private const val SURVIVAL = 64

        /** The notebook's tabs (NOTEBOOK_* in game/plans.c). */
        const val TAB_BUILDINGS = 0
        const val TAB_OBJECTS = 1

        /** Whether [tag] is [folder] or below it ("" holds every tag). */
        fun under(tag: String, folder: String) = folder.isEmpty() || tag == folder || tag.startsWith("$folder/")

        /** A tag as the game keeps it (notebook_tag_clean): levels by '/', trimmed, none empty, at most four. */
        fun cleanTag(tag: String): String =
            tag.split('/').map { it.trim() }.filter { it.isNotEmpty() }.take(4).joinToString("/").take(TAG - 1)

        /** The tools (DRAW_* in game/drafts.c), in the bar's order. */
        const val TOOL_BLOCK = 0
        const val TOOL_LINE = 1
        const val TOOL_FLOOR = 2
        const val TOOL_WALL = 3
        const val TOOL_SELECT = 4
        const val TOOL_PASTE = 5
        const val TOOL_TOP = 6
        const val TOOL_FOOT = 7
        const val TOOL_BUILD = 8

        /** The bar's buttons, held bits of SharedIo 1012 (BUILD_ASK_* in game/shared_io.h). */
        const val ASK_UNDO = 1
        const val ASK_REDO = 2
        const val ASK_TOGGLE = 4
        const val ASK_CONFIRM = 8
        const val ASK_CANCEL = 16
        const val ASK_TURN = 32
        const val ASK_MIRROR_X = 64
        const val ASK_MIRROR_Z = 128

        /** What the screen is told (BUILD_SAID_* in game/build.c). */
        const val SAID_NO_BOARD = 1
        const val SAID_NOT_BLOCK = 2
        const val SAID_TOO_BIG = 3
        const val SAID_COPIED = 4
        /** The notebook's tabs on the screen: the third is only shown, the instructions. */
        const val TAB_TAUGHT = 2
        /** The crafts a resident teaches, in the order the game tells them. */
        const val CRAFT_COOK = 0
        const val CRAFT_GLASS = 1
        const val CRAFT_SMITH = 2
        private const val CRAFTS = 3
        const val SAID_NO_COPY = 5
        const val SAID_SAVED = 6
        const val SAID_FULL = 7
        const val SAID_TAKEN = 8
        const val SAID_DROPPED = 9
        const val SAID_BUSY = 10
        const val SAID_NOTHING = 11
        const val SAID_NO_PASTE = 12
        const val SAID_BUILT = 13
        const val SAID_LACKS = 14
        const val SAID_NO_SAW = 15
        const val SAID_NO_CHISEL = 16
        const val SAID_IN_WAY = 17
        const val SAID_OFFERED = 18
        const val SAID_GIVEN = 19
        const val SAID_REFUSED = 20
        const val SAID_OFFER_BUSY = 21
        const val SAID_OFFER_NONE = 22
        const val SAID_OFFER_FAR = 23

        /** What the notebook is told (build_notebook_said in game/drafts.c), sent with [NativeGame.SAY_PLAN]. */
        fun keep(name: String) = "s$name"
        fun rename(index: Int, name: String) = "n$index:$name"
        fun drop(index: Int) = "d$index"
        fun use(index: Int) = "u$index"
        fun folder(tab: Int, tag: String) = "f$tab:$tag"
        fun move(index: Int, tab: Int, tag: String) = "m$index:$tab:$tag"
        fun give(index: Int, to: String) = "g$index:$to"
        const val TAKE = "a"
        const val REFUSE = "r"

        /** The most a line to the notebook holds (CHAT_TEXT in game/net.c, its end left out). */
        const val SAID_MOST = 120

        private const val TAG = 48
        private const val HEAD = 15 + TAG
        private const val NAME = 24
        private const val ENTRY = NAME + 7 + TAG
        private const val PLAYER = 24
        private const val OFFER = PLAYER + NAME + 6
        private const val VILLAGE = 32
        private const val TAUGHT = 1 + CRAFTS * (1 + VILLAGE)

        private fun text(bytes: ByteArray, from: Int, size: Int): String {
            var end = from
            while (end < from + size && bytes[end] != 0.toByte()) end++
            return String(bytes, from, end - from, Charsets.UTF_8)
        }

        /**
         * The way a craft is done, as the resident who taught it said it: the
         * first of [lines] (a "kind|text" list, R.array.soc_talk_lines) of [kind].
         */
        fun taughtText(lines: List<String>, kind: String): String =
            lines.firstOrNull { it.startsWith("$kind|") }?.substringAfter('|') ?: ""

        /** The view in [bytes]; empty for bytes that are not one (none told yet, another version). */
        fun parse(bytes: ByteArray): BuildView {
            if (bytes.size < HEAD || bytes[0] != 3.toByte()) return EMPTY
            val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val count = bytes[4].toInt() and 0xFF
            if (bytes.size < HEAD + count * ENTRY) return EMPTY
            fun size(at: Int) = Triple(b.getShort(at).toInt() and 0xFFFF, b.getShort(at + 2).toInt() and 0xFFFF, b.getShort(at + 4).toInt() and 0xFFFF)
            return BuildView(
                flags = bytes[1].toInt() and 0xFF,
                undos = bytes[2].toInt() and 0xFF,
                redos = bytes[3].toInt() and 0xFF,
                said = bytes[5].toInt() and 0xFF,
                saidCount = b.getShort(6).toInt() and 0xFFFF,
                copySize = size(8),
                tab = bytes[14].toInt() and 0xFF,
                tag = text(bytes, 15, TAG),
                plans = List(count) { k ->
                    val at = HEAD + k * ENTRY
                    Plan(k, text(bytes, at, NAME), size(at + NAME), bytes[at + NAME + 6].toInt() and 0xFF, text(bytes, at + NAME + 7, TAG))
                },
                offer = (HEAD + count * ENTRY).let { at ->
                    if (bytes.size < at + OFFER || bytes[at] == 0.toByte()) null
                    else Offer(text(bytes, at, PLAYER), text(bytes, at + PLAYER, NAME), size(at + PLAYER + NAME))
                },
                taught = (HEAD + count * ENTRY + OFFER).let { at ->
                    if (bytes.size < at + TAUGHT) emptyList()
                    else (0 until CRAFTS).filter { bytes[at].toInt() and (1 shl it) != 0 }.map { k ->
                        val e = at + 1 + k * (1 + VILLAGE)
                        Taught(k, bytes[e].toInt() and 0xFF, text(bytes, e + 1, VILLAGE))
                    }
                },
            )
        }
    }
}
