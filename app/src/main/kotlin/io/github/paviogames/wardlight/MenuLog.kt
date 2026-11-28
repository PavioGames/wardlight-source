package io.github.paviogames.wardlight

import android.content.Context
import android.os.Build
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * The menu's report: what the app's first screens did before any world was
 * entered (the profile kept, a world made or opened, a game started or
 * ended, an error), one line each with the time, so a bug outside a game
 * can be sent like a game's report. Kept in the main process only, in one
 * file that keeps its last [MAX_BYTES]. No names: the profile's name shows
 * only as its length and whether it reads back as written.
 */
object MenuLog {
    private const val MAX_BYTES = 96 * 1024
    private val time = SimpleDateFormat("dd/MM HH:mm:ss.SSS", Locale.ROOT)

    private fun file(context: Context) = File(context.applicationContext.filesDir, "reports/menu.log")

    /** Adds one line. Never throws: the report must not break the menu. */
    @Synchronized
    fun line(context: Context, text: String) {
        runCatching {
            val f = file(context)
            f.parentFile?.mkdirs()
            f.appendText("${time.format(Date())} $text\n")
            if (f.length() > MAX_BYTES) {
                val kept = f.readText().takeLast(MAX_BYTES / 2)
                f.writeText(kept.substringAfter('\n'))
            }
        }
    }

    /** Once, where the menu starts: the app's version and errors of the menu's process into the log. */
    fun start(context: Context, versionLine: String) {
        if (started) return
        started = true
        val app = context.applicationContext
        line(app, "start: $versionLine; Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT}); ${Build.MANUFACTURER} ${Build.MODEL}")
        val before = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, error ->
            line(app, "crash in ${thread.name}: ${error.stackTraceToString().take(4000)}")
            before?.uncaughtException(thread, error)
        }
    }

    private var started = false

    /** The report to share: how things are now, then the log. Written beside the games' reports. */
    fun report(context: Context, versionLine: String): File {
        val profile = BlocksProfile(context)
        val worlds = runCatching { BlocksWorlds(File(context.filesDir, "blocks-worlds")).list().size }.getOrDefault(-1)
        val text = buildString {
            appendLine("Wardlight menu report")
            appendLine(versionLine)
            appendLine("Phone: ${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})")
            appendLine("Profile: ${profile.describe()}")
            appendLine("Worlds: $worlds")
            appendLine()
            appendLine("--- What the menu did, oldest first ---")
            append(runCatching { file(context).readText() }.getOrDefault("(empty)\n"))
        }
        val dir = File(context.applicationContext.filesDir, "reports/menu").apply { mkdirs() }
        dir.listFiles().orEmpty().forEach { it.delete() }
        return File(dir, "menu-${SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(Date())}.txt").apply { writeText(text) }
    }
}
