package io.github.paviogames.wardlight

import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.zip.ZipInputStream

/**
 * The game's own recognizer, for phones that offer apps none on the device
 * (the M12): Vosk (Apache-2.0, game/third_party/README.md), all offline.
 * Its model for a language is not in the APK: the player gets it once, in
 * the settings, from our copy of it (a release of PavioGames, [MIRROR]) or,
 * failing that, from the Vosk project's site, and it is kept only if it is
 * exactly the file it should be ([Model.sha256]). Only the model comes
 * down, and the voice never leaves the phone.
 */
object VoskModels {
    /**
     * A language's model: its name, how many bytes its zip has and their
     * SHA-256, as the Vosk project published it (the same file in our copy).
     */
    data class Model(
        val lang: String,
        val name: String,
        val bytes: Long,
        val sha256: String,
        /** The folder under the app's files it is unpacked in (the residents' voice is "piper", PiperVoice.kt). */
        val folder: String = "vosk",
        /** Where it comes from, when not the recognizer's usual two places. */
        val sources: List<String>? = null,
    ) {
        /** About how big, for the settings' button. */
        val megabytes: Int get() = ((bytes + 524_288) / 1_048_576).toInt()

        /** Where it comes from, first ours. */
        val urls: List<String> get() = sources ?: listOf("$MIRROR/$name.zip", "https://alphacephei.com/vosk/models/$name.zip")
    }

    /**
     * Our copy of the voice packages: the release "pacotes-de-voz" of
     * wardlight-mods (public), with the recognizer's two zips as they came
     * and their license (LICENSE-vosk-models.txt), and the residents' voice
     * (PiperVoice.kt). The Vosk site serves when it cannot.
     */
    const val MIRROR = "https://github.com/PavioGames/wardlight-mods/releases/download/pacotes-de-voz"

    val PORTUGUESE = Model("pt", "vosk-model-small-pt-0.3", 32_453_112, "6e1ce909032e1afa7a88e68a3d628ecafff302bdf195befab308826c395e93b7")
    val ENGLISH = Model("en", "vosk-model-small-en-us-0.15", 41_205_931, "30f26242c4eb449f948e42cb302dd7a686cb29a3423a8367f99ff41780942498")

    /** The model for the language the app shows. */
    fun forApp(context: Context): Model = if (AppLanguage.gameCode(context) == "pt") PORTUGUESE else ENGLISH

    private fun dir(context: Context, model: Model) = File(File(context.filesDir, model.folder), model.lang)
    private fun done(context: Context, model: Model) = File(dir(context, model), READY)

    /** Where [model] is, once it is all there; null before. */
    fun ready(context: Context, model: Model = forApp(context)): File? = dir(context, model).takeIf { done(context, model).isFile }

    /** How many bytes [model] takes unpacked: about what it holds in memory open. */
    fun size(dir: File): Long = dir.walkTopDown().filter { it.isFile }.sumOf { it.length() }

    /**
     * Gets [model] from the first of its places that gives the right file
     * and unpacks it, telling [progress] (0 to 1) as it comes; on a thread
     * that may wait. Returns whether it is there now. A half-got model, or
     * one that is not the file it should be, is never taken for one.
     */
    fun download(context: Context, model: Model, progress: (Float) -> Unit): Boolean {
        val zip = File(context.cacheDir, "${model.name}.zip")
        try {
            for (url in model.urls) {
                if (fetch(url, zip, model, progress)) return unpack(context, model, zip, progress)
            }
            return false
        } finally {
            zip.delete()
        }
    }

