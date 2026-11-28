package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Test

class MainThreadWatchTest {
    @Test
    fun namesWhatTheLooperRan() {
        val line = ">>>>> Dispatching to Handler (android.view.Choreographer\$FrameHandler) {1a2b3c} " +
            "android.view.Choreographer\$FrameDisplayEventReceiver@4d5e6f: 0"
        assertEquals("Choreographer\$FrameHandler / Choreographer\$FrameDisplayEventReceiver", MainThreadWatch.name(line))
        assertEquals("-", MainThreadWatch.name(""))
        // A callback with a comma in it (a lambda's name) does not break the record's CSV.
        val odd = ">>>>> Dispatching to Handler (android.os.Handler) {9} kotlinx.Foo,Bar@1: 0"
        assertEquals(false, MainThreadWatch.name(odd).contains(','))
    }

    @Test
    fun statsWithoutMetersStayTheSameWhileOnlyMetersChange() {
        val a = BlocksStats(ready = true, frames = 10, fps = 60f, frameMillis = 5f, triangles = 1000, healthTenths = 80, counts = listOf(1, 2))
        val b = a.copy(frames = 11, fps = 59f, frameMillis = 6f, triangles = 1200, memoryMb = 90, netKbIn = 3, recRules = 4)
        assertEquals(a.withoutMeters(), b.withoutMeters())
        // What a screen shows does tell.
        assertNotEquals(a.withoutMeters(), a.copy(healthTenths = 70).withoutMeters())
        assertNotEquals(a.withoutMeters(), a.copy(counts = listOf(1, 3)).withoutMeters())
    }
}
