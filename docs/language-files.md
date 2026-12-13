# Language definition files

A language definition file lets a constructed language or a specialised pronunciation set drive Formant without writing C++. It supplies the text front end as data: grapheme-to-IPA mappings, a word lexicon, an optional phoneme inventory, per-phoneme realization overrides and ordered context-sensitive rewrite rules. The result is still a normal `formant::Phoneme` sequence, so the IPA inventory, prosody and additive synthesiser are shared with every built-in language.

```sh
build/formant --lang-file examples/velta.lang --text "Velta tata, celta, toran'." --output velta.wav
build/formant --lang-file examples/velta.lang --trace --text "tata" --output tata.wav
```

```cpp
#include <formant/formant.h>

const auto language = formant::parseLanguageDefinition(source);
std::vector<std::string> trace;
const auto phonemes = formant::phonemize("Velta tata.", language, &trace);
const auto samples =
    formant::Synthesizer(formant::voicePreset("neutral")).render(phonemes);
```

Passing no trace pointer is the normal path. The complete example is [`examples/velta.lang`](../examples/velta.lang).

## Format

The file is UTF-8 text, one directive per line. Blank lines are ignored. Fields are separated by whitespace. On ordinary lines, `#` starts a comment; rule lines reserve `#` for the word boundary (see below).

```ebnf
definition = { line } ;
line       = [ directive ] [ comment ] newline ;

directive  = "name" text
           | "tag" tag
           | "strict"
           | "lenient"
           | "tone" ("none" | "simple" | "complex")
           | "stress" ("none" | "fixed" | "free")
           | "rhythm" ("stress" | "syllable" | "mora")
           | "rhythm-vocalic-npvi" number number
           | "rhythm-intervocalic-rpvi" number number
           | "rhythm-strength" number
           | "rate" number
           | "phoneme" ipa { override }
           | "grapheme" grapheme [ ipa ]
           | "word" word [ ipa ]
           | "class" name { symbol }
           | "grapheme-rule" rule-body
           | "phoneme-rule" rule-body ;

rule-body  = pattern ">" replacement [ "/" environment ] ;
environment = before "_" after ;

override   = key "=" number ;
key        = "duration-scale"
           | "amplitude"
           | "pitch-start"
           | "pitch-end"
           | "formant-scale" ;
```

