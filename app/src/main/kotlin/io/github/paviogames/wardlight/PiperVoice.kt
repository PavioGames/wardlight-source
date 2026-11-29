package io.github.paviogames.wardlight

import android.content.Context
import java.io.File
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import kotlin.math.pow

/**
 * The residents' own voice: Piper, a neural speech synthesizer that runs
 * offline, through sherpa-onnx (Apache-2.0; game/third_party/README.md).
 * One package, got once in the settings like the recognizer's model: the
 * Brazilian voice "cadu" (CC0 data on a CC0 base), with what espeak-ng
 * needs for Portuguese (GPL-3.0), made by game/tools/piper_pack.py and
 * kept in our copy (the release "pacotes-de-voz" of wardlight-mods). Each
 * resident sounds their own from that one voice: their pitch, and so their
 * timbre, and their pace ([PiperSpeaker.say]). Without the package (or in
 * English) the phone's voice speaks, as before.
 */
object PiperVoices {
    /** The package: the zip game/tools/piper_pack.py makes, by its size and SHA-256. */
    val PORTUGUESE = VoskModels.Model(
        "pt", "wardlight-voice-pt-1", 13_928_374, "97e1d0a267bac5b7c0b711e75c896fc52629ecf3c6994159eed7bf86fa2049e2",
        folder = "piper", sources = listOf("${VoskModels.MIRROR}/wardlight-voice-pt-1.zip"),
    )

    /** The package for the app's language, or null (only Portuguese has one). */
    fun forApp(context: Context): VoskModels.Model? = if (AppLanguage.gameCode(context) == "pt") PORTUGUESE else null

    /** Where its files are, once it is all there (the zip's own folder in it); null before. */
    fun ready(context: Context): File? {
        val pack = forApp(context) ?: return null
        return VoskModels.ready(context, pack)?.let { File(it, "wardlight-voice-pt") }?.takeIf { File(it, MODEL).isFile }
    }

    /**
     * A resident's voice made of the one voice: [pitch] (1 its own) moves the
     * voice up or down, and with it the timbre, and [pace] how fast they
     * speak; both from who they are, as the phone's voice is chosen
     * (VoiceTalk.pitchOf), but kept nearer the voice, which a neural voice
     * bears less far.
     */
    fun voiceOf(who: Int, name: Int): Pair<Float, Float> {
        val k = ((who * 7 + name * 13) % 10 + 10) % 10
        val pace = 0.92f + (((who * 5 + name * 3) % 5 + 5) % 5) * 0.04f
        return 0.9f + k * 0.025f to pace
    }

    /**
     * [text] in the parts the voice makes one at a time: cut after each
     * comma and each sentence's end, the pieces joined again while they fit
     * in [PART_CHARS] (about 2 s), and a piece longer than [PART_MOST]
     * without any comma cut at the space nearest its middle. A part at a
     * time, the speech engine holds the memory of one part, not of the
     * whole line, and the
     * first part sounds sooner.
     */
    fun parts(text: String): List<String> {
        val pieces = mutableListOf<String>()
        var from = 0
        for (i in text.indices) {
            if (text[i] in CUTS && (i + 1 == text.length || text[i + 1].isWhitespace())) {
                pieces += text.substring(from, i + 1)
                from = i + 1
            }
        }
        pieces += text.substring(from)
        val out = mutableListOf<String>()
        for (piece in pieces.map { it.trim() }.filter { it.isNotEmpty() }.flatMap(::halves)) {
            val last = out.lastOrNull()
            if (last != null && last.length + 1 + piece.length <= PART_CHARS) out[out.size - 1] = "$last $piece" else out += piece
        }
        return out
    }

    private fun halves(piece: String): List<String> {
        if (piece.length <= PART_MOST) return listOf(piece)
        val middle = piece.length / 2
        val at = (0 until piece.length).filter { piece[it] == ' ' }.minByOrNull { kotlin.math.abs(it - middle) }
            ?: return listOf(piece)
        return halves(piece.substring(0, at).trim()) + halves(piece.substring(at + 1).trim())
    }

    /** Where a part may end: after a comma or a sentence's end (followed by a space or the end). */
    private const val CUTS = ",;:.!?…"

    /** About 2 s of the voice (some 15 letters a second): parts are joined up to this... */
    const val PART_CHARS = 32

    /** ...and one longer than this is cut in two. */
    const val PART_MOST = 48

    const val MODEL = "pt_BR-cadu-medium.onnx"
}

