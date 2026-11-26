#include "PluginEditor.h"
#include "UI/UserSettings.h"
#include "Presets/FactoryPresets.h"

KumVoxAudioProcessorEditor::KumVoxAudioProcessorEditor (KumVoxAudioProcessor& p)
    : AudioProcessorEditor (&p),
      kumProcessor (p),
      engine (p.getEngine()),
      sidebar (p.getParameters()),
      presetBar (p.getPresets()),
      grid (p.getEngine()),
      noteStrip (p.getParameters()),
      tunePanel (p.getParameters()),
      settings (p.getParameters()),
      presetBrowser (p.getPresets()),
      fieldView (p.getField()),
      simpView (p.getEngine(), p.getParameters())
{
    setLookAndFeel (&lookAndFeel.get());
    addAndMakeVisible (content);
    setWantsKeyboardFocus (true);

    header.onTabChanged = [this] (int tab) { showTab (tab); };
    header.onFieldClicked = [this] { showField (! fieldView.isVisible()); };
    header.onSimpClicked = [this] { showSimp (! simpView.isVisible()); };
    header.onAboutClicked = [this] { showAbout (! aboutView.isVisible()); };
    content.addAndMakeVisible (header);

    content.addAndMakeVisible (sidebar);

    sceneBar.onSceneSelected = [this] (int scene) { kumProcessor.selectScene (scene); };
    sceneBar.onNameEdited    = [this] (int scene, const juce::String& name) { engine.setSceneName (scene, name); };
    sceneBar.onStore         = [this]
    {
        engine.storeScene (engine.getActiveScene());
        showToast ("Escena " + juce::String::charToString ((juce::juce_wchar) ('A' + engine.getActiveScene())) + " guardada");
    };
    content.addAndMakeVisible (sceneBar);

    presetBar.onLoad    = [this] (const juce::File& file) { loadPreset (file); };
    presetBar.onSave    = [this] { saveCurrentPreset(); };
    presetBar.onShowAll = [this] { showTab (kPresetsTab); };
    presetBar.onUndo    = [this] { engine.undo(); };
    presetBar.onRedo    = [this] { engine.redo(); };
    presetBar.onMenu    = [this] (juce::Component& source) { showMainMenu (source); };
    content.addAndMakeVisible (presetBar);

    grid.onNodeSelected = [this] (kumvox::StoreId id) { panel.setStore (engine.getStore (id)); };
    grid.onError = [this] (const juce::String& message) { showToast ("Error: " + message); };
    content.addAndMakeVisible (grid);

    palette.onGroupClicked = [this] (int group, juce::Component& source)
    {
        const auto& types = kumvox::theme::paletteGroups()[(size_t) group].types;
        if (types.size() == 1)
            grid.insert (types.front(), grid.defaultInsertTarget(), false);
        else
            grid.showBlockMenu (group, grid.defaultInsertTarget(), source.getScreenBounds(), false);
    };
    palette.onAddClicked = [this] (juce::Component& source)
    {
        grid.showBlockMenu (-1, grid.defaultInsertTarget(), source.getScreenBounds(), true);
    };
    content.addAndMakeVisible (palette);

    panel.onRemove = [this] { grid.removeSelected(); };
    panel.onChangeType = [this] (kumvox::BlockType type) { grid.replaceSelected (type); };
    panel.onExpandEq = [this] (std::shared_ptr<kumvox::ParamStore> eqStore) { showEqOverlay (std::move (eqStore)); };
    panel.onEditSample = [this] (std::shared_ptr<kumvox::ParamStore> samplerStore) { showSampleOverlay (std::move (samplerStore)); };
    panel.onBrowseTone3000 = [this] (std::shared_ptr<kumvox::ParamStore> ampStore, juce::Component& source)
    {
        browseTone3000 (std::move (ampStore), source);
    };
    panel.onTone3000Variant = [this] (std::shared_ptr<kumvox::ParamStore> ampStore, const kumvox::t3k::Tone& tone,
                                      const kumvox::t3k::Model& variant)
    {
        downloadTone3000Variant (std::move (ampStore), tone, variant);
    };
    content.addAndMakeVisible (panel);

    pitchCanvas.popPoint   = [this] (kumvox::VoiceTuner::TracePoint& point) { return kumProcessor.getTuner().popTrace (point); };
    pitchCanvas.maskSource = [this] { return noteMask(); };
    pitchCanvas.onNoteToggled = noteStrip.onNoteToggled = [this] (int pitchClass) { kumProcessor.toggleNote (pitchClass); };
    for (juce::Component* c : { (juce::Component*) &pitchCanvas, (juce::Component*) &noteStrip, (juce::Component*) &tunePanel })
        content.addAndMakeVisible (c);
    settings.noteSource     = [this] { return kumProcessor.getMidiOutNote(); };
    settings.detectionPeakSource = [this] { return kumProcessor.takeDetectionPeak(); };
    settings.midiInSource   = [this] { return kumProcessor.getLastMidiIn(); };
    settings.midiInCountSource = [this] { return kumProcessor.getMidiInCount(); };
    settings.velocitySource = [this] { return kumProcessor.getMidiOutVelocity(); };
    settings.bendSource     = [this] { return kumProcessor.getMidiOutBend(); };
    content.addChildComponent (settings);
    presetBrowser.onMessage = [this] (const juce::String& message) { showToast (message); };
    presetBrowser.onLoaded  = [this] (const juce::String& name)
    {
        kumProcessor.selectScene (0);
        grid.selectNode (kumvox::kInvalidNode);
        showToast ("Preset \"" + name + "\" cargado");
    };
    content.addChildComponent (presetBrowser);
    fieldView.onMessage = [this] (const juce::String& message) { showToast (message); };
    content.addChildComponent (fieldView);
    simpView.onPresetChosen = [this] (int preset) { loadSimpPreset (preset); };
    simpView.presetNameSource = [this] { return kumProcessor.getPresets().getCurrentName(); };
    content.addChildComponent (simpView);
    aboutView.onClose = [this] { showAbout (false); };
    content.addChildComponent (aboutView);
    tone3000Picker.onChosen = [this] (const kumvox::t3k::Tone& tone, const kumvox::t3k::Model& model) { downloadTone3000Model (tone, model); };
    tone3000Picker.onClosed = [] { kumvox::t3k::log ("picker: canceled"); };
    content.addChildComponent (tone3000Picker);

    toast.setJustificationType (juce::Justification::centred);
    toast.setColour (juce::Label::backgroundColourId, kumvox::theme::panelRaised);
    toast.setColour (juce::Label::outlineColourId, kumvox::theme::border);
    toast.setFont (juce::FontOptions (15.0f));
    content.addChildComponent (toast);

    kumProcessor.getTuner().setTracing (true);
    showTab (kVoiceTab);

    // The view the player left open in this project.
    if ((bool) kumProcessor.getParameters().state.getProperty ("fieldViewOpen", false))
        showField (true);
    else if ((bool) kumProcessor.getParameters().state.getProperty ("simpViewOpen", false))
        showSimp (true);

    setResizable (true, true);
    uiScale = fittingScale (loadSavedScale());
    applyScaleLimits();
    setSize (juce::roundToInt (kDefaultWidth * uiScale), juce::roundToInt (kDefaultHeight * uiScale));
    startTimerHz (30);
}

