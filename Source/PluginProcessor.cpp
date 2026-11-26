#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::String kInputGainId     { "input_gain" };
    const juce::String kOutputGainId    { "output_gain" };
    const juce::String kSceneId         { "scene" };
    const juce::String kGateOnId        { "gate_on" };
    const juce::String kGateThresholdId { "gate_threshold" };
    const juce::String kGateReleaseId   { "gate_release" };
    const juce::String kGateModeId      { "gate_mode" };
    const juce::String kMidiOutOnId     { "midi_out_on" };
    const juce::String kMidiChannelId   { "midi_out_channel" };
    const juce::String kMidiThresholdId { "midi_out_threshold" };
    const juce::String kMidiBendId      { "midi_out_bend" };
    const juce::String kMidiTransposeId { "midi_out_transpose" };
    const juce::String kMidiPcId        { "midi_pc_scenes" };
    const juce::String kDetectSensId    { "detect_sensitivity" };
    const juce::String kMidiCcId        { "midi_cc_macros" };
    constexpr int kBendRanges[] = { 0, 2, 12, 24 };
    constexpr int kSceneCcFirst = 20;   // CC 20-23 -> scenes A-D
    const juce::Identifier kStateTag    { "KumVoxState" };

    juce::String noteId (int pitchClass) { return "note_" + juce::String (pitchClass); }
    juce::String macroId (int index) { return "macro_" + juce::String (index + 1); }

    void applySmoothedGain (juce::AudioBuffer<float>& buffer, int numChannels, juce::SmoothedValue<float>& gain)
    {
        const int numSamples = buffer.getNumSamples();
        if (! gain.isSmoothing())
        {
            const float g = gain.getTargetValue();
            if (! juce::exactlyEqual (g, 1.0f))
                for (int ch = 0; ch < numChannels; ++ch)
                    buffer.applyGain (ch, 0, numSamples, g);
            return;
        }

        auto* const* data = buffer.getArrayOfWritePointers();
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = gain.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
                data[ch][i] *= g;
        }
    }

    /** Runs a stereo DSPBlock over a host block of any size (blocks accept <= maxBlock). */
    void processChunked (kumvox::DSPBlock& block, float* left, float* right, int numSamples, int maxBlock) noexcept
    {
        for (int offset = 0; offset < numSamples; offset += maxBlock)
            block.process (left + offset, right + offset, std::min (maxBlock, numSamples - offset));
    }
} // namespace

KumVoxAudioProcessor::KumVoxAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "PARAMS", createParameterLayout())
{
    inputGainDb    = parameters.getRawParameterValue (kInputGainId);
    outputGainDb   = parameters.getRawParameterValue (kOutputGainId);
    sceneIndex     = parameters.getRawParameterValue (kSceneId);
    for (int i = 0; i < kumvox::kNumMacros; ++i)
        macroValues[(size_t) i] = parameters.getRawParameterValue (macroId (i));
    gateOn         = parameters.getRawParameterValue (kGateOnId);
    gateThreshold  = parameters.getRawParameterValue (kGateThresholdId);
    gateRelease    = parameters.getRawParameterValue (kGateReleaseId);
    gateMode       = parameters.getRawParameterValue (kGateModeId);
    limiterOn      = parameters.getRawParameterValue ("limiter_on");
    for (const auto& [id, slot] : { std::pair { "tune_on", &tune.on }, std::pair { "tune_mode", &tune.mode }, std::pair { "tune_key", &tune.key }, std::pair { "tune_scale", &tune.scale },
                                    std::pair { "tune_retune", &tune.retune }, std::pair { "tune_amount", &tune.amount }, std::pair { "tune_humanize", &tune.humanize },
                                    std::pair { "tune_flex", &tune.flex }, std::pair { "tune_nerve", &tune.nerve }, std::pair { "tune_glide", &tune.glide },
                                    std::pair { "tune_vib_depth", &tune.vibDepth }, std::pair { "tune_vib_rate", &tune.vibRate }, std::pair { "tune_vib_delay", &tune.vibDelay },
                                    std::pair { "tune_transpose", &tune.transpose }, std::pair { "tune_detune", &tune.detune }, std::pair { "tune_formant", &tune.formant },
                                    std::pair { "tune_follow", &tune.follow }, std::pair { "tune_mix", &tune.mix }, std::pair { "tune_robot_note", &tune.robotNote },
                                    std::pair { "tune_range", &tune.range }, std::pair { "tune_latency", &tune.latency }, std::pair { "tune_a4", &tune.a4 } })
        *slot = parameters.getRawParameterValue (id);
    for (int n = 0; n < 12; ++n)
        tune.notes[(size_t) n] = parameters.getRawParameterValue (noteId (n));
    midiOutOn        = parameters.getRawParameterValue (kMidiOutOnId);
    midiOutChannel   = parameters.getRawParameterValue (kMidiChannelId);
    midiOutThreshold = parameters.getRawParameterValue (kMidiThresholdId);
    detectSensitivity = parameters.getRawParameterValue (kDetectSensId);
    midiOutBendRange = parameters.getRawParameterValue (kMidiBendId);
    midiOutTranspose = parameters.getRawParameterValue (kMidiTransposeId);
    midiPcScenes     = parameters.getRawParameterValue (kMidiPcId);
    midiCcMacros     = parameters.getRawParameterValue (kMidiCcId);

    engine.setVoiceBus (&tuner.getBus());
    field.getEngine().setVoiceBus (&tuner.getBus());
    for (const auto* id : { "tune_key", "tune_scale" })
        parameters.addParameterListener (id, this);
    engine.loadDefaultPreset();
    startTimerHz (20);
}

