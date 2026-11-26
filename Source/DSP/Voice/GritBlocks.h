#pragma once

#include "VoiceBlocks.h"

#include <juce_dsp/juce_dsp.h>

#include <memory>

namespace kumvox
{
/** Saturation for voices: tape, tube, an overloaded console, fuzz, wavefolder, rectifier. 4x oversampled. */
class VoiceDriveBlock final : public DSPBlock
{
public:
    enum Param { Drive, Tone, LowCut, Bias, ModeParam, Mix, LevelDb, NumParams };
    explicit VoiceDriveBlock (StoreId id);
    int getLatencySamples() const noexcept override { return latency; }
    std::vector<std::string> getInfoChips() const override;

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::array<Biquad, 2> cut;
    std::array<OnePole, 2> dcBlock, tone;
    std::vector<float> dryLeft, dryRight;
    FixedDelay dryDelay;
    LinearSmoother drive, bias, mix, level;
    float lastCut = 0.0f, lastTone = -1.0f;
    int latency = 0;
};

/**
    Singing through the wrong speaker: a small practice amp, a telephone, a megaphone, an AM
    radio, a walkie-talkie, an intercom, a tin can. Each one is a band, a couple of resonances,
    its own way of breaking up, a compressor and its noise. 4x oversampled.
*/
class SpeakerBlock final : public DSPBlock
{
public:
    enum Param { Model, Drive, Tone, Squash, Noise, Room, Mix, LevelDb, NumParams };
    static constexpr int kModels = 7;
    explicit SpeakerBlock (StoreId id);
    int getLatencySamples() const noexcept override { return latency; }
    std::vector<std::string> getInfoChips() const override;

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    struct Channel { std::array<Biquad, 2> pre; std::array<Biquad, 6> post; OnePole dc; };
    void updateModel() noexcept;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::array<Channel, 2> channels;
    std::array<DelayLine, 2> room;
    std::vector<float> dryLeft, dryRight;
    FixedDelay dryDelay;
    NoiseSource random;
    EnvelopeFollower squash, gate;
    LinearSmoother drive, mix, level;
    float lastTone = -1.0f;
    double humPhase = 0.0;
    int currentModel = -1, latency = 0;
};
} // namespace kumvox
