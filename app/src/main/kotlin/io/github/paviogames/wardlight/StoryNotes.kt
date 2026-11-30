package io.github.paviogames.wardlight

import androidx.annotation.ArrayRes
import androidx.annotation.StringRes

/**
 * The notes left in the world by the people the night creatures took: sheets
 * of paper and phones with their last messages. The game places them and says
 * which one was opened (BlocksStats.noteId); their words live here and in the
 * string resources. The ids and kinds must match note_kind[] in blocks.c.
 */
object StoryNotes {
    enum class Kind { PAPER, PHONE }

    data class Note(
        val id: Int,
        val kind: Kind,
        @param:StringRes val title: Int,
        /** A paper's text. */
        @param:StringRes val text: Int = 0,
        /** A phone's messages, each "sender|message"; the phone's owner has no name. */
        @param:ArrayRes val chat: Int = 0,
    )

    val ALL: List<Note> = listOf(
        Note(0, Kind.PAPER, R.string.story_note_0_title, text = R.string.story_note_0_text),
        Note(1, Kind.PAPER, R.string.story_note_1_title, text = R.string.story_note_1_text),
        Note(2, Kind.PAPER, R.string.story_note_2_title, text = R.string.story_note_2_text),
        Note(3, Kind.PAPER, R.string.story_note_3_title, text = R.string.story_note_3_text),
        Note(4, Kind.PAPER, R.string.story_note_4_title, text = R.string.story_note_4_text),
        Note(5, Kind.PAPER, R.string.story_note_5_title, text = R.string.story_note_5_text),
        Note(6, Kind.PAPER, R.string.story_note_6_title, text = R.string.story_note_6_text),
        Note(7, Kind.PAPER, R.string.story_note_7_title, text = R.string.story_note_7_text),
        Note(8, Kind.PAPER, R.string.story_note_8_title, text = R.string.story_note_8_text),
        Note(9, Kind.PAPER, R.string.story_note_9_title, text = R.string.story_note_9_text),
        Note(10, Kind.PAPER, R.string.story_note_10_title, text = R.string.story_note_10_text),
        Note(11, Kind.PAPER, R.string.story_note_11_title, text = R.string.story_note_11_text),
    )

    fun of(id: Int): Note? = ALL.getOrNull(id)

    /** The notes found, from the game's bit mask (bit n: note n). */
    fun found(mask: Int): List<Note> = ALL.filter { mask and (1 shl it.id) != 0 }

    /**
     * A voice message's file (voice/<name>.ogg) and what it says, from a
     * message written "~name~what it says"; null for a typed message. Without
     * the file the words show as text.
     */
    fun voice(text: String): Pair<String, String>? {
        if (!text.startsWith("~")) return null
        val end = text.indexOf('~', 1)
        if (end < 2) return null
        val name = text.substring(1, end)
        if (!name.all { it in 'a'..'z' || it in '0'..'9' || it == '_' } || name.length > 31) return null
        return name to text.substring(end + 1)
    }

    /** One phone message: who sent it ("" for the phone's owner) and what it says. */
    fun message(item: String): Pair<String, String> {
        val bar = item.indexOf('|')
        return if (bar < 0) "" to item else item.substring(0, bar) to item.substring(bar + 1)
    }
}