    /** [url] into [zip], kept only if it is [model]'s file: its size and SHA-256. */
    private fun fetch(url: String, zip: File, model: Model, progress: (Float) -> Unit): Boolean = try {
        val connection = URL(url).openConnection() as HttpURLConnection
        connection.connectTimeout = 15000
        connection.readTimeout = 30000
        connection.instanceFollowRedirects = true // a release's file is served from elsewhere
        if (connection.responseCode != HttpURLConnection.HTTP_OK) {
            connection.disconnect()
            false
        } else {
            val digest = java.security.MessageDigest.getInstance("SHA-256")
            var got = 0L
            connection.inputStream.use { input ->
                zip.outputStream().use { out ->
                    val buffer = ByteArray(64 * 1024)
                    while (got <= model.bytes) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        out.write(buffer, 0, n)
                        digest.update(buffer, 0, n)
                        got += n
                        progress((got.toFloat() / model.bytes).coerceAtMost(0.99f) * 0.9f)
                    }
                }
            }
            got == model.bytes && hex(digest.digest()) == model.sha256
        }
    } catch (_: IOException) {
        false
    }

    /** The bytes as lower-case hexadecimal. */
    internal fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it.toInt() and 0xff) }

    /** [zip], already checked, unpacked into [model]'s place. */
    private fun unpack(context: Context, model: Model, zip: File, progress: (Float) -> Unit): Boolean {
        val target = dir(context, model)
        val unpacking = File(target.parentFile, "${model.lang}.unpacking")
        return try {
            unpacking.deleteRecursively()
            unzip(zip, unpacking)
            target.deleteRecursively()
            if (!unpacking.renameTo(target)) return false
            File(target, READY).writeText(model.name)
            progress(1f)
            true
        } catch (_: IOException) {
            false
        } finally {
            unpacking.deleteRecursively()
        }
    }

    /** Takes [model] off the phone. */
    fun delete(context: Context, model: Model) {
        dir(context, model).deleteRecursively()
    }

    /** Unpacks [zip] into [into], dropping the folder every entry is in, and nothing outside [into]. */
    internal fun unzip(zip: File, into: File) {
        val root = into.canonicalFile
        ZipInputStream(zip.inputStream().buffered()).use { z ->
            while (true) {
                val entry = z.nextEntry ?: break
                val inside = entry.name.substringAfter('/', "")
                if (inside.isEmpty()) continue
                val file = File(root, inside).canonicalFile
                if (!file.path.startsWith(root.path + File.separator)) throw IOException("outside the model: ${entry.name}")
                if (entry.isDirectory) {
                    file.mkdirs()
                } else {
                    file.parentFile?.mkdirs()
                    file.outputStream().use { z.copyTo(it) }
                }
            }
        }
    }

    private const val READY = ".ready"
}

/**
 * What the game's recognizer listens for: a list of phrases, not the whole
 * language (Vosk takes it as a grammar), which makes the small model right
 * far more often. The game makes it for each say: the intentions' phrases
 * in the app's language, the survivors' names and the words the one spoken
 * to knows by ear (game/voice.c, [NativeGame.voiceView]), and anything else
 * as "[unk]".
 */
object VoiceGrammar {
    /**
     * The list for one say, as the JSON array Vosk takes: made anew each
     * time Talk is pressed, of what is likely said now. Always the
     * intentions' phrases, [names] and [words] (the names, what the one
     * spoken to knows, what is in hand); then, while the list has fewer than
     * [most] words, the words of what the residents just said ([recent]: an
     * answer is often in the words of the question), the player's own words
     * ([player], [VoicePlayerWords]) and the everyday ones ([common]), in
     * that order. Up to some 800 words it hears more and stays as fast; with
     * 1500 it is slower and hears worse.
     */
    fun build(
        portuguese: Boolean,
        names: List<String>,
        words: List<String>,
        common: List<String> = emptyList(),
        player: List<String> = emptyList(),
        recent: List<String> = emptyList(),
        most: Int = LIVING_MOST,
    ): String = json(phrases(portuguese, names, words, common, player, recent, most))

    /** The list's phrases and words, before they are JSON ([build]). */
    fun phrases(
        portuguese: Boolean,
        names: List<String>,
        words: List<String>,
        common: List<String> = emptyList(),
        player: List<String> = emptyList(),
        recent: List<String> = emptyList(),
        most: Int = LIVING_MOST,
    ): List<String> {
        val all = LinkedHashSet<String>()
        val single = HashSet<String>()
        // Each word also on its own: the recognizer may hear only part of a phrase.
        fun add(phrase: String) {
            val p = clean(phrase)
            if (p.isEmpty()) return
            all += p
            for (w in p.split(' ')) if (single.add(w)) all += w
        }
        (VoiceIntents.phrases(portuguese) + names + words).forEach(::add)
        for (w in recent + player + common) {
            if (single.size >= most) break
            add(w)
        }
        return all.toList() + "[unk]"
    }

    /** The words of [text] as the list has them. */
    fun clean(text: String): String = text.lowercase().replace(Regex("[^\\p{L}\\p{N}' ]+"), " ").trim().replace(Regex("\\s+"), " ")

    /** [all] (the list's [phrases]) as the JSON array Vosk takes. */
    fun json(all: List<String>): String =
        all.joinToString(",", "[", "]") { "\"" + it.replace("\\", "\\\\").replace("\"", "\\\"") + "\"" }

