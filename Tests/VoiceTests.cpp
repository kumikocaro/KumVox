// Measures the autotune on synthetic and real voices. No JUCE.
#include "Voice/Scales.h"
#include "Voice/VoiceTuner.h"
#include "Core/PitchDetector.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace kumvox;

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? "ok" : "FALLA", what);
    if (! ok) ++failures;
}

/** Glottal pulses through three vowel formants. pitch(t) in MIDI. */
template <typename Pitch>
std::vector<float> sing (double rate, double seconds, Pitch&& pitch)
{
    std::vector<float> out ((size_t) (rate * seconds));
    Biquad f1, f2, f3;
    f1.setBandPass (rate, 700.0f, 7.0f); f2.setBandPass (rate, 1200.0f, 10.0f); f3.setBandPass (rate, 2600.0f, 12.0f);
    double phase = 0.0;
    float last = 0.0f;
    for (size_t i = 0; i < out.size(); ++i)
    {
        phase += (double) midiToHz ((float) pitch ((double) i / rate)) / rate;
        phase -= std::floor (phase);
        const float open = phase < 0.6 ? (float) (phase / 0.6) : 0.0f;
        const float flow = open * open * (1.0f - open) * 6.0f;
        const float d = flow - last;
        last = flow;
        out[i] = 1.6f * (f1.process (d) + 0.7f * f2.process (d) + 0.35f * f3.process (d)) + 0.1f * d;
    }
    float peak = 1.0e-9f;
    for (float v : out) peak = std::max (peak, std::abs (v));
    for (float& v : out) v *= 0.5f / peak;
    return out;
}

std::vector<float> run (VoiceTuner& tuner, const std::vector<float>& in, int block = 128)
{
    std::vector<float> l (in), r (in);
    for (size_t i = 0; i < in.size(); i += (size_t) block)
        tuner.process (l.data() + i, r.data() + i, (int) std::min ((size_t) block, in.size() - i));
    return l;
}

struct Stats { float meanCents = 0, worstCents = 0; int frames = 0; };

/** Distance in cents to expected(t), over voiced frames in [from, to). */
template <typename Expected>
Stats measure (std::vector<float> audio, double rate, double from, double to, Expected&& expected)
{
    // Away from the top: there the detector's whole-sample lags miss the peaks (octave errors).
    Biquad low[2];
    for (auto& f : low) { f.setLowPass (rate, 2000.0f); for (float& v : audio) v = f.process (v); }
    PitchDetector detector;
    const int window = (int) (rate * 0.04);
    detector.prepare (rate, window, 60.0f, 1200.0f);
    Stats s;
    for (double t = from; t + 0.04 < to; t += 0.01)
    {
        const auto r = detector.analyse (audio.data() + (size_t) (t * rate));
        if (! r.valid) continue;
        // Octave errors of this detector (a formant on a harmonic) are not the tuner's.
        float error = hzToMidi (r.frequency) - (float) expected (t + 0.02);
        error -= 12.0f * std::round (error / 12.0f);
        const float cents = 100.0f * std::abs (error);
        s.meanCents += cents;
        s.worstCents = std::max (s.worstCents, cents);
        ++s.frames;
    }
    if (s.frames > 0) s.meanCents /= (float) s.frames;
    return s;
}

std::vector<float> readWav (const std::string& path, double& rate)
{
    std::ifstream f (path, std::ios::binary);
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    std::vector<float> out;
    for (size_t i = 12; i + 8 <= d.size();)
    {
        uint32_t size; std::memcpy (&size, &d[i + 4], 4);
        if (std::memcmp (&d[i], "fmt ", 4) == 0) { uint32_t r; std::memcpy (&r, &d[i + 12], 4); rate = r; }
        if (std::memcmp (&d[i], "data", 4) == 0)
        {
            size = std::min<uint32_t> (size, (uint32_t) (d.size() - i - 8));
            out.resize (size / 2);
            for (size_t k = 0; k < out.size(); ++k) { int16_t v; std::memcpy (&v, &d[i + 8 + 2 * k], 2); out[k] = (float) v / 32768.0f; }
            break;
        }
        i += 8 + size + (size & 1);
    }
    return out;
}

