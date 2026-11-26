#pragma once

#include <algorithm>
#include <cmath>

namespace kumvox
{
/** Safety limiter at the very end: no lookahead, so no latency. A fast gain holds peaks under
    the ceiling and a soft knee rounds what the gain cannot catch in time. */
class OutputLimiter
{
public:
    void prepare (double sampleRate) noexcept
    {
        release = std::exp (-1.0f / (0.12f * (float) sampleRate));
        step = 1.0f / (float) (0.02 * sampleRate);
        gain = 1.0f;
    }

    void process (float* left, float* right, int numSamples, bool on) noexcept
    {
        const float target = on ? 1.0f : 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            amount += std::clamp (target - amount, -step, step);
            if (amount <= 0.0f)
                continue;
            const float peak = std::max (std::abs (left[i]), std::abs (right[i]));
            const float wanted = peak > kCeiling ? kCeiling / peak : 1.0f;
            gain = wanted < gain ? wanted : 1.0f - (1.0f - gain) * release;
            for (float* s : { left + i, right + i })
            {
                const float y = round (*s * std::min (gain, 1.0f));
                *s += (y - *s) * amount;
            }
        }
    }

    static constexpr float kCeiling = 0.966f;   // -0.3 dBFS

private:
    static float round (float x) noexcept
    {
        constexpr float knee = 0.80f;
        const float a = std::abs (x);
        if (a <= knee)
            return x;
        const float over = (a - knee) / (kCeiling - knee);
        return std::copysign (knee + (kCeiling - knee) * std::tanh (over), x);
    }

    float gain = 1.0f, release = 0.999f, amount = 1.0f, step = 0.001f;
};
} // namespace kumvox
