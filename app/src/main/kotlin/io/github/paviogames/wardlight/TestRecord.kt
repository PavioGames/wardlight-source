package io.github.paviogames.wardlight

import android.content.ClipData
import android.content.Context
import android.content.Intent
import androidx.core.content.FileProvider
import java.io.File
import java.util.Locale

/**
 * The test record: one line a second of how the game ran (frames, memory,
 * playing together), kept with the session's report so a test can be sent
 * as one file. The lines also go to the live log as they come, so a game
 * that stops halfway keeps them. Numbers only: no names, nothing that
 * leaves the phone unless the player shares it.
 */
class TestRecord {
    private val lines = ArrayList<String>()
    private var second = 0

    /** Where each line also goes as it comes (the session's live log). */
    @Volatile
    var log: RunLog? = null

    /** The phone's warmth, read now: the battery in tenths of a degree (or -1) and Android's thermal status
     *  (0 none to 6 shutdown, or -1). Set by the screen that owns the record. */
    @Volatile
    var heat: (() -> Pair<Int, Int>)? = null
    private var heatSeen = Pair(-1, -1)

    /** Called once a second: the game's numbers for the last second, as one line. */
    @Synchronized
    fun take(
        stats: BlocksStats, looks: Int = -1, touchLagMs: Int = -1, mainLagMs: Int = -1,
        mainSlowestMs: Long = -1, mainSlowestWhat: String = "-", uiFrameWorstMs: Long = -1,
    ) {
        if (!stats.ready) return
        if (lines.size >= MAX_LINES) return
        if (lines.isEmpty()) log?.line(HEADER)
        val line = listOf(
            second++, "%.0f".format(Locale.ROOT, stats.fps), "%.0f".format(Locale.ROOT, stats.worstFrameMillis),
            "%.1f".format(Locale.ROOT, stats.frameMillis), stats.triangles, stats.chunks,
            stats.memoryMb, stats.memoryLimitMb, stats.memoryCut, stats.memoryView, stats.scalePercent,
            stats.netRole, stats.netPlayers, stats.netPingMillis, stats.netKbIn, stats.netKbOut,
            stats.netQueueKb, stats.netStates, stats.netLagCm, stats.drawCalls, stats.floorsDrawn,
            tenths(stats.recRules), tenths(stats.recMesh), tenths(stats.recDraw),
            tenths(stats.recWorstRules), tenths(stats.recWorstMesh), tenths(stats.recWorstDraw),
            stats.recScreen, stats.recYaw, stats.recPitch, stats.recLookMoves, stats.recCamSlips,
            heatNow().first.let { if (it < 0) -1 else "%.1f".format(Locale.ROOT, it / 10f) }, heatNow().second,
            looks, touchLagMs, mainLagMs, mainSlowestMs, mainSlowestWhat.replace(',', ';'), uiFrameWorstMs,
        ).joinToString(",")
        lines += line
        log?.line(line)
    }

    private fun tenths(v: Int) = "%.1f".format(Locale.ROOT, v / 10f)

    /** Read every 10 seconds: it does not change faster. */
    private fun heatNow(): Pair<Int, Int> {
        if (second % 10 == 1) heatSeen = runCatching { heat?.invoke() }.getOrNull() ?: Pair(-1, -1)
        return heatSeen
    }

    /** The whole table, header first, for the report. */
    @Synchronized
    fun table(): String = if (lines.isEmpty()) "" else buildString {
        appendLine("--- Test record, one line a second ---")
        appendLine(HEADER)
        lines.forEach(::appendLine)
        append(MainThreadWatch.report()) // the main thread's ten slowest messages, with where it was
    }

    companion object {
        const val HEADER = "second,fps,worst_frame_ms,work_ms,triangles,chunks_shown,memory_mb,memory_limit_mb," +
            "memory_cut,memory_view,scale_percent,net_role,players,ping_ms,kb_in,kb_out,queue_kb,states_per_s,lag_cm,draw_calls,floors_shown," +
            "rules_ms,mesh_ms,draw_ms,worst_rules_ms,worst_mesh_ms,worst_draw_ms,screen,yaw,pitch,look_moves,cam_slips," +
            "battery_c,thermal,look_calls,touch_lag_ms,main_lag_ms,main_slowest_ms,main_slowest_what,ui_frame_worst_ms"
        private const val MAX_LINES = 4 * 3600
    }
}

/** Opens Android's share sheet for a report file (WhatsApp, Drive, email...). */
fun shareReport(context: Context, file: File) {
    val uri = FileProvider.getUriForFile(context, context.packageName + ".files", file)
    val send = Intent(Intent.ACTION_SEND).apply {
        type = "text/plain"
        putExtra(Intent.EXTRA_STREAM, uri)
        putExtra(Intent.EXTRA_SUBJECT, file.name)
        clipData = ClipData.newRawUri(file.name, uri)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    context.startActivity(Intent.createChooser(send, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
}

/** A report kept on the phone, as the list of reports shows it. */
data class ReportInfo(
    val file: File,
    /** "yyyyMMdd-HHmmss" from the file's name: when the game started. */
    val started: String,
    /** How long it lasted, in seconds; null when it did not reach its end (closed midway). */
    val seconds: Double?,
    /** 0 alone, 1 hosting, 2 joined. */
    val role: Int,
)

/** The reports kept on the phone, newest first, read only as far as their first lines. */
fun reportList(context: Context): List<ReportInfo> =
    RunLogs(context).dir.listFiles { f -> f.isFile && f.name.endsWith(".txt") }.orEmpty()
        .sortedByDescending { it.name }
        .map { file ->
            val head = runCatching { file.bufferedReader().useLines { it.take(80).toList() } }.getOrDefault(emptyList())
            val seconds = head.firstNotNullOfOrNull { Regex("""^Frames: \d+ in ([\d.]+) s""").find(it)?.groupValues?.get(1)?.toDoubleOrNull() }
            val role = when {
                head.any { it.startsWith("blocks: joined ") } -> 2
                head.any { it.startsWith("blocks: hosting ") || it.startsWith("blocks: invite code ") } -> 1
                else -> 0
            }
            ReportInfo(file, file.name.take(15), if (head.firstOrNull() == RunLog.INTERRUPTED_MARKER) null else seconds, role)
        }
