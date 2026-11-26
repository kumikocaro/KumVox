#include "VoiceBlocks.h"

#include "../../Core/DspMath.h"
#include "../../Core/Tempo.h"
#include "../../Voice/Scales.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace kumvox
{
namespace
{
    constexpr const char* kIntervals = "-8va|-6ta|-5ta|-4ta|-3ra|Unisono|+3ra|+4ta|+5ta|+6ta|+8va";
    constexpr int kScaleSteps[]     = { 0, -5, -4, -3, -2, 0, 2, 3, 4, 5, 0 };   // the octaves are exact
    constexpr int kChromaticSteps[] = { -12, -9, -7, -5, -4, 0, 4, 5, 7, 9, 12 };

    constexpr ParamInfo kHarmonyParams[] = {
        { "mode",     "Modo",      0.0f,   2.0f,   0.0f, "Escala|Cromatico|MIDI", true },
        { "int1",     "Voz 1",     0.0f,  10.0f,   6.0f, kIntervals, true },
        { "int2",     "Voz 2",     0.0f,  10.0f,   8.0f, kIntervals, true },
        { "int3",     "Voz 3",     0.0f,  10.0f,   0.0f, kIntervals, true },
        { "int4",     "Voz 4",     0.0f,  10.0f,  10.0f, kIntervals, true },
        { "lev1",     "Nivel 1", -60.0f,   6.0f,  -8.0f, "dB", false },
        { "lev2",     "Nivel 2", -60.0f,   6.0f, -10.0f, "dB", false },
        { "lev3",     "Nivel 3", -60.0f,   6.0f, -60.0f, "dB", false },
        { "lev4",     "Nivel 4", -60.0f,   6.0f, -60.0f, "dB", false },
        { "pan1",     "Pan 1",    -1.0f,   1.0f,  -0.6f, "",   false },
        { "pan2",     "Pan 2",    -1.0f,   1.0f,   0.6f, "",   false },
        { "pan3",     "Pan 3",    -1.0f,   1.0f,  -0.2f, "",   false },
        { "pan4",     "Pan 4",    -1.0f,   1.0f,   0.2f, "",   false },
        { "robot",    "Robot",     0.0f, 100.0f,  60.0f, "%",  false },
        { "humanize", "Humano",    0.0f, 100.0f,  30.0f, "%",  false },
        { "formant",  "Formante", -12.0f, 12.0f,   0.0f, "st", false },
        { "glide",    "Glide",     0.0f, 300.0f,  20.0f, "ms", false },
        { "dry",      "Voz",     -60.0f,   6.0f,   0.0f, "dB", false },
    };
    static_assert (std::size (kHarmonyParams) == HarmonyBlock::NumParams);

    constexpr ParamInfo kDoublerParams[] = {
        { "voices", "Copias",    1.0f,   4.0f,   2.0f, "",   true },
        { "time",   "Tiempo",    5.0f,  60.0f,  18.0f, "ms", false },
        { "cents",  "Desafine",  0.0f,  40.0f,   9.0f, "ct", false },
        { "drift",  "Deriva",    0.0f, 100.0f,  40.0f, "%",  false },
        { "width",  "Ancho",     0.0f, 100.0f, 100.0f, "%",  false },
        { "level",  "Nivel",   -40.0f,   6.0f,  -6.0f, "dB", false },
    };
    static_assert (std::size (kDoublerParams) == DoublerBlock::NumParams);

    constexpr ParamInfo kVocoderParams[] = {
        { "carrier",   "Portadora", 0.0f,   3.0f,   0.0f, "Sierra|Cuadrada|Pulso|Ruido", true },
        { "source",    "Notas",     0.0f,   3.0f,   0.0f, "Melodia|Acorde|Nota fija|MIDI", true },
        { "note",      "Nota",     24.0f,  72.0f,  45.0f, "",   true },
        { "octave",    "Octava",   -2.0f,   2.0f,   0.0f, "",   true },
        { "bands",     "Bandas",    8.0f,  32.0f,  24.0f, "",   true },
        { "formant",   "Formante", -12.0f, 12.0f,   0.0f, "st", false },
        { "response",  "Respuesta", 2.0f, 200.0f,  12.0f, "ms", false },
        { "detune",    "Desafine",  0.0f,  40.0f,  10.0f, "ct", false },
        { "sibilance", "Eses",      0.0f, 100.0f,  60.0f, "%",  false },
        { "mix",       "Mezcla",    0.0f, 100.0f, 100.0f, "%",  false },
        { "level",     "Nivel",   -24.0f,  18.0f,   0.0f, "dB", false },
    };
    static_assert (std::size (kVocoderParams) == VocoderBlock::NumParams);

    constexpr ParamInfo kDeEsserParams[] = {
        { "frequency", "Frecuencia", 2500.0f, 11000.0f, 5500.0f, "Hz", false },
        { "threshold", "Umbral",      -60.0f,     0.0f,  -32.0f, "dB", false },
        { "range",     "Rango",         0.0f,    24.0f,   10.0f, "dB", false },
        { "mode",      "Modo",          0.0f,     1.0f,    0.0f, "Banda|Completo", true },
        { "listen",    "Escucha",       0.0f,     1.0f,    0.0f, "Off|On", true },
    };
    static_assert (std::size (kDeEsserParams) == DeEsserBlock::NumParams);

    constexpr ParamInfo kExciterParams[] = {
        { "frequency", "Frecuencia", 2000.0f, 12000.0f, 5000.0f, "Hz", false },
        { "air",       "Aire",          0.0f,   100.0f,   30.0f, "%",  false },
        { "presence",  "Presencia",   -12.0f,    12.0f,    0.0f, "dB", false },
        { "body",      "Cuerpo",        0.0f,   100.0f,    0.0f, "%",  false },
        { "lowcut",    "Corte grave",  20.0f,   400.0f,   80.0f, "Hz", false },
    };
    static_assert (std::size (kExciterParams) == ExciterBlock::NumParams);

    constexpr ParamInfo kCassetteParams[] = {
        { "wow",      "Lloro",      0.0f, 100.0f,  30.0f, "%", false },
        { "flutter",  "Temblor",    0.0f, 100.0f,  25.0f, "%", false },
        { "sat",      "Saturacion", 0.0f, 100.0f,  35.0f, "%", false },
        { "age",      "Desgaste",   0.0f, 100.0f,  40.0f, "%", false },
        { "hiss",     "Soplido",    0.0f, 100.0f,  15.0f, "%", false },
        { "dropouts", "Cortes",     0.0f, 100.0f,   0.0f, "%", false },
        { "mix",      "Mezcla",     0.0f, 100.0f, 100.0f, "%", false },
    };
    static_assert (std::size (kCassetteParams) == CassetteBlock::NumParams);

    constexpr ParamInfo kGlitchParams[] = {
        { "mode",    "Modo",         0.0f,   6.0f,  0.0f, "Azar|Tartamudeo|Reversa|Freno|Congelar|Caida|Corte", true },
        { "prob",    "Probabilidad", 0.0f, 100.0f, 25.0f, "%", false },
        { "step",    "Paso",         0.0f,  15.0f,  6.0f, tempo::kDivisionChoices, true },
        { "repeats", "Repeticiones", 2.0f,  16.0f,  4.0f, "",  true },
        { "mix",     "Mezcla",       0.0f, 100.0f, 100.0f, "%", false },
    };
    static_assert (std::size (kGlitchParams) == GlitchBlock::NumParams);

    constexpr ParamInfo kAlienParams[] = {
        { "mode",      "Modo",        0.0f,    1.0f,   0.0f, "Anillo|Desplazar", true },
        { "frequency", "Frecuencia", -800.0f, 800.0f, 60.0f, "Hz", false },
        { "follow",    "Seguir voz",  0.0f,    1.0f,   0.0f, "No|Si", true },
        { "ratio",     "Relacion",    0.25f,   4.0f,   0.5f, "x",  false },
        { "feedback",  "Feedback",    0.0f,   90.0f,   0.0f, "%",  false },
        { "lfo",       "Barrido",     0.0f,  100.0f,   0.0f, "%",  false },
        { "mix",       "Mezcla",      0.0f,  100.0f,  50.0f, "%",  false },
    };
    static_assert (std::size (kAlienParams) == AlienBlock::NumParams);

    float followStep (float current, float target, float seconds, float timeConstant) noexcept
    {
        return timeConstant <= 1.0e-4f ? target : current + (target - current) * (1.0f - std::exp (-seconds / timeConstant));
    }

    float polyBlep (double phase, double increment) noexcept
    {
        if (phase < increment)
        {
            const double t = phase / increment;
            return (float) (t + t - t * t - 1.0);
        }
        if (phase > 1.0 - increment)
        {
            const double t = (phase - 1.0) / increment;
            return (float) (t * t + t + t + 1.0);
        }
        return 0.0f;
    }
} // namespace

//==============================================================================
HarmonyBlock::HarmonyBlock (StoreId id) : DSPBlock (id, BlockType::Harmony, kHarmonyParams, NumParams) {}

bool HarmonyBlock::isParamRelevant (int param) const noexcept
{
    const bool midi = (int) std::lround (getParam (ModeParam)) == (int) Mode::Midi;
    return ! (midi && param >= Interval1 && param <= Interval4);
}

std::vector<std::string> HarmonyBlock::getInfoChips() const
{
    static const char* names[] { "Escala", "Cromatico", "MIDI" };
    return { names[std::clamp ((int) std::lround (getParam (ModeParam)), 0, 2)], "4 voces" };
}

void HarmonyBlock::prepareBlock (double sampleRate, int)
{
    PsolaVoice::buildTables();
    dry.prepare (sampleRate, 0.02);
    resetBlock();
}

void HarmonyBlock::resetBlock() noexcept
{
    for (auto& s : singers)
    {
        s.voice.reset();
        s.gain = 0.0f;
        s.sounding = false;
    }
    dry.setCurrentAndTarget (dbToGain (getParam (DryDb)));
}

void HarmonyBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    dry.setTarget (dbToGain (getParam (DryDb)));
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = dry.next();
        left[i] *= g;
        right[i] *= g;
    }

    const auto* bus = getVoiceBus();
    if (bus == nullptr || ! bus->ready() || numSamples > (int) bus->ticks.size() * VoiceBus::kTick)
        return;

    const float rate = (float) getSampleRate();
    const auto mode = (Mode) std::clamp ((int) std::lround (getParam (ModeParam)), 0, 2);
    const float robot = getParam (Robot) * 0.01f, humanize = getParam (Humanize) * 0.01f;
    const float glide = getParam (Glide) * 0.001f / 2.5f;

    for (int v = 0; v < kVoices; ++v)
    {
        auto& singer = singers[(size_t) v];
        const float level = dbToGain (getParam (Level1 + v));
        const bool hasKey = mode != Mode::Midi || v < bus->numHeld;
        const float targetGain = hasKey ? level : 0.0f;
        if (targetGain <= 0.0f && singer.gain <= 1.0e-5f)
        {
            singer.gain = 0.0f;
            singer.sounding = false;
            continue;
        }

        float panLeft, panRight;
        balanceGains (getParam (Pan1 + v), panLeft, panRight);
        const int interval = std::clamp ((int) std::lround (getParam (Interval1 + v)), 0, 10);

        // Each singer comes in a little later than the one before; steps of 1 ms so it stays put.
        const int wantedDelay = (int) std::lround (humanize * (6.0f + 6.0f * (float) v)) * (int) (rate * 0.001f);
        if (wantedDelay != singer.delay || ! singer.sounding)
        {
            singer.delay = wantedDelay;
            singer.voice.reset();
            singer.voice.setLatency (bus->latency + singer.delay);
        }

        for (int offset = 0; offset < numSamples; offset += VoiceBus::kTick)
        {
            const int n = std::min (VoiceBus::kTick, numSamples - offset);
            const float seconds = (float) n / rate;
            const auto& tick = bus->tickAt (offset);

            float note;
            if (mode == Mode::Midi && v < bus->numHeld)
                note = (float) bus->held[(size_t) v];
            else if (mode == Mode::Chromatic)
                note = tick.note + (float) kChromaticSteps[interval];
            else
            {
                const int base = (int) std::lround (tick.note);
                if (interval == 0)       note = tick.note - 12.0f;
                else if (interval == 10) note = tick.note + 12.0f;
                else                     note = (float) stepInScale (base, kScaleSteps[interval], bus->mask);
            }

            if (--singer.driftCount <= 0)
            {
                singer.driftTarget = random.next();
                singer.driftCount = (int) ((0.15f + 0.25f * random.next01()) * rate / (float) VoiceBus::kTick);
            }
            singer.drift = followStep (singer.drift, singer.driftTarget, seconds, 0.12f);

            const float natural = (1.0f - robot) * (tick.output - tick.note);
            singer.pitch = singer.sounding ? followStep (singer.pitch, note, seconds, glide) : note;

            const float gain = followStep (singer.gain, tick.voiced ? targetGain : targetGain * 0.55f, seconds, 0.012f);
            PsolaVoice::Settings settings;
            settings.outputHz = midiToHz (singer.pitch + natural + humanize * 0.18f * singer.drift, bus->a4);
            settings.formantSemitones = getParam (Formant) + humanize * 0.6f * ((float) v - 1.5f);
            std::fill_n (scratch.begin(), n, 0.0f);
            singer.voice.render (*bus->analyzer, settings, singer.gain, gain,
                                 bus->virtualStart + offset - singer.delay, scratch.data(), n);
            singer.gain = gain;
            singer.sounding = true;
            for (int i = 0; i < n; ++i)
            {
                left[offset + i]  += scratch[(size_t) i] * panLeft;
                right[offset + i] += scratch[(size_t) i] * panRight;
            }
        }
    }
}

