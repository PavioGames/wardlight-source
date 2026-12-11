package io.github.paviogames.wardlight.ui

import android.graphics.Bitmap
import android.text.format.DateUtils
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import kotlinx.coroutines.launch
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.Tab
import androidx.compose.material3.PrimaryScrollableTabRow
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.key
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import androidx.core.content.edit
import androidx.lifecycle.compose.LifecycleResumeEffect
import io.github.paviogames.wardlight.BlocksConfig
import io.github.paviogames.wardlight.BlocksDiscovery
import io.github.paviogames.wardlight.BlocksMods
import io.github.paviogames.wardlight.BlocksNetwork
import io.github.paviogames.wardlight.BlocksProfile
import io.github.paviogames.wardlight.MenuLog
import io.github.paviogames.wardlight.BlocksThumbnail
import io.github.paviogames.wardlight.BlocksWorld
import io.github.paviogames.wardlight.BlocksWorlds
import io.github.paviogames.wardlight.DayMode
import io.github.paviogames.wardlight.R

/**
 * Wardlight's home: the saved worlds, a quick unsaved game and the
 * benchmark. [config] is read each time a game starts, so setting changes
 * apply to the next game.
 */
@Composable
fun BlocksHomeScreen(config: () -> BlocksConfig, modifier: Modifier = Modifier) {
    val context = LocalContext.current
    val store = remember { BlocksActivity.worlds(context) }
    var heavy by rememberSaveable { mutableStateOf(false) }
    // Kept between visits: testers set it once and play many games.
    val prefs = remember { menuPrefs(context) }
    var dayMode by remember { mutableStateOf(DayMode.fromName(prefs.getString(KEY_DAY_MODE, null))) }
    var gameScreens by remember { mutableStateOf(prefs.getBoolean(KEY_SCREENS, false)) }
    var modsOf by remember { mutableStateOf<BlocksWorld?>(null) }
    var texturesOf by remember { mutableStateOf<BlocksWorld?>(null) }
    var worlds by remember { mutableStateOf(store.list()) }
    var creating by rememberSaveable { mutableStateOf(false) }
    var deleting by remember { mutableStateOf<BlocksWorld?>(null) }
    var renaming by remember { mutableStateOf<BlocksWorld?>(null) }
    var testOptions by rememberSaveable { mutableStateOf(false) }
    var hosting by remember { mutableStateOf<BlocksWorld?>(null) }
    var joining by rememberSaveable { mutableStateOf(false) }
    val copyName = stringResource(R.string.blocks_copy_name)

    // Back from a game: the worlds' last-played times changed.
    LifecycleResumeEffect(Unit) {
        worlds = store.list()
        MenuLog.line(context, "menu shown: ${worlds.size} worlds; profile ${BlocksProfile(context).describe()}")
        onPauseOrDispose {}
    }

    LaunchedEffect(Unit) { MenuLog.start(context, config().versionLine) }
    var editingProfile by rememberSaveable { mutableStateOf(false) }
    Column(
        modifier.fillMaxSize().verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        TitleBanner()
        Column(Modifier.padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        // The world played last, one tap away; or the first world to make.
        val last = worlds.firstOrNull()
        if (last != null) {
            Button(
                onClick = { BlocksActivity.start(context, config(), heavy, last, dayMode, gameScreens) },
                modifier = Modifier.fillMaxWidth().height(54.dp),
            ) {
                Text(stringResource(R.string.blocks_continue, last.name), style = MaterialTheme.typography.titleMedium, maxLines = 1)
            }
        } else {
            Button(onClick = { creating = true }, modifier = Modifier.fillMaxWidth().height(54.dp)) {
                Text(stringResource(R.string.blocks_first_world), style = MaterialTheme.typography.titleMedium)
            }
        }

        // The menu in four tabs, so what comes later has a place: the worlds, playing together,
        // the player's profile (its settings will grow), and the rest (language, reports, tester options).
        var tab by rememberSaveable { mutableIntStateOf(0) }
        PrimaryScrollableTabRow(selectedTabIndex = tab, containerColor = MaterialTheme.colorScheme.background, edgePadding = 0.dp) {
            listOf(R.string.blocks_tab_worlds, R.string.blocks_tab_together, R.string.blocks_profile, R.string.blocks_tab_more).forEachIndexed { i, label ->
                Tab(selected = tab == i, onClick = { tab = i }, text = { Text(stringResource(label), maxLines = 1) })
            }
        }
        when (tab) {
        0 -> {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text(stringResource(R.string.blocks_worlds), style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onBackground, modifier = Modifier.weight(1f))
                if (worlds.isNotEmpty()) {
                    OutlinedButton(onClick = { creating = true }) { Text(stringResource(R.string.blocks_new_world)) }
                }
            }
            if (worlds.isEmpty()) {
                Text(stringResource(R.string.blocks_no_worlds), style = MaterialTheme.typography.bodySmall)
            }
            worlds.forEach { world ->
                WorldCard(
                    world,
                    onPlay = { BlocksActivity.start(context, config(), heavy, world, dayMode, gameScreens) },
                    onRename = { renaming = world },
                    onDuplicate = {
                        store.duplicate(world.id, copyName.format(world.name))
                        worlds = store.list()
                    },
                    onDelete = { deleting = world },
                    onMods = { modsOf = world },
                    onTextures = { texturesOf = world },
                    onHost = { hosting = world },
                )
            }
            TextButton(onClick = { BlocksActivity.start(context, config(), heavy, null, dayMode, gameScreens) }) {
                Text(stringResource(R.string.blocks_open))
            }
            Text(stringResource(R.string.blocks_quick_play_description), style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        1 -> {
            OutlinedButton(onClick = { joining = true }) { Text(stringResource(R.string.blocks_join)) }
            Text(stringResource(R.string.blocks_join_description), style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        2 -> {
            // Read again when the profile's window closes: it showed the name from before until the menu was redrawn.
            key(editingProfile) { ProfileLine(onEdit = { editingProfile = true }) }
            Text(stringResource(R.string.blocks_profile_hint), style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        else -> {
            // Everything on this phone as one file, to take to another or keep across a new install.
            BackupSection(store) { worlds = store.list() }
            // For testers: the heavy load, the game's own screens and the time of day.
            TextButton(onClick = { testOptions = !testOptions }) {
                Text(stringResource(if (testOptions) R.string.blocks_test_options_hide else R.string.blocks_test_options))
            }
            if (testOptions) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(stringResource(R.string.blocks_heavy), modifier = Modifier.weight(1f))
                    Switch(checked = heavy, onCheckedChange = { heavy = it })
                }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(stringResource(R.string.blocks_game_screens), modifier = Modifier.weight(1f))
                    Switch(
                        checked = gameScreens,
                        onCheckedChange = {
                            gameScreens = it
                            prefs.edit { putBoolean(KEY_SCREENS, it) }
                        },
                    )
                }
                Text(stringResource(R.string.blocks_day_mode), style = MaterialTheme.typography.labelLarge)
                Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    DayMode.entries.forEach { mode ->
                        FilterChip(
                            selected = dayMode == mode,
                            onClick = {
                                dayMode = mode
                                prefs.edit { putString(KEY_DAY_MODE, mode.name) }
                            },
                            label = { Text(stringResource(dayModeLabel(mode))) },
                        )
                    }
                }
                Text(stringResource(R.string.blocks_day_mode_hint), style = MaterialTheme.typography.bodySmall)
            }
            // The language of the app and of the game's own screens.
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                val chosen = remember { io.github.paviogames.wardlight.AppLanguage.chosen(context) }
                Text(stringResource(R.string.blocks_language), style = MaterialTheme.typography.labelLarge)
                Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    io.github.paviogames.wardlight.AppLanguage.choices.forEach { tag ->
                        FilterChip(
                            selected = chosen == tag,
                            onClick = {
                                if (tag != chosen) {
                                    io.github.paviogames.wardlight.AppLanguage.choose(context, tag)
                                    (context as? android.app.Activity)?.recreate()
                                }
                            },
                            label = {
                                Text(
                                    when (tag) {
                                        io.github.paviogames.wardlight.AppLanguage.PORTUGUESE -> "Português"
                                        io.github.paviogames.wardlight.AppLanguage.ENGLISH -> "English"
                                        else -> stringResource(R.string.blocks_language_system)
                                    },
                                )
                            },
                        )
                    }
                }
            }
            // The reports of the last games (and their test records), even of one that closed on its own.
            var showingReports by remember { mutableStateOf(false) }
            androidx.compose.material3.TextButton(onClick = { showingReports = true }) {
                Text(stringResource(R.string.blocks_reports))
            }
            if (showingReports) ReportsDialog(onDismiss = { showingReports = false })
            Text(stringResource(R.string.blocks_description), style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(top = 8.dp))

        }
        }
        Text(
            stringResource(R.string.blocks_version, versionName(context)),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(bottom = 16.dp),
        )
        }
    }

    if (editingProfile) ProfileDialog(onDismiss = {
        editingProfile = false
        MenuLog.line(context, "profile closed: ${BlocksProfile(context).describe()}")
    })
    modsOf?.let { world -> ModsDialog(world, onDismiss = { modsOf = null }) }
    texturesOf?.let { world -> TexturesDialog(world, onDismiss = { texturesOf = null }) }
    hosting?.let { world ->
        HostDialog(
            world,
            onStart = {
                hosting = null
                BlocksActivity.start(context, config(), heavy, world, dayMode, gameScreens, host = true)
            },
            onDismiss = { hosting = null },
        )
    }
    if (joining) {
        JoinDialog(
            remembered = prefs.getString(KEY_JOIN_ADDRESS, "").orEmpty(),
            onJoin = { address, password ->
                joining = false
                prefs.edit { putString(KEY_JOIN_ADDRESS, address) } // the address is remembered; the password never
                BlocksActivity.start(context, config(), false, null, dayMode, gameScreens, join = address, joinPassword = password)
            },
            onDismiss = { joining = false },
        )
    }

    val listed = remember { io.github.paviogames.wardlight.WorldOptions.fromGame() }
    if (creating && listed != null) {
        NewWorldFromList(
            listed,
            onCreate = { name, choices ->
                creating = false
                val world = store.createWith(name, choices)
                worlds = store.list()
                BlocksActivity.start(context, config(), heavy, world, dayMode, gameScreens)
            },
            onDismiss = { creating = false },
        )
    } else if (creating) {
        NewWorldDialog(
            onCreate = { name, chunks, creative, peaceful, cold, fireSpreads, furnacesBurn, society ->
                creating = false
                val world = store.create(name, chunks, creative, peaceful, cold = cold, fireSpreads = fireSpreads, society = society,
                    furnacesBurn = furnacesBurn)
                worlds = store.list()
                BlocksActivity.start(context, config(), heavy, world, dayMode, gameScreens)
            },
            onDismiss = { creating = false },
        )
    }
    renaming?.let { world ->
        RenameDialog(
            world.name,
            onRename = { name ->
                store.rename(world.id, name)
                worlds = store.list()
                renaming = null
            },
            onDismiss = { renaming = null },
        )
    }
    deleting?.let { world ->
        AlertDialog(
            onDismissRequest = { deleting = null },
            title = { Text(stringResource(R.string.blocks_delete_title, world.name)) },
            text = { Text(stringResource(R.string.blocks_delete_text)) },
            confirmButton = {
                TextButton(onClick = {
                    store.delete(world.id)
                    worlds = store.list()
                    deleting = null
                }) { Text(stringResource(R.string.blocks_delete)) }
            },
            dismissButton = { TextButton(onClick = { deleting = null }) { Text(stringResource(R.string.blocks_cancel)) } },
        )
    }
}

