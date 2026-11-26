// The whole plugin: blocks, presets, state, latency, MIDI and pictures of the interface.
// KumVoxPluginTests [--render <in.wav> <out dir>] renders every factory preset over a recording.

#include "PluginEditor.h"
#include "Presets/FactoryPresets.h"
#include "Graph/BlockFactory.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <chrono>
#include <cstdio>

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "ok" : "FALLA", what.toRawUTF8());
    if (! ok) ++failures;
}

/** Glottal pulses through a vowel; pitch in MIDI over time. */
std::vector<float> sing (double rate, double seconds, const std::function<double (double)>& pitch)
{
    std::vector<float> out ((size_t) (rate * seconds));
    kumvox::Biquad f1, f2, f3;
    f1.setBandPass (rate, 650.0f, 6.0f); f2.setBandPass (rate, 1250.0f, 9.0f); f3.setBandPass (rate, 2700.0f, 11.0f);
    double phase = 0.0;
    float last = 0.0f;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double t = (double) i / rate;
        phase += (double) kumvox::midiToHz ((float) pitch (t)) / rate;
        phase -= std::floor (phase);
        const float open = phase < 0.6 ? (float) (phase / 0.6) : 0.0f;
        const float flow = open * open * (1.0f - open) * 6.0f, d = flow - last;
        last = flow;
        const double gap = std::fmod (t, 1.6);   // phrases with breaths
        const float envelope = (float) (std::min (1.0, gap * 25.0) * std::min (1.0, std::max (0.0, (1.35 - gap) * 12.0)));
        out[i] = envelope * (1.6f * (f1.process (d) + 0.7f * f2.process (d) + 0.35f * f3.process (d)) + 0.1f * d);
    }
    float peak = 1.0e-9f;
    for (float v : out) peak = std::max (peak, std::abs (v));
    for (float& v : out) v *= 0.35f / peak;   // a healthy recording: peaks around -9 dBFS
    return out;
}

struct Result { juce::AudioBuffer<float> audio; bool finite = true; float peak = 0.0f, rms = 0.0f; double cpu = 0.0; };

Result run (KumVoxAudioProcessor& p, const std::vector<float>& in, int block = 256, const std::function<void (int, juce::MidiBuffer&)>& midiAt = {})
{
    Result r;
    r.audio.setSize (2, (int) in.size());
    juce::AudioBuffer<float> buffer;
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < (int) in.size(); i += block)
    {
        const int n = std::min (block, (int) in.size() - i);
        buffer.setSize (2, n, false, false, true);
        for (int ch = 0; ch < 2; ++ch) buffer.copyFrom (ch, 0, in.data() + i, n);
        juce::MidiBuffer midi;
        if (midiAt) midiAt (i / block, midi);
        p.processBlock (buffer, midi);
        for (int ch = 0; ch < 2; ++ch) r.audio.copyFrom (ch, i, buffer, ch, 0, n);
    }
    r.cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - begin).count() / ((double) in.size() / p.getSampleRate());
    double sum = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < r.audio.getNumSamples(); ++i)
        {
            const float v = r.audio.getSample (ch, i);
            r.finite = r.finite && std::isfinite (v);
            r.peak = std::max (r.peak, std::abs (v));
            sum += (double) v * v;
        }
    r.rms = (float) std::sqrt (sum / (2.0 * r.audio.getNumSamples()));
    return r;
}

float db (float v) { return juce::Decibels::gainToDecibels (v, -120.0f); }

void set (KumVoxAudioProcessor& p, const juce::String& id, float value)
{
    auto* param = p.getParameters().getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

float get (KumVoxAudioProcessor& p, const juce::String& id) { return p.getParameters().getRawParameterValue (id)->load(); }

void pump (KumVoxAudioProcessor& p, int ms = 60)
{
    p.getEngine().runMessageThreadTasks();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

void bypassGrid (KumVoxAudioProcessor& p)
{
    for (const auto& node : p.getEngine().getModel().getNodes())
        if (auto store = p.getEngine().getStore (node.store))
            store->setBypassed (true);
}

/** Median pitch of a stretch, in MIDI. */
float pitchOf (const juce::AudioBuffer<float>& audio, double rate, double from, double to)
{
    kumvox::PitchDetector detector;
    const int window = (int) (rate * 0.05);
    detector.prepare (rate, window, 50.0f, 1000.0f);
    std::vector<float> all;
    for (double t = from; t < to; t += 0.01)
        if (const auto r = detector.analyse (audio.getReadPointer (0) + (int) (t * rate)); r.valid)
            all.push_back (kumvox::hzToMidi (r.frequency));
    if (all.empty()) return 0.0f;
    std::nth_element (all.begin(), all.begin() + (long) all.size() / 2, all.end());
    return all[all.size() / 2];
}

void snapshot (juce::Component& c, const juce::String& name)
{
    const juce::File folder (KUMVOX_SNAPSHOT_DIR);
    folder.createDirectory();
    const auto file = folder.getChildFile (name + ".png");
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), stream);
}

