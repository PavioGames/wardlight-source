package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import io.github.paviogames.wardlight.BlocksSettings
import io.github.paviogames.wardlight.R
import io.github.paviogames.wardlight.StoryNotes
import io.github.paviogames.wardlight.VoiceMessages

/**
 * The pause menu: whether it is open and which page shows. [onOpenChanged]
 * holds the world still and frees the pointer while it is open.
 *
 * While it is open the game screen leaves keys to Android, so the menu works
 * like any other screen: the d-pad or arrow keys move between buttons, a
 * controller's A (or Enter) presses one and B (or Esc, or Back) goes back.
 */
class PauseMenu(private val onOpenChanged: (Boolean) -> Unit = {}) {
    enum class Page { MAIN, SETTINGS, NOTES, NOTE }

    val open = mutableStateOf(false)
    val page = mutableStateOf(Page.MAIN)

    /** The settings tab last shown: game, picture or sound. */
    val settingsTab = mutableIntStateOf(0)

    /** The note shown on [Page.NOTE], and whether it was opened from the list. */
    val note = mutableIntStateOf(0)
    private var noteFromList = false

    /** Shows a note just picked up in the world; the world stands still while it is read. */
    fun showNote(id: Int) {
        note.intValue = id
        noteFromList = false
        page.value = Page.NOTE
        if (!open.value) {
            open.value = true
            onOpenChanged(true)
        }
    }

    fun openFromList(id: Int) {
        note.intValue = id
        noteFromList = true
        page.value = Page.NOTE
    }

    fun show() {
        if (open.value) return
        page.value = Page.MAIN
        open.value = true
        onOpenChanged(true)
    }

    fun resume() {
        if (!open.value) return
        open.value = false
        onOpenChanged(false)
    }

    /** Back: from a page to the menu (a note to its list, or to the game), from the menu to the game. */
    fun back() = when (page.value) {
        Page.SETTINGS, Page.NOTES -> page.value = Page.MAIN
        Page.NOTE -> if (noteFromList) page.value = Page.NOTES else resume()
        Page.MAIN -> resume()
    }
}

@Composable
fun PausePanel(
    menu: PauseMenu,
    settings: BlocksSettings.Values,
    onSettings: (BlocksSettings.Values) -> Unit,
    onSaveAndExit: () -> Unit,
    notesFound: Int = 0,
    voices: VoiceMessages? = null,
    onResetTips: () -> Unit = {},
    texturePacks: List<Pair<String, String>> = emptyList(),
    texturePack: String = "",
    onTexturePack: (String) -> Unit = {},
) {
    // Covers the game: touches here never reach the touch controls.
    Box(
        Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.6f)).coverGame(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            Modifier.background(Color(0xEE1E1E1E), RoundedCornerShape(10.dp)).padding(20.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            when (menu.page.value) {
                PauseMenu.Page.MAIN -> MainPage(menu, onSaveAndExit, StoryNotes.found(notesFound).size)
                PauseMenu.Page.SETTINGS -> SettingsPage(menu, settings, onSettings, onResetTips, texturePacks, texturePack, onTexturePack)
                PauseMenu.Page.NOTES -> NotesPage(menu, notesFound)
                PauseMenu.Page.NOTE -> NotePage(menu, voices)
            }
        }
    }
}

@Composable
private fun MainPage(menu: PauseMenu, onSaveAndExit: () -> Unit, notes: Int) {
    val first = remember { FocusRequester() }
    Text(stringResource(R.string.blocks_paused), color = Color.White, style = MaterialTheme.typography.titleLarge)
    Button(onClick = { menu.resume() }, modifier = Modifier.width(240.dp).focusRequester(first)) {
        Text(stringResource(R.string.blocks_resume))
    }
    OutlinedButton(onClick = { menu.page.value = PauseMenu.Page.SETTINGS }, modifier = Modifier.width(240.dp)) {
        Text(stringResource(R.string.blocks_settings), color = Color.White)
    }
    if (notes > 0) {
        OutlinedButton(onClick = { menu.page.value = PauseMenu.Page.NOTES }, modifier = Modifier.width(240.dp)) {
            Text(stringResource(R.string.blocks_notes, notes, StoryNotes.ALL.size), color = Color.White)
        }
    }
    OutlinedButton(onClick = onSaveAndExit, modifier = Modifier.width(240.dp)) {
        Text(stringResource(R.string.blocks_save_and_exit), color = Color.White)
    }
    // Ready for a controller or keyboard straight away.
    LaunchedEffect(Unit) { runCatching { first.requestFocus() } }
}

