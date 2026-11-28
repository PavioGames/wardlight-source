package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class PlayerTuneTest {
    private fun tone(pitch: Int, rise: Int = 0, loud: Int = 0, length: Int = 30, gap: Int = 10) = PlayerTune.Tone(pitch, rise, loud, length, gap)

    /** A say as the game hands it over: the gain, then VoiceSaid (game/voice.c) as it crosses. */
    private fun bytes(gain: Int, text: String, tones: List<PlayerTune.Tone>, level: Int, voice: Char): ByteArray {
        val b = ByteArray(PlayerTune.SAY_BYTES)
        b[0] = gain.toByte()
        b[1] = tones.size.toByte()
        tones.forEachIndexed { k, t ->
            val at = 5 + 5 * k
            b[at] = t.pitch.toByte(); b[at + 1] = t.rise.toByte(); b[at + 2] = t.loud.toByte(); b[at + 3] = t.length.toByte(); b[at + 4] = t.gap.toByte()
        }
        text.toByteArray().copyInto(b, 5 + 5 * 24)
        b[5 + 5 * 24 + 121] = level.toByte()
        b[5 + 5 * 24 + 122] = voice.code.toByte()
        return b
    }

    @Test
    fun readsWhatTheGameHandsOver() {
        val tones = listOf(tone(0, 0, 4, 50, 40), tone(16, 21, -2, 200, 0), tone(PlayerTune.UNVOICED))
        val say = PlayerTune.read(bytes(50, "oi tudo não", tones, -7, 'm'))!!
        assertEquals("oi tudo não", say.text)
        assertEquals(tones, say.tones)
        assertEquals(-7, say.level)
        assertEquals('m', say.voice)
        assertEquals(0.5f, say.gain)
        assertTrue(!say.tones[2].voiced)
        // Not a say: the wrong size, too many words, no words.
        assertNull(PlayerTune.read(ByteArray(10)))
        assertNull(PlayerTune.read(bytes(50, "oi", tones, 0, 'f').also { it[1] = 25 }))
        assertNull(PlayerTune.read(bytes(50, "", emptyList(), 0, 'f')))
        // The layout is the game's.
        val voice = File("../game/voice.c").readText()
        assertTrue(voice.contains("_Static_assert(sizeof(VoiceSaid) == 248"))
        assertTrue(voice.contains("#define VOICE_TONE_WORDS 24"))
    }

    @Test
    fun aQuestionRisesAndAShoutIsLoud() {
        // The last word rising more than two semitones: a question, said as one.
        val asked = PlayerTune.parts("oi tudo", listOf(tone(0, 0, 4, 50, 40), tone(16, 21, -2, 50, 0)), 0)
        assertEquals(listOf("oi tudo?"), asked.map { it.text })
        assertEquals(2f, asked[0].semitones) // the say's words, a semitone each over its middle... on average two
        assertEquals(PlayerTune.SPEED_LEAST, asked[0].speed) // six letters in 1.4 s: slow, as slow as it goes
        assertEquals(1f, asked[0].gainDb)
        // Louder than the speaker's usual: a shout.
        assertEquals("socorro!", PlayerTune.parts("socorro", listOf(tone(0, 0, 0, 40, 0)), 8).single().text)
        // Words that end already keep their end; level and flat: as they are.
        assertEquals("oi.", PlayerTune.parts("oi.", listOf(tone(0, 30)), 9).single().text)
        assertEquals("tudo bem", PlayerTune.parts("tudo bem", listOf(tone(0), tone(0, 2)), 2).single().text)
        // An unvoiced last word asks nothing.
        assertEquals("psiu", PlayerTune.parts("psiu", listOf(tone(PlayerTune.UNVOICED, 40)), 0).single().text)
    }

    @Test
    fun eachPartHasItsOwnTune() {
        // Three parts, each with the tune of its own words.
        val text = "preciso de madeira, umas tábuas e carvão, e volte antes da noite"
        val words = text.split(' ')
        val tones = words.indices.map { k -> tone(if (k < 3) 40 else if (k < 7) -40 else 0, loud = if (k < 3) 20 else 0, length = 25, gap = 5) }
        val parts = PlayerTune.parts(text, tones, 0)
        assertEquals(text, parts.joinToString(" ") { it.text })
        assertTrue(parts.size >= 2)
        assertEquals(PlayerTune.SEMITONES_MOST, parts[0].semitones) // ten semitones up: as far as it goes
        assertEquals(PlayerTune.GAIN_DB_HEADROOM, parts[0].gainDb) // 20 dB louder: as loud as it may be
        assertEquals(-PlayerTune.SEMITONES_MOST, parts[1].semitones)
        // Spoken fast (twelve letters in 0.5 s): faster, up to the most.
        assertEquals(PlayerTune.SPEED_MOST, PlayerTune.parts("bombardeados", listOf(tone(0, length = 50)), 0).single().speed)
        // As fast as the voice itself: its own pace.
        assertEquals(1f, PlayerTune.parts("quinze letras ok", listOf(tone(0, length = 40, gap = 0), tone(0, length = 30, gap = 0), tone(0, length = 30)), 0).single().speed, 0.15f)
        // Past the words with a tune, the voice's own.
        val untuned = PlayerTune.parts("um, dois", emptyList(), -30)
        assertEquals(listOf("um, dois"), untuned.map { it.text })
        assertEquals(1f, untuned[0].speed)
        assertEquals(-PlayerTune.GAIN_DB_MOST, untuned[0].gainDb)
    }
}
