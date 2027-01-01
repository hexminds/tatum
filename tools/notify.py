#!/usr/bin/env python3

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Cross-platform audio notification cue for tatum (docs/process/notification-protocol.md).

Pure Python 3 standard library (INV-05, INV-08):
  done      rising two-tone  880 -> 1174 Hz        task finished
  attention falling three-tone 660 -> 523 -> 440 Hz waiting for input
  fail      low two-tone     330 -> 220 Hz         gate/test failed

Examples:
  python tools/notify.py --type done
  python tools/notify.py --type attention --dry-run
  python tools/notify.py --type fail --strict
"""

from __future__ import annotations

import argparse
import math
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import env_config  # noqa: F401

SAMPLE_RATE = 44100
NOTE_SECONDS = 0.16
GAP_SECONDS = 0.04
VOLUME = 0.35
FADE_SECONDS = 0.012

PATTERNS = {
    "done": [880.0, 1174.0],
    "attention": [660.0, 523.25, 440.0],
    "fail": [330.0, 220.0],
}


def tone(freq: float, seconds: float) -> list[int]:
    total = int(SAMPLE_RATE * seconds)
    fade = max(1, int(SAMPLE_RATE * FADE_SECONDS))
    samples: list[int] = []
    for i in range(total):
        envelope = 1.0
        if i < fade:
            envelope = i / fade
        elif i > total - fade:
            envelope = max(0.0, (total - i) / fade)
        value = VOLUME * envelope * math.sin(2 * math.pi * freq * i / SAMPLE_RATE)
        samples.append(int(value * 32767))
    return samples


def synth(kind: str) -> list[int]:
    gap = [0] * int(SAMPLE_RATE * GAP_SECONDS)
    out: list[int] = []
    for index, freq in enumerate(PATTERNS[kind]):
        if index:
            out.extend(gap)
        out.extend(tone(freq, NOTE_SECONDS))
    return out


def write_wav(samples: list[int], path: Path) -> None:
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(SAMPLE_RATE)
        wav.writeframes(b"".join(struct.pack("<h", s) for s in samples))


def play(path: Path) -> tuple[bool, str]:
    system = platform.system()
    try:
        if system == "Windows":
            ps = shutil.which("powershell") or shutil.which("pwsh")
            if not ps:
                return False, "powershell not found"
            cmd = [
                ps,
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                f"(New-Object Media.SoundPlayer '{path}').PlaySync()",
            ]
            proc = subprocess.run(cmd, capture_output=True, stdin=subprocess.DEVNULL, timeout=15)
            return proc.returncode == 0, f"powershell rc={proc.returncode}"
        if system == "Darwin":
            if not shutil.which("afplay"):
                return False, "afplay not found"
            proc = subprocess.run(["afplay", str(path)], capture_output=True, stdin=subprocess.DEVNULL, timeout=15)
            return proc.returncode == 0, f"afplay rc={proc.returncode}"
        for player, args in (("aplay", ["-q", str(path)]), ("paplay", [str(path)])):
            if shutil.which(player):
                proc = subprocess.run([player, *args], capture_output=True, stdin=subprocess.DEVNULL, timeout=15)
                return proc.returncode == 0, f"{player} rc={proc.returncode}"
        return False, "no audio player found (aplay/paplay)"
    except Exception as exc:
        return False, f"{type(exc).__name__}: {exc}"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Play a cross-platform notification cue.")
    parser.add_argument("--type", required=True, choices=sorted(PATTERNS), help="Cue pattern.")
    parser.add_argument("--dry-run", action="store_true", help="Synthesize only without playing.")
    parser.add_argument("--strict", action="store_true", help="Return non-zero if playback fails.")
    args = parser.parse_args(argv)

    samples = synth(args.type)
    if args.dry_run:
        print(f"[dry-run] {args.type}: {len(samples)} samples / {len(samples) / SAMPLE_RATE:.2f}s")
        return 0

    fd, name = tempfile.mkstemp(prefix="tatum-cue-", suffix=".wav")
    os.close(fd)
    wav_path = Path(name)
    try:
        write_wav(samples, wav_path)
        ok, detail = play(wav_path)
    finally:
        try:
            wav_path.unlink(missing_ok=True)
        except OSError:
            pass

    if ok:
        return 0
    print(f"\a[notify fallback] {args.type}: {detail}", file=sys.stderr)
    return 1 if args.strict else 0


if __name__ == "__main__":
    raise SystemExit(main())
