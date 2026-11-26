#pragma once

#include "VoiceAnalyzer.h"

#include <array>
#include <vector>

namespace kumvox
{
/** What the tuner knows about the voice every kTick samples. */
struct VoiceTick
{
    bool voiced = false;
    float detected = 0.0f;   // MIDI pitch sung
    float note = 0.0f;       // MIDI pitch it is being pulled to (gliding, before vibrato and transpose)
    float output = 0.0f;     // MIDI pitch that comes out
};

/**
    Lets the blocks of the grid sing along: the analysed dry voice, where its pitch is and
    where the tuner takes it, for the block being processed. Written by the VoiceTuner right
    before the grid runs, on the same thread.
*/
struct VoiceBus
{
    static constexpr int kTick = 32;
    static constexpr int kMaxHeld = 8;

    const VoiceAnalyzer* analyzer = nullptr;
    std::int64_t virtualStart = 0;    // input position of the first sample of this block
    int latency = 0;
    std::vector<VoiceTick> ticks;     // ticks[i / kTick]
    unsigned mask = 0xfffu;           // allowed pitch classes
    float a4 = 440.0f;
    std::array<int, kMaxHeld> held {};   // MIDI keys down, lowest first
    int numHeld = 0;

    const VoiceTick& tickAt (int sample) const noexcept { return ticks[(size_t) (sample / kTick)]; }
    bool ready() const noexcept { return analyzer != nullptr && ! ticks.empty(); }
};
} // namespace kumvox