//==============================================================================
DoublerBlock::DoublerBlock (StoreId id) : DSPBlock (id, BlockType::Doubler, kDoublerParams, NumParams) {}

void DoublerBlock::prepareBlock (double sampleRate, int)
{
    line.prepare ((int) (sampleRate * 0.25));
    level.prepare (sampleRate, 0.02);
    resetBlock();
}

void DoublerBlock::resetBlock() noexcept
{
    line.reset();
    for (size_t i = 0; i < copies.size(); ++i)
        copies[i] = { 0.25 * (double) i, 0.0f, 0.0f, 0.0f, 0 };
    level.setCurrentAndTarget (dbToGain (getParam (LevelDb)));
}

void DoublerBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    const float rate = (float) getSampleRate();
    const int voices = std::clamp ((int) std::lround (getParam (Voices)), 1, 4);
    const float time = getParam (TimeMs) * 0.001f * rate;
    const float cents = getParam (Cents), drift = getParam (Drift) * 0.01f, width = getParam (Width) * 0.01f;
    const float window = 0.045f * rate;
    const float wanderCoef = 1.0f - std::exp (-1.0f / (0.35f * rate)), gainCoef = 1.0f - std::exp (-1.0f / (0.02f * rate));
    const float norm = 1.0f / std::sqrt ((float) voices);
    level.setTarget (dbToGain (getParam (LevelDb)));

    struct Setup { float slope, base, left, right, target; };
    std::array<Setup, 4> setups;
    for (int v = 0; v < 4; ++v)
    {
        const float sign = v % 2 == 0 ? -1.0f : 1.0f;
        const float amount = v < 2 ? 1.0f : 0.55f;
        float l, r;
        balanceGains (sign * width * (v < 2 ? 1.0f : 0.6f), l, r);
        // A head moving at `slope` samples per sample sings 1 - slope times the pitch.
        setups[(size_t) v] = { 1.0f - std::exp2 (sign * cents * amount / 1200.0f), time * (1.0f + 0.37f * (float) v), l, r, v < voices ? norm : 0.0f };
    }

    for (int i = 0; i < numSamples; ++i)
    {
        line.push (0.5f * (left[i] + right[i]));
        const float g = level.next();
        float sumLeft = 0.0f, sumRight = 0.0f;
        for (size_t v = 0; v < 4; ++v)
        {
            auto& c = copies[v];
            const auto& s = setups[v];
            c.gain += (s.target - c.gain) * gainCoef;
            if (c.gain < 1.0e-5f)
                continue;
            if (--c.count <= 0)
            {
                c.wanderTarget = random.next();
                c.count = (int) (rate * (0.3f + 0.6f * random.next01()));
            }
            c.wander += (c.wanderTarget - c.wander) * wanderCoef;

            c.head += (double) s.slope / (double) window;
            c.head -= std::floor (c.head);
            const float other = (float) (c.head < 0.5 ? c.head + 0.5 : c.head - 0.5);
            const float fadeA = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) c.head);
            const float base = s.base + drift * c.wander * 0.004f * rate + 0.005f * rate;
            const float y = line.read (base + (float) c.head * window) * fadeA
                          + line.read (base + other * window) * (1.0f - fadeA);
            sumLeft  += y * s.left * c.gain;
            sumRight += y * s.right * c.gain;
        }
        left[i]  += g * sumLeft;
        right[i] += g * sumRight;
    }
}

