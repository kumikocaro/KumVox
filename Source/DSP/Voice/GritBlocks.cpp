#include "GritBlocks.h"

#include "../../Core/DspMath.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace kumvox
{
namespace
{
    constexpr ParamInfo kDriveParams[] = {
        { "drive",  "Drive",        0.0f, 100.0f,  35.0f, "%",  false },
        { "tone",   "Tono",         0.0f, 100.0f,  60.0f, "%",  false },
        { "lowcut", "Corte grave", 20.0f, 600.0f, 120.0f, "Hz", false },
        { "bias",   "Asimetria",    0.0f, 100.0f,  20.0f, "%",  false },
        { "mode",   "Tipo",         0.0f,   5.0f,   1.0f, "Cinta|Valvula|Consola|Fuzz|Pliegue|Rectificador", true },
        { "mix",    "Mezcla",       0.0f, 100.0f, 100.0f, "%",  false },
        { "level",  "Nivel",      -24.0f,  12.0f,   0.0f, "dB", false },
    };
    static_assert (std::size (kDriveParams) == VoiceDriveBlock::NumParams);
    constexpr const char* kDriveNames[] { "Cinta", "Valvula", "Consola", "Fuzz", "Pliegue", "Rectificador" };

    constexpr ParamInfo kSpeakerParams[] = {
        { "model",  "Modelo",   0.0f,   6.0f,   0.0f, "Ampli chico|Telefono|Megafono|Radio AM|Walkie|Intercom|Lata", true },
        { "drive",  "Drive",    0.0f, 100.0f,  40.0f, "%",  false },
        { "tone",   "Tono",     0.0f, 100.0f,  50.0f, "%",  false },
        { "squash", "Aplaste",  0.0f, 100.0f,  40.0f, "%",  false },
        { "noise",  "Ruido",    0.0f, 100.0f,   8.0f, "%",  false },
        { "room",   "Cuarto",   0.0f, 100.0f,  10.0f, "%",  false },
        { "mix",    "Mezcla",   0.0f, 100.0f, 100.0f, "%",  false },
        { "level",  "Nivel",  -24.0f,  12.0f,   0.0f, "dB", false },
    };
    static_assert (std::size (kSpeakerParams) == SpeakerBlock::NumParams);
    constexpr const char* kSpeakerNames[] { "Ampli chico", "Telefono", "Megafono", "Radio AM", "Walkie", "Intercom", "Lata" };

    /** Band, two resonances and how it breaks up. */
    struct SpeakerModel
    {
        float lowCut, highCut, cutQ;
        float f1, q1, g1, f2, q2, g2;
        float gainDb, bias, hum, hiss, trimDb;
        bool hard;
    };
    constexpr SpeakerModel kSpeakers[] = {
        {  160.0f, 4600.0f, 0.80f,  420.0f, 1.2f,  3.0f, 2400.0f, 1.4f,  6.0f, 12.0f, 0.22f, 0.5f, 0.5f, -4.0f, false },
        {  340.0f, 3300.0f, 1.10f,  900.0f, 1.0f,  2.0f, 2100.0f, 2.0f,  5.0f,  9.0f, 0.05f, 0.1f, 0.6f, -2.0f, true },
        {  480.0f, 4200.0f, 1.40f, 1150.0f, 2.2f,  8.0f, 2700.0f, 3.0f,  7.0f, 18.0f, 0.30f, 0.0f, 0.4f, -7.0f, false },
        {  180.0f, 4300.0f, 0.75f,  700.0f, 0.8f,  2.0f, 1900.0f, 1.0f,  2.5f, 10.0f, 0.12f, 0.4f, 1.2f, -3.0f, false },
        {  520.0f, 2900.0f, 1.30f, 1300.0f, 1.8f,  6.0f, 2300.0f, 2.5f,  4.0f, 22.0f, 0.10f, 0.0f, 1.5f, -8.0f, true },
        {  300.0f, 3600.0f, 1.00f,  620.0f, 2.5f,  5.0f, 1600.0f, 1.5f,  3.0f, 12.0f, 0.18f, 0.8f, 0.4f, -4.0f, false },
        {  420.0f, 5200.0f, 1.00f,  980.0f, 7.0f, 13.0f, 2450.0f, 8.0f, 11.0f,  6.0f, 0.10f, 0.0f, 0.1f, -6.0f, false },
    };
    static_assert (std::size (kSpeakers) == SpeakerBlock::kModels);

    float shape (int mode, float x, float bias) noexcept
    {
        switch (mode)
        {
            case 0:   // tape: soft both ways
                return std::tanh (x * 0.9f + 0.15f * bias) - std::tanh (0.15f * bias);
            case 1:   // tube: the bottom half gives in earlier
            {
                const float b = 0.2f + 0.5f * bias;
                const float y = x + b;
                return (y > 0.0f ? std::tanh (y) : std::tanh (y * (1.0f + 0.7f * bias)) / (1.0f + 0.35f * bias)) - std::tanh (b);
            }
            case 2:   // console: clean, then a wall
            {
                const float y = x + 0.25f * bias;
                return y / std::pow (1.0f + std::pow (std::abs (y), 6.0f), 1.0f / 6.0f) - 0.25f * bias;
            }
            case 3:   // fuzz: almost square, starved
            {
                const float y = x * 3.0f + 0.5f * bias;
                return std::clamp (std::tanh (y * 1.6f) + 0.18f * std::tanh (x * 0.5f), -1.0f, 1.0f) * 0.85f;
            }
            case 4:   // folder
                return std::sin (x * 1.35f + 0.6f * bias) - std::sin (0.6f * bias);
            default:  // rectifier: octave up out of every cycle
            {
                const float y = std::tanh (x * 1.2f);
                const float amount = 0.35f + 0.65f * bias;
                return y * (1.0f - amount) + (std::abs (y) * 1.6f - 0.55f) * amount;
            }
        }
    }
} // namespace

//==============================================================================
VoiceDriveBlock::VoiceDriveBlock (StoreId id) : DSPBlock (id, BlockType::VoiceDrive, kDriveParams, NumParams) {}

std::vector<std::string> VoiceDriveBlock::getInfoChips() const
{
    return { kDriveNames[std::clamp ((int) std::lround (getParam (ModeParam)), 0, 5)], "Oversampling 4x" };
}

void VoiceDriveBlock::prepareBlock (double sampleRate, int maxBlockSize)
{
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) maxBlockSize);
    latency = (int) std::lround (oversampling->getLatencyInSamples());
    dryLeft.assign ((size_t) maxBlockSize, 0.0f);
    dryRight.assign ((size_t) maxBlockSize, 0.0f);
    dryDelay.prepare (latency);
    drive.prepare (sampleRate * 4.0, 0.03);
    bias.prepare (sampleRate * 4.0, 0.03);
    mix.prepare (sampleRate, 0.02);
    level.prepare (sampleRate, 0.02);
    for (auto& f : dcBlock) f.setCutoff (sampleRate, 18.0f);
    lastCut = 0.0f;
    lastTone = -1.0f;
    resetBlock();
}

