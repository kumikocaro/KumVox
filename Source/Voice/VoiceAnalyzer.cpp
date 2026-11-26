#include "VoiceAnalyzer.h"

#include <algorithm>
#include <cmath>

namespace kumvox
{
namespace
{
    constexpr float kVoicedOn = 0.82f, kVoicedOff = 0.60f, kSilenceDb = -58.0f;
    constexpr float kCycleSearch = 0.12f;   // how far from the predicted cycle the aligned mark may land
} // namespace

VoiceAnalyzer::RangeSpec VoiceAnalyzer::specFor (VoiceRange range) noexcept
{
    switch (range)
    {
        case VoiceRange::Bass:      return { 55.0f, 520.0f, 0.046f };
        case VoiceRange::Alto:      return { 130.0f, 1250.0f, 0.020f };
        case VoiceRange::Baritone:
        case VoiceRange::NumRanges: break;
    }
    return { 75.0f, 800.0f, 0.033f };
}

int VoiceAnalyzer::latencyFor (double sampleRate, VoiceRange range, bool studio) noexcept
{
    if (! studio)
        return (int) std::lround (sampleRate * 0.0055);
    const auto spec = specFor (range);
    return (int) std::lround (sampleRate * (0.5 * spec.windowSeconds + 1.0 / spec.minHz));
}

void VoiceAnalyzer::prepare (double sampleRate)
{
    rate = sampleRate;
    decimation = std::max (1, (int) std::lround (sampleRate / 16000.0));
    lowRate = sampleRate / decimation;
    for (auto& f : antiAlias)
        f.setLowPass (sampleRate, (float) (0.30 * lowRate));
    ring.assign ((size_t) kRingMask + 1, 0.0f);
    history.assign ((size_t) kMaxWindow, 0.0f);
    window.assign ((size_t) kMaxWindow, 0.0f);
    energy.assign ((size_t) kMaxWindow + 1, 0.0);
    hop = std::max (8, (int) std::lround (lowRate * 0.0025));
    unvoicedStep = (int) std::lround (sampleRate * 0.005);
    configure (VoiceRange::Baritone, false);
    reset();
}

void VoiceAnalyzer::configure (VoiceRange range, bool studio) noexcept
{
    const auto spec = specFor (range);
    maxLag = (int) std::ceil (lowRate / spec.minHz);
    minLag = std::max (2, (int) std::floor (lowRate / spec.maxHz));
    windowSize = std::min (kMaxWindow, std::max (maxLag * 2 + 4, (int) std::lround (lowRate * spec.windowSeconds)));
    markDelay = studio ? (int) std::lround (rate * 0.5 * spec.windowSeconds) : 0;
}

void VoiceAnalyzer::reset() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    std::fill (history.begin(), history.end(), 0.0f);
    for (auto& f : antiAlias) f.reset();
    historyPos = sinceHop = phase = 0;
    written = 0;
    voiced = false;
    frequency = clarity = pendingFrequency = 0.0f;
    pendingCount = missCount = 0;
    numMarks = 0;
    addMark (0, (float) unvoicedStep, false);
}

void VoiceAnalyzer::addMark (std::int64_t position, float period, bool isVoicedMark) noexcept
{
    marks[(size_t) (numMarks & kMarkMask)] = { position, period, isVoicedMark };
    ++numMarks;
}

void VoiceAnalyzer::push (const float* mono, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        const float x = mono[i];
        ring[(size_t) (written & kRingMask)] = x;
        ++written;

        const float filtered = antiAlias[1].process (antiAlias[0].process (x));
        if (++phase >= decimation)
        {
            phase = 0;
            history[(size_t) historyPos] = filtered;
            historyPos = (historyPos + 1) % kMaxWindow;
            if (++sinceHop >= hop)
            {
                sinceHop = 0;
                analyse();
                extendMarks();
            }
        }
    }
    extendMarks();
}

