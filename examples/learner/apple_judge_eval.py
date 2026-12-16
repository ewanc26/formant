#!/usr/bin/env python3
"""Does the Apple Intelligence judge add anything? Tested on held-out labels.

For each held-out target (robot and whisper voices, never trained on):
  - evidence: the three strongest spectral peaks (Hz) and the spectral centroid
  - prompt: the 40 symbols and the evidence; the judge replies with one symbol
  - control: the same prompt with no evidence, so the judge can only guess
Scored against the true labels. Chance is 1/40.
"""
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ipa_learner as L  # noqa: E402
import apple_judge  # noqa: E402

FRAME_RATE = 44100
EDGES = [L.lo * (L.hi / L.lo) ** (b / (L.BANDS - 1)) for b in range(L.BANDS)] if hasattr(L, "lo") else None


def band_freqs():
    lo, hi = 80.0, 7000.0
    return [lo * (hi / lo) ** (b / (L.BANDS - 1)) for b in range(L.BANDS)]


def evidence(samples):
    feats = L.features(samples)
    freqs = band_freqs()
    order = sorted(range(L.BANDS), key=lambda b: feats[b], reverse=True)[:3]
    peaks = ", ".join(f"{freqs[b]:.0f} Hz" for b in order)
    weights = [max(f, 0.0) for f in feats]
    total = sum(weights) or 1.0
    centroid = sum(w * f for w, f in zip(weights, freqs)) / total
    return f"strongest spectral bands at {peaks}; spectral centroid about {centroid:.0f} Hz"


REFUSED = "refused"


def ask(symbols, extra):
    prompt = ("You are identifying one speech sound from a list of candidate phoneme "
              "symbols.\nCandidates: " + " ".join(symbols) + "\n" + extra +
              "\nReply with exactly one candidate symbol from the list and nothing else.")
    try:
        return apple_judge.ask(prompt)
    except RuntimeError as error:
        # The on-device safety filter can refuse a prompt; count that as no answer.
        return REFUSED if "unsafe" in str(error) else ""


def parse(reply, symbols):
    tokens = re.findall(r"[a-z]+", reply.lower())
    for token in tokens:
        if token in symbols:
            return token
    return None


def main():
    formant = os.path.join(L.ROOT, "build", "formant")
    out = os.path.join(L.ROOT, "examples", "out", "learner")
    symbols = L.SYMBOLS
    rows = []
    for voice in L.TEST_VOICES:
        for symbol in symbols:
            path = L.render(formant, os.path.join(out, "targets"), voice, symbol)
            samples = L.read_wav(path)
            with_ev = parse(ask(symbols, "Evidence: " + evidence(samples)), symbols)
            without = parse(ask(symbols, "Evidence: none provided."), symbols)
            rows.append((voice, symbol, with_ev, without))
            print(f"{voice:8s} true {symbol:4s} judge+evidence {str(with_ev):5s} control {str(without)}",
                  flush=True)
    n = len(rows)
    acc_ev = sum(1 for r in rows if r[2] == r[1]) / n
    acc_ctl = sum(1 for r in rows if r[3] == r[1]) / n
    unparsed = sum(1 for r in rows if r[2] is None)
    control_unparsed = sum(1 for r in rows if r[3] is None)
    print(f"\nheld-out targets {n}, chance {1 / len(symbols):.3f}")
    print(f"judge with evidence accuracy {acc_ev:.3f}  (no usable symbol in reply: {unparsed})")
    print(f"judge control accuracy       {acc_ctl:.3f}  (no usable symbol in reply: {control_unparsed})")


if __name__ == "__main__":
    sys.exit(main())