std::vector<juce::File> factoryPresets (const juce::File& folder)
{
    kumvox::factorypresets::install (folder);
    for (int i = 0; i < kumvox::factorypresets::getNumSimpPresets(); ++i)
        kumvox::factorypresets::writeSimpPreset (folder, i);
    std::vector<juce::File> files;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*.kumvox"))
        files.push_back (entry.getFile());
    std::sort (files.begin(), files.end());
    return files;
}

void testBlocks()
{
    std::printf ("== Bloques nuevos\n");
    using T = kumvox::BlockType;
    const auto voice = sing (48000.0, 1.6, [] (double t) { return 50.0 + 2.0 * std::sin (3.0 * t); });
    juce::Random random (7);
    for (auto type : { T::Harmony, T::Doubler, T::Vocoder, T::Alien, T::DeEsser, T::Exciter, T::Glitch, T::VoiceDrive, T::Speaker, T::Cassette })
    {
        KumVoxAudioProcessor p;
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        set (p, "limiter_on", 0.0f);
        bypassGrid (p);
        auto& engine = p.getEngine();
        const auto& nodes = engine.getModel().getNodes();
        kumvox::NodeId output = 0;
        kumvox::PortRef from {};
        for (const auto& node : nodes)
            if (node.kind == kumvox::NodeKind::Output) { output = node.id; from = node.inputs.front(); }
        const auto id = engine.insertBlock (from, output, type, false);
        auto store = engine.getStore (engine.getModel().findNode (id)->store);
        std::vector<float> second (48000, 0.0f);
        run (p, second);
        pump (p);
        const auto normal = run (p, voice);
        bool finite = normal.finite;
        float worst = normal.peak;
        for (int round = 0; round < 25; ++round)
        {
            for (int i = 0; i < store->getNumParams(); ++i)
            {
                const auto& info = store->getParamInfo (i);
                store->setParam (i, info.minValue + random.nextFloat() * (info.maxValue - info.minValue));
            }
            for (int b = 0; b < 8; ++b)
            {
                const auto part = std::vector<float> (voice.begin() + b * 4096, voice.begin() + (b + 1) * 4096);
                const auto r = run (p, part, 1 + random.nextInt (512));   // also hosts that send more than they promised
                finite = finite && r.finite;
                worst = std::max (worst, r.peak);
            }
        }
        for (int i = 0; i < store->getNumParams(); ++i)
            store->setParam (i, store->getParamInfo (i).defaultValue);
        run (p, second); run (p, second);
        std::vector<float> silence (24000, 0.0f);
        const auto quiet = run (p, silence);
        std::printf ("  %-12s salida %.1f dB (entrada %.1f), pico al azar %.1f dB, silencio %.0f dB\n", kumvox::getBlockTypeInfo (type).id,
                     db (normal.rms), db (std::sqrt (0.0f + [&] { double s = 0; for (float v : voice) s += (double) v * v; return (float) (s / (double) voice.size()); }())),
                     db (worst), db (quiet.rms));
        check (finite && worst < 12.0f, juce::String (kumvox::getBlockTypeInfo (type).id) + ": estable con cualquier parametro");
        check (normal.rms > 0.005f, juce::String (kumvox::getBlockTypeInfo (type).id) + ": suena");
    }
}

