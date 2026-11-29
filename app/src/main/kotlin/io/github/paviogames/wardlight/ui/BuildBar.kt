package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.BlocksGroup
import io.github.paviogames.wardlight.BlocksSession
import io.github.paviogames.wardlight.BuildView
import io.github.paviogames.wardlight.NativeGame
import io.github.paviogames.wardlight.R
import kotlinx.coroutines.delay

/** The tools in the bar's order, each its name (game/drafts.c, DRAW_*). */
private val TOOLS = listOf(
    BuildView.TOOL_BLOCK to R.string.blocks_build_tool_block,
    BuildView.TOOL_LINE to R.string.blocks_build_tool_line,
    BuildView.TOOL_FLOOR to R.string.blocks_build_tool_floor,
    BuildView.TOOL_WALL to R.string.blocks_build_tool_wall,
    BuildView.TOOL_SELECT to R.string.blocks_build_tool_select,
    BuildView.TOOL_PASTE to R.string.blocks_build_tool_paste,
    BuildView.TOOL_TOP to R.string.blocks_build_tool_top,
    BuildView.TOOL_FOOT to R.string.blocks_build_tool_foot,
    BuildView.TOOL_BUILD to R.string.blocks_build_tool_build,
)

/** What a notice of the build mode says ([BuildView] SAID_*), or 0. */
private fun saidText(said: Int): Int = when (said) {
    BuildView.SAID_NO_BOARD -> R.string.blocks_build_said_no_board
    BuildView.SAID_NOT_BLOCK -> R.string.blocks_build_said_not_block
    BuildView.SAID_TOO_BIG -> R.string.blocks_build_said_too_big
    BuildView.SAID_COPIED -> R.string.blocks_build_said_copied
    BuildView.SAID_NO_COPY -> R.string.blocks_build_said_no_copy
    BuildView.SAID_SAVED -> R.string.blocks_build_said_saved
    BuildView.SAID_FULL -> R.string.blocks_build_said_full
    BuildView.SAID_TAKEN -> R.string.blocks_build_said_taken
    BuildView.SAID_DROPPED -> R.string.blocks_build_said_dropped
    BuildView.SAID_BUSY -> R.string.blocks_build_said_busy
    BuildView.SAID_NOTHING -> R.string.blocks_build_said_nothing
    BuildView.SAID_NO_PASTE -> R.string.blocks_build_said_no_paste
    BuildView.SAID_BUILT -> R.string.blocks_build_said_built
    BuildView.SAID_LACKS -> R.string.blocks_build_said_lacks
    BuildView.SAID_NO_SAW -> R.string.blocks_build_said_no_saw
    BuildView.SAID_NO_CHISEL -> R.string.blocks_build_said_no_chisel
    BuildView.SAID_IN_WAY -> R.string.blocks_build_said_in_way
    BuildView.SAID_OFFERED -> R.string.blocks_build_said_offered
    BuildView.SAID_GIVEN -> R.string.blocks_build_said_given
    BuildView.SAID_REFUSED -> R.string.blocks_build_said_refused
    BuildView.SAID_OFFER_BUSY -> R.string.blocks_build_said_offer_busy
    BuildView.SAID_OFFER_NONE -> R.string.blocks_build_said_offer_none
    BuildView.SAID_OFFER_FAR -> R.string.blocks_build_said_offer_far
    else -> 0
}

