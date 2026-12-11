package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class SurvivorLinesTest {
    private val game = File("../game/survivors.c").readText()

    private fun arrays(dir: String): Map<String, List<String>> {
        val xml = File("src/main/res/$dir/strings.xml").readText()
        return Regex("""<string-array name="(\w+)">(.*?)</string-array>""", RegexOption.DOT_MATCHES_ALL).findAll(xml)
            .associate { m -> m.groupValues[1] to Regex("<item>(.*?)</item>").findAll(m.groupValues[2]).map { it.groupValues[1] }.toList() }
    }

    private fun define(name: String) = Regex("""#define $name (\d+)""").find(game)!!.groupValues[1].toInt()

    @Test
    fun picksTheKindThenFallsBack() {
        val items = listOf("hello|Oi.", "day|Sol.", "night|Lua 1.", "night|Lua 2.")
        assertEquals("Lua 2.", SurvivorLines.pick(items, "night", 1))
        assertEquals("Lua 1.", SurvivorLines.pick(items, "night", 2)) // wraps around
        assertEquals("Oi.", SurvivorLines.pick(items, "rumor", 5)) // none of that kind: a hello
        assertEquals("Sol.", SurvivorLines.pick(listOf("day|Sol."), "arrive", 0))
    }

    @Test
    fun everyNeedHasItsLinesInBothLanguages() {
        val needs = SurvivorLines.KINDS.filter { it.startsWith("need_") }.toSet()
        assertEquals(7, needs.size)
        for (dir in listOf("values", "values-pt-rBR")) {
            val xml = java.io.File("src/main/res/$dir/strings.xml").readText()
            val items = Regex("""<string-array name="soc_need_lines">(.*?)</string-array>""", RegexOption.DOT_MATCHES_ALL).find(xml)!!
                .groupValues[1].let { Regex("<item>(.*?)</item>").findAll(it).map { m -> m.groupValues[1].substringBefore('|') }.toSet() }
            assertEquals(dir, needs, items)
        }
    }

    @Test
    fun everyTalkOfTheSocietyHasItsLinesInBothLanguages() {
        // The survivors' talk (game/society.c, Talk): theirs past "reply", and the voice's "gossip", "chat" and "reply" too.
        val talk = SurvivorLines.KINDS.dropWhile { it != "far" }.drop(1).toSet() - "need_work" - "think" // the needs' lines are soc_need_lines; "hm?" is the voice's
        assertEquals(29, talk.size)
        assertEquals(10, SurvivorLines.CAST_COUNT)
        assertEquals(SurvivorLines.CAST_COUNT + 1, SurvivorLines.ABOUT_NAME)
        for (dir in listOf("values", "values-pt-rBR")) {
            val a = arrays(dir)
            val lines = a.getValue("soc_talk_lines")
            assertEquals(dir, talk, lines.map { it.substringBefore('|') }.toSet())
            // What is about someone names them; what they say to each other names the one spoken to.
            for (line in lines.filter { it.startsWith("gossip") || it.startsWith("chat_") }) assertTrue("$dir $line", "%3\$s" in line)
            // Every way of calling the player has words, and the nicknames are as many as society.c's SOC_NICKS.
            val calls = a.getValue("soc_player_calls").map { it.substringBefore('|') }
            assertEquals(dir, setOf("new_m", "new_f", "person", "came", "nick"), calls.toSet())
            val nicks = Regex("""#define SOC_NICKS (\d+)""").find(File("../game/society.c").readText())!!.groupValues[1].toInt()
            assertEquals(dir, nicks, calls.count { it == "nick" })
        }
    }

    @Test
    fun aVariantCarriesWhomItIsAboutHowTheyCallThePlayerAndAnAside() {
        val v: Int = 7 or (3 shl 12) or ((SurvivorLines.CAST_COUNT + 3 + 1) shl 16) or (1 shl 28) or (2 shl 29)
        assertEquals(SurvivorLines.CAST_COUNT + 4, SurvivorLines.about(v))
        assertEquals(0, SurvivorLines.about(7))
        assertTrue(SurvivorLines.aside(v))
        assertTrue(!SurvivorLines.aside(7))
        assertTrue(-1 !in SurvivorLines.NO_DEAL)
        // The same bits as survivors.c's.
        for ((name, value) in listOf("TALK_NICK_SHIFT" to 12, "TALK_ABOUT_SHIFT" to 16, "TALK_CALLS_SHIFT" to 29)) {
            assertEquals(name, value, Regex("""#define $name (\d+)""").find(game)!!.groupValues[1].toInt())
        }
    }

    @Test
    fun kindsAndCastMatchTheGame() {
        val kinds = Regex("""enum \{ (TALK_[A-Z_,\s]+)\};""").find(game)!!.groupValues[1]
            .split(",").map { it.trim() }.filter { it.startsWith("TALK_") && it != "TALK_KINDS" }
            .map { it.removePrefix("TALK_").lowercase() }
        assertEquals(SurvivorLines.KINDS, kinds)
        val cast = Regex("""enum \{ (CAST_[A-Z_,\s]+)\};""").find(game)!!.groupValues[1]
            .split(",").map { it.trim() }.filter { it.startsWith("CAST_") && it != "CAST_COUNT" }
        for (dir in listOf("values", "values-pt-rBR")) {
            val a = arrays(dir)
            assertEquals(cast.size, a.getValue("surv_cast_names").size)
            assertEquals(define("DRAWN_NAMES"), a.getValue("surv_names").size)
            assertEquals(define("DRAWN_TRADES"), a.getValue("surv_trades").size)
            assertEquals(define("DRAWN_TEMPERS"), a.keys.count { it.startsWith("surv_temper_") })
            assertEquals(define("DRAWN_BELIEFS"), a.keys.count { it.startsWith("surv_belief_") })
            for (who in cast) {
                val lines = a.getValue("surv_line_" + who.removePrefix("CAST_").lowercase())
                // Everyone can say they arrived and say hello, in both languages.
                assertTrue("$dir $who", lines.any { it.startsWith("arrive|") } && lines.any { it.startsWith("hello|") })
            }
        }
        // Both languages have the same lines, kind by kind.
        val en = arrays("values").filterKeys { it.startsWith("surv_line_") || it.startsWith("surv_temper_") || it.startsWith("surv_belief_") }
        val pt = arrays("values-pt-rBR")
        for ((name, lines) in en) assertEquals(name, lines.map { it.substringBefore('|') }, pt.getValue(name).map { it.substringBefore('|') })
    }
}
