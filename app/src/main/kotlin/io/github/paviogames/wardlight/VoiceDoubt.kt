package io.github.paviogames.wardlight

import android.content.Context
import java.io.File

/**
 * Whether the game's own recognizer, held to its list ([VoiceGrammar]), may
 * have heard wrong. Measured on the say the list heard: a word it could not
 * place ("[unk]", something said that is not in the list), a word it was
 * unsure of (under [CONF_LEAST]: of the words above 0.95 nearly all are
 * right, of those under 0.5 most are wrong), or voice where it heard no
 * word ([UNCOVERED_MS] of it: the list leaves out what it does not know).
 * Unsure, a fast device hears the say again with no list (the resident
 * says "hm?" meanwhile), and a slow one asks for it again.
 */
object VoiceDoubt {
    const val CONF_LEAST = 0.6f
    const val UNCOVERED_MS = 400

    /** Around each word heard, its edges (the recognizer's times are a little short). */
    const val EDGE_MS = 100

    /** The loudness looked at, in stretches of this long. */
    const val STRETCH_MS = 20

    /** Whether [said] may be wrong, with [pcm] (16 kHz) the recording it was heard from. */
    fun unsure(said: VoiceTalk.Said, pcm: ShortArray?, rate: Int = Recording.RATE): Boolean {
        if (said.unknown) return true
        if (said.words.any { it.conf < CONF_LEAST }) return true
        if (pcm == null) return false
        // Times only when each word has them: otherwise only a say with no words at all is measured.
        if (said.text.isNotEmpty() && said.words.isEmpty()) return false
        return uncoveredMs(pcm, rate, said.words) >= UNCOVERED_MS
    }

    /**
     * How many ms of [pcm] are voice that no word of [words] covers: the
     * stretches louder than the quiet of the recording by far, outside every
     * word (and its edges).
     */
    fun uncoveredMs(pcm: ShortArray, rate: Int, words: List<VoiceGrammar.TimedWord>): Int {
        val step = rate * STRETCH_MS / 1000
        if (step <= 0 || pcm.size < step) return 0
        val loud = FloatArray(pcm.size / step) { k ->
            var sum = 0.0
            for (i in k * step until (k + 1) * step) sum += pcm[i].toDouble() * pcm[i]
            kotlin.math.sqrt(sum / step).toFloat()
        }
        val sorted = loud.sorted()
        val quiet = sorted[sorted.size / 10]
        val peak = sorted.last()
        if (peak < VOICE_LEAST) return 0 // nothing said loud enough to be voice
        val voice = maxOf(quiet * 4f, peak * 0.1f, VOICE_LEAST)
        var ms = 0
        for (k in loud.indices) {
            if (loud[k] < voice) continue
            val at = k * STRETCH_MS + STRETCH_MS / 2
            if (words.none { at >= it.startMs - EDGE_MS && at <= it.endMs + EDGE_MS }) ms += STRETCH_MS
        }
        return ms
    }

    /** Under this (of 32768), a recording is quiet: no voice in it. */
    const val VOICE_LEAST = 300f
}

/**
 * The player's own words: what the recognizer's list did not have and
 * they said anyway (heard again with no list, [VoskListener.hearAgain]) or
 * wrote ([VoiceWriteRow]). They join the list from then on, the latest
 * first, up to [MOST]; with them it comes to hear each player's way of
 * speaking, their slang too. Kept in a file of this device (written by the
 * game's process, where the player speaks), and carried with the profile
 * to another device (BlocksBackup, "words").
 */
object VoicePlayerWords {
    const val MOST = 200
    const val LETTERS_MOST = 24

    private fun file(context: Context) = File(File(context.filesDir, "voice"), "player-words.txt")

    /** The words, the latest first. */
    fun all(context: Context): List<String> = runCatching { parse(file(context).readText()) }.getOrDefault(emptyList())

    /** [words] said or written: to the front, without those in [known] (the list has them already). */
    fun learn(context: Context, words: Collection<String>, known: Set<String> = emptySet()) {
        val new = words.mapNotNull { clean(it) }.filter { it !in known }
        if (new.isEmpty()) return
        write(context, merged(all(context), new))
    }

    /** The list after [new] were said: those to the front, in the order said, the oldest dropped past [MOST]. */
    fun merged(old: List<String>, new: List<String>): List<String> = (new.distinct() + old).distinct().take(MOST)

    /** As the profile carries them: the words, separated by commas. */
    fun text(context: Context): String = all(context).joinToString(",")

    /** The words a profile brought ([text] of another device), in place of these. */
    fun restore(context: Context, text: String) = write(context, parse(text))

    /** A word as the list takes it: lower case, letters, digits and the apostrophe; null when it is not one. */
    fun clean(word: String): String? {
        val w = word.lowercase().filter { it.isLetterOrDigit() || it == '\'' }
        return w.takeIf { it.length in 2..LETTERS_MOST && it.any { c -> c.isLetter() } }
    }

    fun parse(text: String): List<String> = text.split(',', '\n').mapNotNull { clean(it.trim()) }.distinct().take(MOST)

    private fun write(context: Context, words: List<String>) {
        runCatching {
            val f = file(context)
            f.parentFile?.mkdirs()
            val tmp = File(f.parentFile, f.name + ".tmp")
            tmp.writeText(words.joinToString("\n"))
            if (!tmp.renameTo(f)) {
                f.delete()
                tmp.renameTo(f)
            }
        }
    }
}
