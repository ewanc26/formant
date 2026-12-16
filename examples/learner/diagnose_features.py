#!/usr/bin/env python3
"""Diagnostic: can the learner's features tell the sounds apart?

For every target (voice, symbol), compare its feature vector with the neutral
candidate for the same symbol and with the candidates for other symbols.
If a sound's own candidate is not clearly closer than the rest, no policy on
these features can identify it.
"""
import os
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ipa_learner as L  # noqa: E402

formant = os.path.join(L.ROOT, "build", "formant")
out = os.path.join(L.ROOT, "examples", "out", "learner")
cands = [L.features(L.read_wav(L.render(formant, os.path.join(out, "candidates"), "neutral", s)))
         for s in L.SYMBOLS]
rows = []
for voice in L.TRAIN_VOICES + L.TEST_VOICES:
    for i, s in enumerate(L.SYMBOLS):
        f = L.features(L.read_wav(L.render(formant, os.path.join(out, "targets"), voice, s)))
        own = L.cosine(f, cands[i])
        others = [L.cosine(f, cands[j]) for j in range(len(cands)) if j != i]
        rows.append((voice, s, own, max(others), statistics.mean(others)))
own_mean = statistics.mean(r[2] for r in rows)
other_mean = statistics.mean(r[4] for r in rows)
wins = sum(1 for r in rows if r[2] > r[3])
print(f"own-symbol cosine mean {own_mean:.3f}, other-symbol mean {other_mean:.3f}")
print(f"own candidate is the single closest candidate for {wins}/{len(rows)} targets")
for voice in L.TRAIN_VOICES + L.TEST_VOICES:
    sub = [r for r in rows if r[0] == voice]
    print(f"  {voice:8s} own {statistics.mean(r[2] for r in sub):.3f}  "
          f"closest-wins {sum(1 for r in sub if r[2] > r[3])}/{len(sub)}")
