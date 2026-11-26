#pragma once

#include <juce_core/juce_core.h>

namespace kumvox
{
/**
    Reference presets, written once as ordinary .kumvox files under
    <presets folder>/Referencia/<category>. Deleting or editing them is safe:
    they are not written again.

    They use no model files, and leave the key, the scale and the voice range as they were.
*/
namespace factorypresets
{
    /** Writes the presets unless this folder already got them. Returns how many were written. */
    int install (const juce::File& presetsFolder);

    /** The presets behind the SIMP view's icons, written on first use to <folder>/Simp. */
    int getNumSimpPresets() noexcept;
    juce::String getSimpPresetName (int preset);
    juce::File writeSimpPreset (const juce::File& presetsFolder, int preset);
}
} // namespace kumvox
