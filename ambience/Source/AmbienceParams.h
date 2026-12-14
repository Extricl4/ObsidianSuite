#pragma once
// =============================================================================
//  Obsidian Ambience's parameters: AETHER's table (DSP/AtmosDefs.h, the same
//  ids as in Obsidian Amp Suite, so scenes and presets carry over), SIREN's KEY,
//  SCALE and TUNING (the drone's key without MIDI, and the key the melodic
//  sounds play in), and Ambience's own VOICE and CHARACTER.
//  A few defaults differ from the Suite: on by default, the drone plays MIDI.
// =============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/AtmosDefs.h"
#include "DSP/SynthDefs.h"

namespace obs::amb
{
struct ParamInfo
{
    juce::String id, name;
    enum Kind { Float, Bool, Choice } kind = Float;
    float min = 0, max = 1, def = 0, skew = 1;
    juce::StringArray choices; juce::String unit;
};

inline float ambienceDefault (const juce::String& id, float suiteDefault)
{
    if (id == "atm.on")         return 1.f;      // it's the instrument: on
    if (id == "atm.drn.follow") return 1.f;      // the drone plays the keys you hold
    if (id == "atm.drn.level")  return 55.f;
    if (id == "atm.bed.on")     return 0.f;      // just what you play: add a bed (or load a scene) when you want one
    if (id == "atm.bed.type")   return 12.f;     // Air: a soft sheen, not wind
    if (id == "atm.bed.level")  return 35.f;
    if (id == "atm.space")      return 50.f;
    if (id == "atm.size")       return 70.f;
    return suiteDefault;
}

inline const std::vector<ParamInfo>& paramInfos()
{
    static const std::vector<ParamInfo> v = [] {
        std::vector<ParamInfo> out;
        auto add = [&out] (const obs::synthdefs::Def& d, bool ambDefaults) {
            ParamInfo p; p.id = d.id; p.name = d.name; p.min = d.min; p.max = d.max;
            p.def = ambDefaults ? ambienceDefault (d.id, d.def) : d.def;
            switch (d.type)
            {
                case obs::synthdefs::BOOL:   p.kind = ParamInfo::Bool; break;
                case obs::synthdefs::CHOICE: p.kind = ParamInfo::Choice; p.choices = juce::StringArray::fromTokens (d.unit, "|", ""); break;
                case obs::synthdefs::INT:    p.kind = ParamInfo::Float; p.unit = d.unit; break;
                case obs::synthdefs::F:
                case obs::synthdefs::LOG:    p.kind = ParamInfo::Float; p.unit = d.unit; p.skew = d.skew > 0.f ? d.skew : 1.f; break;
            }
            out.push_back (p);
        };
        for (int i = 0; i < obs::atmosdefs::count; ++i) add (obs::atmosdefs::table()[i], true);
        const auto* st = obs::synthdefs::table();
        add (st[obs::synthdefs::key], false); add (st[obs::synthdefs::scale], false); add (st[obs::synthdefs::tune], false);
        ParamInfo vo; vo.id = "amb.voice"; vo.name = "Voice"; vo.kind = ParamInfo::Choice; vo.choices = { "Poly", "Mono", "Legato" }; vo.max = 2; out.push_back (vo);
        ParamInfo c; c.id = "amb.char"; c.name = "Character"; c.kind = ParamInfo::Choice; c.choices = { "Clean", "Analog", "8-bit", "VHS" }; c.max = 3; out.push_back (c);
        return out;
    }();
    return v;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& p : paramInfos())
    {
        const juce::ParameterID pid { p.id, 1 };
        switch (p.kind)
        {
            case ParamInfo::Bool:
                layout.add (std::make_unique<juce::AudioParameterBool> (pid, p.name, p.def > 0.5f)); break;
            case ParamInfo::Choice:
                layout.add (std::make_unique<juce::AudioParameterChoice> (pid, p.name, p.choices, (int) p.def)); break;
            case ParamInfo::Float:
            {
                juce::NormalisableRange<float> r (p.min, p.max, 0.f, p.skew);
                const auto unit = p.unit;
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, p.name, r, p.def,
                    juce::AudioParameterFloatAttributes().withLabel (unit)
                        .withStringFromValueFunction ([unit] (float x, int) { return juce::String (x, std::abs (x) < 10.f ? 1 : 0) + (unit.isNotEmpty() ? " " + unit : juce::String()); })));
                break;
            }
        }
    }
    return layout;
}
} // namespace obs::amb
