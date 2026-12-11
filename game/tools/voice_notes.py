#!/usr/bin/env python3
"""Makes the voices that read the notes found in the world and the
protagonist's spoken hints, with the residents' Piper voice (pt_BR-cadu,
the one the app speaks with) on this machine, into Ogg files the game plays:

    assets/audio/voice/note<N>_voz.ogg         each note, read aloud
    assets/audio/voice/note<N>_recorder.ogg    a recorder's note, played back
    assets/audio/voice/reunion_caio_mae_<k>.ogg the reunion at the sanctuary
    assets/audio/player/<f|m>/hint_<name>.ogg  the protagonist's hints

Each note is read in the voice of whoever wrote it: an old woman, a boy of
fifteen, a girl of seven, three neighbours on one door. Piper has one voice,
a man's; the others are made from it by the WORLD vocoder (pyworld): the
voice is split into its pitch, the shape of its mouth and its breath, and
put back together with the pitch raised or lowered, the mouth shortened (a
woman's or a child's resonances sit higher), a tremble, more breath, or
none of the voice at all (a whisper). The Altamar's notes are their
recorders, the only sound recorded in the game: a narrower band, a little
hiss, a click where the text says one. What a text puts in brackets ("[Um
clique.]", "[Fim da gravação.]") tells what is heard, and is not read.

The texts are the Portuguese ones (values-pt-rBR/strings.xml), so a change
to a note's words is followed by running this again; the game reads a note
aloud only in Portuguese. --strings=<file> reads them from another
strings.xml (a text still on its way, in another branch).

Needs python3 with sherpa-onnx, numpy and pyworld (pip install sherpa-onnx
numpy pyworld), ffmpeg with libvorbis, and the Piper voice: the model, its
tokens and espeak-ng-data, as the voice package has them (piper_pack.py),
or the full-precision model of the same revision with sherpa-onnx's
metadata, which reads a little cleaner.

    python3 game/tools/voice_notes.py [--strings=<file>] <model.onnx> <tokens.txt> <espeak-ng-data> [what...]

[what] is any of note0..note11, reunion, hints (all of them without it).
"""
import os
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from dataclasses import dataclass

import numpy as np
import pyworld
import sherpa_onnx

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
strings = os.path.join(ROOT, "app", "src", "main", "res", "values-pt-rBR", "strings.xml")
RATE = 22050  # Piper's; the game resamples to its own
FRAME_MS = 5.0


@dataclass(frozen=True)
class Voice:
    """How one person sounds, from the one voice: [semitones] of pitch over
    it, [mouth] how much higher its resonances sit (1.17 a woman's, 1.3 a
    child's), [pace] Piper's speed (above 1 faster), [tremble] how far the
    pitch shakes (a fraction, at five times a second), [breath] how much of
    the voice is air (0 to 1), [whisper] no pitch at all."""
    semitones: float = 0
    mouth: float = 1.0
    pace: float = 1.0
    tremble: float = 0
    breath: float = 0
    whisper: bool = False


# The people: the cast's ages and the protagonist's two voices.
MAN = Voice()
MAN_TIRED = Voice(semitones=-1, pace=0.92, breath=0.15)
MAN_FIFTY = Voice(semitones=-1.5, mouth=0.98, pace=1.04)
MAN_CALM = Voice(semitones=-0.5, pace=0.93)
OLD_MAN = Voice(semitones=-1, mouth=0.97, pace=0.9, tremble=0.02, breath=0.2)
OLD_WOMAN = Voice(semitones=7.5, mouth=1.12, pace=0.85, tremble=0.035, breath=0.25)
WOMAN = Voice(semitones=9.5, mouth=1.17)
YOUNG_WOMAN = Voice(semitones=10.5, mouth=1.19, pace=1.04)
BOY = Voice(semitones=3.5, mouth=1.08, pace=1.08)
GIRL = Voice(semitones=14.5, mouth=1.32, pace=0.95)
LOST = Voice(semitones=-0.5, pace=0.88, breath=0.55)  # scratched on a stone, on the other side
PLAYER = {"m": Voice(semitones=-0.5, breath=0.1), "f": Voice(semitones=9.5, mouth=1.16, breath=0.1)}


@dataclass(frozen=True)
class Note:
    voice: Voice
    # A note several people wrote on: who each line's label names (its first word).
    hands: tuple = ()
    recorder: bool = False


NOTES = {
    0: Note(MAN_TIRED),
    1: Note(OLD_WOMAN),
    2: Note(BOY),
    3: Note(MAN_FIFTY, recorder=True),  # R. Teixeira
    4: Note(OLD_MAN, hands=(("Seu", OLD_MAN), ("Bia", YOUNG_WOMAN), ("Marta", WOMAN))),
    5: Note(GIRL),
    6: Note(MAN),
    7: Note(MAN_FIFTY),
    8: Note(LOST),
    9: Note(WOMAN, recorder=True),  # the station's night shift
    10: Note(MAN_CALM, recorder=True),  # the field coordination, calm, over and over
    11: Note(MAN_FIFTY, recorder=True),  # R. Teixeira
}

