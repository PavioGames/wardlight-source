package io.github.paviogames.wardlight

import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.speech.RecognitionListener
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import android.speech.tts.TextToSpeech
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import java.text.Normalizer
import java.util.Locale

/**
 * What the player meant by what they said aloud to a survivor: the game's
 * VOICE_* (game/voice.c), whose numbers cross to the host in SharedIo
 * (voice_intent). Phase 1: a few
 * intentions, found by their words in Portuguese and English whichever
 * language the app shows (a player may speak either).
 */
object VoiceIntents {
    const val NONE = 0
    const val GREET = 1
    const val NAME = 2
    const val HOW = 3
    const val NEED = 4
    const val WORK = 5
    const val YES = 6
    const val NO = 7
    const val THANKS = 8
    const val HUH = 9

    /** Not sure what was said: the one spoken to says "hm?" while it is heard again (VoiceTalk, plan B). */
    const val THINK = 10

    /** Or'd with an intention the player wrote for what was not understood aloud (game/voice.c, VOICE_WRITTEN). */
    const val WRITTEN = 0x80

    /**
     * The words of each intention as they are said, in Portuguese and in
     * English, first the ones that win: "oi, qual é o seu nome?" asks the
     * name, not only says hello. A phrase matches whole words ("oi" is not
     * in "noite"), accents and case aside. The same phrases are what the
     * game's own recognizer listens for ([VoiceGrammar]).
     */
    private val SAID: List<Triple<Int, List<String>, List<String>>> = listOf(
        Triple(
            THANKS,
            listOf("obrigado", "obrigada", "obrigadão", "valeu", "agradeço", "brigado", "brigada"),
            listOf("thank you", "thanks", "thank", "cheers", "much appreciated"),
        ),
        Triple(
            NAME,
            listOf(
                "seu nome", "teu nome", "qual o nome", "qual é o nome", "como se chama", "como você se chama", "como te chamas",
                "quem é você", "quem é tu", "quem és tu",
            ),
            listOf("your name", "who are you", "what's your name", "what is your name", "what do they call you"),
        ),
        Triple(
            HOW,
            listOf("como vai", "como você está", "como está", "como estás", "tudo bem", "tudo bom", "como anda", "como tem passado"),
            listOf("how are you", "how are things", "how is it going", "how's it going", "how do you do", "you okay", "you ok", "are you ok"),
        ),
        Triple(
            NEED,
            listOf("precisa", "precisando", "do que você precisa", "falta alguma coisa", "posso ajudar", "quer ajuda", "te ajudar"),
            listOf("need", "needs", "can i help", "help you", "anything i can do"),
        ),
        Triple(
            WORK,
            listOf("trabalhar", "trabalho", "trabalha", "serviço", "tarefa", "ajuda aqui", "me ajuda"),
            listOf("work", "job", "task", "help me"),
        ),
        Triple(
            NO,
            listOf("não", "nem pensar", "agora não", "deixa pra lá", "nunca", "negativo"),
            listOf("no", "nope", "no thanks", "not now", "never mind", "nah"),
        ),
        Triple(
            YES,
            listOf("sim", "aceito", "claro", "fechado", "combinado", "pode ser", "beleza", "tá bom", "ok", "certo", "feito"),
            listOf("yes", "yeah", "yep", "sure", "deal", "alright", "all right", "of course", "i accept", "okay"),
        ),
        Triple(
            GREET,
            listOf("oi", "olá", "bom dia", "boa tarde", "boa noite", "e aí", "opa", "salve"),
            listOf("hi", "hello", "hey", "good morning", "good afternoon", "good evening", "howdy", "greetings"),
        ),
    )

    /** The same, as they are compared: each intention's phrases in both languages, written as [normalize] writes. */
    private val WORDS: List<Pair<Int, List<String>>> =
        SAID.map { (intent, pt, en) -> intent to (pt + en).map { normalize(it) } + if (intent == GREET) listOf("eae") else emptyList() }

    /** Every phrase of the intentions in one language ([portuguese] or English), as said. */
    fun phrases(portuguese: Boolean): List<String> = SAID.flatMap { if (portuguese) it.second else it.third }

    /** [text] as the words are written: lower case, no accents, punctuation as spaces. */
    fun normalize(text: String): String =
        Normalizer.normalize(text.lowercase(Locale.ROOT), Normalizer.Form.NFD)
            .replace(Regex("\\p{Mn}+"), "")
            .replace("'", "")
            .replace(Regex("[^a-z0-9]+"), " ")
            .trim()

