#pragma once
// =============================================================================
//  CERBERUS · every setting the DAW can see and automate.
//  The ids are the same names the page uses (ui/Main.dc.html: P, ON0 and the
//  cab fields), so a value travels page <-> plugin unchanged.
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace cerb
{
enum class Kind { Lin, Log, Choice, Bool, Step };          // Step: whole numbers (semitones)

struct ParamDef
{
    const char* id;
    const char* name;
    float min, max, def;
    Kind kind;
    const char* unit;
};

const std::vector<ParamDef>& paramDefs();
int paramIndex (const juce::String& id);                 // -1 if unknown
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** The built-in cabs and mics, in the page's order (names shown to the DAW). */
const juce::StringArray& cabNames();
const juce::StringArray& micNames();
/** The drive types, in the page's order: Tube, Overdrive, Grind, Fuzz. */
const juce::StringArray& driveNames();
} // namespace cerb