KumVoxAudioProcessor::~KumVoxAudioProcessor()
{
    stopTimer();
    for (const auto* id : { "tune_key", "tune_scale" })
        parameters.removeParameterListener (id, this);
}

juce::AudioProcessorValueTreeState::ParameterLayout KumVoxAudioProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const NormalisableRange<float> gainRange { -24.0f, 24.0f, 0.1f };
    const auto dB = AudioParameterFloatAttributes().withLabel ("dB");

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kInputGainId, 1 }, "Input Gain", gainRange, 0.0f, dB));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kOutputGainId, 1 }, "Output Gain", gainRange, 0.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { kSceneId, 1 }, "Scene", StringArray { "A", "B", "C", "D" }, 0));

    for (int i = 0; i < kumvox::kNumMacros; ++i)
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { macroId (i), 1 }, "Macro " + String (i + 1),
                                                           NormalisableRange<float> { 0.0f, 1.0f }, 0.0f));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { kGateOnId, 1 }, "Gate", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kGateThresholdId, 1 }, "Gate Threshold",
                                                       NormalisableRange<float> { -90.0f, 0.0f, 0.5f }, -60.0f, dB));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kGateReleaseId, 1 }, "Gate Release",
                                                       NormalisableRange<float> { 5.0f, 1000.0f, 1.0f, 0.4f }, 120.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms")));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { kGateModeId, 1 }, "Gate Mode",
                                                        StringArray { juce::CharPointer_UTF8 ("Cl\xc3\xa1sico"), "Avanzado" }, 0));

    // Autotune
    const auto utf8 = [] (const char* text) { return String (CharPointer_UTF8 (text)); };
    const auto addFloat = [&layout] (const char* id, const String& name, NormalisableRange<float> range, float initial, const char* unit)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, initial, AudioParameterFloatAttributes().withLabel (unit)));
    };
    const NormalisableRange<float> percent { 0.0f, 100.0f, 0.1f };
    StringArray scales, keys;
    for (const auto& scale : kumvox::kScales) scales.add (utf8 (scale.name));
    scales.add ("A mano");
    for (const auto* note : kumvox::kNoteNames) keys.add (note);

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "tune_on", 1 }, "Autotune", true));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "tune_mode", 1 }, "Tune Mode", StringArray { "Escala", "MIDI", "Robot" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "tune_key", 1 }, "Tune Key", keys, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "tune_scale", 1 }, "Tune Scale", scales, 0));
    for (int n = 0; n < 12; ++n)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { noteId (n), 1 }, "Note " + keys[n], true));
    addFloat ("tune_retune",    "Retune Speed",     { 0.0f, 400.0f, 0.1f, 0.4f }, 25.0f, "ms");
    addFloat ("tune_amount",    "Tune Amount",      percent, 100.0f, "%");
    addFloat ("tune_humanize",  "Tune Humanize",    percent, 0.0f, "%");
    addFloat ("tune_flex",      "Tune Flex",        percent, 0.0f, "%");
    addFloat ("tune_nerve",     "Tune Nerve",       percent, 30.0f, "%");
    addFloat ("tune_glide",     "Tune Glide",       { 0.0f, 500.0f, 0.1f, 0.4f }, 0.0f, "ms");
    addFloat ("tune_vib_depth", "Vibrato Depth",    { 0.0f, 200.0f, 0.1f }, 0.0f, "ct");
    addFloat ("tune_vib_rate",  "Vibrato Rate",     { 0.5f, 12.0f, 0.01f }, 5.5f, "Hz");
    addFloat ("tune_vib_delay", "Vibrato Delay",    { 0.0f, 1500.0f, 1.0f, 0.5f }, 300.0f, "ms");
    addFloat ("tune_transpose", "Voice Transpose",  { -24.0f, 24.0f, 1.0f }, 0.0f, "st");
    addFloat ("tune_detune",    "Voice Detune",     { -100.0f, 100.0f, 0.1f }, 0.0f, "ct");
    addFloat ("tune_formant",   "Formant",          { -12.0f, 12.0f, 0.01f }, 0.0f, "st");
    addFloat ("tune_follow",    "Formant Follow",   percent, 0.0f, "%");
    addFloat ("tune_mix",       "Tune Mix",         percent, 100.0f, "%");
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "tune_robot_note", 1 }, "Robot Note", 24, 72, 45));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "tune_range", 1 }, "Voice Range",
                                                        StringArray { "Bajo", utf8 ("Bar\xc3\xadtono / Tenor"), "Alto / Soprano" }, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "tune_latency", 1 }, "Tune Latency", StringArray { "En vivo", "Estudio" }, 0));
    addFloat ("tune_a4",        "A4",               { 415.0f, 466.0f, 0.1f }, 440.0f, "Hz");
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "limiter_on", 1 }, "Limiter", true));

    // MIDI
    StringArray channels;
    for (int c = 1; c <= 16; ++c) channels.add (String (c));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kDetectSensId, 1 }, "Note Detection Sensitivity",
                                                       NormalisableRange<float> { -12.0f, 24.0f, 0.5f }, 0.0f, dB));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { kMidiOutOnId, 1 }, "Voice MIDI Out", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { kMidiChannelId, 1 }, "MIDI Out Channel", channels, 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { kMidiThresholdId, 1 }, "MIDI Out Threshold",
                                                       NormalisableRange<float> { -70.0f, -15.0f, 0.5f }, -45.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { kMidiBendId, 1 }, "MIDI Out Bend Range",
                                                        StringArray { String ("Off"), String (CharPointer_UTF8 ("\xc2\xb1" "2")),
                                                                      String (CharPointer_UTF8 ("\xc2\xb1" "12")), String (CharPointer_UTF8 ("\xc2\xb1" "24")) }, 1));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { kMidiTransposeId, 1 }, "MIDI Out Transpose", -24, 24, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { kMidiPcId, 1 }, "MIDI PC Scenes", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { kMidiCcId, 1 }, "MIDI CC Macros", true));
    return layout;
}

