#include "language_internal.h"

#include "formant/gaelic_data.h"
#include "formant/italian_data.h"
#include "formant/welsh_data.h"
#include "formant/irish_data.h"
#include "formant/language_data.h"

#include <algorithm>
#include <array>
#include <map>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "formant/ipa.h"
#include "formant/language.h"

namespace formant {
namespace {

// ---------------------------------------------------------------------------
// UTF-8 helpers. Text is decoded explicitly so Spanish accents never depend on
// the process locale.
// ---------------------------------------------------------------------------

bool decodeUtf8(std::string_view text, size_t &pos, uint32_t &codePoint) {
    if (pos >= text.size()) {
        return false;
    }
    const auto byte = [&](size_t at) {
        return static_cast<unsigned char>(text[at]);
    };
    const uint32_t first = byte(pos);
    if (first < 0x80) {
        codePoint = first;
        ++pos;
        return true;
    }
    int extra = 0;
    uint32_t value = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        extra = 1;
        value = first & 0x1Fu;
    } else if (first >= 0xE0 && first <= 0xEF) {
        extra = 2;
        value = first & 0x0Fu;
    } else if (first >= 0xF0 && first <= 0xF4) {
        extra = 3;
        value = first & 0x07u;
    } else {
        return false;
    }
    if (pos + static_cast<size_t>(extra) >= text.size()) {
        return false;
    }
    for (int i = 1; i <= extra; ++i) {
        const uint32_t next = byte(pos + static_cast<size_t>(i));
        if ((next & 0xC0u) != 0x80u) {
            return false;
        }
        value = (value << 6) | (next & 0x3Fu);
    }
    if ((extra == 2 && value < 0x800) || (extra == 3 && value < 0x10000) ||
        value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        return false;
    }
    codePoint = value;
    pos += static_cast<size_t>(extra) + 1;
    return true;
}

std::string asciiLower(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char c : text) {
        result.push_back(
            static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c));
    }
    return result;
}

uint32_t lowerCodePoint(uint32_t codePoint) {
    if (codePoint >= 'A' && codePoint <= 'Z') {
        return codePoint + ('a' - 'A');
    }
    switch (codePoint) {
    case 0x00C1: // Á
        return 0x00E1;
    case 0x00C9: // É
        return 0x00E9;
    case 0x00CD: // Í
        return 0x00ED;
    case 0x00D3: // Ó
        return 0x00F3;
    case 0x00DA: // Ú
        return 0x00FA;
    case 0x00DC: // Ü
        return 0x00FC;
    case 0x00D1: // Ñ
        return 0x00F1;
    default:
        return codePoint;
    }
}

bool isLatinLetter(uint32_t codePoint) {
    if ((codePoint >= 'a' && codePoint <= 'z') ||
        (codePoint >= 'A' && codePoint <= 'Z')) {
        return true;
    }
    // Latin-1 letters, excluding the multiplication and division signs.
    if (codePoint >= 0x00C0 && codePoint <= 0x00FF && codePoint != 0x00D7 &&
        codePoint != 0x00F7) {
        return true;
    }
    // Latin Extended-A, enough for the accented letters used by European
    // languages even though only the Spanish set is interpreted today.
    return codePoint >= 0x0100 && codePoint <= 0x017F;
}

bool isAsciiDigit(uint32_t codePoint) {
    return codePoint >= '0' && codePoint <= '9';
}

bool isWordCodePoint(uint32_t codePoint) {
    return isLatinLetter(codePoint) || isAsciiDigit(codePoint);
}

// ---------------------------------------------------------------------------
// Castilian Spanish phonology.
// ---------------------------------------------------------------------------

uint32_t baseVowel(uint32_t codePoint) {
    switch (codePoint) {
    case 0x00E1: // á
        return 'a';
    case 0x00E9: // é
        return 'e';
    case 0x00ED: // í
        return 'i';
    case 0x00F3: // ó
        return 'o';
    case 0x00FA: // ú
    case 0x00FC: // ü
        return 'u';
    default:
        return codePoint;
    }
}

bool isAccentedVowel(uint32_t codePoint) {
    return codePoint == 0x00E1 || codePoint == 0x00E9 || codePoint == 0x00ED ||
           codePoint == 0x00F3 || codePoint == 0x00FA;
}

bool isOralVowel(uint32_t codePoint) {
    codePoint = baseVowel(codePoint);
    return codePoint == 'a' || codePoint == 'e' || codePoint == 'i' ||
           codePoint == 'o' || codePoint == 'u';
}

// A final y is the vowel /i/ (rey, buey); elsewhere it is the consonant /ʝ/.
bool isStressVowelAt(const std::vector<uint32_t> &word, size_t index) {
    if (isOralVowel(word[index])) {
        return true;
    }
    return baseVowel(word[index]) == 'y' && index + 1 == word.size();
}

bool isStrongAt(const std::vector<uint32_t> &word, size_t index) {
    const uint32_t vowel = baseVowel(word[index]);
    return vowel == 'a' || vowel == 'e' || vowel == 'o';
}

// The u in que/qui and gue/gui is part of the consonant digraph, not a
// syllable nucleus. The diaeresis (güe/güi) deliberately keeps its u.
bool isSilentU(const std::vector<uint32_t> &word, size_t index) {
    if (word[index] != 'u' || index == 0 || index + 1 >= word.size()) {
        return false;
    }
    const uint32_t previous = word[index - 1];
    if (previous != 'q' && previous != 'g') {
        return false;
    }
    const uint32_t next = baseVowel(word[index + 1]);
    return next == 'e' || next == 'i';
}

bool combineIntoNucleus(const std::vector<uint32_t> &word, size_t first,
                        size_t second) {
    // Two strong vowels are separate syllables (po-e-ta); every other pair
    // forms a diphthong or triphthong.
    return !(isStrongAt(word, first) && isStrongAt(word, second));
}

bool hasNucleusNeighbour(const std::vector<uint32_t> &word, size_t index) {
    if (index > 0 && !isSilentU(word, index - 1) &&
        isStressVowelAt(word, index - 1) &&
        combineIntoNucleus(word, index - 1, index)) {
        return true;
    }
    if (index + 1 < word.size() && isStressVowelAt(word, index + 1) &&
        combineIntoNucleus(word, index, index + 1)) {
        return true;
    }
    return false;
}

// Returns the index of the stressed vowel, or npos for a word without
// vowels. A written acute accent wins; otherwise Spanish stresses the
// penultimate syllable when the word ends in a vowel, n or s, and the final
// syllable otherwise.
size_t stressVowelIndex(const std::vector<uint32_t> &word) {
    constexpr size_t none = std::string::npos;
    for (size_t i = 0; i < word.size(); ++i) {
        if (isAccentedVowel(word[i])) {
            return i;
        }
    }

    std::vector<std::vector<size_t>> nuclei;
    for (size_t i = 0; i < word.size(); ++i) {
        if (!isStressVowelAt(word, i) || isSilentU(word, i)) {
            continue;
        }
        if (!nuclei.empty() && nuclei.back().back() + 1 == i &&
            combineIntoNucleus(word, nuclei.back().back(), i)) {
            nuclei.back().push_back(i);
        } else {
            nuclei.push_back({i});
        }
    }
    if (nuclei.empty()) {
        return none;
    }

    size_t nucleus = nuclei.size() - 1;
    const uint32_t finalBase = baseVowel(word.back());
    const bool endsLikePenultimate = isStressVowelAt(word, word.size() - 1) ||
                                     finalBase == 'n' || finalBase == 's';
    if (endsLikePenultimate && nucleus > 0) {
        --nucleus;
    }

    // A strong vowel carries the stress inside a diphthong. A weak+weak
    // nucleus (ui, iu) stresses its second element.
    for (size_t index : nuclei[nucleus]) {
        if (isStrongAt(word, index)) {
            return index;
        }
    }
    return nuclei[nucleus].back();
}

std::string_view digitIpa(uint32_t digit) {
    switch (digit) {
    case 0:
        return "\u02C8\u03B8e\u027Eo"; // cero
    case 1:
        return "\u02C8uno"; // uno
    case 2:
        return "\u02C8dos"; // dos
    case 3:
        return "\u02C8t\u027Ees"; // tres
    case 4:
        return "\u02C8kwat\u027Eo"; // cuatro
    case 5:
        return "\u02C8\u03B8i\u014Bko"; // cinco
    case 6:
        return "\u02C8sejs"; // seis
    case 7:
        return "\u02C8sjete"; // siete
    case 8:
        return "\u02C8ot\u0283o"; // ocho
    default:
        return "\u02C8nwebe"; // nueve
    }
}

std::string spanishWordIpa(const std::vector<uint32_t> &word) {
    if (word.empty()) {
        return {};
    }
    const size_t stressed = stressVowelIndex(word);
    const size_t count = word.size();
    std::string ipa;
    ipa.reserve(count * 2);

    const auto baseAt = [&](size_t index) { return baseVowel(word[index]); };
    const auto nextBase = [&](size_t index) -> uint32_t {
        return index + 1 < count ? baseAt(index + 1) : 0;
    };
    const auto prevBase = [&](size_t index) -> uint32_t {
        return index > 0 ? baseAt(index - 1) : 0;
    };
    const auto emitVowel = [&](size_t index) {
        const uint32_t vowel = baseAt(index);
        std::string symbol(1, static_cast<char>(vowel));
        if ((vowel == 'i' || vowel == 'u') && index != stressed &&
            hasNucleusNeighbour(word, index)) {
            symbol = vowel == 'i' ? "j" : "w";
        }
        if (index == stressed) {
            ipa += "\u02C8";
        }
        ipa += symbol;
    };

    for (size_t i = 0; i < count; ++i) {
        const uint32_t cp = word[i];

        if (isAsciiDigit(cp)) {
            ipa += digitIpa(cp - '0');
            continue;
        }
        if (cp == 0x00F1) { // ñ
            ipa += "\u0272";
            continue;
        }
        if (isOralVowel(cp)) {
            emitVowel(i);
            continue;
        }

        switch (cp) {
        case 'b':
        case 'v':
            ipa += "b";
            break;
        case 'c':
            if (i + 1 < count && word[i + 1] == 'h') {
                // ch is a single affricate, not /k/ plus a silent h.
                ipa += "t\u0361\u0283";
                ++i;
            } else {
                ipa +=
                    (nextBase(i) == 'e' || nextBase(i) == 'i') ? "\u03B8" : "k";
            }
            break;
        case 'd':
            ipa += "d";
            break;
        case 'f':
            ipa += "f";
            break;
        case 'g':
            if (nextBase(i) == 'e' || nextBase(i) == 'i') {
                ipa += "x";
            } else if (i + 2 < count && word[i + 1] == 'u' &&
                       (baseAt(i + 2) == 'e' || baseAt(i + 2) == 'i')) {
                // gu + front vowel: the u is silent (guerra, guitarra).
                ipa += "g";
                ++i;
            } else {
                ipa += "g";
            }
            break;
        case 'h':
            // Silent in Spanish.
            break;
        case 'j':
            ipa += "x";
            break;
        case 'k':
            ipa += "k";
            break;
        case 'l':
            if (i + 1 < count && word[i + 1] == 'l') {
                // Yeísmo: ll is one palatal approximant, not two laterals.
                ipa += "\u029D";
                ++i;
            } else {
                ipa += "l";
            }
            break;
        case 'm':
            ipa += "m";
            break;
        case 'n':
            ipa += "n";
            break;
        case 'p':
            ipa += "p";
            break;
        case 'q':
            ipa += "k";
            if (i + 2 < count && word[i + 1] == 'u' &&
                (baseAt(i + 2) == 'e' || baseAt(i + 2) == 'i')) {
                ++i;
            }
            break;
        case 'r':
            if (i + 1 < count && word[i + 1] == 'r') {
                ipa += "r";
                ++i;
            } else if (i == 0 || prevBase(i) == 'l' || prevBase(i) == 'n' ||
                       prevBase(i) == 's') {
                // Word-initial and post-nasal/lateral r is the trill.
                ipa += "r";
            } else {
                ipa += "\u027E";
            }
            break;
        case 's':
            ipa += "s";
            break;
        case 't':
            ipa += "t";
            break;
        case 'w':
            ipa += "w";
            break;
        case 'x':
            ipa += "ks";
            break;
        case 'y':
            if (i + 1 == count) {
                ipa += (i > 0 && isStressVowelAt(word, i - 1)) ? "j" : "i";
            } else {
                ipa += "\u029D";
            }
            break;
        case 'z':
            ipa += "\u03B8";
            break;
        default:
            break;
        }
    }
    return ipa;
}

std::vector<Phoneme> spanishPhonemes(std::string_view text);

// Spanish number words come from data/language/spanish_numbers.txt, embedded
// at configure time. The table is parsed once into an immutable value.
struct SpanishNumberTable {
    std::array<std::string, 100> cardinal;
    std::array<std::string, 10> hundreds; // index 1 holds the "ciento" prefix
    std::string hundredExact;             // 100 -> cien
    std::string thousand;                 // 1000 -> mil
    std::array<std::string, 13> months; // index 1-12
    std::map<std::string, std::string> abbreviations; // lower-case key -> words
    std::string timeQuarter;
    std::string timeHalf;
    std::string timeHourOne;
    struct Currency {
        std::string singular;
        std::string plural;
        bool feminine = false;
    };
    std::map<uint32_t, Currency> currencies; // sign code point -> unit
    std::array<std::string, 11> ordinalMasculine;
    std::array<std::string, 11> ordinalFeminine;
};

const SpanishNumberTable &spanishNumberTable() {
    static const SpanishNumberTable table = [] {
        SpanishNumberTable parsed;
        std::istringstream lines{std::string(detail::kBuiltinSpanishNumberData)};
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream fields(line);
            std::string key;
            unsigned value = 0;
            fields >> key;
            if (key == "abbreviation") {
                std::string written;
                std::string words;
                fields >> written;
                std::getline(fields >> std::ws, words);
                parsed.abbreviations[written] = words;
                continue;
            }
            if (key == "time") {
                std::string name;
                std::string words;
                fields >> name;
                std::getline(fields >> std::ws, words);
                if (name == "quarter") {
                    parsed.timeQuarter = words;
                } else if (name == "half") {
                    parsed.timeHalf = words;
                } else if (name == "hour-one") {
                    parsed.timeHourOne = words;
                }
                continue;
            }
            if (key == "currency") {
                // "currency SIGN SINGULAR PLURAL GENDER" has no number.
                std::string sign;
                SpanishNumberTable::Currency unit;
                std::string gender;
                fields >> sign >> unit.singular >> unit.plural >> gender;
                uint32_t code = 0;
                size_t at = 0;
                if (!sign.empty() && decodeUtf8(sign, at, code)) {
                    unit.feminine = gender == "feminine";
                    parsed.currencies[code] = unit;
                }
                continue;
            }
            fields >> value;
            if (key == "month" && value >= 1 && value <= 12) {
                std::getline(fields >> std::ws, parsed.months[value]);
            } else if (key == "cardinal" && value < 100) {
                std::string words;
                std::getline(fields >> std::ws, words);
                parsed.cardinal[value] = words;
            } else if (key == "hundred" && value == 100) {
                std::getline(fields >> std::ws, parsed.hundredExact);
            } else if (key == "hundred" && value >= 101 && value <= 900 &&
                       value % 100 == 1) {
                std::getline(fields >> std::ws, parsed.hundreds[1]);
            } else if (key == "hundred" && value >= 200 && value <= 900 &&
                       value % 100 == 0) {
                std::getline(fields >> std::ws, parsed.hundreds[value / 100]);
            } else if (key == "thousand" && value == 1000) {
                std::getline(fields >> std::ws, parsed.thousand);
            } else if (key == "ordinal" && value >= 1 && value <= 10) {
                std::string masculine;
                std::string feminine;
                fields >> masculine >> feminine;
                parsed.ordinalMasculine[value] = masculine;
                parsed.ordinalFeminine[value] = feminine;
            }
        }
        for (unsigned n = 0; n < 100; ++n) {
            if (parsed.cardinal[n].empty()) {
                throw std::logic_error("spanish_numbers: missing cardinal");
            }
        }
        return parsed;
    }();
    return table;
}

