#!/usr/bin/env python3
"""Objective checks on the rendered examples (standard library only).

Listening is the real test; this script only catches what can be measured:
  - each WAV has audio (not silent) and is not clipped
  - re-rendering a sample of examples gives byte-identical files (determinism)

    python3 examples/check_examples.py [--formant build/formant]
"""
import argparse
import filecmp
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))
OUT = os.path.join(HERE, "out")
# Re-render these with the same arguments render_examples.sh used.
DETERMINISM_SAMPLES = {
    "hello": ["--text", "Hello, world."],
    "vowels": ["--phonemes", "[ee i e a aa or oo]"],
    "lang-it": ["--lang", "it", "--text", "Sono le 14:30 e costa 12 euro, il 15/03/2026."],
}


def stats(path):
    with wave.open(path) as w:
        n, rate, width = w.getnframes(), w.getframerate(), w.getsampwidth()
        raw = w.readframes(n)
    values = struct.unpack("<%dh" % n, raw)
    peak = max(abs(v) for v in values) / 32768.0
    clipped = sum(1 for v in values if abs(v) >= 32760) / max(1, n)
    return n / rate, peak, clipped


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--formant", default=os.path.join(ROOT, "build", "formant"))
    args = parser.parse_args()
    failures = []
    files = []
    for dirpath, _, names in os.walk(OUT):
        files += [os.path.join(dirpath, n) for n in names if n.endswith(".wav")]
    for path in sorted(files):
        duration, peak, clipped = stats(path)
        name = os.path.relpath(path, OUT)
        if peak < 0.05:
            failures.append(f"{name}: near silent (peak {peak:.3f})")
        if clipped > 0.001:
            failures.append(f"{name}: clipped ({clipped:.2%} of samples)")
    print(f"checked {len(files)} files for level and clipping")
    with tempfile.TemporaryDirectory() as tmp:
        for name, extra in DETERMINISM_SAMPLES.items():
            first = os.path.join(tmp, name + "-a.wav")
            second = os.path.join(tmp, name + "-b.wav")
            for target in (first, second):
                subprocess.run([args.formant, *extra, "--output", target],
                               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            same = filecmp.cmp(first, second, shallow=False)
            print(f"determinism {name}: {'identical' if same else 'DIFFERENT'} "
                  f"(sha256 {hashlib.sha256(open(first, 'rb').read()).hexdigest()[:12]})")
            if not same:
                failures.append(f"{name}: two renders differ")
    for failure in failures:
        print("FAIL", failure)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
