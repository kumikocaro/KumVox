#include "VoiceView.h"

#include "../Voice/Scales.h"

#include <algorithm>
#include <cmath>

namespace kumvox
{
namespace
{
    juce::String utf8 (const char* text) { return juce::String (juce::CharPointer_UTF8 (text)); }

    bool isBlackKey (int midi) noexcept
    {
        const int n = ((midi % 12) + 12) % 12;
        return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
    }

    juce::String noteText (int midi)
    {
        return juce::String (kNoteNames[(size_t) (((midi % 12) + 12) % 12)]) + juce::String (midi / 12 - 1);
    }
} // namespace

//==============================================================================
PitchCanvas::PitchCanvas()
{
    points.resize (kPoints);
    setTooltip (utf8 ("Negro: lo que cant\xc3\xa1s. Rojo: lo que sale. Clic en una tecla: permitir o prohibir esa nota"));
}

void PitchCanvas::addPoint (const VoiceTuner::TracePoint& point)
{
    points[(size_t) head] = point;
    head = (head + 1) % kPoints;
    if (point.voiced)
    {
        latest = point;
        lastVoiced = juce::Time::getMillisecondCounter();
        // Follows the voice only when it gets near the edges.
        const float middle = 0.5f * (point.detected + point.output);
        if (std::abs (middle - centreTarget) > kRows * 0.28f)
            centreTarget = middle;
    }
    centre += (centreTarget - centre) * 0.02f;
}

void PitchCanvas::update()
{
    VoiceTuner::TracePoint point;
    while (popPoint && popPoint (point))
        addPoint (point);
    if (maskSource)
        mask = maskSource();
    repaint();
}

float PitchCanvas::yOf (float midi) const noexcept
{
    return (float) getHeight() * (0.5f - (midi - centre) / kRows);
}

void PitchCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (e.x < kGutter && onNoteToggled)
    {
        const float midi = centre + (0.5f - (float) e.y / (float) getHeight()) * kRows;
        onNoteToggled (((int) std::lround (midi) % 12 + 12) % 12);
    }
}