    /** The most words the list has (the intentions, the names and what is in hand go in past it). */
    const val LIVING_MOST = 800

    /**
     * The everyday words the list has besides the game's (assets/voice/common-pt.txt,
     * made by game/tools/voice_common.py): some 600 of the most said in
     * Portuguese, which halve the words of everyday sentences the list
     * misses and keep it nearly as fast; more hear no better and slower.
     * None in English yet.
     */
    fun common(context: Context, portuguese: Boolean): List<String> {
        if (!portuguese) return emptyList()
        commonWords?.let { return it }
        val words = runCatching {
            context.assets.open("voice/common-pt.txt").bufferedReader().readLines().map { it.trim() }.filter { it.isNotEmpty() && !it.startsWith("#") }
        }.getOrDefault(emptyList())
        commonWords = words
        return words
    }

    @Volatile private var commonWords: List<String>? = null

    /**
     * The words of a whole result of Vosk ("result": [{"word", "start",
     * "end"}...], with [VoskListener] asking for them), each with when it
     * was said in ms from the start of what it heard; "[unk]" left out.
     */
    fun timed(json: String): List<TimedWord> =
        Regex("\\{[^{}]*\\}").findAll(json.substringAfter("\"result\"", "")).mapNotNull { o ->
            val w = o.value
            val word = Regex("\"word\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").find(w)?.groupValues?.get(1) ?: return@mapNotNull null
            val start = Regex("\"start\"\\s*:\\s*([0-9.]+)").find(w)?.groupValues?.get(1)?.toDoubleOrNull() ?: return@mapNotNull null
            val end = Regex("\"end\"\\s*:\\s*([0-9.]+)").find(w)?.groupValues?.get(1)?.toDoubleOrNull() ?: return@mapNotNull null
            val conf = Regex("\"conf\"\\s*:\\s*([0-9.eE+-]+)").find(w)?.groupValues?.get(1)?.toFloatOrNull() ?: 1f
            TimedWord(word, (start * 1000).toInt(), (end * 1000).toInt(), conf).takeIf { word != "[unk]" && word.isNotBlank() }
        }.toList()

    /** A word heard, and when: ms from the start of the say; [conf] how sure the recognizer was of it (0 to 1). */
    data class TimedWord(val word: String, val startMs: Int, val endMs: Int, val conf: Float = 1f)

    /** Whether a result of Vosk had something said it could not place ("[unk]"). */
    fun unknown(json: String): Boolean = json.contains("[unk]")

    /** [words] as the game takes their times (NativeGame.spoken): start and end of each, in turn. */
    fun times(words: List<TimedWord>): IntArray = IntArray(words.size * 2) { if (it % 2 == 0) words[it / 2].startMs else words[it / 2].endMs }

    /** The words in what Vosk said ({"text": "..."} or {"partial": "..."}), with "[unk]" left out. */
    fun text(json: String): String =
        Regex("\"(?:text|partial)\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"").find(json)?.groupValues?.get(1).orEmpty()
            .replace("\\\"", "\"").replace("\\\\", "\\").replace("[unk]", " ").trim().replace(Regex("\\s+"), " ")
}

/**
 * One say heard by Vosk: what [Recording] records is handed over as it
 * comes, on a thread of its own (the model takes a moment to open the first
 * time, and the recording never waits for it), and the words come back on
 * the main thread. The model stays open while the game runs (about 95 MB,
 * counted in the game's memory ceiling, [VoiceMemory.VOSK]): closing it
 * between says and opening it again (some 1.5 s on the M12) got in the way
 * of speaking; [close] lets it go.
 */
class VoskListener(private val context: Context) {
    private val worker: ExecutorService = Executors.newSingleThreadExecutor { Thread(it, "voice-vosk") }
    private val main = Handler(Looper.getMainLooper())
    private var model: org.vosk.Model? = null // only on the worker
    private var openedFor: String? = null

    /** Opens the model ahead, so that the first say is not slow. */
    fun prepare() {
        worker.execute { open() }
    }

    private fun open(): org.vosk.Model? {
        val dir = VoskModels.ready(context) ?: return null
        if (model != null && openedFor == dir.path) return model
        model?.close()
        model = runCatching { org.vosk.Model(dir.path) }.getOrNull()
        openedFor = dir.path
        // What it holds, for the game's memory ceiling (game/memory.c): as measured, not its files.
        VoiceMemory.vosk = if (model != null) VoiceMemory.VOSK else 0L
        return model
    }