void VoiceAnalyzer::analyse() noexcept
{
    const int n = windowSize;
    float* x = window.data();
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
    {
        x[i] = history[(size_t) ((historyPos - n + i + 2 * kMaxWindow) % kMaxWindow)];
        mean += x[i];
    }
    const float offset = (float) (mean / n);
    energy[0] = 0.0;
    for (int i = 0; i < n; ++i)
    {
        x[i] -= offset;
        energy[(size_t) i + 1] = energy[(size_t) i] + (double) x[i] * x[i];
    }

    const double total = energy[(size_t) n];
    const float levelDb = total > 0.0 ? 10.0f * (float) std::log10 (total / n) : -120.0f;

    float candidate = 0.0f, candidateClarity = 0.0f;
    if (levelDb > kSilenceDb)
    {
        for (int tau = 0; tau <= maxLag + 1; ++tau)
        {
            float r = 0.0f;
            const float* shifted = x + tau;
            for (int j = 0, count = n - tau; j < count; ++j)
                r += x[j] * shifted[j];
            const double m = energy[(size_t) (n - tau)] + total - energy[(size_t) tau];
            nsdf[(size_t) tau] = m > 1.0e-12 ? (float) (2.0 * r / m) : 0.0f;
        }

        struct Peak { int tau; float value; };
        std::array<Peak, 64> peaks;
        int numPeaks = 0;
        float highest = 0.0f;
        int tau = 1;
        while (tau <= maxLag && nsdf[(size_t) tau] > 0.0f) ++tau;
        while (tau <= maxLag && numPeaks < (int) peaks.size())
        {
            while (tau <= maxLag && nsdf[(size_t) tau] <= 0.0f) ++tau;
            Peak peak { tau, 0.0f };
            while (tau <= maxLag && nsdf[(size_t) tau] > 0.0f)
            {
                if (nsdf[(size_t) tau] > peak.value) peak = { tau, nsdf[(size_t) tau] };
                ++tau;
            }
            if (peak.value > 0.0f && peak.tau >= minLag && peak.tau < maxLag)
            {
                peaks[(size_t) numPeaks++] = peak;
                highest = std::max (highest, peak.value);
            }
        }

        int chosen = -1;
        // Continuity first: the cycle we were following wins while it is still nearly as good.
        if (voiced)
        {
            const float lag = (float) lowRate / frequency;
            for (int i = 0; i < numPeaks; ++i)
                if (std::abs ((float) peaks[(size_t) i].tau - lag) < 0.15f * lag && peaks[(size_t) i].value > 0.90f * highest
                    && (chosen < 0 || peaks[(size_t) i].value > peaks[(size_t) chosen].value))
                    chosen = i;
        }
        for (int i = 0; i < numPeaks && chosen < 0; ++i)
            if (peaks[(size_t) i].value >= 0.90f * highest)
                chosen = i;

        if (chosen >= 0)
        {
            const int t = peaks[(size_t) chosen].tau;
            const float a = nsdf[(size_t) t - 1], b = nsdf[(size_t) t], c = nsdf[(size_t) t + 1];
            const float denominator = a - 2.0f * b + c;
            const float delta = std::abs (denominator) > 1.0e-9f ? std::clamp (0.5f * (a - c) / denominator, -0.5f, 0.5f) : 0.0f;
            candidate = (float) lowRate / ((float) t + delta);
            candidateClarity = b - 0.25f * (a - c) * delta;
        }
    }

    clarity = candidateClarity;
    if (candidateClarity >= (voiced ? kVoicedOff : kVoicedOn))
    {
        missCount = 0;
        // A leap of more than a fourth has to last two frames before it is believed.
        const bool leap = voiced && std::abs (std::log2 (candidate / frequency)) > 5.0f / 12.0f;
        if (leap && ! (pendingCount > 0 && std::abs (std::log2 (candidate / pendingFrequency)) < 1.0f / 12.0f))
        {
            pendingFrequency = candidate;
            pendingCount = 1;
            return;
        }
        pendingCount = 0;
        frequency = candidate;
        voiced = true;
    }
    else if (++missCount >= 2 || levelDb <= kSilenceDb)
    {
        voiced = false;
        pendingCount = 0;
    }
}