- `name` is required and may contain spaces.
- `tag` is an optional BCP-47-style identifier, such as `x-velta`.
- `strict` rejects text that cannot be pronounced completely. `lenient` is the default and skips unknown graphemes; a phoneme outside the declared inventory is replaced by its nearest declared neighbour (see [Inventory fallback](#inventory-fallback)).
- `tone`, `stress`, `rhythm`, the three `rhythm-*` dials and `rate` set language-level defaults; see [Typology defaults](#typology-defaults).
- `phoneme` declares an IPA symbol. The optional overrides change how that symbol is realized. A declaration with no overrides is still useful in strict mode because it adds the symbol to the inventory.
- `grapheme` maps a spelling to IPA. The IPA is the rest of the line and may contain several phonemes. Omitting it makes the grapheme silent.
- `word` maps a whole word to IPA. Word entries take precedence over grapheme mappings and may carry stress marks.
- `class` defines a named set of literal symbols. Classes can be used in rule patterns and environments; they cannot appear in a replacement. A later definition of the same class replaces the earlier one.

### Comments and the boundary token

`#` is the word-boundary token inside a rule. A rule line therefore reserves `#` and does not treat it as a comment. Put comments for rules on their own lines:

```text
# This comment is fine.
phoneme-rule t > ɾ / V _ V
# This one is too.
```

Do not append `# comment` to a rule line; those fields would be read as part of the rule.

## Rewrite rules

Rules are written as `pattern > replacement / before _ after`. They are ordered within each phase by their order in the file. This is the SCA-style notation conlangers already use, restricted here to literal replacements:

```text
class V a e i o u
class C p t k m n s l r v ʃ j ʔ

# Romanisation: c is /s/ before e or i, otherwise /k/.
grapheme-rule c > s / _ e
grapheme-rule c > s / _ i
grapheme-rule c > k

# Allophony: intervocalic t becomes a tap.
phoneme-rule t > ɾ / V _ V

# Delete a word-final glottal stop after a consonant.
phoneme-rule ʔ > 0 / C _ #
```

- Pattern, replacement and environment items are whitespace-separated. A grapheme item may contain several Unicode code points, such as `sh`.
- `0` as the whole replacement deletes the match. A pattern cannot be empty.
- `#` matches the beginning or end of the word. It is only valid in an environment, not in a pattern or replacement.
- `_` marks the locus of the change and must appear exactly once in an environment.
- With no `/`, the rule applies everywhere.
- A class name in a pattern or environment expands to its members. A literal with the same spelling cannot be written where a class name is already defined.
- In a `phoneme-rule` replacement, each item is an IPA phoneme name; the result is parsed through the universal IPA mapping. An invalid replacement is an error even in lenient mode.
- A grapheme rule can emit a spelling that the grapheme table maps to one or more phonemes. In strict mode, a spelling with no mapping is still an error.

### Matching semantics

Each rule scans the stream left to right. At each position the first matching rule is applied once; the replacement is not reprocessed by the same rule, and scanning continues after it. The next rule then runs over the whole result. Within a class, the longest matching member wins.

The `before` environment must end at the pattern start, and `after` must begin at the pattern end. Environments are checked against the input to that rule, not against the partially rewritten output.

Grapheme rules operate on Unicode code points before the grapheme table is consulted. Phoneme rules operate on phoneme names after lexicon or grapheme mapping. Rules apply within one word at a time; `#` provides word-edge context, but there is no cross-word environment.

### Trace mode

`--trace` prints every successful application, in order. Rule numbers are one-based within their phase and positions are zero-based symbol indices:

```text
$ build/formant --lang-file examples/velta.lang --trace \
    --text "Velta tata, celta, toran'." --output out.wav
trace: phoneme-rule 1 at 2: t > ɾ / V _ V
trace: grapheme-rule 1 at 0: c > s / _ e
trace: phoneme-rule 2 at 5: ʔ > 0 / C _ #
```

The trace is stable for a given file and input. It is available to embedders through the optional trace vector on `phonemize()`.

## Matching and precedence

1. The input is split into words at whitespace and punctuation. `, . ; : ? !` and `…` become pauses; quotes, brackets, slashes and dashes only separate words.
2. A word is looked up in the lexicon first. Lookup is ASCII case-insensitive, so `Velta`, `velta` and `VELTA` share an entry. A lexicon hit supplies IPA directly and skips the grapheme phase.
3. Otherwise the ordered `grapheme-rule`s run on the lowercased spelling, then the grapheme table is applied left to right, longest spelling first. With `grapheme sh ʃ`, `grapheme s s` and `grapheme h`, the word `sha` is `ʃ a`, not `s a` with a silent `h`.
4. The ordered `phoneme-rule`s run on the mapped sequence, whether it came from the lexicon or the grapheme phase.
5. If no grapheme matches, `strict` reports the offending spelling; `lenient` skips one UTF-8 character and continues.

A word gap is inserted between pronounced words, and closing `?` still marks the utterance-final rise.

## Realization overrides

Overrides are applied to every parsed phoneme with the same name, after the universal IPA mapping and after allophone rules:

| Key | Effect |
|-----|--------|
| `duration-scale` | Multiplies the phoneme duration (must be positive). |
| `amplitude` | Sets the per-phoneme amplitude (must not be negative). |
| `pitch-start` | Sets the starting F0 multiplier. |
| `pitch-end` | Sets the ending F0 multiplier. |
| `formant-scale` | Multiplies F1–F4, including a diphthong's end bands. |

For example:

```text
phoneme a formant-scale=1.04 duration-scale=1.15
phoneme ʃ duration-scale=1.10
```

These are deliberate approximations. They do not change the universal IPA definition, so another language or a plain `--ipa` render is unaffected.

## Inventory fallback and strictness

`strict` makes the inventory a contract: any phoneme produced after rewrite rules must have a `phoneme` declaration. This catches both a romanisation that accidentally emits a sound outside the planned inventory and an allophone whose replacement was not added to the inventory. The error names the closest declared phoneme:

```text
formant: phoneme "z" is not declared in the Strict Example inventory (nearest declared phoneme: "s")
```

```text
name Strict Example
strict
phoneme a
phoneme t
phoneme ɾ
grapheme a a
grapheme t t
phoneme-rule t > ɾ / V _ V
```

In `lenient` mode an undeclared phoneme is replaced by the **nearest declared phoneme**, judged by the articulatory/acoustic features Formant already carries (segment kind, voicing, F1–F4 and duration). The CLI prints a warning:

```text
warning: phoneme "z" is outside the Thalen inventory; using nearest declared phoneme "s"
```

The match is deterministic: declarations are considered in sorted symbol order and a strict improvement is required, so ties resolve identically on every platform. The replacement copies the declared phoneme's realization but keeps the original's stress, tone and lexical pitch. If no declaration can be parsed into a usable phoneme, the universal realization is kept. Embedders can collect the warnings through the optional `warnings` vector on `phonemize()`.

`--list-phonemes` reflects the active definition: with `--lang-file` it prints the declared symbols, sorted, instead of the universal inventory (see [`examples/thalen.lang`](../examples/thalen.lang)).

## Typology defaults

A conlang file can set language-level defaults as data:

```text
name Thalen
lenient
tone none
stress fixed
rhythm syllable
rate 0.95
```

| Directive | Values | Effect |
|-----------|--------|--------|
| `tone` | `none`, `simple`, `complex` | Recorded as language metadata. |
| `stress` | `none`, `fixed`, `free` | `fixed` gives the first vowel of every word a default pitch onset and amplitude lift. |
| `rhythm` | `stress`, `syllable`, `mora` | Class metadata; names the fallback class and a built-in profile for `--rhythm auto`. |
| `rhythm-vocalic-npvi` | two positive numbers `MIN MAX` (`MAX` ≤ 200) | Vocalic nPVI target band. |
| `rhythm-intervocalic-rpvi` | two positive numbers `MIN MAX` (`MAX` ≤ 500) | Intervocalic rPVI target band in milliseconds. |
| `rhythm-strength` | number in `[0, 1]` | Fraction of the gap to the target band closed per iteration. |
| `rate` | positive number | Multiplies every segment's duration. |

`tone` remains declarative: it is parsed, validated and available to embedders through `LanguageDefinition::typology` without imposing F0 targets. `stress=fixed` and `rate` change the rendered phonemes immediately. `rhythm` and its dials are also parsed and exposed as typology data, but they impose no durational targets during an ordinary render: they become active only when the caller opts in with `--rhythm auto` (or `resolveRhythmProfile()` in the library). `auto` prefers complete language-file dials, then a tag-specific built-in calibration (`en` or `es`), then the generic class profile named by `rhythm`. Without a rhythm selection, the metadata changes nothing.

A conlang can therefore carry its own calibration:

```text
name Velta
tag x-velta
rhythm syllable
rhythm-vocalic-npvi 34 44
rhythm-intervocalic-rpvi 50 60
rhythm-strength 0.8
```

```sh
build/formant --lang-file my.lang --rhythm auto --text "Velta tata." --output velta.wav
```

The dials must form ordered bands, and `rhythm-strength` must lie in `[0, 1]`; malformed values fail with a line number. See [docs/rhythm-classes.md](rhythm-classes.md) for the target bands, the duration pass and the CLI.

The defaults are applied after rewrite rules and realization overrides, and after inventory fallback, so a substituted phoneme keeps the language's rate and stress.

## What this format does not do

- It does not implement SCA category substitution, metathesis, optional environment elements, wildcard contexts, rule exceptions or nonce bracket classes. Classes are literal sets; replacements are literal sequences.
- Rule environments do not cross word boundaries or pauses.
- There is no automatic tone assignment or free-stress placement. Write tone/stress in the IPA of a word entry, map a grapheme to an IPA sequence containing them, or use `stress=fixed` for a default initial stress. An allophone replacement uses the universal realization of the replacement; unchanged phonemes keep their original prosody.
- There is no number expansion or per-feature override. Seeded phonotactic word generation lives in a separate `--gibberish` front end (see [docs/gibberish.md](gibberish.md)); it can draw its C/V/N inventories from this file's `class` directives or phoneme inventory.
- Rule lines cannot carry trailing `#` comments, because `#` is the boundary token.
- An unsupported tag, malformed line or unknown override fails loudly with a line number instead of being ignored.
- `--lang-file`, and therefore `--trace`, applies to text input. `--ipa`, `--xsampa` and `--phonemes` remain language-independent.

## Built-in Spanish number words

Spanish cardinals (0–9999) and ordinals (1–10, masculine and feminine) are shipped as data in `data/language/spanish_numbers.txt` and embedded at configure time. Each `cardinal N WORDS` line gives the spelling of one number; `hundred H WORDS` gives the hundreds prefixes (`100` is *cien*, `101` is the *ciento* prefix before a remainder); `ordinal N MASCULINE FEMININE` gives the ordinal words used after `º` and `ª`. Multi-word spellings such as `treinta y uno` are kept whole. `thousand 1000 mil` gives the thousands word; 2000–9000 are the digit's cardinal followed by *mil*. `currency SIGN SINGULAR PLURAL GENDER` gives the unit read with a number before or after its sign (`1 €` → *un euro*; `$5` → *cinco dólares*; `21£` → *veintiuna libras*); GENDER sets the apocope and the feminine forms. `month N NAME` gives the month names used for day/month/year dates such as `15/03/2026`; day 1 reads as *primero*. Only a complete d/m/yyyy with a four-digit year is rewritten. `time quarter|half|hour-one WORDS` gives the clock words for H:MM times (`3:30` → *las tres y media*, `1:15` → *la una y cuarto*); hours outside 1–12 keep their digits. `abbreviation KEY WORDS` gives a whole-word abbreviation, written with its dot and in lower case (`sr.` → *señor*); matching ignores case, and letters inside a longer word are never expanded. Editing the file changes the reading after a rebuild; the front end has no number words of its own.

## Built-in Italian number words (v1)

Italian cardinals (0–9999) are shipped in `data/language/italian_numbers.txt` and embedded at configure time as `formant/italian_data.h`. Italian writes compounds as one word, so composition joins without spaces: `1100` is *millecento*, `2026` is *duemilaventisei*. The elided forms (*ventuno*, *ventotto*, *trentatré*) are listed in full, so no elision rule is in code. `stress NAME INDEX` gives a lexicon exception: the 0-based vowel nucleus that is stressed when plain penultimate stress is wrong (for example `stress telefono 0`).

## Built-in Welsh number words (v1)

Welsh cardinals (0–9999) are shipped in `data/language/welsh_numbers.txt` and embedded at configure time as `formant/welsh_data.h`. Welsh writes numbers as separate words with a linking word: `101` is *cant ac un*, `1900` is *mil naw cant*. `cardinal N` lines give 0–99, `hundred H` and `thousand T` lines give the spelled prefixes, with mutated forms such as *dau gant* and *tair mil* listed whole. `stress NAME INDEX` is a lexicon exception: the 0-based syllable stressed when plain penultimate stress is wrong (for example `stress cymraeg 1`).

Mutations and consonant length are not part of v1. Dates, whole-hour times, currency and abbreviations are read as described in the section on dates, times, money and abbreviations below.

Sourcing (Wikipedia *Welsh numerals* and *Welsh phonology*): 2000 is *dwy fil*; 41 is *deugain ac un*; 200–900 and 1000 are as listed. Vocalised *w* is [ʊ]; final-syllable *y* is [ɨ] and non-final *y* is [ə]; *Cymraeg* and *Caerdydd* are stressed on the final syllable, so their lexicon entries stay. Still unverified: 3000–9000 (*tair mil*, *pedair mil* etc.; Languages and Numbers gives *tri mil* and *pedwar mil*, which conflicts), 42–49 (extrapolated from 41), 51–59, 99 and the other 2-digit forms. Omniglot returned HTTP 403 and could not be checked. Consonant length is not marked.
## Built-in Scottish Gaelic number words and front end (v1)

Scottish Gaelic (`gd`) cardinals (0–9999) are shipped in `data/language/gaelic_numbers.txt` and embedded at configure time as `formant/gaelic_data.h`. The file has three line kinds: `cardinal N PHRASE` for 0–99, `hundred H PHRASE` for the hundreds digit and `thousand T PHRASE` for the thousands digit. Values 0–9999 are joined with spaces (`2026` is *dhà mhìle sia air fhichead*, `101` is *ceud aon*). The `word SPELLING IPA` lines are the exception lexicon; v1 has only `is`.

What v1 covers: broad and slender consonants (a, o, u broad; e, i slender; s before a slender vowel is ʃ; l and n slender are ʎ and ɲ), the lenition digraphs (`bh`, `mh`, `dh`, `gh`, `th`, `ph`, `fh`, `ch`), `ng` as ŋ, vowel pairs (`ao`, `eu`, `ea`, `ei`, `oi`, `ui`), length from grave accents (`à è ì ò ù`), and initial stress.

Dialect and limits:
- Western (north-western) Scottish Gaelic, which the Wikipedia phonology article discusses most. Its statement that plain stops are unaspirated and voiceless applies to the north-west; the same article says east and south dialects voice them. The b/d/g values are therefore one dialect's choice, not a universal fact.
- `fh` is silent everywhere (Wikipedia phonology: lenited f is "silent"). `dh`/`gh` are [ɣ] broad and [j] slender, `th` is [h], and `mh` is [w] broad and [v] slender; these are unverified against a phonology source.
- Palatal stops are not modelled; slender consonants use the plain stop.
- Vowel pairs checked against Wikipedia phonology: `ao` [ɯː] and `ei` [e] match; `oi` uses [ɔ] (source also lists [ɤ]). `eu` ([eː] or [ia], dialect-dependent), `ea` ([ʲa], [e] or [ɛ]) and `ui` ([u], [ɯi] or [uːi]) are not changed: the source does not settle one value, so `eu` ([ɛu]) and `ui` ([ɯ]) remain assumptions.
- Acute accents (á é í ó ú) do not mark length.
- Numbers: 21–99 use the traditional vigesimal *unit air tens* linking word, for example *aon air fhichead* (21), *dhà air fhichead* (22) and *aon deug air fhichead* (31). The linking word is `air`, not `is`. Units with 40–90 (for example 41, 51) are built by the same pattern without a source check. Newer *fichead 's a* forms are not generated.
- The teens after `dhà` lenite: *dhà dheug* (12), confirmed by learngaelic.net's numbers page, and the Wikipedia Scottish Gaelic grammar counting form (*a dhà dheug*).
- `ceud aon` gets no conjunction between hundreds and the rest; this is not checked.
- Not handled: ordinal day forms, minutes other than the forms listed below, vowel-pair checks against accents (for example *fhèin*), and lenition or eclipsis from grammar.

Sources checked (pages opened unless noted):
- Wiktionary *air fhichead* and *fichead* entries: *air* is the linking word in *trì air fhichead* (23) and *trì deug air fhichead* (33), and *deich air fhichead* is 30. The *fichead 's a* forms are given as a separate option.
- learngaelic.net `fichead-facal/ff-numbers.jsp`: *dhà dheug*, lenited deug after dhà.
- Wikipedia "Scottish Gaelic grammar": counting form *a dhà dheug* (12).
- Wikipedia "Scottish Gaelic phonology": vowel and consonant values quoted above.
- Not opened: Omniglot and polyglotclub (403), Wikipedia Scottish Gaelic numerals (404), Highland Council toolkit (404), learngaelic grammar_hacks (no 21+ forms). Am Faclair Beag and Dwelly were not reached.

## Built-in Irish number words and exceptions (v1)

Irish cardinals (0-9999) and a small exceptions lexicon are shipped in `data/language/irish_numbers.txt` and embedded at configure time as `formant/irish_data.h`. The number words are the counting (a-prefix) forms, used in isolation and joined by spaces: `101` is *céad a haon*, `2026` is *dhá mhíle fiche a sé*. Directives:

- `cardinal N WORDS` gives 0-99 (`cardinal 0 nialas`, `cardinal 11 a haon déag`).
- `hundred D WORDS` and `thousand D WORDS` give the multiplier form for digits 1-9 (`hundred 2 dhá chéad`, `thousand 2 dhá mhíle`).
- `word WORD IPA` is a lexicon exception that bypasses the spelling rules (`word agus ˈaɡəsˠ`).

Only the counting forms are used; counted-noun forms and initial mutations are not. Sourcing: `dhá chéad`, `ceithre chéad`, `ocht gcéad` (in *ocht gcéad déag*), `dhá mhíle` and `ceithre mhíle` were checked against focloir.ie. `trí chéad`, `seacht gcéad`, `naoi gcéad`, `trí mhíle`, `seacht míle`, `ocht míle` and `naoi míle` are not yet checked against an opened page (see the header of the data file).

## Dates, times, money and abbreviations (Italian, Welsh, Irish, Scottish Gaelic)

These four front ends rewrite a few kinds of text before the word loop, in this order: money, then `d/m/yyyy` dates, then `h:mm` clock times, then abbreviations. Anything a rule does not match is read as before. The parsing is shared; the words and the phrase order belong to each language:

- `month N NAME` gives the month used in a date. Irish gives the genitive form that follows *de*, with lenition or prothesis included.
- `hour N WORDS` gives the spoken hour for 12-hour languages (Welsh, Irish, Scottish Gaelic).
- `phrase NAME WORDS` gives the fixed words of a language (for example Italian `hour-one l'una`, Irish `quarter ceathrú tar éis`).
- `money SIGN ONE SINGULAR PLURAL` gives the unit for a sign written before its amount (`€1`, `$2`, `£3`). `ONE` is used for amount 1. Words have no spaces; use the singular for both singular and plural in languages whose numerals take a singular noun.
- `abbreviation KEY WORDS` gives a token. The key is lower case and may end with its dot (`sig.`, `ecc.`); a token written without its final dot also matches (`Sig.ra` and `Sig.ra.` both use `sig.ra`).

| Language | Dates | Clock times | Money | Abbreviations |
| --- | --- | --- | --- | --- |
| Italian (`it`) | *il quindici marzo duemilaventisei*; day 1 is *il primo* | 24-hour; *le quattordici e mezza*, *le tredici e un quarto*, *l'una*, *mezzanotte*; other minutes as *e* + cardinal | *dodici euro*, *un euro*, *due dollari*, *una sterlina* | *sig.*, *sig.ra*, *sig.na*, *dott.*, *dott.ssa*, *prof.*, *prof.ssa*, *ing.*, *avv.*, *pag.*, *ecc.* |
| Welsh (`cy`) | days 1–10 ordinal (*y trydydd o Fai 2023*), other days cardinal, then month and year | whole hours on 12 hours: *tri o'r gloch*; other minutes are not read | *dau punt* (singular after numerals) | *e.e.*, *h.y.*, *etc.* |
| Irish (`ga`) | *an chéad lá de Mhárta…* and *an dara lá…* for days 1–2, other days cardinal (*an cúig de Mhárta…*) | whole hours, `:15` and `:30` on 12 hours: *a trí a chlog*, *ceathrú tar éis a trí*, *leathuair tar éis a trí* | *aon euro*, *aon dollar*, *aon punt* | *uas.*, *dr.*, *srl.*, *etc.* |
| Scottish Gaelic (`gd`) | day cardinal, month, year cardinal | whole hours on 12 hours, as *uair* counts: *trì uairean*, *dà uair dheug* | *aon euro*, *aon dolar*, *aon phunnd* | *msaa.*, *etc.* |

Not yet supported, and listed here so they are not mistaken for done:

- Ordinal day forms are listed only where a source confirms them: Welsh days 1–10 (*y cyntaf*, *yr ail*, *y trydydd*, … *y degfed*, with the month after *o* soft-mutated, as in *y trydydd o Fai*; the forms match two sources) and Irish days 1–2 (*an chéad lá*, *an dara lá*). Every other day is spoken as a cardinal. Irish *an tríú lá* and the Welsh 11–31 forms are not listed until a grammar confirms them.
- Welsh, Irish and Scottish Gaelic times outside the forms above are not rewritten: `3:10` is passed to the word loop unchanged. Welsh `:15` and `:30`, and Gaelic `:15` and `:30`, are not read.
- Money with a decimal part (`£5.50`) keeps the whole token for the word loop.
- Words that are not confirmed against a source, and so need checking before they are relied on: Irish month genitives after *de* (Aibreán, Iúil, Lúnasa, Samhain, Nollaig), Irish *leathuair tar éis* and *ceathrú tar éis*, Irish *uas.* and *dr.*, the Gaelic month forms and *uair* counts for 11 and 12, the Gaelic money words *dolar* and *phunnd*, and the Welsh abbreviations *h.y.* and *e.e.*. The sources checked during this work were learner references and dictionary pages (Omniglot, PolyglotClub, Transparent's Irish blog, focloir.ie for Irish numerals); they conflict in places, so these forms need a grammar or dictionary check. Dialect differences are not modelled.
