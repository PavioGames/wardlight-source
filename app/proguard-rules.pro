# Project-specific R8 rules. JNI entry points of libblocks.so are kept by name.
-keep class io.github.paviogames.wardlight.NativeGame { native <methods>; }

# The game's own recognizer (VoskVoice.kt): Vosk reaches libvosk.so through JNA, which finds classes and fields by name.
-keep class com.sun.jna.** { *; }
-keepclassmembers class * extends com.sun.jna.** { public *; }
-keep class org.vosk.** { *; }
-dontwarn java.awt.**

# The residents' voice (PiperVoice.kt): sherpa-onnx's native side reads its config classes' fields by name.
-keep class com.k2fsa.sherpa.onnx.** { *; }
