package io.github.paviogames.wardlight

import android.content.res.Resources
import io.github.paviogames.wardlight.ui.Things

/**
 * What a survivor says when the player talks to them. The game (survivors.c)
 * only says who it is and what about ([BlocksStats.talkWho], [BlocksStats.talkKind]);
 * the words are here, in the string arrays (`surv_line_*` for the fixed cast,
 * `surv_temper_*` and `surv_belief_*` for people drawn from the seed), as
 * "kind|text" items.
 */
object SurvivorLines {
    /** The game's TALK_* order. */
    val KINDS = listOf(
        "arrive", "hello", "day", "night", "rumor", "lit", "ask", "thanks", "trade", "note", "remember", "found", "reunion",
        "accept", "refuse",
        // The answers to what the player says aloud (game/voice.c, VoiceTalk.kt).
        "name", "how", "noneed", "work", "nowork", "ok", "welcome", "huh",
        "need_food", "need_shelter", "need_warmth", "need_hygiene", "need_comfort", "need_safety",
        // A word learned or known by ear (game/voice.c): %2$s is the thing it means.
        "learn", "known",
        // Said in the world (voice.c): too far to hear well.
        "far",
        // The survivors' talk (game/society.c, Talk): what they heard a player do (%3$s whom), what they say to each
        // other aloud, and answers by how they are. %4$s: how the one speaking calls the player (soc_player_calls).
        "gossip", "chat", "reply",
        "gossip_help", "gossip_told", "gossip_told_help", "hello_friend", "hello_cold", "how_good", "how_bad", "how_sick",
        "chat_sick", "chat_taken", "chat_hungry", "chat_cold", "chat_player", "chat_gossip", "chat_sad", "chat_glad",
        "chat_comfort", "chat_wow",
        // A builder of the society: what a house going up waits for that the stock does not make (game/works.c).
        "need_work",
        // One who knows a craft, with a fire too cold for it (game/society.c, Crafts).
        "craft_heat",
        // A resident teaching a player how their craft is done, after the third trade (game/society.c, Crafts).
        "teach_cook", "teach_glass", "teach_smith",
        // Not sure what the player said aloud: "hm?" while it is heard again (game/voice.c, VoiceTalk.kt).
        "think",
        // How a village explains those taken at night, by what it saw (game/society.c): the mist, or monsters in it.
        "taken_mist", "taken_monsters",
        // What a village's people say of its great fire (game/works.c): lit, or out for want of wood.
        "fire_lit", "fire_out",
    )

    val HUH = KINDS.indexOf("huh")

    /** Lines that are no deal, even from someone with one open: "come closer", and what they heard a player do. */
    val NO_DEAL = setOf("far", "gossip", "gossip_help", "gossip_told", "gossip_told_help", "think").map { KINDS.indexOf(it) }.toSet()

    /** "Hm?": not sure what the player said, while it is heard again; the answer follows it. */
    val THINK = KINDS.indexOf("think")

    /**
     * A line said aside, to another resident (the society's TALK_ASIDE in
     * Heard.variant, society.c, Talk): said aloud whether or not the player
     * spoke, and no deal. The bit is 0 until the society's part is in.
     */
    const val ASIDE = 1 shl 28

    /** Whether [variant] (BlocksStats.talkVariant) says the line was said aside. */
    fun aside(variant: Int): Boolean = variant and ASIDE != 0

    /**
     * The rest of BlocksStats.talkVariant (game/survivors.c): which line (bits 0-11), the nickname the one speaking
     * calls the player (12-15), whom the line is about (16-27, [about]) and how they call the player (29-30, [CALLS]).
     */
    private const val LINE_MASK = 0xfff
    private const val NICK_SHIFT = 12
    private const val ABOUT_SHIFT = 16
    private const val CALLS_SHIFT = 29

    /** society.c's SOC_CALLS_* ways, as soc_player_calls names them ("new" by the profile's voice). */
    private val CALLS = listOf("new", "person", "came", "nick")

    /** The player's profile voice is a man's (BlocksProfile.Voice.MALE): "o novo" rather than "a nova". */
    @Volatile var playerMale: Boolean = false

    /** Whom the line is about, as society.c's soc_about says it: 1 + a cast member, [ABOUT_NAME] + a drawn name; 0 none. */
    fun about(variant: Int): Int = (variant ushr ABOUT_SHIFT) and 0xfff

    /** The game's CAST_COUNT: the fixed cast, before the drawn. */
    const val CAST_COUNT = 10

    /** Where the drawn names begin in [about] (society.c's soc_about: 1 + CAST_COUNT). */
    const val ABOUT_NAME = CAST_COUNT + 1

    /** What one of the society needs that is a work or an action, not a thing (society.c, Needs): shown with a "done" button. */
    val NEED_WORKS = setOf(KINDS.indexOf("need_hygiene"), KINDS.indexOf("need_safety"))

    /** CAST_CAIO and TALK_REUNION: Caio meeting his mother again ("Retorno ao lar"). */
    const val CAIO = 9

