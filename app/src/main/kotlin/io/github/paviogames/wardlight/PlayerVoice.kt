package io.github.paviogames.wardlight

import kotlin.math.pow

/**
 * Another player's voice, played together: what
 * they said crosses as words, with a few numbers of how each was said
 * (game/voice.c, VoiceTone), never as sound,
 * and this device says it in the residents' voice ([PiperSpeaker]), in the
 * voice the speaker chose in their profile, as they said it: a part's pace,
 * its pitch and its loudness, and a question or a shout at its end.
 */
object PlayerTune {
    /** A word's tune (VoiceTone): quarter tones, dB, 10 ms. */
    data class Tone(val pitch: Int, val rise: Int, val loud: Int, val length: Int, val gap: Int) {
        val voiced: Boolean get() = pitch != UNVOICED
    }

    /** A say of another player, as the game hands it over ([read]). */
    data class Say(val text: String, val tones: List<Tone>, val level: Int, val voice: Char, val gain: Float)

    /** A part of a say ([PiperVoices.parts]), with how it is said: [speed] times the voice's pace, [semitones] over its pitch. */
    data class Part(val text: String, val speed: Float = 1f, val semitones: Float = 0f, val gainDb: Float = 0f)

    const val UNVOICED = -128

    /** What the game hands over (NativeGame.playerSaid): its gain by distance (0 to 100), then the say as it crossed (VoiceSaid). */
    const val SAY_BYTES = 1 + 248
    private const val TONES = 24

    /** [bytes] as a [Say], or null when they are not one. */
    fun read(bytes: ByteArray?): Say? {
        if (bytes == null || bytes.size != SAY_BYTES) return null
        val gain = (bytes[0].toInt() and 0xff).coerceIn(0, 100) / 100f
        val at = 1
        val words = (bytes[at].toInt() and 0xff) or ((bytes[at + 1].toInt() and 0xff) shl 8) or
            ((bytes[at + 2].toInt() and 0xff) shl 16) or (bytes[at + 3].toInt() shl 24)
        if (words !in 0..TONES) return null
        val tones = (0 until words).map { k ->
            val t = at + 4 + 5 * k
            Tone(bytes[t].toInt(), bytes[t + 1].toInt(), bytes[t + 2].toInt(), bytes[t + 3].toInt() and 0xff, bytes[t + 4].toInt() and 0xff)
        }
        val textAt = at + 4 + 5 * TONES
        var end = textAt
        while (end < textAt + 121 && bytes[end] != 0.toByte()) end++
        val text = String(bytes, textAt, end - textAt, Charsets.UTF_8).trim()
        if (text.isEmpty()) return null
        val level = bytes[textAt + 121].toInt()
        val voice = (bytes[textAt + 122].toInt() and 0xff).toChar()
        return Say(text, tones, level, if (voice == 'm') 'm' else 'f', gain)
    }

    /** Some 15 letters a second: how fast the residents' voice speaks at its own pace. */
    const val LETTERS_PER_SECOND = 15f

    /**
     * [text], with the tune of its words ([tones], the first of them; past
     * them, its own), in the parts the voice says one at a time: each as
     * fast as its words were said against their letters, its pitch moved by
     * theirs (up to [SEMITONES_MOST] either way, over the voice the speaker
     * chose), as loud as they were and as the say was ([level]); and at its
     * end, a "?" where the voice rose by more than two semitones, a "!"
     * where the say came louder than the speaker's usual by [SHOUT_DB] or
     * more, when the words did not end with either already.
     */
    fun parts(text: String, tones: List<Tone>, level: Int): List<Part> {
        val words = text.split(' ').filter { it.isNotEmpty() }
        var spoken = words.joinToString(" ")
        val last = tones.getOrNull(words.size - 1)
        if (spoken.isNotEmpty() && spoken.last() !in ENDS) {
            if (last != null && last.voiced && last.rise > RISE_QUESTION) spoken += "?"
            else if (level >= SHOUT_DB) spoken += "!"
        }
        var word = 0
        return PiperVoices.parts(spoken).map { part ->
            val n = part.split(' ').count { it.isNotEmpty() }
            val mine = tones.subList(word.coerceAtMost(tones.size), (word + n).coerceAtMost(tones.size))
            word += n
            if (mine.isEmpty()) return@map Part(part, gainDb = gainOf(0f, level))
            // Its words and the pauses between them, against their letters.
            val tenths = mine.sumOf { it.length } + mine.dropLast(1).sumOf { it.gap }
            val letters = part.count { it.isLetterOrDigit() }
            val speed = if (tenths > 0 && letters > 0) (letters / (tenths / 100f)) / LETTERS_PER_SECOND else 1f
            val voiced = mine.filter { it.voiced }
            val semitones = if (voiced.isEmpty()) 0f else voiced.sumOf { it.pitch } / (voiced.size * 4f)
            Part(
                part,
                speed.coerceIn(SPEED_LEAST, SPEED_MOST),
                semitones.coerceIn(-SEMITONES_MOST, SEMITONES_MOST),
                gainOf(mine.sumOf { it.loud } / mine.size.toFloat(), level),
            )
        }
    }

    private fun gainOf(loud: Float, level: Int): Float = (loud + level).coerceIn(-GAIN_DB_MOST, GAIN_DB_HEADROOM)

    /** The pitch and pace the speaker's profile [voice] gives the one residents' voice (a man's): a woman's four semitones up. */
    fun voiceOf(voice: Char): Pair<Float, Float> = if (voice == 'm') 1f to 1f else 2f.pow(4f / 12f) to 1f

    private const val ENDS = ".!?…"
    const val RISE_QUESTION = 8 // quarter tones: two semitones
    const val SHOUT_DB = 6
    const val SEMITONES_MOST = 3f
    const val SPEED_LEAST = 0.75f
    const val SPEED_MOST = 1.35f
    const val GAIN_DB_MOST = 12f
    const val GAIN_DB_HEADROOM = 3f
}