    /** The intention in [text] (what the recognizer heard), or [HUH] when there is none. */
    fun match(text: String): Int {
        val said = " " + normalize(text) + " "
        if (said.isBlank()) return HUH
        // "Não, obrigado" turns down: a no first wins over the thanks after it.
        if (said.substringAfter(' ').substringBefore(' ') in setOf("nao", "no", "nope", "nah")) return NO
        for ((intent, phrases) in WORDS) if (phrases.any { said.contains(" $it ") }) return intent
        return HUH
    }

    /** The first of [heard] (the recognizer's guesses, best first) that means something, or [HUH]. */
    fun matchAny(heard: List<String>): Int = heard.map { match(it) }.firstOrNull { it != HUH } ?: HUH
}

/**
 * What a say came to: the intention ([VoiceIntents]), the words heard (null
 * when nothing was), what was recorded (for the survivors' ear and the
 * tune of the say), and when each word was said (start and end in ms from
 * the recording's start, two a word; null when the recognizer does not say).
 */
typealias Heard = (intent: Int, text: String?, pcm: ShortArray?, said: VoiceTalk.Said?) -> Unit

/**
 * The player speaking to a survivor and the survivor answering aloud, on
 * the phone only: the phone's own recognizer, made to work on the device
 * ([SpeechRecognizer.createOnDeviceSpeechRecognizer], Android 12 and up),
 * or, where the phone offers apps none (the M12), the game's own, Vosk,
 * once its model is got in the settings ([VoskModels]); with neither,
 * [available] is false and no button shows. The answer is said by the
 * phone's voice ([TextToSpeech]) with a voice that needs no network.
 * Nothing heard is kept; what was said goes to the game as a
 * [VoiceIntents] number, and, playing alone, the recording to the ear.
 * Made and used on the main thread.
 */
class VoiceTalk(private val context: Context) {
    private var recognizer: SpeechRecognizer? = null
    private var tts: TextToSpeech? = null
    private var ttsReady = false
    private var ttsVoice = false // a voice that needs no network was found
    private var pending: Pair<String, Float>? = null

    private val portuguese get() = AppLanguage.gameCode(context) == "pt"
    private val locale: Locale get() = if (portuguese) Locale.forLanguageTag("pt-BR") else Locale.US

    /** The phone's own recognizer works on the device. */
    private val phoneHears: Boolean = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && runCatching {
        SpeechRecognizer.isOnDeviceRecognitionAvailable(context)
    }.getOrDefault(false)

    private var vosk: VoskListener? = null
    private var voskReady = false
    private var voskLooked = 0L
    private var voskEnd: (() -> Unit)? = null

    /** The game's own recognizer has its model (looked for again every two seconds: it may be got mid-game). */
    private fun voskHears(): Boolean {
        val now = android.os.SystemClock.uptimeMillis()
        if (voskLooked == 0L || now - voskLooked > 2000) {
            voskLooked = now
            voskReady = VoskModels.ready(context) != null
        }
        return voskReady
    }

    /** Whether this phone can hear the player on the device (and so whether the button shows). */
    val available: Boolean get() = phoneHears || voskHears()

    /**
     * The game is on screen: the game's own recognizer opens its model ahead
     * (and keeps it open), and so does the residents' voice, unless the
     * game's memory is cut ([memoryCut], BlocksStats.memoryCut): then the
     * voice opens only for a line.
     */
    fun prepare(memoryCut: Int = 0) {
        if (!phoneHears && voskHears()) (vosk ?: VoskListener(context).also { vosk = it }).prepare()
        if (memoryCut < MEMORY_CUT_VOICE && PiperVoices.ready(context) != null) piper.prepare()
    }

    private val piper = PiperSpeaker(context)

    /**
     * Says a resident's line aloud: with their own voice made of the
     * residents' voice (Piper, [PiperSpeaker]) when its package is there,
     * else with the phone's voice at their pitch.
     */
    fun say(text: String, who: Int, name: Int) {
        heardAround(text)
        if (!piper.say(text, who, name)) speak(text, pitchOf(who, name))
    }

    /** The words just said around the player, latest first: an answer is often in the words of what was said to them. */
    @Volatile private var recent: List<String> = emptyList()

    private fun heardAround(text: String) {
        recent = (VoiceGrammar.clean(text).split(' ').filter { it.length > 1 } + recent).distinct().take(RECENT_MOST)
    }