// Castilian cardinal for 0-9999. Thousands read as "mil" (1000) or "N mil"
// (2000-9000) before a 0-999 remainder. Hundreds use "cien" for exactly 100,
// "ciento" before a remainder for 101-199, and the doscientos... forms otherwise.
std::string spanishCardinal(unsigned value) {
    const SpanishNumberTable &table = spanishNumberTable();
    if (value >= 1000) {
        const unsigned th = value / 1000;
        const unsigned rest = value % 1000;
        std::string text = th == 1 ? table.thousand
                                   : spanishCardinal(th) + " " + table.thousand;
        if (rest != 0) {
            text += " ";
            text += spanishCardinal(rest);
        }
        return text;
    }
    const unsigned h = value / 100;
    const unsigned r = value % 100;
    if (h == 0) {
        return table.cardinal[r];
    }
    std::string text;
    if (h == 1) {
        text = r == 0 ? table.hundredExact : table.hundreds[1];
    } else {
        text = table.hundreds[h];
    }
    if (r != 0) {
        text += " ";
        text += table.cardinal[r];
    }
    return text;
}

// A number with a currency unit: "un euro", "veintiún dólares" and, for a
// feminine unit, "veintiuna libras" and "una libra". The apocope drops the
// final o of uno before the noun.
std::string spanishCurrencyPhrase(unsigned value, const SpanishNumberTable::Currency &unit) {
    if (value == 1) {
        return std::string(unit.feminine ? "una " : "un ") + unit.singular;
    }
    std::string number = spanishCardinal(value);
    constexpr std::string_view veintiuno = "veintiuno";
    constexpr std::string_view uno = " uno";
    if (number.size() >= veintiuno.size() &&
        number.compare(number.size() - veintiuno.size(), veintiuno.size(), veintiuno) == 0) {
        number.replace(number.size() - veintiuno.size(), veintiuno.size(),
                       unit.feminine ? "veintiuna" : "veintiún");
    } else if (number.size() >= uno.size() &&
               number.compare(number.size() - uno.size(), uno.size(), uno) == 0) {
        number.replace(number.size() - uno.size(), uno.size(),
                       unit.feminine ? " una" : " un");
    }
    return number + " " + unit.plural;
}

// A standalone run of up to four ASCII digits is read as a Spanish cardinal
// ("21" -> veintiuno, "1984" -> mil novecientos ochenta y cuatro). Runs with a
// leading zero and longer runs keep the digit-by-digit reading.
bool spanishCardinalValue(const std::vector<uint32_t> &word, unsigned &value) {
    if (word.empty() || word.size() > 4) {
        return false;
    }
    if (word.size() > 1 && word[0] == '0') {
        return false;
    }
    value = 0;
    for (uint32_t cp : word) {
        if (!isAsciiDigit(cp)) {
            return false;
        }
        value = value * 10 + static_cast<unsigned>(cp - '0');
    }
    return true;
}

// Spanish ordinals 1-10. A number followed by º or ª is read as an ordinal;
// anything else falls back to the cardinal or digit reading.
std::string_view spanishOrdinal(unsigned value, bool feminine) {
    const SpanishNumberTable &table = spanishNumberTable();
    return feminine ? table.ordinalFeminine[value] : table.ordinalMasculine[value];
}

