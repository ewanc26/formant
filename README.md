# Formant

Formant is a customisable voice synthesis engine written in C++20. It makes speech from sine waves only.

It is a library first and a command-line tool second. Embed it in a game, a robot, an accessibility tool or anything else that needs a voice without shipping a speech model, audio samples or a large runtime.

---

## How it works

Text, IPA or X-SAMPA goes through a pronunciation stage, then an additive sine-wave synthesiser. There are no recorded samples, no noise buffers and no external audio libraries. IPA is the primary input: the English lexicon is only an optional convenience layer.

```
text | [phonemes] | IPA | X-SAMPA
        │
        ▼
language front end (English, Spanish, Italian, Welsh, Scottish Gaelic, Irish) or articulatory IPA mapping
                                       │
                                       ▼
                              phoneme sequence
                                       │
                                       ▼
                            formant targets (F1–F4)
                                       │
             ┌─────────────────────────┴──────────────────────────┐
             ▼                                                     ▼
   voiced: harmonics of F0                unvoiced: deterministic sine
   each amplitude shaped by               partials shaped by the same
   four resonant formants                 four formants
             └─────────────────────────┬──────────────────────────┘
                                       ▼
                          interpolated PCM → 16-bit WAV
```

A vowel is four resonances of the vocal tract. The glottal source is a stack of sine waves at multiples of the fundamental frequency; each harmonic is weighted by how close it sits to a formant. Fricatives and stops use a fixed set of sine partials with deterministic pseudo-random phases instead of white noise, so every sound in the output is still a sine wave. Opt-in `--frication` data can scale that stack and shape each place of articulation with an evolving spectral envelope (see [docs/frication.md](docs/frication.md)); opt-in `--register` data can pinch one harmonic or add a subharmonic pulse series (see [docs/registers.md](docs/registers.md)). Both leave the default byte-identical. Formant targets are blended across phoneme boundaries to avoid clicks and to give coarticulation. Nasal sounds add spectral zeros (anti-formants) to the same harmonic weighting, giving the notches a peak-only model cannot produce.

The result is deliberately synthetic: it sounds like a small speaking machine, not a human. The trade is that the whole engine is a few thousand lines of dependency-free C++ and runs anywhere you can compile it.

---

## Installation

Requirements: a C++20 compiler and CMake 3.20 or newer. There are no third-party dependencies.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The CLI is `build/formant`. To install the library, headers and CLI:

```sh
cmake --install build --prefix ~/.local
```

An installed `formant` can update itself from GitHub releases:

```sh
formant self-update --check   # report a newer release
formant self-update           # install it into the same prefix
```

At a terminal, other runs print a notice when a newer release is known, and
look for one in the background at most once a day. Set
`FORMANT_NO_UPDATE_CHECK` to turn that off; it is also off under `CI`, when
`NO_UPDATE_NOTIFIER` is set, and when stderr is not a terminal.

It checks the download against the release's SHA-256, which catches corruption
but is not a signature. It refuses build directories and Homebrew or Nix
installs, and is not available on Windows.

---

## Usage