    /**
     * Says another player's say aloud ([PlayerTune]): in the residents'
     * voice, in the voice of the speaker's profile, as they said it, and as
     * loud as their distance lets it be heard; with the phone's voice when
     * the residents' voice is not there.
     */
    fun sayPlayer(say: PlayerTune.Say) {
        heardAround(say.text)
        val (pitch, pace) = PlayerTune.voiceOf(say.voice)
        if (!piper.say(PlayerTune.parts(say.text, say.tones, say.level), pitch, pace, say.gain * PiperVolume.players)) speak(say.text, pitch)
    }

    /** The conversation left the screen with the game's memory cut: the residents' voice gives its memory back until the next line. */
    fun letGo() {
        piper.letGo()
    }

    /** The recognizer would not take what the app recorded: from then on it listens itself, and the ear hears nothing. */
    private var feedFailed = false
    private var recording: Recording? = null

    /**
     * Starts listening. [onPartial] gets what has been heard so far;
     * [onHeard] once, at the end, the intention (or [VoiceIntents.HUH] when
     * nothing made sense), the words heard (null when nothing was said, or
     * it could not listen) and, from Android 13, what was recorded, for the
     * survivors' ear ([NativeGame.hear], 16 kHz): the app records the voice
     * and the recognizer hears that same recording, so both hear it at once;
     * and, from the game's own recognizer, when each word was said ([Heard]).
     */
    fun listen(onPartial: (String) -> Unit, onHeard: Heard, words: List<String> = emptyList(), onThink: (String) -> Unit = {}) {
        if (!phoneHears && voskHears()) return listenVosk(onPartial, onHeard, words, onThink)
        if (!phoneHears || Build.VERSION.SDK_INT < Build.VERSION_CODES.S) return onHeard(VoiceIntents.NONE, null, null, null)
        // The phone's own recognizer hears everyday speech: what it heard goes to the other players as it is, without times.
        val r = recognizer ?: SpeechRecognizer.createOnDeviceSpeechRecognizer(context).also { recognizer = it }
        recording?.stop()
        val rec = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU && !feedFailed) Recording.start(context) else null
        recording = rec
        var done = false
        var anything = false // the recognizer gave something back: it took the recording
        fun finish(intent: Int, text: String?) {
            if (!done) {
                done = true
                val pcm = rec?.let { it.stop(); it.samples() }
                if (recording === rec) recording = null
                onHeard(intent, text, pcm?.takeIf { it.isNotEmpty() }, text?.let { Said(it, null) }) // it does not say when
            }
        }
        r.setRecognitionListener(object : RecognitionListener {
            override fun onReadyForSpeech(params: Bundle?) {}
            override fun onBeginningOfSpeech() {}
            override fun onRmsChanged(rmsdB: Float) {}
            override fun onBufferReceived(buffer: ByteArray?) {}
            override fun onEndOfSpeech() {}
            override fun onEvent(eventType: Int, params: Bundle?) {}
            override fun onPartialResults(partialResults: Bundle?) {
                anything = true
                partialResults?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)?.firstOrNull()?.let(onPartial)
            }
            override fun onResults(results: Bundle?) {
                val heard = results?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION).orEmpty().filter { it.isNotBlank() }
                if (heard.isEmpty()) finish(VoiceIntents.HUH, null) else finish(VoiceIntents.matchAny(heard), heard.first())
            }
            override fun onError(error: Int) {
                // Fed a recording it would not take: it listens itself next time.
                if (rec != null && !anything && error in FEED_ERRORS) feedFailed = true
                // Words that matched nothing: the survivor did not understand. Anything else: as if nothing was said.
                finish(if (error == SpeechRecognizer.ERROR_NO_MATCH) VoiceIntents.HUH else VoiceIntents.NONE, null)
            }
        })
        val intent = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE, locale.toLanguageTag())
            .putExtra(RecognizerIntent.EXTRA_PREFER_OFFLINE, true)
            .putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true)
            .putExtra(RecognizerIntent.EXTRA_MAX_RESULTS, 3)
        if (rec != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            intent.putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE, rec.source)
                .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_CHANNEL_COUNT, 1)
                .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_ENCODING, android.media.AudioFormat.ENCODING_PCM_16BIT)
                .putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_SAMPLING_RATE, Recording.RATE)
        }
        runCatching { r.startListening(intent) }.onFailure { finish(VoiceIntents.NONE, null) }
    }

    /**
     * Listening with the game's own recognizer ([VoskListener]), for
     * [words] besides the intentions (the survivors' names, the words the
     * one spoken to knows), with the list made for this say
     * ([VoiceGrammar.build]): the recording goes to it as it comes, on any
     * Android, and to the ear when the button is let go. When the list may
     * have heard wrong ([VoiceDoubt]): a device fast enough hears the say
     * again with no list (the one spoken to says "hm?" meanwhile,
     * [onThink] with what the list heard), and what that heard and the
     * list did not have becomes the player's ([VoicePlayerWords]); a slow
     * one asks for it again, unless the words that meant something were
     * heard surely.
     */
    private fun listenVosk(onPartial: (String) -> Unit, onHeard: Heard, words: List<String>, onThink: (String) -> Unit) {
        val v = vosk ?: VoskListener(context).also { vosk = it }
        recording?.stop()
        voskEnd?.invoke()
        val listen = ++listens
        val phrases = VoiceGrammar.phrases(portuguese, emptyList(), words, VoiceGrammar.common(context, portuguese), VoicePlayerWords.all(context), recent)
        val listed = phrases.toHashSet()
        v.begin(VoiceGrammar.json(phrases), free = together && VoiceSpeed.keepsUp(context))
        val rec = Recording.start(context, pipe = false, onChunk = { chunk, n -> v.accept(chunk, n, onPartial) })
            ?: return onHeard(VoiceIntents.NONE, null, null, null)
        recording = rec
        voskEnd = {
            voskEnd = null
            rec.stop() // every sample is with the recognizer before its end
            val pcm = rec.samples().takeIf { it.isNotEmpty() }
            if (recording === rec) recording = null
            v.end { said, free ->
                if (listen != listens) return@end // spoken again meanwhile
                // The residents hear by the list; the other players get the free hearing when there was one, everyday speech and all.
                val text = said.text
                val players = free?.takeIf { it.text.isNotEmpty() } ?: said.takeIf { it.text.isNotEmpty() }
                val intent = if (text.isEmpty()) VoiceIntents.NONE else VoiceIntents.match(text)
                // Nothing the recognizer knew: the ear may still know the sound (game/voice.c).
                fun heard(i: Int, t: String, s: VoiceTalk.Said?) = if (t.isEmpty()) onHeard(VoiceIntents.NONE, null, pcm, s) else onHeard(i, t, pcm, s)
                // Heard with no list: understood by that, what it heard joins the player's words.
                fun understood(again: VoiceTalk.Said) {
                    VoicePlayerWords.learn(context, again.words.filter { it.conf >= VoiceDoubt.CONF_LEAST }.map { it.word }, listed)
                    val i = VoiceIntents.match(again.text)
                    heard(if (i != VoiceIntents.HUH || intent == VoiceIntents.NONE) i else intent, again.text, again)
                }
                when {
                    pcm == null || !VoiceDoubt.unsure(said, pcm) -> heard(intent, text, players)
                    free != null && free.text.isNotEmpty() -> understood(free) // played together on a fast device: already heard so
                    VoiceSpeed.keepsUp(context) -> {
                        onThink(text)
                        v.hearAgain(pcm) { again ->
                            if (listen != listens) return@hearAgain
                            if (again != null && again.text.isNotEmpty()) understood(again) else heard(intent, text, players)
                        }
                    }
                    // A slow device: "say that again?", unless the words that meant something were heard surely.
                    intent != VoiceIntents.HUH && intent != VoiceIntents.NONE && said.words.all { it.conf >= VoiceDoubt.CONF_LEAST } -> heard(intent, text, players)
                    else -> onHeard(VoiceIntents.NONE, text.ifEmpty { null }, pcm, players)
                }
            }
        }
    }

    /** Each say listened for: what is heard of an older one, once another has started, is dropped. */
    private var listens = 0

    /** The player let go of the button: what was said so far is the whole of it. */
    fun stopListening() {
        voskEnd?.let { it(); return }
        recording?.stop() // the recognizer reads the end of the recording, and answers
        runCatching { recognizer?.stopListening() }
    }

    /**
     * Says [text] aloud with the phone's voice, at [pitch] (1 the voice's
     * own; each survivor has theirs), dropping what it was saying. Only with
     * a voice that needs no network; with none, the line stays text.
     */
    fun speak(text: String, pitch: Float) {
        val t = tts ?: TextToSpeech(context) { status ->
            ttsReady = status == TextToSpeech.SUCCESS
            if (ttsReady) chooseVoice()
            pending?.let { (line, p) -> pending = null; speak(line, p) }
        }.also { tts = it }
        if (!ttsReady) {
            pending = text to pitch
            return
        }
        if (!ttsVoice) return
        t.setPitch(pitch)
        t.speak(text, TextToSpeech.QUEUE_FLUSH, null, "survivor")
    }

    /** The best voice of the app's language that needs no network, if the phone has one. */
    private fun chooseVoice() {
        val t = tts ?: return
        val voices = runCatching { t.voices }.getOrNull().orEmpty()
            .filter { it.locale.language == locale.language && !it.isNetworkConnectionRequired && !it.features.contains("notInstalled") }
        val best = voices.sortedWith(compareByDescending<android.speech.tts.Voice> { it.locale.country == locale.country }.thenByDescending { it.quality })
            .firstOrNull()
        ttsVoice = best != null && runCatching { t.voice = best }.isSuccess
    }

    /** Stops speaking (the panel went away, or the game paused). */
    fun hush() {
        runCatching { tts?.stop() }
        piper.hush()
    }

    fun close() {
        recording?.stop()
        recording = null
        voskEnd = null
        vosk?.close()
        vosk = null
        piper.close()
        runCatching { recognizer?.destroy() }
        recognizer = null
        runCatching { tts?.shutdown() }
        tts = null
        ttsReady = false
    }

    /** Played together (the other players hear what is said): a fast device also listens with no list ([VoiceSpeed]). */
    @Volatile var together = false

    /** What goes to the other players of a say: its words, and when each was said (start and end in ms, two a word; null: unknown). */
    /**
     * What a recognizer heard: its words, when each was said (start and end
     * of each in turn, ms; null when not for each), each with how sure it
     * was ([words]; empty without times), and whether it heard something it
     * could not place ([unknown], "[unk]"): [VoiceDoubt] tells from them
     * whether it may be wrong.
     */
    class Said(
        val text: String,
        val times: IntArray?,
        val words: List<VoiceGrammar.TimedWord> = emptyList(),
        val unknown: Boolean = false,
    )

    companion object {
        /** From this cut of the game's memory on, the residents' voice is let go of when no conversation shows (game/memory.c, MEMORY_CUT_VOICE). */
        const val MEMORY_CUT_VOICE = 2

        /** The words said around the player that the list takes ([listenVosk]), at most. */
        const val RECENT_MOST = 40

        /** What the recognizer says when it cannot take a recording it is fed. */
        private val FEED_ERRORS = setOf(
            SpeechRecognizer.ERROR_CLIENT, SpeechRecognizer.ERROR_AUDIO, SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED,
        )

        /** A survivor's own pitch, from who they are, between 0.8 and 1.25. */
        fun pitchOf(who: Int, name: Int): Float = 0.8f + (((who * 7 + name * 13) % 10 + 10) % 10) * 0.05f
    }
}

