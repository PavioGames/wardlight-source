package io.github.paviogames.wardlight.ui

import androidx.compose.ui.graphics.Color

/**
 * What an icon is drawn with ([ThingIconShapes], read by [ThingIcon]): the
 * few shapes the icons use, in pixels of a square icon. The app draws them
 * with Compose ([ThingIcon]); the tests record them, or draw them into an
 * image, to see that an icon is drawn the same way as before.
 */
interface IconPen {
    /** A filled outline. */
    fun path(color: Color, path: IconPath)

    /** A straight line [width] wide, its ends round or cut square. */
    fun line(color: Color, x0: Float, y0: Float, x1: Float, y1: Float, width: Float, round: Boolean)

    fun circle(color: Color, cx: Float, cy: Float, r: Float)

    fun oval(color: Color, x: Float, y: Float, w: Float, h: Float)

    fun rect(color: Color, x: Float, y: Float, w: Float, h: Float)

    /** A rectangle with round corners, turned [degrees] around [px], [py]. */
    fun roundRect(color: Color, x: Float, y: Float, w: Float, h: Float, r: Float, degrees: Float = 0f, px: Float = 0f, py: Float = 0f)
}

/** An outline, in pixels: moves, lines and curves, closed. */
class IconPath {
    sealed class Step {
        data class Move(val x: Float, val y: Float) : Step()
        data class Line(val x: Float, val y: Float) : Step()
        data class Quad(val x1: Float, val y1: Float, val x: Float, val y: Float) : Step()
        data class Cubic(val x1: Float, val y1: Float, val x2: Float, val y2: Float, val x: Float, val y: Float) : Step()
        data object Close : Step()
    }

    val steps = mutableListOf<Step>()

    fun moveTo(x: Float, y: Float) { steps += Step.Move(x, y) }
    fun lineTo(x: Float, y: Float) { steps += Step.Line(x, y) }
    fun quadraticTo(x1: Float, y1: Float, x: Float, y: Float) { steps += Step.Quad(x1, y1, x, y) }
    fun cubicTo(x1: Float, y1: Float, x2: Float, y2: Float, x: Float, y: Float) { steps += Step.Cubic(x1, y1, x2, y2, x, y) }
    fun close() { steps += Step.Close }
}