//==============================================================================
VocoderBlock::VocoderBlock (StoreId id) : DSPBlock (id, BlockType::Vocoder, kVocoderParams, NumParams) {}

bool VocoderBlock::isParamRelevant (int param) const noexcept
{
    return param != Note || (int) std::lround (getParam (SourceParam)) == (int) Source::Fixed;
}

void VocoderBlock::prepareBlock (double sampleRate, int)
{
    mix.prepare (sampleRate, 0.02);
    level.prepare (sampleRate, 0.02);
    sibilanceFilter.setHighPass (sampleRate, 4500.0f);
    numBands = 0;
    updateBands();
    resetBlock();
}

void VocoderBlock::resetBlock() noexcept
{
    for (auto& b : bands)
    {
        for (auto& f : b.analysis) f.reset();
        for (auto& ch : b.synthesis)
            for (auto& f : ch) f.reset();
        b.envelope = 0.0f;
    }
    for (auto& o : oscillators) o.gain = 0.0f;
    sibilanceFilter.reset();
    noiseAmount = 0.0f;
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
    level.setCurrentAndTarget (dbToGain (getParam (LevelDb)));
}

void VocoderBlock::updateBands() noexcept
{
    const int wanted = std::clamp ((int) std::lround (getParam (Bands)), 8, kMaxBands);
    const float formant = getParam (Formant);
    if (wanted == numBands && std::abs (formant - bandFormant) < 1.0e-3f)
        return;
    const double rate = getSampleRate();
    constexpr float lowest = 90.0f, highest = 9500.0f;
    const float step = std::pow (highest / lowest, 1.0f / (float) (wanted - 1));
    const float q = 1.0f / (step - 1.0f) * 1.05f;
    const float shift = std::exp2 (formant / 12.0f);
    for (int b = 0; b < wanted; ++b)
    {
        auto& band = bands[(size_t) b];
        const float hz = lowest * std::pow (step, (float) b);
        for (auto& f : band.analysis) f.setBandPass (rate, hz, q);
        for (auto& ch : band.synthesis)
            for (auto& f : ch) f.setBandPass (rate, std::min (hz * shift, 0.45f * (float) rate), q);
        if (b >= numBands)
            band.envelope = 0.0f;
    }
    numBands = wanted;
    bandFormant = formant;
    makeup = 26.0f * std::sqrt (q / 4.5f);
}

