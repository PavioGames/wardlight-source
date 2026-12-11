package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.sin

class VoiceDoubtTest {
    private val rate = 16000

    /** A recording: quiet, with a tone where [voice] says (ms from, ms to). */
    private fun recording(ms: Int, vararg voice: Pair<Int, Int>): ShortArray = ShortArray(ms * rate / 1000) { i ->
        val at = i * 1000 / rate
        val loud = voice.any { at >= it.first && at < it.second }
        val noise = ((i * 7919) % 61 - 30).toDouble() // a little hiss
        (noise + if (loud) 6000 * sin(2 * PI * 180 * i / rate) else 0.0).toInt().toShort()
    }

    private fun word(w: String, from: Int, to: Int, conf: Float = 1f) = VoiceGrammar.TimedWord(w, from, to, conf)

    @Test
    fun voiceNoWordCoversIsDoubt() {
        val pcm = recording(2000, 200 to 600, 900 to 1500)
        // Both stretches of voice are words: nothing left over.
        val both = listOf(word("oi", 200, 600), word("tudo", 900, 1500))
        assertEquals(0, VoiceDoubt.uncoveredMs(pcm, rate, both))
        assertTrue(!VoiceDoubt.unsure(VoiceTalk.Said("oi tudo", VoiceGrammar.times(both), both), pcm))
        // The second said but not heard as a word (the list did not have it): 600 ms of voice over.
        val one = listOf(word("oi", 200, 600))
        assertTrue(kotlin.math.abs(VoiceDoubt.uncoveredMs(pcm, rate, one) - 600) <= 40)
        assertTrue(VoiceDoubt.unsure(VoiceTalk.Said("oi", VoiceGrammar.times(one), one), pcm))
        // Nothing heard at all, with voice in it: unsure; a quiet recording is not.
        assertTrue(VoiceDoubt.unsure(VoiceTalk.Said("", null), pcm))
        assertTrue(!VoiceDoubt.unsure(VoiceTalk.Said("", null), recording(1000)))
    }

    @Test
    fun anUnknownOrAnUnsureWordIsDoubt() {
        val pcm = recording(1000, 200 to 600)
        val oi = listOf(word("oi", 200, 600))
        assertTrue(VoiceDoubt.unsure(VoiceTalk.Said("oi", VoiceGrammar.times(oi), oi, unknown = true), pcm))
        val unsure = listOf(word("oi", 200, 600, 0.5f))
        assertTrue(VoiceDoubt.unsure(VoiceTalk.Said("oi", VoiceGrammar.times(unsure), unsure), null))
        // Words without times (the phone's recognizer): only what it said is looked at.
        assertTrue(!VoiceDoubt.unsure(VoiceTalk.Said("oi", null), recording(2000, 0 to 2000)))
    }

    @Test
    fun thePlayersWordsGoToTheFront() {
        assertEquals(listOf("uai", "trem", "farol"), VoicePlayerWords.merged(listOf("farol", "trem"), listOf("uai", "trem")))
        val many = (1..VoicePlayerWords.MOST).map { "w$it" }
        val after = VoicePlayerWords.merged(many, listOf("novo"))
        assertEquals(VoicePlayerWords.MOST, after.size)
        assertEquals("novo", after.first())
        assertTrue("w${VoicePlayerWords.MOST}" !in after) // the oldest goes
        // Only words: lower case, no marks, not too short or long, not only digits.
        assertEquals("tábua", VoicePlayerWords.clean("Tábua!"))
        assertNull(VoicePlayerWords.clean("a"))
        assertNull(VoicePlayerWords.clean("123"))
        assertNull(VoicePlayerWords.clean("x".repeat(VoicePlayerWords.LETTERS_MOST + 1)))
        assertEquals(listOf("uai", "trem"), VoicePlayerWords.parse("uai,trem,,uai,\n?,a"))
    }
}