    /** One recognizer hearing a say: what it has heard so far, its words' times, and how long it took (ns). */
    private class Hearing(val recognizer: org.vosk.Recognizer) {
        var said = ""
        val timed = mutableListOf<VoiceGrammar.TimedWord>()
        var took = 0L
        var unknown = false

        /** Takes [samples]; returns what it has heard so far, the stretch being heard too. */
        fun accept(samples: ShortArray): String {
            val t = System.nanoTime()
            val whole = runCatching { recognizer.acceptWaveForm(samples, samples.size) }.getOrDefault(false)
            val json = if (whole) recognizer.result else recognizer.partialResult
            took += System.nanoTime() - t
            val text = VoiceGrammar.text(json)
            if (whole && text.isNotEmpty()) said = (said + " " + text).trim() // a stretch after a pause, kept
            if (whole) timed += VoiceGrammar.timed(json)
            if (whole && VoiceGrammar.unknown(json)) unknown = true
            return if (whole) said else (said + " " + text).trim()
        }

        /** The say ended: all it heard, and when each word was said (null when it did not say, or not for each word). */
        fun end(): VoiceTalk.Said {
            val t = System.nanoTime()
            val json = runCatching { recognizer.finalResult }.getOrDefault("")
            took += System.nanoTime() - t
            timed += VoiceGrammar.timed(json)
            if (VoiceGrammar.unknown(json)) unknown = true
            val text = (said + " " + VoiceGrammar.text(json)).trim()
            recognizer.close()
            val each = timed.isNotEmpty() && timed.joinToString(" ") { it.word } == text
            return VoiceTalk.Said(text, if (each) VoiceGrammar.times(timed) else null, if (each) timed.toList() else emptyList(), unknown)
        }
    }

    private var hearing: Hearing? = null // only on the worker
    private var hearingFree: Hearing? = null

    private companion object {
        /** What [hearAgain] hands the recognizer at a time: a quarter of a second. */
        const val AGAIN_CHUNK = 4000
    }
    private var samples = 0

    /**
     * A say starts: the recognizer listens for [grammar] ([VoiceGrammar.build]),
     * and with [free] a second one, with no list, hears the same, for the
     * other players: it understands everyday speech far better than the
     * list, but takes about eight times as long, which only a fast device
     * keeps up with ([VoiceSpeed]).
     */
    fun begin(grammar: String, free: Boolean = false) {
        worker.execute {
            hearing?.recognizer?.close()
            hearingFree?.recognizer?.close()
            samples = 0
            val m = open()
            fun made(g: String?) = m?.let {
                runCatching { if (g == null) org.vosk.Recognizer(it, Recording.RATE.toFloat()) else org.vosk.Recognizer(it, Recording.RATE.toFloat(), g) }
                    .getOrNull()
            }?.also { r -> runCatching { r.setWords(true) } } // when each word was said: the tune of the say (game/voice.c)
            hearing = made(grammar)?.let(::Hearing)
            hearingFree = if (free) made(null)?.let(::Hearing) else null
            VoiceMemory.vosk = if (m == null) 0L else VoiceMemory.VOSK + if (hearingFree != null) VoiceMemory.VOSK_FREE else 0L
        }
    }

    /** The next [n] samples of [chunk], from the recording's thread; [onPartial] on the main thread. */
    fun accept(chunk: ShortArray, n: Int, onPartial: (String) -> Unit) {
        val copy = chunk.copyOf(n)
        worker.execute {
            val h = hearing ?: return@execute
            samples += copy.size
            val shown = h.accept(copy)
            hearingFree?.accept(copy)
            if (shown.isNotEmpty()) main.post { onPartial(shown) }
        }
    }

    /**
     * The say ended: [onDone] gets, on the main thread, what the list heard
     * ("" nothing; with when each word was said, [VoiceTalk.Said]) and what
     * the free one heard, if one listened; and [VoiceSpeed] how long each took.
     */
    fun end(onDone: (VoiceTalk.Said, VoiceTalk.Said?) -> Unit) {
        worker.execute {
            val h = hearing
            val f = hearingFree
            hearing = null
            hearingFree = null
            val said = h?.end() ?: VoiceTalk.Said("", null)
            val free = f?.end()
            val seconds = samples.toFloat() / Recording.RATE
            if (h != null) VoiceSpeed.heard(context, seconds, h.took / 1e9f, f?.let { it.took / 1e9f })
            VoiceMemory.vosk = if (model != null) VoiceMemory.VOSK else 0L
            main.post { onDone(said, free) }
        }
    }

