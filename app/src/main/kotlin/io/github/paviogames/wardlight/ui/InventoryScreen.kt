package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.Craftable
import io.github.paviogames.wardlight.BlocksStats
import io.github.paviogames.wardlight.R
import io.github.paviogames.wardlight.Recipe

/**
 * Whether the inventory screen is open, which tab shows (what the player
 * carries, or the recipes) and what a controller or the arrow keys point at
 * in it: a place in [items] or in [recipeOrder], which the panel keeps up to
 * date with what is carried. [onOpenChanged] lets the game screen stop the
 * player and free the mouse pointer while it is open.
 */
class Inventory(
    /** Recipes there are (none in creative mode: no recipes tab). */
    private val recipes: Int = 0,
    private val onOpenChanged: (Boolean) -> Unit = {},
) {
    val open = mutableStateOf(false)

    /** [TAB_ITEMS] or [TAB_RECIPES]. */
    val tab = mutableIntStateOf(TAB_ITEMS)

    /** A place in [items] (items tab) or in [recipeOrder] (recipes tab). */
    val cursor = mutableIntStateOf(0)

    /** Which place's recipes the recipes tab shows: an index into [places] (by hand, campfire, kiln, stove, a laboratory's machine). */
    val place = mutableIntStateOf(0)

    /** The notes the player has read (bit n: note n): the recipes they know. */
    var notes: Int = ALL_NOTES

    /** The workstation the screen was opened at by using it (null: opened as the bag, which has only what is made by hand). */
    val at = mutableStateOf<Place?>(null)

    /** The things shown, as palette places ([Things]): what is carried (everything in creative mode). */
    var items: List<Int> = (0 until Things.count).toList()

    /** The recipes in the order shown, as indices into [Craftable.shown]. */
    var recipeOrder: List<Int> = List(recipes) { it }

    fun toggle() = if (open.value) close() else show()

    fun show() {
        if (open.value) return
        at.value = null
        open.value = true
        onOpenChanged(true)
    }

    /** Opens at the workstation [where] (one the player used): its recipes, which are only made there. */
    fun showAt(where: Place) {
        if (recipes == 0) return
        val wasOpen = open.value
        at.value = where
        open.value = true
        showTab(TAB_RECIPES)
        showPlace(places(where).indexOf(where).coerceAtLeast(0))
        if (!wasOpen) onOpenChanged(true)
    }

    fun close() {
        if (!open.value) return
        open.value = false
        at.value = null
        onOpenChanged(false)
    }

    /** Shows the other tab (when there are recipes), with the cursor on its first place. */
    fun switchTab() = showTab(if (tab.intValue == TAB_ITEMS) TAB_RECIPES else TAB_ITEMS)

    /** Shows the recipes made at [PLACES] index [which]. */
    fun showPlace(which: Int) {
        if (place.intValue != which) cursor.intValue = 0
        place.intValue = which
    }

    fun showTab(which: Int) {
        if (which == TAB_RECIPES && recipes == 0) return
        if (tab.intValue != which) cursor.intValue = 0
        tab.intValue = which
    }

    /**
     * Moves the cursor: through the grid of things ([COLUMNS] a row, wrapping
     * around) and right from its last column to the recipes; up and down
     * through the recipes, and left from them back to the things.
     */
    fun move(dx: Int, dy: Int) {
        val c = cursor.intValue
        if (tab.intValue == TAB_RECIPES) {
            if (dx != 0) { // the places, left and right; left of the first, back to the things
                val p = place.intValue + dx
                if (p < 0) showTab(TAB_ITEMS)
                else if (p < places(at.value).size) showPlace(p)
                return
            }
            val n = recipeOrder.size
            if (n > 0) cursor.intValue = ((c + dy) % n + n) % n
            return
        }
        val n = items.size
        if (dx > 0 && (c % COLUMNS == COLUMNS - 1 || c == n - 1) && recipes > 0) {
            showTab(TAB_RECIPES)
            return
        }
        if (n > 0) cursor.intValue = ((c + dx + dy * COLUMNS) % n + n) % n
    }

    /** Puts the thing under the cursor in the hotbar, or makes the recipe under it. */
    fun confirm(selection: BlockSelection, craft: (Int) -> Unit) {
        val c = cursor.intValue
        if (tab.intValue == TAB_ITEMS) items.getOrNull(c)?.let { selection.assign(it) }
        else recipeOrder.getOrNull(c)?.let { craft(it) }
    }

    companion object {
        const val COLUMNS = 8 // three rows of eight hold the bag's 24 kinds
        const val TAB_ITEMS = 0
        const val TAB_RECIPES = 1

        /** What the items tab shows: what is carried, blocks first; everything in creative mode. */
        fun visibleItems(counts: List<Int>, creative: Boolean): List<Int> =
            (0 until Things.count).filter { creative || counts.getOrElse(it) { 0 } > 0 }
                .sortedBy { if (Things.kind(it) == BuildBlock.Kind.BLOCK) 0 else 1 }

        /** Every note read: every recipe known. */
        const val ALL_NOTES = -1

        /** Where a recipe is made: by hand, at its workstation, or at a laboratory's machine. */
        fun place(recipe: Craftable): Place = Place(recipe.stationBlock, recipe.machine)

        /** Every place, by its number in the game (STATION_PLACE_*: by hand, campfire, kiln, stove, a laboratory's bench, workbench). */
        val PLACES: List<Place> = listOf(
            Place(), Place(BuildBlock.CAMPFIRE), Place(BuildBlock.KILN), Place(BuildBlock.STOVE), Place(machine = true),
            Place(BuildBlock.WORKBENCH),
        )

        /** The place a STATION_PLACE_* number names, or null. */
        fun placeNumbered(n: Int): Place? = PLACES.getOrNull(n)

        /** The places shown: by hand, and the workstation the screen was opened at by using it ([at]), if any. */
        fun places(at: Place? = null): List<Place> = if (at == null || at == PLACES[0]) listOf(PLACES[0]) else listOf(PLACES[0], at)

        /**
         * The recipes grouped by where they are made (by hand, then each
         * workstation), with those that can be made now first in each group;
         * only those known with [notes] read.
         */
        fun recipeOrder(counts: List<Int>, stations: Int, notes: Int = ALL_NOTES, at: Place? = null): List<Int> =
            places(at).flatMap { where -> recipesAt(where, counts, stations, notes) }

        /** The recipes made at [where] that a player with [notes] read knows, those possible now first. */
        fun recipesAt(where: Place, counts: List<Int>, stations: Int, notes: Int = ALL_NOTES): List<Int> =
            Craftable.shown.let { all ->
                all.indices.filter { place(all[it]) == where && all[it].known(notes) }.sortedBy { if (all[it].canMake(counts, stations)) 0 else 1 }
            }
    }
}

