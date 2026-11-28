package io.github.paviogames.wardlight.ui

import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.lerp

/**
 * A small drawing of a block or item for the inventory and the hotbar: a
 * block is a little cube seen from above, with its top lit and its sides in
 * shade; an item is a simple picture of the thing. Drawn from shapes
 * ([ThingIconShapes], the same the game's own screens draw), so it costs no
 * image files and stays sharp at any size.
 */
@Composable
fun ThingIcon(block: BuildBlock, modifier: Modifier = Modifier, faded: Boolean = false) {
    Canvas(modifier) {
        ThingIcons.draw(ComposePen(this), block, size.width, size.height)
        if (faded) drawRect(Color.Black.copy(alpha = 0.55f), size = size)
    }
}

/**
 * The drawing of the thing at a palette place ([Things]): the game's own
 * as above; a mod's, which has no shapes of its own, as a plain cube of its
 * colours (a block) or a rounded square with its accent (an item).
 */
@Composable
fun ThingIcon(place: Int, modifier: Modifier = Modifier, faded: Boolean = false) {
    val block = Things.block(place)
    if (block != null) return ThingIcon(block, modifier, faded)
    val color = Things.color(place)
    val accent = Things.accent(place)
    val isBlock = Things.kind(place) == BuildBlock.Kind.BLOCK
    Canvas(modifier) {
        val w = size.width
        val h = size.height
        if (isBlock) {
            val top = Path().apply {
                moveTo(w * 0.5f, h * 0.08f); lineTo(w * 0.92f, h * 0.3f); lineTo(w * 0.5f, h * 0.52f); lineTo(w * 0.08f, h * 0.3f); close()
            }
            val left = Path().apply {
                moveTo(w * 0.08f, h * 0.3f); lineTo(w * 0.5f, h * 0.52f); lineTo(w * 0.5f, h * 0.94f); lineTo(w * 0.08f, h * 0.72f); close()
            }
            val right = Path().apply {
                moveTo(w * 0.92f, h * 0.3f); lineTo(w * 0.5f, h * 0.52f); lineTo(w * 0.5f, h * 0.94f); lineTo(w * 0.92f, h * 0.72f); close()
            }
            drawPath(top, lerp(color, Color.White, 0.15f))
            drawPath(left, lerp(accent, Color.Black, 0.25f))
            drawPath(right, lerp(accent, Color.Black, 0.45f))
        } else {
            drawRoundRect(color, Offset(w * 0.18f, h * 0.18f), Size(w * 0.64f, h * 0.64f), CornerRadius(w * 0.16f))
            drawRoundRect(accent, Offset(w * 0.32f, h * 0.32f), Size(w * 0.36f, h * 0.36f), CornerRadius(w * 0.1f))
        }
        if (faded) drawRect(Color.Black.copy(alpha = 0.55f), size = size)
    }
}

/** Draws [ThingIconShapes] with an [IconPen]. */
object ThingIcons {
    private sealed class Step {
        class Face(val face: Int, val color: Paint) : Step()
        class Side(val t: Float, val color: Paint) : Step()
        class Line(val color: Paint, val v: FloatArray, val width: Float, val cubeLines: Boolean, val round: Boolean) : Step()
        class Circle(val color: Paint, val v: FloatArray) : Step()
        class Oval(val color: Paint, val v: FloatArray) : Step()
        class Rect(val color: Paint, val v: FloatArray) : Step()
        class RoundRect(val color: Paint, val v: FloatArray, val turn: FloatArray?) : Step()
        class Shape(val color: Paint, val steps: List<Pair<Char, FloatArray>>) : Step()
    }