void writeWav (const std::string& path, const std::vector<float>& x, double rate)
{
    std::ofstream f (path, std::ios::binary);
    const uint32_t bytes = (uint32_t) x.size() * 2, r = (uint32_t) rate, total = 36 + bytes, sixteen = 16, br = r * 2;
    const uint16_t one = 1, two = 2, bits = 16;
    f.write ("RIFF", 4); f.write ((const char*) &total, 4); f.write ("WAVEfmt ", 8); f.write ((const char*) &sixteen, 4);
    f.write ((const char*) &one, 2); f.write ((const char*) &one, 2); f.write ((const char*) &r, 4); f.write ((const char*) &br, 4);
    f.write ((const char*) &two, 2); f.write ((const char*) &bits, 2); f.write ("data", 4); f.write ((const char*) &bytes, 4);
    for (float v : x) { const auto s = (int16_t) std::lround (std::clamp (v, -1.0f, 1.0f) * 32767.0f); f.write ((const char*) &s, 2); }
}

/** How much the loudness wobbles once the note is steady: max / min of 20 ms RMS. */
float ripple (const std::vector<float>& x, double rate, double from, double to)
{
    float lo = 1.0e9f, hi = 0.0f;
    for (double t = from; t < to; t += 0.02)
    {
        float e = 0.0f;
        const int n = (int) (rate * 0.02);
        for (int i = 0; i < n; ++i) { const float v = x[(size_t) (t * rate) + (size_t) i]; e += v * v; }
        lo = std::min (lo, e); hi = std::max (hi, e);
    }
    return 10.0f * std::log10 (hi / std::max (lo, 1.0e-12f));
}
} // namespace

