#include "Params.h"

namespace obsamp
{
const std::vector<ParamDef>& paramDefs()
{
    static const std::vector<ParamDef> defs = {
        { "gain",     "Gain",      Kind::Knob,   5.f, {} },
        { "bass",     "Bass",      Kind::Knob,   5.f, {} },
        { "mid",      "Mid",       Kind::Knob,   5.f, {} },
        { "treble",   "Treble",    Kind::Knob,   5.f, {} },
        { "level",    "Level",     Kind::Knob,   5.f, {} },
        { "master",   "Master",    Kind::Knob,   5.f, {} },
        { "depth",    "Depth",     Kind::Knob,   5.f, {} },
        { "detail",   "Detail",    Kind::Knob,   5.f, {} },
        { "capture",  "Capture",   Kind::Choice, 0.f, { "I  Tonecast head", "II  EL34", "III  6L6 / EL34", "IV  KT66 rig", "V  Hiagogtr rig" } },
        { "highlow",  "High/Low",  Kind::Choice, 0.f, { "High", "Low" } },
        { "voice",    "Voice",     Kind::Choice, 0.f, { "Upper", "Lower" } },
        { "power",    "Power",     Kind::Bool,   1.f, {} },
        { "cab",      "Cab",       Kind::Bool,   1.f, {} },
    };
    return defs;
}

int paramIndex (const juce::String& id)
{
    const auto& d = paramDefs();
    for (size_t i = 0; i < d.size(); ++i)
        if (id == d[i].id) return (int) i;
    return -1;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : paramDefs())
    {
        const juce::ParameterID pid { d.id, 1 };
        switch (d.kind)
        {
            case Kind::Knob:
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, juce::NormalisableRange<float> (0.f, 10.f, 0.01f), d.def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })));
                break;
            case Kind::Choice:
            {
                juce::StringArray names; for (auto* c : d.choices) names.add (c);
                layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, names, (int) d.def));
                break;
            }
            case Kind::Bool:
                layout.add (std::make_unique<juce::AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
        }
    }
    return layout;
}
} // namespace obsamp
