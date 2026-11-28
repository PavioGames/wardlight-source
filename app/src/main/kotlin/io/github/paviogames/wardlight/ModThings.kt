package io.github.paviogames.wardlight

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * A mod's thing as the app's own screens show it: its name, its labels,
 * its colours and kind (as the game's [ui.BuildBlock.Kind] ordinals:
 * block, material, tool, food, clothing). Its place in the palette is
 * [ModThings.base] plus its index in [ModThings.things].
 */
data class ModThing(
    val name: String,
    val label: String,
    val labelPt: String,
    /** 0xAARRGGBB. */
    val color: Long,
    val accent: Long,
    val kind: Int,
)

/**
 * The world's mods' things and the game's recipes as the mods left them
 * (game/mods_net.c, mods_view), for the app's own screens when the world's
 * mods ask for them (a mod's pack.txt: `screens = app`; [BlocksMods.wantsAppScreens]).
 * Empty until the game has told them: then the screens show the game's
 * own things and recipes, as without mods.
 */
object ModThings {
    /** The palette places that are the game's own ([ui.BuildBlock] entries). */
    @Volatile var base: Int = 0
        private set

    @Volatile var things: List<ModThing> = emptyList()
        private set

    /** The game's recipes as the mods left them, or null: the game's own ([BlocksRecipes.ALL]). */
    @Volatile var recipes: List<Craftable>? = null
        private set

    private const val NAME = 32
    private const val LABEL = 48
    private const val ENTRY = 4 + NAME + 2 * LABEL + 4 + 4 + 4
    private const val RECIPE = 10

    /** Takes the game's bytes ([NativeGame.modsView]); false (and nothing changes) when they make no sense. */
    fun read(bytes: ByteArray, gameBase: Int): Boolean {
        val parsed = parse(bytes, gameBase) ?: return false
        base = gameBase
        things = parsed.first
        recipes = parsed.second.takeIf { it.isNotEmpty() || parsed.first.isNotEmpty() }
        return true
    }

    fun clear() {
        things = emptyList()
        recipes = null
    }

    /** The things and recipes in [bytes], or null. Only a game whose own places are [gameBase] is read. */
    fun parse(bytes: ByteArray, gameBase: Int): Pair<List<ModThing>, List<Craftable>>? {
        if (bytes.size < 9 || bytes[0].toInt() != 1) return null
        val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        b.position(1)
        val base = b.int
        val count = b.int
        if (base != gameBase || count < 0 || count > 64 || bytes.size < 9 + count * ENTRY + 4) return null
        val things = List(count) {
            b.int // its number in the world: the game's to know
            val name = text(b, NAME)
            val label = text(b, LABEL)
            val labelPt = text(b, LABEL)
            val color = b.int.toLong() and 0xFFFFFFFFL
            val accent = b.int.toLong() and 0xFFFFFFFFL
            val kind = b.int.coerceIn(0, 4)
            ModThing(name, label.ifEmpty { name }, labelPt.ifEmpty { label.ifEmpty { name } }, color, accent, kind)
        }
        val recipes = b.int
        if (recipes < 0 || recipes > 256 || b.remaining() < recipes * RECIPE) return null
        val places = base + count
        val made = (0 until recipes).mapNotNull {
            val r = ByteArray(RECIPE)
            b.get(r)
            Craftable.of(r, places)
        }
        return things to made
    }

    private fun text(b: ByteBuffer, size: Int): String {
        val raw = ByteArray(size)
        b.get(raw)
        val end = raw.indexOf(0).let { if (it < 0) size else it }
        return String(raw, 0, end, Charsets.UTF_8).filter { it >= ' ' }
    }
}