```sh
# Speak text
build/formant --text "Hello, world." --output hello.wav

# Pick a built-in voice and change parameters
build/formant --text "Formant is a voice engine." \
  --voice alto --pitch 190 --rate 1.05 --vibrato-depth 14 --output alto.wav

# Speak phonemes directly
build/formant --phonemes "[h ee l o , w er l d .]" --output raw.wav

# Speak IPA or X-SAMPA directly (language independent)
build/formant --ipa "ˈhəˈloʊ" --output ipa.wav
build/formant --xsampa "h@loU" --output xsampa.wav

# Generate deterministic, seeded gibberish from an Awkwords-style pattern
build/formant --gibberish "CVC" --seed 7 --count 4 \
  --transcript babble.txt --output babble.wav
# Sample language-like words from committed n-gram statistics
build/formant --gibberish "ignored" --gibberish-style en-us --seed 7 --count 4 \
  --output babble-stat.wav
build/formant --list-pattern-help

# Speak Spanish text with the Castilian front end
build/formant --lang es --text "Hola, mundo." --output hola.wav

# Speak a user-defined conlang from a language definition file
build/formant --lang-file examples/velta.lang --text "Velta shael." --output velta.wav

# Apply a user pronunciation lexicon (names and homographs as data)
build/formant --text "Ewan lead us" --lexicon names.lex --trace --output names.wav

# Speak an SSML document (breaks, inline IPA, say-as, prosody and emphasis)
build/formant --ssml-file script.ssml --output ssml.wav

# Deliver a line with a named affect style or continuous PAD coordinates
build/formant --text "I really like this." --style excited --output excited.wav
build/formant --text "I really like this." \
  --arousal 0.8 --valence 0.7 --dominance 0.5 --output coordinates.wav
build/formant --list-styles
build/formant --dump-style excited > excited.affect
build/formant --style-file excited.affect --style excited \
  --text "I really like this." --output shared.wav

# Layer exact F0, duration and amplitude targets over the default prosody
build/formant --text "Hello, world." --prosody-file script.prosody --output exact.wav

# Train a deterministic neural style correction, then apply it to a render
build/formant --neural-train examples/neural/style.samples --neural-save style.state --list-neural
build/formant --text "Hello, world." --neural-model style.state \
  --neural-apply --neural-strength 0.7 --output learned.wav

# Sing a note-quantized melody with legato, portamento and delayed vibrato
build/formant --song twinkle --output twinkle.wav
build/formant --song twinkle --a4 432 --output twinkle-432.wav
build/formant --song-file my.song --scale quarter --output quarter.wav
build/formant --list-songs
build/formant --list-scales
build/formant --inspect-song my.song

# Emphasize one harmonic or add a subharmonic register (both opt-in data)
build/formant --phonemes "[ee]" --register sygyt --output sygyt.wav
build/formant --phonemes "[ee]" --register kargyraa --output kargyraa.wav
build/formant --song twinkle --register sygyt --output overtone-song.wav
build/formant --list-registers
build/formant --dump-register sygyt > sygyt.register
build/formant --register-file sygyt.register --phonemes "[ee]" --output shared.wav

# Load a shareable voice definition and sweep or compare voice parameters
build/formant --text "Hello, world." --voice-file examples/warm.voice --output warm.wav
# Inspect a distributed package and create one from a preset
build/formant --inspect-voice examples/voices/warm-narrator.voice
build/formant --package-voice alto --voice-author "Your Name" \
  --voice-description "Warm alto" --voice-license CC0-1.0 --voice-version 1.0.0 > my-alto.voice
build/formant --text "Hello, world." \
  --sweep "pitch=120:200:5,breathiness=0:0.08:3" --lab-dir lab
build/formant --text "Hello, world." --pair "neutral,alto" --lab-dir ab

# Expand symbolic ToBI intonation (named tune and/or annotation file)
build/formant --text "Are you there?" --intonation-tune yesno --output question.wav
build/formant --text "Hello, world." --intonation-file script.intonation --output intoned.wav

# Apply an opt-in foreign accent after the text front end
build/formant --text "Think this through." --accent es-on-en --output accented.wav
build/formant --list-accents

# Read text from stdin
echo "Are you there?" | build/formant --stdin --output question.wav

# Generate the MRT intelligibility battery for listening tests
build/formant --mrt /tmp/mrt-neutral --voice neutral --rate 1.0 --pitch 120

# Inspect what is available
build/formant --list-voices
build/formant --list-voice-parameters
build/formant --list-phonemes
build/formant --list-ipa
build/formant --list-languages
```

Run `build/formant --help` for the full option list. Every value flag also accepts `--flag=value`.

### Output formats and streaming

The default is still a deterministic 44-byte mono 16-bit PCM WAV. Additional
encodings cover archive and pipeline use, and `--output -` writes bytes to
stdout in fixed 4096-frame chunks with all status messages on stderr:

```sh
# 24-bit PCM WAV and 32-bit float WAV
build/formant --text "Hello, world." --format wav24 --output hello-24.wav
build/formant --text "Hello, world." --format wav32f --output hello-float.wav

# Headerless PCM, piped live into a player (rate is not stored in raw output)
build/formant --text "Hello." --format raw16 --sample-rate 44100 --output - \
  | aplay -f S16_LE -c 1 -r 44100

# Deterministic dither for integer output (same seed, same bytes)
build/formant --text "Hello." --format wav16 --dither 42 --output dithered.wav
```