    /** A colour as written: where it starts, then each change ('-' darker, '+' lighter, '*' see-through). */
    private class Paint(val start: String, val changes: List<Pair<Char, Float>>) {
        fun of(block: BuildBlock): Color {
            var c = when {
                start == "base" -> block.color
                start == "accent" -> block.accent
                start == "white" -> Color.White
                start == "black" -> Color.Black
                else -> Color(start.removePrefix("#").toLong(16))
            }
            for ((how, t) in changes) c = when (how) {
                '-' -> lerp(c, Color.Black, t).copy(alpha = c.alpha)
                '+' -> lerp(c, Color.White, t).copy(alpha = c.alpha)
                else -> c.copy(alpha = t)
            }
            return c
        }
    }

    private fun paint(text: String): Paint {
        val at = text.indexOfFirst { it == '-' || it == '+' || it == '*' }.let { if (it < 0) text.length else it }
        val changes = Regex("""([-+*])([0-9.]+)""").findAll(text.substring(at)).map { it.groupValues[1][0] to it.groupValues[2].toFloat() }
        return Paint(text.substring(0, at), changes.toList())
    }

    private const val FACE_LEFT = 0
    private const val FACE_RIGHT = 1
    private const val FACE_TOP = 2

    private fun parse(text: String): List<Step> = text.lines().map { it.trim() }.filter { it.isNotEmpty() }.map { line ->
        val w = line.split(Regex("\\s+"))
        fun nums(from: Int, count: Int) = FloatArray(count) { w[from + it].toFloat() }
        when (w[0]) {
            "face" -> Step.Face(listOf("left", "right", "top").indexOf(w[1]), paint(w[2]))
            "side" -> Step.Side(w[1].toFloat(), paint(w[2]))
            "line" -> {
                val cube = w[6].startsWith("L")
                Step.Line(paint(w[1]), nums(2, 4), w[6].removePrefix("L").toFloat(), cube, w.getOrNull(7) == "round")
            }
            "circle" -> Step.Circle(paint(w[1]), nums(2, 3))
            "oval" -> Step.Oval(paint(w[1]), nums(2, 4))
            "rect" -> Step.Rect(paint(w[1]), nums(2, 4))
            "rrect" -> Step.RoundRect(paint(w[1]), nums(2, 5), if (w.getOrNull(7) == "rot") nums(8, 3) else null)
            "path" -> {
                val steps = mutableListOf<Pair<Char, FloatArray>>()
                var i = 2
                while (i < w.size) {
                    val kind = w[i][0]
                    val n = when (kind) { 'M', 'L' -> 2; 'Q' -> 4; 'C' -> 6; else -> 0 }
                    steps += kind to nums(i + 1, n)
                    i += 1 + n
                }
                Step.Shape(paint(w[1]), steps)
            }
            else -> error("ThingIconShapes: what is \"${w[0]}\"?")
        }
    }

    private val parsed = HashMap<BuildBlock, List<Step>>()

    /** The steps of [block]'s icon (none for a thing without one). */
    private fun steps(block: BuildBlock): List<Step> =
        synchronized(parsed) { parsed.getOrPut(block) { ThingIconShapes.ALL[block]?.let { parse(it) } ?: emptyList() } }

