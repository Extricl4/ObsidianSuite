#include "Params.h"

namespace cerb
{
const std::vector<ParamDef>& paramDefs()
{
    static const std::vector<ParamDef> defs {
        { "in",     "Input",            -24.f,   24.f,     0.f, Kind::Lin,    "dB" },
        { "gate",   "Gate threshold",   -96.f,  -20.f,   -80.f, Kind::Lin,    "dB" },
        { "out",    "Output",           -24.f,   24.f,     0.f, Kind::Lin,    "dB" },

        { "lCmp",   "Low compression",    0.f,  100.f,    50.f, Kind::Lin,    "%"  },
        { "lX",     "Low pass",          60.f,  500.f,   200.f, Kind::Log,    "Hz" },
        { "lLvl",   "Low level",        -36.f,    6.f,   -12.f, Kind::Lin,    "dB" },
        { "mDrv",   "Mid drive",          0.f,  100.f,    50.f, Kind::Lin,    "%"  },
        { "mLvl",   "Mid level",        -36.f,    6.f,   -12.f, Kind::Lin,    "dB" },
        { "hDrv",   "High drive",         0.f,  100.f,    50.f, Kind::Lin,    "%"  },
        { "hX",     "High pass",        300.f, 4000.f,   800.f, Kind::Log,    "Hz" },
        { "hLvl",   "High level",       -36.f,    6.f,   -12.f, Kind::Lin,    "dB" },

        { "eHP",    "EQ high pass",      10.f,  160.f,    40.f, Kind::Log,    "Hz" },
        { "e250",   "EQ 250 Hz",        -12.f,   12.f,     0.f, Kind::Lin,    "dB" },
        { "e500",   "EQ 500 Hz",        -12.f,   12.f,     0.f, Kind::Lin,    "dB" },
        { "e1k",    "EQ 1000 Hz",       -12.f,   12.f,     0.f, Kind::Lin,    "dB" },
        { "e1k5",   "EQ 1500 Hz",       -12.f,   12.f,     0.f, Kind::Lin,    "dB" },
        { "eLP",    "EQ low pass",     3000.f,22000.f,  8100.f, Kind::Log,    "Hz" },

        { "irBl",   "IR blend",           0.f,  100.f,     0.f, Kind::Lin,    "%"  },
        { "mDist",  "Mic distance",       0.f,  100.f,    20.f, Kind::Lin,    "%"  },
        { "irA",    "IR A",               0.f,    5.f,     0.f, Kind::Choice, ""   },
        { "irB",    "IR B",               0.f,    5.f,     2.f, Kind::Choice, ""   },
        { "mic",    "Microphone",         0.f,    5.f,     0.f, Kind::Choice, ""   },
        { "posX",   "Mic position X",    -1.f,    1.f,   0.34f, Kind::Lin,    ""   },
        { "posY",   "Mic position Y",    -1.f,    1.f,  -0.20f, Kind::Lin,    ""   },

        { "on_gate","Gate on",            0.f,    1.f,     1.f, Kind::Bool,   ""   },
        { "on_low", "Low compression on", 0.f,    1.f,     1.f, Kind::Bool,   ""   },
        { "on_mid", "Mid distortion on",  0.f,    1.f,     1.f, Kind::Bool,   ""   },
        { "on_high","High distortion on", 0.f,    1.f,     1.f, Kind::Bool,   ""   },
        { "on_eq",  "Equalizer on",       0.f,    1.f,     1.f, Kind::Bool,   ""   },
        { "on_cab", "Cab on",             0.f,    1.f,     1.f, Kind::Bool,   ""   },

        // 0.3.0 (added at the end, so older projects and automation keep their places)
        { "mTyp",   "Mid drive type",     0.f,    3.f,     0.f, Kind::Choice, ""   },
        { "hTyp",   "High drive type",    0.f,    3.f,     2.f, Kind::Choice, ""   },
        { "trans",  "Transpose",        -12.f,   12.f,     0.f, Kind::Step,   "st" },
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

const juce::StringArray& cabNames()
{
    static const juce::StringArray n { "Classic 8x10", "Vintage 4x10", "Modern 2x12", "Deep 1x15", "Guitar 4x12", "Obsidian 6x10" };
    return n;
}
const juce::StringArray& driveNames()
{
    static const juce::StringArray n { "Tube", "Overdrive", "Grind", "Fuzz" };
    return n;
}
const juce::StringArray& micNames()
{
    static const juce::StringArray n { "Dynamic Classic", "Dynamic Bright", "Condenser Large", "Condenser Small", "Ribbon Warm", "Ribbon Dark" };
    return n;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : paramDefs())
    {
        const juce::ParameterID pid { d.id, 1 };
        const auto attrs = juce::AudioParameterFloatAttributes().withLabel (d.unit);
        switch (d.kind)
        {
            case Kind::Lin:
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, juce::NormalisableRange<float> (d.min, d.max), d.def, attrs));
                break;
            case Kind::Log:
            {
                const float lo = d.min, hi = d.max;
                juce::NormalisableRange<float> r (lo, hi,
                    [] (float a, float b, float t) { return a * std::pow (b / a, juce::jlimit (0.f, 1.f, t)); },
                    [] (float a, float b, float v) { return juce::jlimit (0.f, 1.f, std::log (juce::jmax (a, v) / a) / std::log (b / a)); },
                    [] (float a, float b, float v) { return juce::jlimit (a, b, v); });
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, r, d.def, attrs));
                break;
            }
            case Kind::Choice:
            {
                const juce::String id (d.id);
                const auto& names = id == "mic" ? micNames() : (id == "mTyp" || id == "hTyp") ? driveNames() : cabNames();
                layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, names, (int) d.def));
                break;
            }
            case Kind::Bool:
                layout.add (std::make_unique<juce::AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
            case Kind::Step:
                layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, juce::NormalisableRange<float> (d.min, d.max, 1.f), d.def, attrs));
                break;
        }
    }
    return layout;
}
} // namespace cerb