REUNION = [  # the mother and Caio meeting again
    ("Caio?… Caio! Meu filho, meu filho…", WOMAN),
    ("Mãe… eu achei que… eu achei que você não ia…", BOY),
]

HINTS = {  # the protagonist, low, to themselves: (words, how)
    "cold_1": ("Tá esfriando…", {}),
    "cold_2": ("Preciso me esquentar.", {"tremble": 0.03}),
    "freezing": ("Não sinto mais os dedos.", {"tremble": 0.05}),
    "hungry": ("Preciso comer alguma coisa.", {}),
    "starving": ("Tô sem força… preciso comer.", {"pace": 0.85, "breath": 0.3}),
    "dusk": ("Vai escurecer. Melhor achar abrigo.", {}),
    "mist": ("A névoa tá vindo.", {"breath": 0.3}),
    "noc": ("Tem alguma coisa ali…", {"whisper": True}),
    "shelter": ("Aqui dentro dá pra respirar.", {"breath": 0.25}),
    "warm": ("Bem melhor.", {"pace": 0.9}),
    "tool": ("Assim não vai. Preciso de uma ferramenta.", {}),
    "note": ("Alguém deixou isso…", {}),
    "beacon": ("A névoa recuou.", {}),
    "other_side": ("Onde… onde é isso?", {"pace": 0.9}),
    "hum": ("Esse zumbido… vem dali.", {"whisper": True}),
}

PAUSE_PARAGRAPH = 0.55
PAUSE_HAND = 0.75  # another person's line on the same note
PAUSE_REUNION = 0.5
CLICK = object()  # a bracket that says a click is heard


def note_text(n):
    """Note [n]'s Portuguese text, as the screen shows it."""
    for e in ET.parse(strings).getroot():
        if e.get("name") == f"story_note_{n}_text":
            t = "".join(e.itertext())
            return t.replace("\\n", "\n").replace("\\'", "'").replace('\\"', '"')
    raise SystemExit(f"no story_note_{n}_text in {strings}")


def lines_of(note, text):
    """The note's paragraphs, each with the voice that reads it; a label
    ("Bia, embaixo:") names whose hand a line is in, and is not read. A
    paragraph in brackets is what is heard, not said: a click, or nothing."""
    out = []
    for para in (p.strip() for p in text.split("\n")):
        if not para:
            continue
        if para.startswith("[") and para.endswith("]"):
            out.append((CLICK if "clique" in para.lower() else None, note.voice, False))
            continue
        # A name in capitals (INSTITUTO ALTAMAR) is said as a word, not spelled.
        para = re.sub(r"\b[A-ZÀ-Ý]{3,}\b", lambda m: m.group(0).capitalize(), para)
        voice, hand = note.voice, False
        m = re.match(r"^([^:.!?]{1,30}):\s*(.+)$", para)
        if note.hands and m:
            first = m.group(1).split()[0].strip(",")
            for name, v in note.hands:
                if first == name:
                    voice, para, hand = v, m.group(2), True
        out.append((para, voice, hand))
    return out


class Piper:
    def __init__(self, model, tokens, data):
        vits = sherpa_onnx.OfflineTtsVitsModelConfig(model=model, tokens=tokens, data_dir=data)
        config = sherpa_onnx.OfflineTtsConfig(model=sherpa_onnx.OfflineTtsModelConfig(vits=vits, num_threads=4))
        self.tts = sherpa_onnx.OfflineTts(config)

    def say(self, text, voice):
        a = self.tts.generate(text, sid=0, speed=voice.pace)
        if a.sample_rate != RATE:
            raise SystemExit(f"the voice speaks at {a.sample_rate} Hz, not {RATE}")
        return shaped(np.array(a.samples, dtype=np.float64), voice)


def shaped(x, v):
    """[x], one person's voice made from Piper's (Voice)."""
    if v == MAN or len(x) < RATE // 10:
        return x
    f0, t = pyworld.harvest(x, RATE, frame_period=FRAME_MS)
    sp = pyworld.cheaptrick(x, f0, t, RATE)
    ap = pyworld.d4c(x, f0, t, RATE)
    f0 = f0 * 2 ** (v.semitones / 12)
    if v.tremble:
        f0 = f0 * (1 + v.tremble * np.sin(2 * np.pi * 5.0 * t))
    if v.whisper:
        f0 = np.zeros_like(f0)
    if v.mouth != 1.0:
        # The resonances higher: what was at bin k now sits at k * mouth.
        bins = np.arange(sp.shape[1])
        sp = np.array([np.interp(bins / v.mouth, bins, row) for row in sp])
    if v.breath:
        ap = np.clip(ap + v.breath * (1 - ap) * 0.6, 0, 1)
    return pyworld.synthesize(np.ascontiguousarray(f0), np.ascontiguousarray(sp), np.ascontiguousarray(ap),
                              RATE, frame_period=FRAME_MS)


