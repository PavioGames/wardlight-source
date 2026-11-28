#!/usr/bin/env python3
"""Makes the residents' voice package: one zip
the app gets once, like the recognizer's model (PiperVoice.kt), with

- the Piper voice pt_BR-cadu-medium (rhasspy/piper-voices on Hugging Face,
  the one retrained in November 2026 from the rdh base: its dataset and the
  base are both CC0; the repository is MIT), with the metadata the app's
  speech engine (sherpa-onnx) reads, and its weights in 8 bits (a third of
  the size, nearly the same voice);
- tokens.txt, the voice's phonemes (one character each: sherpa-onnx reads
  no clusters of two, which the voice then hears as two);
- espeak-ng-data with only what Portuguese needs (espeak-ng, GPL-3.0),
  from the copy sherpa-onnx's maintainer keeps beside his voices, which is
  the version its library reads;
- MODEL_CARD and LICENSES.txt.

Everything is taken at a fixed revision and checked by its SHA-256; the zip
has its entries in order with a fixed date, so the same inputs make the same
file. The 8-bit weights depend on the onnx and onnxruntime used (another
onnxruntime makes a zip a byte off), so the script runs
only with the versions that made the published package, 13928374 bytes,
SHA-256 97e1d0a2... (checked again on 29/11):

    pip install onnx==1.23.2 onnxruntime==1.29.0

    python3 game/tools/piper_pack.py <out.zip>
"""
import hashlib
import io
import json
import os
import sys
import tempfile
import urllib.request
import zipfile

# What made the published package (PiperVoice.kt checks its SHA-256).
NEEDS = {"onnx": "1.23.2", "onnxruntime": "1.29.0"}
VOICES = "https://huggingface.co/rhasspy/piper-voices/resolve/5ec43b186ef915a195d3ddbcfd9916e76c503c3f/pt/pt_BR/cadu/medium/"
ESPEAK = "https://huggingface.co/csukuangfj/vits-piper-pt_BR-cadu-medium-int8/resolve/90ea5dc199ea454ea65a559be89d734672c479a9/"
INPUTS = {
    VOICES + "pt_BR-cadu-medium.onnx": "d5a662e3f606d5a49dd29ba9ce90c304ae45dd9543f8b0c773bcb0de282499de",
    VOICES + "pt_BR-cadu-medium.onnx.json": "28c27ae86debf5e304176c5be533bbb3a483e456f42272eeb7dbfede48dae741",
    VOICES + "MODEL_CARD": "ccd97b4369f50e6fba3a4fb730643ef2675f87b43c5d22298404c58f8204a375",
}
# Only what Portuguese needs of espeak-ng-data (the rest is other languages' dictionaries).
ESPEAK_FILES = {
    "espeak-ng-data/intonations": "3f8af65fd3eda9759a10f021d61361c120871f463515229c925995c7f90918cc",
    "espeak-ng-data/phondata": "4e0288957874029a8c3c9f41a8f517ad4bf18127046decbdd4b9d1d6807ce3a3",
    "espeak-ng-data/phonindex": "3ca7b8fa3b42624e4b0f152707e7a39245fce569aa99ea47c055d9e622fcf0c4",
    "espeak-ng-data/phontab": "886f3fa402cb0ba73d483aa8ad000af47a6b7cc06293c75a97913fba68a530f6",
    "espeak-ng-data/pt_dict": "7e8398f15fa4a21db39a213381f28ec0d302b22663c644e865abb61a09c1b004",
    "espeak-ng-data/lang/roa/pt": "a44060072f790e41912c57b7d52f7b6438c4383e0dabdb052f6fdb7aacc23493",
    "espeak-ng-data/lang/roa/pt-BR": "84dd4e34c970fadbe32211eadecfdfaab52432479c0911e43300da88a33398ba",
}
LICENSES = """The residents' voice package of Wardlight (game/tools/piper_pack.py).

pt_BR-cadu-medium.onnx, tokens.txt, MODEL_CARD
  Piper voice "cadu" (medium), from https://huggingface.co/rhasspy/piper-voices
  (revision 5ec43b186ef915a195d3ddbcfd9916e76c503c3f; the repository is under
  the MIT license). Trained on the cadu dataset (CC0,
  https://github.com/OHF-Voice/voice-datasets) from the rdh base model (CC0).
  Changed here: metadata for sherpa-onnx added, weights quantized to 8 bits,
  the phoneme list written as tokens.txt.

espeak-ng-data/
  espeak-ng (https://github.com/espeak-ng/espeak-ng), GPL-3.0-or-later: the
  files Portuguese needs, as kept with sherpa-onnx's voices by its maintainer
  (https://huggingface.co/csukuangfj/vits-piper-pt_BR-cadu-medium-int8,
  revision 90ea5dc199ea454ea65a559be89d734672c479a9). Its source is at the
  address above.
"""


def fetch(url, sha):
    data = urllib.request.urlopen(url).read()
    got = hashlib.sha256(data).hexdigest()
    if got != sha:
        sys.exit(f"{url}: SHA-256 {got}, not {sha}")
    return data


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    import onnx
    import onnxruntime
    from onnxruntime.quantization import QuantType, quantize_dynamic

    have = {"onnx": onnx.__version__, "onnxruntime": onnxruntime.__version__}
    if have != NEEDS:
        sys.exit(f"needs {NEEDS}, has {have}: pip install " + " ".join(f"{k}=={v}" for k, v in NEEDS.items()))

    files = {}
    model, config, card = (fetch(url, sha) for url, sha in INPUTS.items())
    cfg = json.loads(config)
    files["tokens.txt"] = "".join(f"{t} {ids[0]}\n" for t, ids in cfg["phoneme_id_map"].items() if len(t) == 1).encode()
    files["MODEL_CARD"] = card
    files["LICENSES.txt"] = LICENSES.encode()
    for name, sha in ESPEAK_FILES.items():
        files[name] = fetch(ESPEAK + name, sha)
    m = onnx.load_from_string(model)
    meta = {"model_type": "vits", "comment": "piper", "language": "Portuguese", "voice": cfg["espeak"]["voice"],
            "version": "1", "has_espeak": "1", "has_g2pw": "0", "n_speakers": str(cfg["num_speakers"]),
            "sample_rate": str(cfg["audio"]["sample_rate"])}
    del m.metadata_props[:]
    for k, v in meta.items():
        p = m.metadata_props.add()
        p.key, p.value = k, v
    with tempfile.TemporaryDirectory() as tmp:
        plain, small = os.path.join(tmp, "plain.onnx"), os.path.join(tmp, "small.onnx")
        onnx.save(m, plain)
        quantize_dynamic(plain, small, weight_type=QuantType.QUInt8)
        files["pt_BR-cadu-medium.onnx"] = open(small, "rb").read()
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(files):
            info = zipfile.ZipInfo("wardlight-voice-pt/" + name, date_time=(2026, 11, 27, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, files[name])
    open(sys.argv[1], "wb").write(out.getvalue())
    print(f"{sys.argv[1]}: {len(out.getvalue())} bytes, SHA-256 {hashlib.sha256(out.getvalue()).hexdigest()}")


if __name__ == "__main__":
    main()