/** Where recipes are made: by hand, at a workstation ([station]), or at a completed laboratory's machine. */
data class Place(val station: BuildBlock? = null, val machine: Boolean = false) {
    /** The bit of [BlocksStats.survivalFlags] that says one is near (0: by hand). */
    val stationBit: Int get() = if (machine) Recipe.LAB_MACHINE else station?.stationBit ?: 0
}

/** What the carried amounts lack for a recipe: inputs short and the tool, as (thing, how many more; 0 for a tool). */
fun missingFor(recipe: Craftable, counts: List<Int>): List<Pair<Int, Int>> =
    recipe.inputs.mapNotNull { (place, n) ->
        val have = counts.getOrElse(place) { 0 }
        if (have < n) place to n - have else null
    } + listOfNotNull(recipe.tool.takeIf { it >= 0 && !recipe.hasTool(counts) }?.let { it to 0 })

/**
 * The inventory: the hotbar on top, and two tabs: what the player carries
 * (tap something to put it in the chosen place of the hotbar) and the
 * recipes, grouped by where they are made, those possible now first, and
 * what the others still lack. [stations]: the workstations near the player
 * ([BlocksStats.survivalFlags]).
 */
@Composable
fun InventoryPanel(
    inventory: Inventory,
    selection: BlockSelection,
    counts: List<Int>,
    creative: Boolean,
    stations: Int,
    onCraft: (Craftable) -> Unit,
    /** The bag and the base's chests together: what recipes can use. */
    baseCounts: List<Int> = counts,
    /** Different things in the bag, against its limit. */
    bagKinds: Int = 0,
    /** The notes the player has read (bit n: note n): the recipes they know. */
    notes: Int = Inventory.ALL_NOTES,
) {
    val recipeCounts = baseCounts.ifEmpty { counts }
    val items = Inventory.visibleItems(counts, creative)
    val shown = Inventory.places(inventory.at.value)
    val where = shown[inventory.place.intValue.coerceIn(0, shown.size - 1)]
    val order = if (creative) emptyList() else Inventory.recipesAt(where, recipeCounts, stations, notes)
    SideEffect {
        inventory.items = items
        inventory.recipeOrder = order
        inventory.notes = notes
    }
    val recipesTab = inventory.tab.intValue == Inventory.TAB_RECIPES && !creative
    // Covers the game: touches here never turn the camera or break blocks.
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f)).coverGame(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.fillMaxHeight(0.94f).widthIn(max = 620.dp).fillMaxWidth(0.94f)
                .background(Color(0xF01C1B1F), RoundedCornerShape(12.dp))
                .border(1.dp, Color.White.copy(alpha = 0.12f), RoundedCornerShape(12.dp))
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TabButton(stringResource(R.string.blocks_tab_items), !recipesTab) { inventory.showTab(Inventory.TAB_ITEMS) }
                if (!creative) {
                    TabButton(stringResource(R.string.blocks_recipes), recipesTab) { inventory.showTab(Inventory.TAB_RECIPES) }
                }
                Box(Modifier.weight(1f))
                if (!creative) {
                    Text(
                        stringResource(R.string.blocks_bag_kinds, bagKinds, BlocksStats.BAG_KINDS),
                        color = if (bagKinds >= BlocksStats.BAG_KINDS) Color(0xFFFF8A80) else Color.White.copy(alpha = 0.7f),
                        style = MaterialTheme.typography.labelMedium,
                    )
                }
                OutlinedButton(onClick = { inventory.close() }) {
                    Text(stringResource(R.string.blocks_close), color = Color.White)
                }
            }
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                HotbarRow(selection, counts, creative)
                Text(
                    stringResource(R.string.blocks_inventory_hint_short),
                    color = Color.White.copy(alpha = 0.6f),
                    style = MaterialTheme.typography.labelSmall,
                    modifier = Modifier.weight(1f),
                )
            }
            Box(Modifier.weight(1f).fillMaxWidth()) {
                if (recipesTab) {
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        PlaceTabs(inventory, recipeCounts, stations, notes, shown)
                        RecipeList(inventory, order, recipeCounts, stations, onCraft)
                    }
                }
                else ItemGrid(inventory, items, selection, counts, creative)
            }
        }
    }
}

