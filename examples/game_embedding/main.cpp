// Game embedding example for Formant (#208).
//
// Demonstrates:
//   1. Loading a conlang definition from a .lang file (e.g. exported from
//      Esoterica).
//   2. Creating, serialising and restoring two per-villager voice profiles.
//   3. Whole-buffer handoff (AudioStreamWAV-style float -> int16 conversion).
//   4. Chunked streaming handoff (AudioStreamGenerator-style 512-frame pull
//      loop with mono -> stereo frame packing and underrun silence-fill).
//   5. Measuring time-to-first-sample and total render latency.
//   6. Verifying byte-identical determinism across save/restore and chunk sizes.
//
// Usage:
//   formant_game_embedding_example [lang_file] [utterance] [--out-dir DIR]

#include <formant/formant.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double elapsedMs(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::string readFile(const std::string &path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open file: " + path);
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// Mirrors Godot's AudioStreamWAV (FORMAT_16_BITS, mono, little-endian).
std::vector<uint8_t> floatToPcm16Bytes(const std::vector<float> &samples) {
    std::vector<uint8_t> bytes;
    bytes.reserve(samples.size() * 2);
    for (float s : samples) {
        const double clamped = std::clamp(static_cast<double>(s), -1.0, 1.0);
        const double scaled =
            clamped < 0.0 ? clamped * 32768.0 : clamped * 32767.0;
        const int16_t v = static_cast<int16_t>(
            std::clamp<long>(std::llround(scaled), -32768L, 32767L));
        const uint16_t u = static_cast<uint16_t>(v);
        bytes.push_back(static_cast<uint8_t>(u & 0xffu));
        bytes.push_back(static_cast<uint8_t>((u >> 8) & 0xffu));
    }
    return bytes;
}

// Mirrors Godot's AudioStreamGeneratorPlayback::push_buffer(PackedVector2Array)
// where each stereo frame holds (left, right) floats in [-1, 1].
struct StereoFrame {
    float left = 0.0f;
    float right = 0.0f;
};

struct StreamStats {
    std::vector<float> mono;
    double setupMs = 0.0;
    double firstChunkMs = 0.0;
    double totalMs = 0.0;
    std::size_t chunks = 0;
    std::size_t underrunPadFrames = 0;
    float peak = 0.0f;
};

StreamStats renderViaGeneratorHandoff(const formant::VillagerVoiceProfile &speaker,
                                      const std::vector<formant::Phoneme> &phonemes,
                                      int sampleRate, std::size_t chunkFrames,
                                      formant::StreamOptions options) {
    StreamStats stats;
    const formant::Synthesizer synth(speaker.voice);

    const auto t0 = Clock::now();
    formant::RenderStream stream = synth.stream(phonemes, sampleRate, options);
    const auto tSetup = Clock::now();
    stats.setupMs = elapsedMs(t0, tSetup);

    stats.mono.reserve(static_cast<std::size_t>(stream.totalSamples()));
    std::vector<float> scratch(chunkFrames, 0.0f);
    std::vector<StereoFrame> godotBuffer(chunkFrames);

    while (!stream.done()) {
        const std::size_t got = stream.read(scratch.data(), chunkFrames);
        // Pack mono float PCM into stereo frames for AudioStreamGenerator.
        for (std::size_t i = 0; i < got; ++i) {
            const float sample = scratch[i];
            godotBuffer[i] = {sample, sample};
            stats.peak = std::max(stats.peak, std::abs(sample));
        }
        // On a short final chunk or producer underrun, pad the remaining ring
        // buffer frames with silence so playback stays click-free rather than
        // repeating stale samples.
        for (std::size_t i = got; i < chunkFrames; ++i) {
            godotBuffer[i] = {0.0f, 0.0f};
            ++stats.underrunPadFrames;
        }
        if (stats.chunks == 0) {
            stats.firstChunkMs = elapsedMs(t0, Clock::now());
        }
        stats.mono.insert(stats.mono.end(), scratch.begin(),
                          scratch.begin() + static_cast<std::ptrdiff_t>(got));
        ++stats.chunks;
    }

    const auto tEnd = Clock::now();
    stats.totalMs = elapsedMs(t0, tEnd);
    return stats;
}

bool floatBuffersByteIdentical(const std::vector<float> &a,
                               const std::vector<float> &b) {
    if (a.size() != b.size()) {
        return false;
    }
    return a.empty() ||
           std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

std::string sha256Floats(const std::vector<float> &samples) {
    const std::string_view bytes(
        reinterpret_cast<const char *>(samples.data()),
        samples.size() * sizeof(float));
    return formant::sha256Hex(bytes);
}

} // namespace

