"""Generate the fixed Chinese voice greeting as 16 kHz mono PCM C++ data."""

import argparse
import asyncio
import struct
import subprocess
import tempfile
from pathlib import Path

import edge_tts


ROOT = Path(__file__).resolve().parents[1]
TEXT = "你好，Jared，我是你的小智"
VOICE = "zh-CN-XiaoxiaoNeural"


async def synthesize(target: Path):
    await edge_tts.Communicate(TEXT, VOICE).save(str(target))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="cybertrack-tts-") as directory:
        temporary = Path(directory)
        mp3_path = temporary / "greeting.mp3"
        pcm_path = temporary / "greeting.pcm"
        asyncio.run(synthesize(mp3_path))
        subprocess.run(
            [args.ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
             "-i", str(mp3_path), "-ac", "1", "-ar", "16000",
             "-sample_fmt", "s16", "-f", "s16le", str(pcm_path)],
            check=True,
        )
        pcm = pcm_path.read_bytes()

    if len(pcm) < 2 or len(pcm) % 2:
        raise RuntimeError("FFmpeg did not produce valid signed 16-bit PCM")
    samples = struct.unpack("<" + "h" * (len(pcm) // 2), pcm)
    header = ROOT / "lib" / "audio_output" / "src" / "GreetingAudio.h"
    source = ROOT / "src" / "generated_greeting.cpp"
    header.write_text(
        "#pragma once\n#include <stdint.h>\nnamespace cybertrack {\n"
        "extern const int16_t kGreetingPcm[];\n"
        "extern const uint32_t kGreetingPcmCount;\n"
        "constexpr uint32_t kGreetingSampleRate = 16000;\n}\n",
        encoding="ascii",
    )
    with source.open("w", encoding="ascii", newline="\n") as output:
        output.write('#include "GreetingAudio.h"\nnamespace cybertrack {\n')
        output.write("const int16_t kGreetingPcm[] = {\n")
        for offset in range(0, len(samples), 16):
            output.write("  " + ", ".join(map(str, samples[offset:offset + 16])) + ",\n")
        output.write("};\n")
        output.write(f"const uint32_t kGreetingPcmCount = {len(samples)};\n")
        output.write("}\n")
    print(f"Generated {len(samples)} samples ({len(pcm) / 32000:.2f} sec) in {source}")


if __name__ == "__main__":
    main()