`--sample-rate` accepts any rate from 8 kHz upward; the harmonic ceiling is
derived from it, so spectra scale safely up to 192 kHz and beyond. See
[docs/audio-output.md](docs/audio-output.md) for the format table, WAV tags,
dither semantics and library API.

### IPA coverage conformance

The full PHOIBLE 2.0 segment inventory is checked mechanically: all 2,162
documented symbols must parse and render non-silence, with a committed
per-category coverage table and a documented approximation policy for the
symbols the sine-only model does not support natively. See
[docs/phoible.md](docs/phoible.md).

### Objective metrics

The verification harness measures F0 error, gain-independent mel-envelope
distance, mel-cepstral distortion (MCD) and formant-position error against the
*intended* prosody and resonance tracks, with no third-party dependency:

```sh
ctest --test-dir build --output-on-failure
./build/formant_formant_verification --report /tmp/metrics-report.txt
```

CI compares a five-case corpus against checked-in baselines and runs a
deliberate-regression check, so a synthesis change that shifts pitch or formants
is caught mechanically. The analyzer API is also public through
`formant/metrics.h`. Definitions, corpus details and thresholds are in
[docs/metrics.md](docs/metrics.md).

An optional offline harness adds a per-band Hz RMS acoustic diff against golden
formant-trajectory fixtures, plus a broken-table dry run:

```sh
cmake --build build --target formant_verify
cat build/formant-verify-report.txt
```

It is not part of default `ctest`; see
[docs/trajectory-verification.md](docs/trajectory-verification.md).

### Voices

| Preset | Character |
|--------|-----------|
| `neutral` | Mid pitch, gentle vibrato |
| `alto` | Higher pitch, longer vocal tract |
| `bass` | Low pitch, more harmonics |
| `child` | High pitch, shorter vocal tract, faster |
| `robot` | Flat pitch, fast attack, few harmonics |
| `whisper` | No voicing, sine-noise only |

A voice can also be a file layered over one of these presets, and the lab can
sweep parameters or render A/B pairs on identical text. See
[docs/voice-files.md](docs/voice-files.md) for the schema, safe ranges and a
tuning cookbook, and [docs/voice-ecosystem.md](docs/voice-ecosystem.md) for
shareable schema 2 packages with attribution and checksums. Eight ready-to-use
packages live in [examples/voices](examples/voices); the six preset packages
render byte-identically to their compiled counterparts.
`--list-voice-parameters` prints the same table as data, `--dump-voice NAME`
exports a preset as a byte-identical round-trippable file, `--package-voice`
adds attribution and a checksum for sharing, and `--inspect-voice` verifies a
received package without rendering. Nasal phonemes carry their anti-formant
data in the phoneme tables; `voice.nasality` (or `--nasality`) adds a pervasive
nasal twang on top.

### Languages

Text input is language-tagged. IPA, X-SAMPA and bracketed phonemes bypass the text layer and stay language-independent.

| Tag | Language | Front end |
|-----|----------|-----------|
| `en` | English | Small lexicon plus English letter rules (default) |
| `gd` | Scottish Gaelic | Rule-based G2P with broad/slender consonants, lenition digraphs, grave-accent length and initial stress; cardinals 0–9999 (`101` → *ceud aon*, `21` → *aon air fhichead*). Dialect approximations and omitted rules are in [docs/language-files.md](docs/language-files.md) |
| `it` | Italian | Rule-based G2P with penultimate stress, written accents and a small stress lexicon; geminate consonants; cardinals 0–9999 as one word (`101` → *centouno*, `2026` → *duemilaventisei*). Dates (`15/03/2026` → *il quindici marzo duemilaventisei*), clock times (`14:30` → *le quattordici e mezza*), money (`€1` → *un euro*) and abbreviations are read; ordinal day forms are not |
| `ga` | Irish | Rule-based G2P with broad and slender consonant quality, initial stress, lenition digraphs and a small lexicon; cardinals 0–9999 in counting forms (`dhá chéad`, `dhá mhíle`). Initial mutations and eclipsis are not applied. Dates, whole-hour, `:15` and `:30` times, currency and abbreviations are read, with ordinal day forms listed for days 1–10 only |
| `cy` | Welsh | Rule-based G2P with digraphs (ll, ch, dd, ff, ph, rh, th, ng), w and y as vowels, penultimate stress with a small stress lexicon; cardinals 0–9999 as separate words (`101` → *cant ac un*, `2026` → *dwy fil a chwech ar hugain*). Mutations are not applied. Dates, whole-hour times, currency and abbreviations are read, with ordinal day forms listed for days 1–2 only |
| `es` | Spanish (Castilian) | Rule-based G2P with orthographic stress; standalone numbers 0–9999 are read as cardinal words (`21` → *veintiuno*, `101` → *ciento uno*, `2026` → *dos mil veintiséis*), `3º`/`3ª` are read as ordinals (1–10), a number with a currency sign is read with its unit, before or after the sign (`21 €` → *veintiún euros*, `$5` → *cinco dólares*, `21£` → *veintiuna libras*), a day/month/year date is spelled out (`15/03/2026` → *quince de marzo de dos mil veintiséis*), a 12-hour clock time is spelled out (`3:30` → *las tres y media*), common abbreviations are read as words (`Sr.` → *señor*, `Dr.` → *doctor*), runs with a leading zero or more than four digits are read digit by digit |