int main(int argc, char **argv) {
    try {
        std::string langPath = "examples/velta.lang";
        std::string utterance = "Velta shael, toran.";
        std::string outDir;

        int positional = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--out-dir" && i + 1 < argc) {
                outDir = argv[++i];
            } else if (arg == "--help" || arg == "-h") {
                std::cout << "Usage: " << argv[0]
                          << " [lang_file] [utterance] [--out-dir DIR]\n";
                return 0;
            } else if (positional == 0) {
                langPath = arg;
                ++positional;
            } else if (positional == 1) {
                utterance = arg;
                ++positional;
            } else {
                throw std::invalid_argument("unexpected argument: " + arg);
            }
        }

        constexpr int kSampleRate = 44100;
        constexpr std::size_t kChunkFrames = 512; // ~11.6 ms at 44.1 kHz
        const formant::StreamOptions streamOptions;

        const std::string langSource = readFile(langPath);
        const formant::LanguageDefinition language =
            formant::parseLanguageDefinition(langSource);

        // Two distinct villagers sharing the same language file.
        const formant::VillagerVoiceProfile miraSaved =
            formant::makeVillagerProfile("mira", 1042, language.tag, "alto");
        const formant::VillagerVoiceProfile torinSaved =
            formant::makeVillagerProfile("torin", 2089, language.tag, "bass");

        // Save-file round-trip: serialise to text and restore exactly.
        const std::string miraBlob =
            formant::serializeVillagerProfile(miraSaved);
        const std::string torinBlob =
            formant::serializeVillagerProfile(torinSaved);
        const formant::VillagerVoiceProfile mira =
            formant::parseVillagerProfile(miraBlob);
        const formant::VillagerVoiceProfile torin =
            formant::parseVillagerProfile(torinBlob);

        std::cout << "Language: " << language.name << " (" << language.tag
                  << ")\n"
                  << "Utterance: \"" << utterance << "\"\n"
                  << "Sample rate: " << kSampleRate
                  << " Hz, chunk size: " << kChunkFrames << " frames ("
                  << std::fixed << std::setprecision(2)
                  << (1000.0 * static_cast<double>(kChunkFrames) / kSampleRate)
                  << " ms)\n\n";

        const std::array<const formant::VillagerVoiceProfile *, 2> villagers = {
            &mira, &torin};
        std::vector<std::vector<float>> wholeOutputs;
        std::vector<std::vector<float>> streamOutputs;

        for (const formant::VillagerVoiceProfile *v : villagers) {
            const auto tp0 = Clock::now();
            std::vector<std::string> warnings;
            const std::vector<formant::Phoneme> phonemes =
                formant::phonemizeForVillager(utterance, *v, language, nullptr,
                                              &warnings);
            const auto tp1 = Clock::now();
            const double phonemizeMs = elapsedMs(tp0, tp1);

            // 1. Whole-buffer handoff (AudioStreamWAV path).
            const auto tw0 = Clock::now();
            const std::vector<float> whole =
                formant::Synthesizer(v->voice).render(phonemes, kSampleRate);
            const std::vector<uint8_t> pcm16 = floatToPcm16Bytes(whole);
            const auto tw1 = Clock::now();
            const double wholeMs = elapsedMs(tw0, tw1);

            // 2. Streaming chunked handoff (AudioStreamGenerator path).
            const StreamStats streamed = renderViaGeneratorHandoff(
                *v, phonemes, kSampleRate, kChunkFrames, streamOptions);

            // 3. Determinism & chunk-size independence checks.
            const auto &orig = (v->id == "mira") ? miraSaved : torinSaved;
            const std::vector<float> wholeOrig =
                formant::Synthesizer(orig.voice).render(phonemes, kSampleRate);
            const StreamStats streamed256 = renderViaGeneratorHandoff(
                orig, phonemes, kSampleRate, 256, streamOptions);
            if (!floatBuffersByteIdentical(whole, wholeOrig)) {
                throw std::runtime_error("save/restore whole mismatch for " +
                                         v->id);
            }
            if (!floatBuffersByteIdentical(streamed.mono, streamed256.mono)) {
                throw std::runtime_error("chunk-size stream mismatch for " +
                                         v->id);
            }

            const double audioSeconds =
                static_cast<double>(whole.size()) / kSampleRate;
            std::cout << "Villager: " << v->id << " (base=" << v->base
                      << ", seed=" << v->seed << ", pitch=" << std::fixed
                      << std::setprecision(1) << v->voice.pitch
                      << " Hz, formantScale=" << std::setprecision(3)
                      << v->voice.formantScale << ", rate=" << v->voice.rate
                      << ", breathiness=" << v->voice.breathiness << ")\n"
                      << "  audio: " << std::setprecision(3) << audioSeconds
                      << " s (" << whole.size() << " samples, " << pcm16.size()
                      << " bytes PCM16)\n"
                      << "  phonemize: " << std::setprecision(3) << phonemizeMs
                      << " ms\n"
                      << "  stream: setup=" << streamed.setupMs
                      << " ms, first-chunk=" << streamed.firstChunkMs
                      << " ms (TTFA incl. phonemize: "
                      << (phonemizeMs + streamed.firstChunkMs)
                      << " ms), total=" << streamed.totalMs
                      << " ms, chunks=" << streamed.chunks
                      << ", peak=" << streamed.peak
                      << ", tail-pad=" << streamed.underrunPadFrames
                      << " frames\n"
                      << "  whole+pcm16: total=" << wholeMs << " ms (RTF="
                      << std::setprecision(1)
                      << (audioSeconds * 1000.0 / std::max(0.001, wholeMs))
                      << "x)\n"
                      << "  sha256(whole-f32):  " << sha256Floats(whole) << "\n"
                      << "  sha256(stream-f32): " << sha256Floats(streamed.mono)
                      << "\n"
                      << "  warnings: " << warnings.size() << "\n\n";

            wholeOutputs.push_back(whole);
            streamOutputs.push_back(streamed.mono);

            if (!outDir.empty()) {
                std::filesystem::create_directories(outDir);
                formant::writeWav(outDir + "/" + v->id + "-whole.wav", whole,
                                  kSampleRate);
                formant::writeAudioFile(outDir + "/" + v->id + "-stream.wav",
                                        streamed.mono, kSampleRate,
                                        formant::AudioFormat::Float32);
            }
        }

        if (floatBuffersByteIdentical(wholeOutputs[0], wholeOutputs[1]) ||
            floatBuffersByteIdentical(streamOutputs[0], streamOutputs[1])) {
            throw std::runtime_error(
                "two distinct villagers produced identical PCM");
        }

        std::cout << "OK: restored profiles match originals byte-for-byte, "
                     "stream is chunk-size independent, and villagers are "
                     "distinct.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
