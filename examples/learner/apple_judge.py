#!/usr/bin/env python3
"""Proxy judge for the IPA learner, backed by Apple's on-device model.

Calls the apple_judge binary (examples/learner/apple_judge/main.swift), which
uses Apple Intelligence through FoundationModels. Everything runs on this Mac.
Standard library only. Build the binary first:

    swiftc -O -parse-as-library examples/learner/apple_judge/main.swift \\
        -o examples/out/learner/apple_judge

    python3 examples/learner/apple_judge.py --ask "Say hello."
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_BINARY = os.path.join(HERE, "..", "out", "learner", "apple_judge")


def ask(prompt, binary=DEFAULT_BINARY, timeout=120):
    result = subprocess.run([binary, prompt], capture_output=True, text=True, timeout=timeout)
    if result.returncode != 0:
        raise RuntimeError(result.stderr.strip() or f"apple_judge exited {result.returncode}")
    return result.stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--ask", required=True)
    parser.add_argument("--binary", default=DEFAULT_BINARY)
    args = parser.parse_args()
    try:
        print(ask(args.ask, binary=args.binary))
    except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
        print(f"apple judge unavailable: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
