package io.github.paviogames.wardlight

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import kotlin.random.Random

class BlocksWorldsTest {
    @get:Rule val folder = TemporaryFolder()

    @Test
    fun createdWorldIsListedWithItsSettings() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("  Base do Heitor  ", 16, random = Random(1))
        assertEquals("Base do Heitor", world.name)
        assertEquals(16, world.chunks)
        assertTrue(world.seed in 0 until 1_000_000)
        assertFalse(world.saveFile.exists())
        assertEquals(listOf(world), worlds.list())
        assertEquals(world, worlds.get(world.id))
    }

    @Test
    fun mostRecentlyPlayedComesFirst() {
        val worlds = BlocksWorlds(folder.root)
        val older = worlds.create("A", 8)
        val newer = worlds.create("B", 8)
        older.saveFile.writeBytes(ByteArray(64))
        older.saveFile.setLastModified(System.currentTimeMillis() + 60_000)
        assertEquals(listOf(older.id, newer.id), worlds.list().map { it.id })
    }

    @Test
    fun deleteRemovesTheSaveToo() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("A", 24)
        world.saveFile.writeBytes(ByteArray(64))
        val unreadable = java.io.File(folder.root, "${world.id}.hpw.unreadable").apply { writeBytes(ByteArray(64)) }
        val old = java.io.File(folder.root, "${world.id}.hpw.old").apply { writeBytes(ByteArray(64)) }
        worlds.delete(world.id)
        assertTrue(worlds.list().isEmpty())
        assertFalse(world.saveFile.exists())
        assertFalse(unreadable.exists())
        assertFalse(old.exists())
    }

    @Test
    fun idsOutsideTheFolderAreRefused() {
        val worlds = BlocksWorlds(folder.root)
        assertNull(worlds.get("../secret"))
        worlds.delete("../secret") // must not throw or touch anything
    }

    @Test(expected = IllegalArgumentException::class)
    fun unsupportedSizeIsRefused() {
        BlocksWorlds(folder.root).create("A", 12)
    }

    @Test
    fun furnacesBurnIsChosenWhenCreatedAndOffInOlderWorlds() {
        val worlds = BlocksWorlds(folder.root)
        assertTrue(worlds.create("A", 8, furnacesBurn = true).furnacesBurn)
        assertFalse(worlds.create("B", 8).furnacesBurn) // a world made before the choice has no word for it
    }

    @Test
    fun creativeIsChosenWhenCreated() {
        val worlds = BlocksWorlds(folder.root)
        assertFalse(worlds.create("A", 8).creative)
        assertTrue(worlds.create("B", 8, creative = true).creative)
    }

    @Test
    fun peacefulIsChosenWhenCreated() {
        val worlds = BlocksWorlds(folder.root)
        assertFalse(worlds.create("A", 8).peaceful)
        assertTrue(worlds.create("B", 8, peaceful = true).peaceful)
        java.io.File(folder.root, "w1.properties").writeText("name=Old\nchunks=8\nseed=3\ncreated=1\n")
        assertFalse(checkNotNull(worlds.get("w1")).peaceful)
    }

    @Test
    fun coldAndFireAreChosenWhenCreated() {
        val worlds = BlocksWorlds(folder.root)
        val plain = worlds.create("A", 8)
        assertEquals(BlocksWorlds.COLD_TEMPERATURE, plain.cold)
        assertFalse(plain.fireSpreads)
        val chosen = worlds.create("B", 8, cold = BlocksWorlds.COLD_OFF, fireSpreads = true)
        assertEquals(BlocksWorlds.COLD_OFF, checkNotNull(worlds.get(chosen.id)).cold)
        assertTrue(checkNotNull(worlds.get(chosen.id)).fireSpreads)
        assertEquals(BlocksWorlds.COLD_SIMPLE, worlds.create("C", 8, cold = "nonsense").cold)
        // Worlds from before the choice keep the simple cold, and fire stays.
        java.io.File(folder.root, "w9.properties").writeText("name=Old\nchunks=8\nseed=3\ncreated=1\n")
        assertEquals(BlocksWorlds.COLD_SIMPLE, checkNotNull(worlds.get("w9")).cold)
        assertFalse(checkNotNull(worlds.get("w9")).fireSpreads)
    }

    @Test
    fun worldsFromBeforeTheChoiceAreCreative() {
        val worlds = BlocksWorlds(folder.root)
        java.io.File(folder.root, "w1.properties").writeText("name=Old\nchunks=8\nseed=3\ncreated=1\n")
        assertTrue(checkNotNull(worlds.get("w1")).creative)
    }

    @Test
    fun hotbarIsKept() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("A", 8)
        assertEquals(emptyList<Int>(), world.hotbar)
        worlds.saveHotbar(world.id, listOf(9, 7, 8, 10, 11, 0, 1, 3, 6))
        val again = checkNotNull(worlds.get(world.id))
        assertEquals(listOf(9, 7, 8, 10, 11, 0, 1, 3, 6), again.hotbar)
        assertEquals(world.name, again.name)
        assertFalse(again.creative)
    }

    @Test
    fun renameKeepsEverythingElse() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("A", 16, peaceful = true)
        worlds.saveHotbar(world.id, listOf(9, 7, 8, 10, 11, 0, 1, 3, 6))
        val renamed = checkNotNull(worlds.rename(world.id, "  Casa  "))
        assertEquals("Casa", renamed.name)
        assertEquals(world.copy(name = "Casa", hotbar = renamed.hotbar), renamed)
        assertEquals(9, renamed.hotbar.size)
        assertNull(worlds.rename("../x", "B"))
    }

    @Test
    fun duplicateCopiesTheSaveAndPicture() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("A", 8)
        world.saveFile.writeBytes(byteArrayOf(1, 2, 3))
        world.thumbnailFile.writeBytes(byteArrayOf(4, 5))
        val copy = checkNotNull(worlds.duplicate(world.id, "A (copy)"))
        assertTrue(copy.id != world.id)
        assertEquals("A (copy)", copy.name)
        assertEquals(world.seed, copy.seed)
        assertEquals(listOf<Byte>(1, 2, 3), copy.saveFile.readBytes().toList())
        assertEquals(listOf<Byte>(4, 5), copy.thumbnailFile.readBytes().toList())
        copy.saveFile.writeBytes(byteArrayOf(9)) // the copy lives apart from the first
        assertEquals(3, world.saveFile.length())
        assertEquals(2, worlds.list().size)
    }

    @Test
    fun deleteRemovesThePicture() {
        val worlds = BlocksWorlds(folder.root)
        val world = worlds.create("A", 8)
        world.thumbnailFile.writeBytes(byteArrayOf(1))
        worlds.delete(world.id)
        assertFalse(world.thumbnailFile.exists())
    }

    @Test
    fun longAndEmptyNamesAreFixed() {
        val worlds = BlocksWorlds(folder.root)
        assertEquals(BlocksWorlds.MAX_NAME, worlds.create("x".repeat(100), 8).name.length)
        assertEquals("World", worlds.create("   ", 8).name)
    }
}
