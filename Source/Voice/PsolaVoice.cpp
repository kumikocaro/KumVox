#include "PsolaVoice.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace kumvox
{
namespace
{
    constexpr int kTaps = 16, kPhases = 256;
    float sincTable[kPhases + 1][kTaps];

    float readSinc (const float* ring, double position) noexcept
    {
        const double floored = std::floor (position);
        const auto whole = (std::int64_t) floored;
        const float phase = (float) (position - floored) * (float) kPhases;
        const int index = (int) phase;
        const float t = phase - (float) index;
        const float* a = sincTable[index];
        const float* b = sincTable[index + 1];
        float sum = 0.0f;
        for (int k = 0; k < kTaps; ++k)
            sum += ring[(size_t) ((whole + k - (kTaps / 2 - 1)) & VoiceAnalyzer::kRingMask)] * (a[k] + t * (b[k] - a[k]));
        return sum;
    }
} // namespace

void PsolaVoice::buildTables()
{
    static std::once_flag once;
    std::call_once (once, []
    {
        for (int p = 0; p <= kPhases; ++p)
        {
            double sum = 0.0;
            for (int k = 0; k < kTaps; ++k)
            {
                const double x = (double) (k - (kTaps / 2 - 1)) - (double) p / kPhases;
                const double w = 0.5 + 0.5 * std::cos (3.14159265358979 * x / (kTaps / 2));
                const double s = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.14159265358979 * x) / (3.14159265358979 * x);
                sincTable[p][k] = std::abs (x) < kTaps / 2 ? (float) (s * w) : 0.0f;
                sum += sincTable[p][k];
            }
            for (auto& c : sincTable[p])
                c = (float) (c / sum);
        }
    });
}

void PsolaVoice::reset() noexcept
{
    for (auto& g : grains) g.active = false;
    lastVirtual = -1;
    nextLeft = 240.0f;
}

void PsolaVoice::launch (const VoiceAnalyzer& analyzer, const Settings& settings) noexcept
{
    // Every grain sample u is rendered once the input has reached u + latency, so what it reads,
    // source + (u - centre) * rate, must stay behind that.
    const double newest = nextCentre + (double) latency - kTaps;
    const auto probe = analyzer.findMark (nextCentre, newest);

    const float period = probe.period;
    const bool voiced = probe.voiced && period > 1.0f;
    float hop = period, right = period, rate = 1.0f, gain = 1.0f;
    if (voiced)
    {
        const float rateHz = (float) analyzer.getSampleRate();
        const float outputPeriod = settings.outputHz > 1.0f ? std::clamp (rateHz / settings.outputHz, period * 0.2f, period * 5.0f) : period;
        const float ratio = period / outputPeriod;
        rate = std::clamp (std::exp2 (settings.formantSemitones / 12.0f) * std::pow (ratio, settings.formantFollow), 0.25f, 4.0f);
        hop = outputPeriod;
        right = period / rate;
        if (std::abs (ratio - 1.0f) < 1.0e-4f && std::abs (rate - 1.0f) < 1.0e-4f)
            right = hop;
        gain = std::sqrt (hop * rate / period);
    }

    const float left = nextLeft;
    const double limit = newest - std::max (0.0, (double) right * ((double) rate - 1.0)) - std::max (0.0, (double) left * (1.0 - (double) rate));
    const auto source = analyzer.findMark (nextCentre, limit).position;

    for (auto& g : grains)
        if (! g.active)
        {
            g = { nextCentre, left, right, rate, gain, source, true };
            break;
        }
    nextCentre += hop;
    nextLeft = right;
}

void PsolaVoice::render (const VoiceAnalyzer& analyzer, const Settings& settings, float gainStart, float gainEnd,
                         std::int64_t virtualStart, float* out, int numSamples) noexcept
{
    if (virtualStart != lastVirtual || lastVirtual < 0)
    {
        for (auto& g : grains) g.active = false;
        nextCentre = (double) virtualStart + nextLeft;
    }
    lastVirtual = virtualStart + numSamples;

    while (nextCentre - nextLeft < (double) (virtualStart + numSamples))
        launch (analyzer, settings);

    const float gainStep = (gainEnd - gainStart) / (float) numSamples;
    const float* ring = analyzer.ringData();
    for (auto& g : grains)
    {
        if (! g.active)
            continue;
        const int first = (int) std::max (0.0, std::ceil (g.centre - g.left - (double) virtualStart));
        const int last = (int) std::min ((double) numSamples - 1.0, std::floor (g.centre + g.right - (double) virtualStart));
        for (int i = first; i <= last; ++i)
        {
            const double u = (double) (virtualStart + i) - g.centre;
            const float side = u < 0.0 ? g.left : g.right;
            const float window = 0.5f + 0.5f * std::cos (kPi * (float) u / std::max (1.0f, side));
            out[i] += readSinc (ring, (double) g.source + u * (double) g.rate) * window * g.gain * (gainStart + gainStep * (float) i);
        }
        if (g.centre + g.right < (double) (virtualStart + numSamples))
            g.active = false;
    }
}
} // namespace kumvox