@Composable
private fun WorldCard(
    world: BlocksWorld,
    onPlay: () -> Unit,
    onRename: () -> Unit,
    onDuplicate: () -> Unit,
    onDelete: () -> Unit,
    onMods: () -> Unit,
    onTextures: () -> Unit,
    onHost: () -> Unit,
) {
    var menu by remember { mutableStateOf(false) }
    Card(Modifier.fillMaxWidth().clickable(onClick = onPlay)) {
        Row(
            Modifier.fillMaxWidth().padding(10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            WorldPicture(world)
            Column(Modifier.weight(1f)) {
                Text(world.name, style = MaterialTheme.typography.titleMedium, maxLines = 1)
                val completed = remember(world.id, world.lastPlayedMillis) { world.completedSeconds }
                if (completed != null) {
                    Text(
                        stringResource(R.string.blocks_world_completed, formatDuration(completed)),
                        style = MaterialTheme.typography.labelMedium,
                        color = MaterialTheme.colorScheme.primary,
                    )
                }
                Text(
                    stringResource(
                        when {
                            world.creative -> R.string.blocks_mode_creative
                            world.peaceful -> R.string.blocks_mode_peaceful
                            else -> R.string.blocks_mode_survival
                        },
                    ) + " · " + stringResource(sizeLabel(world.chunks)),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Text(
                    if (world.saveFile.exists()) {
                        stringResource(R.string.blocks_world_played, DateUtils.getRelativeTimeSpanString(world.lastPlayedMillis).toString())
                    } else {
                        stringResource(R.string.blocks_world_new)
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            Box {
                TextButton(onClick = { menu = true }) { Text("⋮", style = MaterialTheme.typography.titleLarge) }
                DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_play)) }, onClick = { menu = false; onPlay() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_host)) }, onClick = { menu = false; onHost() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_rename)) }, onClick = { menu = false; onRename() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_duplicate)) }, onClick = { menu = false; onDuplicate() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_mods)) }, onClick = { menu = false; onMods() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blocks_textures)) }, onClick = { menu = false; onTextures() })
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.blocks_delete), color = MaterialTheme.colorScheme.error) },
                        onClick = { menu = false; onDelete() },
                    )
                }
            }
        }
    }
}