void testHarmony()
{
    std::printf ("== Armonia en la escala\n");
    KumVoxAudioProcessor p;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    bypassGrid (p);
    set (p, "gate_on", 0.0f);
    set (p, "tune_retune", 0.0f);
    set (p, "tune_key", 0.0f);
    set (p, "tune_scale", 1.0f);   // C major
    auto& engine = p.getEngine();
    std::shared_ptr<kumvox::ParamStore> harmony;
    for (const auto& node : engine.getModel().getNodes())
        if (auto store = engine.getStore (node.store); store != nullptr && store->getType() == kumvox::BlockType::Harmony)
            harmony = store;
    harmony->setBypassed (false);
    const auto param = [&] (const char* id, float v) { harmony->setParam (harmony->findParam (id), v); };
    param ("dry", -60.0f); param ("lev1", 0.0f); param ("lev2", -60.0f); param ("robot", 100.0f); param ("humanize", 0.0f); param ("pan1", 0.0f);
    struct Case { double sung; float interval, expected; };
    for (const auto& c : { Case { 57.2, 6.0f, 60.0f }, Case { 52.8, 6.0f, 57.0f }, Case { 48.1, 8.0f, 55.0f }, Case { 57.0, 0.0f, 45.0f }, Case { 48.0, 10.0f, 60.0f } })
    {
        param ("int1", c.interval);
        const auto r = run (p, sing (48000.0, 1.3, [&] (double) { return c.sung; }));
        const float heard = pitchOf (r.audio, 48000.0, 0.5, 1.1);
        check (std::abs (heard - c.expected) < 0.12f, juce::String (c.sung, 1) + " con intervalo " + juce::String (c.interval, 0) + " -> " + juce::String (heard, 2) + " (esperado " + juce::String (c.expected, 0) + ")");
    }
    // MIDI keys.
    param ("mode", 2.0f);
    const auto r = run (p, sing (48000.0, 1.3, [] (double) { return 50.0; }), 256, [] (int block, juce::MidiBuffer& midi)
    {
        if (block == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
    });
    const float heard = pitchOf (r.audio, 48000.0, 0.5, 1.1);
    check (std::abs (heard - 62.0f) < 0.12f, "voz 1 en la tecla MIDI 62 -> " + juce::String (heard, 2));
}

void testPlugin()
{
    std::printf ("== Plugin\n");
    KumVoxAudioProcessor p;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    set (p, "gate_on", 0.0f);

    // Scale -> notes, and notes by hand.
    set (p, "tune_key", 2.0f);
    set (p, "tune_scale", 2.0f);   // D minor
    check (get (p, "note_2") > 0.5f && get (p, "note_5") > 0.5f && get (p, "note_6") < 0.5f, "la escala escribe las notas");
    p.toggleNote (6);
    check (get (p, "note_6") > 0.5f && (int) get (p, "tune_scale") == (int) kumvox::kScales.size(), "una nota a mano deja la escala en A mano");

    juce::MemoryBlock state;
    p.getStateInformation (state);
    {
        KumVoxAudioProcessor other;
        other.setStateInformation (state.getData(), (int) state.getSize());
        pump (other);
        check (get (other, "note_6") > 0.5f && get (other, "note_7") > 0.5f && get (other, "note_8") < 0.5f, "el proyecto guarda las notas a mano");
    }

    // Reported latency is the real one.
    set (p, "tune_on", 0.0f);
    set (p, "limiter_on", 0.0f);
    for (const float studio : { 0.0f, 1.0f })
    {
        set (p, "tune_latency", studio);
        bypassGrid (p);
        pump (p, 150);
        run (p, std::vector<float> (48000, 0.0f));
        const auto in = sing (48000.0, 1.0, [] (double) { return 50.0; });
        const auto r = run (p, in);
        const int latency = p.getLatencySamples();
        float error = 0.0f;
        for (int i = latency + 1000; i < (int) in.size(); ++i)
            error = std::max (error, std::abs (r.audio.getSample (0, i) - in[(size_t) (i - latency)]));
        std::printf ("  latencia informada %d muestras (%.1f ms)\n", latency, latency / 48.0);
        check (error < 1.0e-4f, "sin efectos sale lo que entra, con la latencia informada (error " + juce::String (error, 6) + ")");
    }
    set (p, "tune_latency", 0.0f);
    set (p, "tune_on", 1.0f);
    set (p, "tune_mode", 1.0f);
    set (p, "tune_retune", 0.0f);
    pump (p, 150);
    const auto keyed = run (p, sing (48000.0, 1.3, [] (double) { return 50.4; }), 256, [] (int block, juce::MidiBuffer& midi)
    {
        if (block == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 55, 0.8f), 0);
    });
    check (std::abs (pitchOf (keyed.audio, 48000.0, 0.5, 1.1) - 55.0f) < 0.1f, "modo MIDI: canta la tecla");
    set (p, "tune_mode", 2.0f);
    set (p, "tune_robot_note", 43.0f);
    check (std::abs (pitchOf (run (p, sing (48000.0, 1.3, [] (double t) { return 48.0 + 3.0 * t; })).audio, 48000.0, 0.5, 1.1) - 43.0f) < 0.1f, "modo Robot: una sola nota");

    // Scenes: gapless and different.
    set (p, "tune_mode", 0.0f);
    const auto voice = sing (48000.0, 1.6, [] (double t) { return 52.0 + std::sin (4.0 * t); });
    for (int scene = 0; scene < 4; ++scene)
    {
        p.selectScene (scene);
        pump (p);
        const auto r = run (p, voice);
        std::printf ("  escena %c: %.1f dB, pico %.1f dB, CPU %.1f %%\n", 'A' + scene, db (r.rms), db (r.peak), r.cpu * 100.0);
        check (r.finite && r.rms > 0.01f, "la escena suena");
    }

    for (const double rate : { 44100.0, 88200.0, 192000.0 })
    {
        KumVoxAudioProcessor q;
        q.setRateAndBufferSizeDetails (rate, 64);
        q.prepareToPlay (rate, 64);
        set (q, "tune_retune", 0.0f);
        const auto r = run (q, sing (rate, 1.3, [] (double) { return 52.35; }), 64);
        check (r.finite && std::abs (pitchOf (r.audio, rate, 0.5, 1.1) - 52.0f) < 0.1f, "afina a " + juce::String (rate, 0) + " Hz");
    }
}