@Composable
private fun TabButton(text: String, chosen: Boolean, onClick: () -> Unit) {
    Text(
        text,
        color = if (chosen) Color(0xFF1C1B1F) else Color.White,
        style = MaterialTheme.typography.titleSmall,
        fontWeight = FontWeight.Bold,
        modifier = Modifier
            .background(if (chosen) Color(0xFFFFE3A8) else Color.White.copy(alpha = 0.08f), RoundedCornerShape(50))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 6.dp),
    )
}

/** What the player carries, as a grid; below it, what the thing under the cursor is for. */
@Composable
private fun ItemGrid(inventory: Inventory, items: List<Int>, selection: BlockSelection, counts: List<Int>, creative: Boolean) {
    if (items.isEmpty()) {
        Text(
            stringResource(R.string.blocks_inventory_empty),
            color = Color.White.copy(alpha = 0.7f),
            style = MaterialTheme.typography.bodyMedium,
            textAlign = TextAlign.Center,
            modifier = Modifier.fillMaxWidth().padding(top = 24.dp),
        )
        return
    }
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Column(
            Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            items.chunked(Inventory.COLUMNS).forEachIndexed { row, things ->
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    things.forEachIndexed { column, index ->
                        val place = row * Inventory.COLUMNS + column
                        Column(
                            Modifier.width(66.dp)
                                .clickable {
                                    inventory.cursor.intValue = place
                                    selection.assign(index)
                                },
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            BlockTile(
                                index,
                                size = 46.dp,
                                highlighted = inventory.cursor.intValue == place,
                                count = if (creative) null else counts.getOrElse(index) { 0 },
                            )
                            Text(
                                Things.label(index),
                                color = Color.White,
                                style = MaterialTheme.typography.labelSmall,
                                textAlign = TextAlign.Center,
                                maxLines = 2,
                            )
                        }
                    }
                }
            }
        }
        items.getOrNull(inventory.cursor.intValue)?.let { index ->
            Text(
                stringResource(R.string.blocks_thing_about, Things.label(index), stringResource(kindText(Things.kind(index)))),
                color = Color(0xFFFFE3A8),
                style = MaterialTheme.typography.bodySmall,
                maxLines = 2,
            )
        }
    }
}