void PitchCanvas::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll (theme::bone);
    constexpr int scale = 2;
    if (texture.getWidth() != getWidth() * scale || texture.getHeight() != getHeight() * scale)
    {
        texture = juce::Image (juce::Image::ARGB, std::max (1, getWidth() * scale), std::max (1, getHeight() * scale), true);
        juce::Graphics tg (texture);
        tg.addTransform (juce::AffineTransform::scale ((float) scale));
        tg.setColour (theme::ink.withAlpha (0.06f));
        for (float y = -8.0f; y < bounds.getHeight() + 8.0f; y += 7.0f)
        {
            juce::Path line;
            line.startNewSubPath (0.0f, y);
            for (float x = 12.0f; x <= bounds.getWidth() + 12.0f; x += 12.0f)
                line.lineTo (x, y + 2.2f * std::sin (x * 0.035f + y * 0.05f) + 1.6f * std::sin (x * 0.011f - y * 0.02f));
            tg.strokePath (line, juce::PathStrokeType (0.8f));
        }
    }
    g.drawImage (texture, bounds);

    const float row = bounds.getHeight() / kRows;
    const int lowest = (int) std::floor (centre - kRows * 0.5f) - 1, highest = (int) std::ceil (centre + kRows * 0.5f) + 1;
    const bool singing = juce::Time::getMillisecondCounter() - lastVoiced < 250 && latest.voiced;
    const int singingNote = (int) std::lround (latest.output);

    for (int midi = lowest; midi <= highest; ++midi)
    {
        const float y = yOf ((float) midi);
        const bool allowed = maskHas (mask, midi);
        if (singing && midi == singingNote)
        {
            g.setColour (theme::accent.withAlpha (0.16f));
            g.fillRect ((float) kGutter, y - row * 0.5f, bounds.getWidth(), row);
        }
        g.setColour (theme::ink.withAlpha (allowed ? (midi % 12 == 0 ? 0.55f : 0.28f) : 0.05f));
        g.fillRect ((float) kGutter, y - 0.5f, bounds.getWidth(), midi % 12 == 0 && allowed ? 1.5f : 1.0f);
    }

    // Traces: newest at the right edge, broken where nothing was sung.
    const float width = bounds.getWidth() - (float) kGutter - 14.0f;
    juce::Path sung, out;
    bool inSung = false, inOut = false;
    float lastY = 0.0f;
    for (int i = 0; i < kPoints; ++i)
    {
        const auto& p = points[(size_t) ((head + i) % kPoints)];
        const float x = (float) kGutter + width * (float) i / (float) (kPoints - 1);
        if (! p.voiced)
        {
            inSung = inOut = false;
            continue;
        }
        const float ySung = yOf (p.detected), yOut = yOf (p.output);
        if (inSung) sung.lineTo (x, ySung); else sung.startNewSubPath (x, ySung);
        if (inOut)
        {
            out.lineTo (x, yOut);
        }
        else
            out.startNewSubPath (x, yOut);
        inSung = inOut = true;
        lastY = yOut;
    }
    g.saveState();
    g.reduceClipRegion (kGutter, 0, getWidth() - kGutter, getHeight());
    g.setColour (theme::ink.withAlpha (0.65f));
    g.strokePath (sung, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (theme::accent);
    g.strokePath (out, juce::PathStrokeType (3.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    if (singing && inOut)
        g.fillRect (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ bounds.getWidth() - 12.0f, lastY }));
    g.restoreState();

    // The keyboard.
    g.setColour (theme::bone);
    g.fillRect (0.0f, 0.0f, (float) kGutter, bounds.getHeight());
    for (int midi = lowest; midi <= highest; ++midi)
    {
        const bool allowed = maskHas (mask, midi), black = isBlackKey (midi);
        const auto key = juce::Rectangle<float> (0.0f, yOf ((float) midi) - row * 0.5f, black ? (float) kGutter * 0.66f : (float) kGutter, row);
        const bool active = singing && midi == singingNote;
        if (active || black)
        {
            g.setColour (active ? theme::accent : (allowed ? theme::ink : theme::ink.withAlpha (0.25f)));
            g.fillRect (key.reduced (0.0f, 0.5f));
        }
        g.setColour (theme::ink.withAlpha (0.35f));
        g.fillRect (key.getX(), key.getBottom() - 0.5f, (float) kGutter, 1.0f);
        g.setColour (active ? theme::ink : (black ? theme::bone : theme::ink).withAlpha (allowed ? 1.0f : (black ? 0.85f : 0.4f)));
        g.setFont (theme::mono (std::min (11.0f, row * 0.74f), allowed));
        g.drawText (noteText (midi), key.withTrimmedLeft (8.0f), juce::Justification::centredLeft);
        if (! allowed && ! black)
        {
            g.setColour (theme::ink.withAlpha (0.3f));
            g.drawLine (key.getX() + 6.0f, key.getCentreY(), key.getX() + 30.0f, key.getCentreY(), 1.0f);
        }
    }
    g.setColour (theme::ink);
    g.fillRect ((float) kGutter - 1.0f, 0.0f, 1.5f, bounds.getHeight());

    // Captions.
    auto top = getLocalBounds().withTrimmedLeft (kGutter).reduced (14, 10).removeFromTop (44);
    g.setColour (theme::ink);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (utf8 ("AFINACI\xc3\x93N"), top.withHeight (18), juce::Justification::centredLeft);
    if (latest.voiced)
    {
        g.setColour (theme::ink.withAlpha (singing ? 1.0f : 0.35f));
        g.setFont (theme::display (42.0f));
        g.drawText (noteText (singingNote), top, juce::Justification::topRight);
        const float cents = (latest.output - latest.detected) * 100.0f;
        g.setFont (theme::mono (12.0f, true));
        g.drawText ((cents >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (cents)) + " ct",
                    top.translated (0, 40).withHeight (18), juce::Justification::centredRight);
    }
    else
    {
        g.setColour (theme::ink.withAlpha (0.55f));
        g.setFont (juce::FontOptions (17.0f));
        g.drawText (utf8 ("Cant\xc3\xa1 algo: ac\xc3\xa1 se dibuja lo que sale de tu boca y lo que sale de KumVox."),
                    getLocalBounds().withTrimmedLeft (kGutter), juce::Justification::centred);
    }
}

//==============================================================================
void NoteStrip::Key::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto area = getLocalBounds().toFloat().reduced (3.0f);
    const auto fill = singing ? theme::accent : (allowed ? theme::bone : theme::panel);
    g.setColour (fill);
    g.fillRect (area);
    g.setColour (highlighted ? theme::text : (allowed || singing ? fill : theme::border));
    g.drawRect (area, highlighted ? 2.0f : 1.0f);
    g.setColour (singing || allowed ? theme::ink : theme::textDim);
    g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
    g.drawText (getName(), area, juce::Justification::centred);
}

