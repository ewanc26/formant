# Game embedding guide

This guide covers embedding Formant in a game engine (with Godot 4 spelt out)
so villagers can speak short constructed-language utterances at runtime with
distinct, persistent voices and no pre-rendered audio file per line.

See [`examples/game_embedding/`](../examples/game_embedding/) for a runnable
C++ example (`formant_game_embedding_example`) and a reference Godot 4
GDScript handoff (`godot_handoff.gd`).

## 1. Buffer formats, ownership and lifetime

Formant offers two rendering paths over the same additive sine engine:

### Whole-buffer handoff (`Synthesizer::render`)

```cpp
const auto phonemes = formant::phonemizeForVillager(text, profile, language);
std::vector<float> pcm = formant::Synthesizer(profile.voice).render(phonemes, 44100);
```

| Property | Value |
| --- | --- |
| Sample format | 32-bit IEEE float (`float`), peak-normalised to `[-0.9, 0.9]` |
| Channel count | 1 (mono) |
| Sample rate | Caller-supplied, `>= 8000` Hz (44100 or 22050 recommended for games) |
| Length | `llround(totalDuration * sampleRate / voice.rate)` samples |
| Ownership | Returned `std::vector<float>` by value; caller owns and may move/copy it freely |
| Lifetime | Independent of `Synthesizer`, `Voice` and `phonemes` once returned |

Use whole-buffer rendering when caching short barks, pre-warming a line on a
background task, or when an engine API expects a complete buffer up front.

### Chunked streaming handoff (`Synthesizer::stream`)

```cpp
formant::StreamOptions options; // gain = 1.0 by default
formant::RenderStream stream =
    formant::Synthesizer(profile.voice).stream(phonemes, 44100, options);

float chunk[512];
while (!stream.done()) {
    const std::size_t n = stream.read(chunk, 512);
    pushToAudioEngine(chunk, n);
}
```

| Property | Value |
| --- | --- |
| Sample format | 32-bit IEEE float (`float`), fixed-gain scaled and clamped to `[-1.0, 1.0]` |
| Channel count | 1 (mono) |
| Sample rate | Caller-supplied, `>= 8000` Hz |
| Length | `stream.totalSamples()` (matches `render()` exactly) |
| Allocation | `read(dst, maxFrames)` performs no heap allocation; `nextChunk()` allocates the returned vector |
| Ownership / lifetime | `RenderStream` owns copies of the `Voice`, prepared `Phoneme` list and segment state; input vectors may be destroyed immediately after `stream()` returns |
| Chunk independence | Sample values do not depend on chunk size; chunking at 1, 64, 256, 512 or 2048 frames yields byte-identical float32 PCM |
| Rewind | `reset()` rewinds to sample 0 with zero drift and reproduces byte-identical output |

Because streaming emits samples before the end of the utterance exists, it
cannot perform utterance-wide peak normalisation. Instead it multiplies each
sample by `StreamOptions::gain` (default `1.0`) and clamps to `[-1.0f, 1.0f]`.
At default gain `1.0`, the six built-in presets peak around `0.60–0.66`
(`whisper` peaks around `0.18`), leaving roughly 3.6 dB of headroom before
clamping while staying audible without post-gain.

Whole-buffer `render()` is unchanged and remains peak-normalised to `0.9`.

## 2. Godot 4 `AudioStream` path

Godot does not accept raw `float*` mono buffers directly on an
`AudioStreamPlayer`; use one of the two stream types below (see
[`examples/game_embedding/godot_handoff.gd`](../examples/game_embedding/godot_handoff.gd)):

### Option A: `AudioStreamWAV` (whole-buffer)

- Set `format = AudioStreamWAV.FORMAT_16_BITS`, `mix_rate = sampleRate`,
  `stereo = false`.
- Convert each mono float sample `s` in `[-1.0, 1.0]` to signed 16-bit
  little-endian PCM:
  ```cpp
  const double c = std::clamp(static_cast<double>(s), -1.0, 1.0);
  const double scaled = c < 0.0 ? c * 32768.0 : c * 32767.0;
  const int16_t pcm = static_cast<int16_t>(std::clamp<long>(std::llround(scaled), -32768L, 32767L));
  ```
  `formant::writeAudio()` with `AudioFormat::RawPcm16` performs this exact
  conversion (with optional deterministic dither).
- Assign the resulting bytes to `wav.data = pcm16_bytes`. Godot copies the
  `PackedByteArray` into the `AudioStreamWAV` resource, so the C++ buffer can be
  freed immediately afterwards.