/**
 * The microphone while the button is held: 16 kHz mono, six seconds at
 * most, kept in memory only until the ear has described it ([samples]),
 * and handed as it comes to the recognizer: written to [source], which the
 * phone's reads (Android 13 and up), or given to [onChunk] (the game's
 * own, on its recording thread). Nothing is ever written to a file.
 */
class Recording private constructor(
    private val record: android.media.AudioRecord,
    write: android.os.ParcelFileDescriptor?,
    private val onChunk: ((ShortArray, Int) -> Unit)?,
) {
    /** The end the phone's recognizer reads (RecognizerIntent.EXTRA_AUDIO_SOURCE), when there is a pipe. */
    var source: android.os.ParcelFileDescriptor? = null
        private set
    private val buffer = ShortArray(MOST)
    private var count = 0
    @Volatile private var going = true
    private val thread = Thread({
        val out = write?.let { android.os.ParcelFileDescriptor.AutoCloseOutputStream(it) }
        val chunk = ShortArray(RATE / 20)
        val bytes = ByteArray(chunk.size * 2)
        try {
            while (going) {
                val n = record.read(chunk, 0, chunk.size)
                if (n <= 0) break
                synchronized(buffer) {
                    val room = minOf(n, MOST - count)
                    System.arraycopy(chunk, 0, buffer, count, room)
                    count += room
                }
                onChunk?.invoke(chunk, n)
                if (out != null) {
                    for (k in 0 until n) {
                        bytes[2 * k] = chunk[k].toInt().toByte()
                        bytes[2 * k + 1] = (chunk[k].toInt() shr 8).toByte()
                    }
                    out.write(bytes, 0, 2 * n)
                }
                if (count >= MOST) break
            }
        } catch (_: java.io.IOException) {
            // the recognizer stopped reading
        } finally {
            runCatching { record.stop() }
            record.release()
            runCatching { out?.close() } // the end of the recording, for the recognizer
        }
    }, "voice-recording")

    private var echo: android.media.audiofx.AcousticEchoCanceler? = null
    private var noise: android.media.audiofx.NoiseSuppressor? = null

    /** The phone's echo cancelling and noise suppression on this recording, where it has them. */
    private fun clean() {
        val session = record.audioSessionId
        if (android.media.audiofx.AcousticEchoCanceler.isAvailable()) {
            echo = runCatching { android.media.audiofx.AcousticEchoCanceler.create(session)?.also { it.enabled = true } }.getOrNull()
        }
        if (android.media.audiofx.NoiseSuppressor.isAvailable()) {
            noise = runCatching { android.media.audiofx.NoiseSuppressor.create(session)?.also { it.enabled = true } }.getOrNull()
        }
    }

    /** Stops recording (also when it already stopped). */
    fun stop() {
        going = false
        if (thread.isAlive && Thread.currentThread() !== thread) runCatching { thread.join(500) }
        runCatching { source?.close() }
        runCatching { echo?.release() }
        runCatching { noise?.release() }
        echo = null
        noise = null
    }

    /** What was recorded, once stopped. */
    fun samples(): ShortArray = synchronized(buffer) { buffer.copyOf(count) }

    companion object {
        const val RATE = 16000
        const val MOST = RATE * 6

        /**
         * Starts recording, or null when the microphone cannot be had: with
         * a pipe for the phone's recognizer ([pipe]), and each chunk to
         * [onChunk] as it comes.
         */
        fun start(context: Context, pipe: Boolean = true, onChunk: ((ShortArray, Int) -> Unit)? = null): Recording? {
            if (androidx.core.content.ContextCompat.checkSelfPermission(context, android.Manifest.permission.RECORD_AUDIO) !=
                android.content.pm.PackageManager.PERMISSION_GRANTED
            ) {
                return null
            }
            val least = android.media.AudioRecord.getMinBufferSize(
                RATE, android.media.AudioFormat.CHANNEL_IN_MONO, android.media.AudioFormat.ENCODING_PCM_16BIT,
            )
            if (least <= 0) return null
            val record = runCatching {
                // The way a call records: the phone's own echo cancelling and noise suppression take the game's sound out.
                android.media.AudioRecord(
                    android.media.MediaRecorder.AudioSource.VOICE_COMMUNICATION, RATE, android.media.AudioFormat.CHANNEL_IN_MONO,
                    android.media.AudioFormat.ENCODING_PCM_16BIT, maxOf(least, RATE / 5),
                )
            }.getOrNull() ?: return null
            if (record.state != android.media.AudioRecord.STATE_INITIALIZED) {
                record.release()
                return null
            }
            val ends = if (pipe) runCatching { android.os.ParcelFileDescriptor.createPipe() }.getOrNull() else null
            if ((pipe && ends == null) || runCatching { record.startRecording() }.isFailure) {
                record.release()
                ends?.forEach { it.close() }
                return null
            }
            return Recording(record, ends?.get(1), onChunk).also {
                it.source = ends?.get(0)
                it.clean()
                it.thread.start()
            }
        }
    }
}