NoteStrip::NoteStrip (juce::AudioProcessorValueTreeState& parameters)
{
    for (int n = 0; n < 12; ++n)
    {
        keys.push_back (std::make_unique<Key> (n, kNoteNames[(size_t) n]));
        keys.back()->setTooltip ("Permitir o prohibir esta nota");
        keys.back()->onClick = [this, n] { if (onNoteToggled) onNoteToggled (n); };
        addAndMakeVisible (*keys.back());
    }
    for (auto* box : { &keyBox, &scaleBox })
        addAndMakeVisible (*box);
    for (int n = 0; n < 12; ++n)
        keyBox.addItem (kNoteNames[(size_t) n], n + 1);
    int id = 1;
    for (const auto& scale : kScales)
        scaleBox.addItem (utf8 (scale.name), id++);
    scaleBox.addItem ("A mano", id);
    keyAttachment = std::make_unique<ComboAttachment> (parameters, "tune_key", keyBox);
    scaleAttachment = std::make_unique<ComboAttachment> (parameters, "tune_scale", scaleBox);
}

void NoteStrip::update (unsigned mask, int singing)
{
    for (auto& key : keys)
    {
        const bool allowed = (mask >> key->note & 1u) != 0;
        const bool active = singing >= 0 && singing % 12 == key->note;
        if (allowed != key->allowed || active != key->singing)
        {
            key->allowed = allowed;
            key->singing = active;
            key->repaint();
        }
    }
}

void NoteStrip::paint (juce::Graphics& g)
{
    theme::drawCard (g, getLocalBounds().toFloat());
    g.setColour (theme::textDim);
    g.setFont (theme::mono (11.0f));
    g.drawText ("TONO", keyBox.getBounds().translated (0, -20).withHeight (18), juce::Justification::centredLeft);
    g.drawText ("ESCALA", scaleBox.getBounds().translated (0, -20).withHeight (18), juce::Justification::centredLeft);
}

void NoteStrip::resized()
{
    auto area = getLocalBounds().reduced (16, 12);
    auto left = area.removeFromLeft (300).withTrimmedTop (26).withHeight (36);
    keyBox.setBounds (left.removeFromLeft (84));
    left.removeFromLeft (8);
    scaleBox.setBounds (left);
    area.removeFromLeft (20);
    const int w = area.getWidth() / 12;
    for (auto& key : keys)
        key->setBounds (area.removeFromLeft (w));
}

//==============================================================================
TunePanel::TunePanel (juce::AudioProcessorValueTreeState& parameters) : state (parameters)
{
    cards = { { utf8 ("CORRECCI\xc3\x93N"), {}, 0 }, { "CUERPO", {}, 0 }, { "VIBRATO", {}, 0 }, { "MIX", {}, 0 } };
    addKnob (0, "tune_retune",    "Retune",   "Cu\xc3\xa1nto tarda en llegar a la nota. 0 = el autotune duro");
    addKnob (0, "tune_amount",    "Cantidad", "Cu\xc3\xa1nto de la distancia corrige");
    addKnob (0, "tune_humanize",  "Humano",   "En las notas largas corrige m\xc3\xa1s lento: deja vivir el vibrato");
    addKnob (0, "tune_flex",      "Flex",     "Deja en paz lo que est\xc3\xa1 lejos de la nota: portamentos y adornos");
    addKnob (0, "tune_nerve",     "Nervio",   "Qu\xc3\xa9 tan f\xc3\xa1" "cil salta de una nota a otra: alto = quiebres y trinos");
    addKnob (0, "tune_glide",     "Glide",    "Desliza entre notas en vez de saltar");
    addKnob (1, "tune_transpose", "Tono",     "Transpone la voz");
    addKnob (1, "tune_detune",    "Desafine", "Corre toda la voz unos cents");
    addKnob (1, "tune_formant",   "Formante", "Garganta m\xc3\xa1s grande (izquierda) o m\xc3\xa1s chica (derecha), sin cambiar la nota");
    addKnob (1, "tune_follow",    "Ardilla",  "Cu\xc3\xa1nto se mueve la garganta junto con la nota. 0 = voz natural, 100 = como acelerar una cinta");
    addKnob (2, "tune_vib_depth", "Fondo",    "Profundidad del vibrato agregado");
    addKnob (2, "tune_vib_rate",  "Ritmo",    "Velocidad del vibrato");
    addKnob (2, "tune_vib_delay", "Espera",   "Cu\xc3\xa1nto aguanta la nota antes de vibrar");
    addKnob (3, "tune_mix",       "Mezcla",   "Voz afinada contra voz original");
    addChoice ("tune_mode",    "Modo",     "Escala: las notas permitidas. MIDI: las teclas que toques. Robot: una sola nota");
    addChoice ("tune_range",   "Registro", "El tipo de voz: mejora la detecci\xc3\xb3n y baja la demora");
    addChoice ("tune_latency", "Demora",   "En vivo: 5 ms. Estudio: m\xc3\xa1s demora, ataques m\xc3\xa1s limpios");

    limiterButton.setClickingTogglesState (true);
    limiterButton.setTooltip ("Limitador de salida");
    limiterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "limiter_on", limiterButton);
    addAndMakeVisible (limiterButton);
    addAndMakeVisible (outputMeter);
}

