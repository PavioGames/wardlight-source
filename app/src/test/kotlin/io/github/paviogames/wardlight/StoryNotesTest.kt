package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class StoryNotesTest {
    @Test
    fun idsAreTheirPlaceInTheList() {
        StoryNotes.ALL.forEachIndexed { i, note -> assertEquals(i, note.id) }
    }

    @Test
    fun kindsMatchTheGame() {
        // The game places the notes and draws papers and recorders differently.
        val source = File("../game/ruins.c").readText() + File("../game/save.c").readText()
        val table = Regex("""note_kind\[NOTES\] = \{([^}]*)\}""").find(source)!!.groupValues[1]
        val kinds = Regex("NOTE_(PAPER|RECORDER)").findAll(table).map { it.groupValues[1] }.toList()
        assertEquals(StoryNotes.ALL.map { it.kind.name }, kinds)
        val count = Regex("""#define NOTES (\d+)""").find(source)!!.groupValues[1].toInt()
        assertEquals(StoryNotes.ALL.size, count)
        // Found notes are kept from bit NOTE_SHIFT of a 32-bit field.
        val shift = Regex("""#define NOTE_SHIFT (\d+)""").find(source)!!.groupValues[1].toInt()
        assertTrue(shift + count <= 32)
    }

    @Test
    fun everyNoteHasItsWordsInBothLanguages() {
        for (dir in listOf("values", "values-pt-rBR")) {
            val strings = File("src/main/res/$dir/strings.xml").readText()
            for (note in StoryNotes.ALL) {
                assertTrue("$dir: title of ${note.id}", strings.contains("name=\"story_note_${note.id}_title\""))
                assertTrue("$dir: words of ${note.id}", strings.contains("string name=\"story_note_${note.id}_text\""))
            }
        }
    }

    @Test
    fun foundNotesComeFromTheMask() {
        assertEquals(listOf(0, 2, 8), StoryNotes.found(1 or 4 or 256).map { it.id })
        assertEquals(emptyList<Int>(), StoryNotes.found(0).map { it.id })
    }

    @Test
    fun theAltamarLeftRecordersAndThePeopleHereLeftPaper() {
        // The Altamar's team (the station, the towers, the Return Post) speak on recorders.
        assertEquals(listOf(3, 9, 10, 11), StoryNotes.ALL.filter { it.kind == StoryNotes.Kind.RECORDER }.map { it.id })
        assertEquals("note3_recorder", StoryNotes.recording(StoryNotes.of(3)!!))
        assertEquals(null, StoryNotes.recording(StoryNotes.of(0)!!))
    }

    @Test
    fun noPhonesInThisWorld() {
        // A world before industry: the people here have no phones, nor Wi-Fi.
        for (dir in listOf("values", "values-pt-rBR")) {
            val strings = File("src/main/res/$dir/strings.xml").readText()
            for (name in Regex("""name="(story_note_\d+_\w+|surv_line_\w+)"""").findAll(strings).map { it.groupValues[1] }) {
                val start = strings.indexOf("name=\"$name\"")
                val end = strings.indexOf("</string", start)
                val words = strings.substring(start, end).lowercase()
                for (modern in listOf("phone", "celular", "wi-fi", "message", "mensagem")) {
                    assertTrue("$dir: $name says $modern", !words.contains(modern))
                }
            }
        }
    }
}