    /** SURVIVOR_FOLK: one of the society's people (society.c), who may be asked to take up some work. */
    const val FOLK = 11
    val REUNION = KINDS.indexOf("reunion")

    /**
     * A thing and how many, as the game sends them ((palette index + 1) | count << 8;
     * 0: none), or null.
     */
    fun thing(code: Int): Pair<Int, Int>? = if (code and 0xff == 0) null else (code and 0xff) - 1 to (code shr 8)

    /** The game's CAST_* order; the index past the end is a person drawn from the seed. */
    private val CAST_LINES = listOf(
        R.array.surv_line_jorge, R.array.surv_line_marta, R.array.surv_line_joana, R.array.surv_line_helio,
        R.array.surv_line_lucas, R.array.surv_line_pedro, R.array.surv_line_marcio, R.array.surv_line_ana,
        R.array.surv_line_teixeira, R.array.surv_line_caio,
    )
    private val TEMPERS = listOf(
        R.array.surv_temper_0, R.array.surv_temper_1, R.array.surv_temper_2, R.array.surv_temper_3, R.array.surv_temper_4,
    )
    private val BELIEFS = listOf(
        R.array.surv_belief_0, R.array.surv_belief_1, R.array.surv_belief_2, R.array.surv_belief_3, R.array.surv_belief_4,
    )

    /** Who is talking: "Marta", or a drawn person's name and trade ("Cida, da padaria"). */
    fun speaker(res: Resources, stats: BlocksStats): String {
        if (stats.talkWho in CAST_LINES.indices) return res.getStringArray(R.array.surv_cast_names)[stats.talkWho]
        val names = res.getStringArray(R.array.surv_names)
        val trades = res.getStringArray(R.array.surv_trades)
        return res.getString(
            R.string.blocks_talk_drawn,
            names[stats.talkName.mod(names.size)],
            trades[stats.talkTrade.mod(trades.size)],
        )
    }

    /** What they say. */
    fun line(res: Resources, stats: BlocksStats): String {
        val kind = KINDS.getOrElse(stats.talkKind) { "hello" }
        val sources = if (stats.talkWho in CAST_LINES.indices) {
            listOf(CAST_LINES[stats.talkWho])
        } else {
            // A drawn person's belief shows at night and in rumours; the rest is their temperament.
            listOf(BELIEFS[stats.talkBelief.mod(BELIEFS.size)], TEMPERS[stats.talkTemper.mod(TEMPERS.size)]) +
                if (stats.talkWho == FOLK) listOf(R.array.soc_need_lines) else emptyList()
        }
        // The answers to what is said aloud, for whoever has no line of their own for it, and what anyone says of what
        // they heard and to each other.
        val items = (sources + R.array.voice_lines + R.array.soc_talk_lines).flatMap { res.getStringArray(it).toList() }
        val word = stats.voiceWord - 1
        return pick(items, kind, stats.talkVariant and LINE_MASK).replace("%1\$s", name(res, stats))
            .replace("%2\$s", if (word >= 0) Things.label(res, word) else "")
            .replace("%3\$s", about(res, about(stats.talkVariant)))
            .replace("%4\$s", calls(res, stats.talkVariant))
            .replaceFirstChar { it.uppercase() } // "a pessoa nova ..." may begin it
    }

    /** How the one speaking calls the player ([CALLS], with their nickname), from a variant. */
    fun calls(res: Resources, variant: Int): String {
        val way = CALLS[(variant ushr CALLS_SHIFT) and 3]
        val kind = if (way == "new") if (playerMale) "new_m" else "new_f" else way
        return pick(res.getStringArray(R.array.soc_player_calls).toList(), kind, (variant ushr NICK_SHIFT) and 15)
    }

    /** Whom a line is about ([about]'s code): 1 + the fixed cast's index, or [ABOUT_NAME] + a drawn name's. */
    fun about(res: Resources, code: Int): String {
        val cast = res.getStringArray(R.array.surv_cast_names)
        val names = res.getStringArray(R.array.surv_names)
        return when {
            code in 1..cast.size -> cast[code - 1]
            code >= ABOUT_NAME && code - ABOUT_NAME < names.size -> names[code - ABOUT_NAME]
            else -> ""
        }
    }

    /** Just the name: "Marta", "Cida". */
    fun name(res: Resources, stats: BlocksStats): String {
        if (stats.talkWho in CAST_LINES.indices) return res.getStringArray(R.array.surv_cast_names)[stats.talkWho]
        val names = res.getStringArray(R.array.surv_names)
        return names[stats.talkName.mod(names.size)]
    }

    /**
     * The [variant]-th line of [kind] among "kind|text" [items], or failing
     * that a "hello" or "day" one (not every person has every kind).
     */
    fun pick(items: List<String>, kind: String, variant: Int): String {
        for (k in listOf(kind, "hello", "day")) {
            val lines = items.filter { it.substringBefore('|') == k }.map { it.substringAfter('|') }
            if (lines.isNotEmpty()) return lines[variant.mod(lines.size)]
        }
        return items.firstOrNull()?.substringAfter('|').orEmpty()
    }
}
