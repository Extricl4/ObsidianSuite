#include "Catalog.h"
#include "HubAssets.h"

namespace hub
{
juce::Array<Instrument> parseCatalog (const juce::String& json)
{
    juce::Array<Instrument> out;
    auto v = juce::JSON::parse (json);
    if (auto* arr = v["instruments"].getArray())
        for (auto& e : *arr)
        {
            Instrument i;
            i.id          = e["id"].toString();
            i.name        = e["name"].toString();
            i.kind        = e["kind"].toString();
            i.description = e["description"].toString();
            i.tagPrefix   = e["tag"].toString();
            i.vst3Name    = e["vst3"].toString();
            auto col = e["accent"].toString();
            if (col.startsWith ("#") && col.length() == 7)
                i.accent = juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) col.substring (1).getHexValue32()));
            if (i.id.isNotEmpty() && i.vst3Name.isNotEmpty())
                out.add (i);
        }
    return out;
}

juce::Array<Instrument> builtInCatalog()
{
    return parseCatalog (juce::String::fromUTF8 (HubAssets::catalog_json, HubAssets::catalog_jsonSize));
}

const Instrument* findInstrument (const juce::Array<Instrument>& c, const juce::String& id)
{
    for (auto& i : c)
        if (i.id == id)
            return &i;
    return nullptr;
}
}
