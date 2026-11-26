#include "VoiceTuner.h"

#include "Scales.h"
#include "../Core/DspMath.h"

#include <algorithm>
#include <cmath>

namespace kumvox
{
namespace
{
    constexpr int kDryMask = (1 << 14) - 1;

    float follow (float current, float target, float seconds, float timeConstant) noexcept
    {
        if (timeConstant <= 1.0e-5f)
            return target;
        return current + (target - current) * (1.0f - std::exp (-seconds / timeConstant));
    }
} // namespace

void VoiceTuner::prepare (double sampleRate, int maxBlockSize)
{
    PsolaVoice::buildTables();
    rate = sampleRate;
    analyzer.prepare (sampleRate);
    mono.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    wet.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    for (auto& d : dryRing)
        d.assign ((size_t) kDryMask + 1, 0.0f);
    bus.analyzer = &analyzer;
    bus.ticks.assign ((size_t) (maxBlockSize / VoiceBus::kTick + 2), {});
    activeConfig = -1;
    applyConfiguration();
    reset();
}

void VoiceTuner::reset() noexcept
{
    analyzer.reset();
    voice.reset();
    for (auto& d : dryRing)
        std::fill (d.begin(), d.end(), 0.0f);
    dryPos = 0;
    wasVoiced = false;
    correction = sustain = 0.0f;
    mixSmooth = params.on ? params.mix : 0.0f;
    transposeSmooth = params.transpose;
    formantSmooth = params.formant;
    followSmooth = params.formantFollow;
}

void VoiceTuner::configure (VoiceRange range, bool studio) noexcept
{
    requestedConfig.store ((int) range + (studio ? 8 : 0), std::memory_order_relaxed);
    latency.store (VoiceAnalyzer::latencyFor (rate, range, studio), std::memory_order_relaxed);
}

void VoiceTuner::applyConfiguration() noexcept
{
    const int wanted = requestedConfig.load (std::memory_order_relaxed);
    if (wanted == activeConfig)
        return;
    activeConfig = wanted;
    const auto range = (VoiceRange) (wanted & 7);
    const bool studio = (wanted & 8) != 0;
    analyzer.configure (range, studio);
    bus.latency = VoiceAnalyzer::latencyFor (rate, range, studio);
    latency.store (bus.latency, std::memory_order_relaxed);
    voice.setLatency (bus.latency);
    voice.reset();
}

void VoiceTuner::noteOn (int note) noexcept
{
    noteOff (note);
    if (numHeld == VoiceBus::kMaxHeld)
    {
        std::move (heldOrder.begin() + 1, heldOrder.end(), heldOrder.begin());
        --numHeld;
    }
    heldOrder[(size_t) numHeld++] = note;
}

void VoiceTuner::noteOff (int note) noexcept
{
    const auto end = heldOrder.begin() + numHeld;
    numHeld = (int) (std::remove (heldOrder.begin(), end, note) - heldOrder.begin());
}

void VoiceTuner::updateControl (float seconds) noexcept
{
    transposeSmooth = follow (transposeSmooth, params.transpose, seconds, 0.015f);
    formantSmooth   = follow (formantSmooth, params.formant, seconds, 0.015f);
    followSmooth    = follow (followSmooth, params.formantFollow, seconds, 0.015f);

    const bool voiced = analyzer.isVoiced();
    if (! voiced)
    {
        wasVoiced = false;
        return;
    }

    const float pitch = hzToMidi (analyzer.getFrequency(), params.a4);

    // Which note.
    int wanted = targetNote;
    bool sticky = false;
    if (params.mode == Mode::Robot)
        wanted = (int) std::lround (params.robotNote);
    else if (params.mode == Mode::Midi && numHeld > 0)
        wanted = heldOrder[(size_t) numHeld - 1];
    else
    {
        wanted = nearestNote (pitch, params.mask);
        sticky = true;
    }

    if (! wasVoiced)
    {
        wasVoiced = true;
        targetNote = wanted;
        glideNote = (float) wanted;
        correction = 0.0f;
        sustain = 0.0f;
        vibratoPhase = 0.0;
    }
    else if (wanted != targetNote)
    {
        // Between two notes the voice has to lean clearly towards the new one; Nerve removes that.
        const float margin = (1.0f - params.nerve) * 0.45f;
        if (! sticky || ! maskHas (params.mask & 0xfffu ? params.mask : 0xfffu, targetNote)
            || std::abs (pitch - (float) targetNote) > std::abs (pitch - (float) wanted) + margin)
        {
            targetNote = wanted;
            sustain = 0.0f;
            vibratoPhase = 0.0;
        }
    }
    sustain += seconds;
    glideNote = follow (glideNote, (float) targetNote, seconds, params.glideMs * 0.001f / 2.5f);

    // How much and how fast.
    const float distance = glideNote - pitch;
    float weight = params.amount;
    if (params.flex > 0.0f && sticky)
    {
        // Full correction near the note, fading out to none as the flex zone opens.
        const float reach = 1.0f - 0.9f * params.flex;
        const float over = std::clamp ((std::abs (distance) - reach * 0.5f) / (reach * 0.5f + 0.05f), 0.0f, 1.0f);
        weight *= 1.0f - over * over * (3.0f - 2.0f * over);
    }
    float retune = params.retuneMs;
    if (params.humanize > 0.0f)
    {
        const float held = std::clamp ((sustain - 0.08f) / 0.35f, 0.0f, 1.0f);
        retune += params.humanize * 280.0f * held * held * (3.0f - 2.0f * held);
    }
    correction = follow (correction, distance * weight, seconds, retune < 1.0f ? 0.0f : retune * 0.001f / 2.5f);

    outputPitch = pitch + correction;
    if (params.vibratoDepth > 0.0f)
    {
        const float fadeIn = std::clamp ((sustain * 1000.0f - params.vibratoDelayMs) / 250.0f, 0.0f, 1.0f);
        outputPitch += params.vibratoDepth * fadeIn * std::sin (2.0f * kPi * (float) vibratoPhase);
        vibratoPhase += (double) (params.vibratoHz * seconds);
        vibratoPhase -= std::floor (vibratoPhase);
    }
}

void VoiceTuner::process (float* left, float* right, int numSamples) noexcept
{
    applyConfiguration();
    const std::int64_t start = analyzer.getWritePosition() - bus.latency;
    bus.virtualStart = start;
    bus.mask = params.mask;
    bus.a4 = params.a4;
    bus.numHeld = numHeld;
    std::copy_n (heldOrder.begin(), numHeld, bus.held.begin());
    std::sort (bus.held.begin(), bus.held.begin() + numHeld);

    for (int i = 0; i < numSamples; ++i)
        mono[(size_t) i] = 0.5f * (left[i] + right[i]);
    std::fill_n (wet.begin(), numSamples, 0.0f);

    for (int offset = 0; offset < numSamples; offset += VoiceBus::kTick)
    {
        const int n = std::min (VoiceBus::kTick, numSamples - offset);
        analyzer.push (mono.data() + offset, n);
        updateControl ((float) n / (float) rate);

        auto& tick = bus.ticks[(size_t) (offset / VoiceBus::kTick)];
        tick.voiced = analyzer.isVoiced();
        if (tick.voiced)
        {
            tick.detected = hzToMidi (analyzer.getFrequency(), params.a4);
            tick.note = glideNote;
        }
        tick.output = outputPitch + transposeSmooth;

        PsolaVoice::Settings s;
        s.outputHz = midiToHz (tick.output, params.a4);
        s.formantSemitones = formantSmooth;
        s.formantFollow = followSmooth;
        voice.render (analyzer, s, 1.0f, 1.0f, start + offset, wet.data() + offset, n);
        pushTrace (n);
    }

    const float mixTarget = params.on ? params.mix : 0.0f;
    const float step = 1.0f / (float) (rate * 0.015);
    for (int i = 0; i < numSamples; ++i)
    {
        dryRing[0][(size_t) (dryPos & kDryMask)] = left[i];
        dryRing[1][(size_t) (dryPos & kDryMask)] = right[i];
        const auto read = (size_t) ((dryPos - bus.latency) & kDryMask);
        ++dryPos;
        mixSmooth += std::clamp (mixTarget - mixSmooth, -step, step);
        left[i]  = dryRing[0][read] + (wet[(size_t) i] - dryRing[0][read]) * mixSmooth;
        right[i] = dryRing[1][read] + (wet[(size_t) i] - dryRing[1][read]) * mixSmooth;
    }
}

void VoiceTuner::pushTrace (int numSamples) noexcept
{
    const bool voiced = analyzer.isVoiced();
    latestVoiced.store (voiced, std::memory_order_relaxed);
    if (voiced)
    {
        latestDetected.store (hzToMidi (analyzer.getFrequency(), params.a4), std::memory_order_relaxed);
        latestNote.store (glideNote, std::memory_order_relaxed);
        latestOutput.store (outputPitch + transposeSmooth, std::memory_order_relaxed);
    }

    traceCount += numSamples;
    if (traceCount < (int) (rate * kTraceSeconds))
        return;
    traceCount -= (int) (rate * kTraceSeconds);
    if (! tracing.load (std::memory_order_relaxed))
        return;
    const unsigned w = traceWrite.load (std::memory_order_relaxed);
    if (w - traceRead.load (std::memory_order_acquire) >= trace.size())
        return;
    trace[w % trace.size()] = getLatest();
    traceWrite.store (w + 1, std::memory_order_release);
}

bool VoiceTuner::popTrace (TracePoint& point) noexcept
{
    const unsigned r = traceRead.load (std::memory_order_relaxed);
    if (r == traceWrite.load (std::memory_order_acquire))
        return false;
    point = trace[r % trace.size()];
    traceRead.store (r + 1, std::memory_order_release);
    return true;
}

VoiceTuner::TracePoint VoiceTuner::getLatest() const noexcept
{
    return { latestDetected.load (std::memory_order_relaxed), latestOutput.load (std::memory_order_relaxed),
             latestNote.load (std::memory_order_relaxed), latestVoiced.load (std::memory_order_relaxed) };
}
} // namespace kumvox