std::int64_t VoiceAnalyzer::alignToPeak (std::int64_t from, int period) const noexcept
{
    // The glottal pulse: the loudest short stretch of one cycle.
    const int half = std::max (2, period / 10);
    float sum = 0.0f;
    for (int j = -half; j <= half; ++j)
        sum += std::abs (sampleAt (from + j));
    float best = sum;
    std::int64_t bestPosition = from;
    for (int i = 1; i < period; ++i)
    {
        sum += std::abs (sampleAt (from + i + half)) - std::abs (sampleAt (from + i - half - 1));
        if (sum > best)
        {
            best = sum;
            bestPosition = from + i;
        }
    }
    return bestPosition;
}

std::int64_t VoiceAnalyzer::alignToCycle (std::int64_t previous, std::int64_t predicted, int period) const noexcept
{
    const int half = period / 2;
    const int search = std::max (2, (int) ((float) period * kCycleSearch));
    const int step = std::max (1, period / 96);

    const auto correlation = [&] (std::int64_t at)
    {
        float cross = 0.0f, own = 1.0e-9f;
        for (int j = -half; j < half; j += step)
        {
            const float b = sampleAt (at + j);
            cross += sampleAt (previous + j) * b;
            own += b * b;
        }
        return cross / std::sqrt (own);
    };

    std::int64_t best = predicted;
    float bestValue = correlation (predicted);
    const int coarse = std::max (1, search / 16);
    for (int d = -search; d <= search; d += coarse)
        if (const float v = correlation (predicted + d); v > bestValue) { bestValue = v; best = predicted + d; }
    const auto centre = best;
    for (int d = -coarse + 1; d < coarse; ++d)
        if (const float v = correlation (centre + d); v > bestValue) { bestValue = v; best = centre + d; }
    return best;
}

void VoiceAnalyzer::extendMarks() noexcept
{
    for (;;)
    {
        const Mark last = mark (0);
        if (! voiced)
        {
            const auto next = last.position + unvoicedStep;
            if (next + std::max (1, markDelay) > written)
                return;
            addMark (next, (float) unvoicedStep, false);
            continue;
        }

        const float period = (float) rate / frequency;
        const int whole = (int) std::lround (period);
        const int lookAhead = std::max (markDelay, whole / 2 + (int) ((float) whole * kCycleSearch) + 2);
        if (! last.voiced)
        {
            const auto from = last.position + whole / 2;
            if (from + whole + std::max (markDelay, whole / 8 + 2) > written)
                return;
            addMark (alignToPeak (from, whole), period, true);
        }
        else
        {
            const auto predicted = last.position + whole;
            if (predicted + lookAhead > written)
                return;
            addMark (alignToCycle (last.position, predicted, whole), period, true);
        }
    }
}

VoiceAnalyzer::Mark VoiceAnalyzer::findMark (double position, double limit) const noexcept
{
    position = std::min (position, limit);
    const Mark last = mark (0);
    if (position >= (double) last.position)
    {
        // Not laid down yet: the cycle keeps going.
        const double cycles = std::floor ((position - (double) last.position) / last.period + 0.5);
        auto at = last.position + (std::int64_t) std::llround (cycles * last.period);
        while ((double) at > limit)
            at -= (std::int64_t) std::max (1.0f, last.period);
        return { at, last.period, last.voiced };
    }

    const int available = (int) std::min<std::int64_t> (numMarks, kMarkMask);
    Mark best = last;
    double bestDistance = 1.0e18;
    for (int back = 0; back < available; ++back)
    {
        const Mark m = mark (back);
        const double distance = std::abs ((double) m.position - position);
        if ((double) m.position <= limit && distance <= bestDistance)
        {
            bestDistance = distance;
            best = m;
        }
        else if ((double) m.position < position && distance > bestDistance)
            break;
    }
    return best;
}
} // namespace kumvox
