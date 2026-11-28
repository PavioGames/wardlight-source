package io.github.paviogames.wardlight.ui

import android.view.InputDevice
import android.view.MotionEvent
import android.view.View
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.layout.boundsInWindow
import androidx.compose.ui.layout.onGloballyPositioned
import io.github.paviogames.wardlight.BlocksSession

/**
 * A mouse (Bluetooth, USB, or an adapter that passes one through) for
 * Wardlight, like in a PC game: a click captures the pointer, then
 * moving the mouse looks around, the left button breaks, the right button
 * places and the wheel picks the block. Esc gives the pointer back.
 *
 * Captured events carry relative movement and reach only [view], so the
 * pointer neither leaves the game nor touches its controls.
 */
class MouseInput(
    private val session: BlocksSession,
    /** 1 is the default camera speed (the camera speed setting). */
    private val sensitivity: () -> Float,
    private val selection: BlockSelection,
    /** True while a screen over the game (the inventory) wants a normal pointer. */
    private val paused: () -> Boolean = { false },
) {

    /** True while the pointer is captured, to show the mouse hint. */
    val captured = mutableStateOf(false)

    /** Names of the mice used, for the report. */
    val deviceNames = linkedSetOf<String>()

    /** Captured events received, for the report. */
    var events = 0
        private set

    private var view: View? = null
    private var buttons = 0
    private var enabled = true

    /** On-screen buttons a free pointer clicks instead of being captured, by name. */
    private val clickAreas = mutableMapOf<String, Rect>()

    /** True from a press on one of [clickAreas] until its release: the click goes to the button. */
    private var clickingButton = false

    /** Marks an on-screen button that an uncaptured mouse can click. */
    fun clickArea(name: String, bounds: Rect) {
        clickAreas[name] = bounds
    }

    /** The view that receives captured events; it must be able to take focus. */
    fun attach(target: View) {
        view = target
        target.isFocusable = true
        target.isFocusableInTouchMode = true
        target.setOnCapturedPointerListener { _, event -> onCaptured(event) }
    }

    /**
     * Mouse events before capture (they would otherwise act as touches, and a
     * right click as Back): a button press captures the pointer. Returns true
     * when the event was a mouse's and was used.
     */
    fun onUncaptured(event: MotionEvent): Boolean {
        if (!enabled || paused() || !event.isFromSource(InputDevice.SOURCE_MOUSE) || captured.value) return false
        val press = event.actionMasked == MotionEvent.ACTION_DOWN ||
            event.actionMasked == MotionEvent.ACTION_BUTTON_PRESS
        // A click on an on-screen button (the menu, the inventory) presses it.
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            val at = Offset(event.x, event.y)
            clickingButton = clickAreas.values.any { it.contains(at) }
        }
        if (clickingButton) {
            if (event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_CANCEL) clickingButton = false
            return false
        }
        if (press) capture()
        // Hover moves pass through; clicks never reach the touch controls.
        return event.actionMasked != MotionEvent.ACTION_HOVER_MOVE &&
            event.actionMasked != MotionEvent.ACTION_HOVER_ENTER &&
            event.actionMasked != MotionEvent.ACTION_HOVER_EXIT
    }

    /** Captures the pointer, as a click does. */
    fun capture() {
        if (!enabled) return
        val target = view ?: return
        target.requestFocus()
        target.requestPointerCapture()
    }

    /** The game ended: give the pointer back and leave mouse events alone. */
    fun stop() {
        enabled = false
        release()
    }

    /** Gives the pointer back. Returns true if it was captured. */
    fun release(): Boolean {
        val wasCaptured = captured.value
        view?.releasePointerCapture()
        captured.value = false
        return wasCaptured
    }

    /** The window lost or regained pointer capture (focus changes, Esc). */
    fun onCaptureChanged(hasCapture: Boolean) {
        captured.value = hasCapture
        if (!hasCapture) buttons = 0
    }

    private fun onCaptured(event: MotionEvent): Boolean {
        if (!enabled) return false
        events++
        captured.value = true
        event.device?.name?.let { if (deviceNames.size < 4) deviceNames += it }
        if (event.actionMasked == MotionEvent.ACTION_SCROLL) {
            val wheel = event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            if (wheel < 0) selection.next() else if (wheel > 0) selection.previous()
            return true
        }
        // Relative movement since the last event, including batched samples.
        var dx = 0f
        var dy = 0f
        for (i in 0 until event.historySize) {
            dx += event.getHistoricalX(i)
            dy += event.getHistoricalY(i)
        }
        dx += event.x
        dy += event.y
        if (dx != 0f || dy != 0f) session.look(dx * LOOK_PER_COUNT * sensitivity(), -dy * LOOK_PER_COUNT * sensitivity())
        // Act on newly pressed buttons, whatever action carries them.
        val state = event.buttonState
        val pressed = state and buttons.inv()
        if (pressed and MotionEvent.BUTTON_PRIMARY != 0) {
            session.breakBlock()
            session.holdBreak(true)
        }
        if (buttons and state.inv() and MotionEvent.BUTTON_PRIMARY != 0) session.holdBreak(false)
        if (pressed and MotionEvent.BUTTON_SECONDARY != 0) session.placeBlock()
        buttons = state
        return true
    }

    private companion object {
        /** Radians per mouse count: about 0.15 degrees, a common PC default. */
        const val LOOK_PER_COUNT = 0.0026f
    }
}

/** Lets an uncaptured mouse click this button rather than capture the pointer. */
fun Modifier.mouseClickArea(mouse: MouseInput?, name: String): Modifier =
    if (mouse == null) this else onGloballyPositioned { mouse.clickArea(name, it.boundsInWindow()) }

