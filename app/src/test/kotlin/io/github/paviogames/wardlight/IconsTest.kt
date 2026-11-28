package io.github.paviogames.wardlight

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import io.github.paviogames.wardlight.ui.BuildBlock
import io.github.paviogames.wardlight.ui.IconPath
import io.github.paviogames.wardlight.ui.IconPen
import io.github.paviogames.wardlight.ui.ThingIconShapes
import io.github.paviogames.wardlight.ui.ThingIcons
import org.junit.Assert.assertTrue
import org.junit.Test

/** Writes down what an icon draws, each shape a line of numbers. */
private class RecordingPen : IconPen {
    val shapes = mutableListOf<Pair<String, List<Float>>>()

    private fun add(kind: String, color: Color, vararg v: Float) {
        val argb = color.toArgb()
        shapes += kind to (listOf((argb ushr 24).toFloat(), (argb shr 16 and 255).toFloat(), (argb shr 8 and 255).toFloat(), (argb and 255).toFloat()) + v.toList())
    }

    override fun path(color: Color, path: IconPath) {
        val v = path.steps.flatMap { s ->
            when (s) {
                is IconPath.Step.Move -> listOf(1f, s.x, s.y)
                is IconPath.Step.Line -> listOf(2f, s.x, s.y)
                is IconPath.Step.Quad -> listOf(3f, s.x1, s.y1, s.x, s.y)
                is IconPath.Step.Cubic -> listOf(4f, s.x1, s.y1, s.x2, s.y2, s.x, s.y)
                IconPath.Step.Close -> listOf(5f)
            }
        }
        add("path", color, *v.toFloatArray())
    }
    override fun line(color: Color, x0: Float, y0: Float, x1: Float, y1: Float, width: Float, round: Boolean) =
        add(if (round) "line round" else "line", color, x0, y0, x1, y1, width)
    override fun circle(color: Color, cx: Float, cy: Float, r: Float) = add("circle", color, cx, cy, r)
    override fun oval(color: Color, x: Float, y: Float, w: Float, h: Float) = add("oval", color, x, y, w, h)
    override fun rect(color: Color, x: Float, y: Float, w: Float, h: Float) = add("rect", color, x, y, w, h)
    override fun roundRect(color: Color, x: Float, y: Float, w: Float, h: Float, r: Float, degrees: Float, px: Float, py: Float) =
        add("rrect", color, x, y, w, h, r, degrees, px, py)
}

class IconsTest {
    private fun record(draw: (IconPen) -> Unit) = RecordingPen().also(draw).shapes

    @Test
    fun everyThingHasItsIconAsData() {
        for (block in BuildBlock.entries) assertTrue("$block has no icon", ThingIconShapes.ALL.containsKey(block))
    }

    /** Every icon's steps are understood and draw something seen, of the thing's own colours or its details'. */
    @Test
    fun everyIconDrawsSomething() {
        for (block in BuildBlock.entries) {
            val shapes = record { ThingIcons.draw(it, block, 48f, 48f) }
            assertTrue("$block draws nothing", shapes.isNotEmpty())
            assertTrue("$block draws only what cannot be seen", shapes.any { it.second[0] > 0f })
        }
    }
}
