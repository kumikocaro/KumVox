#pragma once

#include "VoiceAnalyzer.h"

#include <array>

namespace kumvox
{
/**
    One singing voice made out of the analysed one (TD-PSOLA): cycles are taken at the marks
    and laid down again at another distance, which changes the pitch and leaves the vowel; each
    cycle can also be resampled, which moves the formants on their own.

    At its own pitch with no formant shift the cycles overlap to exactly the input.
    Audio thread; no allocation.
*/
class PsolaVoice
{
public:
    struct Settings
    {
        float outputHz = 0.0f;          // pitch to sing at; <= 0 keeps the voice's own
        float formantSemitones = 0.0f;
        float formantFollow = 0.0f;     // 0 keeps the vowel, 1 lets it move with the pitch
    };

    static void buildTables();          // message thread, once
    void reset() noexcept;
    /** VoiceAnalyzer::latencyFor(): what separates a virtual position from the input's end. */
    void setLatency (int samples) noexcept { latency = samples; }

    /** Adds numSamples to `out`. `virtualStart` is the input position out[0] stands for. */
    void render (const VoiceAnalyzer& analyzer, const Settings& settings, float gainStart, float gainEnd,
                 std::int64_t virtualStart, float* out, int numSamples) noexcept;

private:
    struct Grain
    {
        double centre = 0.0;
        float left = 0.0f, right = 0.0f, rate = 1.0f, gain = 0.0f;
        std::int64_t source = 0;
        bool active = false;
    };

    void launch (const VoiceAnalyzer& analyzer, const Settings& settings) noexcept;

    std::array<Grain, 24> grains;
    double nextCentre = 0.0;
    float nextLeft = 240.0f;
    std::int64_t lastVirtual = -1;
    int latency = 256;
};
} // namespace kumvox
