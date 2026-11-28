package io.github.paviogames.wardlight

import android.os.Looper
import android.os.SystemClock
import android.util.Printer
import android.view.Choreographer
import java.util.Locale

/**
 * How the app's main thread spends itself, for the test record: every
 * message it runs is timed (the Looper says when each begins and ends),
 * and each second keeps the slowest and what it was (its Handler and
 * callback); the ten slowest of the whole game go in the report with where
 * the thread was in them. A message still running after [STUCK_MS] has
 * its thread's stack taken once from another thread, so a slow frame of
 * the interface says what it was doing (recomposing, laying out, drawing,
 * which screen), not only "a frame". The intervals between the
 * interface's frames are timed too (a Choreographer callback).
 *
 * Numbers and the names of the app's own classes only. Started and
 * stopped by the game's screen (BlocksActivity) with the record.
 */
object MainThreadWatch {
    private const val STUCK_MS = 40L
    private const val WORST_KEPT = 10

    private class Slow(val ms: Long, val what: String, val second: Int, val stack: String)

    private val lock = Any()
    @Volatile private var running = false
    @Volatile private var since = 0L // uptime ms the message running now began (0: none)
    @Volatile private var line = "" // what the Looper said of it
    @Volatile private var stack = "" // where it was, if it ran long
    private var stackOf = 0L // the message (its start) the stack was taken for
    private var second = 0

    // This second's (read and started again by take).
    private var slowestMs = 0L
    private var slowestWhat = ""
    private var frameLast = 0L
    private var frameWorstMs = 0L
    private val worst = ArrayList<Slow>()

    private val printer = Printer { text ->
        if (text.startsWith(">>>>>")) {
            line = text
            stack = ""
            since = SystemClock.uptimeMillis()
        } else if (text.startsWith("<<<<<")) {
            val began = since
            since = 0
            if (began == 0L) return@Printer
            val ms = SystemClock.uptimeMillis() - began
            synchronized(lock) {
                if (ms > slowestMs) {
                    slowestMs = ms
                    slowestWhat = line
                }
                if (ms >= STUCK_MS && (worst.size < WORST_KEPT || ms > worst.last().ms)) {
                    worst += Slow(ms, line, second, stack)
                    worst.sortByDescending { it.ms }
                    while (worst.size > WORST_KEPT) worst.removeAt(worst.size - 1)
                }
            }
        }
    }

    private val frame = object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            if (!running) return
            val now = frameTimeNanos / 1_000_000
            synchronized(lock) {
                if (frameLast > 0) frameWorstMs = maxOf(frameWorstMs, now - frameLast)
                frameLast = now
            }
            Choreographer.getInstance().postFrameCallback(this)
        }
    }

    /** Begins watching (on the main thread). */
    fun start() {
        if (running) return
        running = true
        synchronized(lock) {
            worst.clear()
            slowestMs = 0
            frameLast = 0
            frameWorstMs = 0
            second = 0
        }
        Looper.getMainLooper().setMessageLogging(printer)
        Choreographer.getInstance().postFrameCallback(frame)
        val main = Looper.getMainLooper().thread
        Thread({
            // The stack of a message that runs long, taken once while it still runs.
            while (running) {
                runCatching { Thread.sleep(10) }
                val began = since
                if (began == 0L || SystemClock.uptimeMillis() - began < STUCK_MS || stackOf == began) continue
                stackOf = began
                val taken = runCatching { main.stackTrace }.getOrNull() ?: continue
                if (since == began) stack = shortStack(taken)
            }
        }, "main-watch").apply { isDaemon = true }.start()
    }

    /** Stops watching (on the main thread). */
    fun stop() {
        if (!running) return
        running = false
        Looper.getMainLooper().setMessageLogging(null)
    }

    /** This second's slowest message (ms, and what it was) and longest wait between the interface's frames; then a new second. */
    fun take(): Triple<Long, String, Long> = synchronized(lock) {
        Triple(slowestMs, name(slowestWhat), frameWorstMs).also {
            slowestMs = 0
            slowestWhat = ""
            frameWorstMs = 0
            second++
        }
    }

    /** The ten slowest messages of the game, for the report. */
    fun report(): String = synchronized(lock) {
        if (worst.isEmpty()) return ""
        buildString {
            appendLine("--- The main thread's slowest messages (ms, second, what, where it was) ---")
            worst.forEach { s ->
                appendLine("%d ms at second %d: %s".format(Locale.ROOT, s.ms, s.second, name(s.what)))
                if (s.stack.isNotEmpty()) s.stack.lines().forEach { appendLine("    $it") }
            }
        }
    }

    /**
     * What a Looper line names, short: ">>>>> Dispatching to Handler (android.view.Choreographer$FrameHandler)
     * {1a2b} android.view.Choreographer$FrameDisplayEventReceiver@3c4d: 0" is
     * "Choreographer$FrameHandler / Choreographer$FrameDisplayEventReceiver". No commas (it goes in the record's CSV).
     */
    fun name(text: String): String {
        if (text.isEmpty()) return "-"
        val handler = Regex("""\(([^)]*)\)""").find(text)?.groupValues?.get(1)?.substringAfterLast('.') ?: "?"
        val callback = text.substringAfter("} ", "").substringBefore('@').substringBefore(':').trim()
            .substringAfterLast('.').ifEmpty { "-" }
        return "$handler / $callback".replace(',', ';')
    }

    /** The frames of a stack that say where it was: the app's own, Compose's and the view system's, at most 14. */
    private fun shortStack(frames: Array<StackTraceElement>): String {
        val kept = frames.filter { f ->
            val c = f.className
            c.startsWith("io.github.paviogames") || c.startsWith("androidx.compose") || c.startsWith("android.view") ||
                c.startsWith("android.graphics") || c.startsWith("java.io") || c.startsWith("android.os.BinderProxy")
        }.ifEmpty { frames.toList() }
        return kept.take(14).joinToString("\n") { "${it.className.substringAfterLast('.')}.${it.methodName}:${it.lineNumber}" }
    }
}