void VoiceDriveBlock::resetBlock() noexcept
{
    if (oversampling != nullptr) oversampling->reset();
    for (auto& f : cut) f.reset();
    for (auto& f : dcBlock) f.reset();
    for (auto& f : tone) f.reset();
    dryDelay.reset();
    drive.setCurrentAndTarget (dbToGain (getParam (Drive) * 0.42f));
    bias.setCurrentAndTarget (getParam (Bias) * 0.01f);
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
    level.setCurrentAndTarget (dbToGain (getParam (LevelDb)));
}

void VoiceDriveBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    if (std::abs (getParam (LowCut) - lastCut) > 0.1f)
    {
        lastCut = getParam (LowCut);
        for (auto& f : cut) f.setHighPass (getSampleRate(), lastCut);
    }
    if (std::abs (getParam (Tone) - lastTone) > 0.05f)
    {
        lastTone = getParam (Tone);
        for (auto& f : tone) f.setCutoff (getSampleRate(), 900.0f * std::pow (20.0f, lastTone * 0.01f));
    }
    drive.setTarget (dbToGain (getParam (Drive) * 0.42f));
    bias.setTarget (getParam (Bias) * 0.01f);
    mix.setTarget (getParam (Mix) * 0.01f);
    level.setTarget (dbToGain (getParam (LevelDb)));
    const int mode = std::clamp ((int) std::lround (getParam (ModeParam)), 0, 5);

    std::copy_n (left, numSamples, dryLeft.begin());
    std::copy_n (right, numSamples, dryRight.begin());
    dryDelay.process (dryLeft.data(), dryRight.data(), numSamples);

    float* channels[] { left, right };
    for (size_t ch = 0; ch < 2; ++ch)
        for (int i = 0; i < numSamples; ++i)
            channels[ch][i] = cut[ch].process (channels[ch][i]);

    juce::dsp::AudioBlock<float> block (channels, 2, (size_t) numSamples);
    auto up = oversampling->processSamplesUp (block);
    float* upL = up.getChannelPointer (0);
    float* upR = up.getChannelPointer (1);
    for (size_t n = 0; n < up.getNumSamples(); ++n)
    {
        const float g = drive.next() * 2.0f, b = bias.next();
        upL[n] = shape (mode, upL[n] * g, b);
        upR[n] = shape (mode, upR[n] * g, b);
    }
    oversampling->processSamplesDown (block);

    // Loud in, about as loud out: most of the drive is taken back.
    const float undo = 0.5f / std::pow (std::max (1.0f, drive.getCurrent()), 0.55f);
    for (int i = 0; i < numSamples; ++i)
    {
        const float m = mix.next(), g = level.next() * undo * 1.1f;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float wet = dcBlock[ch].highPass (tone[ch].lowPass (channels[ch][i])) * g;
            const float dry = ch == 0 ? dryLeft[(size_t) i] : dryRight[(size_t) i];
            channels[ch][i] = dry + (wet - dry) * m;
        }
    }
}

