"""Fetch only the three public Paraformer assets. No user audio is read."""

import hashlib
from pathlib import Path
import time
import urllib.request


ROOT = Path(__file__).resolve().parent / "models" / "streaming-paraformer"
BASE = ("https://huggingface.co/csukuangfj/sherpa-onnx-streaming-paraformer-bilingual-zh-en/"
        "resolve/8e40c43232a1c5c66c82111efc5820d3accca11b/")
ASSETS = {
    "tokens.txt": "59aba8873a2ed1e122c25fee421e25f283b63290efbde85c1f01a853d83cb6e6",
    "decoder.int8.onnx": "f3cca9f77bb9d93c8fcbfb63ae617b6b1ee96818df3aa3b151c40658fe38594f",
    "encoder.int8.onnx": "81a70226a8934e6ed92aa1d4fc486b428b5398e2f2619ed4897b7294cab90e9a",
}


def valid(path, digest):
    if not path.is_file():
        return False
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest() == digest


def verified_models():
    for name, digest in ASSETS.items():
        if not valid(ROOT / name, digest):
            raise ValueError(f"Missing or invalid M07 asset: {name}")
    return {name: ROOT / name for name in ASSETS}


def install(name, digest):
    path = ROOT / name
    if valid(path, digest):
        return
    part = ROOT / (name + ".part")
    for attempt in range(8):
        if valid(part, digest):
            break
        offset = part.stat().st_size if part.exists() else 0
        request = urllib.request.Request(BASE + name, headers={"Range": f"bytes={offset}-"})
        print(f"Downloading {name} from byte {offset}", flush=True)
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                if response.status == 206 and not response.headers.get("Content-Range", "").startswith(
                    f"bytes {offset}-"
                ):
                    raise ValueError("Unexpected download range")
                with part.open("ab" if response.status == 206 else "wb") as f:
                    while block := response.read(256 * 1024):
                        f.write(block)
        except OSError:
            if attempt == 7:
                raise
            time.sleep(2)
    if not valid(part, digest):
        raise ValueError(f"Checksum mismatch: {name}")
    part.replace(path)


if __name__ == "__main__":
    ROOT.mkdir(parents=True, exist_ok=True)
    for name, digest in ASSETS.items():
        install(name, digest)
    verified_models()
    print("M07 model checksums OK")