@Composable
private fun SettingsPage(
    menu: PauseMenu,
    settings: BlocksSettings.Values,
    onSettings: (BlocksSettings.Values) -> Unit,
    onResetTips: () -> Unit,
    texturePacks: List<Pair<String, String>>,
    texturePack: String,
    onTexturePack: (String) -> Unit,
) {
    val first = remember { FocusRequester() }
    var tab by menu.settingsTab
    var tipsReset by remember { mutableStateOf(false) }
    Row(Modifier.width(480.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(
            stringResource(R.string.blocks_settings),
            color = Color.White,
            style = MaterialTheme.typography.titleLarge,
            modifier = Modifier.weight(1f),
        )
        OutlinedButton(onClick = { menu.back() }, modifier = Modifier.focusRequester(first)) {
            Text(stringResource(R.string.blocks_back), color = Color.White)
        }
    }
    // The tabs: what changes play, what changes the picture, and the sound.
    Row(
        Modifier.width(480.dp).background(Color(0xFF2A2A2A), RoundedCornerShape(8.dp)).padding(4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        listOf(R.string.blocks_settings_game, R.string.blocks_settings_picture, R.string.blocks_settings_sound).forEachIndexed { i, label ->
            val selected = tab == i
            Box(
                Modifier.weight(1f).background(if (selected) Color(0xFF4A6A8A) else Color.Transparent, RoundedCornerShape(6.dp))
                    .clickable { tab = i }.padding(vertical = 7.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(stringResource(label), color = if (selected) Color.White else Color(0xFFB8C0C8), style = MaterialTheme.typography.labelLarge)
            }
        }
    }
    Column(
        Modifier.width(480.dp).heightIn(max = 220.dp).verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        when (tab) {
            0 -> {
                BoolRow(R.string.blocks_setting_drops, R.string.blocks_setting_drops_bag, R.string.blocks_setting_drops_ground, settings.dropOnBreak) {
                    onSettings(settings.copy(dropOnBreak = it))
                }
                BoolRow(R.string.blocks_setting_craft, R.string.blocks_setting_craft_chests, R.string.blocks_setting_craft_bag, settings.craftBagFirst) {
                    onSettings(settings.copy(craftBagFirst = it))
                }
                ChoiceRow(R.string.blocks_setting_sensitivity, BlocksSettings.SENSITIVITIES, settings.sensitivityPercent, { "$it%" }) {
                    onSettings(settings.copy(sensitivityPercent = it))
                }
                BoolRow(R.string.blocks_setting_auto_jump, R.string.blocks_off, R.string.blocks_on, settings.autoJump) {
                    onSettings(settings.copy(autoJump = it))
                }
                BoolRow(R.string.blocks_setting_invert, R.string.blocks_off, R.string.blocks_on, settings.invertLook) {
                    onSettings(settings.copy(invertLook = it))
                }
                BoolRow(R.string.blocks_setting_tips, R.string.blocks_off, R.string.blocks_on, settings.tips) {
                    onSettings(settings.copy(tips = it))
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    OutlinedButton(onClick = { onResetTips(); tipsReset = true }, modifier = Modifier.padding(start = 160.dp)) {
                        Text(stringResource(R.string.blocks_setting_tips_again), color = Color.White)
                    }
                }
                if (tipsReset) Text(stringResource(R.string.blocks_setting_tips_reset), color = Color(0xFFFFE3A8), modifier = Modifier.padding(start = 160.dp))
            }
            1 -> {
                ChoiceRow(R.string.blocks_setting_brightness, BlocksSettings.BRIGHTNESSES, settings.brightnessPercent, { "$it%" }) {
                    onSettings(settings.copy(brightnessPercent = it))
                }
                ChoiceRow(R.string.blocks_setting_view, BlocksSettings.VIEW_DISTANCES, settings.viewDistance, { viewLabel(it) }) {
                    onSettings(settings.copy(viewDistance = it))
                }
                ChoiceRow(R.string.blocks_setting_resolution, BlocksSettings.SCALES, settings.scalePercent, { "$it%" }) {
                    onSettings(settings.copy(scalePercent = it))
                }
                ChoiceRow(R.string.blocks_setting_fps, BlocksSettings.FPS_LIMITS, settings.fpsLimit, { fpsLabel(it) }) {
                    onSettings(settings.copy(fpsLimit = it))
                }
                BoolRow(R.string.blocks_setting_stats, R.string.blocks_off, R.string.blocks_on, settings.showStats) {
                    onSettings(settings.copy(showStats = it))
                }
                ChoiceRow(R.string.blocks_setting_fov, BlocksSettings.FOVS, settings.fov, { "$it°" }) {
                    onSettings(settings.copy(fov = it))
                }
                val hudNames = stringArrayResource(R.array.blocks_hud_sizes)
                ChoiceRow(R.string.blocks_setting_hud, BlocksSettings.HUD_SIZES, settings.hudSize, { hudNames[it] }) {
                    onSettings(settings.copy(hudSize = it))
                }
                BoolRow(R.string.blocks_setting_land_edges, R.string.blocks_off, R.string.blocks_on, settings.landEdges) {
                    onSettings(settings.copy(landEdges = it))
                }
                val qualities = remember { BlocksSettings.graphicsChoices() }
                val qualityNames = stringArrayResource(R.array.blocks_graphics_levels)
                ChoiceRow(R.string.blocks_setting_graphics, qualities, settings.graphicsQuality, { qualityNames[it] }) {
                    onSettings(settings.copy(graphicsQuality = it))
                }
                // "Avançado": the look made one's own, each saying what it costs; the mist only ever thicker than the world's.
                Text(stringResource(R.string.blocks_setting_advanced), color = Color(0xFFB0B8C8), style = MaterialTheme.typography.titleSmall)
                val costs = listOf(R.string.blocks_cost_light, R.string.blocks_cost_medium, R.string.blocks_cost_heavy)
                val fine = qualityNames[BlocksSettings.GRAPHICS_FINE]
                val mistNames = stringArrayResource(R.array.blocks_mist_more_levels)
                ChoiceRow(R.string.blocks_setting_mist_more, (0 until BlocksSettings.MIST_MORE_LEVELS).toList(), settings.mistMore, { mistNames[it] },
                    note = stringResource(costs[BlocksSettings.COST_MIST_MORE])) {
                    onSettings(settings.copy(mistMore = it))
                }
                val glowNames = stringArrayResource(R.array.blocks_glow_levels)
                ChoiceRow(R.string.blocks_setting_glow, BlocksSettings.LIGHT_GLOWS, settings.lightGlow, { glowNames[BlocksSettings.LIGHT_GLOWS.indexOf(it)] },
                    note = stringResource(costs[BlocksSettings.COST_LIGHT_GLOW]) + " · " + fine) {
                    onSettings(settings.copy(lightGlow = it))
                }
                val sharpNames = stringArrayResource(R.array.blocks_air_sharp_levels)
                ChoiceRow(R.string.blocks_setting_air_sharp, listOf(0, 1), settings.airSharp, { sharpNames[it] },
                    note = stringResource(costs[BlocksSettings.COST_AIR_SHARP]) + " · " + fine) {
                    onSettings(settings.copy(airSharp = it))
                }
                if (texturePacks.isNotEmpty()) { // the world's texture packs, playing alone (game/texpacks.c); the world keeps the choice
                    var chosen by remember { mutableStateOf(texturePack) }
                    val current = texturePacks.indexOfFirst { it.first == chosen } + 1
                    val gameOwn = stringResource(R.string.blocks_textures_game)
                    ChoiceRow(R.string.blocks_setting_textures, (0..texturePacks.size).toList(), current, {
                        if (it == 0) gameOwn else texturePacks[it - 1].second
                    }) {
                        chosen = if (it == 0) "" else texturePacks[it - 1].first
                        onTexturePack(chosen)
                    }
                }
            }
            else -> {
                ChoiceRow(R.string.blocks_setting_volume, BlocksSettings.VOLUMES, settings.volumePercent, { "$it%" }) {
                    onSettings(settings.copy(volumePercent = it))
                }
                // Each kind of sound under the main volume (game/shared_io.h, sound_down).
                ChoiceRow(R.string.blocks_setting_volume_ambient, BlocksSettings.VOLUMES, settings.ambientPercent, { "$it%" }) {
                    onSettings(settings.copy(ambientPercent = it))
                }
                ChoiceRow(R.string.blocks_setting_volume_effects, BlocksSettings.VOLUMES, settings.effectsPercent, { "$it%" }) {
                    onSettings(settings.copy(effectsPercent = it))
                }
                ChoiceRow(R.string.blocks_setting_volume_residents, BlocksSettings.VOLUMES, settings.residentsPercent, { "$it%" }) {
                    onSettings(settings.copy(residentsPercent = it))
                }
                ChoiceRow(R.string.blocks_setting_volume_players, BlocksSettings.VOLUMES, settings.playersPercent, { "$it%" }) {
                    onSettings(settings.copy(playersPercent = it))
                }
                io.github.paviogames.wardlight.VoiceModelRow() // speaking to the residents: the game's own recognizer (VoskVoice.kt)
                // The residents' own voice (Piper, PiperVoice.kt): one package, Portuguese only.
                val voicePack = io.github.paviogames.wardlight.PiperVoices.forApp(androidx.compose.ui.platform.LocalContext.current)
                if (voicePack != null) {
                    io.github.paviogames.wardlight.VoiceModelRow(voicePack, R.string.voice_pack, R.string.voice_pack_note)
                }
                BoolRow(R.string.voice_side, R.string.voice_side_left, R.string.voice_side_right, settings.voiceRight) {
                    onSettings(settings.copy(voiceRight = it))
                }
                // Alone, the player's own says heard back as another player would hear them (game/voice.c, PlayerVoice.kt).
                BoolRow(R.string.voice_echo, R.string.blocks_off, R.string.blocks_on, settings.voiceEcho) {
                    onSettings(settings.copy(voiceEcho = it))
                }
            }
        }
    }
    Text(stringResource(R.string.blocks_settings_hint), color = Color(0xFF8A929A), style = MaterialTheme.typography.labelSmall)
    LaunchedEffect(Unit) { runCatching { first.requestFocus() } }
}

/** A setting that is one thing or the other, as two chips. */
@Composable
private fun BoolRow(label: Int, off: Int, on: Int, current: Boolean, onChoose: (Boolean) -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(stringResource(label), color = Color.White, modifier = Modifier.width(160.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            FilterChip(selected = !current, onClick = { onChoose(false) }, label = { Text(stringResource(off), color = Color.White) })
            FilterChip(selected = current, onClick = { onChoose(true) }, label = { Text(stringResource(on), color = Color.White) })
        }
    }
}

@Composable
private fun viewLabel(blocks: Int): String =
    if (blocks == 0) stringResource(R.string.blocks_setting_default) else pluralStringResource(R.plurals.blocks_setting_blocks, blocks, blocks)

@Composable
private fun fpsLabel(limit: Int): String =
    if (limit == 0) stringResource(R.string.blocks_setting_no_limit) else limit.toString()

/** A setting with a few choices, each a chip a controller or keyboard can reach. */
@Composable
private fun ChoiceRow(
    label: Int,
    choices: List<Int>,
    current: Int,
    text: @Composable (Int) -> String,
    note: String? = null,
    onChoose: (Int) -> Unit,
) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.width(160.dp)) {
            Text(stringResource(label), color = Color.White)
            if (note != null) Text(note, color = Color(0xFFB0B8C8), style = MaterialTheme.typography.bodySmall) /* what it costs */
        }
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            choices.forEach { choice ->
                FilterChip(
                    selected = choice == current,
                    onClick = { onChoose(choice) },
                    label = { Text(text(choice), color = Color.White) },
                )
            }
        }
    }
}

