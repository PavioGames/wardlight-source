package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class WorldOptionsTest {
    /** As game/world_options.c's world_options_describe writes it (a part of the list). */
    private val text = """
        C 0 blocks_wopt_world
        C 1 blocks_wopt_cold
        C 4 blocks_wopt_society
        C 2 blocks_wopt_fire
        P 0 blocks_preset_classic blocks_preset_classic_hint
        P 1 blocks_preset_hard blocks_preset_hard_hint
        P 2 blocks_preset_creative blocks_preset_creative_hint
        O chunks|-|0|blocks_world_size|blocks_world_size_hint|8,16,24|blocks_size_small,blocks_size_medium,blocks_size_large|-,-,-|1,1,1|1|0
        O creative|-|0|blocks_creative|-|false,true|blocks_off,blocks_on|blocks_creative_off,blocks_creative_on|0,0,1|1|0
        O cold|-|1|blocks_cold|-|temperature,simple,off|a,b,c|-,-,-|1,0,2|0|1
        O fire_spreads|-|2|blocks_fire_spreads|-|false,true|blocks_off,blocks_on|-,-|0,1,0|0|1
        O society|ask|4|blocks_society_ask|-|0,1,2|a,b,c|-,-,-|0,0,0|1|1
        O society|people|4|blocks_society_villages|-|0,8,12,20|a,b,c,d|-,-,-,-|2,2,2|1|1
        O broken|-|0|x|-|a,b|only_one|-,-|0,0,0|0|0
        O far|-|0|x|-|a,b|l,m|-,-|0,5,0|0|0
    """.trimIndent()

    @Test
    fun readsTheGamesList() {
        val list = WorldOptions.parse(text)
        assertEquals(listOf("blocks_wopt_world", "blocks_wopt_cold", "blocks_wopt_fire", "blocks_wopt_society"), list.categories)
        assertEquals(3, list.modes.size)
        assertEquals("blocks_preset_hard_hint", list.modes[1].second)
        // A line whose labels do not match its values, or a mode past its values, is left out.
        assertEquals(listOf("chunks", "creative", "cold", "fire_spreads", "society", "society"), list.options.map { it.key })
        val cold = list.options[2]
        assertEquals(listOf("temperature", "simple", "off"), cold.values)
        assertTrue(cold.survival)
        assertFalse(cold.locked)
        assertEquals("blocks_world_size_hint", list.options[0].hint)
        assertEquals(null, list.options[1].hint)
        assertEquals("blocks_creative_on", list.options[1].hints[1])
    }

    @Test
    fun modesAndTheWorldsFile() {
        val list = WorldOptions.parse(text)
        val hard = list.mode(1)
        assertEquals(1, list.whichMode(hard))
        assertEquals(-1, list.whichMode(hard.toMutableList().also { it[0] = 2 }))
        val props = list.properties(hard)
        assertEquals("16", props["chunks"])
        assertEquals("false", props["creative"])
        assertEquals("temperature", props["cold"])
        assertEquals("true", props["fire_spreads"])
        assertEquals("ask=0 people=12", props["society"])
        // Creative: no society, and what is on only in survival is off.
        val creative = list.properties(list.mode(2))
        assertEquals("true", creative["creative"])
        assertEquals("", creative["society"])
        assertEquals("off", creative["cold"])
        assertEquals("false", creative["fire_spreads"])
    }

    @Test
    fun nothingFromNonsense() {
        val list = WorldOptions.parse("hello\nO a|b\nP x y z\n")
        assertTrue(list.options.isEmpty())
        assertTrue(list.modes.isEmpty())
    }
}