private fun kindText(kind: BuildBlock.Kind): Int = when (kind) {
    BuildBlock.Kind.BLOCK -> R.string.blocks_kind_block
    BuildBlock.Kind.MATERIAL -> R.string.blocks_kind_material
    BuildBlock.Kind.TOOL -> R.string.blocks_kind_tool
    BuildBlock.Kind.FOOD -> R.string.blocks_kind_food
    BuildBlock.Kind.CLOTHING -> R.string.blocks_kind_clothing
}

/**
 * The recipes in [order], under a heading for each place they are made (by
 * hand, or near a workstation, saying whether one is near); each shows what
 * it uses and makes, and, when it cannot be made, what is still missing. Tap
 * one (or press A or Enter on it) to make it once.
 */
@Composable
private fun RecipeList(inventory: Inventory, order: List<Int>, counts: List<Int>, stations: Int, onCraft: (Craftable) -> Unit) {
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        if (order.isEmpty()) {
            Text(
                stringResource(R.string.blocks_place_empty),
                color = Color.White.copy(alpha = 0.6f),
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 8.dp),
            )
        }
        order.forEachIndexed { at, i ->
            val recipe = Craftable.shown[i]
            if (at == 0) PlaceHeading(Inventory.place(recipe), stations)
            val possible = recipe.canMake(counts, stations)
            val pointed = inventory.cursor.intValue == at
            Row(
                Modifier
                    .fillMaxWidth()
                    .background(if (possible) Color.White.copy(alpha = 0.07f) else Color.Transparent, RoundedCornerShape(8.dp))
                    .border(if (pointed) 2.dp else 1.dp, if (pointed) Color.White else Color.White.copy(alpha = 0.14f), RoundedCornerShape(8.dp))
                    .clickable {
                        inventory.cursor.intValue = at
                        if (possible) onCraft(recipe)
                    }
                    .padding(horizontal = 8.dp, vertical = 5.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(5.dp),
            ) {
                recipe.inputs.forEach { (block, n) ->
                    BlockTile(block, size = 30.dp, highlighted = false, count = n, faded = !possible)
                }
                recipe.tool.takeIf { it >= 0 }?.let { tool ->
                    Text("+", color = Color.White.copy(alpha = 0.6f))
                    BlockTile(tool, size = 24.dp, highlighted = false, count = null, faded = !recipe.hasTool(counts))
                }
                Text(stringResource(R.string.blocks_recipe_arrow), color = Color.White)
                BlockTile(recipe.output, size = 36.dp, highlighted = false, count = recipe.count, faded = !possible)
                Column(Modifier.weight(1f).padding(start = 4.dp)) {
                    Text(
                        Things.label(recipe.output),
                        color = Color.White.copy(alpha = if (possible) 1f else 0.55f),
                        style = MaterialTheme.typography.labelLarge,
                        maxLines = 1,
                    )
                    if (!possible) {
                        val missing = missingFor(recipe, counts).map { (place, n) ->
                            val name = Things.label(place)
                            if (n > 0) "$n $name" else name
                        }
                        val text = when {
                            missing.isNotEmpty() -> stringResource(R.string.blocks_recipe_missing, missing.joinToString(", "))
                            recipe.machine -> stringResource(R.string.blocks_recipe_go_machine)
                            else -> stringResource(R.string.blocks_recipe_go_near, Things.label(recipe.station))
                        }
                        Text(text, color = Color(0xFFFF8A80), style = MaterialTheme.typography.labelSmall, maxLines = 2)
                    }
                }
            }
        }
    }
}

