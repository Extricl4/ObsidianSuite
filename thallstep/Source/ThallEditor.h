#pragma once
#include "ThallProcessor.h"
#include "Look.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace thall
{
juce::Colour categoryColour (int cat);

class ThallEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ThallEditor (ThallProcessor&);
    ~ThallEditor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    struct KnobLook : juce::LookAndFeel_V4
    {
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    };

    void timerCallback() override;
    void selectCategory (int cat, bool preview);
    void pickSound (int index);
    void preview (int note);
    int soundAt (juce::Point<int>) const;
    int categoryAt (juce::Point<int>) const;
    bool kit() const;
    int currentSound() const;
    juce::Colour accent() const { return categoryColour (shownCat); }
    void setParam (const juce::String& id, float plainValue);

    ThallProcessor& proc;
    KnobLook knobLook;
    int shownCat = 0, hoverSound = -1, hoverCat = -1;
    juce::Rectangle<int> catArea, listArea, sideArea;

    look::Pill playBtn { "PLAY" }, kitBtn { "KIT" }, gateBtn { "GATE" }, monoBtn { "MONO" };
    juce::OwnedArray<look::Pill> octBtns, keyBtns;
    juce::Slider release, velocity, volume;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aRel, aVel, aVol;
    juce::MidiKeyboardComponent keys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThallEditor)
};
}