/** The world's last picture, or a plain tile before it was first played. */
@Composable
private fun WorldPicture(world: BlocksWorld) {
    val modifier = Modifier.size(width = 112.dp, height = 63.dp).clip(RoundedCornerShape(6.dp))
    // Read again whenever the world was played since.
    val picture = remember(world.id, world.lastPlayedMillis) {
        runCatching { BlocksThumbnail.decode(world.thumbnailFile.readBytes()) }.getOrNull()
            ?.let { Bitmap.createBitmap(it.pixels, it.width, it.height, Bitmap.Config.ARGB_8888).asImageBitmap() }
    }
    if (picture != null) {
        Image(picture, contentDescription = null, modifier = modifier, contentScale = ContentScale.Crop)
    } else {
        Box(modifier.background(Brush.verticalGradient(listOf(Color(0xFF2B3A55), Color(0xFF6B8F5A)))))
    }
}

/** Before a world is opened to others: the invite code and the address they join by. */
@Composable
private fun HostDialog(world: BlocksWorld, onStart: () -> Unit, onDismiss: () -> Unit) {
    val addresses = remember { BlocksNetwork.localAddresses() }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_host_title, world.name)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(stringResource(R.string.blocks_host_text))
                if (addresses.isEmpty()) {
                    Text(stringResource(R.string.blocks_host_no_address), color = MaterialTheme.colorScheme.error)
                } else {
                    addresses.forEach { address ->
                        Column {
                            BlocksNetwork.inviteCode(address)?.let { Text(it, style = MaterialTheme.typography.titleLarge) }
                            Text(address, style = MaterialTheme.typography.bodyMedium)
                        }
                    }
                }
                Text(stringResource(R.string.blocks_host_hint), style = MaterialTheme.typography.bodySmall)
            }
        },
        confirmButton = { TextButton(onClick = onStart) { Text(stringResource(R.string.blocks_host_start)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}

/** The address of someone's game, to join it, and its password if it has one. */
@Composable
private fun JoinDialog(remembered: String, onJoin: (String, String) -> Unit, onDismiss: () -> Unit) {
    var address by rememberSaveable { mutableStateOf(remembered) }
    var password by remember { mutableStateOf("") } // not kept across the dialog's life, on purpose
    val clean = BlocksNetwork.cleanAddress(address)
    val context = LocalContext.current
    val found by remember { BlocksDiscovery.listen(context) }.collectAsState(initial = emptyList())
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_join)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                // The games on the same Wi-Fi, heard without typing: a tap fills the address.
                Text(stringResource(R.string.blocks_join_found), style = MaterialTheme.typography.titleSmall)
                if (found.isEmpty()) {
                    Text(stringResource(R.string.blocks_join_looking), style = MaterialTheme.typography.bodySmall)
                }
                found.forEach { g ->
                    val line = stringResource(R.string.blocks_join_game, g.world.ifEmpty { "?" }, g.host.ifEmpty { "?" }, g.players, g.limit)
                    val notes = listOfNotNull(
                        if (g.password) stringResource(R.string.blocks_join_game_password) else null,
                        if (!g.sameProtocol) stringResource(R.string.blocks_join_game_other_version) else null,
                    ).joinToString(" · ")
                    Column(
                        Modifier.fillMaxWidth().clickable(enabled = g.sameProtocol) { address = g.address }.padding(vertical = 4.dp),
                    ) {
                        Text(line, style = MaterialTheme.typography.bodyMedium, fontWeight = if (address == g.address) FontWeight.Bold else null)
                        if (notes.isNotEmpty()) Text(notes, style = MaterialTheme.typography.bodySmall)
                    }
                }
                OutlinedTextField(
                    value = address,
                    onValueChange = { address = it.take(80) },
                    label = { Text(stringResource(R.string.blocks_join_address)) },
                    singleLine = true,
                    isError = address.isNotBlank() && clean == null,
                )
                OutlinedTextField(
                    value = password,
                    onValueChange = { password = BlocksNetwork.cleanPassword(it) },
                    label = { Text(stringResource(R.string.blocks_join_password)) },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                )
                Text(stringResource(R.string.blocks_join_hint), style = MaterialTheme.typography.bodySmall)
            }
        },
        confirmButton = {
            TextButton(onClick = { clean?.let { onJoin(it, password) } }, enabled = clean != null) { Text(stringResource(R.string.blocks_join_start)) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}

@Composable
private fun RenameDialog(current: String, onRename: (String) -> Unit, onDismiss: () -> Unit) {
    var name by rememberSaveable { mutableStateOf(current) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_rename)) },
        text = {
            OutlinedTextField(
                value = name,
                onValueChange = { name = it.take(BlocksWorlds.MAX_NAME) },
                label = { Text(stringResource(R.string.blocks_world_name)) },
                singleLine = true,
            )
        },
        confirmButton = { TextButton(onClick = { onRename(name) }) { Text(stringResource(R.string.blocks_save)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}

@Composable
private fun NewWorldDialog(onCreate: (String, Int, Boolean, Boolean, String, Boolean, Boolean, String) -> Unit, onDismiss: () -> Unit) {
    val defaultName = stringResource(R.string.blocks_default_world_name)
    var name by rememberSaveable { mutableStateOf(defaultName) }
    var chunks by rememberSaveable { mutableIntStateOf(BlocksWorlds.SIZES[1]) }
    var creative by rememberSaveable { mutableStateOf(false) }
    var peaceful by rememberSaveable { mutableStateOf(false) }
    var cold by rememberSaveable { mutableStateOf(BlocksWorlds.COLD_TEMPERATURE) }
    var fireSpreads by rememberSaveable { mutableStateOf(false) }
    var furnacesBurn by rememberSaveable { mutableStateOf(true) } // on in a new world, as game/world_options.c's modes
    // The society (society.c): how it is asked for work, and its villages.
    var asking by rememberSaveable { mutableIntStateOf(0) }
    var villagePeople by rememberSaveable { mutableIntStateOf(12) }
    var electionDays by rememberSaveable { mutableIntStateOf(20) }
    var lots by rememberSaveable { mutableIntStateOf(8) }
    // Works far from every player (game/works.c, SOC_WORKS_FAR_*): the game's choice, wait for a player, or put even far.
    var worksFar by rememberSaveable { mutableIntStateOf(0) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_new_world)) },
        text = {
            // Scrolls: with the cold and the fire, the options are taller than a small screen.
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = name,
                    onValueChange = { name = it.take(BlocksWorlds.MAX_NAME) },
                    label = { Text(stringResource(R.string.blocks_world_name)) },
                    singleLine = true,
                )
                Text(stringResource(R.string.blocks_world_size), style = MaterialTheme.typography.labelLarge)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    BlocksWorlds.SIZES.forEach { size ->
                        FilterChip(
                            selected = chunks == size,
                            onClick = { chunks = size },
                            label = { Text(stringResource(sizeLabel(size))) },
                        )
                    }
                }
                Text(stringResource(R.string.blocks_world_size_hint), style = MaterialTheme.typography.bodySmall)
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(stringResource(R.string.blocks_creative), modifier = Modifier.weight(1f))
                    Switch(checked = creative, onCheckedChange = { creative = it })
                }
                Text(
                    stringResource(if (creative) R.string.blocks_creative_on else R.string.blocks_creative_off),
                    style = MaterialTheme.typography.bodySmall,
                )
                if (!creative) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(stringResource(R.string.blocks_peaceful), modifier = Modifier.weight(1f))
                        Switch(checked = peaceful, onCheckedChange = { peaceful = it })
                    }
                    Text(
                        stringResource(if (peaceful) R.string.blocks_peaceful_on else R.string.blocks_peaceful_off),
                        style = MaterialTheme.typography.bodySmall,
                    )
                    Text(stringResource(R.string.blocks_cold), style = MaterialTheme.typography.labelLarge)
                    // Wraps: three choices do not fit one line on a phone.
                    androidx.compose.foundation.layout.FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BlocksWorlds.COLDS.forEach { choice ->
                            FilterChip(
                                selected = cold == choice,
                                onClick = { cold = choice },
                                label = { Text(stringResource(coldLabel(choice))) },
                            )
                        }
                    }
                    Text(stringResource(coldHint(cold)), style = MaterialTheme.typography.bodySmall)
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(stringResource(R.string.blocks_fire_spreads), modifier = Modifier.weight(1f))
                        Switch(checked = fireSpreads, onCheckedChange = { fireSpreads = it })
                    }
                    Text(
                        stringResource(if (fireSpreads) R.string.blocks_fire_spreads_on else R.string.blocks_fire_spreads_off),
                        style = MaterialTheme.typography.bodySmall,
                    )
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(stringResource(R.string.blocks_furnaces_burn), modifier = Modifier.weight(1f))
                        Switch(checked = furnacesBurn, onCheckedChange = { furnacesBurn = it })
                    }
                    Text(
                        stringResource(if (furnacesBurn) R.string.blocks_furnaces_burn_on else R.string.blocks_furnaces_burn_off),
                        style = MaterialTheme.typography.bodySmall,
                    )
                    Text(stringResource(R.string.blocks_society), style = MaterialTheme.typography.labelLarge)
                    ChoiceRow(R.string.blocks_society_ask, listOf(0 to R.string.blocks_society_ask_suggest,
                        1 to R.string.blocks_society_ask_bargain, 2 to R.string.blocks_society_ask_command), asking) { asking = it }
                    ChoiceRow(R.string.blocks_society_villages, listOf(0 to R.string.blocks_society_villages_none,
                        8 to R.string.blocks_society_villages_small, 12 to R.string.blocks_society_villages_normal,
                        20 to R.string.blocks_society_villages_big), villagePeople) { villagePeople = it }
                    if (villagePeople > 0) {
                        ChoiceRow(R.string.blocks_society_election, listOf(10 to R.string.blocks_society_days_10,
                            20 to R.string.blocks_society_days_20, 40 to R.string.blocks_society_days_40), electionDays) { electionDays = it }
                        ChoiceRow(R.string.blocks_society_lots, listOf(4 to R.string.blocks_society_lots_4,
                            8 to R.string.blocks_society_lots_8, 16 to R.string.blocks_society_lots_16), lots) { lots = it }
                    }
                    ChoiceRow(R.string.blocks_society_works_far, listOf(0 to R.string.blocks_society_works_far_game,
                        1 to R.string.blocks_society_works_far_wait, 2 to R.string.blocks_society_works_far_put), worksFar) { worksFar = it }
                    Text(stringResource(R.string.blocks_society_hint), style = MaterialTheme.typography.bodySmall)
                }
            }
        },
        confirmButton = {
            TextButton(onClick = { onCreate(name, chunks, creative, peaceful && !creative, cold, fireSpreads && !creative,
                furnacesBurn && !creative,
                if (creative) "" else "ask=$asking people=$villagePeople election=$electionDays lots=$lots far=$worksFar") }) {
                Text(stringResource(R.string.blocks_create))
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}

/**
 * A new world from the game's own list of choices (game/world_options.c,
 * WorldOptions.kt): a name, a ready-made mode, and, under "More options",
 * every choice by its category, as the PC's screen shows them.
 */
@Composable
private fun NewWorldFromList(
    list: io.github.paviogames.wardlight.WorldOptions,
    onCreate: (String, Map<String, String>) -> Unit,
    onDismiss: () -> Unit,
) {
    val defaultName = stringResource(R.string.blocks_default_world_name)
    var name by rememberSaveable { mutableStateOf(defaultName) }
    var chosen by remember { mutableStateOf(list.mode(0)) }
    var more by rememberSaveable { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_new_world)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = name,
                    onValueChange = { name = it.take(BlocksWorlds.MAX_NAME) },
                    label = { Text(stringResource(R.string.blocks_world_name)) },
                    singleLine = true,
                )
                val which = list.whichMode(chosen)
                androidx.compose.foundation.layout.FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    list.modes.forEachIndexed { m, (modeName, _) ->
                        FilterChip(selected = which == m, onClick = { chosen = list.mode(m) }, label = { ListedText(modeName) })
                    }
                }
                val hint = if (which >= 0) list.modes[which].second else null
                if (hint != null) ListedText(hint, small = true) else Text(stringResource(R.string.blocks_preset_custom), style = MaterialTheme.typography.bodySmall)
                TextButton(onClick = { more = !more }) {
                    Text(stringResource(if (more) R.string.blocks_title_fewer else R.string.blocks_title_more))
                }
                if (more) {
                    val creative = list.creative(chosen)
                    list.categories.forEachIndexed { c, categoryName ->
                        val shown = list.options.withIndex().filter { (_, o) -> o.category == c && !(creative && o.survival) }
                        if (shown.isEmpty()) return@forEachIndexed
                        ListedText(categoryName, label = true)
                        shown.forEach { (i, o) ->
                            ListedText(o.name)
                            androidx.compose.foundation.layout.FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                o.labels.forEachIndexed { k, label ->
                                    FilterChip(
                                        selected = chosen[i] == k,
                                        onClick = { chosen = chosen.toMutableList().also { it[i] = k } },
                                        label = { ListedText(label) },
                                    )
                                }
                            }
                            (o.hints.getOrNull(chosen[i]) ?: o.hint)?.let { ListedText(it, small = true) }
                        }
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = { onCreate(name, list.properties(chosen)) }) { Text(stringResource(R.string.blocks_create)) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_cancel)) } },
    )
}