### Option B: `AudioStreamGenerator` (streaming)

- Create an `AudioStreamGenerator`, set `mix_rate = sampleRate` and
  `buffer_length = 0.1` (100 ms ring buffer headroom; ~4410 frames at 44.1 kHz).
- Call `player.play()`, fetch `AudioStreamGeneratorPlayback` via
  `player.get_stream_playback()`, and pull chunks of `512` frames (~11.6 ms at
  44.1 kHz) whenever `get_frames_available() > 0`.
- `AudioStreamGeneratorPlayback::push_buffer()` expects a `PackedVector2Array`
  of stereo frames in `[-1.0, 1.0]`. Duplicate each mono sample into
  `Vector2(s, s)`. (For spatialised voices, attach to `AudioStreamPlayer2D` /
  `AudioStreamPlayer3D` and keep `Vector2(s, s)` so Godot handles panning and
  attenuation.)
- **Underrun behaviour:** if the producer cannot supply enough frames in time
  (a frame spike, a stalled worker thread, or end of utterance), pad the
  remaining frames pushed to the ring buffer with `Vector2.ZERO` (silence)
  rather than repeating stale buffer contents. On a new utterance, discard any
  previous stream handle or call `reset()` and fill the ring buffer before
  unmuting or starting playback. At 100 ms buffer headroom and ~0.2 ms per
  512-frame chunk, a producer on the audio/worker thread stays far ahead of
  real time.

## 3. Language data vs per-villager voice profiles

Language rules live in a shared Formant `.lang` file (`LanguageDefinition`,
such as an export from Esoterica). Per-speaker traits live in a compact,
serialisable `VillagerVoiceProfile` stored in the game's save file.

| Owner | Fields | Purpose |
| --- | --- | --- |
| **Language file** (`LanguageDefinition`) | `name`, `tag`, `strict`/`lenient`, `phoneme` inventory & overrides (`duration-scale`, `amplitude`, `pitch-start`, `pitch-end`, `formant-scale`), `grapheme` mappings, `word` lexicon, `class` sets, `grapheme-rule` / `phoneme-rule` rewrites, typology (`tone`, `stress`, `rhythm`, `rhythm-*`, `rate`) | Defines how utterances sound as a *language*: inventory, phonotactics, rewrite rules, stress and speaking-rate defaults |
| **Villager profile** (`VillagerVoiceProfile`) | `schema`, `id`, `language-tag`, `base` preset, `seed`, `Voice` parameters (`pitch`, `declination`, `rate`, `formant-scale`, `vibrato-rate`, `vibrato-depth`, `breathiness`, `nasality`, `harmonics`, `attack`, `release`, `gain`, `jitter-cents`, `shimmer`, register levers, `taper-ceiling`) | Defines who is speaking: vocal tract length, pitch range, breathiness, nasality, roughness, personal cadence |

### How the two layers combine

1. `phonemizeForVillager(text, profile, language)` verifies that if both
   `profile.languageTag` and `language.tag` are non-empty, they match; then it
   runs `phonemize(text, language)`.
2. Language-level rules produce the `Phoneme` stream:
   - `effectiveFormantHz = baseFormantHz * phonemeOverride.formantScale * voice.formantScale`
   - `effectiveDuration = baseDuration * phonemeOverride.durationScale * language.typology.rate / voice.rate`
     (note the direction: larger `language.typology.rate` slows the language
     down by scaling durations up; larger `voice.rate` speeds the speaker up by
     dividing durations)
   - `effectiveF0 = voice.pitch * (1 - voice.declination * progress) * phonemePitchContour`
     (where `phonemePitchContour` carries word stress, fixed initial stress,
     and per-phoneme `pitch-start`/`pitch-end` overrides)
3. Two villagers with different `VillagerVoiceProfile` records sharing one
   `.lang` file sound like different speakers of the same language.
4. `serializeVillagerProfile()` emits a compact line-oriented record with
   17-digit IEEE-754 precision. Parsing it back with `parseVillagerProfile()`
   reconstructs the exact `Voice` bit-for-bit, so the same villager produces
   byte-identical PCM across sessions.

### Save-file example

```text
schema 1
id mira
language-tag x-velta
base alto
seed 1042
pitch 192.09438...
declination 0.14...
rate 0.908...
formant-scale 1.312...
...
taper-ceiling true
```

The record contains no newlines inside values, so it stores cleanly as a
single string inside JSON, SQLite, Godot `ConfigFile`, or a binary save format.

## 4. Esoterica language files

