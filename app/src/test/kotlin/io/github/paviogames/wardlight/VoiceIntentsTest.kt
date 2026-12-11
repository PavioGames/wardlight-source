package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Test
import java.io.File

class VoiceIntentsTest {
    @Test
    fun findsTheIntentionInBothLanguages() {
        val cases = mapOf(
            "Oi!" to VoiceIntents.GREET,
            "Bom dia" to VoiceIntents.GREET,
            "hello there" to VoiceIntents.GREET,
            "Oi, qual é o seu nome?" to VoiceIntents.NAME,
            "What's your name?" to VoiceIntents.NAME,
            "Como você está?" to VoiceIntents.HOW,
            "how are you doing" to VoiceIntents.HOW,
            "Do que você precisa?" to VoiceIntents.NEED,
            "do you need anything" to VoiceIntents.NEED,
            "Quer trabalhar pra mim?" to VoiceIntents.WORK,
            "I have a job for you" to VoiceIntents.WORK,
            "Sim, aceito" to VoiceIntents.YES,
            "okay, deal" to VoiceIntents.YES,
            "Não, obrigado" to VoiceIntents.NO,
            "nope" to VoiceIntents.NO,
            "Muito obrigada!" to VoiceIntents.THANKS,
            "thank you so much" to VoiceIntents.THANKS,
            "banana voadora" to VoiceIntents.HUH,
            "" to VoiceIntents.HUH,
        )
        for ((said, intent) in cases) assertEquals(said, intent, VoiceIntents.match(said))
        // A word inside another is not that word: "noite" has no "oi" in it, but "boa noite" greets.
        assertEquals(VoiceIntents.HUH, VoiceIntents.match("noiteada"))
        // The recognizer's guesses: the first that means something.
        assertEquals(VoiceIntents.THANKS, VoiceIntents.matchAny(listOf("brigadeiro", "obrigado")))
    }

    @Test
    fun numbersMatchTheGame() {
        val game = File("../game/voice_words.c").readText()
        val names = Regex("""enum \{(.*?)\};""", RegexOption.DOT_MATCHES_ALL).find(game)!!.groupValues[1]
            .lines().map { it.substringBefore("/*").trim().trimEnd(',') }.filter { it.startsWith("VOICE_") }
        val kotlin = listOf("NONE", "GREET", "NAME", "HOW", "NEED", "WORK", "YES", "NO", "THANKS", "HUH", "THINK")
        assertEquals(kotlin.map { "VOICE_$it" } + "VOICE_INTENTS", names)
        val values = listOf(
            VoiceIntents.NONE, VoiceIntents.GREET, VoiceIntents.NAME, VoiceIntents.HOW, VoiceIntents.NEED,
            VoiceIntents.WORK, VoiceIntents.YES, VoiceIntents.NO, VoiceIntents.THANKS, VoiceIntents.HUH, VoiceIntents.THINK,
        )
        assertEquals(kotlin.indices.toList(), values)
        // The shared block's bytes (game/shared_io.h).
        val io = File("../game/shared_io.h").readText()
        val session = File("src/main/kotlin/io/github/paviogames/wardlight/BlocksSession.kt").readText()
        for ((name, at) in listOf("voice_intent" to 1141, "voice_to" to 1142, "voice_says" to 1144)) {
            assert(io.contains("offsetof(SharedIo, $name) == $at")) { name }
            assert(session.contains("const val OFF_${name.uppercase()} = $at")) { name }
        }
    }

    @Test
    fun everyAnswerHasItsLinesInBothLanguages() {
        for (dir in listOf("values", "values-pt-rBR")) {
            val xml = File("src/main/res/$dir/strings.xml").readText()
            val items = Regex("""<string-array name="voice_lines">(.*?)</string-array>""", RegexOption.DOT_MATCHES_ALL).find(xml)!!
                .groupValues[1].let { Regex("<item>(.*?)</item>").findAll(it).map { m -> m.groupValues[1].substringBefore('|') }.toSet() }
            val kinds = SurvivorLines.KINDS
            // The society's needs follow huh (their lines are theirs); then the words learned and known by ear.
            val spoken = listOf("learn", "known", "far", "think") // by ear, in the world, and "hm?" while heard again
            val answers = kinds.subList(kinds.indexOf("name"), kinds.indexOf("huh") + 1) + spoken
            assertEquals(dir, answers.toSet(), items)
            assertEquals(spoken.dropLast(1), kinds.subList(kinds.indexOf("learn"), kinds.indexOf("far") + 1)) // the society's come after
            assertEquals(kinds.indexOf("teach_smith") + 1, kinds.indexOf("think")) // "hm?", added after the teachers; the society's fire and taken follow it
        }
    }

    @Test
    fun theNameSaidDecidesWhoHears() {
        val cast = listOf("Seu Jorge", "Marta", "Dona Joana")
        val drawn = listOf("Cida", "Zé", "Antônio")
        assertEquals(VoiceNames.NAME + VoiceNames.CAST + 0, VoiceNames.target("Seu Jorge, tá tudo bem hoje?", cast, drawn))
        assertEquals(VoiceNames.NAME + VoiceNames.CAST + 0, VoiceNames.target("jorge, tudo bem?", cast, drawn)) // without the title
        assertEquals(VoiceNames.NAME + VoiceNames.CAST + 2, VoiceNames.target("oi dona joana", cast, drawn))
        assertEquals(VoiceNames.NAME + VoiceNames.DRAWN + 2, VoiceNames.target("antonio, quer trabalhar?", cast, drawn))
        assertEquals(VoiceNames.NEAR, VoiceNames.target("como vai?", cast, drawn))
        assertEquals(VoiceNames.NEAR, VoiceNames.target("martelo", cast, drawn)) // a name inside another word is not it
        // The numbers voice.c reads.
        val game = File("../game/voice.c").readText()
        fun define(name: String) = Regex("""#define $name (0x[0-9A-Fa-f]+|\d+)""").find(game)!!.groupValues[1].let { Integer.decode(it) }
        assertEquals(define("VOICE_TO_NEAR"), VoiceNames.NEAR)
        assertEquals(define("VOICE_TO_NAME"), VoiceNames.NAME)
        assertEquals(define("VOICE_NAME_DRAWN"), VoiceNames.DRAWN)
        assertEquals(define("VOICE_WRITTEN"), VoiceIntents.WRITTEN)
    }
}
