package io.github.paviogames.wardlight

import io.github.paviogames.wardlight.ui.BuildBlock
import io.github.paviogames.wardlight.ui.BuildBlock.Kind

/**
 * One way to make blocks or items from others: no crafting grid, just what goes
 * in and what comes out, and what it needs without using it up: a [tool]
 * carried and a workstation ([station]) within reach.
 */
data class Recipe(
    /** The blocks or items used up, each with how many (one or two kinds). */
    val inputs: List<Pair<BuildBlock, Int>>,
    val output: BuildBlock,
    val count: Int,
    /** A workstation that must stand near the player (a workbench, a kiln, a stove or a campfire): the recipe is made there, not from the bag. */
    val station: BuildBlock? = null,
    /** A tool the player must carry. */
    val tool: BuildBlock? = null,
    /** Made only at a laboratory's bench whose wing has power (lab.c), not at a workstation. */
    val machine: Boolean = false,
    /** The note (StoryNotes) the player must have read to know it; -1: everyone knows it. */
    val note: Int = -1,
) {
    init {
        require(inputs.size in 1..2 && inputs.all { it.second in 1..MAX_AMOUNT } && count in 1..MAX_AMOUNT)
        require(inputs.none { it.first == output })
        require(station == null || station.stationBit != 0)
        require(tool == null || tool.kind == Kind.TOOL)
        require(!machine || station == null)
        require(note in -1..31)
    }

    /**
     * Whether [counts] (blocks and items carried, by [BuildBlock] index) are
     * enough to make it once, with the tool, where [stations] (the
     * workstations near the player, [BlocksStats.survivalFlags]) say.
     */
    fun canMake(counts: List<Int>, stations: Int): Boolean =
        inputs.all { (block, n) -> counts.getOrElse(block.ordinal) { 0 } >= n } && hasTool(counts) && hasStation(stations)

    fun hasTool(counts: List<Int>): Boolean = tool == null || counts.getOrElse(tool.ordinal) { 0 } > 0

    fun hasStation(stations: Int): Boolean =
        if (machine) stations and LAB_MACHINE != 0 else station == null || stations and station.stationBit != 0

    /** Whether a player who has read the notes in [notesRead] (bit n: note n) knows it. */
    fun known(notesRead: Int): Boolean = note < 0 || notesRead and (1 shl note) != 0

    companion object {
        /** What one byte of the shared file can hold. */
        const val MAX_AMOUNT = 64

        /** BlocksStats.survivalFlags: a laboratory's bench with power is within reach (SURVIVAL_NEAR_LAB). */
        const val LAB_MACHINE = 32

        /** What the station byte of a craft says for a laboratory's machine (LAB_MACHINE_STATION). */
        const val MACHINE_STATION = 254
    }
}

/**
 * A recipe by palette places, as the game keeps it (UiRecipe in
 * game/generated.h): what the app's screens list and send. From
 * [BlocksRecipes.ALL], or from the game when the world's mods ask for the
 * app's screens ([ModThings]), so that a mod's things and recipes show
 * there too. The game checks whatever it is sent.
 */
data class Craftable(
    /** The palette places used up, each with how many (one or two). */
    val inputs: List<Pair<Int, Int>>,
    val output: Int,
    val count: Int,
    /** A workstation's palette place (-1: none). */
    val station: Int = -1,
    /** A tool's palette place (-1: none). */
    val tool: Int = -1,
    val machine: Boolean = false,
    val note: Int = -1,
) {
    /** The workstation, as the game's own block (a mod's recipe is made at the game's workstations only). */
    val stationBlock: BuildBlock? get() = BuildBlock.entries.getOrNull(station)

    fun canMake(counts: List<Int>, stations: Int): Boolean =
        inputs.all { (place, n) -> counts.getOrElse(place) { 0 } >= n } && hasTool(counts) && hasStation(stations)

    fun hasTool(counts: List<Int>): Boolean = tool < 0 || counts.getOrElse(tool) { 0 } > 0

    fun hasStation(stations: Int): Boolean =
        if (machine) stations and Recipe.LAB_MACHINE != 0 else station < 0 || stations and (stationBlock?.stationBit ?: 0) != 0

    fun known(notesRead: Int): Boolean = note < 0 || notesRead and (1 shl note) != 0

    companion object {
        fun of(recipe: Recipe): Craftable = Craftable(
            recipe.inputs.map { it.first.ordinal to it.second }, recipe.output.ordinal, recipe.count,
            recipe.station?.ordinal ?: -1, recipe.tool?.ordinal ?: -1, recipe.machine, recipe.note,
        )

        /**
         * One recipe as the game keeps it (ten bytes: two inputs, their
         * amounts, the output, how many, the station, the tool, the machine
         * and the note), within [places] palette places; null when it does
         * not hold together.
         */
        fun of(bytes: ByteArray, places: Int): Craftable? {
            if (bytes.size < 10) return null
            val v = IntArray(10) { bytes[it].toInt() }
            fun place(p: Int) = p in 0 until places
            fun noneOr(p: Int) = p == -1 || place(p)
            if (!place(v[0]) || v[2] !in 1..Recipe.MAX_AMOUNT || !place(v[4]) || v[5] !in 1..Recipe.MAX_AMOUNT) return null
            if (!noneOr(v[6]) || !noneOr(v[7]) || v[8] !in 0..1 || v[9] !in -1..31) return null
            val inputs = buildList {
                add(v[0] to v[2])
                if (v[1] != -1) {
                    if (!place(v[1]) || v[3] !in 1..Recipe.MAX_AMOUNT) return null
                    add(v[1] to v[3])
                }
            }
            return Craftable(inputs, v[4], v[5], v[6], v[7], v[8] == 1, v[9])
        }

        private val GAME: List<Craftable> by lazy { BlocksRecipes.ALL.map(::of) }

        /** What the screens list: the game's as the mods left them when told, else the game's own. */
        val shown: List<Craftable> get() = ModThings.recipes ?: GAME
    }
}

