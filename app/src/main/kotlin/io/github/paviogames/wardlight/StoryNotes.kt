package io.github.paviogames.wardlight

import androidx.annotation.StringRes

/**
 * The notes left in the world: the letters and diaries of the people of this
 * world, and the recorders of the Altamar's team, the only recorded voices in
 * the game. The game places them and says which one was opened
 * (BlocksStats.noteId); their words live here and in the string resources.
 * The ids and kinds must match note_kind[] in game/ruins.c.
 */
object StoryNotes {
    enum class Kind { PAPER, RECORDER }

    data class Note(
        val id: Int,
        val kind: Kind,
        @param:StringRes val title: Int,
        /** A paper's words, or what a recorder says (shown as its transcription). */
        @param:StringRes val text: Int,
    )

    val ALL: List<Note> = listOf(
        Note(0, Kind.PAPER, R.string.story_note_0_title, R.string.story_note_0_text),
        Note(1, Kind.PAPER, R.string.story_note_1_title, R.string.story_note_1_text),
        Note(2, Kind.PAPER, R.string.story_note_2_title, R.string.story_note_2_text),
        Note(3, Kind.RECORDER, R.string.story_note_3_title, R.string.story_note_3_text),
        Note(4, Kind.PAPER, R.string.story_note_4_title, R.string.story_note_4_text),
        Note(5, Kind.PAPER, R.string.story_note_5_title, R.string.story_note_5_text),
        Note(6, Kind.PAPER, R.string.story_note_6_title, R.string.story_note_6_text),
        Note(7, Kind.PAPER, R.string.story_note_7_title, R.string.story_note_7_text),
        Note(8, Kind.PAPER, R.string.story_note_8_title, R.string.story_note_8_text),
        Note(9, Kind.RECORDER, R.string.story_note_9_title, R.string.story_note_9_text),
        Note(10, Kind.RECORDER, R.string.story_note_10_title, R.string.story_note_10_text),
        Note(11, Kind.RECORDER, R.string.story_note_11_title, R.string.story_note_11_text),
    )

    fun of(id: Int): Note? = ALL.getOrNull(id)

    /** The notes found, from the game's bit mask (bit n: note n). */
    fun found(mask: Int): List<Note> = ALL.filter { mask and (1 shl it.id) != 0 }

    /** A recorder's voice (voice/<name>.ogg, played when its play is pressed); null for a paper. */
    fun recording(note: Note): String? = if (note.kind == Kind.RECORDER) "note${note.id}_recorder" else null
}
