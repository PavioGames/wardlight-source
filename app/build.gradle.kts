import java.util.Properties

// Wardlight, the Android app: the game in C (../game) built natively
// into libblocks.so, with the worlds screen, the profile and, for worlds
// without mods, the app's own game screens around it.
plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
}

// The commit an APK was built from, shown in reports so a report can be
// matched to the code. "unknown" outside a git checkout.
val gitCommit: String = runCatching {
    providers.exec {
        commandLine("git", "rev-parse", "--short=8", "HEAD")
        isIgnoreExitValue = true
    }.standardOutput.asText.get().trim()
}.getOrNull()?.takeIf { it.isNotEmpty() } ?: "unknown"

android {
    namespace = "io.github.paviogames.wardlight"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "io.github.paviogames.wardlight"
        minSdk = 28
        targetSdk = 36
        // The update number (updates/patches/NN.md): versionCode NN, versionName 0.NN.
        versionCode = 25
        versionName = "0.25"
        buildConfigField("String", "GIT_COMMIT", "\"$gitCommit\"")

        // arm64-v8a is the real target; x86_64 runs on desktop emulators.
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
    }

    signingConfigs {
        // A fixed debug key shared by everyone, so test APKs from any machine
        // install as updates of each other. It is public and only for debug
        // builds: releases are signed with a private key that is never
        // committed.
        // The open repository leaves this key out (whoever has it could make an APK that installs over
        // a tester's): there, debug builds use the machine's own debug key.
        if (file("debug.keystore").isFile) {
            getByName("debug") {
                storeFile = file("debug.keystore")
                storePassword = "android"
                keyAlias = "androiddebugkey"
                keyPassword = "android"
            }
        }
        // The release key stays out of the repository: keystore.properties
        // (ignored by git) names its file and passwords. Without it, release
        // builds come out unsigned. See "Release signing" in README.md.
        val keys = rootProject.file("keystore.properties")
        if (keys.exists()) {
            val p = Properties().apply { keys.inputStream().use { stream -> load(stream) } }
            create("release") {
                storeFile = rootProject.file(p.getProperty("storeFile"))
                storePassword = p.getProperty("storePassword")
                keyAlias = p.getProperty("keyAlias")
                keyPassword = p.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        release {
            // Without the release key, a release build is signed with the shared debug key, so
            // it installs over the test APKs. Test APKs for the phone are release builds: a debug
            // build runs the app's Kotlin (Compose) many times slower, and on the M12 that held the
            // main thread for 100-2400 ms and made the camera move in jerks (update 24).
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    packaging {
        jniLibs {
            // Compressed in the APK (the author, 27/11): the download goes from ~42 MB to ~22 MB; the libraries are
            // unpacked at install, so the app takes a little more room once installed.
            useLegacyPackaging = true
            // The game's own recognizer only for phones (arm64): on an x86_64 emulator it is not there, and the
            // voice button needs the phone's (VoskVoice.kt). It saves almost 10 MB of the APK.
            excludes += "lib/x86_64/libvosk.so"
            // The residents' voice the same way (PiperVoice.kt), and only the library it speaks through: sherpa-onnx's
            // C and C++ ones are for apps without Java.
            excludes += listOf("lib/x86_64/libsherpa-onnx-jni.so", "lib/x86_64/libonnxruntime.so")
            excludes += listOf("lib/*/libsherpa-onnx-c-api.so", "lib/*/libsherpa-onnx-cxx-api.so")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }
}

/**
 * The game's sound files (../assets/audio, see its README) go into the
 * APK's assets as blocks-media/; only the Ogg files, not the notes beside
 * them. BlocksMedia copies them where the game reads them.
 */
abstract class PackBlocksMediaTask : DefaultTask() {
    @get:InputDirectory
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val audioDir: DirectoryProperty

    @get:OutputDirectory
    abstract val assetsDir: DirectoryProperty

    @get:Inject
    abstract val files: FileSystemOperations

    @TaskAction
    fun pack() {
        files.sync {
            from(audioDir) { include("**/*.ogg") }
            into(assetsDir.dir("blocks-media"))
        }
    }
}

val packBlocksMedia = tasks.register<PackBlocksMediaTask>("packBlocksMedia") {
    audioDir.set(rootProject.layout.projectDirectory.dir("assets/audio"))
}

androidComponents {
    onVariants { variant ->
        // The open repository (code only) has no sound files: the APK goes without them.
        if (rootProject.file("assets/audio").isDirectory) {
            variant.sources.assets?.addGeneratedSourceDirectory(packBlocksMedia, PackBlocksMediaTask::assetsDir)
        }
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.vosk.android) { artifact { type = "aar" } }
    implementation(libs.jna) { artifact { type = "aar" } }
    implementation(libs.sherpa.onnx) { artifact { type = "aar" } }
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.material3)

    testImplementation(libs.junit)
}