/**
 * The places recipes are made, as small tabs over the recipes: by hand, at a
 * campfire, a kiln, a stove. A dot marks a place with something that can be
 * made now.
 */
@Composable
private fun PlaceTabs(inventory: Inventory, counts: List<Int>, stations: Int, notes: Int, shown: List<Place>) {
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        shown.forEachIndexed { i, where ->
            val chosen = inventory.place.intValue == i
            val ready = Inventory.recipesAt(where, counts, stations, notes).any { Craftable.shown[it].canMake(counts, stations) }
            Row(
                Modifier
                    .background(if (chosen) Color.White.copy(alpha = 0.18f) else Color.White.copy(alpha = 0.05f), RoundedCornerShape(50))
                    .border(1.dp, if (chosen) Color.White.copy(alpha = 0.6f) else Color.Transparent, RoundedCornerShape(50))
                    .clickable { inventory.showPlace(i) }
                    .padding(horizontal = 10.dp, vertical = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(5.dp),
            ) {
                where.station?.let { ThingIcon(it, Modifier.size(16.dp)) }
                Text(
                    stringResource(placeName(where)),
                    color = Color.White,
                    style = MaterialTheme.typography.labelMedium,
                    fontWeight = if (chosen) FontWeight.Bold else FontWeight.Normal,
                )
                if (ready) Box(Modifier.size(6.dp).background(Color(0xFF9CCC65), RoundedCornerShape(50)))
            }
        }
    }
}

private fun placeName(where: Place): Int = when {
    where.machine -> R.string.blocks_place_lab
    where.station == BuildBlock.CAMPFIRE -> R.string.blocks_place_campfire
    where.station == BuildBlock.KILN -> R.string.blocks_place_kiln
    where.station == BuildBlock.STOVE -> R.string.blocks_place_stove
    where.station == BuildBlock.WORKBENCH -> R.string.blocks_place_workbench
    else -> R.string.blocks_place_hand
}

