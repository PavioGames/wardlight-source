package io.github.paviogames.wardlight

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class BlocksBackupTest {
    @get:Rule val folder = TemporaryFolder()

    private fun phone(name: String): Pair<File, BlocksWorlds> {
        val dir = File(folder.root, name).apply { mkdirs() }
        return dir to BlocksWorlds(dir)
    }

    @Test
    fun worldsAndProfileGoAndComeBack() {
        val (fromDir, from) = phone("old")
        val a = from.create("Vila", 16)
        val b = from.createWith("Ação", mapOf("cold" to "temperature", "fire_spreads" to "true"))
        a.saveFile.writeBytes(byteArrayOf(1, 2, 3))
        File(a.saveFile.path + ".thumb").writeBytes(byteArrayOf(9))
        File(a.saveFile.path + ".mods/stones").mkdirs()
        File(a.saveFile.path + ".mods/stones/pack.txt").writeText("name = stones\n")
        val out = ByteArrayOutputStream()
        val profile = BlocksBackup.Profile("Ana", "m", 4242L, byteArrayOf(7, 7), "uai,trem,a")
        assertEquals(2, BlocksBackup.write(out, fromDir, profile))

        val (toDir, to) = phone("new")
        val read = BlocksBackup.read(ByteArrayInputStream(out.toByteArray()), toDir) { to.freshId() }
        assertEquals(2, read.worlds)
        assertEquals("Ana", read.profile?.name)
        assertEquals("m", read.profile?.voice)
        assertEquals(4242L, read.profile?.id)
        assertArrayEquals(byteArrayOf(7, 7), read.profile?.notebook)
        assertEquals("uai,trem", read.profile?.words) // the player's words, the recognizer's (VoicePlayerWords)
        val came = to.list().associateBy { it.name }
        assertEquals(setOf("Vila", "Ação"), came.keys)
        assertArrayEquals(byteArrayOf(1, 2, 3), came.getValue("Vila").saveFile.readBytes())
        assertTrue(File(came.getValue("Vila").saveFile.path + ".mods/stones/pack.txt").isFile)
        assertEquals("temperature", came.getValue("Ação").cold)
        assertTrue(came.getValue("Ação").fireSpreads)
        assertFalse(File(toDir, ".import").exists())

        // Again into the same phone: the same ids get new ones, nothing is overwritten.
        val again = BlocksBackup.read(ByteArrayInputStream(out.toByteArray()), toDir) { to.freshId() }
        assertEquals(2, again.worlds)
        assertEquals(4, to.list().size)
        assertNotEquals(to.list().map { it.id }.toSet().size, 2)
        assertArrayEquals(byteArrayOf(1, 2, 3), came.getValue("Vila").saveFile.readBytes())
    }

    @Test
    fun onlyItsOwnNamesAreTaken() {
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { zip ->
            fun put(name: String, data: String) {
                zip.putNextEntry(ZipEntry(name)); zip.write(data.toByteArray()); zip.closeEntry()
            }
            put(BlocksBackup.MANIFEST, "wardlight-backup 1\n")
            put("worlds/../../evil.properties", "x")
            put("worlds/w1.hpw.mods/../../../evil.txt", "x")
            put("worlds/w1.properties", "name=Ok\n")
            put("../outside.txt", "x")
        }
        val (dir, store) = phone("p")
        val read = BlocksBackup.read(ByteArrayInputStream(bytes.toByteArray()), dir) { store.freshId() }
        assertEquals(1, read.worlds)
        assertEquals(null, read.profile)
        assertFalse(File(folder.root, "evil.properties").exists())
        assertFalse(File(folder.root, "outside.txt").exists())
        assertEquals(listOf("w1.properties"), dir.list()!!.toList())
    }

    @Test
    fun notABackupBringsNothing() {
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { zip ->
            zip.putNextEntry(ZipEntry("worlds/w1.properties")); zip.write("name=x\n".toByteArray()); zip.closeEntry()
        }
        val (dir, store) = phone("q")
        try {
            BlocksBackup.read(ByteArrayInputStream(bytes.toByteArray()), dir) { store.freshId() }
            fail("read a file with no manifest")
        } catch (e: IllegalArgumentException) {
            assertTrue(dir.list().isNullOrEmpty())
        }
    }
}
