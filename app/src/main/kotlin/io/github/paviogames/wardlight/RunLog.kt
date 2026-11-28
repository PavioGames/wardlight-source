package io.github.paviogames.wardlight

import android.content.Context
import java.io.File
import java.io.Writer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * A report written to the phone while a game goes on, so a crash, a closed
 * app or a killed process does not lose it. Each line is flushed as it
 * comes. [finish] replaces the live lines with the game's final report; a
 * log that never got there keeps everything up to where it stopped, under
 * [INTERRUPTED_MARKER].
 */
class RunLog internal constructor(val file: File, header: String) : AutoCloseable {
    private var writer: Writer? = file.bufferedWriter()
    private var bytes = 0L

    init {
        line(INTERRUPTED_MARKER)
        header.trimEnd().lines().forEach(::line)
    }

    /** Appends one line, unless the log is full or finished. */
    @Synchronized
    fun line(text: String) {
        val out = writer ?: return
        if (bytes > MAX_BYTES) return
        runCatching {
            out.write(text)
            out.write("\n")
            out.flush()
        }
        bytes += text.length + 1
        if (bytes > MAX_BYTES) runCatching { out.write("[log full, later lines dropped]\n"); out.flush() }
    }

    @Synchronized
    fun section(title: String) = line("--- $title ---")

    /** Replaces the live lines with [report], the game's complete report. */
    @Synchronized
    fun finish(report: String) {
        close()
        val tmp = File(file.parentFile, file.name + ".tmp")
        runCatching {
            tmp.writeText(report)
            if (!tmp.renameTo(file)) tmp.delete()
        }
    }

    @Synchronized
    override fun close() {
        runCatching { writer?.close() }
        writer = null
    }

    companion object {
        /** First line of a log whose game did not reach its final report. */
        const val INTERRUPTED_MARKER = "[This game did not finish. Below is everything it wrote until it stopped.]"
        private const val MAX_BYTES = 2L * 1024 * 1024
    }
}

/** The reports kept on the phone, in the app's private storage; the oldest go beyond [MAX_LOGS]. */
class RunLogs(context: Context) {
    val dir: File = File(context.applicationContext.filesDir, "reports")

    /** Starts a log for a run of [kind], beginning with [header]. */
    fun start(kind: String, header: String): RunLog {
        dir.mkdirs()
        dir.listFiles { f -> f.isFile && f.name.endsWith(".txt") }.orEmpty()
            .sortedByDescending { it.name }.drop(MAX_LOGS - 1).forEach { it.delete() }
        val safeKind = kind.lowercase(Locale.ROOT).replace(Regex("[^a-z0-9]+"), "-").trim('-').ifEmpty { "game" }
        val base = "${SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(Date())}-$safeKind"
        var file = File(dir, "$base.txt")
        var n = 2
        while (file.exists()) file = File(dir, "${base}_${n++}.txt")
        return RunLog(file, header)
    }

    private companion object {
        const val MAX_LOGS = 30
    }
}