//==============================================================================
SpeakerBlock::SpeakerBlock (StoreId id) : DSPBlock (id, BlockType::Speaker, kSpeakerParams, NumParams) {}

std::vector<std::string> SpeakerBlock::getInfoChips() const
{
    return { kSpeakerNames[std::clamp ((int) std::lround (getParam (Model)), 0, kModels - 1)], "Oversampling 4x" };
}

void SpeakerBlock::prepareBlock (double sampleRate, int maxBlockSize)
{
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) maxBlockSize);
    latency = (int) std::lround (oversampling->getLatencyInSamples());
    dryLeft.assign ((size_t) maxBlockSize, 0.0f);
    dryRight.assign ((size_t) maxBlockSize, 0.0f);
    dryDelay.prepare (latency);
    for (auto& r : room) r.prepare ((int) (sampleRate * 0.06));
    squash.setTimes (sampleRate, 2.0f, 90.0f);
    gate.setTimes (sampleRate, 5.0f, 250.0f);
    drive.prepare (sampleRate * 4.0, 0.03);
    mix.prepare (sampleRate, 0.02);
    level.prepare (sampleRate, 0.02);
    for (auto& c : channels) c.dc.setCutoff (sampleRate, 30.0f);
    currentModel = -1;
    resetBlock();
}

void SpeakerBlock::resetBlock() noexcept
{
    if (oversampling != nullptr) oversampling->reset();
    for (auto& c : channels)
    {
        for (auto& f : c.pre) f.reset();
        for (auto& f : c.post) f.reset();
        c.dc.reset();
    }
    for (auto& r : room) r.reset();
    dryDelay.reset();
    squash.reset();
    gate.reset();
    updateModel();
    drive.setCurrentAndTarget (dbToGain (kSpeakers[currentModel].gainDb * getParam (Drive) * 0.02f));
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
    level.setCurrentAndTarget (dbToGain (getParam (LevelDb)));
}

void SpeakerBlock::updateModel() noexcept
{
    const int model = std::clamp ((int) std::lround (getParam (Model)), 0, kModels - 1);
    const float toneParam = getParam (Tone);
    if (model == currentModel && std::abs (toneParam - lastTone) < 0.05f)
        return;
    currentModel = model;
    lastTone = toneParam;
    const auto& m = kSpeakers[model];
    const double rate = getSampleRate();
    const float top = m.highCut * std::exp2 ((toneParam - 50.0f) / 50.0f * 0.7f);
    for (auto& c : channels)
    {
        c.pre[0].setHighPass (rate, m.lowCut, 0.7f);
        c.pre[1].setPeak (rate, m.f1, m.q1, m.g1 * 0.5f);
        c.post[0].setHighPass (rate, m.lowCut, m.cutQ);
        c.post[1].setHighPass (rate, m.lowCut * 0.8f, 0.7f);
        c.post[2].setPeak (rate, m.f1, m.q1, m.g1 * 0.5f);
        c.post[3].setPeak (rate, m.f2, m.q2, m.g2);
        c.post[4].setLowPass (rate, top, m.cutQ);
        c.post[5].setLowPass (rate, top * 1.15f, 0.7f);
    }
}

void SpeakerBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    updateModel();
    const auto& m = kSpeakers[currentModel];
    const float rate = (float) getSampleRate();
    drive.setTarget (dbToGain (m.gainDb * getParam (Drive) * 0.02f + 3.0f));
    mix.setTarget (getParam (Mix) * 0.01f);
    level.setTarget (dbToGain (getParam (LevelDb)));
    const float squashAmount = getParam (Squash) * 0.01f;
    const float noiseParam = getParam (Noise) * 0.01f;
    const float noiseGain = noiseParam * noiseParam * 0.05f;
    const float roomAmount = getParam (Room) * 0.01f;

    std::copy_n (left, numSamples, dryLeft.begin());
    std::copy_n (right, numSamples, dryRight.begin());
    dryDelay.process (dryLeft.data(), dryRight.data(), numSamples);

    float* data[] { left, right };
    for (int i = 0; i < numSamples; ++i)
    {
        // The compressor sits in front of the break-up, like a sagging supply or a radio's AGC.
        const float env = squash.process (std::max (std::abs (left[i]), std::abs (right[i])));
        const float over = std::max (0.0f, 20.0f * std::log10 (std::max (env, 1.0e-5f)) + 30.0f);
        const float g = std::pow (10.0f, 0.05f * (-0.75f * over * squashAmount + 9.0f * squashAmount));
        for (size_t ch = 0; ch < 2; ++ch)
            data[ch][i] = channels[ch].pre[1].process (channels[ch].pre[0].process (data[ch][i])) * g;
    }

    juce::dsp::AudioBlock<float> block (data, 2, (size_t) numSamples);
    auto up = oversampling->processSamplesUp (block);
    float* upL = up.getChannelPointer (0);
    float* upR = up.getChannelPointer (1);
    for (size_t n = 0; n < up.getNumSamples(); ++n)
    {
        const float g = drive.next() * 1.5f;
        for (float* s : { upL + n, upR + n })
        {
            const float x = *s * g + m.bias;
            const float centre = m.hard ? std::clamp (m.bias, -0.8f, 0.8f) : std::tanh (m.bias);
            *s = (m.hard ? std::clamp (x, -0.8f, 0.8f) : std::tanh (x)) - centre;
        }
    }
    oversampling->processSamplesDown (block);

    const float undo = dbToGain (m.trimDb - 2.5f) / std::pow (std::max (1.0f, drive.getCurrent()), 0.4f);
    const float taps[2][4] { { 0.0041f, 0.0073f, 0.0127f, 0.0211f }, { 0.0047f, 0.0083f, 0.0113f, 0.0233f } };
    for (int i = 0; i < numSamples; ++i)
    {
        humPhase += 50.0 / rate;
        humPhase -= std::floor (humPhase);
        const float hum = std::sin (2.0f * kPi * (float) humPhase) + 0.6f * std::sin (6.0f * kPi * (float) humPhase) + 0.4f * std::sin (10.0f * kPi * (float) humPhase);
        // Radios and walkies hush their own noise a little while nobody talks.
        const float open = 0.35f + 0.65f * std::min (1.0f, gate.process (std::abs (data[0][i])) * 12.0f);
        const float w = mix.next(), out = level.next();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& c = channels[ch];
            float y = c.dc.highPass (data[ch][i]) * undo;
            y += noiseGain * open * (m.hiss * random.next() + 0.5f * m.hum * hum);
            for (auto& f : c.post)
                y = f.process (y);
            room[ch].push (y);
            if (roomAmount > 0.0f)
                for (int t = 0; t < 4; ++t)
                    y += roomAmount * (0.45f - 0.08f * (float) t) * (t % 2 == 0 ? 1.0f : -1.0f) * room[ch].readInteger ((int) (taps[ch][t] * rate));
            const float dry = ch == 0 ? dryLeft[(size_t) i] : dryRight[(size_t) i];
            data[ch][i] = dry + (y * out - dry) * w;
        }
    }
}
} // namespace kumvox