/**
 * The button to speak in the conversation with a survivor: held, it
 * listens ([onListening] true, and [onPartial] what has been heard so far);
 * let go, the survivor gets what was said ([onHeard], as [VoiceTalk.listen]
 * gives it: the intention, the words and the recording). The first press asks for the microphone.
 */
@androidx.compose.runtime.Composable
fun VoiceButton(
    voice: VoiceTalk,
    onListening: (Boolean) -> Unit,
    onPartial: (String) -> Unit,
    onHeard: Heard,
    modifier: androidx.compose.ui.Modifier = androidx.compose.ui.Modifier,
    words: () -> List<String> = { emptyList() },
    onThink: (String) -> Unit = {},
) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val noMic = androidx.compose.ui.res.stringResource(R.string.voice_no_mic)
    val ask = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.RequestPermission(),
    ) { granted -> if (!granted) android.widget.Toast.makeText(context, noMic, android.widget.Toast.LENGTH_SHORT).show() }
    var held by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(false) }
    val currentHeard by androidx.compose.runtime.rememberUpdatedState(onHeard)
    val currentListening by androidx.compose.runtime.rememberUpdatedState(onListening)
    val currentPartial by androidx.compose.runtime.rememberUpdatedState(onPartial)
    val currentWords by androidx.compose.runtime.rememberUpdatedState(words)
    val currentThink by androidx.compose.runtime.rememberUpdatedState(onThink)
    androidx.compose.material3.Text(
        androidx.compose.ui.res.stringResource(if (held) R.string.voice_listening else R.string.voice_talk),
        color = androidx.compose.ui.graphics.Color.White,
        style = androidx.compose.material3.MaterialTheme.typography.labelLarge,
        modifier = modifier
            .background(
                if (held) androidx.compose.ui.graphics.Color(0xFFB7472A) else androidx.compose.ui.graphics.Color(0x33FFFFFF),
                androidx.compose.foundation.shape.RoundedCornerShape(16.dp),
            )
            .pointerInput(voice) {
                detectTapGestures(onPress = {
                    val allowed = androidx.core.content.ContextCompat.checkSelfPermission(context, android.Manifest.permission.RECORD_AUDIO) ==
                        android.content.pm.PackageManager.PERMISSION_GRANTED
                    if (!allowed) {
                        ask.launch(android.Manifest.permission.RECORD_AUDIO)
                        return@detectTapGestures
                    }
                    held = true
                    currentListening(true)
                    voice.listen({ currentPartial(it) }, { intent, text, pcm, said ->
                        held = false
                        currentListening(false)
                        currentHeard(intent, text, pcm, said)
                    }, currentWords(), onThink = { currentThink(it) })
                    tryAwaitRelease()
                    voice.stopListening() // the recognizer then gives what it heard
                })
            }
            .padding(horizontal = 14.dp, vertical = 6.dp),
    )
}