    /**
     * Hears [pcm] (a say the list was unsure of) again with no list, on the
     * worker, and gives [onDone] what it heard, on the main thread; null
     * when it could not. A fast device does it in under a second for a say
     * of two ([VoiceSpeed]).
     */
    fun hearAgain(pcm: ShortArray, onDone: (VoiceTalk.Said?) -> Unit) {
        worker.execute {
            val m = open()
            val r = m?.let { runCatching { org.vosk.Recognizer(it, Recording.RATE.toFloat()) }.getOrNull() }
            if (r == null) {
                main.post { onDone(null) }
                return@execute
            }
            runCatching { r.setWords(true) }
            VoiceMemory.vosk = VoiceMemory.VOSK + VoiceMemory.VOSK_FREE
            val h = Hearing(r)
            var at = 0
            while (at < pcm.size) {
                val n = minOf(AGAIN_CHUNK, pcm.size - at)
                h.accept(pcm.copyOfRange(at, at + n))
                at += n
            }
            val said = h.end()
            VoiceSpeed.heardFree(context, pcm.size.toFloat() / Recording.RATE, h.took / 1e9f)
            VoiceMemory.vosk = VoiceMemory.VOSK
            main.post { onDone(said) }
        }
    }

    fun close() {
        worker.execute {
            hearing?.recognizer?.close()
            hearingFree?.recognizer?.close()
            hearing = null
            hearingFree = null
            model?.close()
            model = null
            VoiceMemory.vosk = 0L
        }
        worker.shutdown()
    }
}

/**
 * The settings' row for speaking to the residents: gets the game's own
 * recognizer for the app's language (about 31 MB in Portuguese, 40 in
 * English), shows how far it has come, and takes it off again. Where the
 * phone hears on the device by itself, it says so and nothing is needed.
 * With [pack], the same for another package (the residents' voice,
 * PiperVoice.kt), named [label] and explained by [about].
 */
@androidx.compose.runtime.Composable
fun VoiceModelRow(pack: VoskModels.Model? = null, label: Int = R.string.voice_setting, about: Int? = null) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val model = androidx.compose.runtime.remember { pack ?: VoskModels.forApp(context) }
    var ready by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(VoskModels.ready(context, model) != null) }
    var progress by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf<Float?>(null) }
    var failed by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(false) }
    val scope = androidx.compose.runtime.rememberCoroutineScope()
    val phone = about == null && androidx.compose.runtime.remember {
        android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.S &&
            runCatching { android.speech.SpeechRecognizer.isOnDeviceRecognitionAvailable(context) }.getOrDefault(false)
    }
    val white = androidx.compose.ui.graphics.Color.White
    val note = androidx.compose.ui.graphics.Color(0xFF8A929A)
    androidx.compose.foundation.layout.Column {
        androidx.compose.foundation.layout.Row(verticalAlignment = androidx.compose.ui.Alignment.CenterVertically) {
            androidx.compose.material3.Text(
                androidx.compose.ui.res.stringResource(label), color = white,
                modifier = androidx.compose.ui.Modifier.width(160.dp),
            )
            val p = progress
            when {
                p != null -> androidx.compose.material3.Text(
                    androidx.compose.ui.res.stringResource(R.string.voice_model_getting, (p * 100).toInt()), color = white,
                )
                ready -> androidx.compose.foundation.layout.Row(
                    verticalAlignment = androidx.compose.ui.Alignment.CenterVertically,
                    horizontalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(8.dp),
                ) {
                    androidx.compose.material3.Text(androidx.compose.ui.res.stringResource(R.string.voice_model_ready), color = white)
                    androidx.compose.material3.OutlinedButton(onClick = {
                        VoskModels.delete(context, model)
                        ready = false
                    }) { androidx.compose.material3.Text(androidx.compose.ui.res.stringResource(R.string.voice_model_remove), color = white) }
                }
                else -> androidx.compose.material3.OutlinedButton(onClick = {
                    failed = false
                    progress = 0f
                    scope.launch {
                        val got = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                            VoskModels.download(context, model) { f ->
                                scope.launch { progress = f }
                            }
                        }
                        progress = null
                        ready = got
                        failed = !got
                    }
                }) {
                    androidx.compose.material3.Text(
                        androidx.compose.ui.res.stringResource(R.string.voice_model_get, model.megabytes), color = white,
                    )
                }
            }
        }
        val line = when {
            failed -> R.string.voice_model_failed
            phone -> R.string.voice_model_phone
            else -> about ?: R.string.voice_model_note
        }
        androidx.compose.material3.Text(
            androidx.compose.ui.res.stringResource(line), color = note,
            style = androidx.compose.material3.MaterialTheme.typography.labelSmall,
            modifier = androidx.compose.ui.Modifier.padding(start = 160.dp),
        )
    }
}

