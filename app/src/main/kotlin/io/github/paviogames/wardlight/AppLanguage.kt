package io.github.paviogames.wardlight

import android.content.Context
import android.content.res.Configuration
import java.util.Locale

/**
 * The language the player chose for the app and the game's own screens:
 * the phone's ([SYSTEM]), Portuguese or English. Kept in its own small
 * preferences file so the game's process reads it as it starts. Each
 * activity wraps its context with [wrap]; the game is told through
 * WARDLIGHT_LANG ([gameCode]).
 */
object AppLanguage {
    const val SYSTEM = ""
    const val PORTUGUESE = "pt-BR"
    const val ENGLISH = "en"
    val choices = listOf(SYSTEM, PORTUGUESE, ENGLISH)

    private const val FILE = "language"
    private const val KEY = "language"

    fun chosen(context: Context): String =
        context.getSharedPreferences(FILE, Context.MODE_PRIVATE).getString(KEY, SYSTEM).orEmpty()
            .takeIf { it in choices } ?: SYSTEM

    fun choose(context: Context, tag: String) {
        context.getSharedPreferences(FILE, Context.MODE_PRIVATE).edit().putString(KEY, tag).commit()
    }

    /** [base] in the chosen language; as it is when the phone's is chosen. */
    fun wrap(base: Context): Context {
        val tag = chosen(base)
        if (tag == SYSTEM) return base
        val locale = Locale.forLanguageTag(tag)
        Locale.setDefault(locale)
        val config = Configuration(base.resources.configuration)
        config.setLocale(locale)
        return base.createConfigurationContext(config)
    }

    /** The phone's own language, as the game's screens name it: what "System" means there. */
    fun systemGameCode(): String =
        if (android.content.res.Resources.getSystem().configuration.locales[0].language == "pt") "pt" else "en"

    /** What the game's own screens are told (WARDLIGHT_LANG): the language [context] shows. */
    fun gameCode(context: Context): String =
        if (context.resources.configuration.locales[0].language == "pt") "pt" else "en"
}
