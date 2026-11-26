#pragma once

#include "Theme.h"

#include <functional>

namespace kumvox
{
/** ACERCA DE: who makes KumVox. */
class AboutView final : public juce::Component
{
public:
    AboutView();

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Image photo;
    juce::HyperlinkButton website { "www.kumodev.com", juce::URL ("https://www.kumodev.com") };
    juce::TextButton close { "Cerrar" };
    juce::Rectangle<int> photoArea, textArea;
};
} // namespace kumvox
