# IPA trial-and-error learner (experiment)

`ipa_learner.py` tries to learn which Formant sound a rendered sound matches, using only trial and error. It uses Python's standard library, renders through the `formant` CLI, and is seeded.

```sh
python3 examples/learner/ipa_learner.py            # needs build/formant
```

Renders go to `examples/out/learner/` (gitignored).

## What it does

- Candidates: Formant's 40 vowel and consonant sounds, rendered with the neutral voice.
- Targets: the same 40 sounds in other voices. Training uses alto, bass and child; evaluation uses robot and whisper, which the learner never trains on.
- Policy: one hidden tanh layer over a 32-band log-spectrum, with a softmax over the 40 candidates.
- Trial: the policy samples a candidate. Reward is that candidate's cosine similarity to the target spectrum, z-scored across all candidates for the target, minus a running baseline. REINFORCE updates the weights.
- The labels are not used for training. They score the evaluation only.

## Result (seed 1, 60 epochs)

| | Train voices | Unseen voices |
| --- | --- | --- |
| Chance | 0.025 | 0.025 |
| Nearest-neighbour on the same spectra (reference) | 0.267 | 0.225 |
| Learned policy | 0.058 | 0.037 |

The learner does not learn to identify the sounds. Its reward rises from about 0 to about 1.1 (a z-score), so it does learn to pick spectrally similar candidates, but those are not the right symbols.

## Why it fails

The 32-band spectrum does not separate the symbols. Even direct nearest-neighbour matching only reaches 22.5%, and the reward is maximised by picking the spectrally closest sound, which is often a different symbol. Two things I tried did not help:

- An earlier reward (raw cosine) collapsed to one generic candidate. Z-scoring fixed that, but accuracy stayed at chance.
- Adding duration, loudness, zero-crossing rate and a voicing proxy made the nearest-neighbour reference worse (7.5%), because those values are not normalised and dominate the cosine. I reverted them rather than tune until the numbers looked better.

## What would be needed for a real attempt

- A time-varying representation (a spectrogram or formant tracks), since many consonants differ mainly in their onsets and bursts.
- Normalised temporal features, if they are added back.
- A reward that compares the candidate's rendered audio with the target over time, not one spectrum per sound.
- A claim scoped to Formant's own 40 sounds. This does not learn IPA in general.