/** One of the app's strings by its name, as the game's list gives it; the name itself if there is none. */
@Composable
private fun ListedText(name: String, small: Boolean = false, label: Boolean = false) {
    val id = io.github.paviogames.wardlight.WorldOptions.stringId(name)
    val style = when {
        label -> MaterialTheme.typography.labelLarge
        small -> MaterialTheme.typography.bodySmall
        else -> MaterialTheme.typography.bodyMedium
    }
    Text(if (id != 0) stringResource(id) else name, style = style)
}

/** The words for a world's cold (BlocksWorlds.COLDS). */
private fun coldLabel(cold: String): Int = when (cold) {
    BlocksWorlds.COLD_TEMPERATURE -> R.string.blocks_cold_temperature
    BlocksWorlds.COLD_OFF -> R.string.blocks_cold_off
    else -> R.string.blocks_cold_simple
}

private fun coldHint(cold: String): Int = when (cold) {
    BlocksWorlds.COLD_TEMPERATURE -> R.string.blocks_cold_temperature_hint
    BlocksWorlds.COLD_OFF -> R.string.blocks_cold_off_hint
    else -> R.string.blocks_cold_simple_hint
}

private const val PREFS = io.github.paviogames.wardlight.BlocksSettings.PREFS
private const val MENU_PREFS = "wardlight_menu"
private const val KEY_MOVED = "moved_from_settings"

