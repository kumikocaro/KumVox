#pragma once

#include "../../Core/Biquad.h"
#include "../../Core/DspPrimitives.h"
#include "../../Core/Smoothing.h"
#include "../../Graph/DSPBlock.h"
#include "../../Voice/PsolaVoice.h"
#include "../../Voice/VoiceBus.h"

#include <array>
#include <vector>

namespace kumvox
{
/** Deterministic white noise, -1..1. */
class NoiseSource
{
public:
    float next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return (float) (std::int32_t) state * (1.0f / 2147483648.0f);
    }
    float next01() noexcept { return 0.5f + 0.5f * next(); }

private:
    std::uint32_t state = 0x2f6e2b1u;
};

/**
    Four more singers from the same dry voice: in scale steps from the tuner's note, in fixed
    semitones, or on the MIDI keys held down.
*/
class HarmonyBlock final : public DSPBlock
{
public:
    static constexpr int kVoices = 4;
    enum class Mode { Scale, Chromatic, Midi };
    enum Param { ModeParam, Interval1, Interval2, Interval3, Interval4, Level1, Level2, Level3, Level4,
                 Pan1, Pan2, Pan3, Pan4, Robot, Humanize, Formant, Glide, DryDb, NumParams };
    explicit HarmonyBlock (StoreId id);

    bool isParamRelevant (int param) const noexcept override;
    std::vector<std::string> getInfoChips() const override;

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    struct Singer
    {
        PsolaVoice voice;
        float pitch = 60.0f, gain = 0.0f, drift = 0.0f, driftTarget = 0.0f;
        int driftCount = 0, delay = 0;
        bool sounding = false;
    };
    std::array<Singer, kVoices> singers;
    NoiseSource random;
    LinearSmoother dry;
    std::array<float, VoiceBus::kTick> scratch {};
};

/** Artificial double tracking: up to four copies a few cents and milliseconds away, never still. */
class DoublerBlock final : public DSPBlock
{
public:
    enum Param { Voices, TimeMs, Cents, Drift, Width, LevelDb, NumParams };
    explicit DoublerBlock (StoreId id);

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    struct Copy { double head = 0.0; float wander = 0.0f, wanderTarget = 0.0f, gain = 0.0f; int count = 0; };
    DelayLine line;
    std::array<Copy, 4> copies;
    NoiseSource random;
    LinearSmoother level;
};

/**
    Channel vocoder: the voice's spectrum over a carrier of its own, which follows the tuner's
    melody, makes a chord of the scale around it, holds a note or plays the MIDI keys.
*/
class VocoderBlock final : public DSPBlock
{
public:
    static constexpr int kMaxBands = 32;
    enum class Source { Melody, Chord, Fixed, Midi };
    enum Param { Carrier, SourceParam, Note, Octave, Bands, Formant, ResponseMs, Detune, Sibilance, Mix, LevelDb, NumParams };
    explicit VocoderBlock (StoreId id);
    bool isParamRelevant (int param) const noexcept override;

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    static constexpr int kNotes = 8;
    struct Band
    {
        std::array<Biquad, 2> analysis;
        std::array<std::array<Biquad, 2>, 2> synthesis;
        float envelope = 0.0f;
    };
    struct Oscillator { std::array<double, 2> phase {}; float gain = 0.0f, pitch = 48.0f; };

    void updateBands() noexcept;
    float carrierSample (double& phase, double increment, int shape) noexcept;

    std::array<Band, kMaxBands> bands;
    std::array<Oscillator, kNotes> oscillators;
    NoiseSource random;
    Biquad sibilanceFilter;
    LinearSmoother mix, level;
    float noiseAmount = 0.0f, makeup = 1.0f, holdPitch = 48.0f;
    int numBands = 0;
    float bandFormant = 1000.0f;
};

/** Split-band de-esser. */
class DeEsserBlock final : public DSPBlock
{
public:
    enum Param { Frequency, ThresholdDb, RangeDb, ModeParam, Listen, NumParams };
    explicit DeEsserBlock (StoreId id);

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    std::array<std::array<Biquad, 2>, 2> highPass;
    EnvelopeFollower detector;
    float reductionDb = 0.0f, attack = 0.0f, release = 0.0f, lastFrequency = 0.0f;
};

/** Air (harmonics above a corner), presence and body: what a microphone lacks. */
class ExciterBlock final : public DSPBlock
{
public:
    enum Param { Frequency, Air, Presence, Body, LowCut, NumParams };
    explicit ExciterBlock (StoreId id);

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    struct Channel { std::array<Biquad, 2> cut; Biquad high, highAfter, presence; OnePole low; };
    std::array<Channel, 2> channels;
    LinearSmoother air, body;
    float lastFrequency = 0.0f, lastPresence = -100.0f, lastCut = 0.0f;
};

/** Cassette: wow, flutter, saturation, hiss, dropouts and a worn top end. */
class CassetteBlock final : public DSPBlock
{
public:
    enum Param { Wow, Flutter, Saturation, Age, Hiss, Dropouts, Mix, NumParams };
    explicit CassetteBlock (StoreId id);

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    std::array<DelayLine, 2> lines;
    std::array<Biquad, 2> topLow, headBump, hissLow;
    Lfo wow, flutter;
    NoiseSource random;
    LinearSmoother mix, saturation;
    float wander = 0.0f, dropGain = 1.0f, dropTarget = 1.0f, lastAge = -1.0f, ageSmooth = 0.0f;
    int dropCount = 0;
};

/** Tempo-stepped glitches on the recent past: stutter, reverse, tape stop, freeze, falling repeats, chop. */
class GlitchBlock final : public DSPBlock
{
public:
    enum class Kind { Stutter, Reverse, TapeStop, Freeze, Fall, Chop, NumKinds };
    enum Param { ModeParam, Probability, Step, Repeats, Mix, NumParams };
    explicit GlitchBlock (StoreId id);

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    float read (int channel, double position) const noexcept;

    std::array<std::vector<float>, 2> ring;
    std::int64_t written = 0, stepStart = 0;
    int stepLength = 12000;
    bool active = false;
    Kind kind = Kind::Stutter;
    NoiseSource random;
    LinearSmoother mix;
    float effect = 0.0f;
    std::array<float, 2> lastOut {};
    std::array<float, 2> jump {};
};

/** Ring modulator and frequency shifter; the carrier can follow the pitch of the voice. */
class AlienBlock final : public DSPBlock
{
public:
    enum Param { ModeParam, Frequency, Follow, Ratio, Feedback, Lfo, Mix, NumParams };
    explicit AlienBlock (StoreId id);
    bool isParamRelevant (int param) const noexcept override;

protected:
    void prepareBlock (double, int) override;
    void resetBlock() noexcept override;
    void processBlock (float*, float*, int) noexcept override;

private:
    struct AllpassPair { std::array<std::array<double, 4>, 4> a {}, b {}; double delayed = 0.0; };
    std::array<AllpassPair, 2> hilbert;
    std::array<float, 2> last {};
    double phase = 0.0, lfoPhase = 0.0;
    float frequency = 100.0f;
    LinearSmoother mix;
};
} // namespace kumvox
