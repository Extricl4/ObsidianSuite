#pragma once
// =============================================================================
//  OBSIDIAN · every control the DAW can see and automate. The ids are the same
//  names the window uses (WebUI/index.html), so a value travels page <-> plugin
//  unchanged. Knobs are 0..10 like on the amp (5 = neutral / as captured).
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace obsamp
{
enum class Kind { Knob, Choice, Bool };

struct ParamDef
{
    const char* id;
    const char* name;
    Kind kind;
    float def;
    std::vector<const char*> choices;      // Choice only
};

const std::vector<ParamDef>& paramDefs();
int paramIndex (const juce::String& id);   // -1 if unknown
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
} // namespace obsamp