```sh
build/formant --lang es --text "Hola, mundo." --output hola.wav
build/formant --list-languages
```

```cpp
#include <formant/formant.h>

const auto phonemes =
    formant::phonemize("Hola, mundo.", formant::Language::Spanish);
const auto samples = formant::synthesizeText(
    "Hola, mundo.", formant::Language::Spanish,
    formant::voicePreset("neutral"), 44100);
```

The language module only decides how text becomes phonemes. Formant tables, IPA parsing, prosody and the additive synthesiser are shared, so adding a language is a front-end job rather than a DSP job. This is the same separation used by eSpeak NG and MaryTTS.

#### Conlangs and user languages

A language definition file supplies a language as data: grapheme-to-IPA mappings, a word lexicon, an optional inventory, per-phoneme realization overrides, language-level typology defaults and ordered context-sensitive rewrite rules. No C++ or rebuild is needed.

```sh
build/formant --lang-file examples/velta.lang --text "Velta tata, celta, toran'." --output velta.wav
build/formant --lang-file examples/velta.lang --trace --text "tata" --output tata.wav
build/formant --lang-file examples/thalen.lang --list-phonemes   # prints the conlang inventory
build/formant --text "Hello [laugh] world." --output scene.wav   # nonverbal vocalizations
```

```cpp
const auto velta = formant::parseLanguageDefinition(source);
const auto phonemes = formant::phonemize("Velta shael.", velta);
```

Rewrite rules use SCA-style `pattern > replacement / environment` bodies, class sets for vowels, consonants or arbitrary categories, `#` word edges, and `0` for deletion. Grapheme rules run before lookup; phoneme rules run after mapping and before realization overrides. `--trace` reports every application.

A `strict` inventory rejects undeclared phonemes and names the nearest declaration; in `lenient` mode an undeclared phoneme falls back to its nearest declared neighbour with a warning. `tone`, `stress`, `rhythm` and `rate` carry language-level typology as data (`rate` scales durations, `stress=fixed` gives each word a default initial stress). Language files can also declare rhythm PVI dials, consumed when `--rhythm auto` is selected. `--list-phonemes` reports the active conlang's inventory.

See [docs/language-files.md](docs/language-files.md) for the grammar, rule matching, trace output, fallback and override semantics. [`examples/velta.lang`](examples/velta.lang) and [`examples/thalen.lang`](examples/thalen.lang) are complete examples.

#### User lexicons

A lexicon file adds exact pronunciation entries and context-sensitive homograph rules on top of any text front end. It composes with `--lang` and `--lang-file`; `--trace` reports whether each word came from a homograph rule, an exact entry or the language fallback.

```sh
build/formant --text "Ewan lead us" --lexicon names.lex --output names.wav
build/formant --text "Ewan" --lang es --lexicon names.lex --trace --output names.wav
```

```cpp
const auto lex = formant::parsePronunciationLexicon(source);
std::vector<std::string> trace;
const auto phonemes =
    formant::phonemize("Ewan lead us", formant::Language::English, lex, &trace);
```

See [docs/lexicons.md](docs/lexicons.md) for the file format, layer precedence, validation trace and documented limits.

### Exact timing and captions

