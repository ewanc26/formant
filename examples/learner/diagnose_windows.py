#!/usr/bin/env python3
"""Representation test: which part of each render carries the identity?

Three representations, fixed before running:
  middle   : one 2048-sample Hann window at the centre (the learner's current choice)
  loudest  : one 2048-sample Hann window at the loudest point
  average  : the mean log-spectrum over all windows across the whole render
Score: fraction of targets whose own candidate is the single closest candidate.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ipa_learner as L  # noqa: E402


def spectrum_of(samples, start):
    seg = samples[start:start + L.FRAME]
    seg = seg + [0.0] * (L.FRAME - len(seg))
    return L.features_from_frame(seg)


def representations(samples):
    n = len(samples)
    middle = max(0, (n - L.FRAME) // 2)
    peak_index = max(range(n), key=lambda i: abs(samples[i]))
    loudest = min(max(0, peak_index - L.FRAME // 2), max(0, n - L.FRAME))
    hops = list(range(0, max(1, n - L.FRAME + 1), L.FRAME // 2))
    spectra = [spectrum_of(samples, h) for h in hops]
    dim = len(spectra[0])
    mean = [sum(s[k] for s in spectra) / len(spectra) for k in range(dim)]
    norm = math.sqrt(sum(v * v for v in mean)) or 1.0
    return {
        "middle": spectrum_of(samples, middle),
        "loudest": spectrum_of(samples, loudest),
        "average": [v / norm for v in mean],
    }


formant = os.path.join(L.ROOT, "build", "formant")
out = os.path.join(L.ROOT, "examples", "out", "learner")
cand_samples = [L.read_wav(L.render(formant, os.path.join(out, "candidates"), "neutral", s))
                for s in L.SYMBOLS]
cands = {name: [] for name in ("middle", "loudest", "average")}
for samples in cand_samples:
    for name, vec in representations(samples).items():
        cands[name].append(vec)
hits = {name: 0 for name in cands}
total = 0
for voice in L.TRAIN_VOICES + L.TEST_VOICES:
    for i, s in enumerate(L.SYMBOLS):
        samples = L.read_wav(L.render(formant, os.path.join(out, "targets"), voice, s))
        for name, vec in representations(samples).items():
            best = max(range(len(cands[name])), key=lambda k: L.cosine(vec, cands[name][k]))
            hits[name] += best == i
        total += 1
for name in hits:
    print(f"{name:8s} closest-candidate accuracy {hits[name] / total:.3f}  ({hits[name]}/{total})")
