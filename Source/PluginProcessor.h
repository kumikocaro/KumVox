#pragma once

#include "DSP/Dynamics/DynamicsBlocks.h"
#include "DSP/Midi/GuitarToMidi.h"
#include "Engine/GridEngine.h"
#include "Field/FieldSession.h"
#include "Presets/PresetManager.h"
#include "Tone3000/Tone3000.h"
#include "Core/OutputLimiter.h"
#include "Voice/Scales.h"
#include "Voice/VoiceTuner.h"

#include <juce_audio_processors/juce_audio_processors.h>

/**
    KumVox master processor.

    Signal flow:  input gain -> global gate -> autotune (VoiceTuner)
                  -> grid (GridEngine) -> output gain -> limiter -> out

    Host-facing parameters (APVTS): input/output gain, active scene (A-D), four macros
    (expression pedals), the gate and everything about the autotune, so it can be automated.
    The effects live in the GridEngine and are saved as part of the plugin state; they can
    read the analysed voice through the tuner's VoiceBus.
*/
class KumVoxAudioProcessor final : public juce::AudioProcessor,
                                   private juce::AudioProcessorValueTreeState::Listener,
                                   private juce::Timer
{
public:
    KumVoxAudioProcessor();
    ~KumVoxAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    kumvox::GridEngine& getEngine() noexcept { return engine; }
    kumvox::FieldSession& getField() noexcept { return field; }
    /** Sound from the CAMPO's chain instead of the grid's, crossfaded once its models are in. */
    void setFieldActive (bool shouldBeActive);
    kumvox::VoiceTuner& getTuner() noexcept { return tuner; }
    /** A key of the view's keyboard: allows or forbids the note and leaves the scale by hand. */
    void toggleNote (int pitchClass);
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    kumvox::PresetManager& getPresets() noexcept { return presets; }
    kumvox::t3k::Session& getTone3000() noexcept { return tone3000; }

    void selectScene (int sceneIndex);

    //== Editor telemetry (any thread) ===========================================
    /** Peak since the previous call (the editor polls and decays). */
    float takeInputPeak (int channel) noexcept  { return inputPeaks[(size_t) (channel & 1)].exchange (0.0f); }
    float takeOutputPeak (int channel) noexcept { return outputPeaks[(size_t) (channel & 1)].exchange (0.0f); }
    double getCpuLoad() const noexcept           { return loadMeasurer.getLoadAsProportion(); }
    int getCurrentBlockSize() const noexcept     { return lastBlockSize.load (std::memory_order_relaxed); }
    bool isAudioRunning() const noexcept;

    /** Voice -> MIDI activity for the UI: sounding note (-1 = none), velocity, bend. */
    int getMidiOutNote() const noexcept      { return midiOutNote.load (std::memory_order_relaxed); }
    int getMidiOutVelocity() const noexcept  { return midiOutVelocity.load (std::memory_order_relaxed); }
    float getMidiOutBend() const noexcept    { return midiOutBend.load (std::memory_order_relaxed); }

    /** MIDI control input for the UI: the last message received (status, data1, data2 packed,
        0 = none yet) and how many have arrived. */
    juce::uint32 getLastMidiIn() const noexcept   { return lastMidiIn.load (std::memory_order_relaxed); }
    juce::uint32 getMidiInCount() const noexcept  { return midiInCount.load (std::memory_order_relaxed); }
    /** What the note detectors hear since the last call: the input peak with the sensitivity (linear). */
    float takeDetectionPeak() noexcept;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;
    void parameterChanged (const juce::String& id, float value) override;
    void writeScaleToNotes();
    void updateTunerConfiguration() noexcept;
    int totalLatency() const noexcept;
    kumvox::VoiceTuner::Parameters readTuneParameters() const noexcept;
    static void storePeak (std::atomic<float>& slot, const float* data, int numSamples) noexcept;
    void handleMidiInput (const juce::MidiBuffer& midi, int& sceneFromMidi) noexcept;
    void generateVoiceMidi (const float* left, const float* right, int numSamples, juce::MidiBuffer& out) noexcept;

    kumvox::VoiceTuner tuner;   // before the engines: their blocks read its bus
    kumvox::GridEngine engine;
    kumvox::FieldSession field { engine };
    std::atomic<bool> fieldAudible { false };
    bool fieldRequested = false;
    juce::uint32 fieldDeadline = 0;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fieldFade;
    juce::AudioBuffer<float> fieldBuffer;
    kumvox::NoiseGateBlock inputGate { 1 };
    kumvox::OutputLimiter limiter;
    juce::AudioProcessorValueTreeState parameters;
    kumvox::PresetManager presets { engine, parameters };
    kumvox::t3k::Session tone3000;   // outlives the editor: a browser sign-in can finish after it closes

    std::atomic<float>* inputGainDb = nullptr;
    std::atomic<float>* outputGainDb = nullptr;
    std::atomic<float>* sceneIndex = nullptr;
    std::array<std::atomic<float>*, kumvox::kNumMacros> macroValues {};
    std::atomic<float>* gateOn = nullptr;
    std::atomic<float>* gateThreshold = nullptr;
    std::atomic<float>* detectSensitivity = nullptr;
    std::atomic<float>* gateRelease = nullptr;
    std::atomic<float>* gateMode = nullptr;
    std::atomic<float>* limiterOn = nullptr;
    struct TuneSlots
    {
        std::atomic<float> *on, *mode, *key, *scale, *retune, *amount, *humanize, *flex, *nerve, *glide, *vibDepth, *vibRate, *vibDelay,
                           *transpose, *detune, *formant, *follow, *mix, *robotNote, *range, *latency, *a4;
        std::array<std::atomic<float>*, 12> notes {};
    } tune {};
    std::atomic<bool> scaleChanged { false }, restoring { false };
    std::atomic<float>* midiOutOn = nullptr;
    std::atomic<float>* midiOutChannel = nullptr;
    std::atomic<float>* midiOutThreshold = nullptr;
    std::atomic<float>* midiOutBendRange = nullptr;
    std::atomic<float>* midiOutTranspose = nullptr;
    std::atomic<float>* midiPcScenes = nullptr;
    std::atomic<float>* midiCcMacros = nullptr;

    // Voice -> MIDI (audio thread)
    kumvox::RealtimePitchTracker midiTracker;
    kumvox::GuitarToMidi voiceMidi;
    std::vector<float> midiMono;
    bool midiWasOn = false;
    int midiChannel = 1;
    std::atomic<int> midiOutNote { -1 }, midiOutVelocity { 0 };
    std::atomic<float> midiOutBend { 0.0f };
    std::atomic<juce::uint32> lastMidiIn { 0 }, midiInCount { 0 };

    // MIDI control input (audio thread) -> parameters (message thread)
    int midiSceneOverride = -1, lastParamScene = -1;
    std::atomic<int> pendingSceneFromMidi { -1 };
    std::array<float, kumvox::kNumMacros> ccMacro { -1.0f, -1.0f, -1.0f, -1.0f }, lastMacroParam {};

    juce::SmoothedValue<float> inputGain, outputGain;
    int maxBlock = 512;

    juce::AudioProcessLoadMeasurer loadMeasurer;
    std::array<std::atomic<float>, 2> inputPeaks {}, outputPeaks {};
    std::atomic<float> detectionPeak { 0.0f };
    std::atomic<int> lastBlockSize { 0 };
    std::atomic<juce::uint32> lastProcessTime { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KumVoxAudioProcessor)
};