float VocoderBlock::carrierSample (double& phase, double increment, int shape) noexcept
{
    phase += increment;
    if (phase >= 1.0) phase -= 1.0;
    const auto p = (float) phase;
    switch (shape)
    {
        case 1:
        case 2:
        {
            const double width = shape == 1 ? 0.5 : 0.18;
            double shifted = phase + (1.0 - width);
            if (shifted >= 1.0) shifted -= 1.0;
            float y = p < (float) width ? 1.0f : -1.0f;
            y += polyBlep (phase, increment) - polyBlep (shifted, increment);
            return 0.6f * y;
        }
        case 3:  return 0.0f;
        default: return 2.0f * p - 1.0f - polyBlep (phase, increment);
    }
}

void VocoderBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    updateBands();
    const double rate = getSampleRate();
    const auto* bus = getVoiceBus();
    const bool hasBus = bus != nullptr && bus->ready() && numSamples <= (int) bus->ticks.size() * VoiceBus::kTick;
    const int shape = std::clamp ((int) std::lround (getParam (Carrier)), 0, 3);
    auto source = (Source) std::clamp ((int) std::lround (getParam (SourceParam)), 0, 3);
    if (! hasBus)
        source = Source::Fixed;
    const float octave = 12.0f * std::round (getParam (Octave));
    const float detune = getParam (Detune) / 100.0f;
    const float sibilance = getParam (Sibilance) * 0.01f;
    const float responseMs = getParam (ResponseMs);
    const float attack = EnvelopeFollower::coefficient (rate, std::min (4.0f, responseMs * 0.5f));
    const float release = EnvelopeFollower::coefficient (rate, responseMs);
    const float gainCoef = 1.0f - std::exp (-1.0f / (0.008f * (float) rate));
    const float noiseCoef = 1.0f - std::exp (-1.0f / (0.004f * (float) rate));
    mix.setTarget (getParam (Mix) * 0.01f);
    level.setTarget (dbToGain (getParam (LevelDb)));

    for (int offset = 0; offset < numSamples; offset += VoiceBus::kTick)
    {
        const int n = std::min (VoiceBus::kTick, numSamples - offset);
        VoiceTick tick;
        tick.voiced = true;
        if (hasBus)
            tick = bus->tickAt (offset);
        if (hasBus && tick.voiced)
            holdPitch = tick.output;

        std::array<float, kNotes> notes {};
        int numNotes = 1;
        switch (source)
        {
            case Source::Melody: notes[0] = holdPitch; break;
            case Source::Chord:
            {
                const int root = nearestNote (holdPitch, bus->mask);
                notes = { (float) root, (float) stepInScale (root, 2, bus->mask), (float) stepInScale (root, 4, bus->mask), (float) root - 12.0f };
                numNotes = 4;
                break;
            }
            case Source::Fixed: notes[0] = getParam (Note); break;
            case Source::Midi:
                numNotes = std::min (bus->numHeld, kNotes);
                for (int k = 0; k < numNotes; ++k) notes[(size_t) k] = (float) bus->held[(size_t) k];
                break;
        }

        std::array<std::array<double, 2>, kNotes> increments {};
        for (int k = 0; k < kNotes; ++k)
        {
            auto& o = oscillators[(size_t) k];
            if (k < numNotes)
                o.pitch = o.gain < 1.0e-4f ? notes[(size_t) k] + octave
                                           : followStep (o.pitch, notes[(size_t) k] + octave, (float) n / (float) rate, source == Source::Melody ? 0.0f : 0.01f);
            for (int side = 0; side < 2; ++side)
                increments[(size_t) k][(size_t) side] = std::min (0.45, (double) midiToHz (o.pitch + (side == 0 ? -detune : detune)) / rate);
        }
        const float noteGain = numNotes > 0 ? 1.0f / std::sqrt ((float) numNotes) : 0.0f;
        const float noiseTarget = shape == 3 ? 1.0f : (tick.voiced ? 0.04f * sibilance : sibilance);

        for (int i = offset; i < offset + n; ++i)
        {
            const float modulator = 0.5f * (left[i] + right[i]);
            noiseAmount += (noiseTarget - noiseAmount) * noiseCoef;

            float tonal[2] {};
            if (shape != 3)
                for (int k = 0; k < kNotes; ++k)
                {
                    auto& o = oscillators[(size_t) k];
                    o.gain += ((k < numNotes ? noteGain : 0.0f) - o.gain) * gainCoef;
                    if (o.gain < 1.0e-4f)
                        continue;
                    tonal[0] += o.gain * carrierSample (o.phase[0], increments[(size_t) k][0], shape);
                    tonal[1] += o.gain * carrierSample (o.phase[1], increments[(size_t) k][1], shape);
                }
            const float white = random.next() * noiseAmount;
            const float carrier[2] { tonal[0] * (1.0f - 0.8f * noiseAmount) + white, tonal[1] * (1.0f - 0.8f * noiseAmount) + white };

            float out[2] {};
            for (int b = 0; b < numBands; ++b)
            {
                auto& band = bands[(size_t) b];
                const float a = std::abs (band.analysis[1].process (band.analysis[0].process (modulator)));
                band.envelope = a + (a > band.envelope ? attack : release) * (band.envelope - a);
                for (int ch = 0; ch < 2; ++ch)
                    out[ch] += band.synthesis[(size_t) ch][1].process (band.synthesis[(size_t) ch][0].process (carrier[ch])) * band.envelope;
            }

            const float hiss = sibilanceFilter.process (modulator) * sibilance * 0.25f;
            const float m = mix.next(), g = level.next();
            left[i]  += (g * (softClip (out[0] * makeup) + hiss) - left[i]) * m;
            right[i] += (g * (softClip (out[1] * makeup) + hiss) - right[i]) * m;
        }
    }
}

