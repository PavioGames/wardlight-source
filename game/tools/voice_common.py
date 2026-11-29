#!/usr/bin/env python3
"""Makes the common words of Portuguese that the app's speech recognizer
listens for besides the game's own phrases (VoskVoice.kt, VoiceGrammar):
app/src/main/assets/voice/common-pt.txt.

The words are the most frequent of Brazilian Portuguese film subtitles, by
Hermit Dave's FrequencyWords (https://github.com/hermitdave/FrequencyWords,
content under CC BY-SA 4.0), at a fixed commit and checked by its SHA-256;
kept only when the recognizer's model knows them, without a few swear words
and foreign ones, the first WORDS of them. The list made is under the same
license (game/third_party/README.md).

Why so few: the recognizer, held to a list, weighs every word in it the
same; with about 600 common words beside the game's phrases it hears half
the words of everyday sentences it missed and stays about as fast (1.5
times as long as the phrases alone, a fifth of the speech's own length on a
low-end phone); with 2000 or more it hears no better and the game's phrases
worse, and grows slower.

Needs python3 with vosk (pip install vosk) and the recognizer's Portuguese
model unpacked (vosk-model-small-pt-0.3, as the app gets it).

    python3 game/tools/voice_common.py <vosk-model-small-pt-0.3> [out.txt]
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import urllib.request

SOURCE = ("https://raw.githubusercontent.com/hermitdave/FrequencyWords/525f9b560de45753a5ea01069454e72e9aa541c6/"
          "content/2018/pt_br/pt_br_50k.txt")
SOURCE_SHA = "a61d6f2ede97c5daad5fb3907b72a228f0aff12668be6d24da590d20804fa611"
WORDS = 600
LEFT_OUT = {"merda", "porra", "idiota", "droga", "diabos", "caralho", "puta", "foda", "bosta", "cacete", "the", "john", "you", "okay"}
HEADER = """# The common words of Portuguese the speech recognizer listens for (VoskVoice.kt).
# Made by game/tools/voice_common.py from FrequencyWords by Hermit Dave
# (https://github.com/hermitdave/FrequencyWords, CC BY-SA 4.0); this list is
# under CC BY-SA 4.0 too.
"""


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    model = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) == 3 else os.path.join(os.path.dirname(__file__), "../../app/src/main/assets/voice/common-pt.txt")
    data = urllib.request.urlopen(SOURCE).read()
    got = hashlib.sha256(data).hexdigest()
    if got != SOURCE_SHA:
        sys.exit(f"{SOURCE}: SHA-256 {got}, not {SOURCE_SHA}")
    words = []
    for line in data.decode("utf-8").splitlines():
        w = re.sub(r"[^a-zà-ÿç']", "", line.split()[0].lower()) if line.strip() else ""
        if w and (len(w) > 1 or w in "aeoé") and w not in LEFT_OUT and w not in words:
            words.append(w)
        if len(words) >= 3 * WORDS:
            break
    # Which the model knows: Vosk logs each word of a list it does not have.
    code = ("import json, sys, vosk\nvosk.SetLogLevel(0)\n"
            "vosk.KaldiRecognizer(vosk.Model(sys.argv[1]), 16000, json.dumps(json.load(sys.stdin) + ['[unk]']))\n")
    run = subprocess.run([sys.executable, "-c", code, model], input=json.dumps(words), capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(run.stderr[-2000:])
    missing = set(re.findall(r"Ignoring word missing in vocabulary: '([^']*)'", run.stderr))
    kept = [w for w in words if w not in missing][:WORDS]
    if len(kept) < WORDS:
        sys.exit(f"only {len(kept)} words the model knows")
    text = HEADER + "\n".join(kept) + "\n"
    open(out, "w", encoding="utf-8").write(text)
    print(f"{out}: {len(kept)} words, SHA-256 {hashlib.sha256(text.encode()).hexdigest()}")


if __name__ == "__main__":
    main()