// Whole-word abbreviations from the data table ("Sr." -> señor). A run of ASCII
// letters followed by a dot is replaced when its lower-case form, with the dot,
// is in the table. Other text, including letters inside longer words, is kept.
std::string expandSpanishAbbreviations(std::string_view text) {
    const auto isLetter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };
    const auto &table = spanishNumberTable().abbreviations;
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        const bool startsWord = isLetter(text[i]) && (i == 0 || !isLetter(text[i - 1]));
        if (startsWord) {
            size_t end = i;
            std::string key;
            while (end < text.size() && isLetter(text[end])) {
                key += static_cast<char>(text[end] >= 'A' && text[end] <= 'Z'
                                             ? text[end] - 'A' + 'a'
                                             : text[end]);
                ++end;
            }
            if (end < text.size() && text[end] == '.') {
                key += '.';
                const auto hit = table.find(key);
                // An abbreviation ends at its dot: "Sr." matches, "Sr.a" does not
                // when the letter after the dot starts a longer token.
                if (hit != table.end()) {
                    out += hit->second;
                    i = end + 1;
                    continue;
                }
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

// H:MM clock times on the 12-hour clock ("3:30" -> las tres y media). Hours
// 1-12 and two-digit minutes are rewritten; ":15" and ":30" use cuarto and
// media; other minutes are read as cardinals. Anything else keeps its colon.
std::string expandSpanishTimes(std::string_view text) {
    const SpanishNumberTable &table = spanishNumberTable();
    const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        if (isDigit(text[i]) && (i == 0 || !isDigit(text[i - 1]))) {
            size_t p = i;
            unsigned hour = 0;
            size_t hourDigits = 0;
            while (p < text.size() && isDigit(text[p]) && hourDigits < 3) {
                hour = hour * 10 + static_cast<unsigned>(text[p] - '0');
                ++hourDigits;
                ++p;
            }
            bool ok = hourDigits >= 1 && hourDigits <= 2 && p + 2 < text.size() &&
                      text[p] == ':' && isDigit(text[p + 1]) && isDigit(text[p + 2]) &&
                      (p + 3 == text.size() || !isDigit(text[p + 3]));
            if (ok && hour >= 1 && hour <= 12) {
                const unsigned minute = static_cast<unsigned>(
                    (text[p + 1] - '0') * 10 + (text[p + 2] - '0'));
                if (minute <= 59) {
                    std::string phrase = hour == 1 ? table.timeHourOne
                                                   : "las " + spanishCardinal(hour);
                    if (minute == 15) {
                        phrase += " y " + table.timeQuarter;
                    } else if (minute == 30) {
                        phrase += " y " + table.timeHalf;
                    } else if (minute != 0) {
                        phrase += " y " + spanishCardinal(minute);
                    }
                    out += phrase;
                    i = p + 3;
                    continue;
                }
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

// Day/month/year dates ("15/03/2026") are spelled before the word loop:
// "quince de marzo de dos mil veintiséis". Day 1 is "primero". Only a complete
// d/m/yyyy with a day 1-31, a month 1-12 and a four-digit year is rewritten; any
// other slash is left alone.
std::string expandSpanishDates(std::string_view text) {
    const SpanishNumberTable &table = spanishNumberTable();
    const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        const bool startsNumber =
            isDigit(text[i]) && (i == 0 || !isDigit(text[i - 1]));
        if (startsNumber) {
            size_t p = i;
            unsigned day = 0;
            unsigned month = 0;
            unsigned year = 0;
            size_t dayDigits = 0;
            while (p < text.size() && isDigit(text[p]) && dayDigits < 3) {
                day = day * 10 + static_cast<unsigned>(text[p] - '0');
                ++dayDigits;
                ++p;
            }
            bool ok = dayDigits >= 1 && dayDigits <= 2 && p < text.size() && text[p] == '/';
            size_t monthDigits = 0;
            if (ok) {
                ++p;
                while (p < text.size() && isDigit(text[p]) && monthDigits < 3) {
                    month = month * 10 + static_cast<unsigned>(text[p] - '0');
                    ++monthDigits;
                    ++p;
                }
                ok = monthDigits >= 1 && monthDigits <= 2 && p < text.size() && text[p] == '/';
            }
            size_t yearDigits = 0;
            if (ok) {
                ++p;
                while (p < text.size() && isDigit(text[p]) && yearDigits < 5) {
                    year = year * 10 + static_cast<unsigned>(text[p] - '0');
                    ++yearDigits;
                    ++p;
                }
                ok = yearDigits == 4 && (p == text.size() || !isDigit(text[p])) &&
                     day >= 1 && day <= 31 && month >= 1 && month <= 12;
            }
            if (ok) {
                out += day == 1 ? std::string("primero") : spanishCardinal(day);
                out += " de " + table.months[month] + " de " + spanishCardinal(year);
                i = p;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

std::vector<Phoneme> spanishPhonemesCore(std::string_view text) {
    std::vector<Phoneme> result;
    std::vector<uint32_t> word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };

    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        unsigned value = 0;
        if (spanishCardinalValue(word, value)) {
            // Re-enter the front end on the spelled-out words; they contain no
            // digits, so this cannot recurse back here.
            const std::vector<Phoneme> spelled =
                spanishPhonemes(spanishCardinal(value));
            result.insert(result.end(), spelled.begin(), spelled.end());
            if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                Phoneme gap = *gapPhoneme;
                gap.name = "|";
                gap.duration = 0.035;
                result.push_back(gap);
            }
            word.clear();
            return;
        }
        const std::string ipa = spanishWordIpa(word);
        if (!ipa.empty()) {
            const std::vector<Phoneme> phonemes = parseIpa(ipa);
            result.insert(result.end(), phonemes.begin(), phonemes.end());
            if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                Phoneme gap = *gapPhoneme;
                gap.name = "|";
                gap.duration = 0.035;
                result.push_back(gap);
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        cp = lowerCodePoint(cp);
        if (isWordCodePoint(cp)) {
            word.push_back(cp);
            continue;
        }
        unsigned amount = 0;
        const auto &currencies = spanishNumberTable().currencies;
        if (spanishCardinalValue(word, amount) &&
            (cp == ' ' || currencies.count(cp) != 0)) {
            // "5 €", "5€" and "5 $": the sign follows, after optional spaces.
            // Only a space or the sign itself can lead to it, so "5, €" keeps
            // its pause.
            size_t signPos = pos;
            if (cp == ' ') {
                while (signPos < text.size() && text[signPos] == ' ') {
                    ++signPos;
                }
            }
            const SpanishNumberTable::Currency *unit = nullptr;
            if (currencies.count(cp) != 0) {
                unit = &currencies.at(cp);
            } else if (signPos < text.size()) {
                size_t probe = signPos;
                uint32_t sign = 0;
                if (decodeUtf8(text, probe, sign) && currencies.count(sign) != 0) {
                    unit = &currencies.at(sign);
                    pos = probe;
                }
            }
            if (unit != nullptr) {
                word.clear();
                const std::vector<Phoneme> spelled =
                    spanishPhonemes(spanishCurrencyPhrase(amount, *unit));
                result.insert(result.end(), spelled.begin(), spelled.end());
                if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                    Phoneme gap = *gapPhoneme;
                    gap.name = "|";
                    gap.duration = 0.035;
                    result.push_back(gap);
                }
                continue;
            }
        }
        // A sign before the number: "€5", "$5", "£5". Only at the start of a
        // word, and only for a number of up to four digits without a leading zero.
        if (word.empty() && currencies.count(cp) != 0) {
            size_t digitsEnd = pos;
            std::vector<uint32_t> digits;
            while (digitsEnd < text.size() && text[digitsEnd] >= '0' && text[digitsEnd] <= '9' &&
                   digits.size() < 5) {
                digits.push_back(static_cast<uint32_t>(text[digitsEnd]));
                ++digitsEnd;
            }
            const bool endsNumber =
                digitsEnd == text.size() || !(text[digitsEnd] >= '0' && text[digitsEnd] <= '9');
            if (endsNumber && spanishCardinalValue(digits, amount)) {
                pos = digitsEnd;
                const std::vector<Phoneme> spelled =
                    spanishPhonemes(spanishCurrencyPhrase(amount, currencies.at(cp)));
                result.insert(result.end(), spelled.begin(), spelled.end());
                if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                    Phoneme gap = *gapPhoneme;
                    gap.name = "|";
                    gap.duration = 0.035;
                    result.push_back(gap);
                }
                continue;
            }
        }
        unsigned ordinal = 0;
        if ((cp == 0x00BA || cp == 0x00AA) && spanishCardinalValue(word, ordinal) &&
            ordinal >= 1 && ordinal <= 10) {
            // "3º" / "3ª": the ordinal word replaces the digits and the mark.
            const std::vector<Phoneme> spelled = spanishPhonemes(
                spanishOrdinal(ordinal, cp == 0x00AA));
            result.insert(result.end(), spelled.begin(), spelled.end());
            if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                Phoneme gap = *gapPhoneme;
                gap.name = "|";
                gap.duration = 0.035;
                result.push_back(gap);
            }
            word.clear();
            continue;
        }
        flush();
        if (cp == ',') {
            appendPause(",");
        } else if (cp == '?') {
            appendPause("?");
        } else if (cp == '!') {
            appendPause("!");
        } else if (cp == '.' || cp == ';' || cp == ':' || cp == 0x2026) {
            appendPause(".");
        }
        // Inverted ¿/¡, quotation marks and dashes only separate words.
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

std::vector<Phoneme> spanishPhonemes(std::string_view text) {
    return spanishPhonemesCore(
        expandSpanishTimes(expandSpanishDates(expandSpanishAbbreviations(text))));
}

// ---------------------------------------------------------------------------
// User-defined language files.
// ---------------------------------------------------------------------------

std::string_view trimView(std::string_view text) {
    size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::vector<std::string> splitFields(std::string_view line) {
    std::vector<std::string> fields;
    size_t pos = 0;
    while (pos < line.size()) {
        while (pos < line.size() &&
               std::isspace(static_cast<unsigned char>(line[pos]))) {
            ++pos;
        }
        if (pos == line.size()) {
            break;
        }
        size_t stop = pos;
        while (stop < line.size() &&
               !std::isspace(static_cast<unsigned char>(line[stop]))) {
            ++stop;
        }
        fields.emplace_back(line.substr(pos, stop - pos));
        pos = stop;
    }
    return fields;
}

std::string joinFields(const std::vector<std::string> &fields, size_t begin) {
    std::string result;
    for (size_t i = begin; i < fields.size(); ++i) {
        if (!result.empty()) {
            result.push_back(' ');
        }
        result += fields[i];
    }
    return result;
}

[[noreturn]] void languageFileError(size_t line, const std::string &message) {
    throw std::invalid_argument("line " + std::to_string(line) + ": " +
                                message);
}

double languageFileNumber(std::string_view text, size_t line) {
    if (text.empty()) {
        languageFileError(line, "missing number");
    }
    const std::string copy(text);
    char *end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(value)) {
        languageFileError(line, "invalid number: " + copy);
    }
    return value;
}

void applyPhonemeOverride(Phoneme &phoneme, const PhonemeOverride &changes) {
    if (changes.durationScale) {
        phoneme.duration *= *changes.durationScale;
    }
    if (changes.amplitude) {
        phoneme.amplitude = *changes.amplitude;
    }
    if (changes.pitchStart) {
        phoneme.pitchStart = *changes.pitchStart;
    }
    if (changes.pitchEnd) {
        phoneme.pitchEnd = *changes.pitchEnd;
    }
    if (changes.formantScale) {
        for (FormantBand &band : phoneme.bands) {
            band.frequency *= *changes.formantScale;
        }
        if (phoneme.hasEndBands) {
            for (FormantBand &band : phoneme.endBands) {
                band.frequency *= *changes.formantScale;
            }
        }
    }
}

using RuleClasses = std::unordered_map<std::string, std::vector<std::string>>;

struct RuleItem {
    bool boundary = false;
    // A literal has one alternative; a category has one alternative per
    // member. Alternatives are stored longest first for greedy matching.
    std::vector<std::vector<std::string>> alternatives;
};

struct RewriteRule {
    std::vector<RuleItem> pattern;
    std::vector<std::string> replacement;
    std::vector<RuleItem> before;
    std::vector<RuleItem> after;
    std::string text;
};

struct RuleToken {
    std::string symbol;
    size_t source = static_cast<size_t>(-1);
};

constexpr size_t noRuleSource = static_cast<size_t>(-1);

std::vector<std::string> splitGraphemeUnits(std::string_view text) {
    std::vector<std::string> units;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t start = pos;
        uint32_t codePoint = 0;
        if (!decodeUtf8(text, pos, codePoint)) {
            throw std::invalid_argument("invalid UTF-8 in language rule");
        }
        units.emplace_back(text.substr(start, pos - start));
    }
    return units;
}

std::vector<std::string> ruleUnits(std::string_view token, bool graphemePhase) {
    if (graphemePhase) {
        return splitGraphemeUnits(token);
    }
    return {std::string(token)};
}

RuleItem makeRuleItem(const std::string &token, bool graphemePhase,
                      const RuleClasses &classes, bool allowBoundary) {
    RuleItem item;
    if (token == "#") {
        if (!allowBoundary) {
            throw std::invalid_argument(
                "boundary '#' is only allowed in a rule environment");
        }
        item.boundary = true;
        return item;
    }

    if (const auto found = classes.find(token); found != classes.end()) {
        for (const std::string &member : found->second) {
            item.alternatives.push_back(ruleUnits(member, graphemePhase));
        }
    } else {
        item.alternatives.push_back(ruleUnits(token, graphemePhase));
    }
    if (item.alternatives.empty() || item.alternatives.front().empty()) {
        throw std::invalid_argument("rule item is empty");
    }
    std::stable_sort(item.alternatives.begin(), item.alternatives.end(),
                     [](const std::vector<std::string> &left,
                        const std::vector<std::string> &right) {
                         return left.size() > right.size();
                     });
    return item;
}

RewriteRule compileRule(std::string_view body, bool graphemePhase,
                        const RuleClasses &classes) {
    const std::vector<std::string> fields = splitFields(body);
    if (fields.empty()) {
        throw std::invalid_argument("rule is empty");
    }

    const auto greater = std::find(fields.begin(), fields.end(), ">");
    if (greater == fields.end()) {
        throw std::invalid_argument("rule needs '>'");
    }
    if (std::find(greater + 1, fields.end(), ">") != fields.end()) {
        throw std::invalid_argument("rule has more than one '>'");
    }
    const auto slash = std::find(greater + 1, fields.end(), "/");
    if (slash != fields.end() &&
        std::find(slash + 1, fields.end(), "/") != fields.end()) {
        throw std::invalid_argument("rule has more than one '/'");
    }

    const size_t greaterIndex = static_cast<size_t>(greater - fields.begin());
    const size_t slashIndex = slash == fields.end()
                                  ? fields.size()
                                  : static_cast<size_t>(slash - fields.begin());
    if (greaterIndex == 0) {
        throw std::invalid_argument("rule needs a pattern");
    }
    if (greaterIndex + 1 == slashIndex) {
        throw std::invalid_argument(
            "rule needs a replacement; use 0 to delete");
    }

    RewriteRule rule;
    for (size_t i = 0; i < greaterIndex; ++i) {
        rule.pattern.push_back(
            makeRuleItem(fields[i], graphemePhase, classes, false));
    }

    const bool deletion =
        slashIndex == greaterIndex + 2 && fields[greaterIndex + 1] == "0";
    if (!deletion) {
        for (size_t i = greaterIndex + 1; i < slashIndex; ++i) {
            const std::string &unit = fields[i];
            if (unit == "0") {
                throw std::invalid_argument("0 must be the whole replacement");
            }
            if (unit == "#") {
                throw std::invalid_argument(
                    "boundary '#' cannot appear in a replacement");
            }
            if (classes.find(unit) != classes.end()) {
                throw std::invalid_argument("class \"" + unit +
                                            "\" cannot appear in a "
                                            "replacement");
            }
            const std::vector<std::string> units =
                ruleUnits(unit, graphemePhase);
            rule.replacement.insert(rule.replacement.end(), units.begin(),
                                    units.end());
        }
    }

    if (slashIndex < fields.size()) {
        const auto underscore =
            std::find(fields.begin() + slashIndex + 1, fields.end(), "_");
        if (underscore == fields.end()) {
            throw std::invalid_argument("rule environment needs '_'");
        }
        if (std::find(underscore + 1, fields.end(), "_") != fields.end()) {
            throw std::invalid_argument(
                "rule environment has more than one '_'");
        }
        const size_t underscoreIndex =
            static_cast<size_t>(underscore - fields.begin());
        for (size_t i = slashIndex + 1; i < underscoreIndex; ++i) {
            rule.before.push_back(
                makeRuleItem(fields[i], graphemePhase, classes, true));
        }
        for (size_t i = underscoreIndex + 1; i < fields.size(); ++i) {
            rule.after.push_back(
                makeRuleItem(fields[i], graphemePhase, classes, true));
        }
    }

    rule.text = std::string(body);
    return rule;
}

bool matchesAlternative(const std::vector<RuleToken> &tokens, size_t pos,
                        const std::vector<std::string> &alternative) {
    if (alternative.size() > tokens.size() - pos) {
        return false;
    }
    for (size_t i = 0; i < alternative.size(); ++i) {
        if (tokens[pos + i].symbol != alternative[i]) {
            return false;
        }
    }
    return true;
}

bool matchPattern(const std::vector<RuleToken> &tokens, size_t pos,
                  const std::vector<RuleItem> &items, size_t index,
                  size_t &end) {
    if (index == items.size()) {
        end = pos;
        return true;
    }
    const RuleItem &item = items[index];
    if (item.boundary) {
        return false;
    }
    for (const auto &alternative : item.alternatives) {
        if (matchesAlternative(tokens, pos, alternative) &&
            matchPattern(tokens, pos + alternative.size(), items, index + 1,
                         end)) {
            return true;
        }
    }
    return false;
}

bool matchBefore(const std::vector<RuleToken> &tokens, size_t end,
                 const std::vector<RuleItem> &items, size_t remaining) {
    if (remaining == 0) {
        return true;
    }
    const RuleItem &item = items[remaining - 1];
    if (item.boundary) {
        return end == 0 && matchBefore(tokens, 0, items, remaining - 1);
    }
    for (const auto &alternative : item.alternatives) {
        if (alternative.size() <= end &&
            matchesAlternative(tokens, end - alternative.size(), alternative) &&
            matchBefore(tokens, end - alternative.size(), items,
                        remaining - 1)) {
            return true;
        }
    }
    return false;
}

bool matchAfter(const std::vector<RuleToken> &tokens, size_t pos,
                const std::vector<RuleItem> &items, size_t index) {
    if (index == items.size()) {
        return true;
    }
    const RuleItem &item = items[index];
    if (item.boundary) {
        return pos == tokens.size() &&
               matchAfter(tokens, pos, items, index + 1);
    }
    for (const auto &alternative : item.alternatives) {
        if (matchesAlternative(tokens, pos, alternative) &&
            matchAfter(tokens, pos + alternative.size(), items, index + 1)) {
            return true;
        }
    }
    return false;
}

std::vector<RuleToken> applyRewriteRule(const std::vector<RuleToken> &input,
                                        const RewriteRule &rule,
                                        std::vector<std::string> *trace,
                                        std::string_view phase,
                                        size_t ruleIndex) {
    std::vector<RuleToken> output;
    output.reserve(input.size());
    size_t pos = 0;
    while (pos < input.size()) {
        size_t end = pos;
        if (matchPattern(input, pos, rule.pattern, 0, end) && end > pos &&
            matchBefore(input, pos, rule.before, rule.before.size()) &&
            matchAfter(input, end, rule.after, 0)) {
            if (trace != nullptr) {
                trace->push_back(std::string(phase) + " " +
                                 std::to_string(ruleIndex + 1) + " at " +
                                 std::to_string(pos) + ": " + rule.text);
            }
            for (const std::string &unit : rule.replacement) {
                output.push_back({unit, noRuleSource});
            }
            pos = end;
        } else {
            output.push_back(input[pos]);
            ++pos;
        }
    }
    return output;
}

std::vector<RuleToken>
applyRules(std::vector<RuleToken> tokens, const std::vector<std::string> &rules,
           bool graphemePhase, const RuleClasses &classes,
           std::vector<std::string> *trace, std::string_view phase) {
    for (size_t i = 0; i < rules.size(); ++i) {
        const RewriteRule rule = compileRule(rules[i], graphemePhase, classes);
        tokens = applyRewriteRule(tokens, rule, trace, phase, i);
    }
    return tokens;
}

std::string applyGraphemeRules(std::string_view word,
                               const LanguageDefinition &language,
                               std::vector<std::string> *trace) {
    if (language.graphemeRules.empty()) {
        return std::string(word);
    }
    std::vector<RuleToken> tokens;
    for (const std::string &unit : splitGraphemeUnits(word)) {
        tokens.push_back({unit, noRuleSource});
    }
    tokens = applyRules(std::move(tokens), language.graphemeRules, true,
                        language.classes, trace, "grapheme-rule");
    std::string result;
    for (const RuleToken &token : tokens) {
        result += token.symbol;
    }
    return result;
}

std::vector<Phoneme> applyPhonemeRules(const std::vector<Phoneme> &input,
                                       const LanguageDefinition &language,
                                       std::vector<std::string> *trace) {
    if (language.phonemeRules.empty()) {
        return input;
    }
    std::vector<RuleToken> tokens;
    tokens.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        tokens.push_back({input[i].name, i});
    }
    tokens = applyRules(std::move(tokens), language.phonemeRules, false,
                        language.classes, trace, "phoneme-rule");

    std::vector<Phoneme> result;
    for (const RuleToken &token : tokens) {
        if (token.source != noRuleSource) {
            result.push_back(input[token.source]);
            continue;
        }
        try {
            const std::vector<Phoneme> replacement = parseIpa(token.symbol);
            result.insert(result.end(), replacement.begin(), replacement.end());
        } catch (const std::invalid_argument &error) {
            throw std::invalid_argument(
                "invalid IPA in phoneme-rule replacement \"" + token.symbol +
                "\": " + error.what());
        }
    }
    return result;
}

// Distance over the articulatory/acoustic features already carried by every
// Phoneme. Formant bands are scaled so a band's own width, not raw Hz, decides
// closeness; a kind or voicing mismatch dominates. Ties are resolved by the
// caller in sorted declaration order, so the result is deterministic.
double featureDistance(const Phoneme &a, const Phoneme &b) {
    constexpr double kScales[4] = {400.0, 800.0, 1200.0, 1600.0};
    double distance = a.kind == b.kind ? 0.0 : 3.0;
    if (a.voiced != b.voiced) {
        distance += 1.0;
    }
    for (size_t i = 0; i < 4; ++i) {
        distance += std::min(
            std::fabs(a.bands[i].frequency - b.bands[i].frequency) / kScales[i],
            3.0);
    }
    distance += std::min(std::fabs(a.duration - b.duration) / 0.08, 1.0);
    return distance;
}

struct NearestPhoneme {
    std::string name;
    Phoneme phoneme;
    double distance = 0.0;
};

std::optional<NearestPhoneme>
nearestDeclared(const Phoneme &target, const LanguageDefinition &language) {
    std::vector<std::string> names;
    names.reserve(language.phonemes.size());
    for (const auto &entry : language.phonemes) {
        names.push_back(entry.first);
    }
    std::sort(names.begin(), names.end());

    std::optional<NearestPhoneme> best;
    for (const std::string &name : names) {
        try {
            const std::vector<Phoneme> parsed = parseIpa(name);
            if (parsed.empty()) {
                continue;
            }
            Phoneme candidate = parsed.front();
            applyPhonemeOverride(candidate, language.phonemes.at(name));
            const double distance = featureDistance(target, candidate);
            if (!best || distance < best->distance) {
                best = NearestPhoneme{name, candidate, distance};
            }
        } catch (const std::invalid_argument &) {
            // A declared symbol the universal mapper cannot parse cannot be a
            // realization target; inventory membership still uses its spelling.
        }
    }
    return best;
}

void finalizeConlangPhonemes(std::vector<Phoneme> &phonemes,
                             const LanguageDefinition &language,
                             std::vector<std::string> *warnings) {
    for (Phoneme &phoneme : phonemes) {
        const auto found = language.phonemes.find(phoneme.name);
        if (found != language.phonemes.end()) {
            applyPhonemeOverride(phoneme, found->second);
            continue;
        }
        const auto nearest = nearestDeclared(phoneme, language);
        if (language.strictInventory) {
            std::string message = "phoneme \"" + phoneme.name +
                                  "\" is not declared in the " + language.name +
                                  " inventory";
            if (nearest) {
                message +=
                    " (nearest declared phoneme: \"" + nearest->name + "\")";
            }
            throw std::invalid_argument(message);
        }
        if (!nearest) {
            continue;
        }
        Phoneme replacement = nearest->phoneme;
        replacement.name = nearest->name;
        // Keep the original suprasegmentals so stress, tone and lexical pitch
        // survive the substitution.
        replacement.amplitude = phoneme.amplitude;
        replacement.pitchStart = phoneme.pitchStart;
        replacement.pitchEnd = phoneme.pitchEnd;
        replacement.f0StartHz = phoneme.f0StartHz;
        replacement.f0EndHz = phoneme.f0EndHz;
        replacement.pitchRise = phoneme.pitchRise;
        const std::string message =
            "phoneme \"" + phoneme.name + "\" is outside the " + language.name +
            " inventory; using nearest declared phoneme \"" + nearest->name +
            "\"";
        if (warnings && std::find(warnings->begin(), warnings->end(),
                                  message) == warnings->end()) {
            warnings->push_back(message);
        }
        phoneme = replacement;
    }
    if (language.typology.rate) {
        for (Phoneme &phoneme : phonemes) {
            phoneme.duration *= *language.typology.rate;
        }
    }
}

std::vector<Phoneme> mapConlangWord(std::string_view word,
                                    const LanguageDefinition &language,
                                    std::vector<std::string> *trace,
                                    std::vector<std::string> *warnings) {
    const std::string key = asciiLower(word);
    std::vector<Phoneme> result;
    if (const auto found = language.words.find(key);
        found != language.words.end()) {
        result = parseIpa(found->second);
    } else {
        const std::string spelled = applyGraphemeRules(key, language, trace);

        size_t longest = 0;
        for (const auto &entry : language.graphemes) {
            longest = std::max(longest, entry.first.size());
        }

        size_t pos = 0;
        while (pos < spelled.size()) {
            bool matched = false;
            const size_t limit = std::min(longest, spelled.size() - pos);
            for (size_t length = limit; length > 0; --length) {
                const auto found =
                    language.graphemes.find(spelled.substr(pos, length));
                if (found == language.graphemes.end()) {
                    continue;
                }
                const std::vector<Phoneme> mapped = parseIpa(found->second);
                result.insert(result.end(), mapped.begin(), mapped.end());
                pos += length;
                matched = true;
                break;
            }
            if (matched) {
                continue;
            }

            size_t length = 1;
            while (pos + length < spelled.size() &&
                   (static_cast<unsigned char>(spelled[pos + length]) &
                    0xC0u) == 0x80u) {
                ++length;
            }
            if (language.strictInventory) {
                throw std::invalid_argument("no grapheme mapping for \"" +
                                            spelled.substr(pos, length) +
                                            "\" in " + language.name);
            }
            pos += length;
        }
    }

    result = applyPhonemeRules(result, language, trace);
    if (language.typology.stress == "fixed") {
        for (Phoneme &phoneme : result) {
            if (phoneme.kind == PhonemeKind::Voiced && phoneme.voiced) {
                phoneme.pitchStart = 1.12;
                phoneme.pitchEnd = 1.06;
                phoneme.amplitude = 1.15;
                break;
            }
        }
    }
    finalizeConlangPhonemes(result, language, warnings);
    return result;
}

bool isConlangPause(uint32_t codePoint) {
    return codePoint == ',' || codePoint == '.' || codePoint == ';' ||
           codePoint == ':' || codePoint == '?' || codePoint == '!' ||
           codePoint == 0x2026;
}

bool isConlangSeparator(uint32_t codePoint) {
    if (codePoint < 0x80) {
        return std::isspace(static_cast<unsigned char>(codePoint)) != 0 ||
               codePoint == '"' || codePoint == '(' || codePoint == ')' ||
               codePoint == '[' || codePoint == ']' || codePoint == '{' ||
               codePoint == '}' || codePoint == '/' || codePoint == '\\';
    }
    return codePoint == 0x201C || codePoint == 0x201D || codePoint == 0x2018 ||
           codePoint == 0x2019 || codePoint == 0x00AB || codePoint == 0x00BB ||
           codePoint == 0x2013 || codePoint == 0x2014;
}

std::vector<Phoneme> conlangPhonemes(std::string_view text,
                                     const LanguageDefinition &language,
                                     std::vector<std::string> *trace,
                                     std::vector<std::string> *warnings) {
    std::vector<Phoneme> result;
    std::string word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };

    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        const std::vector<Phoneme> mapped =
            mapConlangWord(word, language, trace, warnings);
        if (!mapped.empty()) {
            result.insert(result.end(), mapped.begin(), mapped.end());
            if (const Phoneme *gapPhoneme = findPhoneme("_")) {
                Phoneme gap = *gapPhoneme;
                gap.name = "|";
                gap.duration = 0.035;
                result.push_back(gap);
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        const size_t start = pos;
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        if (isConlangPause(cp)) {
            flush();
            if (cp == ',') {
                appendPause(",");
            } else if (cp == '?') {
                appendPause("?");
            } else if (cp == '!') {
                appendPause("!");
            } else {
                appendPause(".");
            }
        } else if (isConlangSeparator(cp)) {
            flush();
        } else {
            word.append(text.data() + start, pos - start);
        }
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

// ---------------------------------------------------------------------------
// Italian (v1): orthography, penultimate stress with written accents and a
// small stress lexicon, geminate consonants, and cardinals 0-9999. Dates,
// times, currency and abbreviations are not handled yet.

struct ItalianNumberTable {
    std::array<std::string, 100> cardinal;
    std::array<std::string, 10> hundreds; // index 1 is "cento"
    std::string mille;
    std::string mila;
    std::map<std::string, unsigned> stress; // unaccented letters -> nucleus index
};

const ItalianNumberTable &italianNumberTable() {
    static const ItalianNumberTable table = [] {
        ItalianNumberTable parsed;
        std::istringstream lines{std::string(detail::kBuiltinItalianNumberData)};
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream fields(line);
            std::string key;
            fields >> key;
            if (key == "stress") {
                std::string word;
                unsigned index = 0;
                fields >> word >> index;
                parsed.stress[word] = index;
                continue;
            }
            if (key == "thousands") {
                fields >> parsed.mila;
                continue;
            }
            unsigned value = 0;
            fields >> value;
            if (key == "cardinal" && value < 100) {
                std::getline(fields >> std::ws, parsed.cardinal[value]);
            } else if (key == "hundred" && value >= 100 && value <= 900 && value % 100 == 0) {
                std::getline(fields >> std::ws, parsed.hundreds[value / 100]);
            } else if (key == "thousand" && value == 1000) {
                std::getline(fields >> std::ws, parsed.mille);
            }
        }
        for (unsigned n = 0; n < 100; ++n) {
            if (parsed.cardinal[n].empty()) {
                throw std::logic_error("italian_numbers: missing cardinal");
            }
        }
        if (parsed.hundreds[1].empty() || parsed.mille.empty() || parsed.mila.empty()) {
            throw std::logic_error("italian_numbers: missing hundreds or thousands");
        }
        return parsed;
    }();
    return table;
}

// Italian cardinal for 0-9999. Compounds are one word: "millecento", "duemilaventuno".
std::string italianCardinal(unsigned value) {
    const ItalianNumberTable &table = italianNumberTable();
    if (value == 0) {
        return table.cardinal[0];
    }
    const unsigned thousands = value / 1000;
    const unsigned hundreds = (value / 100) % 10;
    const unsigned rest = value % 100;
    std::string text;
    if (thousands == 1) {
        text += table.mille;
    } else if (thousands > 1) {
        text += table.cardinal[thousands] + table.mila;
    }
    if (hundreds > 0) {
        text += table.hundreds[hundreds];
    }
    if (rest > 0) {
        text += table.cardinal[rest];
    }
    return text;
}

uint32_t italianBase(uint32_t cp) {
    switch (cp) {
    case 0xE0: // à
        return 'a';
    case 0xE8: // è
    case 0xE9: // é
        return 'e';
    case 0xEC: // ì
        return 'i';
    case 0xF2: // ò
    case 0xF3: // ó
        return 'o';
    case 0xF9: // ù
        return 'u';
    default:
        return cp;
    }
}

bool italianVowel(uint32_t cp) {
    switch (italianBase(cp)) {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
        return true;
    default:
        return false;
    }
}

bool italianAccented(uint32_t cp) {
    return italianVowel(cp) && italianBase(cp) != cp;
}

enum class ItalianRole { Consonant, Nucleus, Glide, Silent };

// Vowel quality: è and ò are open, é and ó are close; a bare e or o is open
// when stressed and close otherwise, the usual default for Italian text.
std::string italianVowelSymbol(uint32_t cp, bool stressed) {
    switch (cp) {
    case 0xE8: // è
        return "ɛ";
    case 0xE9: // é
        return "e";
    case 0xF2: // ò
        return "ɔ";
    case 0xF3: // ó
        return "o";
    }
    switch (italianBase(cp)) {
    case 'e':
        return stressed ? "ɛ" : "e";
    case 'o':
        return stressed ? "ɔ" : "o";
    default:
        return std::string(1, static_cast<char>(italianBase(cp)));
    }
}

std::string italianWordIpa(const std::vector<uint32_t> &word) {
    const size_t count = word.size();
    if (count == 0) {
        return {};
    }
    const auto base = [&](size_t index) { return italianBase(word[index]); };
    const auto vowelAt = [&](size_t index) {
        return index < count && italianVowel(word[index]);
    };

    // Classify each vowel letter. An unaccented i or u beside another vowel is
    // a glide. After c, g, sc and gli, an i before a vowel only marks the
    // palatal sound, so it is silent (ciao, cielo, gli).
    std::vector<ItalianRole> role(count, ItalianRole::Consonant);
    for (size_t i = 0; i < count; ++i) {
        if (!italianVowel(word[i])) {
            continue;
        }
        const uint32_t b = base(i);
        if (b == 'i' && !italianAccented(word[i]) && i > 0 && vowelAt(i + 1) &&
            (base(i - 1) == 'c' || base(i - 1) == 'g' ||
             (base(i - 1) == 'l' && i > 1 && base(i - 2) == 'g'))) {
            role[i] = ItalianRole::Silent;
        } else if ((b == 'i' || b == 'u') && !italianAccented(word[i]) &&
                   ((i > 0 && vowelAt(i - 1)) || vowelAt(i + 1))) {
            role[i] = ItalianRole::Glide;
        } else {
            role[i] = ItalianRole::Nucleus;
        }
    }

    std::vector<size_t> nuclei;
    for (size_t i = 0; i < count; ++i) {
        if (role[i] == ItalianRole::Nucleus) {
            nuclei.push_back(i);
        }
    }

    // Stress: a written accent wins; then the lexicon; then penultimate.
    size_t stressed = std::string::npos;
    for (size_t k = 0; k < nuclei.size(); ++k) {
        if (italianAccented(word[nuclei[k]])) {
            stressed = k;
        }
    }
    if (stressed == std::string::npos) {
        std::string key;
        for (uint32_t cp : word) {
            key += static_cast<char>(italianBase(cp));
        }
        const auto &lexicon = italianNumberTable().stress;
        const auto hit = lexicon.find(key);
        if (hit != lexicon.end() && hit->second < nuclei.size()) {
            stressed = hit->second;
        } else if (nuclei.size() >= 2) {
            stressed = nuclei.size() - 2;
        } else if (nuclei.size() == 1) {
            stressed = 0;
        }
    }
    const size_t stressedPos =
        stressed == std::string::npos ? std::string::npos : nuclei[stressed];

    std::string ipa;
    for (size_t i = 0; i < count; ++i) {
        if (role[i] == ItalianRole::Silent) {
            continue;
        }
        if (role[i] == ItalianRole::Glide) {
            ipa += base(i) == 'i' ? "j" : "w";
            continue;
        }
        if (role[i] == ItalianRole::Nucleus) {
            if (i == stressedPos) {
                ipa += "ˈ";
            }
            ipa += italianVowelSymbol(word[i], i == stressedPos);
            continue;
        }

        const uint32_t cp = word[i];
        const uint32_t next = i + 1 < count ? base(i + 1) : 0;
        const uint32_t afterNext = i + 2 < count ? base(i + 2) : 0;
        // A doubled consonant is a long consonant: "anno" -> a n n o with length.
        const auto single = [&](const char *sound) {
            ipa += sound;
            if (i + 1 < count && word[i + 1] == cp) {
                ipa += "ː";
                ++i;
            }
        };
        switch (cp) {
        case 'c':
            if (next == 'h') {
                ipa += "k";
                ++i;
            } else if (next == 'c' && (afterNext == 'e' || afterNext == 'i')) {
                // "cc" before e/i: a long palatal affricate ("accento").
                ipa += "t͡ʃː";
                ++i;
            } else if (next == 'e' || next == 'i') {
                ipa += "t͡ʃ";
            } else {
                single("k");
            }
            break;
        case 'g':
            if (next == 'h') {
                ipa += "g";
                ++i;
            } else if (next == 'n') {
                ipa += "ɲ";
                ++i;
            } else if (next == 'l' && afterNext == 'i') {
                ipa += "ʎ";
                ++i;
            } else if (next == 'g' && (afterNext == 'e' || afterNext == 'i')) {
                ipa += "d͡ʒː";
                ++i;
            } else if (next == 'e' || next == 'i') {
                ipa += "d͡ʒ";
            } else {
                single("g");
            }
            break;
        case 's':
            if (next == 'c' && (afterNext == 'e' || afterNext == 'i')) {
                ipa += "ʃ";
                ++i;
            } else if (next == 'c' && afterNext == 'h') {
                ipa += "sk";
                i += 2;
            } else {
                single("s");
            }
            break;
        case 'z':
            if (i + 1 < count && word[i + 1] == cp) {
                ipa += "t͡sː";
                ++i;
            } else {
                ipa += "t͡s";
            }
            break;
        case 'h':
            // Silent in Italian.
            break;
        case 'q':
            ipa += "k";
            break;
        case 'x':
            ipa += "ks";
            break;
        case 'j':
        case 'y':
            ipa += "j";
            break;
        case 'w':
        case 'v':
            ipa += "v";
            break;
        case 'b':
        case 'd':
        case 'f':
        case 'k':
        case 'l':
        case 'm':
        case 'n':
        case 'p':
        case 'r':
        case 't':
            single(std::string(1, static_cast<char>(cp)).c_str());
            break;
        default:
            break;
        }
    }
    return ipa;
}

std::vector<Phoneme> italianPhonemesCore(std::string_view text) {
    std::vector<Phoneme> result;
    std::vector<uint32_t> word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };
    const auto appendGap = [&]() {
        if (const Phoneme *gapPhoneme = findPhoneme("_")) {
            Phoneme gap = *gapPhoneme;
            gap.name = "|";
            gap.duration = 0.035;
            result.push_back(gap);
        }
    };
    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        bool allDigits = true;
        for (uint32_t cp : word) {
            allDigits = allDigits && isAsciiDigit(cp);
        }
        if (allDigits) {
            // Numbers read as words: up to four digits as a cardinal, longer
            // runs digit by digit.
            std::string spelled;
            if (word.size() <= 4 && (word.size() == 1 || word[0] != '0')) {
                unsigned value = 0;
                for (uint32_t cp : word) {
                    value = value * 10 + static_cast<unsigned>(cp - '0');
                }
                spelled = italianCardinal(value);
            } else {
                for (uint32_t cp : word) {
                    spelled += italianCardinal(static_cast<unsigned>(cp - '0')) + " ";
                }
            }
            const std::vector<Phoneme> phonemes = italianPhonemesCore(spelled);
            result.insert(result.end(), phonemes.begin(), phonemes.end());
            appendGap();
        } else {
            const std::string ipa = italianWordIpa(word);
            if (!ipa.empty()) {
                const std::vector<Phoneme> phonemes = parseIpa(ipa);
                result.insert(result.end(), phonemes.begin(), phonemes.end());
                appendGap();
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        cp = lowerCodePoint(cp);
        if (isWordCodePoint(cp)) {
            word.push_back(cp);
            continue;
        }
        flush();
        if (cp == ',') {
            appendPause(",");
        } else if (cp == '?') {
            appendPause("?");
        } else if (cp == '!') {
            appendPause("!");
        } else if (cp == '.' || cp == ';' || cp == ':' || cp == 0x2026) {
            appendPause(".");
        }
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

// ---------------------------------------------------------------------------
// Scottish Gaelic (v1): broad and slender consonants, initial stress, lenition
// digraphs, vowel length from grave accents, a small exception lexicon, and
// cardinals 0-9999. Western-leaning, with the approximations listed in
// docs/language-files.md. Dates, times and ordinals are not handled yet.

struct GaelicNumberTable {
    std::array<std::string, 100> cardinal;
    std::array<std::string, 10> hundreds;  // index 1 is "ceud"
    std::array<std::string, 10> thousands; // index 1 is "mìle"
    std::map<std::string, std::string> lexicon; // ASCII spelling -> IPA
};

const GaelicNumberTable &gaelicNumberTable() {
    static const GaelicNumberTable table = [] {
        GaelicNumberTable parsed;
        std::istringstream lines{std::string(detail::kBuiltinGaelicNumberData)};
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream fields(line);
            std::string key;
            fields >> key;
            if (key == "word") {
                std::string spelling;
                std::string ipa;
                fields >> spelling >> ipa;
                parsed.lexicon[spelling] = ipa;
                continue;
            }
            unsigned value = 0;
            fields >> value;
            std::string phrase;
            std::getline(fields >> std::ws, phrase);
            if (key == "cardinal" && value < 100) {
                parsed.cardinal[value] = phrase;
            } else if (key == "hundred" && value >= 1 && value <= 9) {
                parsed.hundreds[value] = phrase;
            } else if (key == "thousand" && value >= 1 && value <= 9) {
                parsed.thousands[value] = phrase;
            }
        }
        for (unsigned n = 0; n < 100; ++n) {
            if (parsed.cardinal[n].empty()) {
                throw std::logic_error("gaelic_numbers: missing cardinal");
            }
        }
        for (unsigned n = 1; n <= 9; ++n) {
            if (parsed.hundreds[n].empty() || parsed.thousands[n].empty()) {
                throw std::logic_error("gaelic_numbers: missing hundreds or thousands");
            }
        }
        return parsed;
    }();
    return table;
}

// Gaelic cardinal for 0-9999, as words separated by spaces: "dhà mhìle trì ceud ...".
std::string gaelicCardinal(unsigned value) {
    const GaelicNumberTable &table = gaelicNumberTable();
    if (value == 0) {
        return table.cardinal[0];
    }
    std::string text;
    const auto append = [&](const std::string &part) {
        if (!text.empty()) {
            text += ' ';
        }
        text += part;
    };
    if (value / 1000 > 0) {
        append(table.thousands[value / 1000]);
    }
    if ((value / 100) % 10 > 0) {
        append(table.hundreds[(value / 100) % 10]);
    }
    if (value % 100 > 0) {
        append(table.cardinal[value % 100]);
    }
    return text;
}

uint32_t gaelicBase(uint32_t cp) {
    switch (cp) {
    case 0xE0: // à
    case 0xE1: // á
        return 'a';
    case 0xE8: // è
    case 0xE9: // é
        return 'e';
    case 0xEC: // ì
    case 0xED: // í
        return 'i';
    case 0xF2: // ò
    case 0xF3: // ó
        return 'o';
    case 0xF9: // ù
    case 0xFA: // ú
        return 'u';
    default:
        return cp;
    }
}

bool gaelicVowel(uint32_t cp) {
    switch (gaelicBase(cp)) {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
        return true;
    default:
        return false;
    }
}

// Only grave accents mark length in v1; acute accents change nothing.
bool gaelicLong(uint32_t cp) {
    return cp == 0xE0 || cp == 0xE8 || cp == 0xEC || cp == 0xF2 || cp == 0xF9;
}

bool gaelicAccented(uint32_t cp) { return gaelicVowel(cp) && gaelicBase(cp) != cp; }

std::string gaelicVowelSymbol(uint32_t cp) {
    std::string symbol;
    switch (gaelicBase(cp)) {
    case 'a':
        symbol = "a";
        break;
    case 'e':
        symbol = cp == 0xE8 ? "ɛ" : "e"; // è is open
        break;
    case 'i':
        symbol = "i";
        break;
    case 'o':
        symbol = "ɔ"; // broad o is open-mid
        break;
    default:
        symbol = "u";
        break;
    }
    if (gaelicLong(cp)) {
        symbol += "ː";
    }
    return symbol;
}

std::string gaelicWordIpa(const std::vector<uint32_t> &word) {
    const size_t count = word.size();
    if (count == 0) {
        return {};
    }

    // A lexicon hit (ASCII spellings only) supplies the IPA directly.
    std::string key;
    for (uint32_t cp : word) {
        if (cp >= 0x80) {
            key.clear();
            break;
        }
        key += static_cast<char>(cp);
    }
    if (!key.empty()) {
        const auto &lexicon = gaelicNumberTable().lexicon;
        const auto hit = lexicon.find(key);
        if (hit != lexicon.end()) {
            return hit->second;
        }
    }

    // Slender when the nearest vowel is e or i (or u before i). Following vowels
    // win over preceding ones, so "ceann" and "beul" read the vowel after the
    // consonant first.
    const auto slenderVowelAt = [&](size_t index) {
        const uint32_t base = gaelicBase(word[index]);
        return base == 'e' || base == 'i' ||
               (base == 'u' && index + 1 < count && gaelicBase(word[index + 1]) == 'i');
    };
    const auto slenderConsonant = [&](size_t i) {
        for (size_t j = i + 1; j < count; ++j) {
            if (gaelicVowel(word[j])) {
                return slenderVowelAt(j);
            }
        }
        for (size_t j = i; j > 0; --j) {
            if (gaelicVowel(word[j - 1])) {
                return slenderVowelAt(j - 1);
            }
        }
        return false;
    };

    std::string ipa;
    size_t i = 0;
    while (i < count) {
        const uint32_t cp = word[i];
        if (gaelicVowel(cp)) {
            // Unaccented vowel pairs form one nucleus. Values are approximate.
            if (i + 1 < count && gaelicBase(cp) == cp && gaelicVowel(word[i + 1]) &&
                !gaelicAccented(word[i + 1])) {
                const uint32_t second = word[i + 1];
                std::string group;
                const uint32_t pair = (cp << 8) | second;
                switch (pair) {
                case ('a' << 8) | 'o':
                    group = "ɯː"; // ao
                    break;
                case ('e' << 8) | 'u':
                    group = "ɛu"; // eu
                    break;
                case ('e' << 8) | 'a':
                    group = "ɛ"; // ea
                    break;
                case ('e' << 8) | 'i':
                    group = "e"; // ei
                    break;
                case ('o' << 8) | 'i':
                    group = "ɔ"; // oi
                    break;
                case ('u' << 8) | 'i':
                    group = "ɯ"; // ui
                    break;
                default:
                    break;
                }
                if (!group.empty()) {
                    ipa += group;
                    i += 2;
                    continue;
                }
            }
            ipa += gaelicVowelSymbol(cp);
            ++i;
            continue;
        }

        const uint32_t next = i + 1 < count ? word[i + 1] : 0;
        const bool slender = slenderConsonant(i);
        // Lenition digraphs and other two-letter spellings first.
        if (next != 0) {
            if (cp == 'b' && next == 'h') {
                ipa += "v";
                i += 2;
                continue;
            }
            if (cp == 'm' && next == 'h') {
                ipa += slender ? "v" : "w";
                i += 2;
                continue;
            }
            if (cp == 'p' && next == 'h') {
                ipa += "f";
                i += 2;
                continue;
            }
            if (cp == 'f' && next == 'h') {
                i += 2; // silent
                continue;
            }
            if ((cp == 'd' || cp == 'g') && next == 'h') {
                ipa += slender ? "j" : "ɣ";
                i += 2;
                continue;
            }
            if (cp == 't' && next == 'h') {
                ipa += "h";
                i += 2;
                continue;
            }
            if (cp == 'c' && next == 'h') {
                ipa += slender ? "ç" : "x";
                i += 2;
                continue;
            }
            if (cp == 'n' && next == 'g') {
                ipa += "ŋ";
                i += 2;
                continue;
            }
        }

        switch (cp) {
        case 'b':
        case 'p':
            ipa += "p";
            break;
        case 'c':
        case 'g':
        case 'k':
        case 'q':
            ipa += "k";
            break;
        case 'd':
        case 't':
            ipa += "t";
            break;
        case 'f':
            ipa += "f";
            break;
        case 'h':
            ipa += "h";
            break;
        case 'j':
            ipa += "j";
            break;
        case 'l':
            ipa += slender ? "ʎ" : "l";
            break;
        case 'm':
            ipa += "m";
            break;
        case 'n':
            ipa += slender ? "ɲ" : "n";
            break;
        case 'r':
            ipa += "ɾ";
            break;
        case 's':
            ipa += slender ? "ʃ" : "s";
            break;
        case 'v':
        case 'w':
            ipa += "v";
            break;
        case 'x':
            ipa += "ks";
            break;
        case 'z':
            ipa += "s";
            break;
        default:
            break;
        }
        ++i;
    }

    // Initial stress: the mark goes at the start of the word.
    for (uint32_t cp : word) {
        if (gaelicVowel(cp)) {
            return "ˈ" + ipa;
        }
    }
    return ipa;
}

std::vector<Phoneme> gaelicPhonemesCore(std::string_view text) {
    std::vector<Phoneme> result;
    std::vector<uint32_t> word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };
    const auto appendGap = [&]() {
        if (const Phoneme *gapPhoneme = findPhoneme("_")) {
            Phoneme gap = *gapPhoneme;
            gap.name = "|";
            gap.duration = 0.035;
            result.push_back(gap);
        }
    };
    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        bool allDigits = true;
        for (uint32_t cp : word) {
            allDigits = allDigits && isAsciiDigit(cp);
        }
        if (allDigits) {
            // Up to four digits read as one cardinal; longer runs digit by digit.
            std::string spelled;
            if (word.size() <= 4 && (word.size() == 1 || word[0] != '0')) {
                unsigned value = 0;
                for (uint32_t cp : word) {
                    value = value * 10 + static_cast<unsigned>(cp - '0');
                }
                spelled = gaelicCardinal(value);
            } else {
                for (uint32_t cp : word) {
                    spelled += gaelicCardinal(static_cast<unsigned>(cp - '0')) + " ";
                }
            }
            const std::vector<Phoneme> phonemes = gaelicPhonemesCore(spelled);
            result.insert(result.end(), phonemes.begin(), phonemes.end());
            appendGap();
        } else {
            const std::string ipa = gaelicWordIpa(word);
            if (!ipa.empty()) {
                const std::vector<Phoneme> phonemes = parseIpa(ipa);
                result.insert(result.end(), phonemes.begin(), phonemes.end());
                appendGap();
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        cp = lowerCodePoint(cp);
        if (isWordCodePoint(cp)) {
            word.push_back(cp);
            continue;
        }
        flush();
        if (cp == ',') {
            appendPause(",");
        } else if (cp == '?') {
            appendPause("?");
        } else if (cp == '!') {
            appendPause("!");
        } else if (cp == '.' || cp == ';' || cp == ':' || cp == 0x2026) {
            appendPause(".");
        }
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

// Welsh (v1): digraph orthography (ll, ch, dd, ff, ph, rh, th, ng), w and y as
// vowels, penultimate stress with a small stress lexicon, and cardinals 0-9999.
// Mutations, consonant length, dates, times, currency and abbreviations are
// not handled yet.

struct WelshNumberTable {
    std::array<std::string, 100> cardinal;
    std::array<std::string, 10> hundreds;  // index 1 is "cant"
    std::array<std::string, 10> thousands; // index 1 is "mil"
    std::map<std::string, unsigned> stress; // lexicon key -> stressed syllable index
};

const WelshNumberTable &welshNumberTable() {
    static const WelshNumberTable table = [] {
        WelshNumberTable parsed;
        std::istringstream lines{std::string(detail::kBuiltinWelshNumberData)};
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream fields(line);
            std::string key;
            fields >> key;
            if (key == "stress") {
                std::string word;
                unsigned index = 0;
                fields >> word >> index;
                parsed.stress[word] = index;
                continue;
            }
            unsigned value = 0;
            fields >> value;
            if (key == "cardinal" && value < 100) {
                std::getline(fields >> std::ws, parsed.cardinal[value]);
            } else if (key == "hundred" && value >= 1 && value <= 9) {
                std::getline(fields >> std::ws, parsed.hundreds[value]);
            } else if (key == "thousand" && value >= 1 && value <= 9) {
                std::getline(fields >> std::ws, parsed.thousands[value]);
            }
        }
        for (unsigned n = 0; n < 100; ++n) {
            if (parsed.cardinal[n].empty()) {
                throw std::logic_error("welsh_numbers: missing cardinal");
            }
        }
        for (unsigned n = 1; n <= 9; ++n) {
            if (parsed.hundreds[n].empty() || parsed.thousands[n].empty()) {
                throw std::logic_error("welsh_numbers: missing hundreds or thousands");
            }
        }
        return parsed;
    }();
    return table;
}

// Welsh cardinal for 0-9999, as separate words: "cant ac un", "mil naw cant".
// The linking word is "ac" before a vowel or w/y, otherwise "a".
std::string welshCardinal(unsigned value) {
    const WelshNumberTable &table = welshNumberTable();
    if (value == 0) {
        return table.cardinal[0];
    }
    const unsigned thousands = value / 1000;
    const unsigned hundreds = (value / 100) % 10;
    const unsigned rest = value % 100;
    std::string text;
    if (thousands > 0) {
        text = table.thousands[thousands];
    }
    if (hundreds > 0) {
        if (!text.empty()) {
            text += ' ';
        }
        text += table.hundreds[hundreds];
    }
    if (rest > 0) {
        if (!text.empty()) {
            const char first = table.cardinal[rest].front();
            const bool vowelFirst = first == 'a' || first == 'e' || first == 'i' ||
                                    first == 'o' || first == 'u' || first == 'w' ||
                                    first == 'y';
            text += vowelFirst ? " ac " : " a ";
        }
        text += table.cardinal[rest];
    }
    return text;
}

uint32_t welshWordCodePoint(uint32_t cp) {
    return cp == 0x175 || cp == 0x177 || isWordCodePoint(cp);
}

// Lexicon key: ŵ and ŷ fold to their plain letters.
char welshKeyChar(uint32_t cp) {
    if (cp == 0x175) {
        return 'w';
    }
    if (cp == 0x177) {
        return 'y';
    }
    return static_cast<char>(cp);
}

std::string welshVowelSymbol(uint32_t cp, bool finalSyllable) {
    switch (cp) {
    case 0x175: // ŵ
        return "ʊ";
    case 0x177: // ŷ
        return "ɨ";
    case 'a':
        return "a";
    case 'e':
        return "ɛ";
    case 'i':
    case 'u':
        return "ɪ";
    case 'o':
        return "ɔ";
    case 'w':
        // Vocalised w is [ʊ] (Wikipedia, Welsh phonology: marw [ˈmarʊ]).
        return "ʊ";
    case 'y':
        // Non-final syllables reduce to schwa; the final syllable keeps /ɨ/.
        return finalSyllable ? "ɨ" : "ə";
    default:
        return {};
    }
}

std::string welshSingleConsonant(uint32_t cp) {
    switch (cp) {
    case 'c':
    case 'k':
    case 'q':
        return "k";
    case 'f':
        return "v";
    case 'j':
        return "d͡ʒ";
    case 'x':
        return "ks";
    case 'b':
    case 'd':
    case 'g':
    case 'h':
    case 'l':
    case 'm':
    case 'n':
    case 'p':
    case 'r':
    case 's':
    case 't':
    case 'v':
    case 'w':
    case 'z':
        return std::string(1, static_cast<char>(cp));
    default:
        return {};
    }
}

std::string welshWordIpa(const std::vector<uint32_t> &word) {
    const size_t count = word.size();
    if (count == 0) {
        return {};
    }
    const auto at = [&](size_t index) -> uint32_t { return index < count ? word[index] : 0; };
    const auto vowelLetter = [](uint32_t cp) {
        return cp == 'a' || cp == 'e' || cp == 'i' || cp == 'o' || cp == 'u' ||
               cp == 'y' || cp == 0x175 || cp == 0x177;
    };

    // w is a consonant only before a, e, i or o and not after a vowel letter
    // ("gwaith", "gwin"); otherwise it is the vowel /ʊ/ ("dwr", "wyth").
    std::vector<bool> vowel(count, false);
    for (size_t i = 0; i < count; ++i) {
        const uint32_t cp = word[i];
        if (cp == 'w') {
            const uint32_t next = at(i + 1);
            const bool beforeVowel = next == 'a' || next == 'e' || next == 'i' || next == 'o';
            const bool afterVowel = i > 0 && vowel[i - 1];
            vowel[i] = !(beforeVowel && !afterVowel);
        } else {
            vowel[i] = vowelLetter(cp);
        }
    }

    // A run of vowel letters is one syllable nucleus, so Welsh diphthongs such
    // as "ai" and "wy" count as one syllable.
    std::vector<std::pair<size_t, size_t>> nuclei;
    for (size_t i = 0; i < count;) {
        if (!vowel[i]) {
            ++i;
            continue;
        }
        size_t end = i;
        while (end < count && vowel[end]) {
            ++end;
        }
        nuclei.emplace_back(i, end);
        i = end;
    }

    // Stress: the lexicon exception if present, otherwise penultimate.
    size_t stressed = std::string::npos;
    if (!nuclei.empty()) {
        std::string key;
        for (uint32_t cp : word) {
            key += welshKeyChar(cp);
        }
        const auto &lexicon = welshNumberTable().stress;
        const auto hit = lexicon.find(key);
        if (hit != lexicon.end() && hit->second < nuclei.size()) {
            stressed = hit->second;
        } else if (nuclei.size() >= 2) {
            stressed = nuclei.size() - 2;
        } else {
            stressed = 0;
        }
    }
    const size_t stressStart =
        stressed == std::string::npos ? std::string::npos : nuclei[stressed].first;

    std::string ipa;
    size_t nucleus = 0;
    for (size_t i = 0; i < count;) {
        if (vowel[i]) {
            while (nucleus < nuclei.size() && nuclei[nucleus].second <= i) {
                ++nucleus;
            }
            if (i == stressStart) {
                ipa += "ˈ";
            }
            ipa += welshVowelSymbol(word[i], nucleus + 1 == nuclei.size());
            ++i;
            continue;
        }

        const uint32_t cp = word[i];
        const uint32_t next = at(i + 1);
        // Digraphs are single sounds. Other doubled consonants are not long in
        // Welsh, so a doubled letter reads as one sound.
        if (cp == 'c' && next == 'h') {
            ipa += "x";
            i += 2;
        } else if (cp == 'd' && next == 'd') {
            ipa += "ð";
            i += 2;
        } else if (cp == 'f' && next == 'f') {
            ipa += "f";
            i += 2;
        } else if (cp == 'l' && next == 'l') {
            ipa += "ɬ";
            i += 2;
        } else if (cp == 'p' && next == 'h') {
            ipa += "f";
            i += 2;
        } else if (cp == 'r' && next == 'h') {
            ipa += "r̥"; // voiceless r
            i += 2;
        } else if (cp == 't' && next == 'h') {
            ipa += "θ";
            i += 2;
        } else if (cp == 'n' && next == 'g') {
            ipa += "ŋ";
            i += 2;
        } else {
            ipa += welshSingleConsonant(cp);
            ++i;
            if (at(i) == cp) {
                ++i;
            }
        }
    }
    return ipa;
}

std::vector<Phoneme> welshPhonemesCore(std::string_view text) {
    std::vector<Phoneme> result;
    std::vector<uint32_t> word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };
    const auto appendGap = [&]() {
        if (const Phoneme *gapPhoneme = findPhoneme("_")) {
            Phoneme gap = *gapPhoneme;
            gap.name = "|";
            gap.duration = 0.035;
            result.push_back(gap);
        }
    };
    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        bool allDigits = true;
        for (uint32_t cp : word) {
            allDigits = allDigits && isAsciiDigit(cp);
        }
        if (allDigits) {
            // Up to four digits read as one cardinal; longer runs digit by digit.
            std::string spelled;
            if (word.size() <= 4 && (word.size() == 1 || word[0] != '0')) {
                unsigned value = 0;
                for (uint32_t cp : word) {
                    value = value * 10 + static_cast<unsigned>(cp - '0');
                }
                spelled = welshCardinal(value);
            } else {
                for (uint32_t cp : word) {
                    spelled += welshCardinal(static_cast<unsigned>(cp - '0')) + " ";
                }
            }
            const std::vector<Phoneme> phonemes = welshPhonemesCore(spelled);
            result.insert(result.end(), phonemes.begin(), phonemes.end());
            appendGap();
        } else {
            const std::string ipa = welshWordIpa(word);
            if (!ipa.empty()) {
                const std::vector<Phoneme> phonemes = parseIpa(ipa);
                result.insert(result.end(), phonemes.begin(), phonemes.end());
                appendGap();
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        cp = lowerCodePoint(cp);
        if (welshWordCodePoint(cp)) {
            word.push_back(cp);
            continue;
        }
        flush();
        if (cp == ',') {
            appendPause(",");
        } else if (cp == '?') {
            appendPause("?");
        } else if (cp == '!') {
            appendPause("!");
        } else if (cp == '.' || cp == ';' || cp == ':' || cp == 0x2026) {
            appendPause(".");
        }
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

// Irish (v1): broad and slender consonant quality, initial stress, digraph
// vowels (ao, eo, ea, ui), fada length, lenition digraphs (bh, mh, dh, gh,
// th, ph, fh), a small exceptions lexicon, and cardinals 0-9999 from
// data/language/irish_numbers.txt. Mutations, dates, times and abbreviations
// are not handled yet.

struct IrishNumberTable {
    std::array<std::string, 100> cardinal;
    std::array<std::string, 10> hundreds;  // index 1 is "céad"
    std::array<std::string, 10> thousands; // index 1 is "míle"
    std::map<std::string, std::string> exceptions; // word -> IPA
};

const IrishNumberTable &irishNumberTable() {
    static const IrishNumberTable table = [] {
        IrishNumberTable parsed;
        std::istringstream lines{std::string(detail::kBuiltinIrishNumberData)};
        std::string line;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream fields(line);
            std::string key;
            fields >> key;
            if (key == "word") {
                std::string word;
                fields >> word;
                std::string ipa;
                std::getline(fields >> std::ws, ipa);
                parsed.exceptions[word] = ipa;
                continue;
            }
            unsigned value = 0;
            fields >> value;
            if (key == "cardinal" && value < 100) {
                std::getline(fields >> std::ws, parsed.cardinal[value]);
            } else if (key == "hundred" && value >= 1 && value <= 9) {
                std::getline(fields >> std::ws, parsed.hundreds[value]);
            } else if (key == "thousand" && value >= 1 && value <= 9) {
                std::getline(fields >> std::ws, parsed.thousands[value]);
            }
        }
        for (unsigned n = 0; n < 100; ++n) {
            if (parsed.cardinal[n].empty()) {
                throw std::logic_error("irish_numbers: missing cardinal");
            }
        }
        for (unsigned n = 1; n <= 9; ++n) {
            if (parsed.hundreds[n].empty() || parsed.thousands[n].empty()) {
                throw std::logic_error("irish_numbers: missing hundreds or thousands");
            }
        }
        return parsed;
    }();
    return table;
}

// Irish cardinal for 0-9999 in counting forms, joined by spaces: "céad a haon".
std::string irishCardinal(unsigned value) {
    const IrishNumberTable &table = irishNumberTable();
    if (value == 0) {
        return table.cardinal[0];
    }
    const unsigned thousands = value / 1000;
    const unsigned hundreds = (value / 100) % 10;
    const unsigned rest = value % 100;
    std::string text;
    const auto append = [&](const std::string &part) {
        if (!text.empty()) {
            text += ' ';
        }
        text += part;
    };
    if (thousands > 0) {
        append(table.thousands[thousands]);
    }
    if (hundreds > 0) {
        append(table.hundreds[hundreds]);
    }
    if (rest > 0) {
        append(table.cardinal[rest]);
    }
    return text;
}

void irishAppendUtf8(std::string &out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// A nucleus (vowel) or a consonant. A consonant has a broad and a slender
// realisation; when marked, the quality diacritic (ˠ or ʲ) is added. A silent
// consonant (fh) emits nothing and does not influence quality.
struct IrishToken {
    enum class Kind { Nucleus, Consonant, Silent };
    Kind kind = Kind::Consonant;
    bool slenderStart = false; // nucleus: quality read from its first letter
    bool slenderEnd = false;   // nucleus: quality read from its last letter
    std::string broad;    // nucleus IPA, or broad consonant IPA
    std::string slenderIpa;
    bool marked = false;
};

IrishToken irishConsonant(std::string_view broad, std::string_view slender, bool marked) {
    IrishToken token;
    token.kind = IrishToken::Kind::Consonant;
    token.broad = broad;
    token.slenderIpa = slender;
    token.marked = marked;
    return token;
}

// A vowel run (up to three adjacent vowel letters) is one nucleus. Its quality
// is read from both ends: a consonant before the run takes the run's first
// letter, a consonant after it takes the last. Runs: ao is /iː/ (broad),
// eo is /oː/ (slender start, broad end), ea is /a/ (slender start, broad end),
// ui is /ɪ/ (broad start, slender end), aoi is /iː/ (naoi). A fada on the first
// letter of a run makes the run long. Other runs fall back to the first vowel.
struct IrishNucleus {
    IrishToken token;
    size_t length = 1;
};

IrishNucleus irishNucleusAt(const std::string &letters, const std::vector<bool> &fada,
                            size_t start) {
    size_t run = 1;
    while (start + run < letters.size() && run < 3 &&
           std::string("aeiou").find(letters[start + run]) != std::string::npos) {
        ++run;
    }
    const std::string_view spelling(letters.data() + start, run);
    const bool longRun = fada[start];
    IrishToken token;
    token.kind = IrishToken::Kind::Nucleus;
    if (run > 1) {
        if (spelling == "ao") {
            token.broad = "iː";
            return {token, 2};
        }
        if (spelling == "aoi") {
            token.broad = "iː";
            token.slenderEnd = true;
            return {token, 3};
        }
        if (spelling == "eo") {
            token.slenderStart = true;
            token.broad = "oː";
            return {token, 2};
        }
        if (spelling == "ea") {
            token.slenderStart = true;
            token.broad = longRun ? "aː" : "a"; // eá is /aː/ (Seán)
            return {token, 2};
        }
        if (spelling == "ui") {
            // A fada on the í marks the long vowel: buí is /biː/ (Wikipedia, Irish phonology).
            // A fada on the first letter makes úi /uː/ (súil); on the í, uí is /iː/ (buí).
            token.slenderEnd = true;
            token.broad = fada[start] ? "uː" : (fada[start + 1] ? "iː" : "ɪ");
            return {token, 2};
        }
    }
    // Single vowel (or an unlisted run, read as its first vowel).
    const char base = letters[start];
    switch (base) {
    case 'a':
        token.broad = longRun ? "ɑː" : "ɑ";
        break;
    case 'e':
        token.slenderStart = token.slenderEnd = true;
        token.broad = longRun ? "eː" : "ɛ";
        break;
    case 'i':
        token.slenderStart = token.slenderEnd = true;
        token.broad = longRun ? "iː" : "ɪ";
        break;
    case 'o':
        token.broad = longRun ? "oː" : "ɔ";
        break;
    default: // u
        token.broad = longRun ? "uː" : "ʊ";
        break;
    }
    return {token, 1};
}

struct IrishDigraph {
    std::string_view spelling;
    IrishToken token;
};

std::string irishWordIpa(const std::vector<uint32_t> &word) {
    // Reduce to lowercase ASCII letters with a fada flag. Other letters are skipped.
    std::string letters;
    std::vector<bool> fada;
    for (uint32_t cp : word) {
        bool accented = true;
        char base = 0;
        switch (cp) {
        case 0xE1: base = 'a'; break; // á
        case 0xE9: base = 'e'; break; // é
        case 0xED: base = 'i'; break; // í
        case 0xF3: base = 'o'; break; // ó
        case 0xFA: base = 'u'; break; // ú
        default:
            accented = false;
            if (cp >= 'a' && cp <= 'z') {
                base = static_cast<char>(cp);
            }
            break;
        }
        if (base != 0) {
            letters += base;
            fada.push_back(accented);
        }
    }
    if (letters.empty()) {
        return {};
    }

    std::string key;
    for (uint32_t cp : word) {
        irishAppendUtf8(key, cp);
    }
    const auto &lexicon = irishNumberTable().exceptions;
    if (const auto hit = lexicon.find(key); hit != lexicon.end()) {
        return hit->second;
    }

    // Consonant spellings, longest first. Lenition digraphs are glides or
    // fricatives; ph is a lenited p; fh is silent.
    static const std::vector<IrishDigraph> digraphs = {
        {"bh", irishConsonant("w", "vʲ", false)},
        {"mh", irishConsonant("w", "vʲ", false)},
        {"dh", irishConsonant("ɣ", "j", false)},
        {"gh", irishConsonant("ɣ", "j", false)},
        {"th", irishConsonant("h", "h", false)},
        {"sh", irishConsonant("h", "h", false)},
        {"ch", irishConsonant("x", "ç", false)},
        {"ph", irishConsonant("f", "f", true)},
        {"fh", IrishToken{IrishToken::Kind::Silent, false, false, {}, {}, false}},
    };
    static const std::vector<IrishToken> singles = [] {
        std::vector<IrishToken> table(26);
        const auto set = [&](char letter, IrishToken token) {
            table[static_cast<size_t>(letter - 'a')] = std::move(token);
        };
        set('b', irishConsonant("b", "b", true));
        set('c', irishConsonant("k", "k", true));
        set('d', irishConsonant("d", "d", true));
        set('f', irishConsonant("f", "f", true));
        set('g', irishConsonant("ɡ", "ɡ", true));
        set('h', irishConsonant("h", "h", false));
        set('j', irishConsonant("dʒ", "dʒ", false));
        set('k', irishConsonant("k", "k", true));
        set('l', irishConsonant("l", "l", true));
        set('m', irishConsonant("m", "m", true));
        set('n', irishConsonant("n", "n", true));
        set('p', irishConsonant("p", "p", true));
        set('q', irishConsonant("k", "k", true));
        set('r', irishConsonant("ɾ", "ɾ", true));
        set('s', irishConsonant("s", "ʃ", false));
        set('t', irishConsonant("t", "t", true));
        set('v', irishConsonant("v", "v", true));
        set('w', irishConsonant("w", "w", false));
        set('x', irishConsonant("ks", "ks", false));
        set('z', irishConsonant("s", "s", true));
        return table;
    }();

    std::vector<IrishToken> tokens;
    size_t i = 0;
    while (i < letters.size()) {
        const char c = letters[i];
        if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') {
            // Digraph vowels apply only when neither vowel carries a fada.
            const IrishNucleus nucleus = irishNucleusAt(letters, fada, i);
            tokens.push_back(nucleus.token);
            i += nucleus.length;
            continue;
        }
        bool matched = false;
        for (const IrishDigraph &digraph : digraphs) {
            if (letters.compare(i, digraph.spelling.size(), digraph.spelling) == 0) {
                tokens.push_back(digraph.token);
                i += digraph.spelling.size();
                matched = true;
                break;
            }
        }
        if (!matched) {
            const IrishToken &single = singles[static_cast<size_t>(c - 'a')];
            if (single.kind == IrishToken::Kind::Consonant) {
                tokens.push_back(single);
            }
            i += 1;
        }
    }

    // A consonant takes the quality of the nearest vowel to its right, else to
    // its left, else broad. Silent tokens are skipped.
    std::string ipa;
    bool stressPlaced = false;
    for (size_t index = 0; index < tokens.size(); ++index) {
        const IrishToken &token = tokens[index];
        if (token.kind == IrishToken::Kind::Silent) {
            continue;
        }
        if (token.kind == IrishToken::Kind::Nucleus) {
            if (!stressPlaced) {
                ipa += "ˈ"; // initial stress is the default
                stressPlaced = true;
            }
            ipa += token.broad;
            continue;
        }
        bool slender = false;
        bool found = false;
        for (size_t j = index + 1; j < tokens.size() && !found; ++j) {
            if (tokens[j].kind == IrishToken::Kind::Nucleus) {
                slender = tokens[j].slenderStart;
                found = true;
            }
        }
        for (size_t j = index; j-- > 0 && !found;) {
            if (tokens[j].kind == IrishToken::Kind::Nucleus) {
                slender = tokens[j].slenderEnd;
                found = true;
            }
        }
        if (slender) {
            ipa += token.slenderIpa;
            if (token.marked) {
                ipa += "ʲ";
            }
        } else {
            ipa += token.broad;
            if (token.marked) {
                ipa += "ˠ";
            }
        }
    }
    return ipa;
}

std::vector<Phoneme> irishPhonemesCore(std::string_view text) {
    std::vector<Phoneme> result;
    std::vector<uint32_t> word;
    size_t pos = 0;

    const auto appendPause = [&](std::string_view name) {
        if (const Phoneme *pause = findPhoneme(name)) {
            result.push_back(*pause);
        }
    };
    const auto appendGap = [&]() {
        if (const Phoneme *gapPhoneme = findPhoneme("_")) {
            Phoneme gap = *gapPhoneme;
            gap.name = "|";
            gap.duration = 0.035;
            result.push_back(gap);
        }
    };
    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        bool allDigits = true;
        for (uint32_t cp : word) {
            allDigits = allDigits && isAsciiDigit(cp);
        }
        if (allDigits) {
            // Up to four digits read as one cardinal; longer runs digit by digit.
            std::string spelled;
            if (word.size() <= 4 && (word.size() == 1 || word[0] != '0')) {
                unsigned value = 0;
                for (uint32_t cp : word) {
                    value = value * 10 + static_cast<unsigned>(cp - '0');
                }
                spelled = irishCardinal(value);
            } else {
                for (uint32_t cp : word) {
                    spelled += irishCardinal(static_cast<unsigned>(cp - '0')) + " ";
                }
            }
            const std::vector<Phoneme> phonemes = irishPhonemesCore(spelled);
            result.insert(result.end(), phonemes.begin(), phonemes.end());
            appendGap();
        } else {
            const std::string ipa = irishWordIpa(word);
            if (!ipa.empty()) {
                const std::vector<Phoneme> phonemes = parseIpa(ipa);
                result.insert(result.end(), phonemes.begin(), phonemes.end());
                appendGap();
            }
        }
        word.clear();
    };

    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        cp = lowerCodePoint(cp);
        if (isWordCodePoint(cp)) {
            word.push_back(cp);
            continue;
        }
        flush();
        if (cp == ',') {
            appendPause(",");
        } else if (cp == '?') {
            appendPause("?");
        } else if (cp == '!') {
            appendPause("!");
        } else if (cp == '.' || cp == ';' || cp == ':' || cp == 0x2026) {
            appendPause(".");
        }
    }
    flush();

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

} // namespace

// ---------------------------------------------------------------------------
// Dates, clock times, money and abbreviations for the Italian, Welsh, Irish and
// Scottish Gaelic front ends (#103). Parsing is shared here; each language
// supplies its words in data/language/<lang>_numbers.txt and its own phrase
// order. Rewrites run before the word loop, in this order: money, dates, times,
// abbreviations. Text that matches none of them passes through unchanged.
// ---------------------------------------------------------------------------

struct TextForms {
    struct Money {
        std::string one;      // amount 1, e.g. "un" or "aon"
        std::string singular;
        std::string plural;
    };
    std::array<std::string, 13> months;               // index 1-12
    std::array<std::string, 13> monthsAfterO;         // Welsh: month after "o", mutated
    std::array<std::string, 13> hours;                // index 1-12, 12-hour languages
    std::array<std::string, 32> ordinals;             // day ordinals, index 1-31; empty if not listed
    std::map<std::string, std::string> phrases;       // named phrases
    std::map<std::string, std::string> abbreviations; // lower-case token -> words
    std::map<std::string, Money> money;               // UTF-8 sign -> unit
};

TextForms parseTextForms(std::string_view data) {
    TextForms forms;
    std::istringstream lines{std::string(data)};
    std::string line;
    while (std::getline(lines, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream fields(line);
        std::string key;
        fields >> key;
        if (key == "month" || key == "hour" || key == "ordinal" || key == "ordinal-month") {
            unsigned value = 0;
            fields >> value;
            if (key == "ordinal") {
                if (value < forms.ordinals.size()) {
                    std::getline(fields >> std::ws, forms.ordinals[value]);
                }
            } else {
                std::array<std::string, 13> &slots =
                    key == "month" ? forms.months
                    : key == "hour" ? forms.hours
                                    : forms.monthsAfterO;
                if (value < slots.size()) {
                    std::getline(fields >> std::ws, slots[value]);
                }
            }
        } else if (key == "phrase") {
            std::string name;
            fields >> name;
            std::getline(fields >> std::ws, forms.phrases[name]);
        } else if (key == "abbreviation") {
            std::string token;
            fields >> token;
            std::getline(fields >> std::ws, forms.abbreviations[token]);
        } else if (key == "money") {
            std::string sign;
            TextForms::Money unit;
            fields >> sign >> unit.one >> unit.singular >> unit.plural;
            forms.money[sign] = unit;
        }
    }
    for (unsigned month = 1; month <= 12; ++month) {
        if (forms.months[month].empty()) {
            throw std::logic_error("text forms: missing month " + std::to_string(month));
        }
    }
    return forms;
}

const TextForms &italianTextForms() {
    static const TextForms forms = parseTextForms(detail::kBuiltinItalianNumberData);
    return forms;
}

const TextForms &welshTextForms() {
    static const TextForms forms = parseTextForms(detail::kBuiltinWelshNumberData);
    return forms;
}

const TextForms &irishTextForms() {
    static const TextForms forms = parseTextForms(detail::kBuiltinIrishNumberData);
    return forms;
}

const TextForms &gaelicTextForms() {
    static const TextForms forms = parseTextForms(detail::kBuiltinGaelicNumberData);
    return forms;
}

const std::string &textPhrase(const TextForms &forms, const char *name) {
    const auto hit = forms.phrases.find(name);
    if (hit == forms.phrases.end()) {
        throw std::logic_error(std::string("text forms: missing phrase ") + name);
    }
    return hit->second;
}

bool textIsDigit(char c) { return c >= '0' && c <= '9'; }

bool textIsLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// Reads 1 to maxDigits ASCII digits at pos. Returns false when there are none.
bool readDigits(std::string_view text, size_t &pos, size_t maxDigits, unsigned &value) {
    const size_t start = pos;
    value = 0;
    while (pos < text.size() && textIsDigit(text[pos]) && pos - start < maxDigits) {
        value = value * 10 + static_cast<unsigned>(text[pos] - '0');
        ++pos;
    }
    return pos > start;
}

bool atNumberEnd(std::string_view text, size_t pos) {
    return pos >= text.size() || !textIsDigit(text[pos]);
}

struct DateMatch {
    unsigned day = 0;
    unsigned month = 0;
    unsigned year = 0;
};

struct ClockMatch {
    unsigned hour = 0;
    unsigned minute = 0;
};

// A rewrite is the replacement text and the index just past the matched span.
using TextRewrite = std::optional<std::pair<std::string, size_t>>;

// d/m/yyyy with a day 1-31, a month 1-12 and a four-digit year.
std::optional<std::pair<DateMatch, size_t>> matchNumericDate(std::string_view text,
                                                              size_t start) {
    DateMatch date;
    size_t pos = start;
    if (!readDigits(text, pos, 2, date.day) || pos >= text.size() || text[pos] != '/') {
        return std::nullopt;
    }
    ++pos;
    if (!readDigits(text, pos, 2, date.month) || pos >= text.size() || text[pos] != '/') {
        return std::nullopt;
    }
    ++pos;
    const size_t yearStart = pos;
    if (!readDigits(text, pos, 4, date.year) || pos - yearStart != 4 ||
        !atNumberEnd(text, pos)) {
        return std::nullopt;
    }
    if (date.day < 1 || date.day > 31 || date.month < 1 || date.month > 12) {
        return std::nullopt;
    }
    return std::make_pair(date, pos);
}

// h:mm on the 24-hour clock. Hour rules belong to each language.
std::optional<std::pair<ClockMatch, size_t>> matchClock(std::string_view text, size_t start) {
    ClockMatch clock;
    size_t pos = start;
    if (!readDigits(text, pos, 2, clock.hour) || pos >= text.size() || text[pos] != ':') {
        return std::nullopt;
    }
    ++pos;
    const size_t minuteStart = pos;
    if (!readDigits(text, pos, 2, clock.minute) || pos - minuteStart != 2 ||
        !atNumberEnd(text, pos)) {
        return std::nullopt;
    }
    if (clock.hour > 23 || clock.minute > 59) {
        return std::nullopt;
    }
    return std::make_pair(clock, pos);
}

// The digits of a money amount, up to 9999. A decimal part ("5.50") is left for
// the word loop rather than being split from its amount.
std::optional<std::pair<unsigned, size_t>> matchAmount(std::string_view text, size_t start) {
    unsigned amount = 0;
    size_t pos = start;
    if (!readDigits(text, pos, 4, amount) || !atNumberEnd(text, pos)) {
        return std::nullopt;
    }
    if (pos + 1 < text.size() && (text[pos] == '.' || text[pos] == ',') &&
        textIsDigit(text[pos + 1])) {
        return std::nullopt;
    }
    return std::make_pair(amount, pos);
}

// Rewrites each match of `match` in one left-to-right pass. A match starts only
// at a word boundary, so "112/03/2026" and "a5" are not split.
template <typename Match>
std::string rewriteMatches(std::string_view text, Match match) {
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        const bool boundary =
            i == 0 || !(textIsDigit(text[i - 1]) || textIsLetter(text[i - 1]));
        if (boundary) {
            if (auto hit = match(text, i)) {
                out += hit->first;
                i = hit->second;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

// The spoken forms that a language supplies. A renderer returns nothing when a
// value is outside what that language's phrases cover, and the text is then
// left for the word loop.
struct TextRenderers {
    std::function<std::string(unsigned)> cardinal;
    std::function<std::optional<std::string>(const DateMatch &)> date;
    std::function<std::optional<std::string>(const ClockMatch &)> clock;
};

std::string moneyPhrase(const TextForms::Money &unit, unsigned amount,
                        const std::function<std::string(unsigned)> &cardinal) {
    if (amount == 1) {
        return unit.one + " " + unit.singular;
    }
    return cardinal(amount) + " " + unit.plural;
}

std::string expandTextForms(std::string_view text, const TextForms &forms,
                            const TextRenderers &render) {
    const auto money = [&](std::string_view s, size_t start) -> TextRewrite {
        for (const auto &[sign, unit] : forms.money) {
            if (s.substr(start, sign.size()) != std::string_view(sign)) {
                continue;
            }
            const auto amount = matchAmount(s, start + sign.size());
            if (!amount) {
                return std::nullopt;
            }
            return std::make_pair(moneyPhrase(unit, amount->first, render.cardinal),
                                  amount->second);
        }
        return std::nullopt;
    };
    const auto date = [&](std::string_view s, size_t start) -> TextRewrite {
        const auto parsed = matchNumericDate(s, start);
        if (!parsed) {
            return std::nullopt;
        }
        const auto phrase = render.date(parsed->first);
        if (!phrase) {
            return std::nullopt;
        }
        return std::make_pair(*phrase, parsed->second);
    };
    const auto clock = [&](std::string_view s, size_t start) -> TextRewrite {
        const auto parsed = matchClock(s, start);
        if (!parsed) {
            return std::nullopt;
        }
        const auto phrase = render.clock(parsed->first);
        if (!phrase) {
            return std::nullopt;
        }
        return std::make_pair(*phrase, parsed->second);
    };
    const auto abbreviation = [&](std::string_view s, size_t start) -> TextRewrite {
        size_t stop = start;
        while (stop < s.size() && (textIsLetter(s[stop]) || s[stop] == '.')) {
            ++stop;
        }
        // "Sig.ra" and "Sig.ra." both name the entry "sig.ra": a token may end
        // with its own dot or leave it out, so the dot is tried both ways.
        std::string token = asciiLower(s.substr(start, stop - start));
        auto hit = forms.abbreviations.find(token);
        if (hit == forms.abbreviations.end() && !token.empty() && token.back() == '.') {
            hit = forms.abbreviations.find(token.substr(0, token.size() - 1));
        }
        if (hit == forms.abbreviations.end()) {
            return std::nullopt;
        }
        return std::make_pair(hit->second, stop);
    };

    std::string out = rewriteMatches(text, money);
    out = rewriteMatches(out, date);
    out = rewriteMatches(out, clock);
    return rewriteMatches(out, abbreviation);
}

// Italian: "il quindici marzo duemilaventisei", "le tre e mezza", "dodici euro".
std::string expandItalianTextForms(std::string_view text) {
    const TextForms &forms = italianTextForms();
    TextRenderers render;
    render.cardinal = [](unsigned value) { return italianCardinal(value); };
    render.date = [&forms](const DateMatch &date) -> std::optional<std::string> {
        const std::string day = date.day == 1 ? textPhrase(forms, "day-one")
                                              : italianCardinal(date.day);
        return textPhrase(forms, "date-article") + " " + day + " " +
               forms.months[date.month] + " " + italianCardinal(date.year);
    };
    render.clock = [&forms](const ClockMatch &clock) -> std::optional<std::string> {
        std::string phrase;
        if (clock.hour == 0) {
            phrase = textPhrase(forms, "hour-midnight");
        } else if (clock.hour == 1) {
            phrase = textPhrase(forms, "hour-one");
        } else {
            phrase = textPhrase(forms, "hour-prefix") + " " + italianCardinal(clock.hour);
        }
        if (clock.minute == 15) {
            phrase += " " + textPhrase(forms, "quarter");
        } else if (clock.minute == 30) {
            phrase += " " + textPhrase(forms, "half");
        } else if (clock.minute != 0) {
            phrase += " " + textPhrase(forms, "minute-link") + " " +
                      italianCardinal(clock.minute);
        }
        return phrase;
    };
    return expandTextForms(text, forms, render);
}

// Welsh: the day is spoken as a cardinal (ordinal day forms are not supported),
// and a whole hour is "<numeral> o'r gloch". Other minutes are left unchanged.
std::string expandWelshTextForms(std::string_view text) {
    const TextForms &forms = welshTextForms();
    TextRenderers render;
    render.cardinal = [](unsigned value) { return welshCardinal(value); };
    render.date = [&forms](const DateMatch &date) -> std::optional<std::string> {
        // "y trydydd o Fai 2023": the ordinal is used where the data lists one.
        if (!forms.ordinals[date.day].empty()) {
            return forms.ordinals[date.day] + " o " + forms.monthsAfterO[date.month] + " " +
                   welshCardinal(date.year);
        }
        return welshCardinal(date.day) + " " + forms.months[date.month] + " " +
               welshCardinal(date.year);
    };
    render.clock = [&forms](const ClockMatch &clock) -> std::optional<std::string> {
        if (clock.minute != 0 || clock.hour < 1 || clock.hour > 12) {
            return std::nullopt;
        }
        return forms.hours[clock.hour] + " " + textPhrase(forms, "oclock");
    };
    return expandTextForms(text, forms, render);
}

// Irish: "an cúig de Mhárta...", "a trí a chlog", "leathuair tar éis a trí".
std::string expandIrishTextForms(std::string_view text) {
    const TextForms &forms = irishTextForms();
    TextRenderers render;
    render.cardinal = [](unsigned value) { return irishCardinal(value); };
    render.date = [&forms](const DateMatch &date) -> std::optional<std::string> {
        // The listed ordinal already carries its article and "lá" ("an chéad lá").
        const std::string day = forms.ordinals[date.day].empty()
                                    ? textPhrase(forms, "date-article") + " " +
                                          irishCardinal(date.day)
                                    : forms.ordinals[date.day];
        return day + " " + textPhrase(forms, "date-link") + " " + forms.months[date.month] +
               " " + irishCardinal(date.year);
    };
    render.clock = [&forms](const ClockMatch &clock) -> std::optional<std::string> {
        if (clock.hour < 1 || clock.hour > 12) {
            return std::nullopt;
        }
        const std::string &hour = forms.hours[clock.hour];
        if (clock.minute == 0) {
            return hour + " " + textPhrase(forms, "oclock");
        }
        if (clock.minute == 15) {
            return textPhrase(forms, "quarter") + " " + hour;
        }
        if (clock.minute == 30) {
            return textPhrase(forms, "half") + " " + hour;
        }
        return std::nullopt;
    };
    return expandTextForms(text, forms, render);
}

// Scottish Gaelic: the day is a cardinal, and whole hours use "uair" counts.
std::string expandGaelicTextForms(std::string_view text) {
    const TextForms &forms = gaelicTextForms();
    TextRenderers render;
    render.cardinal = [](unsigned value) { return gaelicCardinal(value); };
    render.date = [&forms](const DateMatch &date) -> std::optional<std::string> {
        return gaelicCardinal(date.day) + " " + forms.months[date.month] + " " +
               gaelicCardinal(date.year);
    };
    render.clock = [&forms](const ClockMatch &clock) -> std::optional<std::string> {
        if (clock.minute != 0 || clock.hour < 1 || clock.hour > 12) {
            return std::nullopt;
        }
        return forms.hours[clock.hour];
    };
    return expandTextForms(text, forms, render);
}

std::vector<Phoneme> phonemizeSpanish(std::string_view text) {
    return spanishPhonemes(text);
}

std::vector<Phoneme> phonemizeItalian(std::string_view text) {
    return italianPhonemesCore(expandItalianTextForms(text));
}

std::vector<Phoneme> phonemizeWelsh(std::string_view text) {
    return welshPhonemesCore(expandWelshTextForms(text));
}

std::vector<Phoneme> phonemizeIrish(std::string_view text) {
    return irishPhonemesCore(expandIrishTextForms(text));
}

std::vector<Phoneme> phonemizeScottishGaelic(std::string_view text) {
    return gaelicPhonemesCore(expandGaelicTextForms(text));
}

std::string_view languageTag(Language language) {
    switch (language) {
    case Language::English:
        return "en";
    case Language::Spanish:
        return "es";
    case Language::Italian:
        return "it";
    case Language::Welsh:
        return "cy";
    case Language::ScottishGaelic:
        return "gd";
    case Language::Irish:
        return "ga";
    }
    return "";
}

std::string_view languageName(Language language) {
    switch (language) {
    case Language::English:
        return "English";
    case Language::Spanish:
        return "Spanish";
    case Language::Italian:
        return "Italian";
    case Language::Welsh:
        return "Welsh";
    case Language::ScottishGaelic:
        return "Scottish Gaelic";
    case Language::Irish:
        return "Irish";
    }
    return "Unknown";
}

std::vector<std::string> languageTags() { return {"en", "es", "it", "cy", "gd", "ga"}; }

Language languageFromTag(std::string_view tag) {
    const std::string lowered = asciiLower(tag);
    const size_t separator = lowered.find_first_of("-_");
    const std::string_view primary =
        separator == std::string::npos
            ? std::string_view(lowered)
            : std::string_view(lowered).substr(0, separator);
    if (primary == "en") {
        return Language::English;
    }
    if (primary == "es") {
        return Language::Spanish;
    }
    if (primary == "it") {
        return Language::Italian;
    }
    if (primary == "cy") {
        return Language::Welsh;
    }
    if (primary == "gd") {
        return Language::ScottishGaelic;
    }
    if (primary == "ga") {
        return Language::Irish;
    }
    throw std::invalid_argument("unsupported language tag: " +
                                std::string(tag) + " (supported: en, es, it, cy, gd, ga)");
}

std::vector<Phoneme> phonemize(std::string_view text, Language language) {
    switch (language) {
    case Language::English:
        return phonemizeEnglish(text);
    case Language::Spanish:
        return phonemizeSpanish(text);
    case Language::Italian:
        return phonemizeItalian(text);
    case Language::Welsh:
        return phonemizeWelsh(text);
    case Language::ScottishGaelic:
        return phonemizeScottishGaelic(text);
    case Language::Irish:
        return phonemizeIrish(text);
    }
    throw std::invalid_argument("unsupported language");
}

LanguageDefinition parseLanguageDefinition(std::string_view text) {
    LanguageDefinition definition;
    std::vector<std::pair<std::string, size_t>> graphemeRuleLines;
    std::vector<std::pair<std::string, size_t>> phonemeRuleLines;
    size_t lineNumber = 0;
    size_t pos = 0;

    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        ++lineNumber;
        line = trimView(line);
        // '#' is the word-boundary token inside a rule, so rule lines reserve
        // it and keep comments on their own lines. The directive may be
        // followed by any whitespace, not just a space.
        const auto startsWithRule = [&](std::string_view directive) {
            if (line.substr(0, directive.size()) != directive) {
                return false;
            }
            return line.size() == directive.size() ||
                   std::isspace(
                       static_cast<unsigned char>(line[directive.size()])) != 0;
        };
        const bool ruleLine =
            startsWithRule("grapheme-rule") || startsWithRule("phoneme-rule");
        if (!ruleLine) {
            if (const size_t comment = line.find('#');
                comment != std::string_view::npos) {
                line = line.substr(0, comment);
            }
        }
        line = trimView(line);

        if (!line.empty()) {
            const std::vector<std::string> fields = splitFields(line);
            const std::string &directive = fields.front();
            if (directive == "name") {
                definition.name = joinFields(fields, 1);
                if (definition.name.empty()) {
                    languageFileError(lineNumber, "name needs a value");
                }
            } else if (directive == "tag") {
                definition.tag = joinFields(fields, 1);
                if (definition.tag.empty()) {
                    languageFileError(lineNumber, "tag needs a value");
                }
            } else if (directive == "strict") {
                if (fields.size() != 1) {
                    languageFileError(lineNumber, "strict takes no value");
                }
                definition.strictInventory = true;
            } else if (directive == "lenient") {
                if (fields.size() != 1) {
                    languageFileError(lineNumber, "lenient takes no value");
                }
                definition.strictInventory = false;
            } else if (directive == "rhythm-vocalic-npvi" ||
                       directive == "rhythm-intervocalic-rpvi" ||
                       directive == "rhythm-strength") {
                const bool isPair = directive != "rhythm-strength";
                if (fields.size() != (isPair ? 3U : 2U)) {
                    languageFileError(
                        lineNumber, directive + (isPair ? " needs two values"
                                                        : " needs one value"));
                }
                if (isPair) {
                    const double minimum =
                        languageFileNumber(fields[1], lineNumber);
                    const double maximum =
                        languageFileNumber(fields[2], lineNumber);
                    if (!(minimum > 0.0) || !(maximum >= minimum)) {
                        languageFileError(lineNumber,
                                          directive +
                                              " needs a positive ordered band");
                    }
                    if (directive == "rhythm-vocalic-npvi") {
                        if (maximum > 200.0) {
                            languageFileError(
                                lineNumber, "vocalic nPVI must not exceed 200");
                        }
                        definition.typology.vocalicNPviMin = minimum;
                        definition.typology.vocalicNPviMax = maximum;
                    } else {
                        if (maximum > 500.0) {
                            languageFileError(
                                lineNumber,
                                "intervocalic rPVI must not exceed 500 ms");
                        }
                        definition.typology.intervocalicRPviMin = minimum;
                        definition.typology.intervocalicRPviMax = maximum;
                    }
                } else {
                    const double strength =
                        languageFileNumber(fields[1], lineNumber);
                    if (strength < 0.0 || strength > 1.0) {
                        languageFileError(lineNumber,
                                          "rhythm-strength must be in [0, 1]");
                    }
                    definition.typology.rhythmStrength = strength;
                }
            } else if (directive == "tone" || directive == "stress" ||
                       directive == "rhythm" || directive == "rate") {
                if (fields.size() != 2) {
                    languageFileError(lineNumber,
                                      directive + " needs one value");
                }
                if (directive == "rate") {
                    const double value =
                        languageFileNumber(fields[1], lineNumber);
                    if (value <= 0.0) {
                        languageFileError(lineNumber, "rate must be positive");
                    }
                    definition.typology.rate = value;
                } else {
                    const std::string allowed =
                        directive == "tone"
                            ? "none simple complex"
                            : (directive == "stress" ? "none fixed free"
                                                     : "stress syllable mora");
                    std::vector<std::string> choices;
                    std::istringstream choicesStream(allowed);
                    std::string choice;
                    while (choicesStream >> choice) {
                        choices.push_back(choice);
                    }
                    if (std::find(choices.begin(), choices.end(), fields[1]) ==
                        choices.end()) {
                        languageFileError(lineNumber,
                                          "unknown " + directive +
                                              " value: " + fields[1]);
                    }
                    if (directive == "tone") {
                        definition.typology.tone = fields[1];
                    } else if (directive == "stress") {
                        definition.typology.stress = fields[1];
                    } else {
                        definition.typology.rhythm = fields[1];
                    }
                }
            } else if (directive == "phoneme") {
                if (fields.size() < 2) {
                    languageFileError(lineNumber,
                                      "phoneme needs an IPA symbol");
                }
                PhonemeOverride &changes = definition.phonemes[fields[1]];
                for (size_t i = 2; i < fields.size(); ++i) {
                    const size_t equal = fields[i].find('=');
                    if (equal == std::string::npos) {
                        languageFileError(lineNumber,
                                          "expected key=value, got: " +
                                              fields[i]);
                    }
                    const std::string key = fields[i].substr(0, equal);
                    const double value = languageFileNumber(
                        std::string_view(fields[i]).substr(equal + 1),
                        lineNumber);
                    if (key == "duration-scale") {
                        if (value <= 0.0) {
                            languageFileError(
                                lineNumber, "duration-scale must be positive");
                        }
                        changes.durationScale = value;
                    } else if (key == "amplitude") {
                        if (value < 0.0) {
                            languageFileError(lineNumber,
                                              "amplitude must not be negative");
                        }
                        changes.amplitude = value;
                    } else if (key == "pitch-start") {
                        if (value <= 0.0) {
                            languageFileError(lineNumber,
                                              "pitch-start must be positive");
                        }
                        changes.pitchStart = value;
                    } else if (key == "pitch-end") {
                        if (value <= 0.0) {
                            languageFileError(lineNumber,
                                              "pitch-end must be positive");
                        }
                        changes.pitchEnd = value;
                    } else if (key == "formant-scale") {
                        if (value <= 0.0) {
                            languageFileError(lineNumber,
                                              "formant-scale must be positive");
                        }
                        changes.formantScale = value;
                    } else {
                        languageFileError(lineNumber,
                                          "unknown override: " + key);
                    }
                }
            } else if (directive == "grapheme" || directive == "word") {
                if (fields.size() < 2) {
                    languageFileError(lineNumber,
                                      directive + " needs a spelling");
                }
                const std::string key = asciiLower(fields[1]);
                const std::string ipa = joinFields(fields, 2);
                if (directive == "grapheme") {
                    definition.graphemes[key] = ipa;
                } else {
                    definition.words[key] = ipa;
                }
            } else if (directive == "class") {
                if (fields.size() < 2) {
                    languageFileError(lineNumber, "class needs a name");
                }
                if (fields[1] == "#") {
                    languageFileError(lineNumber, "class name '#' is reserved");
                }
                if (fields.size() == 2) {
                    languageFileError(lineNumber, "class " + fields[1] +
                                                      " needs at least one "
                                                      "member");
                }
                definition.classes[fields[1]] =
                    std::vector<std::string>(fields.begin() + 2, fields.end());
            } else if (directive == "grapheme-rule" ||
                       directive == "phoneme-rule") {
                std::string body = joinFields(fields, 1);
                if (body.empty()) {
                    languageFileError(lineNumber, directive + " needs a rule");
                }
                if (directive == "grapheme-rule") {
                    graphemeRuleLines.emplace_back(std::move(body), lineNumber);
                } else {
                    phonemeRuleLines.emplace_back(std::move(body), lineNumber);
                }
            } else {
                languageFileError(lineNumber,
                                  "unknown directive: " + directive);
            }
        }

        if (end == text.size()) {
            break;
        }
        pos = end + 1;
    }

    if (definition.name.empty()) {
        throw std::invalid_argument("language definition has no name");
    }

    const auto validateRules = [&](const auto &lines, bool graphemePhase,
                                   const char *phase) {
        for (const auto &[body, line] : lines) {
            try {
                (void)compileRule(body, graphemePhase, definition.classes);
            } catch (const std::invalid_argument &error) {
                languageFileError(line, std::string(phase) +
                                            " rule: " + error.what());
            }
        }
    };
    validateRules(graphemeRuleLines, true, "grapheme");
    validateRules(phonemeRuleLines, false, "phoneme");
    for (auto &entry : graphemeRuleLines) {
        definition.graphemeRules.push_back(std::move(entry.first));
    }
    for (auto &entry : phonemeRuleLines) {
        definition.phonemeRules.push_back(std::move(entry.first));
    }
    return definition;
}

std::vector<Phoneme> phonemize(std::string_view text,
                               const LanguageDefinition &language,
                               std::vector<std::string> *trace,
                               std::vector<std::string> *warnings) {
    return conlangPhonemes(text, language, trace, warnings);
}

namespace {

// A text token is either a word (lower-cased for matching) or a punctuation
// pause. Non-ASCII code points are kept verbatim so accented words survive.
struct LexiconToken {
    bool isWord = false;
    std::string word;
    char pause = 0;
};

std::vector<LexiconToken> tokenizeForLexicon(std::string_view text) {
    std::vector<LexiconToken> tokens;
    std::string word;
    size_t pos = 0;

    const auto flush = [&]() {
        if (word.empty()) {
            return;
        }
        LexiconToken token;
        token.isWord = true;
        token.word = asciiLower(word);
        tokens.push_back(std::move(token));
        word.clear();
    };

    while (pos < text.size()) {
        const size_t start = pos;
        uint32_t cp = 0;
        if (!decodeUtf8(text, pos, cp)) {
            throw std::invalid_argument("invalid UTF-8 in text");
        }
        const bool asciiWord =
            cp < 0x80 && std::isalnum(static_cast<unsigned char>(cp)) != 0;
        if (asciiWord || cp >= 0x80) {
            word.append(text.data() + start, pos - start);
            continue;
        }
        // An apostrophe between letters belongs to the word (don't, it's).
        if (cp == '\'' && !word.empty() && pos < text.size()) {
            word.push_back('\'');
            continue;
        }
        flush();
        if (cp == ',' || cp == '?' || cp == '!' || cp == '.' || cp == ';' ||
            cp == ':') {
            LexiconToken token;
            token.pause = static_cast<char>(cp);
            tokens.push_back(std::move(token));
        }
    }
    flush();
    return tokens;
}

template <typename Fallback>
std::vector<Phoneme>
phonemizeWithLexicon(std::string_view text, const PronunciationLexicon &lexicon,
                     Fallback fallback, std::vector<std::string> *trace) {
    const std::vector<LexiconToken> tokens = tokenizeForLexicon(text);

    // Context matching uses the orthographic words, so punctuation between
    // them is ignored and case never matters.
    std::vector<std::string> words;
    for (const LexiconToken &token : tokens) {
        if (token.isWord) {
            words.push_back(token.word);
        }
    }

    std::vector<Phoneme> result;
    size_t wordIndex = 0;
    for (const LexiconToken &token : tokens) {
        if (!token.isWord) {
            const char *name = token.pause == ','   ? ","
                               : token.pause == '?' ? "?"
                               : token.pause == '!' ? "!"
                                                    : ".";
            if (const Phoneme *pause = findPhoneme(name)) {
                result.push_back(*pause);
            }
            continue;
        }

        std::vector<Phoneme> mapped;
        bool matched = false;
        bool fromHomograph = false;
        const std::string *before =
            wordIndex > 0 ? &words[wordIndex - 1] : nullptr;
        const std::string *after =
            wordIndex + 1 < words.size() ? &words[wordIndex + 1] : nullptr;

        // Homograph rules are tried in file order before exact entries, and
        // the first matching rule wins.
        for (const HomographRule &rule : lexicon.homographs) {
            if (rule.spelling != token.word) {
                continue;
            }
            if (!rule.before.empty() &&
                (before == nullptr || *before != rule.before)) {
                continue;
            }
            if (!rule.after.empty() &&
                (after == nullptr || *after != rule.after)) {
                continue;
            }
            mapped = parseIpa(rule.ipa);
            matched = true;
            fromHomograph = true;
            break;
        }
        if (!matched) {
            for (const PronunciationEntry &entry : lexicon.words) {
                if (entry.spelling == token.word) {
                    mapped = parseIpa(entry.ipa);
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) {
            mapped = fallback(token.word);
        }
        if (trace != nullptr) {
            trace->push_back(
                std::to_string(wordIndex + 1) + ":" + token.word + ": " +
                (fromHomograph ? "homograph"
                               : (matched ? "lexicon" : "fallback")));
        }
        result.insert(result.end(), mapped.begin(), mapped.end());

        // Word gaps match the built-in front ends: one after every word, with
        // only the trailing one removed at the end of the utterance.
        if (const Phoneme *gap = findPhoneme("_")) {
            Phoneme separator = *gap;
            separator.name = "|";
            separator.duration = 0.035;
            result.push_back(separator);
        }
        ++wordIndex;
    }

    while (!result.empty() && result.back().name == "|") {
        result.pop_back();
    }
    return result;
}

} // namespace

std::vector<Phoneme> phonemize(std::string_view text, Language language,
                               const PronunciationLexicon &lexicon,
                               std::vector<std::string> *trace) {
    return phonemizeWithLexicon(
        text, lexicon,
        [language](std::string_view word) { return phonemize(word, language); },
        trace);
}

std::vector<Phoneme> phonemize(std::string_view text,
                               const LanguageDefinition &language,
                               const PronunciationLexicon &lexicon,
                               std::vector<std::string> *trace,
                               std::vector<std::string> *warnings) {
    return phonemizeWithLexicon(
        text, lexicon,
        [&language, trace, warnings](std::string_view word) {
            return phonemize(word, language, trace, warnings);
        },
        trace);
}

} // namespace formant
