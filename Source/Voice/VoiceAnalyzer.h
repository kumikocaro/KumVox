#pragma once

#include "../Core/Biquad.h"
#include "../Core/DspMath.h"
#include "../Core/Constants.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kumvox
{
inline float hzToMidi (float hz, float a4 = 440.0f) noexcept { return 69.0f + 12.0f * std::log2 (std::max (hz, 1.0f) / a4); }
inline float midiToHz (float midi, float a4 = 440.0f) noexcept { return a4 * std::exp2 ((midi - 69.0f) / 12.0f); }

/** What kind of voice comes in: narrows the search, which shortens the analysis window. */
enum class VoiceRange { Bass, Baritone, Alto, NumRanges };

/**
    Listens to the dry voice: keeps its recent past, tracks its pitch (McLeod, with
    continuity between frames so it does not jump octaves) and lays down pitch marks, one per
    vocal cycle, aligned by cross-correlation with the cycle before. Any number of PsolaVoice
    can then sing from the same marks at other pitches.

    Audio thread only, except prepare(). No allocation after prepare().
*/
class VoiceAnalyzer
{
public:
    struct Mark
    {
        std::int64_t position = 0;
        float period = 240.0f;    // samples per cycle (a fixed step where unvoiced)
        bool voiced = false;
    };

    void prepare (double sampleRate);
    void reset() noexcept;

    /** Studio: marks wait until the analysis is centred on them (more latency, cleaner onsets). */
    void configure (VoiceRange range, bool studio) noexcept;

    void push (const float* mono, int numSamples) noexcept;

    /** Delay between what is sung and what a PsolaVoice plays, for a configuration. */
    static int latencyFor (double sampleRate, VoiceRange range, bool studio) noexcept;

    std::int64_t getWritePosition() const noexcept { return written; }
    float sampleAt (std::int64_t position) const noexcept { return ring[(size_t) (position & kRingMask)]; }
    const float* ringData() const noexcept { return ring.data(); }
    static constexpr std::int64_t kRingMask = (1 << 16) - 1;

    bool  isVoiced() const noexcept     { return voiced; }
    float getFrequency() const noexcept { return frequency; }
    float getClarity() const noexcept   { return clarity; }
    double getSampleRate() const noexcept { return rate; }

    /** The mark closest to `position` that is not past `limit`; extrapolates past the last one. */
    Mark findMark (double position, double limit) const noexcept;

private:
    struct RangeSpec { float minHz, maxHz, windowSeconds; };
    static RangeSpec specFor (VoiceRange range) noexcept;
    void analyse() noexcept;
    void extendMarks() noexcept;
    std::int64_t alignToCycle (std::int64_t previous, std::int64_t predicted, int period) const noexcept;
    std::int64_t alignToPeak (std::int64_t from, int period) const noexcept;
    const Mark& mark (int back) const noexcept { return marks[(size_t) ((numMarks - 1 - back) & kMarkMask)]; }
    void addMark (std::int64_t position, float period, bool isVoicedMark) noexcept;

    static constexpr int kMarkMask = 255;
    static constexpr int kMaxWindow = 1024;

    double rate = 48000.0, lowRate = 16000.0;
    std::vector<float> ring, history, window;
    std::vector<double> energy;
    std::array<float, kMaxWindow> nsdf {};
    std::array<Biquad, 2> antiAlias;
    std::array<Mark, 256> marks;
    std::int64_t numMarks = 0, written = 0;
    int decimation = 3, phase = 0, historyPos = 0, sinceHop = 0, hop = 40;
    int windowSize = 533, minLag = 20, maxLag = 220;
    int markDelay = 0, unvoicedStep = 240;
    bool voiced = false;
    float frequency = 0.0f, clarity = 0.0f, pendingFrequency = 0.0f;
    int pendingCount = 0, missCount = 0;
};
} // namespace kumvox
