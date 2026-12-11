# Third-party code

Code from other projects, kept as it came. Each entry names where it came
from and its license, which must be compatible with GPL-3.0.

| File | What | Source | License |
|---|---|---|---|
| `stb_vorbis.c` | Ogg Vorbis decoder, v1.22 | https://github.com/nothings/stb (by Sean Barrett) | MIT or public domain (Unlicense), the reader's choice; text at the end of the file. Both are compatible with GPL-3.0. |
| `stb_image.h` | PNG decoder for the mods' textures, v2.30 | https://github.com/nothings/stb (by Sean Barrett) | MIT or public domain (Unlicense), the reader's choice; text at the end of the file. |
| `stb_truetype.h` | TrueType font reader and rasterizer, v1.28, for the letters of the game's own screens (`screens.c`) | https://github.com/nothings/stb (by Sean Barrett) | MIT or public domain (Unlicense), the reader's choice; text at the end of the file. |
| `font8x8/` | 8x8 bitmap font (Basic Latin and Latin-1) for the game's own screens, used when the TrueType font cannot be made ready | https://github.com/dhepper/font8x8 (by Daniel Hepper, from IBM's public domain VGA fonts) | Public domain; see its README. |
| `lua/`, `lua_one.c` | Lua 5.4.7, for mods' scripts (only the base, table, string, math, utf8 and coroutine libraries are built) | https://github.com/lua/lua, tag v5.4.7 (Lua.org, PUC-Rio) | MIT; text at the end of `lua/lua.h`. |
| `wasm3/`, `wasm3_one.c` | wasm3 0.5.0, a WebAssembly interpreter for mods' compiled scripts (without its WASI and libc parts) | https://github.com/wasm3/wasm3, tag v0.5.0 (Steven Massey, Volodymyr Shymanskyy) | MIT; `wasm3/LICENSE`. Changed here: `m3_Yield` (`m3_core.c`) counts steps down from `m3_steps_left` and ends the call with a trap at zero, and the `Loop` operation (`m3_exec.h`) reaches it on every turn, so a script that never returns is stopped. |
| `GL/glcorearb.h`, `KHR/khrplatform.h` | OpenGL type and name declarations, used for OpenGL and OpenGL ES 3 alike | https://github.com/KhronosGroup/OpenGL-Registry and EGL-Registry (The Khronos Group) | MIT; text at the top of each file. |

`blocks.c` includes these directly, so `build.sh` needs nothing more.

## Taken by the app's build (not kept here)

The Android app takes these from Maven Central (`gradle/libs.versions.toml`);
nothing of them is copied into this repository.

| Library | What | Source | License |
|---|---|---|---|
| `com.alphacephei:vosk-android` 0.3.47 | Vosk, the game's own speech recognizer (offline, Kaldi inside), for phones that offer apps no recognizer on the device (`VoskVoice.kt`) | https://github.com/alphacep/vosk-api (Alpha Cephei Inc) | Apache-2.0, compatible with GPL-3.0 (version 3 of the GPL takes Apache-2.0 code). |
| `com.k2fsa.sherpa.onnx:sherpa-onnx` 1.12.21 (AAR) | sherpa-onnx, the residents' voice engine: Piper voices offline (`PiperVoice.kt`); only `libsherpa-onnx-jni.so` and `libonnxruntime.so` for arm64 go in the APK | https://github.com/k2-fsa/sherpa-onnx (Fangjun Kuang and others); the AAR is its maintainer's build, from https://huggingface.co/csukuangfj/sherpa-onnx-libs (`android/aar/sherpa-onnx-1.12.21.aar`, 38723954 bytes, SHA-256 `4ce353cda9ab9e4c2e398dfd45aeb43cca1b5f97279051d354ebcdbd043e74ef`), through an Ivy repository in `settings.gradle.kts` | Apache-2.0. Inside it, ONNX Runtime (Microsoft), MIT, and the espeak-ng library (GPL-3.0-or-later, as the game is) with Piper's phonemizer (MIT). |
| `net.java.dev.jna:jna` 5.13.0 | JNA, through which Vosk reaches its native library | https://github.com/java-native-access/jna | Apache-2.0 or LGPL-2.1, the user's choice; we take it under Apache-2.0. |

