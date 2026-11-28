package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.R
import java.util.Locale

/**
 * A phone's voice message, as chat apps show them: a play button, a line
 * the dot walks along while it speaks, and its length (or how far it has
 * gone). [progress] is 0-1; [seconds] what the label shows.
 */
@Composable
fun VoiceBubble(mine: Boolean, playing: Boolean, progress: Float, seconds: Float, onPress: () -> Unit) {
    val accent = if (mine) Color(0xFFBFD9F2) else Color(0xFF9FD3B0)
    val description = stringResource(if (playing) R.string.blocks_voice_stop else R.string.blocks_voice_play)
    Row(
        Modifier.width(230.dp)
            .background(if (mine) Color(0xFF2F5D8A) else Color(0xFF2C3238), RoundedCornerShape(10.dp))
            .clickable(onClick = onPress)
            .semantics { contentDescription = description }
            .padding(horizontal = 8.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(30.dp).background(Color.White.copy(alpha = 0.16f), CircleShape), contentAlignment = Alignment.Center) {
            Canvas(Modifier.size(12.dp)) {
                if (playing) { // two bars: pause
                    val bar = size.width * 0.34f
                    drawRect(Color.White, topLeft = Offset(0f, 0f), size = androidx.compose.ui.geometry.Size(bar, size.height))
                    drawRect(Color.White, topLeft = Offset(size.width - bar, 0f), size = androidx.compose.ui.geometry.Size(bar, size.height))
                } else { // a triangle: play
                    val path = Path().apply {
                        moveTo(size.width * 0.1f, 0f)
                        lineTo(size.width, size.height / 2)
                        lineTo(size.width * 0.1f, size.height)
                        close()
                    }
                    drawPath(path, Color.White)
                }
            }
        }
        Box(Modifier.weight(1f).height(16.dp).padding(horizontal = 8.dp), contentAlignment = Alignment.CenterStart) {
            Canvas(Modifier.fillMaxWidth().height(16.dp)) {
                val y = size.height / 2
                val at = size.width * progress.coerceIn(0f, 1f)
                drawLine(accent.copy(alpha = 0.35f), Offset(0f, y), Offset(size.width, y), strokeWidth = 3.dp.toPx())
                drawLine(accent, Offset(0f, y), Offset(at, y), strokeWidth = 3.dp.toPx())
                drawCircle(accent, radius = 6.dp.toPx(), center = Offset(at, y))
            }
        }
        Text(
            clock(seconds),
            color = Color.White.copy(alpha = 0.8f),
            style = MaterialTheme.typography.labelSmall,
        )
    }
}

/** Seconds as m:ss. */
internal fun clock(seconds: Float): String {
    val s = seconds.coerceAtLeast(0f).toInt()
    return String.format(Locale.ROOT, "%d:%02d", s / 60, s % 60)
}