/**
 * The menu's own choices (the test options, the address joined last) in a file only the menu's
 * process writes. They were kept with the settings, which the game's process writes too: Android
 * keeps a copy of such a file in each process and writes the whole copy, so one process could put
 * back what the other had just changed (the profile's name was lost that way, update 24). Moved once.
 */
private fun menuPrefs(context: android.content.Context): android.content.SharedPreferences {
    val menu = context.getSharedPreferences(MENU_PREFS, android.content.Context.MODE_PRIVATE)
    if (!menu.getBoolean(KEY_MOVED, false)) {
        val old = context.getSharedPreferences(PREFS, android.content.Context.MODE_PRIVATE)
        menu.edit(commit = true) {
            old.getString(KEY_DAY_MODE, null)?.let { putString(KEY_DAY_MODE, it) }
            if (old.contains(KEY_SCREENS)) putBoolean(KEY_SCREENS, old.getBoolean(KEY_SCREENS, false))
            old.getString(KEY_JOIN_ADDRESS, null)?.let { putString(KEY_JOIN_ADDRESS, it) }
            putBoolean(KEY_MOVED, true)
        }
    }
    return menu
}
private const val KEY_DAY_MODE = "day_mode"
private const val KEY_SCREENS = "game_screens"
private const val KEY_JOIN_ADDRESS = "join_address"

