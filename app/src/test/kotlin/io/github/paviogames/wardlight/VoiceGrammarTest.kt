package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.io.IOException
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class VoiceGrammarTest {
    private fun list(json: String): List<String> =
        Regex("\"((?:[^\"\\\\]|\\\\.)*)\"").findAll(json).map { it.groupValues[1].replace("\\\"", "\"") }.toList()

    @Test
    fun listensForTheIntentionsNamesAndKnownWords() {
        val pt = list(VoiceGrammar.build(true, listOf("Marta", "Seu Jorge"), listOf("Tábua", "candeia")))
        // The intentions as said, with their accents: what the model's words are.
        assertTrue(pt.containsAll(listOf("qual é o nome", "seu nome", "obrigado", "não", "do que você precisa")))
        // Names and words, in lower case, whole and word by word, once each, and the rest as [unk].
        assertTrue(pt.containsAll(listOf("marta", "seu jorge", "jorge", "tábua", "candeia")))
        assertEquals(pt.size, pt.distinct().size)
        assertEquals("[unk]", pt.last())
        assertTrue(pt.none { it.any { c -> c.isUpperCase() } })
        // Only the app's language.
        assertTrue("thank you" !in pt)
        val en = list(VoiceGrammar.build(false, emptyList(), listOf("Planks \"x\"")))
        assertTrue(en.containsAll(listOf("thank you", "what's your name", "planks x")) && "obrigado" !in en)
    }

    @Test
    fun readsWhatVoskSaid() {
        assertEquals("qual é o seu nome", VoiceGrammar.text("""{"text" : "qual é o seu nome"}"""))
        assertEquals("oi", VoiceGrammar.text("""{ "partial" : "[unk] oi" }"""))
        assertEquals("", VoiceGrammar.text("""{"text" : ""}"""))
        assertEquals("", VoiceGrammar.text("nothing"))
        // What it heard means what the phone's recognizer would have meant.
        assertEquals(VoiceIntents.NAME, VoiceIntents.match(VoiceGrammar.text("""{"text" : "seu nome"}""")))
    }

    @Test
    fun aModelUnpacksWithoutItsFolderAndNothingOutside() {
        val dir = kotlin.io.path.createTempDirectory("vosk").toFile()
        fun zip(vararg entries: Pair<String, String>): File = File(dir, "m${entries.size}.zip").also { f ->
            ZipOutputStream(f.outputStream()).use { z ->
                for ((name, text) in entries) {
                    z.putNextEntry(ZipEntry(name))
                    z.write(text.toByteArray())
                    z.closeEntry()
                }
            }
        }
        val into = File(dir, "pt")
        VoskModels.unzip(zip("vosk-model-small-pt-0.3/README" to "pt", "vosk-model-small-pt-0.3/ivector/final.ie" to "x"), into)
        assertEquals("pt", File(into, "README").readText())
        assertTrue(File(into, "ivector/final.ie").isFile)
        val bad = runCatching { VoskModels.unzip(zip("m/../../evil" to "no", "m/ok" to "ok"), File(dir, "en")) }
        assertTrue(bad.exceptionOrNull() is IOException && !File(dir, "evil").exists())
        dir.deleteRecursively()
    }

    @Test
    fun modelsAreCheckedAndComeFromOursFirst() {
        // SHA-256 of "abc", as the models' sums are written.
        val abc = java.security.MessageDigest.getInstance("SHA-256").digest("abc".toByteArray())
        assertEquals("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", VoskModels.hex(abc))
        for (m in listOf(VoskModels.PORTUGUESE, VoskModels.ENGLISH)) {
            assertTrue(m.sha256.matches(Regex("[0-9a-f]{64}")))
            assertTrue(m.urls.first().startsWith(VoskModels.MIRROR + "/") && m.urls.last().startsWith("https://alphacephei.com/"))
            assertTrue(m.urls.all { it.endsWith("/${m.name}.zip") })
        }
        // Our copy is the release "pacotes-de-voz" of wardlight-mods, the residents' voice there too.
        assertEquals("https://github.com/PavioGames/wardlight-mods/releases/download/pacotes-de-voz", VoskModels.MIRROR)
        assertEquals(listOf(VoskModels.MIRROR + "/wardlight-voice-pt-1.zip"), PiperVoices.PORTUGUESE.urls)
        assertEquals(31, VoskModels.PORTUGUESE.megabytes)
        assertEquals(39, VoskModels.ENGLISH.megabytes)
    }

    @Test
    fun theDeepCutIsTheGames() {
        val cut = Regex("""#define MEMORY_CUT_VOICE (\d+)""").find(File("../game/memory.c").readText())!!.groupValues[1].toInt()
        assertEquals(cut, VoiceTalk.MEMORY_CUT_VOICE)
    }

    @Test
    fun theResidentsSpeakByParts() {
        // Short lines are said whole; the pieces between commas join while they fit in about 2 s.
        assertEquals(listOf("Oi, tudo bem?"), PiperVoices.parts("Oi, tudo bem?"))
        val line = "Preciso de madeira, umas tábuas, e se puder, de carvão para a candeia. Volte antes da noite!"
        val parts = PiperVoices.parts(line)
        assertEquals(line, parts.joinToString(" "))
        assertTrue(parts.size >= 3 && parts.all { it.length <= PiperVoices.PART_MOST })
        // A long piece with no comma is cut at a space near its middle; a word is never cut.
        val long = "uma frase muito comprida sem nenhuma vírgula que segue e segue até o fim do fôlego de quem fala"
        val halves = PiperVoices.parts(long)
        assertTrue(halves.size >= 2 && halves.all { it.length <= PiperVoices.PART_MOST })
        assertEquals(long, halves.joinToString(" "))
        // A comma inside a number is not a cut, and nothing is left empty.
        assertEquals(listOf("São 3,5 blocos."), PiperVoices.parts("São 3,5 blocos."))
        assertEquals(emptyList<String>(), PiperVoices.parts("  "))
    }

    @Test
    fun theVoiceCountsWhatWasMeasured() {
        // As measured: Vosk ~95 MB open; Piper 50 MB and 25 MB a second of its longest part.
        assertEquals(95L shl 20, VoiceMemory.VOSK)
        assertEquals(100L shl 20, VoiceMemory.piperHolds(2f))
    }

    @Test
    fun voskSaysWhenEachWordWasSaid() {
        // What Vosk gives with setWords(true): each word with its start and end in seconds; [unk] left out.
        val json = """{
          "result" : [{
              "conf" : 1.000000,
              "end" : 0.690000,
              "start" : 0.210000,
              "word" : "oi"
            }, {
              "conf" : 0.4,
              "end" : 0.9,
              "start" : 0.72,
              "word" : "[unk]"
            }, {
              "conf" : 0.981,
              "end" : 1.53,
              "start" : 1.05,
              "word" : "não"
            }],
          "text" : "oi [unk] não"
        }"""
        val words = VoiceGrammar.timed(json)
        assertEquals(listOf("oi", "não"), words.map { it.word })
        assertEquals(VoiceGrammar.text(json), words.joinToString(" ") { it.word })
        assertEquals(listOf(210, 690, 1050, 1530), VoiceGrammar.times(words).toList())
        // A partial result, or one with nothing heard, has no times.
        assertEquals(emptyList<VoiceGrammar.TimedWord>(), VoiceGrammar.timed("""{"partial" : "oi"}"""))
        assertEquals(emptyList<VoiceGrammar.TimedWord>(), VoiceGrammar.timed("""{"text" : ""}"""))
    }

    @Test
    fun theListHasTheCommonWords() {
        // The everyday words beside the game's phrases: some 600, in the model's words, with their source and license.
        val file = File("src/main/assets/voice/common-pt.txt").readLines()
        assertTrue(file.first().startsWith("#") && file.any { it.contains("CC BY-SA 4.0") })
        val words = file.filter { it.isNotBlank() && !it.startsWith("#") }
        assertEquals(600, words.size)
        assertEquals(words.size, words.distinct().size)
        assertTrue(words.containsAll(listOf("você", "obrigado", "casa", "água", "noite")))
        assertTrue(words.none { it in listOf("merda", "porra", "the") || it.contains(' ') })
        val pt = list(VoiceGrammar.build(true, emptyList(), emptyList(), listOf("água", "noite")))
        assertTrue(pt.containsAll(listOf("água", "noite", "[unk]")))
    }

    @Test
    fun aFastDeviceListensFreelyToo() {
        // Before two says, nothing is known: the list only.
        var s = VoiceSpeed.State()
        assertTrue(!s.keepsUp)
        // A low-end phone: the list at a third of the speech's length; with no list it would be slower than the speech.
        repeat(3) { s = s.heard(3f, 1f, null) }
        assertTrue(!s.keepsUp)
        // A fast one: the list at a twentieth; with no list, measured once it listens, well ahead of the speech.
        var fast = VoiceSpeed.State()
        fast = fast.heard(2f, 0.1f, null).heard(2f, 0.1f, null)
        assertTrue(fast.keepsUp)
        fast = fast.heard(2f, 0.1f, 0.8f)
        assertTrue(fast.keepsUp && fast.freeSays == 1)
        // The free one too slow after all: it stops, and is tried again some says later.
        repeat(9) { fast = fast.heard(2f, 0.1f, 1.8f) }
        assertTrue(!fast.keepsUp)
        repeat(VoiceSpeed.TRY_AGAIN) { fast = fast.heard(2f, 0.1f, null) }
        assertTrue(fast.keepsUp && fast.free < 0f)
        // A click is not timed.
        assertEquals(VoiceSpeed.State(), VoiceSpeed.State().heard(0.2f, 5f, null))
    }

    @Test
    fun theListLivesByWhatIsSaidNow() {
        val common = (1..900).map { "comum$it" }
        val pt = VoiceGrammar.phrases(true, listOf("Marta"), listOf("tábua"), common, player = listOf("trem", "uai"), recent = listOf("farol", "aceso"))
        val single = pt.filter { !it.contains(' ') && it != "[unk]" }
        // Up to the most words; the intentions, the names and what is in hand always.
        assertEquals(VoiceGrammar.LIVING_MOST, single.size)
        assertTrue(pt.containsAll(listOf("obrigado", "marta", "tábua", "[unk]")))
        // What was just said around, then the player's own, then the everyday ones, until it is full.
        assertTrue(pt.indexOf("farol") < pt.indexOf("trem") && pt.indexOf("uai") < pt.indexOf("comum1"))
        assertTrue("comum1" in pt && "comum900" !in pt)
        // A small list keeps all of them.
        val small = VoiceGrammar.phrases(true, emptyList(), emptyList(), listOf("água"), listOf("trem"), listOf("farol"))
        assertTrue(small.containsAll(listOf("água", "trem", "farol")))
        assertEquals(VoiceGrammar.json(small), VoiceGrammar.build(true, emptyList(), emptyList(), listOf("água"), listOf("trem"), listOf("farol")))
    }

    @Test
    fun voskSaysHowSureItWas() {
        val json = """{"result" : [{"conf" : 0.42, "end" : 0.6, "start" : 0.2, "word" : "oi"}, {"end" : 1.0, "start" : 0.7, "word" : "sim"}], "text" : "oi sim"}"""
        val words = VoiceGrammar.timed(json)
        assertEquals(listOf(0.42f, 1f), words.map { it.conf }) // none said: sure
        assertTrue(!VoiceGrammar.unknown(json) && VoiceGrammar.unknown("""{"text" : "oi [unk]"}"""))
    }

    @Test
    fun theFreeOneHearsAgainOnAFastDevice() {
        var fast = VoiceSpeed.State().heard(2f, 0.1f, null).heard(2f, 0.1f, null)
        assertTrue(fast.keepsUp && fast.free < 0f)
        // Heard again with no list: only the free one's time counts, the list's stays.
        fast = fast.heardFree(2f, 0.6f)
        assertEquals(0.3f, fast.free, 1e-6f)
        assertEquals(2, fast.says)
        assertTrue(fast.keepsUp)
        repeat(9) { fast = fast.heardFree(2f, 1.6f) }
        assertTrue(!fast.keepsUp)
        assertEquals(fast, fast.heardFree(0.2f, 9f))
    }
}