//==============================================================================
DeEsserBlock::DeEsserBlock (StoreId id) : DSPBlock (id, BlockType::DeEsser, kDeEsserParams, NumParams) {}

void DeEsserBlock::prepareBlock (double sampleRate, int)
{
    detector.setTimes (sampleRate, 0.3f, 25.0f);
    attack  = EnvelopeFollower::coefficient (sampleRate, 0.8f);
    release = EnvelopeFollower::coefficient (sampleRate, 40.0f);
    lastFrequency = 0.0f;
    resetBlock();
}

void DeEsserBlock::resetBlock() noexcept
{
    for (auto& ch : highPass)
        for (auto& f : ch) f.reset();
    detector.reset();
    reductionDb = 0.0f;
}

void DeEsserBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    const float frequency = getParam (Frequency);
    if (std::abs (frequency - lastFrequency) > 0.5f)
    {
        lastFrequency = frequency;
        for (auto& ch : highPass)
            for (auto& f : ch) f.setHighPass (getSampleRate(), frequency);
    }
    const float threshold = getParam (ThresholdDb), range = getParam (RangeDb);
    const bool split = getParam (ModeParam) < 0.5f, listen = getParam (Listen) > 0.5f;
    float* channels[] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        float high[2], tone[2];
        for (size_t ch = 0; ch < 2; ++ch)
        {
            high[ch] = highPass[ch][0].process (channels[ch][i]);
            tone[ch] = highPass[ch][1].process (high[ch]);
        }
        const float env = detector.process (std::max (std::abs (tone[0]), std::abs (tone[1])));
        const float over = 20.0f * std::log10 (std::max (env, 1.0e-6f)) - threshold;
        const float target = std::clamp (over * 0.8f, 0.0f, range);
        reductionDb = target + (target > reductionDb ? attack : release) * (reductionDb - target);
        const float g = std::pow (10.0f, -0.05f * reductionDb);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            float& s = channels[ch][i];
            if (listen)     s = tone[ch];
            else if (split) s -= high[ch] * (1.0f - g);
            else            s *= g;
        }
    }
}