int main (int argc, char** argv)
{
    const unsigned cMajor = rotateMask (kScales[1].mask, 0);

    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (bool studio : { false, true })
        {
            std::printf ("== %.0f Hz, %s\n", rate, studio ? "estudio" : "en vivo");
            VoiceTuner tuner;
            tuner.configure (VoiceRange::Baritone, studio);
            tuner.prepare (rate, 512);
            VoiceTuner::Parameters p;
            p.mask = cMajor; p.retuneMs = 0.0f; p.nerve = 0.3f;
            tuner.setParameters (p);
            const double latency = tuner.getLatencySamples() / rate;
            std::printf ("  latencia %.1f ms\n", latency * 1000.0);

            // Off-key steady note: 52.35 (E3 + 35 cents) -> 52.
            auto steady = run (tuner, sing (rate, 1.5, [] (double) { return 52.35; }));
            auto s = measure (steady, rate, 0.3, 1.4, [] (double) { return 52.0; });
            std::printf ("  nota fija: media %.2f ct, peor %.2f ct, ondulacion %.2f dB\n", s.meanCents, s.worstCents, ripple (steady, rate, 0.4, 1.3));
            check (s.frames > 50 && s.meanCents < 3.0f && s.worstCents < 8.0f, "la nota fija cae en la escala");
            check (ripple (steady, rate, 0.4, 1.3) < 1.0f, "volumen parejo");

            // Wide vibrato flattened by hard tune.
            auto vib = run (tuner, sing (rate, 2.0, [] (double t) { return 57.0 + 0.45 * std::sin (2.0 * 3.14159265 * 5.5 * t); }));
            s = measure (vib, rate, 0.4, 1.9, [] (double) { return 57.0; });
            std::printf ("  vibrato aplanado: media %.2f ct, peor %.2f ct\n", s.meanCents, s.worstCents);
            check (s.meanCents < 5.0f, "el vibrato queda plano con retune 0");

            // A slow glide becomes a staircase on the scale.
            auto glide = run (tuner, sing (rate, 4.0, [] (double t) { return 48.0 + 3.0 * t; }));
            s = measure (glide, rate, 0.3, 3.9, [&] (double t) { return 0.0 * t; });
            PitchDetector det;
            det.prepare (rate, (int) (rate * 0.04), 60.0f, 1200.0f);
            int on = 0, all = 0;
            for (double t = 0.3; t < 3.9; t += 0.01)
                if (const auto r = det.analyse (glide.data() + (size_t) (t * rate)); r.valid)
                {
                    const float m = hzToMidi (r.frequency);
                    ++all;
                    if (std::abs (m - (float) nearestNote (m, cMajor)) < 0.10f && maskHas (cMajor, (int) std::lround (m))) ++on;
                }
            std::printf ("  escalera: %.0f %% de los cuadros sobre una nota\n", 100.0f * (float) on / (float) std::max (1, all));
            check (all > 200 && (float) on / (float) all > 0.85f, "el glissando se vuelve escalera");

            // Transparent when nothing is corrected.
            p.amount = 0.0f;
            tuner.setParameters (p);
            auto natural = run (tuner, sing (rate, 1.5, [] (double t) { return 55.0 + 0.3 * std::sin (2.0 * 3.14159265 * 5.0 * t); }));
            s = measure (natural, rate, 0.3, 1.4, [&] (double t) { return 55.0 + 0.3 * std::sin (2.0 * 3.14159265 * 5.0 * (t - latency)); });
            std::printf ("  sin correccion: media %.2f ct, peor %.2f ct\n", s.meanCents, s.worstCents);
            check (s.meanCents < 14.0f, "sin correccion respeta lo cantado");

            // Transposed an octave each way.
            p.amount = 1.0f;
            for (float t : { -12.0f, 12.0f, 7.0f })
            {
                p.transpose = t;
                tuner.setParameters (p);
                auto moved = run (tuner, sing (rate, 1.5, [] (double) { return 57.2; }));
                s = measure (moved, rate, 0.4, 1.4, [&] (double) { return 57.0 + (double) t; });
                std::printf ("  transpuesto %+.0f: media %.2f ct, ondulacion %.2f dB\n", t, s.meanCents, ripple (moved, rate, 0.5, 1.3));
                check (s.frames > 40 && s.meanCents < 6.0f, "transposicion afinada");
            }
        }

    {
        std::printf ("== Limites\n");
        VoiceTuner tuner;
        tuner.prepare (48000.0, 512);
        VoiceTuner::Parameters p;
        bool finite = true;
        unsigned seed = 1;
        auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 16777216.0f; };
        std::vector<float> l (512), r (512);
        for (int b = 0; b < 2000; ++b)
        {
            p.transpose = rnd() * 48.0f - 24.0f; p.formant = rnd() * 24.0f - 12.0f; p.formantFollow = rnd(); p.retuneMs = rnd() * 400.0f;
            p.mask = (unsigned) (rnd() * 4095.0f); p.mode = (VoiceTuner::Mode) (int) (rnd() * 2.99f); p.nerve = rnd(); p.flex = rnd();
            if (b % 97 == 0) tuner.configure ((VoiceRange) (int) (rnd() * 2.99f), rnd() > 0.5f);
            if (b % 13 == 0) tuner.noteOn (40 + (int) (rnd() * 40.0f));
            tuner.setParameters (p);
            const int n = 1 + (int) (rnd() * 511.0f);
            for (int i = 0; i < n; ++i)
                l[(size_t) i] = r[(size_t) i] = (b / 100) % 3 == 0 ? rnd() * 2.0f - 1.0f : (b / 100) % 3 == 1 ? std::sin ((float) i * 0.02f * (1.0f + rnd() * 0.01f)) : 0.0f;
            tuner.process (l.data(), r.data(), n);
            for (int i = 0; i < n; ++i) finite = finite && std::isfinite (l[(size_t) i]) && std::abs (l[(size_t) i]) < 8.0f;
        }
        check (finite, "parametros al azar: nunca NaN ni explosiones");

        auto voice = sing (48000.0, 10.0, [] (double t) { return 50.0 + 4.0 * std::sin (t); });
        const auto begin = std::chrono::steady_clock::now();
        run (tuner, voice, 64);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - begin).count();
        std::printf ("  CPU: %.2f %% de un nucleo a 48 kHz\n", ms / 100.0);
        // Shared CI runners are noisy: there the check only catches gross regressions.
        const bool onCi = std::getenv ("CI") != nullptr;
        check (ms < (onCi ? 4000.0 : 800.0), onCi ? "el autotune usa menos del 40 % de un nucleo (CI)"
                                                   : "el autotune usa menos del 8 % de un nucleo");
    }

    if (argc > 2)
    {
        double rate = 48000.0;
        auto in = readWav (argv[1], rate);
        in.resize (in.size() + 4096);
        for (int variant = 0; variant < 4; ++variant)
        {
            VoiceTuner tuner;
            tuner.configure (VoiceRange::Baritone, variant == 3);
            tuner.prepare (rate, 512);
            VoiceTuner::Parameters p;
            p.mask = cMajor; p.retuneMs = variant == 1 ? 60.0f : 0.0f;
            p.on = variant != 0;
            p.formant = variant == 2 ? -3.0f : 0.0f;
            tuner.setParameters (p);
            writeWav (std::string (argv[2]) + "/tune_" + std::to_string (variant) + ".wav", run (tuner, in), rate);
        }
    }
    std::printf (failures == 0 ? "\nTodo bien\n" : "\n%d fallas\n", failures);
    return failures == 0 ? 0 : 1;
}
