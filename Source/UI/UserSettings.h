#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <memory>

namespace kumvox
{
/** Per-user preferences shared by every KumVox instance (UI scale, preset author / folder). */
inline std::unique_ptr<juce::PropertiesFile> openUserSettings()
{
    juce::PropertiesFile::Options options;
    options.applicationName     = "KumVox";
    options.filenameSuffix      = ".settings";
    options.folderName          = "KumVox";
    options.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile> (options);
}
} // namespace kumvox
