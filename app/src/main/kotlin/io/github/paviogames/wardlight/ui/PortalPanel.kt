package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.PortalView
import io.github.paviogames.wardlight.R
import kotlinx.coroutines.delay

/**
 * One of the player's portals, open (game/portals.c): its name, its colour,
 * who goes through, where it leads, and going through it. Each change is
 * asked of the game ([onAsk] with a [PortalView] ASK_* and a value; a new
 * name with [onName]), which keeps it and may refuse it.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun PortalPanel(view: PortalView, portal: PortalView.Portal, onAsk: (Int, Int) -> Unit, onName: (String) -> Unit) {
    var name by remember(portal.index) { mutableStateOf(portal.name) }
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.55f)).coverGame(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.widthIn(max = 620.dp).fillMaxWidth(0.94f)
                .background(Color(0xF01C1B1F), RoundedCornerShape(12.dp))
                .border(1.dp, Color.White.copy(alpha = 0.12f), RoundedCornerShape(12.dp))
                .padding(horizontal = 16.dp, vertical = 12.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Box(Modifier.size(18.dp).background(PortalView.COLOURS[portal.colour], RoundedCornerShape(4.dp)))
                Text(portal.name, color = Color.White, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                OutlinedButton(onClick = { onAsk(PortalView.ASK_CLOSE, 0) }, modifier = Modifier.heightIn(min = 48.dp)) {
                    Text(stringResource(R.string.blocks_close), color = Color.White)
                }
            }
            // Its name: written here, kept by the game.
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = name,
                    onValueChange = { if (it.toByteArray().size < 24) name = it },
                    label = { Text(stringResource(R.string.blocks_portal_name)) },
                    singleLine = true,
                    modifier = Modifier.weight(1f),
                )
                Button(
                    onClick = { onName(name.trim()) },
                    enabled = name.isNotBlank() && name.trim() != portal.name,
                    modifier = Modifier.heightIn(min = 48.dp),
                ) { Text(stringResource(R.string.blocks_portal_rename)) }
            }
            // Its colour.
            Label(R.string.blocks_portal_colour)
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                PortalView.COLOURS.forEachIndexed { c, colour ->
                    Box(
                        Modifier.size(48.dp)
                            .border(if (c == portal.colour) 3.dp else 1.dp, if (c == portal.colour) Color.White else Color.White.copy(alpha = 0.2f), RoundedCornerShape(6.dp))
                            .padding(6.dp)
                            .background(colour, RoundedCornerShape(4.dp))
                            .clickable { onAsk(PortalView.ASK_COLOUR, c) },
                    )
                }
            }
            // Who goes through.
            Label(R.string.blocks_portal_access)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf(
                    PortalView.ACCESS_OWNER to R.string.blocks_portal_access_owner,
                    PortalView.ACCESS_GROUP to R.string.blocks_portal_access_group,
                    PortalView.ACCESS_FRIENDS to R.string.blocks_portal_access_friends,
                    PortalView.ACCESS_ALL to R.string.blocks_portal_access_all,
                ).forEach { (access, text) -> Choice(stringResource(text), portal.access == access) { onAsk(PortalView.ASK_ACCESS, access) } }
            }
            // Where it leads: the Antessala, or straight to another of the player's portals.
            Label(R.string.blocks_portal_target)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (portal.antessalas <= 1) {
                    Choice(stringResource(R.string.blocks_portal_target_ante), portal.target.isEmpty()) { onAsk(PortalView.ASK_TARGET, 0) }
                } else {
                    // Which of the owner's Antessalas (PORTAL_ASK_ANTE_AT in game/portals.c).
                    for (n in 0 until portal.antessalas) {
                        Choice(stringResource(R.string.blocks_portal_target_ante_n, n + 1), portal.target.isEmpty() && portal.ante == n) {
                            onAsk(PortalView.ASK_TARGET, PortalView.ASK_ANTE_AT + n)
                        }
                    }
                }
                view.portals.filter { it.mine && it.index != portal.index }.forEach { other ->
                    Choice(other.name, portal.target == other.name) { onAsk(PortalView.ASK_TARGET, other.index + 1) }
                }
            }
            Row(Modifier.fillMaxWidth()) {
                Spacer(Modifier.weight(1f))
                Button(onClick = { onAsk(PortalView.ASK_GO, 0) }, modifier = Modifier.heightIn(min = 48.dp).width(160.dp)) {
                    Text(stringResource(R.string.blocks_portal_go), fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}

@Composable
private fun Label(text: Int) =
    Text(stringResource(text), color = Color.White.copy(alpha = 0.7f), style = MaterialTheme.typography.labelLarge)

@Composable
private fun Choice(text: String, chosen: Boolean, onClick: () -> Unit) {
    Box(
        Modifier.heightIn(min = 48.dp)
            .background(if (chosen) Color(0xFF4A6A8A) else Color.White.copy(alpha = 0.06f), RoundedCornerShape(8.dp))
            .border(1.dp, if (chosen) Color.White.copy(alpha = 0.7f) else Color.White.copy(alpha = 0.15f), RoundedCornerShape(8.dp))
            .clickable(enabled = !chosen, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, color = Color.White, style = MaterialTheme.typography.labelLarge, fontWeight = if (chosen) FontWeight.Bold else FontWeight.Normal)
    }
}

/**
 * What happened at a portal, for a few seconds: no portal by the name it
 * leads to, not let through, too many, not off the world; the pocket
 * key's: not here, not in the dense mist, stopped; and a beacon's: it grew,
 * it needs people or its offering, it is grown; and where one wakes after
 * lying down on a cot ([PortalView] SAID_* in [opens], counted, which
 * portal in [view], the beacon's number or where one wakes).
 */
