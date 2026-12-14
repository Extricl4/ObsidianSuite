#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Obsidian look: near-black panels, cream accent, letter-spaced caps (same family as the
// Obsidian Synth / Ambience title bars).
namespace thall::look
{
inline const juce::Colour bg      { 0xff0b0b0c };
inline const juce::Colour panel   { 0xff121315 };
inline const juce::Colour panel2  { 0xff17181b };
inline const juce::Colour well    { 0xff0a0a0b };
inline const juce::Colour line    { 0x14ffffff };
inline const juce::Colour ink     { 0xffe9e6df };
inline const juce::Colour text    = ink;
inline const juce::Colour muted   { 0xff8d8d93 };
inline const juce::Colour dim     { 0xff5f5f66 };
inline const juce::Colour cream   { 0xfff3ead8 };
inline const juce::Colour red     { 0xffe0786b };

inline juce::Font font (float h, bool bold = false, float tracking = 0.0f)
{
    juce::Font f (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
    return tracking != 0.0f ? f.withExtraKerningFactor (tracking) : f;
}

// the Obsidian gem (same facets as the SVG in the instruments' title bars)
inline void drawGem (juce::Graphics& g, juce::Rectangle<float> r, float alpha = 1.0f)
{
    auto pt = [&] (float x, float y) { return juce::Point<float> (r.getX() + x / 30.0f * r.getWidth(), r.getY() + y / 32.0f * r.getHeight()); };
    auto tri = [&] (juce::Point<float> a, juce::Point<float> b, juce::Point<float> c, juce::Colour col)
    {
        juce::Path p;
        p.addTriangle (a, b, c);
        g.setColour (col.withMultipliedAlpha (alpha));
        g.fillPath (p);
    };
    // soft glow
    g.setGradientFill (juce::ColourGradient (cream.withAlpha (0.16f * alpha), r.getCentre(), cream.withAlpha (0.0f), r.getCentre().translated (r.getWidth() * 0.9f, 0), true));
    g.fillEllipse (r.expanded (r.getWidth() * 0.6f));
    tri (pt (15, 0), pt (0, 16),  pt (15, 16), juce::Colour (190, 184, 170));
    tri (pt (15, 0), pt (30, 16), pt (15, 16), juce::Colour (243, 234, 216));
    tri (pt (0, 16), pt (15, 32), pt (15, 16), juce::Colour (70, 68, 64));
    tri (pt (30, 16), pt (15, 32), pt (15, 16), juce::Colour (120, 116, 108));
}

// Flat rounded button: primary (filled), secondary (dark with a rim) or ghost (text only).
class Pill : public juce::Button
{
public:
    enum class Style { primary, secondary, ghost };
    explicit Pill (const juce::String& t = {}, Style s = Style::secondary) : juce::Button (t), style (s)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void setStyle (Style s) { style = s; repaint(); }
    void setAccent (juce::Colour c) { accent = c; repaint(); }
    void setTextSize (float s) { textSize = s; repaint(); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        float a = isEnabled() ? 1.0f : 0.38f;
        if (style == Style::primary)
        {
            auto c = accent.brighter (over ? 0.12f : 0.0f).darker (down ? 0.15f : 0.0f);
            g.setColour (c.withMultipliedAlpha (a));
            g.fillRoundedRectangle (r, 9.0f);
            g.setColour (juce::Colour (0xff0b0b0c).withMultipliedAlpha (a));
        }
        else if (style == Style::secondary)
        {
            g.setColour ((over ? panel2.brighter (0.06f) : panel2).withMultipliedAlpha (a));
            g.fillRoundedRectangle (r, 9.0f);
            g.setColour (juce::Colours::white.withAlpha ((over ? 0.16f : 0.09f) * a));
            g.drawRoundedRectangle (r, 9.0f, 1.0f);
            g.setColour ((over ? juce::Colours::white : ink).withMultipliedAlpha (a));
        }
        else
        {
            g.setColour ((over ? ink : muted).withMultipliedAlpha (a));
        }
        g.setFont (font (textSize, true, 0.16f));
        g.drawText (getButtonText(), getLocalBounds().reduced (8, 0), juce::Justification::centred, true);
    }

private:
    Style style;
    juce::Colour accent { cream };
    float textSize = 11.0f;
};
}