TunePanel::~TunePanel() = default;

void TunePanel::addKnob (int card, const char* id, const char* caption, const char* tooltip)
{
    Knob knob;
    knob.card = card;
    knob.caption = utf8 (caption);
    knob.slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
    auto& s = *knob.slider;
    s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    s.setTooltip (utf8 (tooltip));
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 24);
    addAndMakeVisible (s);
    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id, s);
    const auto unit = state.getParameter (id)->getLabel();
    s.textFromValueFunction = [unit] (double v)
    {
        const bool whole = unit == "%" || std::abs (v) >= 100.0 || std::abs (v - std::round (v)) < 0.05;
        return (whole ? juce::String (juce::roundToInt (v)) : juce::String (v, 1)) + " " + unit;
    };
    s.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
    s.updateText();
    ++cards[(size_t) card].knobs;
    knobs.push_back (std::move (knob));
}

void TunePanel::addChoice (const char* id, const char* caption, const char* tooltip)
{
    Choice choice;
    choice.caption = utf8 (caption);
    choice.box = std::make_unique<juce::ComboBox>();
    choice.box->setTooltip (utf8 (tooltip));
    choice.box->addItemList (state.getParameter (id)->getAllValueStrings(), 1);
    choice.attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, id, *choice.box);
    addAndMakeVisible (*choice.box);
    choices.push_back (std::move (choice));
}

void TunePanel::paint (juce::Graphics& g)
{
    theme::drawCard (g, getLocalBounds().toFloat());
    g.setColour (theme::border);
    for (const auto& card : cards)
        g.drawRect (card.area, 1);
    g.drawRect (meterCard, 1);

    g.setColour (theme::text);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    for (const auto& card : cards)
        g.drawText (card.title, card.area.reduced (14, 10).removeFromTop (22), juce::Justification::centredLeft);
    g.drawText ("OUT", meterCard.reduced (10).removeFromTop (22), juce::Justification::centred);

    g.setColour (theme::textDim);
    g.setFont (theme::mono (11.0f));
    for (const auto& knob : knobs)
        g.drawText (knob.caption.toUpperCase(), knob.cell.withHeight (20), juce::Justification::centred);
    for (const auto& choice : choices)
        g.drawText (choice.caption.toUpperCase(), choice.cell.withHeight (18), juce::Justification::centredLeft);
}

void TunePanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    meterCard = area.removeFromRight (120);
    area.removeFromRight (12);
    choiceCard = area.removeFromRight (190);
    area.removeFromRight (12);

    const int gap = 10, count = (int) knobs.size();
    const int cellWidth = (area.getWidth() - gap * ((int) cards.size() - 1) - 16 * (int) cards.size()) / std::max (1, count);
    size_t index = 0;
    for (size_t c = 0; c < cards.size(); ++c)
    {
        auto& card = cards[c];
        card.area = area.removeFromLeft (cellWidth * card.knobs + 16);
        area.removeFromLeft (gap);
        auto inner = card.area.reduced (8, 0).withTrimmedTop (42).withTrimmedBottom (12);
        for (int k = 0; k < card.knobs; ++k, ++index)
        {
            auto& knob = knobs[index];
            knob.cell = inner.removeFromLeft (cellWidth);
            auto body = knob.cell.withTrimmedTop (22);
            const int size = std::min (cellWidth - 8, body.getHeight() - 30);
            knob.slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, cellWidth - 14, 24);
            knob.slider->setBounds (body.withSizeKeepingCentre (cellWidth - 6, size + 26));
        }
    }

    auto stack = choiceCard;
    const int rowHeight = stack.getHeight() / 3;
    for (auto& choice : choices)
    {
        choice.cell = stack.removeFromTop (rowHeight);
        choice.box->setBounds (choice.cell.withTrimmedTop (19).withHeight (36));
    }

    auto meter = meterCard.reduced (12, 10);
    meter.removeFromTop (26);
    limiterButton.setBounds (meter.removeFromBottom (28));
    meter.removeFromBottom (8);
    outputMeter.setBounds (meter);
}
} // namespace kumvox