bool KumVoxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    return out == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void KumVoxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    maxBlock = std::max (1, samplesPerBlock);
    engine.prepare (sampleRate, maxBlock);
    field.prepare (sampleRate, maxBlock);
    fieldBuffer.setSize (2, maxBlock);
    fieldFade.reset (sampleRate, 0.04);
    fieldFade.setCurrentAndTargetValue (fieldAudible.load() ? 1.0f : 0.0f);
    updateTunerConfiguration();
    tuner.prepare (sampleRate, maxBlock);
    limiter.prepare (sampleRate);
    inputGate.prepare (sampleRate, maxBlock);
    loadMeasurer.reset (sampleRate, maxBlock);
    midiTracker.prepare (sampleRate);
    midiMono.assign ((size_t) maxBlock, 0.0f);
    midiWasOn = false;

    inputGain.reset (sampleRate, 0.02);
    outputGain.reset (sampleRate, 0.02);
    inputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inputGainDb->load()));
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputGainDb->load()));

    setLatencySamples (totalLatency());
}

void KumVoxAudioProcessor::storePeak (std::atomic<float>& slot, const float* data, int numSamples) noexcept
{
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        peak = std::max (peak, std::abs (data[i]));

    float previous = slot.load (std::memory_order_relaxed);
    while (peak > previous && ! slot.compare_exchange_weak (previous, peak, std::memory_order_relaxed)) {}
}