private fun dayModeLabel(mode: DayMode): Int = when (mode) {
    DayMode.CYCLE -> R.string.blocks_day_cycle
    DayMode.FAST -> R.string.blocks_day_fast
    DayMode.ALWAYS_DAY -> R.string.blocks_day_always_day
    DayMode.ALWAYS_NIGHT -> R.string.blocks_day_always_night
}

private fun sizeLabel(chunks: Int): Int = when (chunks) {
    8 -> R.string.blocks_size_small
    16 -> R.string.blocks_size_medium
    else -> R.string.blocks_size_large
}

/** The profile in one line: the name and the voice, with a button to change them. */
@Composable
private fun ProfileLine(onEdit: () -> Unit) {
    val context = LocalContext.current
    val profile = remember { BlocksProfile(context) }
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).background(MaterialTheme.colorScheme.surfaceVariant)
            .clickable(onClick = onEdit).padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(stringResource(R.string.blocks_profile), style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(
                profile.name.ifBlank { stringResource(R.string.blocks_profile_no_name) } + " · " +
                    stringResource(if (profile.voice == BlocksProfile.Voice.MALE) R.string.blocks_voice_male else R.string.blocks_voice_female),
                style = MaterialTheme.typography.bodyMedium,
            )
        }
        Text(stringResource(R.string.blocks_profile_edit), color = MaterialTheme.colorScheme.primary,
            style = MaterialTheme.typography.labelLarge)
    }
}

