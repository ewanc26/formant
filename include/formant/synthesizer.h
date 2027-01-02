#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "formant/voice.h"
#include "formant/phoneme.h"

namespace formant {

// Configuration for pull-based chunked streaming synthesis.
//
// Whole-buffer render() normalises by the utterance peak after rendering the
// final sample. Streaming emits audio before the final sample exists, so it
// applies a deterministic fixed gain and clamps to [-1.0f, 1.0f] instead.
// Equal voice, phonemes, sampleRate and options always produce byte-identical
// float32 PCM regardless of chunk size.
struct StreamOptions {
    double gain = 1.0; // fixed pre-clamp multiplier; must be finite and > 0
};

// Pull-based streaming renderer that yields mono 32-bit IEEE float PCM in
// caller-chosen chunks without waiting for the entire utterance to finish.
// Owns copies of the voice and prepared phonemes, so callers may destroy the
// input vectors immediately after constructing the stream.
class RenderStream {
  public:
    RenderStream(const Voice &voice, const std::vector<Phoneme> &phonemes,
                 int sampleRate = 44100, StreamOptions options = {});
    ~RenderStream();

    RenderStream(RenderStream &&) noexcept;
    RenderStream &operator=(RenderStream &&) noexcept;
    RenderStream(const RenderStream &) = delete;
    RenderStream &operator=(const RenderStream &) = delete;

    // Total number of mono frames the stream will produce.
    int totalSamples() const;
    int sampleRate() const;
    int samplesRendered() const;
    bool done() const;

    // Writes up to `maxFrames` mono float32 samples into `output`, advancing
    // phase and segment state. Returns the number of frames written (0 when
    // done()). Performs no heap allocation.
    std::size_t read(float *output, std::size_t maxFrames);

    // Convenience wrapper that allocates and returns the next chunk (empty when
    // done()).
    std::vector<float> nextChunk(std::size_t maxFrames);

    // Rewinds to sample 0 with the same inputs and state.
    void reset();

  private:
    struct State;
    std::unique_ptr<State> state_;
};

// A pure value describing a render in progress. Default construction starts a
// fresh utterance. Pass the state returned by renderContinued() to the next
// call to append another utterance; no globals or wall-clock state are used.
//
// The accumulated phoneme sequence is the source of truth for the continuous
// context (declination, final rise, vibrato and formant crossfades), which is
// why a chain of calls produces byte-identical audio to one render of the
// concatenation. The remaining fields expose the exact carried values so an
// embedder can inspect or assert them.
struct RenderState {
    std::vector<Phoneme> phonemes; // every utterance rendered so far
    int sampleRate = 0;            // fixed for the whole chain
    double phase = 0.0;            // glottal phase at the end, radians [0, 2pi)
    double noiseTimeBase = 0.0; // absolute sine-noise time at the end, seconds
    int totalSamples = 0;       // combined utterance length in samples
    bool rising = false;        // true when the combined utterance rises
    double subPhase = 0.0;      // #140: F0/2 pulse phase, radians [0, 2pi)
};

// The normalized audio for all phonemes accumulated so far, plus the state to
// carry into the next call. `samples` always contains the whole chain, so the
// final call's buffer is the complete utterance.
struct RenderResult {
    std::vector<float> samples;
    RenderState state;
};

// Renders phonemes to mono 32-bit floating-point PCM. The output is
// deterministic: the same voice and phonemes always produce the same samples.
class Synthesizer {
  public:
    explicit Synthesizer(Voice voice);

    // sampleRate must be at least 8000. The returned buffer has exactly
    // round(total phoneme duration * sampleRate / rate) samples.
    std::vector<float> render(const std::vector<Phoneme> &phonemes,
                              int sampleRate = 44100) const;

    // Appends `phonemes` to `state` and renders the whole accumulated chain.
    // Each phoneme keeps its own attack/release and the scheduler's 35 ms
    // crossfade, so a splice receives exactly the same smooth treatment as
    // any interior phoneme boundary; no extra fade is inserted at the joint.
    // The glottal phase, sine-noise time base, formant inheritance and
    // utterance-wide prosody continue across calls, so the final result is
    // byte-identical to render() of the concatenated phoneme sequence.
    // `sampleRate` must match the state's rate once one has been set, and must
    // be at least 8000. The ceiling taper from issue #108 is stateless (a pure
    // function of frequency and rate), so it needs no carried field.
    RenderResult renderContinued(const std::vector<Phoneme> &phonemes,
                                 int sampleRate, RenderState state) const;

    // Returns a pull-based streaming renderer that yields mono float32 PCM in
    // caller-chosen chunks before the full utterance finishes rendering.
    RenderStream stream(const std::vector<Phoneme> &phonemes,
                        int sampleRate = 44100,
                        StreamOptions options = {}) const;

    const Voice &voice() const { return voice_; }

  private:
    Voice voice_;
};

// Convenience helper: phonemize and render in one call.
std::vector<float> synthesizeText(std::string_view text, const Voice &voice,
                                  int sampleRate = 44100);

// Language-aware convenience overload. The language only selects the text
// front end; rendering is identical for every language.
std::vector<float> synthesizeText(std::string_view text, Language language,
                                  const Voice &voice, int sampleRate = 44100);

} // namespace formant