def recorded(x, seed):
    """[x] as a small recorder of the Altamar plays it back: a narrow band,
    a little hiss, a speaker that rounds the loudest bits."""
    spectrum = np.fft.rfft(x)
    freq = np.fft.rfftfreq(len(x), 1 / RATE)
    band = 1 / (1 + (220 / np.maximum(freq, 1)) ** 4) / (1 + (freq / 4500) ** 4)
    y = np.fft.irfft(spectrum * band, len(x))
    y = np.tanh(1.6 * y / (np.max(np.abs(y)) + 1e-9)) / np.tanh(1.6)
    hiss = np.random.default_rng(seed).standard_normal(len(y)) * 10 ** (-46 / 20)
    return y + hiss


def silence(seconds):
    return np.zeros(int(seconds * RATE))


def even(x):
    """[x] as loud as the others: its speech at -20 dBFS, its peak under -1."""
    loud = x[np.abs(x) > 0.02 * np.max(np.abs(x))] if np.any(x) else x
    rms = np.sqrt(np.mean(loud ** 2)) if len(loud) else 1
    y = x * (10 ** (-20 / 20) / max(rms, 1e-9))
    peak = np.max(np.abs(y))
    if peak > 10 ** (-1 / 20):
        y *= 10 ** (-1 / 20) / peak
    return y


def write(x, path):
    """[x] as Ogg Vorbis, mono, at [path]."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    pcm = (np.clip(x, -1, 1) * 32767).astype("<i2").tobytes()
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", "1", "-i", "-",
                    "-map_metadata", "-1", "-c:a", "libvorbis", "-q:a", "3", path], input=pcm, check=True)
    print(f"{os.path.relpath(path, ROOT)}: {len(x) / RATE:.1f} s, {os.path.getsize(path) // 1024} KB")


def click(seed):
    """A recorder's button: a short knock that dies away."""
    n = int(0.03 * RATE)
    knock = np.random.default_rng(seed).standard_normal(n) * np.exp(-np.arange(n) / (0.004 * RATE))
    return np.concatenate([knock * 0.6, silence(0.35)])


def make_note(piper, n):
    note = NOTES[n]
    parts = []
    for k, (text, voice, hand) in enumerate(lines_of(note, note_text(n))):
        if text is None:  # a bracket with nothing heard
            continue
        if parts:
            parts.append(silence(PAUSE_HAND if hand else PAUSE_PARAGRAPH))
        parts.append(click(n * 16 + k) if text is CLICK else piper.say(text, voice))
    x = np.concatenate([silence(0.25)] + parts + [silence(0.4)])
    if note.recorder:
        x = recorded(x, n)
    name = f"note{n}_recorder.ogg" if note.recorder else f"note{n}_voz.ogg"
    write(even(x), os.path.join(ROOT, "assets", "audio", "voice", name))


def make_reunion(piper):
    for k, (text, voice) in enumerate(REUNION, 1):
        x = np.concatenate([silence(0.1), piper.say(text, voice), silence(0.2)])
        write(even(x), os.path.join(ROOT, "assets", "audio", "voice", f"reunion_caio_mae_{k}.ogg"))


def make_hints(piper):
    for who, base in PLAYER.items():
        for name, (text, how) in HINTS.items():
            voice = Voice(**{**base.__dict__, **how})
            x = np.concatenate([silence(0.08), piper.say(text, voice), silence(0.15)])
            # Said low, to themselves: a little under the notes.
            write(even(x) * 10 ** (-3 / 20), os.path.join(ROOT, "assets", "audio", "player", who, f"hint_{name}.ogg"))


def main():
    global strings
    args = [a for a in sys.argv[1:] if not a.startswith("--strings=")]
    for a in sys.argv[1:]:
        if a.startswith("--strings="):
            strings = a[len("--strings="):]
    if len(args) < 3:
        raise SystemExit(__doc__)
    piper = Piper(*args[0:3])
    what = args[3:] or [f"note{n}" for n in NOTES] + ["reunion", "hints"]
    for w in what:
        if w == "reunion":
            make_reunion(piper)
        elif w == "hints":
            make_hints(piper)
        elif w.startswith("note") and w[4:].isdigit() and int(w[4:]) in NOTES:
            make_note(piper, int(w[4:]))
        else:
            raise SystemExit(f"what is {w}?")


if __name__ == "__main__":
    main()
