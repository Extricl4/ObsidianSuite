#pragma once
#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

namespace hub
{
// One instrument the hub knows about (from catalog.json).
struct Instrument
{
    juce::String id, name, kind, description, tagPrefix, vst3Name;
    juce::Colour accent { 0xffe8d9b5 };
};

// The catalog built into the hub, or a newer one fetched from GitHub.
juce::Array<Instrument> parseCatalog (const juce::String& json);
juce::Array<Instrument> builtInCatalog();
const Instrument* findInstrument (const juce::Array<Instrument>&, const juce::String& id);

constexpr const char* kRepo        = "Extricl4/ObsidianSuite";
constexpr const char* kCatalogUrl  = "https://raw.githubusercontent.com/Extricl4/ObsidianSuite/hub/hub/catalog.json";
constexpr const char* kReleasesUrl = "https://api.github.com/repos/Extricl4/ObsidianSuite/releases?per_page=100";
constexpr const char* kHubTag      = "hub-build-";
}