/** A button of the bar held while the finger is on it: [ask] (a [BuildView] ASK_*) goes to the game held, as keys do. */
@Composable
private fun AskButton(label: Int, ask: Int, session: BlocksSession, enabled: Boolean = true) {
    Box(
        Modifier
            .heightIn(min = 44.dp)
            .background(Color.White.copy(alpha = if (enabled) 0.22f else 0.08f), RoundedCornerShape(6.dp))
            .pointerInput(enabled) {
                awaitEachGesture {
                    awaitFirstDown().consume()
                    if (!enabled) return@awaitEachGesture
                    session.setBuildAsk(ask, true)
                    waitForUpOrCancellation()?.consume()
                    session.setBuildAsk(ask, false)
                }
            }
            .padding(horizontal = 12.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(stringResource(label), color = Color.White.copy(alpha = if (enabled) 1f else 0.45f), style = MaterialTheme.typography.labelLarge)
    }
}

/** A button of the bar that does [onClick] once. */
@Composable
private fun BarButton(label: Int, chosen: Boolean = false, onClick: () -> Unit) {
    Box(
        Modifier
            .heightIn(min = 44.dp)
            .background(if (chosen) Color(0xCC5A7FB0) else Color.White.copy(alpha = 0.22f), RoundedCornerShape(6.dp))
            .pointerInput(onClick) {
                awaitEachGesture {
                    awaitFirstDown().consume()
                    waitForUpOrCancellation()?.let {
                        it.consume()
                        onClick()
                    }
                }
            }
            .padding(horizontal = 12.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(stringResource(label), color = Color.White, fontWeight = if (chosen) FontWeight.Bold else null, style = MaterialTheme.typography.labelLarge)
    }
}

/**
 * The build mode's bar (the tools, stage 3): over the
 * game while the player is in the mode. Leave, undo and redo, the tools,
 * erasing (a tap takes away instead of putting), the box's copy, turning and
 * mirroring the copy, and the notebook. A tap on the world (TouchControls)
 * uses the tool where the finger is. [tool] and [erase] are the app's
 * choice, kept by the caller so that a tap knows them.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun BuildBar(
    view: BuildView,
    session: BlocksSession,
    tool: Int,
    onTool: (Int) -> Unit,
    erase: Boolean,
    onErase: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
) {
    var notebook by remember { mutableStateOf(false) }
    var notice by remember { mutableIntStateOf(0) }
    var seen by remember { mutableIntStateOf(view.saidCount) }
    LaunchedEffect(view.saidCount) {
        if (view.saidCount != seen) {
            seen = view.saidCount
            notice = saidText(view.said)
            delay(3500)
            notice = 0
        }
    }
    Box(modifier.fillMaxSize().padding(12.dp)) {
        // Across the top: leaving, the history, what is done with a box and a copy, the notebook.
        FlowRow(
            Modifier.align(Alignment.TopCenter).fillMaxWidth(0.82f),
            horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            AskButton(R.string.blocks_build_exit, BuildView.ASK_TOGGLE, session)
            AskButton(R.string.blocks_build_undo, BuildView.ASK_UNDO, session, enabled = view.undos > 0 && !view.busy)
            AskButton(R.string.blocks_build_redo, BuildView.ASK_REDO, session, enabled = view.redos > 0 && !view.busy)
            if (view.selected) AskButton(R.string.blocks_build_copy, BuildView.ASK_CONFIRM, session)
            if (view.selected || view.corner) AskButton(R.string.blocks_build_cancel, BuildView.ASK_CANCEL, session)
            if (view.hasCopy) {
                AskButton(R.string.blocks_build_turn, BuildView.ASK_TURN, session)
                AskButton(R.string.blocks_build_mirror_x, BuildView.ASK_MIRROR_X, session)
                AskButton(R.string.blocks_build_mirror_z, BuildView.ASK_MIRROR_Z, session)
            }
            BarButton(R.string.blocks_build_notebook) { notebook = true }
        }
        // Down the left: the tools, and erasing.
        Column(
            Modifier.align(Alignment.CenterStart).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            for ((id, name) in TOOLS) {
                if ((id == BuildView.TOOL_TOP || id == BuildView.TOOL_FOOT) && !view.selected) continue
                if (id == BuildView.TOOL_BUILD && !view.survival) continue // in creative what is drawn is built at once
                BarButton(name, chosen = tool == id) { onTool(id) }
            }
            BarButton(R.string.blocks_build_erase, chosen = erase) { onErase(!erase) }
        }
        // The box's handles: a block up or down at a time (a place or a break press with the handle's tool).
        if (view.selected && (tool == BuildView.TOOL_TOP || tool == BuildView.TOOL_FOOT)) {
            Column(Modifier.align(Alignment.CenterEnd), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                BarButton(R.string.blocks_build_up) { session.placeBlock() }
                BarButton(R.string.blocks_build_down) { session.breakBlock() }
            }
        }
        if (notice != 0) {
            Text(
                stringResource(notice),
                color = Color(0xFFDDE8FF),
                style = MaterialTheme.typography.labelLarge,
                modifier = Modifier.align(Alignment.Center).padding(top = 120.dp)
                    .background(Color.Black.copy(alpha = 0.55f), RoundedCornerShape(4.dp))
                    .padding(horizontal = 10.dp, vertical = 5.dp),
            )
        }
    }
    if (notebook) NotebookPanel(view, onTool, onClose = { notebook = false })
}

/**
 * A plan another player offers this one (Seat.plan_offer_* in the game): whose,
 * which and how big, to take into the notebook or refuse. The host lets it
 * wait a minute.
 */
@Composable
fun PlanOfferCard(offer: BuildView.Offer?) {
    if (offer == null) return
    fun say(text: String) = NativeGame.say(NativeGame.SAY_PLAN, text)
    Box(Modifier.fillMaxSize().padding(top = 56.dp), contentAlignment = Alignment.TopCenter) {
        Column(
            Modifier.widthIn(max = 420.dp).background(Color(0xF0202530), RoundedCornerShape(8.dp)).padding(12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Text(
                stringResource(R.string.blocks_plan_offer_app, offer.from, offer.name, offer.size.first, offer.size.second, offer.size.third),
                color = Color.White,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { say(BuildView.TAKE) }) { Text(stringResource(R.string.blocks_plan_offer_take)) }
                OutlinedButton(onClick = { say(BuildView.REFUSE) }) { Text(stringResource(R.string.blocks_plan_offer_refuse), color = Color.White) }
            }
        }
    }
}

/**
 * The notebook (game/plans.c, notebook_*; game/drafts.c): everything the
 * player can build, in two tabs (buildings, objects) and tags in a tree that
 * they make ("metal/pipe"), kept in their profile for any world. Each plan
 * may be pasted, named anew, moved to where the panel looks or thrown away;
 * the copy is kept where the panel looks. What it asks goes to the game as
 * words ([NativeGame.SAY_PLAN]); the notebook is the player's own game's.
 * A third tab, only shown here, holds the instructions: what residents
 * taught the player of their crafts, as the world tells it.
 */
@Composable
private fun NotebookPanel(view: BuildView, onTool: (Int) -> Unit, onClose: () -> Unit) {
    var taughtShown by remember { mutableStateOf(false) }
    fun look(tab: Int) {
        taughtShown = false
        NativeGame.say(NativeGame.SAY_PLAN, BuildView.folder(tab, ""))
    }
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f)).coverGame(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.widthIn(max = 560.dp).fillMaxWidth(0.92f)
                .background(Color(0xF0202530), RoundedCornerShape(8.dp)).padding(16.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Text(stringResource(R.string.blocks_build_notebook), color = Color.White, style = MaterialTheme.typography.titleMedium)
            Text(
                stringResource(if (view.profile) R.string.blocks_build_notebook_profile else R.string.blocks_build_notebook_world),
                color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.bodySmall,
            )
            // The tabs, then where in the tree of tags: back up, the folders below, a new one.
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for ((t, label) in listOf(BuildView.TAB_BUILDINGS to R.string.blocks_build_tab_buildings, BuildView.TAB_OBJECTS to R.string.blocks_build_tab_objects)) {
                    BarButton(label, chosen = !taughtShown && view.tab == t) { look(t) }
                }
                BarButton(R.string.blocks_build_tab_taught, chosen = taughtShown) { taughtShown = true }
            }
            if (taughtShown) TaughtList(view.taught)
            else NotebookPlans(view, onTool, onClose)
            OutlinedButton(onClick = onClose, modifier = Modifier.align(Alignment.End)) {
                Text(stringResource(R.string.blocks_close), color = Color.White)
            }
        }
    }
}