/**
 * How fast this device's recognizer is, measured on the player's own says,
 * and so whether it keeps up with listening with no list besides the list
 * ([VoskListener.begin], free): with no list it understands everyday speech
 * far better (the other players hear what was said, not only the game's
 * phrases), but takes some eight times as long, which a fast phone or a
 * PC keeps well ahead of, and a low-end phone does not (there it would be
 * slower than the speech). Kept between games, for this device.
 */
object VoiceSpeed {
    /** What was measured: [says] heard with the list, its time against the speech's (an average), and the free one's, if it has heard ([freeSays]). */
    data class State(val says: Int = 0, val list: Float = 0f, val free: Float = -1f, val freeSays: Int = 0, val sinceFree: Int = 0) {
        /** Whether to listen with no list too. */
        val keepsUp: Boolean
            get() = if (free >= 0f) free < FREE_MOST else says >= SAYS_FIRST && list * FREE_PER_LIST < FREE_MOST

        /** One say of [seconds], heard by the list in [listSeconds] and by the free one in [freeSeconds] (null: it did not listen). */
        fun heard(seconds: Float, listSeconds: Float, freeSeconds: Float?): State {
            if (seconds < SAY_LEAST) return this
            val l = listSeconds / seconds
            var s = copy(says = says + 1, list = if (says == 0) l else list + (l - list) / minOf(says + 1, AVERAGE_OF))
            s = if (freeSeconds != null) {
                val f = freeSeconds / seconds
                s.copy(free = if (s.free < 0f) f else s.free + (f - s.free) / minOf(s.freeSays + 1, AVERAGE_OF), freeSays = s.freeSays + 1, sinceFree = 0)
            } else {
                s.copy(sinceFree = s.sinceFree + 1)
            }
            // Turned down a while ago: tried again (a device busy or hot that once did not keep up may now).
            if (s.free >= FREE_MOST && s.sinceFree >= TRY_AGAIN) s = s.copy(free = -1f, freeSays = 0, sinceFree = 0)
            return s
        }

        /** A say of [seconds] heard again with no list ([VoskListener.hearAgain]) in [freeSeconds]: only the free one's time. */
        fun heardFree(seconds: Float, freeSeconds: Float): State {
            if (seconds < SAY_LEAST) return this
            val f = freeSeconds / seconds
            return copy(free = if (free < 0f) f else free + (f - free) / minOf(freeSays + 1, AVERAGE_OF), freeSays = freeSays + 1, sinceFree = 0)
        }
    }

    /** The free recognizer has to keep well ahead of the speech: at most this part of its length. */
    const val FREE_MOST = 0.6f

    /** What the free one takes against the list (measured: 7 to 11 times, with the everyday words in the list). */
    const val FREE_PER_LIST = 8f

    /** Says heard before deciding, and how many the averages are of. */
    const val SAYS_FIRST = 2
    const val AVERAGE_OF = 8

    /** Says too short to time (a click) are not counted. */
    const val SAY_LEAST = 0.5f

    /** Says without the free one before trying it again, if it was too slow. */
    const val TRY_AGAIN = 20

    private const val PREFS = "voice_speed"

    fun state(context: Context): State {
        val p = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        return State(p.getInt("says", 0), p.getFloat("list", 0f), p.getFloat("free", -1f), p.getInt("free_says", 0), p.getInt("since_free", 0))
    }

    /** Whether this device listens with no list too, playing together. */
    fun keepsUp(context: Context): Boolean = state(context).keepsUp

    fun heard(context: Context, seconds: Float, listSeconds: Float, freeSeconds: Float?) = keep(context, state(context).heard(seconds, listSeconds, freeSeconds))

    fun heardFree(context: Context, seconds: Float, freeSeconds: Float) = keep(context, state(context).heardFree(seconds, freeSeconds))

    private fun keep(context: Context, s: State) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putInt("says", s.says).putFloat("list", s.list).putFloat("free", s.free).putInt("free_says", s.freeSays).putInt("since_free", s.sinceFree)
            .apply()
    }
}