Formant reads `.lang` files via `parseLanguageDefinition()` (see
[docs/language-files.md](language-files.md)). When driving villagers from an
Esoterica conlang, map the language's exported data onto `.lang` directives:

- Phoneme inventory → `phoneme <ipa> [overrides]` (with `strict` or `lenient`)
- Natural classes / phonotactic sets → `class V ...`, `class C ...` (also read
  by `patternInventory(language)` for seeded gibberish barks)
- Romanisation / orthography → `grapheme <spelling> <ipa>`
- Sound changes / allophony → `grapheme-rule` and `phoneme-rule`
- Generated lexicon entries → `word <spelling> <ipa>`
- Typology settings → `tone`, `stress`, `rhythm`, `rate`

Examples shipped in this repo: [`examples/velta.lang`](../examples/velta.lang)
(strict inventory, overrides, rewrite rules) and
[`examples/thalen.lang`](../examples/thalen.lang) (lenient mode with typology
defaults).

## 5. Measured latency budget

Measured on Apple M4 (10 cores, AppleClang 21, Release `-O3`), single-threaded,
chunk size `512` frames (`11.61 ms` at 44.1 kHz, `23.22 ms` at 22.05 kHz),
utterance `"Velta shael, toran."` against `examples/velta.lang`. Values are
medians across 11 runs after 2 warmups.

| Speaker | Rate | Audio | `phonemize` | Stream setup | First 512 frames | TTFA (incl. phonemize) | Stream total | Whole render | RTF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `mira` (`alto`, seed 1042) | 44.1 kHz | 2.225 s | 0.027 ms | 0.003 ms | 0.142 ms | **0.168 ms** | 18.599 ms | 18.805 ms | 118–120× |
| `torin` (`bass`, seed 2089) | 44.1 kHz | 1.938 s | 0.017 ms | 0.002 ms | 0.162 ms | **0.179 ms** | 19.301 ms | 19.539 ms | 99–100× |
| `mira` (`alto`, seed 1042) | 22.05 kHz | 2.225 s | 0.012 ms | 0.002 ms | 0.137 ms | **0.149 ms** | 9.268 ms | 9.343 ms | 238–240× |
| `torin` (`bass`, seed 2089) | 22.05 kHz | 1.938 s | 0.038 ms | 0.004 ms | 0.172 ms | **0.210 ms** | 10.852 ms | 9.971 ms | 179–194× |

### Budget notes and where the time goes

- **Assumed chunk size:** 512 frames (11.61 ms at 44.1 kHz, 23.22 ms at
  22.05 kHz).
- **Time to first audible sample:** `< 0.25 ms` on Apple M4 (`< 2%` of one
  512-frame chunk and `< 2%` of a 16.6 ms 60 fps frame). Even on a 10× slower
  CPU (e.g. Raspberry Pi 4-class, matching the 2.0× RTF floor in
  [docs/performance.md](performance.md)), streaming starts in a few
  milliseconds rather than waiting for the whole utterance.
- **Dominant stage:** additive sine synthesis inside `renderOneSample()`
  accounts for `> 99.5%` of total render time. `phonemize` and `RenderStream`
  setup together take `< 0.05 ms`.
- **22.05 kHz saves half the CPU:** speech formants sit well below Nyquist at
  22.05 kHz, halving per-utterance render cost (~9.3–10.9 ms for a 2 s line) if
  many villagers talk simultaneously.
- **Streaming vs whole-buffer overhead:** streaming matches whole-buffer render
  speed within ~1% because both call the exact same per-sample synthesis
  helper.

## 6. Running the example and determinism checks

```sh
cmake --build build -j
./build/formant_game_embedding_example examples/velta.lang "Velta shael, toran."
# Optional: write whole and streaming WAV files to a scratch directory
./build/formant_game_embedding_example examples/velta.lang "Velta shael, toran." --out-dir /tmp/villagers
```

The example runs as part of `ctest` (`formant_game_embedding_example`), and
`formant_unit_tests` verifies:

- empty stream, invalid rate/gain and null-buffer rejection;
- exact sample count matching `Synthesizer::render()`;
- byte-identical float32 PCM across chunk sizes (1, 64, 512, whole) and
  `reset()`;
- lifetime independence after dropping input `Voice` and `Phoneme` vectors;
- byte-identical PCM across save/restore of `VillagerVoiceProfile` with a
  `.lang` file, for both whole-buffer and streaming paths;
- distinct PCM for two villagers sharing the same language file;
- language tag mismatch and malformed profile rejection.
