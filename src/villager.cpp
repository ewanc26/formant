#include "formant/villager.h"

#include "formant/gibberish.h"
#include "formant/voice_file.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace formant {
namespace {

std::string lower(std::string value) {
    std::transform(
        value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string trim(std::string value) {
    const std::size_t start = value.find_first_not_of(" \t");
    if (start == std::string::npos) {
        return {};
    }
    const std::size_t end = value.find_last_not_of(" \t");
    return value.substr(start, end - start + 1);
}

bool hasLineBreak(std::string_view value) {
    return value.find('\n') != std::string_view::npos ||
           value.find('\r') != std::string_view::npos;
}

[[noreturn]] void fail(std::size_t line, const std::string &message) {
    throw std::invalid_argument("villager line " + std::to_string(line) +
                                ": " + message);
}

std::string number(double value) {
    std::ostringstream out;
    out << std::setprecision(17) << value;
    return out.str();
}

// Uniform double in [lo, hi] from an explicit SeededRng draw.
double uniformRange(SeededRng &rng, double lo, double hi) {
    constexpr double kScale = 1.0 / 16777216.0;
    const double t = static_cast<double>(rng.next() >> 8) * kScale;
    return lo + (hi - lo) * t;
}

} // namespace

VillagerVoiceProfile makeVillagerProfile(std::string_view id, uint32_t seed,
                                         std::string_view languageTag,
                                         std::string_view basePreset) {
    if (id.empty() || hasLineBreak(id)) {
        throw std::invalid_argument(
            "villager id must be non-empty and single-line");
    }
    if (hasLineBreak(languageTag)) {
        throw std::invalid_argument("language tag must be single-line");
    }

    VillagerVoiceProfile profile;
    profile.id = std::string(id);
    profile.languageTag = std::string(languageTag);
    profile.base = std::string(basePreset);
    profile.seed = seed;
    profile.voice = voicePreset(basePreset);
    profile.voice.name = profile.id;

    SeededRng rng(seed);
    // Keep voiced presets inside safe pitch/tract/rate bands; preserve whisper
    // (pitch == 0) as unvoiced so its character stays intact.
    if (profile.voice.pitch > 0.0) {
        const double semitones = uniformRange(rng, -5.0, 6.0);
        const double factor = std::pow(2.0, semitones / 12.0);
        profile.voice.pitch = std::clamp(profile.voice.pitch * factor, 75.0,
                                         320.0);
    }
    profile.voice.formantScale = std::clamp(
        profile.voice.formantScale * uniformRange(rng, 0.86, 1.18), 0.72, 1.45);
    profile.voice.rate =
        std::clamp(profile.voice.rate * uniformRange(rng, 0.85, 1.18), 0.6,
                   1.75);
    profile.voice.declination =
        std::clamp(uniformRange(rng, 0.06, 0.22), 0.0, 0.3);
    profile.voice.vibratoRate = uniformRange(rng, 3.8, 6.8);
    profile.voice.vibratoDepth = uniformRange(rng, 0.0, 18.0);
    if (profile.voice.pitch > 0.0) {
        profile.voice.breathiness =
            std::clamp(profile.voice.breathiness + uniformRange(rng, 0.0, 0.08),
                       0.0, 0.15);
    }
    profile.voice.nasality =
        std::clamp(profile.voice.nasality + uniformRange(rng, 0.0, 0.18), 0.0,
                   0.35);
    profile.voice.jitterCents = uniformRange(rng, 0.0, 5.0);
    profile.voice.shimmerDepth = uniformRange(rng, 0.0, 0.03);
    return profile;
}

std::string serializeVillagerProfile(const VillagerVoiceProfile &profile) {
    if (profile.id.empty() || hasLineBreak(profile.id)) {
        throw std::invalid_argument(
            "villager id must be non-empty and single-line");
    }
    if (hasLineBreak(profile.languageTag)) {
        throw std::invalid_argument("language tag must be single-line");
    }
    // Validate base preset name so we never emit an unloadable record.
    (void)voicePreset(profile.base);

    std::ostringstream out;
    out << "schema " << VillagerVoiceProfile::kSchema << "\n"
        << "id " << profile.id << "\n";
    if (!profile.languageTag.empty()) {
        out << "language-tag " << profile.languageTag << "\n";
    }
    out << "base " << profile.base << "\n"
        << "seed " << profile.seed << "\n";
    for (const VoiceParameter &parameter : voiceParameters()) {
        out << parameter.name << " "
            << number(voiceParameter(profile.voice, parameter.name)) << "\n";
    }
    out << "taper-ceiling " << (profile.voice.taperCeiling ? "true" : "false")
        << "\n";
    return out.str();
}

VillagerVoiceProfile parseVillagerProfile(std::string_view text) {
    VillagerVoiceProfile profile;
    int schema = 0;
    bool hasBase = false;
    std::vector<std::pair<std::string, double>> overrides;
    bool hasTaper = false;
    bool taperValue = true;

    std::istringstream stream{std::string(text)};
    std::string lineText;
    std::size_t line = 0;
    while (std::getline(stream, lineText)) {
        ++line;
        if (!lineText.empty() && lineText.back() == '\r') {
            lineText.pop_back();
        }
        const std::size_t comment = lineText.find('#');
        if (comment != std::string::npos) {
            lineText.erase(comment);
        }
        const std::string stripped = trim(lineText);
        if (stripped.empty()) {
            continue;
        }
        std::istringstream fields(stripped);
        std::string key;
        fields >> key;
        const std::string name = lower(key);

        if (name == "id" || name == "language-tag" || name == "base") {
            std::string rest;
            std::getline(fields, rest);
            const std::string value = trim(rest);
            if (value.empty()) {
                fail(line, name + " needs a value");
            }
            if (name == "id") {
                profile.id = value;
            } else if (name == "language-tag") {
                profile.languageTag = value;
            } else {
                profile.base = value;
                hasBase = true;
            }
            continue;
        }

        std::string value;
        if (!(fields >> value)) {
            fail(line, "directive " + key + " needs a value");
        }
        if (name == "schema") {
            char *end = nullptr;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            if (end != value.c_str() + value.size() ||
                parsed != VillagerVoiceProfile::kSchema) {
                fail(line, "unsupported villager schema '" + value +
                               "' (expected " +
                               std::to_string(VillagerVoiceProfile::kSchema) +
                               ")");
            }
            schema = static_cast<int>(parsed);
        } else if (name == "seed") {
            if (!value.empty() && value.front() == '-') {
                fail(line, "seed must be an unsigned 32-bit integer");
            }
            char *end = nullptr;
            const unsigned long long parsed =
                std::strtoull(value.c_str(), &end, 10);
            if (end != value.c_str() + value.size() || parsed > 0xffffffffull) {
                fail(line, "invalid seed '" + value + "'");
            }
            profile.seed = static_cast<uint32_t>(parsed);
        } else if (name == "taper-ceiling") {
            const std::string flag = lower(value);
            if (flag == "true" || flag == "1") {
                taperValue = true;
            } else if (flag == "false" || flag == "0") {
                taperValue = false;
            } else {
                fail(line, "taper-ceiling needs true or false");
            }
            hasTaper = true;
        } else {
            bool known = false;
            for (const VoiceParameter &parameter : voiceParameters()) {
                if (parameter.name == name) {
                    known = true;
                    break;
                }
            }
            if (!known) {
                fail(line, "unknown parameter '" + key + "'");
            }
            char *end = nullptr;
            const double parsed = std::strtod(value.c_str(), &end);
            if (end != value.c_str() + value.size() || !std::isfinite(parsed)) {
                fail(line, "invalid number '" + value + "' for " + name);
            }
            Voice scratch;
            try {
                setVoiceParameter(scratch, name, parsed);
            } catch (const std::invalid_argument &error) {
                fail(line, error.what());
            }
            overrides.emplace_back(name, parsed);
        }
        std::string extra;
        if (fields >> extra) {
            fail(line, "unexpected extra value '" + extra + "'");
        }
    }

    if (schema != VillagerVoiceProfile::kSchema) {
        throw std::invalid_argument(
            "villager profile requires 'schema " +
            std::to_string(VillagerVoiceProfile::kSchema) + "'");
    }
    if (profile.id.empty()) {
        throw std::invalid_argument("villager profile requires 'id'");
    }
    if (!hasBase) {
        profile.base = "neutral";
    }
    profile.voice = voicePreset(profile.base);
    profile.voice.name = profile.id;
    for (const auto &entry : overrides) {
        setVoiceParameter(profile.voice, entry.first, entry.second);
    }
    if (hasTaper) {
        profile.voice.taperCeiling = taperValue;
    }
    return profile;
}

VillagerVoiceProfile loadVillagerProfile(const std::string &path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot open villager profile: " + path);
    }
    std::ostringstream source;
    source << file.rdbuf();
    if (file.bad()) {
        throw std::runtime_error("cannot read villager profile: " + path);
    }
    try {
        return parseVillagerProfile(source.str());
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(path + ": " + error.what());
    }
}

std::vector<Phoneme>
phonemizeForVillager(std::string_view text, const VillagerVoiceProfile &profile,
                     const LanguageDefinition &language,
                     std::vector<std::string> *trace,
                     std::vector<std::string> *warnings) {
    if (!profile.languageTag.empty() && !language.tag.empty() &&
        profile.languageTag != language.tag) {
        throw std::invalid_argument(
            "villager '" + profile.id + "' expects language tag '" +
            profile.languageTag + "', got '" + language.tag + "'");
    }
    return phonemize(text, language, trace, warnings);
}

} // namespace formant