    /** Draws [block]'s icon in a [w] by [h] square with [pen]. */
    fun draw(pen: IconPen, block: BuildBlock, w: Float, h: Float) {
        val cx = w / 2
        val top = h * 0.06f
        val mid = h * 0.30f
        val low = h * 0.70f
        val bottom = h * 0.94f
        val left = w * 0.08f
        val right = w * 0.92f
        val line = (w * 0.04f).coerceAtLeast(1f)
        val all = steps(block)
        if (all.isEmpty()) {
            pen.circle(block.color, w / 2, h / 2, w * 0.36f)
            return
        }
        for (s in all) when (s) {
            is Step.Face -> pen.path(s.color.of(block), IconPath().apply {
                when (s.face) {
                    FACE_TOP -> { moveTo(cx, top); lineTo(right, mid); lineTo(cx, mid * 2 - top); lineTo(left, mid) }
                    FACE_LEFT -> { moveTo(left, mid); lineTo(cx, mid * 2 - top); lineTo(cx, bottom); lineTo(left, low) }
                    else -> { moveTo(right, mid); lineTo(cx, mid * 2 - top); lineTo(cx, bottom); lineTo(right, low) }
                }
                close()
            })
            is Step.Side -> {
                val c = s.color.of(block)
                val yl = mid + (low - mid) * s.t
                val yc = (mid * 2 - top) + (bottom - (mid * 2 - top)) * s.t
                pen.line(c, left, yl, cx, yc, line, false)
                pen.line(c, cx, yc, right, yl, line, false)
            }
            is Step.Line -> pen.line(
                s.color.of(block), w * s.v[0], h * s.v[1], w * s.v[2], h * s.v[3],
                if (s.cubeLines) line * s.width else w * s.width, s.round,
            )
            is Step.Circle -> pen.circle(s.color.of(block), w * s.v[0], h * s.v[1], w * s.v[2])
            is Step.Oval -> pen.oval(s.color.of(block), w * s.v[0], h * s.v[1], w * s.v[2], h * s.v[3])
            is Step.Rect -> pen.rect(s.color.of(block), w * s.v[0], h * s.v[1], w * s.v[2], h * s.v[3])
            is Step.RoundRect -> {
                val t = s.turn
                pen.roundRect(
                    s.color.of(block), w * s.v[0], h * s.v[1], w * s.v[2], h * s.v[3], w * s.v[4],
                    t?.get(0) ?: 0f, if (t != null) w * t[1] else 0f, if (t != null) h * t[2] else 0f,
                )
            }
            is Step.Shape -> pen.path(s.color.of(block), IconPath().apply {
                for ((kind, v) in s.steps) when (kind) {
                    'M' -> moveTo(w * v[0], h * v[1])
                    'L' -> lineTo(w * v[0], h * v[1])
                    'Q' -> quadraticTo(w * v[0], h * v[1], w * v[2], h * v[3])
                    'C' -> cubicTo(w * v[0], h * v[1], w * v[2], h * v[3], w * v[4], h * v[5])
                    else -> close()
                }
            })
        }
    }
}

/** Draws an icon's shapes with Compose. */
private class ComposePen(private val scope: DrawScope) : IconPen {
    override fun path(color: Color, path: IconPath) {
        val p = Path()
        for (step in path.steps) when (step) {
            is IconPath.Step.Move -> p.moveTo(step.x, step.y)
            is IconPath.Step.Line -> p.lineTo(step.x, step.y)
            is IconPath.Step.Quad -> p.quadraticTo(step.x1, step.y1, step.x, step.y)
            is IconPath.Step.Cubic -> p.cubicTo(step.x1, step.y1, step.x2, step.y2, step.x, step.y)
            IconPath.Step.Close -> p.close()
        }
        scope.drawPath(p, color)
    }

    override fun line(color: Color, x0: Float, y0: Float, x1: Float, y1: Float, width: Float, round: Boolean) =
        scope.drawLine(color, Offset(x0, y0), Offset(x1, y1), width, if (round) StrokeCap.Round else StrokeCap.Butt)

    override fun circle(color: Color, cx: Float, cy: Float, r: Float) = scope.drawCircle(color, radius = r, center = Offset(cx, cy))

    override fun oval(color: Color, x: Float, y: Float, w: Float, h: Float) = scope.drawOval(color, Offset(x, y), Size(w, h))

    override fun rect(color: Color, x: Float, y: Float, w: Float, h: Float) = scope.drawRect(color, Offset(x, y), Size(w, h))

    override fun roundRect(color: Color, x: Float, y: Float, w: Float, h: Float, r: Float, degrees: Float, px: Float, py: Float) {
        if (degrees == 0f) scope.drawRoundRect(color, Offset(x, y), Size(w, h), CornerRadius(r))
        else scope.rotate(degrees, Offset(px, py)) { drawRoundRect(color, Offset(x, y), Size(w, h), CornerRadius(r)) }
    }
}