/**
 * Speaking in the world, shared by the HUD's button and the conversation
 * panel: the recognizer and the voice ([talk]), whether the player is
 * speaking, what has been heard so far, and what was said, so that the
 * answer shows it and is said aloud.
 */
class VoiceChat(context: Context) {
    val talk = VoiceTalk(context)
    var listening by androidx.compose.runtime.mutableStateOf(false)
    var partial by androidx.compose.runtime.mutableStateOf("")

    /** What the player said, for the next answer to show over it (null: nothing said aloud). */
    var said by androidx.compose.runtime.mutableStateOf<String?>(null)

    /** The next answer was asked for aloud, so it is said aloud. */
    var byVoice by androidx.compose.runtime.mutableStateOf(false)

    /** What was said last, shown by the button for a moment. */
    var lastSaid by androidx.compose.runtime.mutableStateOf("")
    var lastSaidAt by androidx.compose.runtime.mutableLongStateOf(0L)
}

/**
 * Whom the player speaks to, by the name said (game/voice.c, voice_to):
 * [NAME] + [CAST] + the index of a name of the fixed cast, [NAME] + [DRAWN]
 * + the index of a drawn name, or [NEAR] with no name (the nearest in front).
 */
object VoiceNames {
    const val NEAR = 0xFFFF
    const val NAME = 0x8000
    const val CAST = 0
    const val DRAWN = 16
    private val TITLES = setOf("seu", "dona", "dom", "doutor", "dr", "mr", "mrs", "miss", "sir", "o", "a")

