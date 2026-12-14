#include "ThallEditor.h"

namespace thall
{
using namespace look;

juce::Colour categoryColour (int c)
{
    static const juce::uint32 cols[] = { 0xffff7a59, 0xffffc857, 0xff5ee0c4, 0xff7f9dff, 0xffc38bff, 0xffff7ac6 };
    return juce::Colour (cols[juce::jlimit (0, 5, c)]);
}

static juce::String noteName (int n)
{
    // Cubase names: MIDI 60 = C3
    return juce::MidiMessage::getMidiNoteName (n, true, true, 3);
}

static const char* kKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static constexpr int kTop = 54, kKeysH = 74;

void ThallEditor::KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float d = juce::jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (d, d);
    const auto ac = s.findColour (juce::Slider::rotarySliderFillColourId);
    const auto c = r.getCentre();
    g.setColour (juce::Colour (0xff0a0a0b));
    g.fillEllipse (r);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawEllipse (r, 1.0f);
    juce::Path track, val;
    const float rr = d * 0.5f - 5.0f, ang = a0 + pos * (a1 - a0);
    track.addCentredArc (c.x, c.y, rr, rr, 0, a0, a1, true);
    val.addCentredArc (c.x, c.y, rr, rr, 0, a0, ang, true);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (ac);
    g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path tick;
    tick.addRoundedRectangle (-1.5f, -rr + 6.0f, 3.0f, rr * 0.42f, 1.5f);
    g.setColour (text);
    g.fillPath (tick, juce::AffineTransform::rotation (ang).translated (c));
}

ThallEditor::ThallEditor (ThallProcessor& p)
    : AudioProcessorEditor (p), proc (p), keys (p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setOpaque (true);
    shownCat = sound (currentSound()).cat;

    for (auto* b : { &playBtn, &kitBtn, &gateBtn, &monoBtn })
        addAndMakeVisible (*b);
    playBtn.onClick = [this] { setParam ("mode", 0); };
    kitBtn.onClick  = [this] { setParam ("mode", 1); };
    playBtn.setTooltip ("PLAY: the chosen sound on every key, in tune with the notes you play");
    kitBtn.setTooltip ("KIT: every sound on its own key from C1, all in the KIT KEY");
    gateBtn.onClick = [this] { setParam ("gate", proc.apvts.getRawParameterValue ("gate")->load() > 0.5f ? 0.0f : 1.0f); };
    monoBtn.onClick = [this] { setParam ("mono", proc.apvts.getRawParameterValue ("mono")->load() > 0.5f ? 0.0f : 1.0f); };
    gateBtn.setTooltip ("GATE on: the sound stops when you let go of the key (after RELEASE). Off: it always plays to the end");
    monoBtn.setTooltip ("MONO on: a new note cuts the last one (riffs, basslines). Off: notes ring over each other");

    for (int o = -2; o <= 2; ++o)
    {
        auto* b = octBtns.add (new Pill (o > 0 ? "+" + juce::String (o) : juce::String (o)));
        b->onClick = [this, o] { setParam ("octave", (float) o); };
        addAndMakeVisible (b);
    }
    for (int k = 0; k < 12; ++k)
    {
        auto* b = keyBtns.add (new Pill (kKeyNames[k]));
        b->setTextSize (10.0f);
        b->onClick = [this, k] { setParam ("key", (float) k); };
        addAndMakeVisible (b);
    }
    auto knob = [this] (juce::Slider& s, const char* id, std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>& a)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel (&knobLook);
        s.setPopupDisplayEnabled (true, true, this);
        addAndMakeVisible (s);
        a = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, s);
    };
    knob (release, "release", aRel);
    knob (velocity, "velocity", aVel);
    knob (volume, "volume", aVol);
    release.setTooltip ("How fast a gated note fades when you let go");
    velocity.setTooltip ("How much hitting the keys harder makes it louder");

    keys.setAvailableRange (24, 96);
    keys.setLowestVisibleKey (24);
    keys.setOctaveForMiddleC (3);
    keys.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd9d6cf));
    keys.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff16171a));
    keys.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff2a2b2f));
    keys.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.25f));
    keys.setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, panel2);
    keys.setWantsKeyboardFocus (false);
    addAndMakeVisible (keys);

    setSize (980, 620);
    startTimerHz (20);
    timerCallback();
}

ThallEditor::~ThallEditor()
{
    for (auto* s : { &release, &velocity, &volume })
        s->setLookAndFeel (nullptr);
}

bool ThallEditor::kit() const { return proc.apvts.getRawParameterValue ("mode")->load() > 0.5f; }
int ThallEditor::currentSound() const { return juce::jlimit (0, numSounds - 1, (int) proc.apvts.getRawParameterValue ("sound")->load()); }

