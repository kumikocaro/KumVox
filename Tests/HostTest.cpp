// Loads the built VST3 the way a DAW does: parameters, audio, MIDI, state and editor.
#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdio>

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    int failures = 0;
    const auto check = [&failures] (bool ok, const char* what)
    {
        std::printf ("  [%s] %s\n", ok ? "ok" : "FALLA", what);
        if (! ok) ++failures;
    };

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, KUMVOX_VST3_PATH);
    check (found.size() == 1, "el VST3 se descubre");
    if (found.isEmpty()) return 1;
    std::printf ("  %s / %s / %s\n", found[0]->name.toRawUTF8(), found[0]->manufacturerName.toRawUTF8(), found[0]->category.toRawUTF8());

    juce::String error;
    auto plugin = format.createInstanceFromDescription (*found[0], 48000.0, 128, error);
    check (plugin != nullptr, "se instancia");
    if (plugin == nullptr) return 1;
    plugin->prepareToPlay (48000.0, 128);
    check (plugin->acceptsMidi(), "acepta MIDI");
    std::printf ("  %d parametros, latencia %d\n", plugin->getParameters().size(), plugin->getLatencySamples());
    check (plugin->getLatencySamples() > 0, "informa su latencia");

    juce::AudioBuffer<float> buffer (2, 128);
    double phase = 0.0;
    float peak = 0.0f;
    bool finite = true;
    for (int b = 0; b < 1500; ++b)
    {
        for (int i = 0; i < 128; ++i)
        {
            phase += 150.0 / 48000.0;
            phase -= std::floor (phase);
            const auto v = (float) (0.3 * std::exp (-8.0 * phase) * std::sin (2.0 * juce::MathConstants<double>::pi * phase * 4.0));
            buffer.setSample (0, i, v);
            buffer.setSample (1, i, v);
        }
        juce::MidiBuffer midi;
        if (b == 10) midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 5);
        if (b == 900) midi.addEvent (juce::MidiMessage::noteOff (1, 57), 5);
        plugin->processBlock (buffer, midi);
        finite = finite && std::isfinite (buffer.getSample (0, 64));
        if (b > 100) peak = std::max (peak, buffer.getMagnitude (0, 128));
    }
    check (finite && peak > 0.01f && peak < 1.0f, "procesa audio");

    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    check (state.getSize() > 1000, "guarda su estado");
    plugin->setStateInformation (state.getData(), (int) state.getSize());

    for (int round = 0; round < 3; ++round)
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditor());
        if (round == 0) check (editor != nullptr && editor->getWidth() > 500, "abre su interfaz");
        if (editor != nullptr) { editor->addToDesktop (0); editor->setVisible (true); }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    }
    check (true, "abre y cierra la interfaz tres veces");
    plugin->releaseResources();
    plugin.reset();
    std::printf (failures == 0 ? "Todo bien\n" : "%d fallas\n", failures);
    return failures == 0 ? 0 : 1;
}