    /**
     * The target for [text], with the fixed cast's names [cast] and the drawn
     * ones [drawn] as the app shows them ("Seu Jorge" is called "Jorge" too):
     * the longest name in it wins.
     */
    fun target(text: String, cast: List<String>, drawn: List<String>): Int {
        val said = " " + VoiceIntents.normalize(text) + " "
        var best = NEAR
        var bestLength = 0
        fun look(name: String, code: Int) {
            val whole = VoiceIntents.normalize(name)
            val last = whole.split(' ').lastOrNull { it.length >= 3 && it !in TITLES }
            for (form in listOfNotNull(whole, last)) {
                if (form.isNotEmpty() && said.contains(" $form ") && form.length > bestLength) {
                    best = code
                    bestLength = form.length
                }
            }
        }
        cast.forEachIndexed { i, name -> look(name, NAME + CAST + i) }
        drawn.forEachIndexed { i, name -> look(name, NAME + DRAWN + i) }
        return best
    }
}

/**
 * The HUD's button to speak in the world, fixed on the screen ([right] or
 * left, the settings' "Botão de falar"), out of the conversation panel:
 * held, it listens; let go, what was said goes to whoever is near (by the
 * name said, or the nearest in front: [onSay] with the target, the
 * intention and the recording). Under it, a moment, what was heard.
 */