Because every phoneme's duration is planned before synthesis, Formant can emit
sample-accurate timing alongside the audio. This powers captions, karaoke
highlights and lip-sync tracks without forced alignment.

```sh
# Word/phoneme timing JSON, SRT, WebVTT and enhanced LRC captions
build/formant --text "Hello, world." --output hello.wav --timing hello.json
build/formant --text "Hello, world." --output hello.wav --timing hello.srt
build/formant --text "Hello, world." --output hello.wav --timing hello.vtt
build/formant --text "Hello, world." --output hello.wav --timing hello.lrc

# A separate viseme track for animation rigs
build/formant --text "Hello, world." --output hello.wav --visemes hello.visemes.json
```

`--timing` picks the format from the extension (`.json`, `.srt`, `.vtt`,
`.lrc`). Word boundaries match the WAV sample count exactly; for `--ipa`,
`--xsampa` and `--phonemes` the words are derived from the phoneme stream.
See [docs/timing.md](docs/timing.md) for the file schemas, the documented
viseme mapping and the `planTiming()` / `planVisemes()` library API.

### Nonverbal vocalizations

Inline `[name]` tokens place data-defined events — `[laugh]`, `[sigh]`,
`[breath-in]`, `[breath-out]` and `[throat-clear]` — anywhere in text input or
SSML (`<nvv name="laugh"/>`). Events are ordinary phoneme sequences with
contour parameters, so they use the same sine engine, voice presets, prosody
and deterministic renderer as speech. `--nvv-style` selects a named delivery
style, and `--nvv-file` adds or overrides events from a plain data table.

See [docs/nvv.md](docs/nvv.md) for the table format, styles, SSML usage and
composition limits.

### Breath groups

Opt into respiratory phrasing for long-form reading with `--breathing auto`
(scaled `[breath-in]` events), `--breathing silent` (pauses only) or the
unchanged default `--breathing off`. Boundaries, depth tiers, F0 declination
and resets come from a shipped data table; `--breath-file` layers overrides and
`--breath-style` selects `narrative`, `formal` or `brisk` policies.
Author-placed NVV breaths are preserved rather than duplicated, and exact
intonation/prosody directives still win.

See [docs/breath-groups.md](docs/breath-groups.md) for the policy format,
depth table, provenance rules and verification approach.

### Affect and emphasis

Delivery is a separate, opt-in layer over a voice. `--style` selects a named
PAD preset (`neutral`, `calm`, `excited`, `sad`, `whispering`, `newsreader`), or
`--arousal`, `--valence` and `--dominance` set continuous coordinates in
`[-1, 1]`. A versioned data table maps those axes onto F0 mean/range, rate,
intensity, deterministic jitter/shimmer, adduction and effort; `--style-file`
layers custom rows, `--list-styles` inspects the table, `--dump-style` exports a
checksummed preset and `--inspect-style` verifies a shared file. SSML
`<emphasis level="strong|moderate|reduced">` changes pitch, duration and
amplitude on the marked word only. No flag means no change at all, so default
audio stays byte-identical and rendering remains sine-only.

See [docs/affect-styles.md](docs/affect-styles.md) for the mapping, file format,
limits and library API.

### Learned style corrections

An optional deterministic growing neural network learns bounded pitch and
duration multipliers from plain-text context examples. `--neural-train` grows a
state from ordered samples, `--neural-model` reloads it, `--neural-save`
persists it with 17-digit doubles, and `--neural-apply` blends its predictions
into the phoneme vector. It runs after breath planning but before exact
intonation/prosody overrides, so authored contours still win. No flag means no
change at all: default audio stays byte-identical and rendering remains
sine-only.

See [docs/growing-neural.md](docs/growing-neural.md) for the sample and state
formats, growth rules, determinism contract and library API.

### Singing mode

Singing is an opt-in front end that quantises F0 to musical notes with deliberate legato/portamento transitions and vibrato that fades in *after* each note onset. A versioned `.song` document names notes by degree, MIDI number or cents; a data-defined `.scl` scale table supports non-12-tone tunings. `--song`/`--song-file` select the melody, `--scale`/`--scale-file` the tuning, and `--a4` retunes the reference pitch. The built-in `twinkle` demo and `chromatic`/`quarter` scales are discoverable with `--list-songs`/`--list-scales`, shareable with `--dump-song`/`--dump-scale`, and verifiable with `--inspect-song`/`--inspect-scale`. Song mode owns its F0 and is rejected when combined with text or other intonation layers; everything still renders through the same sine-only engine with one continuous phase accumulator. No song means no change to default audio.