/** What residents taught the player (BuildView.taught): each craft, who taught it and the way it is done. */
@Composable
private fun TaughtList(taught: List<BuildView.Taught>) {
    val res = LocalContext.current.resources
    if (taught.isEmpty()) {
        Text(stringResource(R.string.blocks_build_taught_none), color = Color.White.copy(alpha = 0.75f))
        return
    }
    val names = remember(res) { res.getStringArray(R.array.surv_names).toList() }
    val lines = remember(res) { res.getStringArray(R.array.soc_talk_lines).toList() }
    for (t in taught) {
        val craft = when (t.craft) {
            BuildView.CRAFT_COOK -> R.string.blocks_build_taught_cook
            BuildView.CRAFT_GLASS -> R.string.blocks_build_taught_glass
            else -> R.string.blocks_build_taught_smith
        }
        val kind = when (t.craft) {
            BuildView.CRAFT_COOK -> "teach_cook"
            BuildView.CRAFT_GLASS -> "teach_glass"
            else -> "teach_smith"
        }
        val who = names.getOrNull(t.teacher - 1)
        Column(
            Modifier.fillMaxWidth().background(Color.White.copy(alpha = 0.06f), RoundedCornerShape(6.dp)).padding(10.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Text(stringResource(craft), color = Color.White, fontWeight = FontWeight.Bold)
            Text(
                when {
                    who == null -> stringResource(R.string.blocks_build_taught_by_someone)
                    t.village.isEmpty() -> stringResource(R.string.blocks_build_taught_by, who)
                    else -> stringResource(R.string.blocks_build_taught_by_at, who, t.village)
                },
                color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.bodySmall,
            )
            Text(BuildView.taughtText(lines, kind), color = Color.White)
        }
    }
}

/** The notebook's plans in the tab and tag it looks at, and what may be done with each. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun NotebookPlans(view: BuildView, onTool: (Int) -> Unit, onClose: () -> Unit) {
    val defaultName = stringResource(R.string.blocks_build_plan_name, view.plans.size + 1)
    var name by remember(view.plans.size) { mutableStateOf(defaultName) }
    var renaming by remember { mutableIntStateOf(-1) }
    var moving by remember { mutableIntStateOf(-1) }
    var newName by remember { mutableStateOf("") }
    var newTag by remember { mutableStateOf("") }
    var giving by remember { mutableIntStateOf(-1) }
    fun say(text: String) = NativeGame.say(NativeGame.SAY_PLAN, text.take(BuildView.SAID_MOST))
    fun look(tab: Int, tag: String) = say(BuildView.folder(tab, BuildView.cleanTag(tag)))
    val tab = view.tab
    val tag = view.tag
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (tag.isNotEmpty()) {
                    OutlinedButton(onClick = { look(tab, tag.substringBeforeLast('/', "")) }) {
                        Text(stringResource(R.string.blocks_build_notebook_up), color = Color.White)
                    }
                }
                Text(
                    (listOf(stringResource(R.string.blocks_build_notebook_top)) + tag.split('/').filter { it.isNotEmpty() }).joinToString(" › "),
                    color = Color(0xFFFFE3A8), modifier = Modifier.align(Alignment.CenterVertically),
                )
                for (below in view.tagsBelow(tab, tag)) {
                    OutlinedButton(onClick = { look(tab, below) }) { Text(below.substringAfterLast('/') + " ›", color = Color.White) }
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                OutlinedTextField(
                    newTag, { newTag = it.take(40) }, singleLine = true, modifier = Modifier.weight(1f),
                    label = { Text(stringResource(R.string.blocks_build_notebook_tag)) },
                )
                Button(onClick = {
                    val t = BuildView.cleanTag(newTag)
                    if (t.isNotEmpty()) look(tab, BuildView.cleanTag(if (tag.isEmpty()) t else "$tag/$t"))
                    newTag = ""
                }) { Text(stringResource(R.string.blocks_build_notebook_open_tag)) }
            }
            if (moving >= 0) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(stringResource(R.string.blocks_build_notebook_moving), color = Color.White, modifier = Modifier.weight(1f))
                    Button(onClick = { say(BuildView.move(moving, tab, tag)); moving = -1 }) {
                        Text(stringResource(R.string.blocks_build_notebook_move))
                    }
                }
            }
            if (view.hasCopy) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    OutlinedTextField(
                        name, { name = it.take(23) }, singleLine = true, modifier = Modifier.weight(1f),
                        label = { Text(stringResource(R.string.blocks_build_notebook_name)) },
                    )
                    Button(onClick = { say(BuildView.keep(name.ifBlank { defaultName })) }) {
                        Text(stringResource(R.string.blocks_build_notebook_save))
                    }
                }
            }
            val shown = view.plansIn(tab, tag)
            if (shown.isEmpty()) {
                Text(stringResource(R.string.blocks_build_notebook_empty), color = Color.White.copy(alpha = 0.75f))
            }
            for (plan in shown) {
                Column(
                    Modifier.fillMaxWidth().background(Color.White.copy(alpha = 0.06f), RoundedCornerShape(6.dp)).padding(10.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(plan.name, color = Color.White, fontWeight = FontWeight.Bold)
                    val where = plan.tag.split('/').filter { it.isNotEmpty() }.joinToString(" › ")
                    Text(
                        stringResource(R.string.blocks_build_notebook_size, plan.size.first, plan.size.second, plan.size.third) +
                            (if (where.isEmpty()) "" else "  ·  $where"),
                        color = Color.White.copy(alpha = 0.7f),
                        style = MaterialTheme.typography.bodySmall,
                    )
                    if (renaming == plan.index) {
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(newName, { newName = it.take(23) }, singleLine = true, modifier = Modifier.weight(1f))
                            Button(onClick = { say(BuildView.rename(plan.index, newName)); renaming = -1 }) {
                                Text(stringResource(R.string.blocks_build_notebook_rename))
                            }
                        }
                    }
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        Button(onClick = { say(BuildView.use(plan.index)); onTool(BuildView.TOOL_PASTE); onClose() }) {
                            Text(stringResource(R.string.blocks_build_notebook_use))
                        }
                        OutlinedButton(onClick = { renaming = plan.index; newName = plan.name }) {
                            Text(stringResource(R.string.blocks_build_notebook_rename), color = Color.White)
                        }
                        OutlinedButton(onClick = { moving = plan.index }) {
                            Text(stringResource(R.string.blocks_build_notebook_move), color = Color.White)
                        }
                        OutlinedButton(onClick = { say(BuildView.drop(plan.index)); if (moving == plan.index) moving = -1 }) {
                            Text(stringResource(R.string.blocks_build_notebook_delete), color = Color.White)
                        }
                        OutlinedButton(onClick = { giving = if (giving == plan.index) -1 else plan.index }) {
                            Text(stringResource(R.string.blocks_build_notebook_give), color = Color.White)
                        }
                    }
                    if (giving == plan.index) {
                        // To whom: the others playing (the group panel's list); they take it or not.
                        val others = remember(giving) {
                            BlocksGroup.members(if (NativeGame.isAvailable) runCatching { NativeGame.groupView() }.getOrNull() else null)
                                .filter { !it.isYou }
                        }
                        if (others.isEmpty()) {
                            Text(stringResource(R.string.blocks_build_notebook_give_none), color = Color.White.copy(alpha = 0.75f))
                        } else {
                            Text(stringResource(R.string.blocks_build_notebook_give_to), color = Color.White.copy(alpha = 0.75f))
                            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                for (other in others) {
                                    Button(onClick = { say(BuildView.give(plan.index, other.name)); giving = -1 }) { Text(other.name) }
                                }
                            }
                        }
                    }
                }
            }
    }
}