KumVoxAudioProcessorEditor::~KumVoxAudioProcessorEditor()
{
    stopTimer();
    kumProcessor.getTuner().setTracing (false);
    setLookAndFeel (nullptr);
}

void KumVoxAudioProcessorEditor::showEqOverlay (std::shared_ptr<kumvox::ParamStore> eqStore)
{
    eqOverlay = std::make_unique<kumvox::EqView> (false);
    eqOverlay->setBlock (std::move (eqStore));
    eqOverlay->onClose = [this]
    {
        // Deferred: don't delete the view from inside its own button callback.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<KumVoxAudioProcessorEditor> (this)]
                                         { if (safe != nullptr) safe->eqOverlay.reset(); });
    };
    eqOverlay->setBounds (centreColumn);
    content.addAndMakeVisible (*eqOverlay);
    eqOverlay->toFront (false);
}

void KumVoxAudioProcessorEditor::showSampleOverlay (std::shared_ptr<kumvox::ParamStore> samplerStore)
{
    sampleOverlay = std::make_unique<kumvox::SampleEditorView> (std::move (samplerStore));
    sampleOverlay->onClose = [this]
    {
        // Deferred: don't delete the view from inside its own button callback.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<KumVoxAudioProcessorEditor> (this)]
                                         { if (safe != nullptr) safe->sampleOverlay.reset(); });
    };
    sampleOverlay->setBounds (centreColumn);
    content.addAndMakeVisible (*sampleOverlay);
    sampleOverlay->toFront (false);
}

