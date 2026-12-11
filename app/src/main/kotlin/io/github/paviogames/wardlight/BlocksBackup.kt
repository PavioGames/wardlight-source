package io.github.paviogames.wardlight

import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/**
 * Everything a player keeps on this device, as one file to take elsewhere:
 * every world (its save and what lies beside it, BlocksWorlds) and the
 * profile (name, voice, the number a host knows them by, the notebook of
 * plans). Made so a player can move to another phone, or keep their worlds
 * across an install that cannot update the one before (a new signing key).
 *
 * A zip: `wardlight-backup.txt` (what it is), `profile/profile.properties`
 * and `profile/notebook.wnb`, and `worlds/` with the worlds' files under the
 * same names the worlds' folder has. Reading takes only names of that shape
 * (nothing reaches outside the worlds' folder) and at most [MOST_BYTES].
 */
object BlocksBackup {
    data class Profile(
        val name: String,
        val voice: String,
        val id: Long,
        val notebook: ByteArray?,
        /** The words the recognizer learned of the player ([VoicePlayerWords.text]), commas between: "" none, or a file from before them. */
        val words: String = "",
    )

    /** What a file brought: how many worlds, and its profile (applied by the caller, if wanted). */
    data class Read(val worlds: Int, val profile: Profile?)

    const val MANIFEST = "wardlight-backup.txt"
    private const val FORMAT = "wardlight-backup 1"
    private const val PROFILE = "profile/profile.properties"
    private const val NOTEBOOK = "profile/notebook.wnb"
    private const val WORLDS = "worlds/"
    const val MOST_BYTES = 2L * 1024 * 1024 * 1024
    private const val SMALL_MOST = 4L * 1024 * 1024 // the manifest, the profile and the notebook

    /** A world's own file: its id, then one of the endings a world has (BlocksWorlds.delete). */
    private val WORLD_FILE = Regex("(w[0-9]{1,20}x{0,8})(\\.properties|\\.hpw|\\.hpw\\.old|\\.hpw\\.thumb|\\.hpw\\.hotbar)")

    /** A file in a world's mods or texture packs: its id, the folder, and a plain relative path. */
    private val WORLD_TREE = Regex("(w[0-9]{1,20}x{0,8})(\\.hpw\\.mods|\\.hpw\\.textures)/([A-Za-z0-9_\\-][A-Za-z0-9_.\\-]{0,63}(/[A-Za-z0-9_\\-][A-Za-z0-9_.\\-]{0,63}){0,7})")

    /** Writes the worlds in [worldsDir] and [profile] to [out]. Returns how many worlds. */
    fun write(out: OutputStream, worldsDir: File, profile: Profile?): Int {
        var worlds = 0
        ZipOutputStream(out).use { zip ->
            zip.putNextEntry(ZipEntry(MANIFEST))
            zip.write("$FORMAT\n".toByteArray())
            zip.closeEntry()
            if (profile != null) {
                val text = buildString {
                    append("name=").append(BlocksProfile.clean(profile.name).replace("\\", "")).append('\n')
                    append("voice=").append(if (profile.voice == "m") "m" else "f").append('\n')
                    append("id=").append(profile.id).append('\n')
                    val words = VoicePlayerWords.parse(profile.words)
                    if (words.isNotEmpty()) append("words=").append(words.joinToString(",")).append('\n')
                }
                zip.putNextEntry(ZipEntry(PROFILE))
                zip.write(text.toByteArray(Charsets.UTF_8))
                zip.closeEntry()
                profile.notebook?.let {
                    zip.putNextEntry(ZipEntry(NOTEBOOK))
                    zip.write(it)
                    zip.closeEntry()
                }
            }
            val files = worldsDir.listFiles().orEmpty().sortedBy { it.name }
            for (f in files) {
                if (f.isFile && WORLD_FILE.matches(f.name)) {
                    if (f.name.endsWith(".properties")) worlds++
                    zip.putNextEntry(ZipEntry(WORLDS + f.name))
                    f.inputStream().use { it.copyTo(zip) }
                    zip.closeEntry()
                } else if (f.isDirectory && (f.name.endsWith(".hpw.mods") || f.name.endsWith(".hpw.textures"))) {
                    f.walkTopDown().filter { it.isFile }.forEach { inner ->
                        val name = f.name + "/" + inner.relativeTo(f).invariantSeparatorsPath
                        if (WORLD_TREE.matches(name)) {
                            zip.putNextEntry(ZipEntry(WORLDS + name))
                            inner.inputStream().use { it.copyTo(zip) }
                            zip.closeEntry()
                        }
                    }
                }
            }
        }
        return worlds
    }

