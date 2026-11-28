package io.github.paviogames.wardlight

import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.zip.ZipInputStream

/**
 * A world's mods (game/mods.c): one folder each in <save>.mods/,
 * which the game reads when the world starts. Added from a .zip file.
 * With [TEXTURES_SUFFIX], the world's texture packs (game/texpacks.c), in
 * <save>.textures/, added the same way: pictures only, which the game
 * reads as pictures and nothing else.
 */
class BlocksMods(private val world: BlocksWorld, private val suffix: String = SUFFIX) {
    val directory: File get() = File(world.saveFile.path + suffix)

    /** The mods' folder names, in the order the game loads them. */
    fun list(): List<String> =
        directory.listFiles()?.filter { it.isDirectory && !it.name.startsWith(".") }?.map { it.name }?.sorted().orEmpty()

    /**
     * Unpacks a mod from [zip]: its files at the top of the archive, or in
     * one folder there. Returns the mod's name. Entries that would land
     * outside the mod's folder, and archives too large, are refused.
     */
    fun add(zip: InputStream, fallbackName: String): String {
        val staging = File(directory, ".adding")
        staging.deleteRecursively()
        staging.mkdirs()
        try {
            var total = 0L
            var entries = 0
            ZipInputStream(zip.buffered()).use { input ->
                while (true) {
                    val entry = input.nextEntry ?: break
                    if (++entries > MAX_ENTRIES) throw IOException("too many files in the mod")
                    val target = File(staging, entry.name)
                    if (!target.canonicalPath.startsWith(staging.canonicalPath + File.separator)) {
                        throw IOException("a file in the mod points outside it: ${entry.name}")
                    }
                    if (entry.isDirectory) {
                        target.mkdirs()
                        continue
                    }
                    target.parentFile?.mkdirs()
                    target.outputStream().use { out ->
                        val buffer = ByteArray(16 * 1024)
                        while (true) {
                            val n = input.read(buffer)
                            if (n < 0) break
                            total += n
                            if (total > MAX_BYTES) throw IOException("the mod is larger than ${MAX_BYTES / (1 shl 20)} MB")
                            out.write(buffer, 0, n)
                        }
                    }
                }
            }
            // A single folder at the top is the mod itself.
            val top = staging.listFiles().orEmpty().filter { !it.name.startsWith(".") && it.name != "__MACOSX" }
            val root = top.singleOrNull()?.takeIf { it.isDirectory } ?: staging
            val name = cleanName(if (root == staging) fallbackName else root.name)
            val target = File(directory, name)
            target.deleteRecursively()
            if (!root.renameTo(target)) throw IOException("could not put the mod in place")
            return name
        } finally {
            staging.deleteRecursively()
        }
    }

    /** A texture pack's name as its pack.txt gives it, else its folder's. */
    fun packName(folder: String): String =
        runCatching {
            File(File(directory, folder), "pack.txt").readLines().firstNotNullOfOrNull { line ->
                line.substringAfter("=", "").trim().takeIf { line.substringBefore("=").trim() == "name" && it.isNotEmpty() }
            }
        }.getOrNull()?.filter { it >= ' ' }?.take(48) ?: folder

    /**
     * Whether the world's mods want their things in the app's own screens:
     * each one's pack.txt says `screens = app`. Any mod that does not keeps
     * the game's own screens for the world (the default, [list] not empty).
     */
    fun wantsAppScreens(): Boolean {
        val mods = list()
        return mods.isNotEmpty() && mods.all { folder ->
            runCatching {
                File(File(directory, folder), "pack.txt").readLines().any { line ->
                    line.substringBefore("=").trim() == "screens" && line.substringAfter("=", "").trim() == "app"
                }
            }.getOrDefault(false)
        }
    }

    fun remove(name: String) {
        if (name.isEmpty() || name.startsWith(".") || name.contains('/')) return
        File(directory, name).deleteRecursively()
    }

    companion object {
        const val SUFFIX = ".mods"
        const val TEXTURES_SUFFIX = ".textures"
        private const val MAX_BYTES = 64L shl 20
        private const val MAX_ENTRIES = 2000

        /** A folder name from a file name: letters, digits, "-" and "_" only. */
        fun cleanName(name: String): String =
            name.removeSuffix(".zip").replace(Regex("[^A-Za-z0-9_-]"), "_").trim('_').take(48).ifEmpty { "mod" }
    }
}