void KumVoxAudioProcessorEditor::showField (bool shouldShow)
{
    if (shouldShow)
    {
        showSimp (false);
        aboutView.setVisible (false);
    }
    fieldView.setVisible (shouldShow);
    header.setViewButtons (shouldShow, simpView.isVisible());
    header.setActiveTab (shouldShow || simpView.isVisible() ? -1 : activeTab);
    kumProcessor.getParameters().state.setProperty ("fieldViewOpen", shouldShow, nullptr);
    kumProcessor.setFieldActive (shouldShow);
    if (shouldShow)
    {
        fieldView.toFront (true);
        toast.toFront (false);
    }
}

void KumVoxAudioProcessorEditor::showSimp (bool shouldShow)
{
    if (shouldShow)
    {
        if (fieldView.isVisible())
            showField (false);
        aboutView.setVisible (false);
    }
    simpView.setVisible (shouldShow);
    header.setViewButtons (fieldView.isVisible(), shouldShow);
    header.setActiveTab (shouldShow || fieldView.isVisible() ? -1 : activeTab);
    kumProcessor.getParameters().state.setProperty ("simpViewOpen", shouldShow, nullptr);
    if (shouldShow)
    {
        simpView.toFront (false);
        toast.toFront (false);
    }
}

void KumVoxAudioProcessorEditor::showAbout (bool shouldShow)
{
    aboutView.setVisible (shouldShow);
    if (shouldShow)
        aboutView.toFront (false);
}

void KumVoxAudioProcessorEditor::showTab (int tab)
{
    activeTab = tab;
    aboutView.setVisible (false);
    if (fieldView.isVisible())
        showField (false);
    if (simpView.isVisible())
        showSimp (false);
    header.setActiveTab (tab);
    const bool voice = tab == kVoiceTab, chain = tab == kGridTab;
    for (juce::Component* c : { (juce::Component*) &pitchCanvas, (juce::Component*) &noteStrip, (juce::Component*) &tunePanel })
        c->setVisible (voice);
    for (juce::Component* c : { (juce::Component*) &grid, (juce::Component*) &palette, (juce::Component*) &panel })
        c->setVisible (! voice);
    if (! chain)
    {
        eqOverlay.reset();
        sampleOverlay.reset();
    }
    settings.setVisible (tab == kSettingsTab);
    presetBrowser.setVisible (tab == kPresetsTab);
    if (tab == kSettingsTab) settings.toFront (false);
    if (tab == kPresetsTab)  presetBrowser.toFront (false);
    toast.toFront (false);
}

void KumVoxAudioProcessorEditor::showToast (const juce::String& message)
{
    toast.setText (message, juce::dontSendNotification);
    toast.setVisible (true);
    toast.toFront (false);
    toastUntil = juce::Time::getMillisecondCounter() + (message.startsWith ("Error") ? 7000u : 3500u);
}

