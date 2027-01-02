# Formant examples

Two kinds of example: audio that the engine renders, and a picture of the mouth for every sound.

For runtime game embedding (chunked streaming PCM, serialisable per-villager
profiles over a `.lang` file, and the Godot 4 `AudioStream` handoff), see
[`game_embedding/`](game_embedding/) and
[docs/game-embedding.md](../docs/game-embedding.md).

## Audio

```sh
sh examples/render_examples.sh                 # uses build/formant
FORMANT=/path/to/formant sh examples/render_examples.sh
```

The script writes WAV files to `examples/out/`, which is gitignored, so audio is never committed. It renders:

| File | What it shows |
| --- | --- |
| `hello.wav` | Plain text with the default voice |
| `vowels.wav` | Seven vowels in a row, from `[ee i e a aa or oo]` |
| `consonant-pairs.wav`, `voiced-pairs.wav` | Voiceless and voiced stops in `a`-frames |
| `fricatives.wav` | `s`, `sh`, `f`, `th` in `a`-frames |
| `voice-*.wav` | One phrase in each voice preset: neutral, alto, bass, child, robot, whisper |
| `lang-es.wav`, `lang-it.wav`, `lang-cy.wav`, `lang-ga.wav`, `lang-gd.wav` | Text in each language front end, including dates, times and money |
| `ipa-hello.wav` | IPA input |
| `song-twinkle.wav` | A built-in song |
| `sounds/<symbol>.wav` | Each of the 40 vowel and consonant symbols on its own |

Every file is normalised to a peak of 0.9. The script checks nothing else: listen to the output to judge it.

## Mouth gallery

`gallery/mouth-gallery.svg` draws a midsagittal head for each of the 40 sounds, with the vocal tract from the glottis (blue dot) to the lips in red. Each tract is the illustrative area function from the articulatory model (`include/formant/area.h`): its width at each section follows the section's area.

Regenerate it with:

```sh
sh examples/gallery/generate.sh     # needs build/libformant_core.a
```

What the drawing is and is not:

- It is schematic. The head outline is hand-drawn, and the vowel and consonant walls are illustrative, so the picture shows relative shape, not a measured speaker.
- Each symbol is mapped to a gesture in `gallery/mouth_gestures.txt`. That mapping is my choice and is not part of the renderer. Edit it to change a drawing.
- A stop is drawn as a near-closed channel at its place. The model does not seal the tract, so *p*, *b* and *m* look narrowed at the lips rather than shut.
- The renderer still uses four formant bands per phoneme. These tract shapes are offline and do not change the audio.

Files:

- `gallery/mouth_gestures.txt`: the symbol-to-gesture table.
- `gallery/tract_areas.cpp`: prints each gesture's area function as JSON, using the public area API.
- `gallery/make_gallery.py`: draws the SVG (standard library only).
- `gallery/generate.sh`: builds the tool and writes the SVG.

## What has been checked, and what has not

`check_examples.py` checks what can be measured: every WAV has audio and no clipping, and three samples re-render byte-identically (determinism, as `AGENTS.md` requires).

It does not judge how the audio sounds. Nobody has listened to these files yet, so treat them as unjudged until someone does. A listener should check the vowels for clear differences, the consonant pairs for voicing, the languages for correct words, and the voices for the intended character.