See [docs/singing.md](docs/singing.md) for the file formats, pitch spellings, note modifiers, checksum convention and library API.

### Overtone and subharmonic registers

`--register` and `--register-file` are opt-in data layers for emphasized-harmonic and subharmonic voice registers. The shipped presets simulate sygyt-style overtone emphasis and kargyraa-style ventricular pulse with ordinary Voice levers, so they compose with every text front end and with singing mode while default speech stays byte-identical.

```sh
build/formant --phonemes "[ee]" --register sygyt --output sygyt.wav
build/formant --song twinkle --register sygyt --output overtone-song.wav
build/formant --list-registers
build/formant --inspect-register data/registers/register_presets.txt
build/formant --dump-register kargyraa > kargyraa.register
build/formant --register-file kargyraa.register --phonemes "[ee]" --output shared.wav
```

Use one of `--register NAME` and `--register-file FILE`. A shared file defines exactly one preset; unknown names, malformed rows and checksum mismatches fail early. The five numeric levers are also ordinary voice parameters, so the same effect can travel in a voice file.

### Rhythm classes

`--rhythm` and `--rhythm-file` are opt-in duration profiles that nudge vocalic nPVI and intervocalic rPVI toward published rhythm-class bands. Only phoneme durations change; identity, formants, F0 and coarticulation are preserved, and no flag means byte-identical, sine-only defaults.

```sh
build/formant --text "The quick brown fox." --rhythm stress --output stress.wav
build/formant --lang es --text "Una línea." --rhythm auto --output es-rhythm.wav
build/formant --list-rhythms
build/formant --dump-rhythm mora > mora.rhythm
build/formant --inspect-rhythm mora.rhythm
build/formant --text "A line." --rhythm-file mora.rhythm --output shared.wav
```

Use one of `--rhythm NAME` and `--rhythm-file FILE`, not both; song mode rejects rhythm. `--rhythm auto` prefers language-file dials, then built-in `en`/`es` calibration, then the generic class profile.

See [docs/rhythm-classes.md](docs/rhythm-classes.md) for the data format, target bands, provenance and verification.

### Foreign accents

`--accent NAME` and `--accent-file FILE` are opt-in profiles that transform the phoneme stream after every G2P/text front end: segment mapping, epenthesis, per-phoneme overrides and bounded F0/rhythm transfer. The built-ins are `es-on-en` (Spanish L1 on English) and `en-on-es` (English L1 on Spanish). The renderer still sees ordinary phonemes, so coarticulation and the sine-only engine are shared; no flag means byte-identical, sine-only defaults.

```sh
build/formant --text "Think this through." --accent es-on-en --output accented.wav
build/formant --lang es --text "Hola, mundo." --accent en-on-es --output en.wav
build/formant --list-accents
build/formant --dump-accent es-on-en > es-on-en.accent
build/formant --inspect-accent es-on-en.accent
```

Use one of `--accent NAME` and `--accent-file FILE`, not both: asking for both fails with `use only one of --accent and --accent-file`. Song mode rejects accent. Affect/style changes the Voice before G2P and is orthogonal; explicit voice flags replay after it. Accent runs before frication, breathing, rhythm, neural, intonation and exact prosody: the neural layer skips inserted segments tagged `source=accent:NAME`, an explicit `--rhythm` or `--rhythm-file` wins over the profile's rhythm convention, and exact intonation/prosody targets win last.

See [docs/accent-profiles.md](docs/accent-profiles.md) for the data format, built-in rules and conlang authoring.

### Customisation

A voice is a plain `formant::Voice` struct. Change any field, or start from a preset:

```cpp
#include <formant/formant.h>

formant::Voice voice = formant::voicePreset("alto");
voice.pitch = 200.0;          // Hz
voice.formantScale = 1.15;    // longer vocal tract
voice.vibratoDepth = 10.0;    // cents
voice.breathiness = 0.08;     // sine-noise under voiced sounds
voice.nasality = 0.15;        // pervasive nasal anti-formant, 0..1
voice.jitterCents = 3.0;      // deterministic F0 irregularity
voice.shimmerDepth = 0.02;    // deterministic amplitude irregularity
voice.taperCeiling = true;    // fade partials before Nyquist (default)

// Parameter-domain transposition: no audio post-processing.
formant::Voice higher = formant::shiftPitch(voice, 300.0);   // cents
formant::Voice wider = formant::scaleFormants(voice, 1.15);  // resonances
formant::Voice character = formant::transposeVoice(voice, -200.0, 1.10);

const auto samples = formant::synthesizeText("Hello, world.", voice, 44100);
formant::writeWav("hello.wav", samples, 44100);
```

For sentence-by-sentence rendering, carry the render state between calls so the glottal phase and noise time base continue across the splice. The final result is byte-identical to rendering the concatenated phonemes in one call:

```cpp
formant::Synthesizer synth(voice);
formant::RenderResult result;
for (const auto &sentence : sentences) {
    result = synth.renderContinued(formant::phonemize(sentence), 44100,
                                   std::move(result.state));
}
formant::writeWav("speech.wav", result.samples, 44100);
```

For games and low-latency playback, `Synthesizer::stream()` yields mono float32
PCM in caller-chosen chunks without waiting for the whole utterance, and
`VillagerVoiceProfile` serialises distinct speaker traits alongside a shared
`.lang` file. See [docs/game-embedding.md](docs/game-embedding.md) and
[`examples/game_embedding/`](examples/game_embedding/) for the Godot 4
`AudioStream` handoff, latency budget and runnable example.

You can bypass the text layer entirely: call `parseIpa()`, `parseXsampa()` or `parsePhonemes()` and pass the result to `render()`. IPA is mapped from articulatory features (height, backness, rounding, place and manner) to four formant bands, so no language-specific dictionary is needed. The tables in `src/phoneme.cpp` and `src/ipa.cpp` are plain data, not hardcoded synthesis logic. To choose another text front end, call `phonemize(text, Language::Spanish)`; every front end returns the same `formant::Phoneme` sequence.

---

## Project layout

```
CMakeLists.txt          – C++20 library, CLI and CTest targets
include/formant/        – public headers (voice, phoneme, IPA, synthesizer, wav, metrics)
src/                    – synthesis engine, language front ends and IPA implementation
src/cli/                – command-line driver
tests/                  – unit tests, objective-metric harness, baselines and CLI smoke check
examples/               – small text and phoneme inputs
docs/                   – synthesis design, audio output, objective metrics, language files and release process
.github/workflows/      – CI on Linux and macOS
```

---

## Verification

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The suite covers voice presets, English and Spanish text-to-phoneme conversion, language tags, user-defined language files, bracket parsing, the full IPA symbol inventory, X-SAMPA translation, stress/length/tone diacritics, deterministic rendering, WAV headers and encodings, deterministic dither, formant positions at five sample rates, F0/envelope/MCD metrics against checked-in baselines, deliberate-regression detection and CLI end-to-end renders. An optional sanitizer build is available with `-DFORMANT_SANITIZE=ON`.

---

## Limitations