void KumVoxAudioProcessorEditor::showMainMenu (juce::Component& source)
{
    juce::PopupMenu menu;
    menu.addItem (2, "Deshacer", engine.canUndo());
    menu.addItem (3, "Rehacer", engine.canRedo());
    menu.addSeparator();
    menu.addItem (4, "Reset DSP (limpiar colas y estados)");
    menu.addItem (5, "Cargar preset por defecto");
    menu.addItem (6, "Acerca de KumVox");
    menu.addSeparator();
    juce::PopupMenu sizes;
    for (int percent : { 60, 70, 80, 90, 100, 110, 125, 150 })
        sizes.addItem (100 + percent, juce::String (percent) + " %", true, juce::roundToInt (uiScale * 100.0f) == percent);
    sizes.addSeparator();
    sizes.addItem (99, "Ajustar a la pantalla");
    menu.addSubMenu (juce::CharPointer_UTF8 ("Tama\xc3\xb1o de la interfaz"), sizes);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&source),
                        [safe = juce::Component::SafePointer<KumVoxAudioProcessorEditor> (this)] (int result)
                        {
                            if (safe == nullptr) return;
                            switch (result)
                            {
                                case 2: safe->engine.undo(); break;
                                case 3: safe->engine.redo(); break;
                                case 4: safe->engine.pushCommand ({ kumvox::EngineCommand::Type::ResetAllBlocks, 0 }); break;
                                case 5: safe->engine.loadDefaultPreset(); safe->grid.selectNode (kumvox::kInvalidNode); break;
                                case 6: safe->showAbout (true); break;
                                case 99: safe->setUiScale (fittingScale (1.5f)); break;
                                default:
                                    if (result > 100)
                                        safe->setUiScale ((float) (result - 100) / 100.0f);
                                    break;
                            }
                        });
}

void KumVoxAudioProcessorEditor::browseTone3000 (std::shared_ptr<kumvox::ParamStore> ampStore, juce::Component&)
{
    tone3000Target = ampStore;
    tone3000Picker.setVisible (false);
    showToast (juce::String (juce::CharPointer_UTF8 ("Eleg\xc3\xad un tono en el navegador (TONE3000)\xe2\x80\xa6")));

    juce::Component::SafePointer<KumVoxAudioProcessorEditor> safe (this);
    kumProcessor.getTone3000().selectTone ([safe] (juce::Result result, const kumvox::t3k::Tone& tone,
                                                   const juce::Array<kumvox::t3k::Model>& models)
    {
        if (safe == nullptr)
        {
            kumvox::t3k::log ("editor closed before the tone arrived");
            return;
        }
        // The browser is in front: bring the host (and this window) back.
        juce::Process::makeForegroundProcess();
        if (auto* window = safe->getTopLevelComponent())
            window->toFront (true);

        if (result.failed())
        {
            if (result.getErrorMessage() != "cancelado")
                safe->showToast ("Error: " + result.getErrorMessage());
            return;
        }
        safe->tone3000Variants = models;
        if (models.size() == 1)
        {
            safe->downloadTone3000Model (tone, models.getFirst());
            return;
        }
        // Several captures in one tone: an in-window chooser (a PopupMenu of a
        // background window would close itself immediately).
        kumvox::t3k::log ("picker: " + juce::String (models.size()) + " models shown");
        safe->tone3000Picker.setBounds (safe->centreColumn);
        safe->tone3000Picker.show (tone, models);
    });
}

