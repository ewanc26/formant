#!/usr/bin/env python3
"""Trial-and-error IPA learner for Formant (standard library only).

Task: hear a rendered sound and pick the Formant sound it matches.

- Candidates are Formant's own renders of the 40 vowel and consonant symbols,
  made once with the neutral voice. The learner's only guesses are these.
- Targets are renders of the same symbols in other voices. Training uses the
  alto, bass and child voices; evaluation uses the robot and whisper voices,
  which the learner never trains on.
- Each trial the policy samples one candidate. Reward is the candidate's cosine
  similarity to the target's log-spectral features, z-scored against all
  candidates for that target, minus a running baseline. REINFORCE updates a one-hidden-layer network. The labels
  are never read during training; they score the held-out evaluation only.

Renders go to examples/out/learner/ (gitignored). Everything is seeded.
"""
import argparse
import math
import os
import random
import struct
import subprocess
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
# The 40 vowel and consonant symbols, read from the engine. Punctuation is dropped.
SYMBOLS = [s for s in subprocess.run(
    [os.path.join(ROOT, "build", "formant"), "--list-phonemes"],
    capture_output=True, text=True, check=True).stdout.split()
    if s not in ("_", ",", ".", "?", "!")]
TRAIN_VOICES = ["alto", "bass", "child"]
TEST_VOICES = ["robot", "whisper"]
CANDIDATE_VOICE = "neutral"
BANDS = 32
FRAME = 2048