@androidx.compose.runtime.Composable
fun WorldVoice(
    chat: VoiceChat,
    right: Boolean,
    words: () -> List<String>,
    names: () -> Pair<List<String>, List<String>>,
    onListening: (Boolean) -> Unit,
    onSay: (Int, Int, ShortArray?, VoiceTalk.Said?) -> Unit,
    modifier: androidx.compose.ui.Modifier = androidx.compose.ui.Modifier,
) {
    if (!chat.talk.available) return
    var now by androidx.compose.runtime.remember { androidx.compose.runtime.mutableLongStateOf(0L) }
    androidx.compose.runtime.LaunchedEffect(chat.lastSaidAt) {
        now = chat.lastSaidAt
        kotlinx.coroutines.delay(3500)
        now = 0L
    }
    androidx.compose.foundation.layout.Column(
        modifier,
        horizontalAlignment = if (right) androidx.compose.ui.Alignment.End else androidx.compose.ui.Alignment.Start,
        verticalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(4.dp),
    ) {
        VoiceButton(
            chat.talk,
            onListening = {
                chat.listening = it
                if (it) chat.partial = ""
                onListening(it)
            },
            onPartial = { chat.partial = it },
            onHeard = { intent, text, pcm, said ->
                if (intent != VoiceIntents.NONE || pcm != null) { // a sound the phone did not understand may be a word they know
                    val (cast, drawn) = names()
                    chat.said = text
                    chat.byVoice = true
                    if (!text.isNullOrBlank()) {
                        chat.lastSaid = text
                        chat.lastSaidAt = android.os.SystemClock.uptimeMillis()
                    }
                    onSay(VoiceNames.target(text.orEmpty(), cast, drawn), intent, pcm, said)
                }
            },
            words = words,
            onThink = { text -> // not sure what was said: the one spoken to says "hm?" while it is heard again
                val (cast, drawn) = names()
                chat.said = text.ifEmpty { null }
                chat.byVoice = true
                onSay(VoiceNames.target(text, cast, drawn), VoiceIntents.THINK, null, null)
            },
        )
        val shown = if (chat.listening) chat.partial else if (now != 0L) chat.lastSaid else ""
        if (shown.isNotEmpty()) {
            androidx.compose.material3.Text(
                shown,
                color = androidx.compose.ui.graphics.Color.White.copy(alpha = 0.8f),
                style = androidx.compose.material3.MaterialTheme.typography.labelMedium,
                modifier = androidx.compose.ui.Modifier.widthIn(max = 220.dp)
                    .background(androidx.compose.ui.graphics.Color.Black.copy(alpha = 0.45f), androidx.compose.foundation.shape.RoundedCornerShape(4.dp))
                    .padding(horizontal = 6.dp, vertical = 2.dp),
            )
        }
    }
}

/**
 * Under an answer that did not understand what was said aloud: the player
 * may write what they meant ([onWrite] with the words), and what they said
 * comes to mean it (game/voice.c, VOICE_WRITTEN).
 */
@androidx.compose.runtime.Composable
fun VoiceWriteRow(onWrite: (String) -> Unit) {
    var open by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(false) }
    var text by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf("") }
    val white = androidx.compose.ui.graphics.Color.White
    if (!open) {
        androidx.compose.material3.TextButton(onClick = { open = true }) {
            androidx.compose.material3.Text(androidx.compose.ui.res.stringResource(R.string.voice_write), color = white)
        }
        return
    }
    androidx.compose.foundation.layout.Row(verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
        androidx.compose.material3.OutlinedTextField(
            value = text,
            onValueChange = { text = it.take(80) },
            singleLine = true,
            placeholder = { androidx.compose.material3.Text(androidx.compose.ui.res.stringResource(R.string.voice_write_hint)) },
            keyboardOptions = androidx.compose.foundation.text.KeyboardOptions(imeAction = androidx.compose.ui.text.input.ImeAction.Send),
            keyboardActions = androidx.compose.foundation.text.KeyboardActions(onSend = {
                if (text.isNotBlank()) onWrite(text)
                open = false
            }),
            textStyle = androidx.compose.material3.MaterialTheme.typography.bodySmall.copy(color = white),
            modifier = androidx.compose.ui.Modifier.weight(1f),
        )
        androidx.compose.material3.TextButton(onClick = {
            if (text.isNotBlank()) onWrite(text)
            open = false
        }) { androidx.compose.material3.Text(androidx.compose.ui.res.stringResource(R.string.voice_write_send), color = white) }
    }
}