void KumVoxAudioProcessorEditor::downloadTone3000Model (const kumvox::t3k::Tone& tone, const kumvox::t3k::Model& model)
{
    kumvox::t3k::log ("picker: chose \"" + model.name + "\"");
    showToast ("Descargando \"" + model.name + "\"" + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")));
    juce::Component::SafePointer<KumVoxAudioProcessorEditor> safe (this);
    auto target = tone3000Target;
    kumProcessor.getTone3000().downloadModel (tone, tone3000Variants, model, [safe, target, tone] (juce::Result result, const juce::File& file)
    {
        if (safe == nullptr)
            return;
        if (result.failed())
        {
            safe->showToast ("Error: " + result.getErrorMessage());
            return;
        }
        auto locked = target.lock();
        auto* block = dynamic_cast<kumvox::DSPBlock*> (locked.get());
        const bool loaded = block != nullptr && block->loadFile (0, file.getFullPathName().toStdString());
        kumvox::t3k::log ("load into amp: " + juce::String (loaded ? "ok " : "FAILED ") + file.getFileName());
        if (! loaded)
        {
            safe->showToast ("Descargado en " + file.getParentDirectory().getFileName() + ", pero el bloque Amp ya no existe");
            return;
        }
        juce::String credit = tone.title;
        if (tone.creator.isNotEmpty()) credit << " de " << tone.creator;
        if (tone.license.isNotEmpty()) credit << " (" << tone.license.toUpperCase() << ")";
        safe->showToast ("Cargado: " + credit);
    });
}

void KumVoxAudioProcessorEditor::downloadTone3000Variant (std::shared_ptr<kumvox::ParamStore> ampStore, const kumvox::t3k::Tone& tone,
                                                          const kumvox::t3k::Model& variant)
{
    tone3000Target = ampStore;
    kumvox::t3k::log ("variant: \"" + variant.name + "\" of tone " + juce::String (tone.id));
    showToast ("Buscando la variante en TONE3000" + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")));

    // Fresh model URLs (they need the session token); the browser opens only if the session expired.
    juce::Component::SafePointer<KumVoxAudioProcessorEditor> safe (this);
    kumProcessor.getTone3000().openTone (tone.id, [safe, variant] (juce::Result result, const kumvox::t3k::Tone& fresh,
                                                                   const juce::Array<kumvox::t3k::Model>& models)
    {
        if (safe == nullptr)
            return;
        juce::Process::makeForegroundProcess();   // in case the browser had to confirm the session
        if (result.failed())
        {
            if (result.getErrorMessage() != "cancelado")
                safe->showToast ("Error: " + result.getErrorMessage());
            return;
        }
        safe->tone3000Variants = models;
        for (const auto& m : models)
            if (m.id == variant.id || (variant.id == 0 && m.name == variant.name))
            {
                safe->downloadTone3000Model (fresh, m);
                return;
            }
        safe->showToast ("Esa variante ya no existe en TONE3000");
    });
}

void KumVoxAudioProcessorEditor::loadPreset (const juce::File& file)
{
    const auto result = kumProcessor.getPresets().load (file);
    if (result.failed())
    {
        showToast ("Error: " + result.getErrorMessage());
        return;
    }
    kumProcessor.selectScene (0);
    grid.selectNode (kumvox::kInvalidNode);
    if (presetBrowser.isVisible())
        presetBrowser.refresh();
    showToast ("Preset \"" + kumProcessor.getPresets().getCurrentName() + "\" cargado");
}

void KumVoxAudioProcessorEditor::loadSimpPreset (int preset)
{
    using namespace kumvox::factorypresets;
    loadPreset (writeSimpPreset (kumvox::PresetManager::getDefaultFolder(), preset));
}

void KumVoxAudioProcessorEditor::saveCurrentPreset()
{
    auto& presets = kumProcessor.getPresets();
    const auto file = presets.getCurrentFile();
    if (! file.existsAsFile())
    {
        showTab (kPresetsTab);   // no preset yet: the save form
        showToast (juce::String (juce::CharPointer_UTF8 ("Escrib\xc3\xad un nombre y toc\xc3\xa1 Guardar preset")));
        return;
    }
    const auto info = kumvox::PresetManager::readInfo (file);
    const auto folder = presets.getFolder();
    const auto parent = file.getParentDirectory();
    const auto category = parent == folder ? juce::String() : parent.getRelativePathFrom (folder);
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Guardar preset",
                                                                 juce::String (juce::CharPointer_UTF8 ("\xc2\xbf")) + "Guardar los cambios en \"" + info.name + "\"?",
                                                                 "Guardar", "Cancelar", this);
    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<KumVoxAudioProcessorEditor> (this), info, category] (int r)
    {
        if (safe == nullptr || r != 1)
            return;
        const auto result = safe->kumProcessor.getPresets().save (info.name, info.author, category, info.comment);
        safe->showToast (result.wasOk() ? "Preset \"" + info.name + "\" guardado" : "Error: " + result.getErrorMessage());
        if (safe->presetBrowser.isVisible())
            safe->presetBrowser.refresh();
    });
}