bool KumVoxAudioProcessor::isAudioRunning() const noexcept
{
    return juce::Time::getMillisecondCounter() - lastProcessTime.load (std::memory_order_relaxed) < 500;
}

void KumVoxAudioProcessor::handleMidiInput (const juce::MidiBuffer& midi, int& sceneFromMidi) noexcept
{
    const bool pcScenes = midiPcScenes->load (std::memory_order_relaxed) > 0.5f;
    const bool ccMacros = midiCcMacros->load (std::memory_order_relaxed) > 0.5f;

    for (const auto metadata : midi)
    {
        const auto m = metadata.getMessage();
        // Keys: the tuner's MIDI mode, the harmony and the vocoder.
        if (m.isNoteOn())                                      tuner.noteOn (m.getNoteNumber());
        else if (m.isNoteOff())                                tuner.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff())       tuner.allNotesOff();
        if (m.getRawDataSize() <= 3 && ! m.isMidiClock() && ! m.isActiveSense())
        {
            const auto* d = m.getRawData();
            const int size = m.getRawDataSize();
            lastMidiIn.store ((juce::uint32) d[0] << 16 | (juce::uint32) (size > 1 ? d[1] : 0) << 8 | (juce::uint32) (size > 2 ? d[2] : 0),
                              std::memory_order_relaxed);
            midiInCount.fetch_add (1, std::memory_order_relaxed);
        }

        // Program Change 1-4 (0-3 on the wire) selects scene A-D.
        // CC 20-23 (value > 0) does too, for controllers or hosts that only pass CCs.
        if (pcScenes && m.isProgramChange() && m.getProgramChangeNumber() < kumvox::kNumScenes)
            sceneFromMidi = m.getProgramChangeNumber();

        // VST3 has no Program Change events: the host sends them as the kCtrlProgramChange
        // controller, which JUCE's wrapper hands over as CC 127 with the program as its value.
        if (pcScenes && wrapperType == wrapperType_VST3 && m.isController() && m.getControllerNumber() == 127
            && m.getControllerValue() < kumvox::kNumScenes)
            sceneFromMidi = m.getControllerValue();
        if (pcScenes && m.isController() && m.getControllerNumber() >= kSceneCcFirst
            && m.getControllerNumber() < kSceneCcFirst + kumvox::kNumScenes && m.getControllerValue() > 0)
            sceneFromMidi = m.getControllerNumber() - kSceneCcFirst;

        // Expression (CC 11) and foot controller (CC 4) -> Macro 1; mod wheel CC 1 -> Macro 2; CC 2 -> Macro 3.
        if (ccMacros && m.isController())
        {
            const float v = (float) m.getControllerValue() / 127.0f;
            switch (m.getControllerNumber())
            {
                case 11: case 4: ccMacro[0] = v; break;
                case 1:          ccMacro[1] = v; break;
                case 2:          ccMacro[2] = v; break;
                default: break;
            }
        }
    }
}