/**
 * Says the residents' lines with [PiperVoices]: made on a thread of its own,
 * a part at a time ([PiperVoices.parts], cut at the commas, about 2 s each),
 * and played on another as each part is ready, so that the voice starts
 * once the first part is made and never holds more than a part's worth of
 * memory. The pitch is the rate it is played at, and the pace
 * is asked of the voice so that the two together keep the pace asked: one
 * voice, many people. The voice stays open while the game runs (its memory
 * counted, [VoiceMemory]), unless a cut of the game's memory has [letGo]
 * close it when the conversation leaves the screen.
 */
class PiperSpeaker(private val context: Context) {
    private val worker: ExecutorService = Executors.newSingleThreadExecutor { Thread(it, "voice-piper") }
    private val player: ExecutorService = Executors.newSingleThreadExecutor { Thread(it, "voice-piper-play") }
    private var tts: com.k2fsa.sherpa.onnx.OfflineTts? = null // only on the worker
    private var longest = 0f // the longest part made since it opened, in seconds (only on the worker)
    private var track: android.media.AudioTrack? = null
    @Volatile private var line = 0

    private fun open(): com.k2fsa.sherpa.onnx.OfflineTts? {
        tts?.let { return it }
        val dir = PiperVoices.ready(context) ?: return null
        val config = com.k2fsa.sherpa.onnx.OfflineTtsConfig(
            model = com.k2fsa.sherpa.onnx.OfflineTtsModelConfig(
                vits = com.k2fsa.sherpa.onnx.OfflineTtsVitsModelConfig(
                    model = File(dir, PiperVoices.MODEL).path,
                    tokens = File(dir, "tokens.txt").path,
                    dataDir = File(dir, "espeak-ng-data").path,
                ),
                numThreads = 2,
                provider = "cpu",
            ),
            maxNumSentences = 1,
        )
        tts = runCatching { com.k2fsa.sherpa.onnx.OfflineTts(null, config) }.getOrNull()
        longest = 0f
        VoiceMemory.piper = if (tts != null) VoiceMemory.piperHolds(0f) else 0L
        return tts
    }

    /** Opens the voice ahead, so that the first line is not slow. */
    fun prepare() {
        worker.execute { open() }
    }

    /**
     * Says [text] in the voice of [who] and [name] (the game's talk_who and
     * talk_name), dropping what it was saying. Returns false when the voice
     * is not there (then the phone's voice should say it).
     */
    fun say(text: String, who: Int, name: Int): Boolean {
        val (pitch, pace) = PiperVoices.voiceOf(who, name)
        return say(PiperVoices.parts(text).map { PlayerTune.Part(it) }, pitch, pace, PiperVolume.residents)
    }

    /**
     * Says [parts] in the voice at [pitch] and [pace] (1 its own), each part
     * with its own pace, pitch and loudness over those ([PlayerTune.parts]:
     * another player's say, as they said it), all at [gain] (1 as loud as
     * the residents), dropping what it was saying. Returns false when the
     * voice is not there.
     */
    fun say(parts: List<PlayerTune.Part>, pitch: Float, pace: Float, gain: Float): Boolean {
        if (PiperVoices.ready(context) == null) return false
        val mine = ++line
        stopPlaying()
        for (part in parts) {
            worker.execute {
                if (mine != line) return@execute // another line came first
                val t = open() ?: return@execute
                // The part's pitch is made by playing it faster (resampled below), so it is made that much slower.
                val shift = 2f.pow(part.semitones / 12f)
                val audio = runCatching { t.generate(part.text, 0, pace * part.speed / (pitch * shift)) }.getOrNull() ?: return@execute
                if (audio.samples.isEmpty() || audio.sampleRate <= 0) return@execute
                val seconds = audio.samples.size.toFloat() / audio.sampleRate
                if (seconds > longest) {
                    longest = seconds
                    VoiceMemory.piper = VoiceMemory.piperHolds(longest)
                }
                if (mine != line) return@execute
                val samples = shaped(audio.samples, shift, gain * 10f.pow(part.gainDb / 20f))
                val rate = (audio.sampleRate * pitch).toInt()
                player.execute { if (mine == line) play(mine, samples, rate) }
            }
        }
        return true
    }

    /** [samples] played [shift] times as fast (linearly between samples) and [gain] times as loud, never past full scale. */
    private fun shaped(samples: FloatArray, shift: Float, gain: Float): FloatArray {
        if (shift == 1f && gain == 1f) return samples
        val n = (samples.size / shift).toInt().coerceAtLeast(1)
        return FloatArray(n) { i ->
            val at = i * shift
            val j = at.toInt().coerceAtMost(samples.size - 1)
            val k = (j + 1).coerceAtMost(samples.size - 1)
            ((samples[j] + (samples[k] - samples[j]) * (at - j)) * gain).coerceIn(-1f, 1f)
        }
    }

