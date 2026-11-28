pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
        // sherpa-onnx, the residents' voice engine (PiperVoice.kt, Apache-2.0): its maintainer's builds for Android,
        // on Hugging Face (game/third_party/README.md, with the AAR's SHA-256); only this one module comes from here.
        ivy {
            url = uri("https://huggingface.co/csukuangfj/sherpa-onnx-libs/resolve/main/android/aar")
            patternLayout { artifact("[module]-[revision].[ext]") }
            metadataSources { artifact() }
            content { includeModule("com.k2fsa.sherpa.onnx", "sherpa-onnx") }
        }
    }
}

rootProject.name = "wardlight"

include(":app")