void KumVoxAudioProcessor::generateVoiceMidi (const float* left, const float* right, int numSamples, juce::MidiBuffer& out) noexcept
{
    const bool on = midiOutOn->load (std::memory_order_relaxed) > 0.5f;
    const int channel = juce::jlimit (1, 16, (int) midiOutChannel->load (std::memory_order_relaxed) + 1);

    voiceMidi.beginBlock();
    if (! on || channel != midiChannel)
        voiceMidi.allNotesOff (0);   // disabled, or the channel changed while a note was sounding

    auto emit = [&] (int ch)
    {
        for (int k = 0; k < voiceMidi.getNumEvents(); ++k)
        {
            const auto& e = voiceMidi.getEvent (k);
            using T = kumvox::GuitarToMidi::Event::Type;
            if (e.type == T::NoteOn)       out.addEvent (juce::MidiMessage::noteOn (ch, e.note, (juce::uint8) e.velocity), e.sampleOffset);
            else if (e.type == T::NoteOff) out.addEvent (juce::MidiMessage::noteOff (ch, e.note), e.sampleOffset);
            else                           out.addEvent (juce::MidiMessage::pitchWheel (ch, e.bend), e.sampleOffset);
        }
    };
    emit (midiChannel);   // note-offs go out on the channel the note started on
    midiChannel = channel;

    if (! on)
    {
        midiWasOn = false;
        midiOutNote.store (-1, std::memory_order_relaxed);
        return;
    }
    if (! midiWasOn)
        midiTracker.reset();
    midiWasOn = true;

    voiceMidi.setThresholdDb (midiOutThreshold->load (std::memory_order_relaxed));
    voiceMidi.setBendRange (kBendRanges[juce::jlimit (0, 3, (int) midiOutBendRange->load (std::memory_order_relaxed))]);
    voiceMidi.setTranspose ((int) midiOutTranspose->load (std::memory_order_relaxed));

    const float detection = juce::Decibels::decibelsToGain (detectSensitivity->load (std::memory_order_relaxed));
    for (int offset = 0; offset < numSamples; offset += maxBlock)
    {
        const int n = std::min (maxBlock, numSamples - offset);
        for (int i = 0; i < n; ++i)
            midiMono[(size_t) i] = 0.5f * (left[offset + i] + right[offset + i]) * detection;
        voiceMidi.beginBlock();
        midiTracker.process (midiMono.data(), n, [&] (int i, const kumvox::RealtimePitchTracker::Estimate& e)
        {
            voiceMidi.onEstimate (offset + i, e);
        });
        emit (channel);
    }

    midiOutNote.store (voiceMidi.getActiveNote(), std::memory_order_relaxed);
    midiOutBend.store (voiceMidi.getBendSemitones(), std::memory_order_relaxed);
    for (int k = 0; k < voiceMidi.getNumEvents(); ++k)
        if (voiceMidi.getEvent (k).type == kumvox::GuitarToMidi::Event::Type::NoteOn)
            midiOutVelocity.store (voiceMidi.getEvent (k).velocity, std::memory_order_relaxed);
}

float KumVoxAudioProcessor::takeDetectionPeak() noexcept
{
    return detectionPeak.exchange (0.0f) * juce::Decibels::decibelsToGain (detectSensitivity->load (std::memory_order_relaxed));
}

void KumVoxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const juce::AudioProcessLoadMeasurer::ScopedTimer loadTimer (loadMeasurer, numSamples);
    lastProcessTime.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    lastBlockSize.store (numSamples, std::memory_order_relaxed);

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();

    // MIDI in: control only (scenes / macros); the output carries our own notes.
    int sceneFromMidi = -1;
    handleMidiInput (midiMessages, sceneFromMidi);
    midiMessages.clear();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    inputGain.setTargetValue (juce::Decibels::decibelsToGain (inputGainDb->load (std::memory_order_relaxed)));
    applySmoothedGain (buffer, numIn, inputGain);

    // Everything after this point is stereo: a mono input feeds both sides.
    if (numIn == 1 && numOut >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

    float* left = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (numOut > 1 ? 1 : 0);
    storePeak (inputPeaks[0], left, numSamples);
    storePeak (inputPeaks[1], right, numSamples);
    storePeak (detectionPeak, left, numSamples);

    engine.setDetectionGain (juce::Decibels::decibelsToGain (detectSensitivity->load (std::memory_order_relaxed)));

    // Voice -> MIDI from the clean input (before gate / pitch / grid).
    generateVoiceMidi (left, right, numSamples, midiMessages);

    // Global input stage: gate, then the autotune (chunk by chunk with the grid below).
    inputGate.setBypassed (gateOn->load (std::memory_order_relaxed) < 0.5f);
    inputGate.setParam (kumvox::NoiseGateBlock::ThresholdDb, gateThreshold->load (std::memory_order_relaxed));
    inputGate.setParam (kumvox::NoiseGateBlock::ReleaseMs, gateRelease->load (std::memory_order_relaxed));
    inputGate.setParam (kumvox::NoiseGateBlock::Mode, gateMode->load (std::memory_order_relaxed));
    processChunked (inputGate, left, right, numSamples, maxBlock);
    tuner.setParameters (readTuneParameters());

    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm())
                engine.setTempo (*bpm);

    // Scene: a MIDI Program Change wins until the host parameter catches up (set from the timer).
    const int paramScene = (int) sceneIndex->load (std::memory_order_relaxed);
    if (paramScene != lastParamScene)
        midiSceneOverride = -1;   // the user / host picked a scene: it takes over
    lastParamScene = paramScene;
    if (sceneFromMidi >= 0)
    {
        midiSceneOverride = sceneFromMidi;
        pendingSceneFromMidi.store (sceneFromMidi, std::memory_order_relaxed);
    }
    engine.setRequestedScene (midiSceneOverride >= 0 ? midiSceneOverride : paramScene);

    // Macros: a MIDI CC wins until the host parameter moves again.
    for (size_t i = 0; i < (size_t) kumvox::kNumMacros; ++i)
    {
        const float paramValue = macroValues[i]->load (std::memory_order_relaxed);
        if (! juce::exactlyEqual (paramValue, lastMacroParam[i]))
            ccMacro[i] = -1.0f;
        lastMacroParam[i] = paramValue;
        engine.setMacroValue ((int) i, ccMacro[i] >= 0.0f ? ccMacro[i] : paramValue);
    }

    // Grid or CAMPO: only the one you hear runs, except during the crossfade between them.
    // The voice bus describes exactly one chunk, so the tuner and the grid advance together.
    const float detection = juce::Decibels::decibelsToGain (detectSensitivity->load (std::memory_order_relaxed));
    fieldFade.setTargetValue (fieldAudible.load (std::memory_order_relaxed) ? 1.0f : 0.0f);
    for (int offset = 0; offset < numSamples; offset += maxBlock)
    {
        const int n = std::min (maxBlock, numSamples - offset);
        float* chunk[2] { left + offset, right + offset };
        tuner.process (chunk[0], chunk[1], n);

        if (fieldFade.isSmoothing())
        {
            float* other[2] { fieldBuffer.getWritePointer (0), fieldBuffer.getWritePointer (1) };
            for (int ch = 0; ch < 2; ++ch)
                juce::FloatVectorOperations::copy (other[ch], chunk[ch], n);
            engine.process (chunk, 2, chunk, 2, n);
            field.process (other, 2, n, engine.getTempo(), detection);
            for (int i = 0; i < n; ++i)
            {
                const float mix = fieldFade.getNextValue();
                for (int ch = 0; ch < 2; ++ch)
                    chunk[ch][i] += (other[ch][i] - chunk[ch][i]) * mix;
            }
        }
        else if (fieldFade.getCurrentValue() > 0.5f)
            field.process (chunk, 2, n, engine.getTempo(), detection);
        else
            engine.process (chunk, 2, chunk, 2, n);
    }

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (outputGainDb->load (std::memory_order_relaxed)));
    applySmoothedGain (buffer, numOut, outputGain);

    limiter.process (left, right, numSamples, limiterOn->load (std::memory_order_relaxed) > 0.5f);

    storePeak (outputPeaks[0], buffer.getReadPointer (0), numSamples);
    storePeak (outputPeaks[1], buffer.getReadPointer (numOut > 1 ? 1 : 0), numSamples);
}

int KumVoxAudioProcessor::totalLatency() const noexcept
{
    return engine.getLatencySamples() + tuner.getLatencySamples();
}

void KumVoxAudioProcessor::updateTunerConfiguration() noexcept
{
    tuner.configure ((kumvox::VoiceRange) juce::jlimit (0, 2, (int) tune.range->load()), tune.latency->load() > 0.5f);
}

kumvox::VoiceTuner::Parameters KumVoxAudioProcessor::readTuneParameters() const noexcept
{
    const auto get = [] (const std::atomic<float>* value) { return value->load (std::memory_order_relaxed); };
    kumvox::VoiceTuner::Parameters p;
    p.on = get (tune.on) > 0.5f;
    p.mode = (kumvox::VoiceTuner::Mode) juce::jlimit (0, 2, (int) get (tune.mode));
    // The twelve notes are what counts; key and scale only write them.
    p.mask = 0;
    for (int n = 0; n < 12; ++n)
        if (get (tune.notes[(size_t) n]) > 0.5f)
            p.mask |= 1u << n;
    if (p.mask == 0)
        p.mask = 0xfffu;
    p.retuneMs = get (tune.retune);
    p.amount = get (tune.amount) * 0.01f;
    p.humanize = get (tune.humanize) * 0.01f;
    p.flex = get (tune.flex) * 0.01f;
    p.nerve = get (tune.nerve) * 0.01f;
    p.glideMs = get (tune.glide);
    p.vibratoDepth = get (tune.vibDepth) * 0.01f;
    p.vibratoHz = get (tune.vibRate);
    p.vibratoDelayMs = get (tune.vibDelay);
    p.transpose = get (tune.transpose) + get (tune.detune) * 0.01f;
    p.formant = get (tune.formant);
    p.formantFollow = get (tune.follow) * 0.01f;
    p.mix = get (tune.mix) * 0.01f;
    p.robotNote = get (tune.robotNote);
    p.a4 = get (tune.a4);
    return p;
}