/**
 * Every recipe, in the order the inventory lists them: the one table to change
 * to rebalance the game. The game only checks and applies what it is sent
 * (see BlocksSession.craft and craft() in blocks.c), including the tool and
 * the workstation.
 */
object BlocksRecipes {
    val ALL: List<Recipe> = listOf(
        // By hand, from the bag: what needs no tool and no fire. Improvised
        // tools from what lies on the ground, a fire and a workbench.
        Recipe(listOf(BuildBlock.STICK to 1, BuildBlock.FLINT to 1), BuildBlock.KNIFE, 1),
        Recipe(listOf(BuildBlock.STICK to 2, BuildBlock.FLINT to 2), BuildBlock.PICK, 1),
        Recipe(listOf(BuildBlock.STICK to 2, BuildBlock.FLINT to 3), BuildBlock.AXE, 1),
        Recipe(listOf(BuildBlock.STICK to 4, BuildBlock.STONE to 3), BuildBlock.CAMPFIRE, 1),
        Recipe(listOf(BuildBlock.WOOD to 3, BuildBlock.STICK to 2), BuildBlock.WORKBENCH, 1),
        // At a workbench. Wood: a knife strips a log into a plank; a saw cuts two, and cuts a plank into sticks.
        Recipe(listOf(BuildBlock.WOOD to 1), BuildBlock.PLANKS, 1, station = BuildBlock.WORKBENCH, tool = BuildBlock.KNIFE),
        Recipe(listOf(BuildBlock.WOOD to 1), BuildBlock.PLANKS, 2, station = BuildBlock.WORKBENCH, tool = BuildBlock.SAW),
        Recipe(listOf(BuildBlock.PLANKS to 1), BuildBlock.STICK, 8, station = BuildBlock.WORKBENCH, tool = BuildBlock.SAW),
        // The saw, also found in the ruins: a flint edge on a wooden back. It cuts blocks into shapes where they stand.
        Recipe(listOf(BuildBlock.PLANKS to 1, BuildBlock.FLINT to 2), BuildBlock.SAW, 1, station = BuildBlock.WORKBENCH),
        // The chisel: a flint point bound to a stick. It takes little cubes out of blocks where they stand.
        Recipe(listOf(BuildBlock.STICK to 1, BuildBlock.FLINT to 2), BuildBlock.CHISEL, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.STICK to 1, BuildBlock.STONE to 2), BuildBlock.HAMMER, 1, station = BuildBlock.WORKBENCH),
        // The drafting board: a board of planks and a stick of charcoal to draw with (game/build.c).
        Recipe(listOf(BuildBlock.PLANKS to 2, BuildBlock.STICK to 1), BuildBlock.DRAFT_BOARD, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.PORTAL_PARTS to 2, BuildBlock.METAL to 2), BuildBlock.ANTE_KEY, 1, station = BuildBlock.WORKBENCH),
        // Workstations, building and clothes.
        Recipe(listOf(BuildBlock.STONE to 6, BuildBlock.DIRT to 2), BuildBlock.KILN, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.STONE_BRICKS to 4, BuildBlock.BRICKS to 2), BuildBlock.STOVE, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.STONE to 1), BuildBlock.STONE_BRICKS, 1, station = BuildBlock.WORKBENCH, tool = BuildBlock.PICK),
        Recipe(listOf(BuildBlock.BRICKS to 2, BuildBlock.PLANKS to 1), BuildBlock.ROOF, 3, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.PLANKS to 2, BuildBlock.GLASS to 1), BuildBlock.LAMP, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.PLANKS to 6), BuildBlock.CHEST, 1, station = BuildBlock.WORKBENCH),
        // A portal (portals.c), from portal pieces: where one goes into the Antessala.
        Recipe(listOf(BuildBlock.PORTAL_PARTS to 2, BuildBlock.STONE_BRICKS to 2), BuildBlock.PORTAL, 1, station = BuildBlock.WORKBENCH),
        Recipe(listOf(BuildBlock.HIDE to 3, BuildBlock.WOOL to 2), BuildBlock.COAT, 1, station = BuildBlock.WORKBENCH, tool = BuildBlock.KNIFE),
        // At a kiln: what fire makes of sand and earth.
        Recipe(listOf(BuildBlock.SAND to 1), BuildBlock.GLASS, 1, station = BuildBlock.KILN),
        Recipe(listOf(BuildBlock.DIRT to 2, BuildBlock.SAND to 1), BuildBlock.BRICKS, 2, station = BuildBlock.KILN),
        Recipe(listOf(BuildBlock.SAND to 1, BuildBlock.STONE to 1), BuildBlock.PLASTER, 2, station = BuildBlock.KILN),
        // Food: at a campfire, at a stove.
        Recipe(listOf(BuildBlock.RAW_MEAT to 1), BuildBlock.COOKED_MEAT, 1, station = BuildBlock.CAMPFIRE),
        Recipe(listOf(BuildBlock.EGG to 1), BuildBlock.COOKED_EGG, 1, station = BuildBlock.CAMPFIRE),
        Recipe(listOf(BuildBlock.RAW_MEAT to 1, BuildBlock.FAT to 1), BuildBlock.FRIED_MEAT, 2, station = BuildBlock.STOVE),
        // At a laboratory's benches, for whoever read its notes: the portal pieces (note 9).
        Recipe(listOf(BuildBlock.LAMP to 2, BuildBlock.GLASS to 4), BuildBlock.PORTAL_PARTS, 1, machine = true, note = 9),
        Recipe(listOf(BuildBlock.PORTAL_PARTS to 3, BuildBlock.LAMP to 1), BuildBlock.POCKET_KEY, 1, machine = true, note = 9),
        // The laboratory as a base: the Lamp-post (game/wards.c), for whoever read the towers' note (11).
        Recipe(listOf(BuildBlock.LAMP to 1, BuildBlock.GLASS to 4), BuildBlock.LAMPPOST, 1, machine = true, note = 11),
    )

    /**
     * What the world gives without a recipe: blocks broken in it (shade stone
     * on the other side), things lying on the ground (sticks, flint, and the
     * knife and saw left in the ruins), stoves in the ruins, berries from
     * leaves, what hunting gives, the half blocks the saw cuts off, the
     * shards the Porteiro leaves, and what the Altamar's stations are built of.
     */
    val NATURAL: Set<BuildBlock> = setOf(
        BuildBlock.WOOD, BuildBlock.STONE, BuildBlock.DIRT, BuildBlock.SAND, BuildBlock.LEAVES, BuildBlock.SHADE,
        BuildBlock.STICK, BuildBlock.FLINT, BuildBlock.KNIFE, BuildBlock.SAW, BuildBlock.STOVE, BuildBlock.BERRIES,
        BuildBlock.RAW_MEAT, BuildBlock.FAT, BuildBlock.HIDE, BuildBlock.WOOL, BuildBlock.EGG,
        BuildBlock.HALF_WOOD, BuildBlock.HALF_PLANKS, BuildBlock.HALF_STONE, BuildBlock.HALF_STONE_BRICKS,
        BuildBlock.HALF_BRICKS, BuildBlock.HALF_GLASS, BuildBlock.HALF_ROOF, BuildBlock.HALF_PLASTER,
        BuildBlock.CRYSTAL_SHARDS, // only the Porteiro leaves them, turned to crystal (lab.c)
        // Broken off the Altamar's stations (haven.c), each as itself.
        BuildBlock.CONCRETE, BuildBlock.METAL, BuildBlock.LIT_WINDOW, BuildBlock.COT, BuildBlock.SIGN,
        BuildBlock.LUME, BuildBlock.COAL, // from the walls of caves (world.c, ores_put)
    )
}