/** The player's name and the protagonist's voice, kept for every world. */
@Composable
private fun ProfileDialog(onDismiss: () -> Unit) {
    val context = LocalContext.current
    val profile = remember { BlocksProfile(context) }
    var name by rememberSaveable { mutableStateOf(profile.name) }
    var voice by remember { mutableStateOf(profile.voice) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_profile)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = name,
                    onValueChange = {
                        name = BlocksProfile.clean(it).let { kept -> if (it.endsWith(' ') && kept.isNotEmpty()) "$kept " else kept }
                        profile.name = name
                    },
                    label = { Text(stringResource(R.string.blocks_profile_name)) },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                Text(stringResource(R.string.blocks_voice), style = MaterialTheme.typography.labelLarge)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    BlocksProfile.Voice.entries.forEach { option ->
                        FilterChip(
                            selected = voice == option,
                            onClick = {
                                voice = option
                                profile.voice = option
                            },
                            label = {
                                Text(stringResource(if (option == BlocksProfile.Voice.MALE) R.string.blocks_voice_male else R.string.blocks_voice_female))
                            },
                        )
                    }
                }
                Text(stringResource(R.string.blocks_profile_hint), style = MaterialTheme.typography.bodySmall)
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_close)) } },
    )
}

/** The app's version, as the APK says it. */
private fun versionName(context: android.content.Context): String =
    runCatching { context.packageManager.getPackageInfo(context.packageName, 0).versionName }.getOrNull() ?: "?"

/** A world's mods: add one from a .zip file, or remove one. */
@Composable
private fun ModsDialog(world: BlocksWorld, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val mods = remember(world.id) { BlocksMods(world) }
    var names by remember { mutableStateOf(mods.list()) }
    var message by remember { mutableStateOf<String?>(null) }
    val added = stringResource(R.string.blocks_mods_added)
    val failed = stringResource(R.string.blocks_mods_failed)
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        val fileName = uri.lastPathSegment?.substringAfterLast('/') ?: "mod"
        message = runCatching {
            val stream = context.contentResolver.openInputStream(uri) ?: error("no file")
            stream.use { mods.add(it, fileName) }
        }.fold({ added.format(it) }, { failed.format(it.message ?: it.javaClass.simpleName) })
        names = mods.list()
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_mods_title, world.name)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (names.isEmpty()) Text(stringResource(R.string.blocks_mods_empty), style = MaterialTheme.typography.bodySmall)
                names.forEach { name ->
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text(name, modifier = Modifier.weight(1f))
                        TextButton(onClick = {
                            mods.remove(name)
                            names = mods.list()
                        }) { Text(stringResource(R.string.blocks_mods_remove)) }
                    }
                }
                message?.let { Text(it, style = MaterialTheme.typography.bodySmall) }
                Text(stringResource(R.string.blocks_mods_hint), style = MaterialTheme.typography.bodySmall)
            }
        },
        confirmButton = { TextButton(onClick = { pick.launch("*/*") }) { Text(stringResource(R.string.blocks_mods_add)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_close)) } },
    )
}

/** A world's texture packs (game/texpacks.c): add one from a .zip file, or remove one. */
@Composable
private fun TexturesDialog(world: BlocksWorld, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val packs = remember(world.id) { BlocksMods(world, BlocksMods.TEXTURES_SUFFIX) }
    var names by remember { mutableStateOf(packs.list()) }
    var message by remember { mutableStateOf<String?>(null) }
    val added = stringResource(R.string.blocks_textures_added)
    val failed = stringResource(R.string.blocks_textures_failed)
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        val fileName = uri.lastPathSegment?.substringAfterLast('/') ?: "textures"
        message = runCatching {
            val stream = context.contentResolver.openInputStream(uri) ?: error("no file")
            stream.use { packs.packName(packs.add(it, fileName)) }
        }.fold({ added.format(it) }, { failed.format(it.message ?: it.javaClass.simpleName) })
        names = packs.list()
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_textures_title, world.name)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (names.isEmpty()) Text(stringResource(R.string.blocks_textures_empty), style = MaterialTheme.typography.bodySmall)
                names.forEach { name ->
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text(packs.packName(name), modifier = Modifier.weight(1f))
                        TextButton(onClick = {
                            packs.remove(name)
                            names = packs.list()
                        }) { Text(stringResource(R.string.blocks_mods_remove)) }
                    }
                }
                message?.let { Text(it, style = MaterialTheme.typography.bodySmall) }
                Text(stringResource(R.string.blocks_textures_hint), style = MaterialTheme.typography.bodySmall)
            }
        },
        confirmButton = { TextButton(onClick = { pick.launch("*/*") }) { Text(stringResource(R.string.blocks_mods_add)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_close)) } },
    )
}