void KumVoxAudioProcessorEditor::setParameter (const juce::String& id, float value)
{
    if (auto* param = kumProcessor.getParameters().getParameter (id))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (value));
        param->endChangeGesture();
    }
}

unsigned KumVoxAudioProcessorEditor::noteMask() const
{
    unsigned mask = 0;
    for (int n = 0; n < 12; ++n)
        if (kumProcessor.getParameters().getRawParameterValue ("note_" + juce::String (n))->load() > 0.5f)
            mask |= 1u << n;
    return mask;
}

int KumVoxAudioProcessorEditor::groupOfSelectedBlock() const
{
    const auto store = engine.getStore (panel.getStoreId());
    if (store == nullptr)
        return -1;
    const auto& groups = kumvox::theme::paletteGroups();
    for (int g = 0; g < (int) groups.size(); ++g)
        for (auto type : groups[(size_t) g].types)
            if (type == store->getType())
                return g;
    return -1;
}

void KumVoxAudioProcessorEditor::timerCallback()
{
    kumvox::EngineEvent event;
    while (engine.popEvent (event)) {}   // drained; state is read directly below

    header.setStats (kumProcessor.getCpuLoad(), kumProcessor.getSampleRate(), kumProcessor.getCurrentBlockSize(),
                     kumProcessor.isAudioRunning(), engine.getTempo());

    const auto voice = kumProcessor.getTuner().getLatest();
    sidebar.setVoice (voice);
    pitchCanvas.update();
    noteStrip.update (noteMask(), voice.voiced ? (int) std::lround (voice.output) : -1);
    sidebar.pushInputLevel (kumProcessor.takeInputPeak (0), kumProcessor.takeInputPeak (1));
    const float outLeft = kumProcessor.takeOutputPeak (0), outRight = kumProcessor.takeOutputPeak (1);
    panel.getOutputMeter().push (outLeft, outRight);
    tunePanel.getOutputMeter().push (outLeft, outRight);

    const int scene = engine.getActiveScene();
    sceneBar.setActiveScene (scene);
    sceneBar.setSceneName (engine.getSceneName (scene));
    presetBar.setUndoState (engine.canUndo(), engine.canRedo());
    presetBar.refresh();

    if (engine.getModelVersion() != shownModelVersion)
    {
        // Preset loaded, grid edited or undo: the selected store may no longer exist.
        shownModelVersion = engine.getModelVersion();
        const auto store = engine.getStore (panel.getStoreId());
        if (store == nullptr)
            grid.selectNode (kumvox::kInvalidNode);
        else
            panel.setStore (store);
    }

    // The large EQ closes if its block left the grid or another block got selected.
    if (eqOverlay != nullptr)
        if (const auto selected = engine.getStore (panel.getStoreId()); selected == nullptr || selected->getType() != kumvox::BlockType::ParametricEq)
            eqOverlay.reset();
    if (sampleOverlay != nullptr && sampleOverlay->getStoreId() != panel.getStoreId())
        sampleOverlay.reset();

    panel.refresh();
    grid.repaint();
    palette.setHighlightedGroup (groupOfSelectedBlock());

    if (toast.isVisible() && juce::Time::getMillisecondCounter() > toastUntil)
        toast.setVisible (false);
}

void KumVoxAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kumvox::theme::background);
}

void KumVoxAudioProcessorEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (kumvox::theme::background);
    kumvox::theme::drawCard (g, centreCard.toFloat());
}

void KumVoxAudioProcessorEditor::resized()
{
    // Logical size = window size / scale; the transform draws it back at window size.
    content.setTransform ({});
    content.setBounds (0, 0, juce::roundToInt ((float) getWidth() / uiScale), juce::roundToInt ((float) getHeight() / uiScale));
    content.setTransform (juce::AffineTransform::scale (uiScale));
}

//==============================================================================
namespace
{
    constexpr float kMinScale = 0.6f, kMaxScale = 1.5f;
    using kumvox::openUserSettings;
} // namespace