def render(formant, out_dir, voice, symbol):
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, f"{voice}-{symbol}.wav")
    if not os.path.exists(path):
        subprocess.run(
            [formant, "--voice", voice, "--phonemes", f"[{symbol}]", "--output", path],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
    return path


def read_wav(path):
    with wave.open(path) as w:
        n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
        raw = w.readframes(n)
    values = struct.unpack("<%dh" % (n * ch), raw)
    return [v / 32768.0 for v in values[::ch]]


def features(samples, sample_rate=44100):
    """Log-magnitude spectrum at BANDS log-spaced frequencies, centred and unit-normed."""
    if len(samples) < FRAME:
        samples = samples + [0.0] * (FRAME - len(samples))
    start = max(0, (len(samples) - FRAME) // 2)
    return features_from_frame(samples[start:start + FRAME], sample_rate)


def features_from_frame(frame, sample_rate=44100):
    frame = list(frame)
    window = [0.5 - 0.5 * math.cos(2 * math.pi * i / (FRAME - 1)) for i in range(FRAME)]
    frame = [s * w for s, w in zip(frame, window)]
    lo, hi = 80.0, 7000.0
    logs = []
    for b in range(BANDS):
        freq = lo * (hi / lo) ** (b / (BANDS - 1))
        coeff = 2 * math.cos(2 * math.pi * freq / sample_rate)
        s1 = s2 = 0.0
        for x in frame:
            s0 = x + coeff * s1 - s2
            s2, s1 = s1, s0
        power = s1 * s1 + s2 * s2 - coeff * s1 * s2
        logs.append(math.log(max(power, 1e-12)))
    mean = sum(logs) / len(logs)
    centred = [v - mean for v in logs]
    norm = math.sqrt(sum(v * v for v in centred)) or 1.0
    return [v / norm for v in centred]


def cosine(a, b):
    return sum(x * y for x, y in zip(a, b))


class Policy:
    """One hidden tanh layer; softmax over candidate sounds."""

    def __init__(self, rng, inputs, hidden, outputs):
        scale1 = 1.0 / math.sqrt(inputs)
        scale2 = 1.0 / math.sqrt(hidden)
        self.w1 = [[rng.uniform(-scale1, scale1) for _ in range(inputs)] for _ in range(hidden)]
        self.b1 = [0.0] * hidden
        self.w2 = [[rng.uniform(-scale2, scale2) for _ in range(hidden)] for _ in range(outputs)]
        self.b2 = [0.0] * outputs

    def forward(self, x):
        h = [math.tanh(sum(w * v for w, v in zip(row, x)) + b) for row, b in zip(self.w1, self.b1)]
        logits = [sum(w * v for w, v in zip(row, h)) + b for row, b in zip(self.w2, self.b2)]
        top = max(logits)
        exps = [math.exp(z - top) for z in logits]
        total = sum(exps)
        return h, [e / total for e in exps]

    def update(self, x, h, probs, action, advantage, lr):
        # d log p(action) / d logits = onehot - probs, scaled by advantage.
        dlogits = [(1.0 if k == action else 0.0) - p for k, p in enumerate(probs)]
        dlogits = [d * advantage for d in dlogits]
        dh = [0.0] * len(h)
        for k, d in enumerate(dlogits):
            row = self.w2[k]
            for j in range(len(h)):
                dh[j] += row[j] * d
                row[j] += lr * d * h[j]
            self.b2[k] += lr * d
        for j, row in enumerate(self.w1):
            g = dh[j] * (1.0 - h[j] * h[j])
            for i in range(len(row)):
                row[i] += lr * g * x[i]
            self.b1[j] += lr * g


def load_set(formant, out_dir, voices, candidates):
    items = []
    for voice in voices:
        for index, symbol in enumerate(SYMBOLS):
            path = render(formant, out_dir, voice, symbol)
            items.append((voice, index, features(read_wav(path))))
    return items


def evaluate(policy, items, candidate_feats):
    correct = 0
    for _, label, feat in items:
        _, probs = policy.forward(feat)
        if max(range(len(probs)), key=lambda k: probs[k]) == label:
            correct += 1
    return correct / len(items)


def nearest_neighbour(items, candidate_feats):
    """Reference: match each target to its most similar candidate directly."""
    correct = 0
    for _, label, feat in items:
        best = max(range(len(candidate_feats)), key=lambda k: cosine(feat, candidate_feats[k]))
        correct += best == label
    return correct / len(items)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--formant", default=os.path.join(ROOT, "build", "formant"))
    parser.add_argument("--out", default=os.path.join(ROOT, "examples", "out", "learner"))
    parser.add_argument("--epochs", type=int, default=60)
    parser.add_argument("--lr", type=float, default=0.05)
    parser.add_argument("--hidden", type=int, default=48)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()

    rng = random.Random(args.seed)
    cand_dir = os.path.join(args.out, "candidates")
    candidate_feats = [features(read_wav(render(args.formant, cand_dir, CANDIDATE_VOICE, s)))
                       for s in SYMBOLS]
    train = load_set(args.formant, os.path.join(args.out, "targets"), TRAIN_VOICES, candidate_feats)
    test = load_set(args.formant, os.path.join(args.out, "targets"), TEST_VOICES, candidate_feats)
    print(f"candidates {len(SYMBOLS)}, train targets {len(train)}, test targets {len(test)}")

    policy = Policy(rng, BANDS, args.hidden, len(SYMBOLS))
    baseline = 0.0
    print(f"chance accuracy {1 / len(SYMBOLS):.3f}")
    print(f"nearest-neighbour reference: train {nearest_neighbour(train, candidate_feats):.3f}"
          f", test {nearest_neighbour(test, candidate_feats):.3f}")
    print("epoch  mean_reward  train_acc  test_acc")
    for epoch in range(1, args.epochs + 1):
        order = list(range(len(train)))
        rng.shuffle(order)
        total_reward = 0.0
        for idx in order:
            _, _, feat = train[idx]
            h, probs = policy.forward(feat)
            action = rng.choices(range(len(probs)), weights=probs)[0]
            # Reward is the candidate's similarity relative to all candidates for
            # this target (z-score), so a generically similar sound earns nothing.
            sims = [cosine(feat, c) for c in candidate_feats]
            mean = sum(sims) / len(sims)
            spread = math.sqrt(sum((v - mean) ** 2 for v in sims) / len(sims)) or 1.0
            reward = (sims[action] - mean) / spread
            total_reward += reward
            advantage = reward - baseline
            baseline = 0.95 * baseline + 0.05 * reward
            policy.update(feat, h, probs, action, advantage, args.lr)
        if epoch % 10 == 0 or epoch == 1:
            print(f"{epoch:5d}  {total_reward / len(train):11.4f}  "
                  f"{evaluate(policy, train, candidate_feats):9.3f}  "
                  f"{evaluate(policy, test, candidate_feats):8.3f}")
    print(f"final test accuracy (unseen voices): {evaluate(policy, test, candidate_feats):.3f}")


if __name__ == "__main__":
    sys.exit(main())
