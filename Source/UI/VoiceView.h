#pragma once

#include "Widgets.h"
#include "../Voice/VoiceTuner.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>
#include <vector>

namespace kumvox
{
/** The VOZ page's drawing: what is sung (ink) and what comes out (red) over the notes allowed,
    with the keyboard on the left. Sits where the grid sits. */
class PitchCanvas final : public juce::Component,
                          public juce::SettableTooltipClient
{
public:
    PitchCanvas();

    std::function<bool (VoiceTuner::TracePoint&)> popPoint;
    std::function<unsigned()> maskSource;
    std::function<void (int pitchClass)> onNoteToggled;

    /** Drains the trace and redraws; call at display rate. */
    void update();
    /** For snapshots: adds points by hand. */
    void addPoint (const VoiceTuner::TracePoint& point);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    static constexpr int kPoints = 800;
    static constexpr int kGutter = 64;
    static constexpr float kRows = 17.0f;
    float yOf (float midi) const noexcept;

    std::vector<VoiceTuner::TracePoint> points;   // ring
    int head = 0;
    unsigned mask = 0xfffu;
    float centre = 54.0f, centreTarget = 54.0f;
    juce::uint32 lastVoiced = 0;
    VoiceTuner::TracePoint latest;
    juce::Image texture;
};

/** Key, scale and the twelve notes; sits where the block palette sits. */
class NoteStrip final : public juce::Component
{
public:
    explicit NoteStrip (juce::AudioProcessorValueTreeState& parameters);

    std::function<void (int pitchClass)> onNoteToggled;
    void update (unsigned mask, int singing);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Key final : public juce::Button
    {
        Key (int pitchClass, const juce::String& name) : juce::Button (name), note (pitchClass) {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        int note;
        bool allowed = true, singing = false;
    };
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::vector<std::unique_ptr<Key>> keys;
    juce::ComboBox keyBox, scaleBox;
    std::unique_ptr<ComboAttachment> keyAttachment, scaleAttachment;
};

/** Every control of the autotune, in cards; sits where the block panel sits. */
class TunePanel final : public juce::Component
{
public:
    explicit TunePanel (juce::AudioProcessorValueTreeState& parameters);
    ~TunePanel() override;

    LevelMeter& getOutputMeter() noexcept { return outputMeter; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::String caption;
        juce::Rectangle<int> cell;
        int card = 0;
    };
    struct Choice
    {
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
        juce::String caption;
        juce::Rectangle<int> cell;
    };
    struct Card { juce::String title; juce::Rectangle<int> area; int knobs = 0; };

    void addKnob (int card, const char* id, const char* caption, const char* tooltip);
    void addChoice (const char* id, const char* caption, const char* tooltip);

    juce::AudioProcessorValueTreeState& state;
    std::vector<Card> cards;
    std::vector<Knob> knobs;
    std::vector<Choice> choices;
    juce::TextButton limiterButton { "LIMITER" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> limiterAttachment;
    juce::Rectangle<int> choiceCard, meterCard;
    LevelMeter outputMeter { 2, true };
};
} // namespace kumvox
