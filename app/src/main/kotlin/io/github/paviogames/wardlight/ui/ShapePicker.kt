package io.github.paviogames.wardlight.ui

import androidx.annotation.StringRes
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.R

/**
 * The shapes the saw cuts a block into, numbered as the game numbers them
 * (SHAPE_* in game/world.c, sent as SharedIo.cut_shape).
 */
enum class CutShape(val id: Int, @param:StringRes val label: Int) {
    HALF(1, R.string.shape_half),
    RAMP(2, R.string.shape_ramp),
    STAIR(3, R.string.shape_stair),
    INNER(4, R.string.shape_inner),
    OUTER(5, R.string.shape_outer),
    STAIR_INNER(6, R.string.shape_stair_inner),
    STAIR_OUTER(7, R.string.shape_stair_outer),
    ;

    companion object {
        fun of(id: Int): CutShape = entries.firstOrNull { it.id == id } ?: HALF
    }
}

/**
 * While the saw is held: a small icon for each shape it cuts into, the
 * chosen one framed, and its name. Tapping one chooses it; the break
 * action then cuts the aimed block into it.
 */
@Composable
fun ShapePicker(chosen: CutShape, onPick: (CutShape) -> Unit, mouse: MouseInput, modifier: Modifier = Modifier) {
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            for (shape in CutShape.entries) {
                val name = stringResource(shape.label)
                Box(
                    Modifier.size(34.dp)
                        .background(Color.Black.copy(alpha = 0.45f), RoundedCornerShape(5.dp))
                        .border(2.dp, if (shape == chosen) Color(0xFFFFE08A) else Color.Transparent, RoundedCornerShape(5.dp))
                        .mouseClickArea(mouse, "shape_${shape.name.lowercase()}")
                        .clickable { onPick(shape) }
                        .semantics { contentDescription = name },
                    contentAlignment = Alignment.Center,
                ) {
                    Canvas(Modifier.size(22.dp)) { drawShape(shape) }
                }
            }
        }
        Text(
            stringResource(R.string.blocks_saw_cuts, stringResource(chosen.label)),
            color = Color.White,
            style = MaterialTheme.typography.labelSmall,
            modifier = Modifier.padding(top = 2.dp).background(Color.Black.copy(alpha = 0.35f), RoundedCornerShape(4.dp))
                .padding(horizontal = 5.dp, vertical = 1.dp),
        )
    }
}

/** A shape as seen from the side (half, ramp, stair) or from above, the low side lighter (the corners). */
private fun DrawScope.drawShape(shape: CutShape) {
    val w = size.width
    val h = size.height
    val face = Color(0xFFC9C2B4)
    val dark = Color(0xFF8C8577)
    fun poly(color: Color, vararg points: Pair<Float, Float>) {
        val path = Path()
        points.forEachIndexed { i, (x, y) -> if (i == 0) path.moveTo(x * w, y * h) else path.lineTo(x * w, y * h) }
        path.close()
        drawPath(path, color)
    }
    when (shape) {
        CutShape.HALF -> poly(face, 0f to 0.5f, 1f to 0.5f, 1f to 1f, 0f to 1f)
        CutShape.RAMP -> poly(face, 0f to 1f, 1f to 0f, 1f to 1f)
        CutShape.STAIR -> poly(face, 0f to 0.5f, 0.5f to 0.5f, 0.5f to 0f, 1f to 0f, 1f to 1f, 0f to 1f)
        CutShape.INNER -> { // from above: high along the back and the right, low only at the front left corner
            poly(dark, 0f to 0f, 1f to 0f, 1f to 1f)
            poly(face, 0f to 0f, 1f to 1f, 0f to 1f)
            drawCircle(Color.White.copy(alpha = 0.8f), radius = w * 0.07f, center = Offset(w * 0.12f, h * 0.88f))
        }
        CutShape.OUTER -> { // from above: a ridge, high only at the back right corner
            poly(face, 0f to 1f, 1f to 0f, 0f to 0f)
            poly(dark, 0f to 1f, 1f to 0f, 1f to 1f)
            drawCircle(Color.White.copy(alpha = 0.8f), radius = w * 0.07f, center = Offset(w * 0.88f, h * 0.12f))
        }
        CutShape.STAIR_INNER -> { // from above: the full height but for the half step at the front left quarter
            poly(dark, 0f to 0f, 1f to 0f, 1f to 1f, 0f to 1f)
            poly(face, 0f to 0.5f, 0.5f to 0.5f, 0.5f to 1f, 0f to 1f)
            drawCircle(Color.White.copy(alpha = 0.8f), radius = w * 0.07f, center = Offset(w * 0.12f, h * 0.88f))
        }
        CutShape.STAIR_OUTER -> { // from above: the half step but for the full height at the back right quarter
            poly(face, 0f to 0f, 1f to 0f, 1f to 1f, 0f to 1f)
            poly(dark, 0.5f to 0f, 1f to 0f, 1f to 0.5f, 0.5f to 0.5f)
            drawCircle(Color.White.copy(alpha = 0.8f), radius = w * 0.07f, center = Offset(w * 0.88f, h * 0.12f))
        }
    }
}