void ThallEditor::setParam (const juce::String& id, float plain)
{
    if (auto* prm = proc.apvts.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
        prm->endChangeGesture();
    }
    timerCallback();
}

void ThallEditor::preview (int note)
{
    proc.keyboard.noteOn (1, note, 0.85f);
    juce::Timer::callAfterDelay (380, [sp = juce::Component::SafePointer<ThallEditor> (this), note]
    {
        if (sp) sp->proc.keyboard.noteOff (1, note, 0.0f);
    });
}

void ThallEditor::pickSound (int index)
{
    const auto& info = sound (index);
    if (kit())
    {
        preview (kitBase + index);
        return;
    }
    const bool riffy = info.cat == bass || info.cat == lead;
    if (info.cat != sound (currentSound()).cat)
    {
        // sensible playing defaults for the kind of sound: riffs are gated and mono
        setParam ("gate", riffy ? 1.0f : 0.0f);
        setParam ("mono", riffy ? 1.0f : 0.0f);
    }
    setParam ("sound", (float) index);
    // the new sound is being made on a background thread; play it once it's ready
    juce::Timer::callAfterDelay (info.pitched ? 160 : 40, [sp = juce::Component::SafePointer<ThallEditor> (this)] { if (sp) sp->preview (60); });
}

void ThallEditor::selectCategory (int cat, bool)
{
    shownCat = cat;
    repaint();
}

int ThallEditor::categoryAt (juce::Point<int> p) const
{
    if (! catArea.contains (p)) return -1;
    const int i = (p.y - catArea.getY()) / 52;
    return i >= 0 && i < numCategories ? i : -1;
}

int ThallEditor::soundAt (juce::Point<int> p) const
{
    if (! listArea.contains (p)) return -1;
    const int i = (p.y - listArea.getY()) / 58;
    if (i < 0 || i >= countOf ((Category) shownCat)) return -1;
    return firstSoundOf ((Category) shownCat) + i;
}

void ThallEditor::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked()) return;
    if (auto c = categoryAt (e.getPosition()); c >= 0) { selectCategory (c, true); return; }
    if (auto s = soundAt (e.getPosition()); s >= 0) { pickSound (s); repaint(); }
}

void ThallEditor::mouseMove (const juce::MouseEvent& e)
{
    auto hs = soundAt (e.getPosition()), hc = categoryAt (e.getPosition());
    if (hs != hoverSound || hc != hoverCat) { hoverSound = hs; hoverCat = hc; repaint(); }
    setMouseCursor (hs >= 0 || hc >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void ThallEditor::timerCallback()
{
    const bool k = kit();
    playBtn.setStyle (k ? Pill::Style::secondary : Pill::Style::primary);
    kitBtn.setStyle (k ? Pill::Style::primary : Pill::Style::secondary);
    playBtn.setAccent (cream); kitBtn.setAccent (cream);

    auto on = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load() > 0.5f; };
    gateBtn.setStyle (on ("gate") ? Pill::Style::primary : Pill::Style::secondary);
    monoBtn.setStyle (on ("mono") ? Pill::Style::primary : Pill::Style::secondary);
    gateBtn.setAccent (accent()); monoBtn.setAccent (accent());
    gateBtn.setEnabled (! k); monoBtn.setEnabled (! k);
    release.setEnabled (! k && on ("gate"));

    const int oct = (int) proc.apvts.getRawParameterValue ("octave")->load();
    for (int i = 0; i < octBtns.size(); ++i)
    {
        octBtns[i]->setStyle (i - 2 == oct ? Pill::Style::primary : Pill::Style::secondary);
        octBtns[i]->setAccent (accent());
        octBtns[i]->setEnabled (! k);
    }
    const int key = (int) proc.apvts.getRawParameterValue ("key")->load();
    for (int i = 0; i < keyBtns.size(); ++i)
    {
        keyBtns[i]->setStyle (i == key ? Pill::Style::primary : Pill::Style::secondary);
        keyBtns[i]->setAccent (accent());
        keyBtns[i]->setEnabled (k);
    }
    for (auto* s : { &release, &velocity, &volume })
        s->setColour (juce::Slider::rotarySliderFillColourId, accent());
    keys.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, accent().withAlpha (0.75f));
    keys.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent().withAlpha (0.25f));
    repaint (getLocalBounds().removeFromTop (kTop));
    repaint (listArea);
}

void ThallEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    const bool k = kit();
    const int cur = currentSound();

    // ---- title bar ----
    auto bar = getLocalBounds().removeFromTop (kTop).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1a1a1d), 0, 0, juce::Colour (0xff121214), 0, (float) kTop, false));
    g.fillRect (bar);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect (bar.withTop (bar.getBottom() - 1.0f));
    drawGem (g, { 24.0f, 16.0f, 20.0f, 21.0f });
    g.setColour (text);
    g.setFont (font (14.0f, true, 0.32f));
    g.drawText ("OBSIDIAN", 56, 0, 120, kTop, juce::Justification::left);
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.fillRect (178.0f, 18.0f, 1.0f, 18.0f);
    g.setColour (juce::Colour (0xffb9b4a8));
    g.setFont (font (14.0f, false, 0.42f));
    g.drawText ("THALLSTEP", 192, 0, 160, kTop, juce::Justification::left);

    // right: what's playing + tempo
    auto info = juce::Rectangle<float> ((float) getWidth() - 300.0f, 12.0f, 276.0f, 30.0f);
    g.setColour (well);
    g.fillRoundedRectangle (info, 9.0f);
    const int ln = proc.lastNote.load();
    const bool playing = proc.activeVoices.load() > 0;
    g.setColour (playing ? accent() : juce::Colour (0xff2c2c31));
    g.fillEllipse (info.getX() + 14.0f, info.getCentreY() - 3.0f, 6.0f, 6.0f);
    g.setColour (muted);
    g.setFont (font (10.0f, true, 0.2f));
    g.drawText ("MIDI", info.withTrimmedLeft (28).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (text);
    juce::String now = ln < 0 ? juce::String ("-") : noteName (ln);
    if (k && ln >= kitBase && ln < kitBase + numSounds) now << "  " << juce::String (sound (ln - kitBase).name).toUpperCase();
    g.drawText (now, info.withTrimmedLeft (66).withTrimmedRight (80).toNearestInt(), juce::Justification::centredLeft, true);
    g.setColour (muted);
    g.drawText (juce::String (proc.hostBpm.load(), 0) + " BPM", info.withTrimmedRight (14).toNearestInt(), juce::Justification::centredRight);

    // ---- categories ----
    for (int c = 0; c < numCategories; ++c)
    {
        auto r = juce::Rectangle<int> (catArea.getX(), catArea.getY() + c * 52, catArea.getWidth(), 46).toFloat();
        const bool sel = c == shownCat, has = sound (cur).cat == c && ! k;
        g.setColour (sel ? panel2.brighter (0.05f) : (hoverCat == c ? panel2 : panel));
        g.fillRoundedRectangle (r, 10.0f);
        if (sel) { g.setColour (categoryColour (c).withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f); }
        g.setColour (categoryColour (c));
        g.fillRoundedRectangle (r.getX() + 16.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f, 3.0f);
        g.setColour (sel ? text : muted);
        g.setFont (font (14.0f, true));
        g.drawText (categoryName ((Category) c), r.withTrimmedLeft (38).toNearestInt(), juce::Justification::centredLeft);
        if (has)
        {
            g.setColour (categoryColour (c));
            g.fillEllipse (r.getRight() - 20.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
        }
    }

    // ---- sounds of the shown category ----
    g.setColour (dim);
    g.setFont (font (10.0f, true, 0.24f));
    g.drawText (k ? juce::String ("KIT: EVERY SOUND ON ITS OWN KEY, IN ") + kKeyNames[(int) proc.apvts.getRawParameterValue ("key")->load()]
                  : juce::String ("PLAY: CLICK A SOUND, THEN PLAY IT ON YOUR KEYS"),
                listArea.getX(), kTop + 14, listArea.getWidth(), 16, juce::Justification::left);
    const int first = firstSoundOf ((Category) shownCat), count = countOf ((Category) shownCat);
    const auto ac = categoryColour (shownCat);
    for (int i = 0; i < count; ++i)
    {
        const int s = first + i;
        auto r = juce::Rectangle<int> (listArea.getX(), listArea.getY() + i * 58, listArea.getWidth(), 50).toFloat();
        const bool sel = ! k && s == cur;
        g.setColour (sel ? ac.withAlpha (0.16f) : (hoverSound == s ? panel2 : panel));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (sel ? ac : juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, sel ? 1.5f : 1.0f);
        // play triangle
        juce::Path tri;
        auto t = juce::Rectangle<float> (r.getX() + 18.0f, r.getCentreY() - 6.0f, 10.0f, 12.0f);
        tri.addTriangle (t.getTopLeft(), t.getBottomLeft(), { t.getRight(), t.getCentreY() });
        g.setColour (sel || hoverSound == s ? ac : muted);
        g.fillPath (tri);
        g.setColour (text);
        g.setFont (font (16.0f, sel));
        g.drawText (sound (s).name, r.withTrimmedLeft (44).toNearestInt(), juce::Justification::centredLeft);
        juce::String tags;
        if (k) tags = "KEY " + noteName (kitBase + s);
        else
        {
            if (sound (s).pitched) tags << "IN TUNE";
            if (sound (s).tempo)   tags << (tags.isEmpty() ? juce::String() : juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  "))) << "FOLLOWS TEMPO";
        }
        g.setColour (sel ? ac : dim);
        g.setFont (font (10.0f, true, 0.16f));
        g.drawText (tags, r.withTrimmedRight (18).toNearestInt(), juce::Justification::centredRight);
    }

    // ---- side panel labels ----
    g.setFont (font (10.0f, true, 0.24f));
    auto label = [&] (const juce::String& s, juce::Rectangle<int> above, bool enabled = true)
    {
        g.setColour (enabled ? muted : dim);
        g.drawText (s, above.getX(), above.getY() - 20, above.getWidth() + 60, 16, juce::Justification::left);
    };
    label ("MODE", playBtn.getBounds());
    label ("OCTAVE", octBtns[0]->getBounds(), ! k);
    label ("KIT KEY", keyBtns[0]->getBounds(), k);
    label ("PLAYING", gateBtn.getBounds(), ! k);
    g.setColour (muted);
    for (auto* s : { &release, &velocity, &volume })
    {
        auto r = s->getBounds();
        auto name = s == &release ? "RELEASE" : s == &velocity ? "VELOCITY" : "VOLUME";
        g.setColour (s->isEnabled() ? muted : dim);
        g.drawText (name, r.getX() - 10, r.getBottom() - 2, r.getWidth() + 20, 14, juce::Justification::centred);
    }

    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (sideArea.getX() - 22, kTop + 18, 1, sideArea.getHeight() - 10);
}

void ThallEditor::paintOverChildren (juce::Graphics& g)
{
    if (! proc.soundsReady())
    {
        g.setColour (muted);
        g.setFont (font (11.0f, true, 0.2f));
        g.drawText ("MAKING SOUNDS...", listArea.getX(), getHeight() - kKeysH - 28, 300, 16, juce::Justification::left);
    }
    // KIT mode: show which keys hold sounds
    if (kit())
    {
        for (int s = 0; s < numSounds; ++s)
        {
            auto r = keys.getRectangleForKey (kitBase + s);
            if (r.isEmpty()) continue;
            r = r.translated ((float) keys.getX(), (float) keys.getY());
            g.setColour (categoryColour (sound (s).cat));
            g.fillRect (r.getX() + 2.0f, r.getBottom() - 5.0f, r.getWidth() - 4.0f, 3.0f);
        }
    }
}

void ThallEditor::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (kTop);
    keys.setBounds (r.removeFromBottom (kKeysH).reduced (24, 10));
    keys.setKeyWidth (juce::jmax (10.0f, (float) keys.getWidth() / 43.0f));
    r.reduce (24, 0);
    catArea = r.removeFromLeft (200).withTrimmedTop (40);
    r.removeFromLeft (20);
    sideArea = r.removeFromRight (260).withTrimmedTop (18);
    r.removeFromRight (44);
    listArea = r.withTrimmedTop (40);

    auto s = sideArea;
    auto row = [&] (int h, int gapAbove) { s.removeFromTop (gapAbove); return s.removeFromTop (h); };
    auto m = row (34, 22);
    playBtn.setBounds (m.removeFromLeft (124)); m.removeFromLeft (12); kitBtn.setBounds (m.removeFromLeft (124));
    auto o = row (32, 30);
    for (auto* b : octBtns) { b->setBounds (o.removeFromLeft (48)); o.removeFromLeft (5); }
    auto k1 = row (26, 30), k2 = row (26, 5);
    for (int i = 0; i < 12; ++i)
    {
        auto& line = i < 6 ? k1 : k2;
        keyBtns[i]->setBounds (line.removeFromLeft (39));
        line.removeFromLeft (5);
    }
    auto gm = row (34, 30);
    gateBtn.setBounds (gm.removeFromLeft (124)); gm.removeFromLeft (12); monoBtn.setBounds (gm.removeFromLeft (124));
    auto kn = row (78, 16);
    const int kw = kn.getWidth() / 3;
    release.setBounds (kn.removeFromLeft (kw).withSizeKeepingCentre (70, 70));
    velocity.setBounds (kn.removeFromLeft (kw).withSizeKeepingCentre (70, 70));
    volume.setBounds (kn.withSizeKeepingCentre (70, 70));
}
}
