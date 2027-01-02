#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "formant/language.h"
#include "formant/phoneme.h"
#include "formant/voice.h"

namespace formant {

// A small, serialisable per-speaker profile designed to live in a game save
// file alongside a reference to a shared language definition (languageTag).
//
// Split of responsibilities:
//   - LanguageDefinition (loaded from a .lang file, e.g. exported by
//     Esoterica) owns shared language data: phoneme inventory, phonotactics,
//     grapheme/phoneme rewrite rules, word lexicon, per-phoneme realization
//     overrides and typology defaults (tone, stress, rhythm, rate).
//   - VillagerVoiceProfile owns individual speaker traits: base preset, seed,
//     and the resolved Voice parameters (pitch, formantScale, rate,
//     breathiness, nasality, vibrato, declination, jitter/shimmer, etc.).
struct VillagerVoiceProfile {
    static constexpr int kSchema = 1;

    std::string id;               // stable speaker identifier (e.g. "mira")
    std::string languageTag;      // matches LanguageDefinition::tag
    std::string base = "neutral"; // built-in preset name
    uint32_t seed = 0;            // deterministic seed used to derive traits
    Voice voice;                  // resolved speaker synthesis parameters
};

// Deterministically derives a distinct villager voice profile from `seed` and
// `basePreset` using an explicit local xorshift32 PRNG (no clock, no globals).
// Parameters stay inside Formant's documented safe ranges so different seeds
// sound like distinct speakers of the same language.
VillagerVoiceProfile makeVillagerProfile(std::string_view id, uint32_t seed,
                                         std::string_view languageTag = "",
                                         std::string_view basePreset = "neutral");

// Serialises `profile` as a compact line-oriented text record suitable for
// storing directly in a save file. Doubles are written with 17 significant
// digits so save/restore round-trips IEEE-754 values bit-for-bit.
std::string serializeVillagerProfile(const VillagerVoiceProfile &profile);

// Parses a serialised villager profile produced by serializeVillagerProfile().
// Validates schema, required fields, preset name and every numeric parameter
// against Formant's hard bounds. Throws std::invalid_argument with a line
// number on malformed input.
VillagerVoiceProfile parseVillagerProfile(std::string_view text);

// File convenience wrapper around parseVillagerProfile().
VillagerVoiceProfile loadVillagerProfile(const std::string &path);

// Converts `text` to phonemes using `language`, verifying that if both
// `profile.languageTag` and `language.tag` are non-empty they match. The
// returned sequence already includes language-level realization overrides and
// typology defaults (rate, fixed stress), ready for Synthesizer(profile.voice).
std::vector<Phoneme>
phonemizeForVillager(std::string_view text, const VillagerVoiceProfile &profile,
                     const LanguageDefinition &language,
                     std::vector<std::string> *trace = nullptr,
                     std::vector<std::string> *warnings = nullptr);

} // namespace formant