/** The notes found so far, to read again. */
@Composable
private fun NotesPage(menu: PauseMenu, mask: Int) {
    val first = remember { FocusRequester() }
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(
            stringResource(R.string.blocks_notes_title),
            color = Color.White,
            style = MaterialTheme.typography.titleLarge,
            modifier = Modifier.padding(end = 24.dp),
        )
        OutlinedButton(onClick = { menu.back() }, modifier = Modifier.focusRequester(first)) {
            Text(stringResource(R.string.blocks_back), color = Color.White)
        }
    }
    Column(
        Modifier.heightIn(max = 240.dp).verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        StoryNotes.found(mask).forEach { note ->
            OutlinedButton(onClick = { menu.openFromList(note.id) }, modifier = Modifier.width(300.dp)) {
                Text(
                    stringResource(if (note.kind == StoryNotes.Kind.PHONE) R.string.blocks_note_phone else R.string.blocks_note_paper, stringResource(note.title)),
                    color = Color.White,
                )
            }
        }
    }
    LaunchedEffect(Unit) { runCatching { first.requestFocus() } }
}

/** A note being read: a sheet of paper, or a phone's last conversation. */
@Composable
private fun NotePage(menu: PauseMenu, voices: VoiceMessages?) {
    val note = StoryNotes.of(menu.note.intValue) ?: return
    // Which press of play each voice message got, and what is speaking now.
    val pressed = remember(note.id) { mutableStateMapOf<String, Int>() }
    var speaking by remember { mutableStateOf(VoiceMessages.State()) }
    if (voices != null && note.kind == StoryNotes.Kind.PHONE) {
        LaunchedEffect(note.id) {
            while (true) {
                speaking = voices.voiceState()
                delay(60)
            }
        }
        DisposableEffect(note.id) { onDispose { voices.stopVoice() } }
    }
    val first = remember { FocusRequester() }
    val scroll = rememberScrollState()
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(
            stringResource(note.title),
            color = Color.White,
            style = MaterialTheme.typography.titleMedium,
            modifier = Modifier.width(300.dp).padding(end = 12.dp),
        )
        OutlinedButton(onClick = { menu.back() }, modifier = Modifier.focusRequester(first)) {
            Text(stringResource(R.string.blocks_close), color = Color.White)
        }
    }
    if (note.kind == StoryNotes.Kind.PAPER) {
        Text(
            stringResource(note.text),
            color = Color(0xFF2B2418),
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.width(440.dp).heightIn(max = 230.dp).background(Color(0xFFEDE4CC), RoundedCornerShape(4.dp))
                .verticalScroll(scroll).padding(14.dp),
        )
    } else {
        Column(
            Modifier.width(440.dp).heightIn(max = 230.dp).background(Color(0xFF101418), RoundedCornerShape(12.dp))
                .verticalScroll(scroll).padding(10.dp),
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            stringArrayResource(note.chat).forEach { item ->
                val (sender, text) = StoryNotes.message(item)
                val mine = sender.isEmpty()
                Column(
                    Modifier.fillMaxWidth(),
                    horizontalAlignment = if (mine) Alignment.End else Alignment.Start,
                ) {
                    if (!mine) Text(sender, color = Color(0xFF8FA3B8), style = MaterialTheme.typography.labelSmall)
                    val voice = StoryNotes.voice(text)
                    if (voice != null && voices != null && voices.hasVoice(voice.first)) {
                        val name = voice.first
                        val playing = speaking.playing != 0 && speaking.playing == pressed[name]
                        val length = voices.voiceSeconds(name)
                        VoiceBubble(
                            mine,
                            playing,
                            progress = if (playing && speaking.lengthMs > 0) speaking.positionMs / speaking.lengthMs.toFloat() else 0f,
                            seconds = if (playing) speaking.positionMs / 1000f else length,
                            onPress = {
                                if (playing) voices.stopVoice() else pressed[name] = voices.playVoice(name)
                            },
                        )
                        return@Column
                    }
                    Text(
                        voice?.second ?: text,
                        color = Color.White,
                        style = MaterialTheme.typography.bodyMedium,
                        modifier = Modifier.widthIn(max = 320.dp)
                            .background(if (mine) Color(0xFF2F5D8A) else Color(0xFF2C3238), RoundedCornerShape(10.dp))
                            .padding(horizontal = 10.dp, vertical = 5.dp),
                    )
                }
            }
        }
    }
    // A controller or keyboard scrolls the note with the d-pad once Close has focus.
    LaunchedEffect(Unit) { runCatching { first.requestFocus() } }
}