- The Italian layer (v1) does not model syllable-final s voicing, z voicing, raddoppiamento sintattico or sdrucciole stress beyond the small lexicon, and reads i/u sequences as glides (so a few compounds such as `centouno` may stress the wrong vowel). Its dates, times, currency and abbreviations are a first pass: day numbers are read as cardinals, and the Italian forms are listed in docs/language-files.md.
- The English text layer is a small lexicon plus letter rules (including `-tion`, `-sion`, `-ing` and common contractions), not a full G2P model. The Spanish layer is a rule-based Castilian front end without a lexicon; dialect variation and allophonic realisations such as [β ð ɣ] are not modelled. IPA and X-SAMPA input avoid the text layer entirely.
- User-defined language files cover grapheme maps, word lexicons, inventories, per-phoneme realization overrides, nearest-feature inventory fallback and language-level typology defaults (`rate`, `stress=fixed`; `tone` is recorded metadata, while `rhythm` dials are active only with `--rhythm auto` or an explicit profile). Ordered rewrite rules are supported; free tone/stress assignment remains unimplemented. Seeded phonotactic word generation is available separately via `--gibberish` (see [docs/gibberish.md](docs/gibberish.md)).
- The Welsh layer (v1) does not apply mutations in running text (`dwy fil`, `tair mil` and similar forms are listed whole in the data file), does not mark consonant length, and reads each vowel of a diphthong separately. Its 3000–9000 forms, 42–49 and 51–59 are not confirmed against a source (the sources conflict on 3000 and 4000). Its dates, times, currency and abbreviations are a first pass: day numbers are read as cardinals, and the Italian forms are listed in docs/language-files.md.
- Only English, Spanish, Italian and Welsh text front ends are built in. The IPA and X-SAMPA front ends remain language-independent.
- The Scottish Gaelic layer (v1) is rule-based with a one-word exception lexicon. It treats b/d/g as unaspirated voiceless stops, does not model palatal stops or the `ai`/`ui` glide distinctions, omits the `is` conjunction in hundreds-plus-tens compounds such as `ceud is aon`, and does not read ordinal day forms or minutes other than `:00`, `:15` and `:30` in times, and its dates, currency and abbreviations are a first pass. Dialect choice and approximations are in [docs/language-files.md](docs/language-files.md).
- Only English, Spanish, Italian and Scottish Gaelic text front ends are built in. The IPA and X-SAMPA front ends remain language-independent.
- IPA covers the official chart plus common extensions: all vowels, pulmonic and non-pulmonic consonants, diacritics, tones and suprasegmentals. Clicks, trills, ejectives and rare extensions are approximated by sine partials rather than modelled as true airstream mechanisms.
- Sine-only synthesis cannot produce true fricative noise; loud `s` and `f` sounds remain approximate, but opt-in `--frication` data can scale the partial count and give each place a distinct evolving spectral envelope (see [docs/frication.md](docs/frication.md)).
- Nasality is an acoustic approximation: nasal stops and nasalized vowels get two place-dependent spectral zeros rather than a solved vocal-tract area function, and `voice.nasality` is a single fixed notch.
- Output is mono PCM. Stereo output and audio-device playback are up to the embedder; chunked streaming PCM is available via `Synthesizer::stream()` (see [docs/game-embedding.md](docs/game-embedding.md)).

See [docs/phoible.md](docs/phoible.md) for the PHOIBLE 2.0 segment conformance table, per-category coverage and the documented approximation policy, and [data/phoible/PROVENANCE.md](data/phoible/PROVENANCE.md) for provenance and licence.

See [docs/design.md](docs/design.md) for the reasoning, [docs/gibberish.md](docs/gibberish.md) for seeded word generation, [docs/singing.md](docs/singing.md) for note-quantized singing, [docs/nvv.md](docs/nvv.md) for nonverbal vocalizations, [docs/breath-groups.md](docs/breath-groups.md) for long-form respiratory phrasing, [docs/affect-styles.md](docs/affect-styles.md) for continuous affect and word emphasis, [docs/frication.md](docs/frication.md) for data-defined frication envelopes, [docs/registers.md](docs/registers.md) for overtone and subharmonic registers, [docs/rhythm-classes.md](docs/rhythm-classes.md) for opt-in rhythm-class profiles, [docs/accent-profiles.md](docs/accent-profiles.md) for opt-in foreign-accent profiles, [docs/growing-neural.md](docs/growing-neural.md) for deterministic learned style corrections, [docs/property-testing.md](docs/property-testing.md) for property/fuzz testing and the checksum corpus, [docs/metrics.md](docs/metrics.md) for objective metrics, [docs/trajectory-verification.md](docs/trajectory-verification.md) for the offline formant-trajectory harness, [docs/performance.md](docs/performance.md) for the benchmark harness and real-time-factor budget, [docs/voice-files.md](docs/voice-files.md) for voice tuning and the lab, [docs/voice-ecosystem.md](docs/voice-ecosystem.md) for sharing voices, [docs/release.md](docs/release.md) for the release process and [CHANGELOG.md](CHANGELOG.md) for what changed.

## Support

[![Ko-fi](https://img.shields.io/badge/Ko--fi-F16061?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/ewancroft)
[![GitHub Sponsors](https://img.shields.io/badge/GitHub%20Sponsors-30363D?style=for-the-badge&logo=github&logoColor=white)](https://github.com/sponsors/ewanc26)

## Licence

AGPL-3.0. See [LICENSE](LICENSE).

Copyright (C) 2026 Ewan Croft (ewanc26).