The Vosk models (`vosk-model-small-pt-0.3`, `vosk-model-small-en-us-0.15`,
Alpha Cephei Inc, Apache-2.0 as https://alphacephei.com/vosk/models lists
them) are not in the APK nor here: a player gets the one for their language
in the settings, once (`VoskModels`), from our copy (the release
`pacotes-de-voz` of https://github.com/PavioGames/wardlight-mods, the zips as
they came with the Apache-2.0 text beside them) or else from that page. The
app keeps a model only if its size and SHA-256 are the published ones:

| Model | Bytes | SHA-256 |
|---|---|---|
| `vosk-model-small-pt-0.3.zip` | 32453112 | `6e1ce909032e1afa7a88e68a3d628ecafff302bdf195befab308826c395e93b7` |
| `vosk-model-small-en-us-0.15.zip` | 41205931 | `30f26242c4eb449f948e42cb302dd7a686cb29a3423a8367f99ff41780942498` |

The residents' voice package (`PiperVoices`), got the same way from the same
release (`wardlight-voice-pt-1.zip`, 13928374 bytes, SHA-256
`97e1d0a267bac5b7c0b711e75c896fc52629ecf3c6994159eed7bf86fa2049e2`), is made
by `game/tools/piper_pack.py` from fixed revisions, each file checked, and
says what is in it in its `LICENSES.txt`:

| In the package | Source | License |
|---|---|---|
| The Piper voice `pt_BR-cadu-medium` (8-bit weights, sherpa-onnx's metadata) | https://huggingface.co/rhasspy/piper-voices, revision `5ec43b18`, retrained 9/11/2026 from the `rdh` base | The repository MIT; the cadu dataset CC0 (https://github.com/OHF-Voice/voice-datasets); the `rdh` base CC0. Nothing non-commercial in its making: the older copies made from the `lessac` voice (Blizzard 2013 data, non-commercial) are not used. |
| `espeak-ng-data` (Portuguese only) | espeak-ng, as kept with sherpa-onnx's voices (https://huggingface.co/csukuangfj/vits-piper-pt_BR-cadu-medium-int8, revision `90ea5dc1`) | GPL-3.0-or-later |

The everyday words the recognizer listens for in Portuguese besides the
game's phrases (`app/src/main/assets/voice/common-pt.txt`, read by
`VoiceGrammar.common`) are made by `game/tools/voice_common.py`: the first
600 of a word frequency list, kept only when the recognizer's model knows
them and without a few swear and foreign words.

| Data | Source | License |
|---|---|---|
| `common-pt.txt` (600 words, SHA-256 `058b3663...`) | FrequencyWords by Hermit Dave, `content/2018/pt_br/pt_br_50k.txt` (from OpenSubtitles), https://github.com/hermitdave/FrequencyWords, commit `525f9b56`, SHA-256 `a61d6f2e...` | CC BY-SA 4.0 (the list made from it too, as its header says); CC BY-SA 4.0 may be taken into GPL-3.0 work. The repository's code is MIT; none of it is used. |

The voices that read the notes and say the protagonist's hints (in
`assets/`, outside the open repository) are made on a PC by
`game/tools/voice_notes.py`, with the same Piper voice; nothing of these
tools goes in the game.

| Tool | What | Source | License |
|---|---|---|---|
| `sherpa-onnx` 1.12.26 (Python) | Runs the Piper voice | https://github.com/k2-fsa/sherpa-onnx | Apache-2.0 |
| `pyworld` 0.3.5 | The WORLD vocoder (Masanori Morise), to make each person's voice from the one voice: its pitch, its resonances, its breath | https://github.com/JeremyCCHsu/Python-Wrapper-for-World-Vocoder | MIT (the wrapper); WORLD itself modified BSD |
