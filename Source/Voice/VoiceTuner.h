#pragma once

#include "PsolaVoice.h"
#include "VoiceBus.h"

#include <atomic>
#include <array>

namespace kumvox
{
/**
    The autotune: follows the voice, decides which note it should be on and how fast it gets
    there, and sings it again with a PsolaVoice. Fills the VoiceBus for the grid.

    Parameters are plain values set once per block; everything moves smoothly inside.
*/
class VoiceTuner
{
public:
    enum class Mode { Scale, Midi, Robot };

    struct Parameters
    {
        bool on = true;
        Mode mode = Mode::Scale;
        unsigned mask = 0xfffu;
        float retuneMs = 20.0f;
        float amount = 1.0f;        // 0..1
        float humanize = 0.0f;      // 0..1: held notes are corrected slower
        float flex = 0.0f;          // 0..1: notes far from the target are left alone
        float nerve = 0.3f;         // 0..1: 0 sticks to a note, 1 jumps at the slightest move
        float glideMs = 0.0f;
        float vibratoDepth = 0.0f;  // semitones
        float vibratoHz = 5.5f;
        float vibratoDelayMs = 300.0f;
        float transpose = 0.0f;     // semitones
        float formant = 0.0f;       // semitones
        float formantFollow = 0.0f; // 0..1
        float mix = 1.0f;
        float robotNote = 45.0f;
        float a4 = 440.0f;
    };

    /** One point of the pitch history, for the view. */
    struct TracePoint { float detected = 0.0f, output = 0.0f, note = 0.0f; bool voiced = false; };

    void prepare (double sampleRate, int maxBlockSize);
    void reset() noexcept;

    /** Message thread or before processing: range and latency mode (changes the latency). */
    void configure (VoiceRange range, bool studio) noexcept;
    int getLatencySamples() const noexcept { return latency.load (std::memory_order_relaxed); }

    void setParameters (const Parameters& p) noexcept { params = p; }
    void noteOn (int note) noexcept;
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept { numHeld = 0; }

    /** In place, numSamples <= maxBlockSize. */
    void process (float* left, float* right, int numSamples) noexcept;

    VoiceBus& getBus() noexcept { return bus; }

    //== Telemetry (any thread) =================================================
    TracePoint getLatest() const noexcept;
    /** The view drains this: one point about every 8 ms (kTraceSeconds). */
    static constexpr float kTraceSeconds = 0.008f;
    bool popTrace (TracePoint& point) noexcept;
    void setTracing (bool shouldTrace) noexcept { tracing.store (shouldTrace, std::memory_order_relaxed); }

private:
    void updateControl (float seconds) noexcept;
    void applyConfiguration() noexcept;
    void pushTrace (int numSamples) noexcept;

    VoiceAnalyzer analyzer;
    PsolaVoice voice;
    VoiceBus bus;
    Parameters params;

    double rate = 48000.0;
    std::vector<float> mono, wet;
    std::array<std::vector<float>, 2> dryRing;
    std::int64_t dryPos = 0;

    std::atomic<int> requestedConfig { 2 }, latency { 264 };
    int activeConfig = -1;

    // Control state
    bool wasVoiced = false;
    int targetNote = 60;
    float glideNote = 60.0f, correction = 0.0f, sustain = 0.0f, outputPitch = 60.0f;
    float transposeSmooth = 0.0f, formantSmooth = 0.0f, followSmooth = 0.0f, mixSmooth = 1.0f;
    double vibratoPhase = 0.0;

    std::array<int, VoiceBus::kMaxHeld> heldOrder {};   // in the order they were pressed
    int numHeld = 0;

    std::atomic<float> latestDetected { 0.0f }, latestOutput { 0.0f }, latestNote { 0.0f };
    std::atomic<bool> latestVoiced { false }, tracing { false };
    std::array<TracePoint, 4096> trace;   // single producer (audio), single consumer (view)
    std::atomic<unsigned> traceWrite { 0 }, traceRead { 0 };
    int traceCount = 0;
};
} // namespace kumvox
