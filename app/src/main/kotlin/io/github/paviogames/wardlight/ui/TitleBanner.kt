package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import io.github.paviogames.wardlight.R

/**
 * The home screen's title over a scene of the game, drawn from boxes: dusk
 * over blocky hills, the mist settling in the valleys and one beacon lit on
 * its pillar. Drawn, not an image, so it costs nothing in the APK.
 */
@Composable
fun TitleBanner(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxWidth().height(210.dp)) {
        Canvas(Modifier.fillMaxSize()) { drawScene() }
        Column(
            Modifier.align(Alignment.BottomStart).padding(start = 18.dp, bottom = 16.dp, end = 18.dp),
        ) {
            val shadow = Shadow(Color(0xCC000000), Offset(0f, 3f), 8f)
            Text(
                stringResource(R.string.blocks_title),
                color = Color.White,
                style = MaterialTheme.typography.headlineLarge.copy(fontWeight = FontWeight.Bold, shadow = shadow),
            )
            Text(
                stringResource(R.string.blocks_tagline),
                color = Color(0xFFFFE3A8),
                style = MaterialTheme.typography.bodyMedium.copy(shadow = shadow),
            )
        }
    }
}

private fun DrawScope.drawScene() {
    val w = size.width
    val h = size.height
    val cell = h / 14f
    // Sky: night above, the last of the sun at the horizon.
    drawRect(Brush.verticalGradient(listOf(Color(0xFF0E1428), Color(0xFF2A2E52), Color(0xFF8A5A5E), Color(0xFFD9925A)), 0f, h * 0.78f))
    // Stars, always in the same places.
    var seed = 7L
    fun next(): Float {
        seed = (seed * 1103515245L + 12345L) and 0x7fffffffL
        return (seed % 10000L) / 10000f
    }
    repeat(40) {
        val x = next() * w
        val y = next() * h * 0.45f
        drawRect(Color.White.copy(alpha = 0.25f + next() * 0.5f), Offset(x, y), Size(2.5f, 2.5f))
    }
    // Far hills, then near ones: columns of blocks of varying height.
    fun hills(top: Float, rise: Float, color: Color, phase: Float) {
        var x = 0f
        var i = 0
        while (x < w) {
            val n = (kotlin.math.sin(i * 0.55f + phase) + kotlin.math.sin(i * 0.23f + phase * 2)) * 0.5f
            val y = top - (n * rise / cell).toInt() * cell
            drawRect(color, Offset(x, y), Size(cell + 1, h - y))
            x += cell
            i++
        }
    }
    hills(h * 0.62f, cell * 3, Color(0xFF1E2840), 0.4f)
    // The beacon on its pillar, its light reaching up.
    val bx = w * 0.72f
    val pillarTop = h * 0.30f
    drawCircle(
        Brush.radialGradient(listOf(Color(0x88FFD27A), Color(0x00FFD27A)), Offset(bx + cell / 2, pillarTop), cell * 5),
        cell * 5, Offset(bx + cell / 2, pillarTop),
    )
    for (k in 0 until 9) drawRect(Color(0xFF3A3F4A), Offset(bx, pillarTop + cell + k * cell), Size(cell, cell - 1))
    drawRect(Color(0xFFFFE3A8), Offset(bx, pillarTop), Size(cell, cell))
    drawRect(Color(0xFFFFFFFF).copy(alpha = 0.6f), Offset(bx + cell * 0.3f, pillarTop + cell * 0.3f), Size(cell * 0.4f, cell * 0.4f))
    // Mist lying in the valleys.
    drawRect(Brush.verticalGradient(listOf(Color(0x00B8B0D8), Color(0x66B8B0D8), Color(0x00B8B0D8)), h * 0.58f, h * 0.82f),
        Offset(0f, h * 0.58f), Size(w, h * 0.24f))
    hills(h * 0.80f, cell * 2, Color(0xFF16231A), 2.1f)
    // Grass on the nearest row, and a fade into the screen below.
    drawRect(Brush.verticalGradient(listOf(Color(0x00101410), Color(0xFF101410)), h * 0.70f, h), Offset(0f, h * 0.70f), Size(w, h * 0.30f))
}