void KumVoxAudioProcessor::parameterChanged (const juce::String&, float)
{
    // Any thread (a host automating the key): the notes follow from the timer, or at once
    // when the user is the one turning it.
    if (restoring.load())
        return;
    if (juce::MessageManager::existsAndIsCurrentThread())
        writeScaleToNotes();
    else
        scaleChanged.store (true);
}

void KumVoxAudioProcessor::writeScaleToNotes()
{
    const int scale = (int) tune.scale->load();
    if (scale >= (int) kumvox::kScales.size())
        return;   // by hand
    const auto mask = kumvox::rotateMask (kumvox::kScales[(size_t) scale].mask, juce::jlimit (0, 11, (int) tune.key->load()));
    for (int n = 0; n < 12; ++n)
        if (auto* param = parameters.getParameter (noteId (n)))
            if (const float wanted = (mask >> n & 1u) != 0 ? 1.0f : 0.0f; ! juce::approximatelyEqual (param->getValue(), wanted))
                param->setValueNotifyingHost (wanted);
}

void KumVoxAudioProcessor::toggleNote (int pitchClass)
{
    if (auto* param = parameters.getParameter (noteId (pitchClass)))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
        param->endChangeGesture();
    }
    if (auto* scale = parameters.getParameter ("tune_scale"))
        scale->setValueNotifyingHost (1.0f);   // "A mano"
}

void KumVoxAudioProcessor::selectScene (int index)
{
    if (auto* param = parameters.getParameter (kSceneId))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        param->endChangeGesture();
    }
}

void KumVoxAudioProcessor::setFieldActive (bool shouldBeActive)
{
    fieldRequested = shouldBeActive;
    if (shouldBeActive)
    {
        field.syncWithGrid();
        fieldDeadline = juce::Time::getMillisecondCounter() + 3000;
    }
    else if (fieldAudible.exchange (false))
    {
        engine.pushCommand ({ kumvox::EngineCommand::Type::ResetAllBlocks });   // no stale tails coming back
    }
}

void KumVoxAudioProcessor::timerCallback()
{
    engine.runMessageThreadTasks();
    field.runMessageThreadTasks();

    // Into the CAMPO once its chain has its models (the wait has a limit: a stopped host never loads).
    if (fieldRequested && ! fieldAudible.load() && (field.isChainReady() || juce::Time::getMillisecondCounter() > fieldDeadline))
    {
        field.resetAudio();
        fieldAudible.store (true);
    }

    // Reflect a MIDI Program Change in the host-visible scene parameter.
    if (const int scene = pendingSceneFromMidi.exchange (-1); scene >= 0)
        selectScene (scene);

    updateTunerConfiguration();
    if (const int latency = totalLatency(); latency != getLatencySamples())
        setLatencySamples (latency);
    if (scaleChanged.exchange (false))
        writeScaleToNotes();
}

juce::AudioProcessorEditor* KumVoxAudioProcessor::createEditor()
{
    return new KumVoxAudioProcessorEditor (*this);
}

void KumVoxAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state (kStateTag);
    state.appendChild (parameters.copyState(), nullptr);
    state.appendChild (engine.saveState(), nullptr);
    state.appendChild (field.saveState(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void KumVoxAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    const auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType (kStateTag))
        return;

    if (const auto params = state.getChildWithName (parameters.state.getType()); params.isValid())
    {
        // The saved notes win over the ones the saved scale would write.
        restoring.store (true);
        parameters.replaceState (params);
        restoring.store (false);
        scaleChanged.store (false);
    }

    engine.loadState (state.getChildWithName ("KumVoxGrid"));

    if (const auto fieldState = state.getChildWithName ("FieldSession"); fieldState.isValid())
        field.loadState (fieldState);
    setFieldActive ((bool) parameters.state.getProperty ("fieldViewOpen", false));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KumVoxAudioProcessor();
}