/** The reports kept on the phone (the last games, newest first), each one to share. */
@Composable
private fun ReportsDialog(onDismiss: () -> Unit) {
    val context = LocalContext.current
    val reports = remember { io.github.paviogames.wardlight.reportList(context) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.blocks_reports)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            // The menu's own report: what happened before entering a world (MenuLog).
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(stringResource(R.string.blocks_report_menu), modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                androidx.compose.material3.TextButton(onClick = {
                    runCatching {
                        val line = "App: Wardlight ${versionName(context)} (commit ${io.github.paviogames.wardlight.BuildConfig.GIT_COMMIT})"
                        io.github.paviogames.wardlight.shareReport(context, MenuLog.report(context, line))
                    }.onFailure { MenuLog.line(context, "menu report failed: $it") }
                }) { Text(stringResource(R.string.blocks_share)) }
            }
            if (reports.isEmpty()) {
                Text(stringResource(R.string.blocks_reports_none))
            } else {
                Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    reports.forEach { r ->
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            val when_ = r.started.let { "${it.substring(6, 8)}/${it.substring(4, 6)} ${it.substring(9, 11)}:${it.substring(11, 13)}" }
                            val how = stringResource(
                                when (r.role) {
                                    1 -> R.string.blocks_report_hosted
                                    2 -> R.string.blocks_report_joined
                                    else -> R.string.blocks_report_alone
                                },
                            )
                            val long = r.seconds?.let { stringResource(R.string.blocks_report_minutes, ((it + 30) / 60).toInt()) }
                                ?: stringResource(R.string.blocks_report_cut)
                            Text("$when_ · $how · $long", modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                            androidx.compose.material3.TextButton(onClick = { runCatching { io.github.paviogames.wardlight.shareReport(context, r.file) } }) {
                                Text(stringResource(R.string.blocks_share))
                            }
                        }
                    }
                }
            }
            }
        },
        confirmButton = { androidx.compose.material3.TextButton(onClick = onDismiss) { Text(stringResource(R.string.blocks_close)) } },
    )
}

/** A labelled row of choices that wraps on a narrow screen (the new world's society). */
@Composable
private fun ChoiceRow(label: Int, choices: List<Pair<Int, Int>>, chosen: Int, onChoose: (Int) -> Unit) {
    Text(stringResource(label), style = MaterialTheme.typography.bodyMedium)
    androidx.compose.foundation.layout.FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        choices.forEach { (value, text) ->
            FilterChip(selected = chosen == value, onClick = { onChoose(value) }, label = { Text(stringResource(text)) })
        }
    }
}

/**
 * Taking everything elsewhere (BlocksBackup): the worlds and the profile as
 * one file, and bringing such a file in. The profile comes in only when asked:
 * it takes the place of this phone's.
 */
@Composable
private fun BackupSection(store: BlocksWorlds, onWorlds: () -> Unit) {
    val context = LocalContext.current
    val scope = androidx.compose.runtime.rememberCoroutineScope()
    var message by remember { mutableStateOf<String?>(null) }
    var busy by remember { mutableStateOf(false) }
    var broughtProfile by remember { mutableStateOf<io.github.paviogames.wardlight.BlocksBackup.Profile?>(null) }
    val exported = stringResource(R.string.blocks_backup_exported)
    val imported = stringResource(R.string.blocks_backup_imported)
    val failed = stringResource(R.string.blocks_backup_failed)
    val notebook = java.io.File(context.filesDir, "notebook.wnb")
    val worldsDir = java.io.File(context.filesDir, "blocks-worlds")
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        busy = true
        scope.launch {
            message = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                runCatching {
                    val profile = BlocksProfile(context)
                    val p = io.github.paviogames.wardlight.BlocksBackup.Profile(profile.name, profile.voice.code, profile.id,
                        notebook.takeIf { it.isFile }?.readBytes(), io.github.paviogames.wardlight.VoicePlayerWords.text(context))
                    context.contentResolver.openOutputStream(uri)?.use { io.github.paviogames.wardlight.BlocksBackup.write(it, worldsDir, p) }
                        ?: error("no file")
                }.fold({ exported.format(it) }, { failed })
            }
            busy = false
        }
    }
    val open = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        busy = true
        scope.launch {
            val read = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                runCatching {
                    worldsDir.mkdirs()
                    context.contentResolver.openInputStream(uri)?.use {
                        io.github.paviogames.wardlight.BlocksBackup.read(it, worldsDir) { store.freshId() }
                    } ?: error("no file")
                }.getOrNull()
            }
            message = if (read == null) failed else imported.format(read.worlds)
            broughtProfile = read?.profile
            busy = false
            onWorlds()
        }
    }
    Text(stringResource(R.string.blocks_backup_title), style = MaterialTheme.typography.titleSmall)
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        OutlinedButton(enabled = !busy, onClick = { save.launch("wardlight-${java.text.SimpleDateFormat("yyyy-MM-dd", java.util.Locale.ROOT).format(java.util.Date())}.zip") }) {
            Text(stringResource(R.string.blocks_backup_export))
        }
        OutlinedButton(enabled = !busy, onClick = { open.launch(arrayOf("application/zip", "application/octet-stream", "*/*")) }) {
            Text(stringResource(R.string.blocks_backup_import))
        }
    }
    message?.let { Text(it, style = MaterialTheme.typography.bodySmall) }
    Text(stringResource(R.string.blocks_backup_hint), style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant)
    broughtProfile?.let { p ->
        AlertDialog(
            onDismissRequest = { broughtProfile = null },
            title = { Text(stringResource(R.string.blocks_backup_profile_ask)) },
            text = { Text(stringResource(R.string.blocks_backup_profile_text)) },
            confirmButton = {
                TextButton(onClick = {
                    BlocksProfile(context).restore(p.name, p.voice, p.id)
                    p.notebook?.let { bytes -> runCatching { notebook.writeBytes(bytes) } }
                    if (p.words.isNotEmpty()) io.github.paviogames.wardlight.VoicePlayerWords.restore(context, p.words)
                    broughtProfile = null
                }) { Text(stringResource(R.string.blocks_backup_profile_yes)) }
            },
            dismissButton = { TextButton(onClick = { broughtProfile = null }) { Text(stringResource(R.string.blocks_backup_profile_no)) } },
        )
    }
}