/** A heading for the recipes made in one place: by hand, or near a workstation (and whether one is near). */
@Composable
private fun PlaceHeading(where: Place, stations: Int) {
    Row(
        Modifier.padding(top = 6.dp, bottom = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        where.station?.let { ThingIcon(it, Modifier.size(18.dp)) }
        Text(
            stringResource(placeName(where)),
            color = Color.White,
            style = MaterialTheme.typography.labelLarge,
            fontWeight = FontWeight.Bold,
        )
        if (where.stationBit != 0) {
            val near = stations and where.stationBit != 0
            Text(
                stringResource(if (near) R.string.blocks_place_near else R.string.blocks_place_not_near),
                color = if (near) Color(0xFF9CCC65) else Color.White.copy(alpha = 0.5f),
                style = MaterialTheme.typography.labelSmall,
            )
        }
    }
}

/** The hotbar's places; tap one to choose it. */
@Composable
fun HotbarRow(selection: BlockSelection, counts: List<Int>, creative: Boolean) {
    val selected = selection.index.intValue
    Row(
        Modifier.background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(6.dp)).padding(3.dp),
        horizontalArrangement = Arrangement.spacedBy(3.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        selection.slots.forEachIndexed { slot, blockIndex ->
            BlockTile(
                blockIndex,
                size = if (slot == selected) 36.dp else 32.dp,
                highlighted = slot == selected,
                count = if (creative) null else counts.getOrElse(blockIndex) { 0 },
                modifier = Modifier.clickable { selection.select(slot) },
                emptyWhenNone = true,
            )
        }
    }
}

/** A block's or item's little drawing, with how many are carried (null: unlimited). */
@Composable
fun BlockTile(
    block: BuildBlock,
    size: Dp,
    highlighted: Boolean,
    count: Int?,
    modifier: Modifier = Modifier,
    faded: Boolean = false,
    emptyWhenNone: Boolean = false,
) = BlockTile(block.ordinal, size, highlighted, count, modifier, faded, emptyWhenNone)

/** The same for the thing at a palette place ([Things]): the game's own or a mod's. */
@Composable
fun BlockTile(
    place: Int,
    size: Dp,
    highlighted: Boolean,
    count: Int?,
    modifier: Modifier = Modifier,
    faded: Boolean = false,
    /** None carried: show an empty place, not a faded picture (the hotbar). */
    emptyWhenNone: Boolean = false,
) {
    val empty = count != null && count <= 0
    Box(
        modifier.size(size)
            .background(Color.Black.copy(alpha = 0.3f), RoundedCornerShape(6.dp))
            .border(if (highlighted) 2.dp else 1.dp, if (highlighted) Color.White else Color.White.copy(alpha = 0.15f), RoundedCornerShape(6.dp))
            .padding(size * 0.1f),
        contentAlignment = Alignment.BottomEnd,
    ) {
        if (!(empty && emptyWhenNone)) ThingIcon(place, Modifier.fillMaxSize(), faded = faded || empty)
        if (count != null && count > 0) {
            Text(
                count.toString(),
                color = Color.White,
                style = MaterialTheme.typography.labelSmall,
                fontWeight = FontWeight.Bold,
                modifier = Modifier.offset(x = 3.dp, y = 3.dp)
                    .background(Color.Black.copy(alpha = 0.6f), RoundedCornerShape(3.dp))
                    .padding(horizontal = 2.dp),
            )
        }
    }
}

/**
 * A chest open: the bag on one side, the chest on the other, each with how
 * many different things it holds against its limit. Tapping a thing moves
 * all of it across, as far as there is room.
 */
@Composable
fun ChestPanel(counts: List<Int>, chestCounts: List<Int>, bagKinds: Int, chestKinds: Int, onMove: (Int, Int) -> Unit, onClose: () -> Unit) {
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f)).coverGame(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.fillMaxHeight(0.94f).widthIn(max = 680.dp).fillMaxWidth(0.94f)
                .background(Color(0xF01C1B1F), RoundedCornerShape(12.dp))
                .border(1.dp, Color.White.copy(alpha = 0.12f), RoundedCornerShape(12.dp))
                .padding(horizontal = 14.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    stringResource(R.string.blocks_chest_hint),
                    color = Color.White.copy(alpha = 0.7f),
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.weight(1f),
                )
                OutlinedButton(onClick = onClose) { Text(stringResource(R.string.blocks_close), color = Color.White) }
            }
            Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                StoreColumn(
                    stringResource(R.string.blocks_bag_title), stringResource(R.string.blocks_bag_kinds, bagKinds, BlocksStats.BAG_KINDS),
                    counts, Modifier.weight(1f),
                ) { p -> onMove(p, counts.getOrElse(p) { 0 }) }
                StoreColumn(
                    stringResource(R.string.block_chest), stringResource(R.string.blocks_bag_kinds, chestKinds, BlocksStats.CHEST_KINDS),
                    chestCounts, Modifier.weight(1f),
                ) { p -> onMove(p, -chestCounts.getOrElse(p) { 0 }) }
            }
        }
    }
}

/** One side of the chest screen: its name, how full it is, and what it holds. */
@Composable
private fun StoreColumn(title: String, fill: String, counts: List<Int>, modifier: Modifier, onTap: (Int) -> Unit) {
    val things = Inventory.visibleItems(counts, creative = false)
    Column(modifier.fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(title, color = Color(0xFFFFE3A8), style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.Bold,
                modifier = Modifier.weight(1f))
            Text(fill, color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.labelMedium)
        }
        Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            things.chunked(4).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    row.forEach { p ->
                        Column(Modifier.width(64.dp).clickable { onTap(p) }, horizontalAlignment = Alignment.CenterHorizontally) {
                            BlockTile(p, size = 42.dp, highlighted = false, count = counts.getOrElse(p) { 0 })
                            Text(Things.label(p), color = Color.White, style = MaterialTheme.typography.labelSmall,
                                textAlign = TextAlign.Center, maxLines = 2)
                        }
                    }
                }
            }
        }
    }
}
