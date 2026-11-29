package io.github.paviogames.wardlight

import android.content.Context
import androidx.core.content.edit

/**
 * The player's profile, the same in every world: a name, the protagonist's
 * voice, female or male, and who they are to a
 * game played together: a number made once on this device, by which a host
 * keeps what they carried for the next time they join. No account and no
 * service: the number never leaves the games the player joins. The game
 * gets all three in its environment.
 *
 * Read where the game starts (BlocksActivity.start, in the app's main
 * process) and handed over with the intent: the game screen has a process
 * of its own, which would not see a later change.
 */
class BlocksProfile(context: Context) {
    enum class Voice(val code: String) { FEMALE("f"), MALE("m") }

    // The profile has a file of its own, written only by the app's main process. It was kept
    // with the settings, which the game's process also writes: Android keeps a copy of such a
    // file in each process and writes the whole copy, so the game, ending just after the name
    // was changed, wrote its older copy over it and the name was lost (a tester, update 24).
    private val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
    private val old = context.getSharedPreferences(BlocksSettings.PREFS, Context.MODE_PRIVATE)

    init {
        // Once: what the profile had in the settings' file comes over.
        if (!prefs.getBoolean(KEY_MOVED, false)) prefs.edit(commit = true) {
            old.getString(KEY_NAME, null)?.let { putString(KEY_NAME, it) }
            old.getString(KEY_VOICE, null)?.let { putString(KEY_VOICE, it) }
            old.getLong(KEY_ID, 0).let { if (it != 0L) putLong(KEY_ID, it) }
            putBoolean(KEY_MOVED, true)
        }
    }

    var name: String
        get() = prefs.getString(KEY_NAME, "").orEmpty()
        set(value) = prefs.edit { putString(KEY_NAME, clean(value)) } // each letter: not waited for

    var voice: Voice
        get() = Voice.entries.firstOrNull { it.code == prefs.getString(KEY_VOICE, null) } ?: Voice.FEMALE
        set(value) = prefs.edit(commit = true) { putString(KEY_VOICE, value.code) }

    /** A profile brought from another device (BlocksBackup): its name, voice and number become this one's. */
    fun restore(name: String, voice: String, id: Long) {
        prefs.edit(commit = true) {
            putString(KEY_NAME, clean(name))
            putString(KEY_VOICE, if (voice == Voice.MALE.code) Voice.MALE.code else Voice.FEMALE.code)
            if (id > 0) putLong(KEY_ID, id)
        }
    }

    /** For the menu's report: the name's length only, whether the file holds what is shown, the voice, a number or not. */
    fun describe(): String {
        val shown = name
        val onDisk = runCatching { java.io.File(fileDir, "$PREFS.xml").readText() }.getOrDefault("")
        val kept = shown.isEmpty() || onDisk.contains(android.text.TextUtils.htmlEncode(shown))
        return "name ${shown.length} letters (${if (kept) "kept on the phone" else "NOT in the file"}), voice ${voice.code}, number ${if (prefs.getLong(KEY_ID, 0) != 0L) "made" else "none"}"
    }

    private val fileDir = java.io.File(context.applicationInfo.dataDir, "shared_prefs")

    /** Made the first time it is asked for, then always the same. */
    val id: Long
        get() {
            val kept = prefs.getLong(KEY_ID, 0)
            if (kept != 0L) return kept
            val made = newId(java.security.SecureRandom())
            prefs.edit(commit = true) { putLong(KEY_ID, made) }
            return made
        }

    companion object {
        const val MAX_NAME = 24
        private const val PREFS = "wardlight_profile"
        private const val KEY_MOVED = "moved_from_settings"
        private const val KEY_NAME = "profile_name"
        private const val KEY_VOICE = "profile_voice"
        private const val KEY_ID = "profile_id"

        /** A player's number: positive and never 0, which means nobody. */
        fun newId(random: java.util.Random): Long {
            while (true) {
                val v = random.nextLong() and Long.MAX_VALUE
                if (v != 0L) return v
            }
        }

        /** A name as kept: one line, at most [MAX_NAME] characters, without spaces around it. */
        fun clean(name: String): String = name.replace('\n', ' ').trim().take(MAX_NAME)

        /** What the game reads from its environment. */
        fun environment(name: String, voice: String, id: Long = 0): Map<String, String> =
            buildMap {
                put("WARDLIGHT_VOICE", if (voice == Voice.MALE.code) Voice.MALE.code else Voice.FEMALE.code)
                if (name.isNotBlank()) put("WARDLIGHT_PLAYER_NAME", clean(name))
                if (id > 0) put("WARDLIGHT_PLAYER_ID", id.toString())
            }
    }
}