//==============================================================================
ExciterBlock::ExciterBlock (StoreId id) : DSPBlock (id, BlockType::Exciter, kExciterParams, NumParams) {}

void ExciterBlock::prepareBlock (double sampleRate, int)
{
    air.prepare (sampleRate, 0.03);
    body.prepare (sampleRate, 0.03);
    for (auto& c : channels) c.low.setCutoff (sampleRate, 280.0f);
    lastFrequency = lastCut = 0.0f;
    lastPresence = -100.0f;
    resetBlock();
}

void ExciterBlock::resetBlock() noexcept
{
    for (auto& c : channels)
    {
        for (auto& f : c.cut) f.reset();
        c.high.reset(); c.highAfter.reset(); c.presence.reset(); c.low.reset();
    }
    air.setCurrentAndTarget (getParam (Air) * 0.01f);
    body.setCurrentAndTarget (getParam (Body) * 0.01f);
}

void ExciterBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    const double rate = getSampleRate();
    if (std::abs (getParam (Frequency) - lastFrequency) > 0.5f)
    {
        lastFrequency = getParam (Frequency);
        for (auto& c : channels) { c.high.setHighPass (rate, lastFrequency); c.highAfter.setHighPass (rate, lastFrequency * 1.2f); }
    }
    if (std::abs (getParam (Presence) - lastPresence) > 0.01f)
    {
        lastPresence = getParam (Presence);
        for (auto& c : channels) c.presence.setPeak (rate, 3600.0f, 0.8f, lastPresence);
    }
    if (std::abs (getParam (LowCut) - lastCut) > 0.1f)
    {
        lastCut = getParam (LowCut);
        for (auto& c : channels) { c.cut[0].setHighPass (rate, lastCut, 0.541f); c.cut[1].setHighPass (rate, lastCut, 1.307f); }
    }
    air.setTarget (getParam (Air) * 0.01f);
    body.setTarget (getParam (Body) * 0.01f);
    float* data[] { left, right };
    for (int i = 0; i < numSamples; ++i)
    {
        const float a = air.next(), b = body.next();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& c = channels[ch];
            float x = c.cut[1].process (c.cut[0].process (data[ch][i]));
            const float low = c.low.lowPass (x);
            const float warm = softClip (low * 4.0f + 0.15f) * 0.25f - 0.0375f * 0.98f;
            const float h = c.high.process (x);
            const float excited = c.highAfter.process (softClip (h * 6.0f + 0.6f * std::abs (h) * 6.0f));
            x = c.presence.process (x);
            data[ch][i] = x + a * 0.35f * excited + b * (0.9f * warm + 0.15f * low);
        }
    }
}

//==============================================================================
CassetteBlock::CassetteBlock (StoreId id) : DSPBlock (id, BlockType::Cassette, kCassetteParams, NumParams) {}

void CassetteBlock::prepareBlock (double sampleRate, int)
{
    for (auto& l : lines) l.prepare ((int) (sampleRate * 0.1));
    wow.prepare (sampleRate);
    flutter.prepare (sampleRate);
    wow.setFrequency (0.7f);
    flutter.setFrequency (6.3f);
    mix.prepare (sampleRate, 0.02);
    saturation.prepare (sampleRate, 0.02);
    for (auto& f : headBump) f.setPeak (sampleRate, 110.0f, 0.8f, 2.5f);
    for (auto& f : hissLow) f.setHighShelf (sampleRate, 3000.0f, 6.0f);
    lastAge = -1.0f;
    resetBlock();
}

void CassetteBlock::resetBlock() noexcept
{
    for (auto& l : lines) l.reset();
    for (auto* set : { &topLow, &headBump, &hissLow })
        for (auto& f : *set) f.reset();
    wander = 0.0f;
    dropGain = dropTarget = 1.0f;
    dropCount = 0;
    ageSmooth = getParam (Age);
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
    saturation.setCurrentAndTarget (getParam (Saturation) * 0.01f);
}

void CassetteBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    const float rate = (float) getSampleRate();
    ageSmooth += (getParam (Age) - ageSmooth) * (1.0f - std::exp (-(float) numSamples / (0.04f * rate)));
    if (std::abs (ageSmooth - lastAge) > 0.05f)
    {
        lastAge = ageSmooth;
        for (auto& f : topLow) f.setLowPass (rate, 15500.0f * std::pow (0.14f, ageSmooth * 0.01f), 0.75f);
    }
    const float wowDepth = getParam (Wow) * 0.01f * 0.0028f * rate;
    const float flutterDepth = getParam (Flutter) * 0.01f * 0.00022f * rate;
    const float hissLevel = getParam (Hiss) * 0.01f;
    const float hissGain = hissLevel * hissLevel * 0.012f;
    const float dropouts = getParam (Dropouts) * 0.01f;
    const float wanderCoef = 1.0f - std::exp (-1.0f / (0.25f * rate)), dropCoef = 1.0f - std::exp (-1.0f / (0.006f * rate));
    const float base = 0.006f * rate + 4.0f;
    mix.setTarget (getParam (Mix) * 0.01f);
    saturation.setTarget (getParam (Saturation) * 0.01f);
    float* data[] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        if (--dropCount <= 0)
        {
            const bool dropping = random.next01() < dropouts * 0.45f;
            dropTarget = dropping ? 0.75f * random.next01() : 1.0f;
            dropCount = (int) (rate * (dropping ? 0.02f + 0.09f * random.next01() : 0.06f + 0.2f * random.next01()));
        }
        dropGain += (dropTarget - dropGain) * dropCoef;
        wander += (random.next() * 9.0f - wander) * wanderCoef * 0.05f;

        const auto w = (float) wow.advance(), f = (float) flutter.advance();
        const float modulation = wowDepth * (1.0f + 0.8f * std::sin (2.0f * kPi * w) + 0.6f * wander)
                               + flutterDepth * (1.0f + std::sin (2.0f * kPi * f) + 0.4f * std::sin (2.0f * kPi * 2.7f * f));
        const float m = mix.next(), s = saturation.next();
        const float drive = 1.0f + 7.0f * s * s, undo = 1.0f / (1.0f + 4.2f * s * s);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            lines[ch].push (data[ch][i]);
            float y = lines[ch].read (std::max (2.0f, base + modulation));
            y = headBump[ch].process (y);
            y = softClip (y * drive + 0.08f * s) * undo - 0.08f * s * undo;
            y = topLow[ch].process (y) * dropGain;
            y += hissLow[ch].process (random.next()) * hissGain;
            data[ch][i] += (y - data[ch][i]) * m;
        }
    }
}

//==============================================================================
GlitchBlock::GlitchBlock (StoreId id) : DSPBlock (id, BlockType::Glitch, kGlitchParams, NumParams) {}

void GlitchBlock::prepareBlock (double sampleRate, int)
{
    int size = 1;
    while (size < (int) (sampleRate * 10.0)) size <<= 1;
    for (auto& r : ring) r.assign ((size_t) size, 0.0f);
    mix.prepare (sampleRate, 0.02);
    resetBlock();
}

void GlitchBlock::resetBlock() noexcept
{
    for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
    written = stepStart = 0;
    active = false;
    effect = 0.0f;
    lastOut = {};
    jump = {};
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
}

float GlitchBlock::read (int channel, double position) const noexcept
{
    const auto& r = ring[(size_t) channel];
    const auto mask = (std::int64_t) r.size() - 1;
    const double floored = std::floor (position);
    const auto whole = (std::int64_t) floored;
    const float t = (float) (position - floored);
    const float a = r[(size_t) (whole & mask)], b = r[(size_t) ((whole + 1) & mask)];
    return a + t * (b - a);
}

void GlitchBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    const float rate = (float) getSampleRate();
    const auto mask = (std::int64_t) ring[0].size() - 1;
    const int wantedLength = std::clamp ((int) (tempo::divisionMs (getParam (Step), getTempoBpm()) * 0.001 * rate), 256, (int) (ring[0].size() / 3));
    const int repeats = std::clamp ((int) std::lround (getParam (Repeats)), 2, 16);
    const float smoothing = std::exp (-1.0f / (0.0012f * rate));
    mix.setTarget (getParam (Mix) * 0.01f);
    float* data[] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        for (size_t ch = 0; ch < 2; ++ch)
            ring[ch][(size_t) (written & mask)] = data[ch][i];

        bool cut = false;
        std::int64_t into = written - stepStart;
        if (into >= stepLength)
        {
            stepStart = written;
            stepLength = wantedLength;
            into = 0;
            cut = active;
            active = random.next01() * 100.0f < getParam (Probability);
            const int mode = std::clamp ((int) std::lround (getParam (ModeParam)), 0, 6);
            kind = mode == 0 ? (Kind) std::min ((int) (random.next01() * (float) Kind::NumKinds), (int) Kind::NumKinds - 1) : (Kind) (mode - 1);
            cut = cut || active;
        }

        float out[2] { data[0][i], data[1][i] };
        if (active)
        {
            const int slice = std::max (64, stepLength / repeats);
            const auto within = into % slice;
            const int index = (int) (into / slice);
            cut = cut || (within == 0 && (kind == Kind::Stutter || kind == Kind::Fall || kind == Kind::Chop));
            double position = (double) written;
            float gain = 1.0f;
            switch (kind)
            {
                case Kind::Stutter: position = (double) (stepStart + within); break;
                case Kind::Reverse: position = (double) (stepStart - 1 - into); break;
                case Kind::TapeStop:
                {
                    const double t = (double) into / (double) stepLength;
                    position = (double) stepStart + (double) stepLength * (t - 0.5 * t * t);
                    gain = (float) (1.0 - t * t * t);
                    break;
                }
                case Kind::Freeze:
                {
                    // Two overlapped readings of the same 70 ms.
                    const int length = std::max (64, (int) (rate * 0.07f));
                    const double start = (double) (stepStart - length);
                    const auto a = into % length;
                    const auto b = (into + length / 2) % length;
                    const float wa = 0.5f - 0.5f * std::cos (2.0f * kPi * (float) a / (float) length);
                    for (int ch = 0; ch < 2; ++ch)
                        out[ch] = read (ch, start + (double) a) * wa + read (ch, start + (double) b) * (1.0f - wa);
                    gain = -1.0f;
                    break;
                }
                case Kind::Fall:
                {
                    const double speed = std::pow (0.82, (double) index);
                    position = (double) stepStart + (double) within * speed;
                    gain = std::pow (0.93f, (float) index);
                    break;
                }
                case Kind::Chop: gain = index % 2 == 0 ? 1.0f : 0.0f; break;
                case Kind::NumKinds: break;
            }
            if (gain >= 0.0f)
                for (int ch = 0; ch < 2; ++ch)
                    out[ch] = read (ch, std::min (position, (double) written)) * gain;
        }

        // Every cut leaves a step: it is taken out and let go in about a millisecond.
        const float m = mix.next();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            if (cut)
                jump[ch] = lastOut[ch] - out[ch];
            out[ch] += jump[ch];
            jump[ch] *= smoothing;
            lastOut[ch] = out[ch];
            data[ch][i] += (out[ch] - data[ch][i]) * m;
        }
        ++written;
    }
}

//==============================================================================
AlienBlock::AlienBlock (StoreId id) : DSPBlock (id, BlockType::Alien, kAlienParams, NumParams) {}

bool AlienBlock::isParamRelevant (int param) const noexcept
{
    const bool following = getParam (Follow) > 0.5f;
    return ! (param == Frequency && following) && ! (param == Ratio && ! following);
}

void AlienBlock::prepareBlock (double sampleRate, int)
{
    mix.prepare (sampleRate, 0.02);
    resetBlock();
}

void AlienBlock::resetBlock() noexcept
{
    hilbert = {};
    last = {};
    mix.setCurrentAndTarget (getParam (Mix) * 0.01f);
    frequency = getParam (Frequency);
}

void AlienBlock::processBlock (float* left, float* right, int numSamples) noexcept
{
    // Olli Niemitalo's pair of allpass chains, 90 degrees apart over the whole band.
    static constexpr double kA[] { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
    static constexpr double kB[] { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
    const auto chain = [] (std::array<std::array<double, 4>, 4>& state, const double* coefs, double x)
    {
        for (int k = 0; k < 4; ++k)
        {
            auto& s = state[(size_t) k];   // x1, x2, y1, y2
            const double a2 = coefs[k] * coefs[k];
            const double y = a2 * (x + s[3]) - s[1];
            s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y;
            x = y;
        }
        return x;
    };

    const double rate = getSampleRate();
    const bool shift = getParam (ModeParam) > 0.5f;
    const bool following = getParam (Follow) > 0.5f;
    const float feedback = getParam (Feedback) * 0.01f, sweep = getParam (Lfo) * 0.01f;
    const auto* bus = getVoiceBus();
    const bool hasBus = bus != nullptr && bus->ready() && numSamples <= (int) bus->ticks.size() * VoiceBus::kTick;
    const float glide = 1.0f - std::exp (-1.0f / (0.006f * (float) rate));
    mix.setTarget (getParam (Mix) * 0.01f);
    float target = getParam (Frequency);
    float* data[] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        if (following && hasBus && i % VoiceBus::kTick == 0)
            if (const auto& tick = bus->tickAt (i); tick.voiced)
                target = midiToHz (tick.output, bus->a4) * getParam (Ratio);
        if (following && (! hasBus || ! bus->tickAt (i).voiced))
            target = frequency;
        frequency += (target - frequency) * glide;
        lfoPhase += 0.6 / rate;
        lfoPhase -= std::floor (lfoPhase);
        const float hz = frequency * (1.0f + 0.5f * sweep * std::sin (2.0f * kPi * (float) lfoPhase));
        phase += (double) hz / rate;
        phase -= std::floor (phase);
        const double c = std::cos (2.0 * 3.14159265358979 * phase), s = std::sin (2.0 * 3.14159265358979 * phase);
        const float m = mix.next();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float x = softClip (data[ch][i] + feedback * last[ch]);
            float y;
            if (shift)
            {
                auto& h = hilbert[ch];
                const double real = h.delayed;
                h.delayed = chain (h.a, kA, (double) x);
                const double imaginary = chain (h.b, kB, (double) x);
                y = (float) (real * c - imaginary * s);
            }
            else
            {
                y = x * (float) s * 1.3f;
            }
            last[ch] = y;
            data[ch][i] += (y - data[ch][i]) * m;
        }
    }
}
} // namespace kumvox