@Composable
fun PortalNotice(opens: Int, view: PortalView) {
    var seen by remember { mutableIntStateOf(opens ushr 20) }
    var text by remember { mutableStateOf<String?>(null) }
    val noTarget = stringResource(R.string.blocks_portal_no_target)
    val notAllowed = stringResource(R.string.blocks_portal_not_allowed)
    val tooMany = stringResource(R.string.blocks_portal_too_many)
    val onlyWorld = stringResource(R.string.blocks_portal_only_world)
    val keyHere = stringResource(R.string.blocks_key_here)
    val keyMist = stringResource(R.string.blocks_key_mist)
    val keyBroken = stringResource(R.string.blocks_key_broken)
    val context = LocalContext.current
    LaunchedEffect(opens) {
        val count = opens ushr 20
        if (count == seen) return@LaunchedEffect
        seen = count
        val index = (opens and 0xFFFF) - 1
        val portal = view.at(index)
        // A beacon's notice carries a number; a Lamp-post's has SAID_LAMPPOST in it (game/wards.c).
        val lamp = index >= 0 && (index and PortalView.SAID_LAMPPOST) != 0
        val number = if (index < 0) 0 else index and (PortalView.SAID_LAMPPOST - 1)
        text = when ((opens shr 16) and 0xF) {
            PortalView.SAID_NO_TARGET -> portal?.let { noTarget.format(it.target) }
            PortalView.SAID_NOT_ALLOWED -> portal?.let { notAllowed.format(it.name) }
            PortalView.SAID_TOO_MANY -> tooMany
            PortalView.SAID_ONLY_WORLD -> onlyWorld
            PortalView.SAID_KEY_HERE -> keyHere
            PortalView.SAID_KEY_MIST -> keyMist
            PortalView.SAID_KEY_BROKEN -> keyBroken
            PortalView.SAID_BEACON_GREW ->
                context.getString(if (lamp) R.string.blocks_lamppost_grew else R.string.blocks_beacon_grew, number)
            PortalView.SAID_BEACON_PEOPLE ->
                context.getString(if (lamp) R.string.blocks_lamppost_people else R.string.blocks_beacon_people, number % 8, number / 8)
            PortalView.SAID_BEACON_OFFER -> BuildBlock.entries.getOrNull(number % 64)?.let {
                context.getString(
                    if (lamp) R.string.blocks_lamppost_offer else R.string.blocks_beacon_offer,
                    context.getString(it.label),
                    number / 64,
                )
            }
            PortalView.SAID_BEACON_TOP -> context.getString(if (lamp) R.string.blocks_lamppost_top else R.string.blocks_beacon_top)
            PortalView.SAID_HOME ->
                context.getString(if (index == PortalView.LIVES_LAB) R.string.blocks_home_lab else R.string.blocks_home_start)
            PortalView.SAID_ANTE_KEY ->
                if (index <= 0) context.getString(R.string.blocks_ante_key_all) else context.getString(R.string.blocks_ante_key_new, index)
            else -> null
        } ?: return@LaunchedEffect
        delay(5000)
        text = null
    }
    text?.let {
        Text(
            it,
            color = Color.White,
            style = MaterialTheme.typography.titleSmall,
            modifier = Modifier.background(Color(0xAA5A4A1E), RoundedCornerShape(4.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
        )
    }
}