void testPresets()
{
    std::printf ("== Presets de fabrica\n");
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("kumvox_test_presets");
    folder.deleteRecursively();
    const auto files = factoryPresets (folder);
    const auto voice = sing (48000.0, 4.8, [] (double t) { return 50.0 + 3.0 * std::sin (1.3 * t) + 0.3 * std::sin (34.0 * t); });
    double sum = 0.0;
    for (float v : voice) sum += (double) v * v;
    const float inDb = db ((float) std::sqrt (sum / (double) voice.size()));
    std::printf ("  entrada %.1f dB rms\n", inDb);
    KumVoxAudioProcessor p;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    set (p, "tune_key", 9.0f);
    set (p, "tune_scale", 2.0f);
    for (const auto& file : files)
    {
        const bool loaded = p.getPresets().load (file).wasOk();
        set (p, "limiter_on", 0.0f);
        p.selectScene (0);
        run (p, std::vector<float> (4800, 0.0f));
        pump (p);
        run (p, std::vector<float> (96000, 0.0f));
        // Presets on MIDI keys get a chord.
        const auto r = run (p, voice, 256, [] (int block, juce::MidiBuffer& midi)
        {
            if (block == 0) for (int n : { 45, 52, 57, 60 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
        });
        const juce::String name = file.getParentDirectory().getFileName() + "/" + file.getFileNameWithoutExtension();
        std::printf ("  %-34s %+5.1f dB  pico %5.1f dB  CPU %4.1f %%\n", name.toRawUTF8(), db (r.rms) - inDb, db (r.peak), r.cpu * 100.0);
        check (loaded && r.finite && std::abs (db (r.rms) - inDb) < 6.5f && r.peak < 1.6f, name + ": carga, suena y no se va de volumen");
        check ((int) get (p, "tune_key") == 9 && (int) get (p, "tune_scale") == 2, "y no toca el tono del tema");
    }
    folder.deleteRecursively();
}

void testEditor()
{
    std::printf ("== Interfaz\n");
    KumVoxAudioProcessor p;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    set (p, "tune_key", 9.0f);
    set (p, "tune_scale", 2.0f);
    set (p, "tune_retune", 4.0f);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* kum = dynamic_cast<KumVoxAudioProcessorEditor*> (editor.get());
    kum->setUiScale (1.0f, false);
    editor->setSize (1500, 880);
    kum->showTab (KumVoxAudioProcessorEditor::kVoiceTab);
    snapshot (*editor, "voz_vacia");

    const auto voice = sing (48000.0, 6.0, [] (double t)
    {
        const double melody[] { 52.0, 55.0, 57.0, 55.0, 60.0, 57.0, 52.0, 50.0 };
        const double x = t / 0.55;
        const int i = (int) x % 8;
        const double to = melody[(i + 1) % 8], mix = std::min (1.0, std::max (0.0, (x - std::floor (x) - 0.6) / 0.4));
        return melody[i] + (to - melody[i]) * mix + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t) + 0.25;
    });
    for (int i = 0; i + 256 <= (int) (4.6 * 48000.0); i += 256)
    {
        juce::AudioBuffer<float> buffer (2, 256);
        for (int ch = 0; ch < 2; ++ch) buffer.copyFrom (ch, 0, voice.data() + i, 256);
        juce::MidiBuffer midi;
        p.processBlock (buffer, midi);
        if (i % (256 * 20) == 0) pump (p, 20);
    }
    pump (p, 80);
    snapshot (*editor, "voz");
    kum->showTab (KumVoxAudioProcessorEditor::kGridTab);
    pump (p, 80);
    snapshot (*editor, "grid");

    // The panel of each new block.
    juce::Component* content = editor.get();
    for (auto* child : editor->getChildren())
        if (child->getNumChildComponents() > content->getNumChildComponents())
            content = child;
    for (auto* child : content->getChildren())
        if (auto* gridView = dynamic_cast<kumvox::GridView*> (child))
            for (const auto& node : p.getEngine().getModel().getNodes())
                if (auto store = p.getEngine().getStore (node.store); store != nullptr && node.kind == kumvox::NodeKind::Block)
                {
                    gridView->selectNode (node.id);
                    pump (p, 60);
                    snapshot (*editor, "grid_" + juce::String (kumvox::getBlockTypeInfo (store->getType()).id));
                }
    kum->showTab (KumVoxAudioProcessorEditor::kPresetsTab);
    pump (p, 80);
    snapshot (*editor, "presets");
    kum->showTab (KumVoxAudioProcessorEditor::kSettingsTab);
    pump (p, 80);
    snapshot (*editor, "settings");
    kum->showSimp (true);
    pump (p, 200);
    snapshot (*editor, "simp");
    kum->showField (true);
    pump (p, 300);
    snapshot (*editor, "campo");
    kum->showField (false);
    kum->showAbout (true);
    pump (p, 80);
    snapshot (*editor, "about");
    kum->showAbout (false);
    kum->showTab (KumVoxAudioProcessorEditor::kVoiceTab);
    editor->setSize (1380, 840);
    pump (p, 80);
    snapshot (*editor, "voz_chica");
    check (true, "capturas en " KUMVOX_SNAPSHOT_DIR);
}

void renderPresets (const juce::File& input, const juce::File& outFolder)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (input));
    if (reader == nullptr) { std::printf ("no se pudo leer %s\n", input.getFullPathName().toRawUTF8()); return; }
    juce::AudioBuffer<float> source (2, (int) reader->lengthInSamples);
    reader->read (&source, 0, source.getNumSamples(), 0, true, true);
    std::vector<float> in (source.getReadPointer (0), source.getReadPointer (0) + source.getNumSamples());
    in.resize (in.size() + (size_t) (reader->sampleRate * 2.0));
    outFolder.createDirectory();
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("kumvox_render_presets");
    folder.deleteRecursively();
    for (const auto& file : factoryPresets (folder))
    {
        KumVoxAudioProcessor p;
        p.setRateAndBufferSizeDetails (reader->sampleRate, 256);
        p.prepareToPlay (reader->sampleRate, 256);
        set (p, "tune_key", 9.0f);
        set (p, "tune_scale", 2.0f);
        p.getPresets().load (file);
        run (p, std::vector<float> (4800, 0.0f));
        pump (p);
        run (p, std::vector<float> (48000, 0.0f));
        const auto r = run (p, in);
        const auto out = outFolder.getChildFile (file.getParentDirectory().getFileName() + " - " + file.getFileNameWithoutExtension() + ".wav");
        out.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> writer (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (out), reader->sampleRate, 2, 24, {}, 0));
        writer->writeFromAudioSampleBuffer (r.audio, 0, r.audio.getNumSamples());
    }
    folder.deleteRecursively();
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc > 3 && juce::String (argv[1]) == "--render")
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        renderPresets (cwd.getChildFile (juce::String (argv[2])), cwd.getChildFile (juce::String (argv[3])));
        return 0;
    }
    testBlocks();
    testHarmony();
    testPlugin();
    testPresets();
    testEditor();
    std::printf (failures == 0 ? "\nTodo bien\n" : "\n%d fallas\n", failures);
    return failures == 0 ? 0 : 1;
}