    /** One part of line [mine], after the parts before it (on the player's thread). */
    private fun play(mine: Int, samples: FloatArray, rate: Int) {
        val t = synchronized(this) { track?.takeIf { it.sampleRate == rate } } ?: newTrack(rate) ?: return
        synchronized(this) {
            if (mine != line) return
            if (track !== t) {
                track?.release()
                track = t
            }
            runCatching {
                if (t.playState != android.media.AudioTrack.PLAYSTATE_PLAYING) {
                    t.flush() // what a line hushed had left
                    t.play()
                }
            }
        }
        var at = 0
        while (at < samples.size && mine == line) { // a tenth of a second at a time, so a hush is heard at once
            val n = minOf(samples.size - at, rate / 10)
            val wrote = runCatching { t.write(samples, at, n, android.media.AudioTrack.WRITE_BLOCKING) }.getOrDefault(-1)
            if (wrote <= 0) return
            at += wrote
        }
    }

    private fun newTrack(rate: Int): android.media.AudioTrack? {
        val attributes = android.media.AudioAttributes.Builder()
            .setUsage(android.media.AudioAttributes.USAGE_GAME)
            .setContentType(android.media.AudioAttributes.CONTENT_TYPE_SPEECH)
            .build()
        val format = android.media.AudioFormat.Builder()
            .setEncoding(android.media.AudioFormat.ENCODING_PCM_FLOAT)
            .setSampleRate(rate)
            .setChannelMask(android.media.AudioFormat.CHANNEL_OUT_MONO)
            .build()
        val least = android.media.AudioTrack.getMinBufferSize(
            rate, android.media.AudioFormat.CHANNEL_OUT_MONO, android.media.AudioFormat.ENCODING_PCM_FLOAT,
        )
        return runCatching {
            android.media.AudioTrack.Builder()
                .setAudioAttributes(attributes)
                .setAudioFormat(format)
                .setTransferMode(android.media.AudioTrack.MODE_STREAM)
                .setBufferSizeInBytes(maxOf(least, rate)) // a quarter of a second
                .build()
        }.getOrNull()
    }

    private fun stopPlaying() {
        synchronized(this) {
            runCatching {
                track?.pause() // silent at once...
                track?.flush()
                track?.stop() // ...and a write waiting on it returns
            }
        }
    }

    /** Stops speaking. */
    fun hush() {
        line++
        stopPlaying()
    }

    /** A cut of the game's memory, the conversation gone: the voice closes until the next line. */
    fun letGo() {
        worker.execute {
            tts?.release()
            tts = null
            longest = 0f
            VoiceMemory.piper = 0L
        }
    }

    fun close() {
        hush()
        worker.execute {
            tts?.release()
            tts = null
            VoiceMemory.piper = 0L
        }
        worker.shutdown()
        player.execute {
            synchronized(this) {
                track?.release()
                track = null
            }
        }
        player.shutdown()
    }
}

/**
 * What the voice holds open, the recognizer's model and the residents'
 * voice together, told to the game's memory ceiling (game/memory.c,
 * NativeGame.voiceMemory).
 */
object VoiceMemory {
    private const val MB = 1L shl 20

    /** The recognizer's model open: measured, 92 MB, 100 after a few says with the list of phrases. */
    const val VOSK = 95 * MB

    /** And with a second recognizer hearing with no list (114 MB measured in all), while it hears. */
    const val VOSK_FREE = 15 * MB

    /** The residents' voice open (46 MB measured), and what each second of the longest part it made since adds (it keeps that). */
    const val PIPER = 50 * MB
    const val PIPER_PER_SECOND = 25 * MB

    /** What the residents' voice holds, its longest part [seconds] long. */
    fun piperHolds(seconds: Float): Long = PIPER + (PIPER_PER_SECOND * seconds).toLong()

    @Volatile var vosk = 0L
        set(value) {
            field = value
            tell()
        }

    @Volatile var piper = 0L
        set(value) {
            field = value
            tell()
        }

    private fun tell() {
        runCatching { NativeGame.voiceMemory(vosk + piper) }
    }
}

/** How loud the voices this plays are, the main volume and each kind's (BlocksSession.applySettings). */
object PiperVolume {
    @Volatile var residents = 1f
    @Volatile var players = 1f
}