float KumVoxAudioProcessorEditor::loadSavedScale()
{
    return juce::jlimit (kMinScale, kMaxScale, (float) openUserSettings()->getDoubleValue ("uiScale", 1.0));
}

void KumVoxAudioProcessorEditor::saveScale (float scale)
{
    auto settings = openUserSettings();
    settings->setValue ("uiScale", (double) scale);
    settings->saveIfNeeded();
}

float KumVoxAudioProcessorEditor::fittingScale (float wanted)
{
    // Leave room for the host's window frame and the OS taskbar / menu bar.
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return juce::jlimit (kMinScale, kMaxScale, wanted);
    const auto area = display->userArea;
    const float fit = std::min (((float) area.getWidth() - 40.0f) / (float) kDefaultWidth,
                                ((float) area.getHeight() - 110.0f) / (float) kDefaultHeight);
    const float steps = std::floor (std::min (wanted, fit) * 20.0f) / 20.0f;   // 5 % steps
    return juce::jlimit (kMinScale, kMaxScale, steps);
}

void KumVoxAudioProcessorEditor::applyScaleLimits()
{
    setResizeLimits (juce::roundToInt (kMinWidth * uiScale), juce::roundToInt (kMinHeight * uiScale),
                     juce::roundToInt (kMaxWidth * uiScale), juce::roundToInt (kMaxHeight * uiScale));
}

void KumVoxAudioProcessorEditor::setUiScale (float newScale, bool remember)
{
    newScale = juce::jlimit (kMinScale, kMaxScale, newScale);
    // Keep the current logical size (the layout the user had), just drawn bigger or smaller.
    const auto logical = content.getBounds();
    uiScale = newScale;
    applyScaleLimits();
    setSize (juce::roundToInt ((float) logical.getWidth() * uiScale), juce::roundToInt ((float) logical.getHeight() * uiScale));
    resized();
    if (! remember)
        return;
    saveScale (uiScale);
    showToast ("Interfaz al " + juce::String (juce::roundToInt (uiScale * 100.0f)) + " %");
}

bool KumVoxAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    // Ctrl (Cmd on Mac) + / - / 0, like a browser.
    if (! key.getModifiers().isCommandDown())
        return false;
    const auto c = key.getTextCharacter();
    if (c == '+' || c == '=') { setUiScale (std::round (uiScale * 10.0f + 1.0f) / 10.0f); return true; }
    if (c == '-')             { setUiScale (std::round (uiScale * 10.0f - 1.0f) / 10.0f); return true; }
    if (c == '0')             { setUiScale (1.0f); return true; }
    return false;
}

void KumVoxAudioProcessorEditor::layoutContent()
{
    auto area = content.getLocalBounds();
    header.setBounds (area.removeFromTop (84));
    area.reduce (16, 16);

    panel.setBounds (area.removeFromBottom (232));
    area.removeFromBottom (16);

    sidebar.setBounds (area.removeFromLeft (310));
    area.removeFromLeft (16);

    const auto centre = area;
    palette.setBounds (area.removeFromBottom (96));
    area.removeFromBottom (14);
    centreCard = area;
    presetBar.setBounds (area.removeFromTop (62));
    sceneBar.setBounds (area.removeFromBottom (58));
    grid.setBounds (area.reduced (2));
    pitchCanvas.setBounds (grid.getBounds());
    noteStrip.setBounds (palette.getBounds());
    tunePanel.setBounds (panel.getBounds());

    centreColumn = centre;
    if (eqOverlay != nullptr)
        eqOverlay->setBounds (centre);
    if (sampleOverlay != nullptr)
        sampleOverlay->setBounds (centre);
    settings.setBounds (centre);
    presetBrowser.setBounds (centre);
    tone3000Picker.setBounds (centre);
    toast.setBounds (centreCard.withSizeKeepingCentre (420, 40).withY (centreCard.getBottom() - 56));
    fieldView.setBounds (content.getLocalBounds().withTrimmedTop (header.getBottom()));
    simpView.setBounds (fieldView.getBounds());
    aboutView.setBounds (fieldView.getBounds());
}
