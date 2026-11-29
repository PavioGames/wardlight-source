package io.github.paviogames.wardlight

/**
 * The choices a world is made with, as the game lists them
 * (game/world_options.c, one line each): the same list the PC's screens
 * draw, so a session that adds a choice adds it to both. The words are the
 * app's strings, named in the list.
 */
data class WorldOptions(
    /** The categories, by their number: a string's name. */
    val categories: List<String>,
    /** The ready-made modes (Clássico, Sobrevivência dura, Criativo): their names and hints. */
    val modes: List<Pair<String, String?>>,
    val options: List<Option>,
) {
    data class Option(
        /** The word in the world's file; [part] is set for a part of the society's line. */
        val key: String,
        val part: String?,
        val category: Int,
        val name: String,
        /** Said under it whatever the value, or null. */
        val hint: String?,
        val values: List<String>,
        val labels: List<String>,
        /** Said under it for each value, or null. */
        val hints: List<String?>,
        /** The value of each mode, an index into [values]. */
        val modes: List<Int>,
        /** Only when the world is made. */
        val locked: Boolean,
        /** Not shown in creative. */
        val survival: Boolean,
    )

    /** The choices of [mode], an index into each option's values. */
    fun mode(mode: Int): List<Int> = options.map { it.modes.getOrElse(mode) { 0 } }

    /** Which mode [chosen] is, or -1 (custom). */
    fun whichMode(chosen: List<Int>): Int = modes.indices.firstOrNull { mode(it) == chosen } ?: -1

    /** Whether [chosen] makes a creative world. */
    fun creative(chosen: List<Int>): Boolean =
        options.indices.any { options[it].key == "creative" && options[it].values.getOrNull(chosen[it]) == "true" }

    /**
     * [chosen] as the world's file keeps it (BlocksWorlds.create): each
     * option's word and value, the society's parts joined in one line ("" in
     * creative, as the game does), and a survival-only on/off choice off in
     * creative.
     */
    fun properties(chosen: List<Int>): Map<String, String> {
        val creative = creative(chosen)
        val out = linkedMapOf<String, String>()
        val society = mutableListOf<String>()
        options.forEachIndexed { i, o ->
            val value = o.values.getOrElse(chosen[i]) { o.values.first() }
            when {
                o.part != null -> if (!creative) society += "${o.part}=$value"
                creative && o.survival && o.values.getOrNull(1) == "true" -> out[o.key] = "false"
                else -> out[o.key] = value
            }
        }
        out["society"] = society.joinToString(" ")
        return out
    }

    companion object {
        /** Reads the game's list; an empty one if the text is not it. */
        fun parse(text: String): WorldOptions {
            val categories = sortedMapOf<Int, String>()
            val modes = sortedMapOf<Int, Pair<String, String?>>()
            val options = mutableListOf<Option>()
            fun named(s: String): String? = s.takeIf { it != "-" && it.isNotEmpty() }
            for (line in text.lineSequence()) {
                val words = line.split(' ')
                when {
                    line.startsWith("C ") && words.size == 3 -> words[1].toIntOrNull()?.let { categories[it] = words[2] }
                    line.startsWith("P ") && words.size == 4 -> words[1].toIntOrNull()?.let { modes[it] = words[2] to named(words[3]) }
                    line.startsWith("O ") -> {
                        val f = line.removePrefix("O ").split('|')
                        if (f.size != 11) continue
                        val values = f[5].split(',')
                        val labels = f[6].split(',')
                        val hints = f[7].split(',').map { named(it) }
                        val presets = f[8].split(',').mapNotNull { it.toIntOrNull() }
                        val category = f[2].toIntOrNull() ?: continue
                        if (values.isEmpty() || labels.size != values.size || hints.size != values.size) continue
                        if (presets.any { it !in values.indices }) continue
                        options += Option(f[0], named(f[1]), category, f[3], named(f[4]), values, labels, hints, presets,
                            f[9] == "1", f[10] == "1")
                    }
                }
            }
            return WorldOptions(categories.values.toList(), modes.values.toList(), options)
        }

        /** The game's list, or null when the game's library is not there. */
        fun fromGame(): WorldOptions? =
            if (!NativeGame.isAvailable) null
            else runCatching { parse(NativeGame.worldOptions()) }.getOrNull()?.takeIf { it.options.isNotEmpty() }

        /** A string of the app's by its name (R.string), or 0. */
        fun stringId(name: String?): Int =
            if (name == null) 0 else runCatching { R.string::class.java.getField(name).getInt(null) }.getOrDefault(0)
    }
}
