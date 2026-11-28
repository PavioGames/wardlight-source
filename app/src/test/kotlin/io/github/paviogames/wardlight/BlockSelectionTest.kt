package io.github.paviogames.wardlight

import io.github.paviogames.wardlight.ui.BlockSelection
import io.github.paviogames.wardlight.ui.BuildBlock
import io.github.paviogames.wardlight.ui.Inventory
import io.github.paviogames.wardlight.ui.missingFor
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class BlockSelectionTest {
    private val sent = mutableListOf<Int>()
    private val arranged = mutableListOf<List<Int>>()

    private fun selection(initial: List<Int> = emptyList(), creative: Boolean = false) =
        BlockSelection(initial, creative, send = { sent += it }, onArranged = { arranged += it })

    @Test
    fun defaultsDependOnTheMode() {
        assertEquals(BuildBlock.entries.take(9).map { it.ordinal }, selection(creative = true).slots.toList())
        val survival = selection().slots.toList()
        assertEquals(BuildBlock.DIRT.ordinal, survival[0])
        assertEquals(9, survival.toSet().size)
    }

    @Test
    fun invalidSavedArrangementFallsBackToTheDefault() {
        assertEquals(selection().slots.toList(), selection(listOf(1, 1, 1)).slots.toList())
        assertEquals(selection().slots.toList(), selection(listOf(0, 1, 2, 3, 4, 5, 6, 7, 99)).slots.toList())
    }

    @Test
    fun selectWrapsAndTellsTheGameTheBlock() {
        val s = selection(creative = true)
        s.select(-1)
        assertEquals(8, s.index.intValue)
        assertEquals(s.slots[8], sent.last())
        s.next()
        assertEquals(0, s.index.intValue)
    }

    @Test
    fun assignSwapsWithTheBlocksOtherPlace() {
        val s = selection(creative = true) // places hold blocks 0..8
        s.select(2)
        s.assign(5)
        assertEquals(5, s.slots[2])
        assertEquals(2, s.slots[5])
        assertEquals(5, sent.last())
        assertEquals(s.slots.toList(), arranged.last())
        s.assign(BuildBlock.LEAVES.ordinal) // not in the bar yet
        assertEquals(BuildBlock.LEAVES.ordinal, s.slots[2])
        assertEquals(9, s.slots.toSet().size)
    }

    @Test
    fun collectedBlocksTakeEmptyPlacesInSurvival() {
        val s = selection(listOf(9, 7, 8, 10, 11, 0, 1, 3, 6))
        val counts = MutableList(16) { 0 }
        counts[9] = 5 // dirt, already in the bar
        counts[BuildBlock.ROOF.ordinal] = 2 // not in the bar
        s.fill(counts)
        assertEquals(9, s.slots[0])
        assertEquals(BuildBlock.ROOF.ordinal, s.slots[1]) // first place whose block ran out
        assertTrue(arranged.isNotEmpty())
    }

    @Test
    fun toolsAndMaterialsDoNotTakePlacesButFoodDoes() {
        val s = selection(listOf(9, 7, 8, 10, 11, 0, 1, 3, 6))
        val counts = MutableList(BuildBlock.entries.size) { 0 }
        counts[BuildBlock.KNIFE.ordinal] = 1
        counts[BuildBlock.STICK.ordinal] = 4
        s.fill(counts)
        assertTrue(BuildBlock.KNIFE.ordinal !in s.slots && BuildBlock.STICK.ordinal !in s.slots)
        s.assign(BuildBlock.KNIFE.ordinal) // chosen in the inventory: still no place
        assertTrue(BuildBlock.KNIFE.ordinal !in s.slots)
        counts[BuildBlock.BERRIES.ordinal] = 2
        s.fill(counts)
        assertTrue(BuildBlock.BERRIES.ordinal in s.slots)
    }

    @Test
    fun creativeNeverRearranges() {
        val s = selection(creative = true)
        val before = s.slots.toList()
        s.fill(List(16) { 1 })
        assertEquals(before, s.slots.toList())
    }

    @Test
    fun inventoryCursorWalksTheGridAndTheRecipes() {
        val inventory = Inventory(recipes = 3)
        inventory.items = (0 until 10).toList()
        inventory.recipeOrder = listOf(2, 0, 1)
        inventory.move(-1, 0)
        assertEquals(9, inventory.cursor.intValue) // wraps around the grid
        inventory.cursor.intValue = Inventory.COLUMNS - 1
        inventory.move(1, 0) // right from the last column: the recipes
        assertEquals(Inventory.TAB_RECIPES, inventory.tab.intValue)
        assertEquals(0, inventory.cursor.intValue)
        inventory.move(0, -1) // up from the first recipe: the last one
        assertEquals(2, inventory.cursor.intValue)
        val made = mutableListOf<Int>()
        inventory.cursor.intValue = 0
        inventory.confirm(selection(), craft = { made += it })
        assertEquals(listOf(2), made) // the recipe shown there, not the first of all
        inventory.move(1, 0) // right in the recipes, from the bag: no other place
        assertEquals(0, inventory.place.intValue)
        inventory.close()
        inventory.showAt(Inventory.PLACES[1]) // opened at a campfire: by hand, then the campfire's
        assertEquals(1, inventory.place.intValue)
        assertEquals(0, inventory.cursor.intValue)
        inventory.move(-1, 0)
        assertEquals(0, inventory.place.intValue)
        inventory.move(-1, 0) // left of the first place: back to the things
        assertEquals(Inventory.TAB_ITEMS, inventory.tab.intValue)
        inventory.switchTab()
        assertEquals(Inventory.TAB_RECIPES, inventory.tab.intValue)
        inventory.show()
        assertTrue(inventory.open.value)
    }

    @Test
    fun withoutRecipesTheCursorStaysInTheGrid() {
        val inventory = Inventory()
        inventory.items = (0 until 10).toList()
        inventory.cursor.intValue = Inventory.COLUMNS - 1
        inventory.move(1, 0)
        assertEquals(Inventory.COLUMNS, inventory.cursor.intValue)
        inventory.switchTab()
        assertEquals(Inventory.TAB_ITEMS, inventory.tab.intValue)
    }

    @Test
    fun theItemsTabShowsOnlyWhatIsCarried() {
        val counts = List(BuildBlock.entries.size) { 0 }.toMutableList()
        counts[BuildBlock.STICK.ordinal] = 2
        counts[BuildBlock.PLANKS.ordinal] = 1
        assertEquals(listOf(BuildBlock.PLANKS.ordinal, BuildBlock.STICK.ordinal), Inventory.visibleItems(counts, creative = false))
        assertEquals(BuildBlock.entries.size, Inventory.visibleItems(counts, creative = true).size)
    }

    @Test
    fun recipesAreGroupedByPlaceWithThePossibleFirst() {
        val counts = List(BuildBlock.entries.size) { 0 }.toMutableList()
        counts[BuildBlock.STICK.ordinal] = 2
        counts[BuildBlock.FLINT.ordinal] = 2
        // The bag: only what is made by hand. At a workstation used, that too and its own.
        val bag = Inventory.recipeOrder(counts, stations = 0)
        assertEquals(BlocksRecipes.ALL.count { it.station == null && !it.machine }, bag.size)
        assertTrue(bag.all { BlocksRecipes.ALL[it].station == null && !BlocksRecipes.ALL[it].machine })
        assertEquals(listOf(Inventory.PLACES[0]), Inventory.places())
        val every = Inventory.PLACES.flatMap { Inventory.recipeOrder(counts, stations = 0, at = it) }.toSet()
        assertEquals(BlocksRecipes.ALL.size, every.size)
        val order = Inventory.recipeOrder(counts, stations = 0, at = Inventory.placeNumbered(5))
        assertTrue(order.any { BlocksRecipes.ALL[it].station == BuildBlock.WORKBENCH })
        val places = order.map { Inventory.place(Craftable.of(BlocksRecipes.ALL[it])) }
        // Each place is one run, in the order of PLACES.
        assertEquals(Inventory.PLACES.filter { it in places }, places.distinct())
        // A knife and a pickaxe can be made: they come first, by hand.
        val first = order.take(2).map { BlocksRecipes.ALL[it].output }.toSet()
        assertEquals(setOf(BuildBlock.KNIFE, BuildBlock.PICK), first)
        // What a pickaxe-less player lacks for stone bricks: the stone and the tool.
        val bricks = BlocksRecipes.ALL.first { it.output == BuildBlock.STONE_BRICKS }
        assertEquals(listOf(BuildBlock.STONE.ordinal to 1, BuildBlock.PICK.ordinal to 0), missingFor(Craftable.of(bricks), counts))
    }
}