    /**
     * Reads a file [write] made into [worldsDir]: each world it holds becomes
     * a world here (with a new id where one of this device's has the same).
     * The profile is returned, not applied. Throws when the file is not one,
     * or too big; then nothing was added.
     */
    fun read(input: InputStream, worldsDir: File, newId: () -> String): Read {
        val work = File(worldsDir, ".import").apply { deleteRecursively(); mkdirs() }
        try {
            var bytes = 0L
            var format = false
            var profileText: String? = null
            var notebook: ByteArray? = null
            ZipInputStream(input).use { zip ->
                while (true) {
                    val e = zip.nextEntry ?: break
                    val name = e.name
                    if (e.isDirectory) continue
                    val rest = name.removePrefix(WORLDS)
                    if (name.startsWith(WORLDS) && (WORLD_FILE.matches(rest) || WORLD_TREE.matches(rest))) {
                        val to = File(work, rest) // (a name of that shape stays inside the folder)
                        to.parentFile?.mkdirs()
                        to.outputStream().use { bytes += copyCapped(zip, it, MOST_BYTES - bytes) }
                        continue
                    }
                    val small = java.io.ByteArrayOutputStream()
                    bytes += copyCapped(zip, small, minOf(SMALL_MOST, MOST_BYTES - bytes))
                    val data = small.toByteArray()
                    when (name) {
                        MANIFEST -> format = String(data).trim() == FORMAT
                        PROFILE -> profileText = String(data, Charsets.UTF_8)
                        NOTEBOOK -> notebook = data
                    }
                }
            }
            require(format) { "not a Wardlight backup" }
            // Each world moves in; an id this device already has gets a new one, the same for all its files.
            val ids = work.listFiles().orEmpty().mapNotNull { WORLD_FILE.matchEntire(it.name)?.takeIf { m -> m.groupValues[2] == ".properties" }?.groupValues?.get(1) }
            var worlds = 0
            for (id in ids.sorted()) {
                var target = id
                while (File(worldsDir, "$target.properties").exists()) target = newId()
                work.listFiles().orEmpty().filter { it.name.startsWith("$id.") }.forEach { f ->
                    val to = File(worldsDir, target + f.name.removePrefix(id))
                    if (to.exists()) to.deleteRecursively()
                    if (!f.renameTo(to)) f.copyRecursively(to, overwrite = true)
                }
                worlds++
            }
            val profile = profileText?.let { text ->
                val p = text.lines().mapNotNull { line -> line.split('=', limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()
                val id = p["id"]?.toLongOrNull()?.takeIf { it > 0 } ?: return@let null
                Profile(BlocksProfile.clean(p["name"].orEmpty()), if (p["voice"] == "m") "m" else "f", id, notebook,
                    VoicePlayerWords.parse(p["words"].orEmpty()).joinToString(","))
            }
            return Read(worlds, profile)
        } finally {
            work.deleteRecursively()
        }
    }

    /** Copies [input] to [out], at most [room] bytes (more: not a file to take). Returns how many. */
    private fun copyCapped(input: InputStream, out: OutputStream, room: Long): Long {
        val buf = ByteArray(64 * 1024)
        var total = 0L
        while (true) {
            val n = input.read(buf)
            if (n < 0) break
            total += n
            require(total <= room) { "too big" }
            out.write(buf, 0, n)
        }
        return total
    }
}
