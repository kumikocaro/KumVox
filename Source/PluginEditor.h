#pragma once

#include "PluginProcessor.h"
#include "UI/BlockPanel.h"
#include "UI/EditorSections.h"
#include "UI/AboutView.h"
#include "UI/FieldView.h"
#include "UI/SimpView.h"
#include "UI/GridView.h"
#include "UI/KumVoxLookAndFeel.h"
#include "UI/PresetBrowser.h"
#include "UI/SampleEditorView.h"
#include "UI/Tone3000Picker.h"
#include "UI/SettingsView.h"
#include "UI/VoiceView.h"

#include <juce_audio_processors/juce_audio_processors.h>

/**
    Main window:
      header (logo, tabs, stats)
      sidebar (note, input, gate, autotune) | preset bar + centre + scene bar
      VOZ:  pitch drawing, notes, every control of the autotune
      GRID: the chain of effects, block palette, selected block

    UI scale: every child lives in `content`, laid out at the logical size
    (editor size / scale) and drawn through an AffineTransform, so the whole
    interface can shrink for small screens (Windows laptops at 125-150 %
    display scaling) without a separate layout. The scale is chosen from the
    main menu or Ctrl/Cmd +/-/0, is remembered per user, and is reduced
    automatically on open when the window would not fit the screen.
*/
class KumVoxAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                         public juce::DragAndDropContainer,
                                         private juce::Timer
{
public:
    explicit KumVoxAudioProcessorEditor (KumVoxAudioProcessor&);
    ~KumVoxAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    float getUiScale() const noexcept { return uiScale; }
    /** remember = store as this user's preference (not for tests / automatic fitting). */
    void setUiScale (float newScale, bool remember = true);

    /** The CAMPO view: over everything under the header, on the same parameters. */
    void showField (bool shouldShow);
    kumvox::FieldView& getFieldView() noexcept { return fieldView; }
    /** The SIMP view: the grid's blocks and values, explained, in the same place. */
    void showSimp (bool shouldShow);
    kumvox::SimpView& getSimpView() noexcept { return simpView; }
    void showAbout (bool shouldShow);
    enum Tab { kVoiceTab, kGridTab, kPresetsTab, kSettingsTab };
    void showTab (int tab);
    kumvox::PitchCanvas& getPitchCanvas() noexcept { return pitchCanvas; }

    static constexpr int kDefaultWidth = 1500, kDefaultHeight = 880;   // logical size at 100 %
    static constexpr int kMinWidth = 1380, kMinHeight = 840;
    static constexpr int kMaxWidth = 2600, kMaxHeight = 1600;

private:
    struct Content final : public juce::Component
    {
        explicit Content (KumVoxAudioProcessorEditor& e) : owner (e) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }
        void resized() override                 { owner.layoutContent(); }
        KumVoxAudioProcessorEditor& owner;
    };

    void timerCallback() override;
    void paintContent (juce::Graphics&);
    void layoutContent();
    void applyScaleLimits();
    static float loadSavedScale();
    static void saveScale (float scale);
    static float fittingScale (float wanted);
    void showEqOverlay (std::shared_ptr<kumvox::ParamStore> eqStore);
    void showSampleOverlay (std::shared_ptr<kumvox::ParamStore> samplerStore);
    void showToast (const juce::String& message);
    void showMainMenu (juce::Component& source);
    void browseTone3000 (std::shared_ptr<kumvox::ParamStore> ampStore, juce::Component& source);
    void downloadTone3000Model (const kumvox::t3k::Tone& tone, const kumvox::t3k::Model& model);
    void downloadTone3000Variant (std::shared_ptr<kumvox::ParamStore> ampStore, const kumvox::t3k::Tone& tone,
                                  const kumvox::t3k::Model& variant);
    void loadPreset (const juce::File& file);
    void loadSimpPreset (int preset);
    void saveCurrentPreset();
    void setParameter (const juce::String& id, float value);
    int groupOfSelectedBlock() const;
    unsigned noteMask() const;

    juce::SharedResourcePointer<kumvox::KumVoxLookAndFeel> lookAndFeel;   // must outlive every child
    KumVoxAudioProcessor& kumProcessor;
    kumvox::GridEngine& engine;

    Content content { *this };
    float uiScale = 1.0f;

    kumvox::HeaderBar header;
    kumvox::Sidebar sidebar;
    kumvox::PresetBar presetBar;
    kumvox::SceneBar sceneBar;
    kumvox::GridView grid;
    kumvox::BlockPalette palette;
    kumvox::BlockPanel panel;
    kumvox::PitchCanvas pitchCanvas;    // VOZ: these three sit where grid, palette and panel sit
    kumvox::NoteStrip noteStrip;
    kumvox::TunePanel tunePanel;
    std::unique_ptr<kumvox::EqView> eqOverlay;   // large graphic EQ over the centre column
    std::unique_ptr<kumvox::SampleEditorView> sampleOverlay;   // the Sampler's sound, same place
    kumvox::SettingsView settings;
    kumvox::PresetBrowser presetBrowser;
    kumvox::FieldView fieldView;
    kumvox::SimpView simpView;
    kumvox::AboutView aboutView;
    kumvox::Tone3000Picker tone3000Picker;
    std::weak_ptr<kumvox::ParamStore> tone3000Target;   // amp block the picked model goes to
    juce::Array<kumvox::t3k::Model> tone3000Variants;   // all models of the tone being downloaded
    juce::Label toast;
    juce::TooltipWindow tooltips { this, 700 };

    juce::Rectangle<int> centreCard, centreColumn;
    int shownModelVersion = -1;
    int activeTab = 0;
    juce::uint32 toastUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KumVoxAudioProcessorEditor)
};
