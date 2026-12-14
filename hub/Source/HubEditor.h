#pragma once
#include "HubProcessor.h"
#include "Look.h"
#include <set>

namespace hub
{
class HubEditor;

// One instrument in the library: name, what it is, which version you have, and OPEN / INSTALL / UPDATE.
class InstrumentCard : public juce::Component
{
public:
    InstrumentCard (HubEditor&, const Instrument&);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

    Instrument info;

private:
    HubEditor& owner;
    look::Pill primary, secondary, daw { {}, look::Pill::Style::ghost };
    juce::String status;
    juce::Colour statusColour = look::muted;
    float progress = -1.0f;
    juce::String jobText;
    bool loaded = false, installed = false;
};

class LibraryView : public juce::Component
{
public:
    explicit LibraryView (HubEditor&);
    void rebuild (const juce::Array<Instrument>&);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

    juce::OwnedArray<InstrumentCard> cards;
    juce::String note;          // a message line under the title (missing instrument, errors)
    juce::Colour noteColour = look::muted;

private:
    HubEditor& owner;
    look::Pill check { "CHECK FOR UPDATES" }, addFile { "ADD FROM FILE" };
    juce::Viewport viewport;
    juce::Component content;
    juce::StringArray ids;
};

class HubEditor : public juce::AudioProcessorEditor,
                  private juce::ChangeListener,
                  private juce::Timer,
                  private juce::ComponentListener
{
public:
    explicit HubEditor (HubProcessor&);
    ~HubEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // actions from the cards
    void openInstrument (const juce::String& id);
    void installInstrument (const juce::String& id);
    void installDawCopy (const juce::String& id);
    void addFromFile();
    void showLibrary (bool);
    void flash (const juce::String& msg, bool error = false);

    HubProcessor& proc;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void componentMovedOrResized (juce::Component&, bool, bool) override;
    void syncInnerEditor();
    void fitToInner();
    void refreshTop();
    void handleFinishedJobs();

    static constexpr int top = 54;
    LibraryView library;
    std::unique_ptr<juce::AudioProcessorEditor> innerEd;
    look::Pill libraryBtn { "LIBRARY" }, hubUpdate { "UPDATE HUB", look::Pill::Style::primary }, slotPill { {}, look::Pill::Style::ghost };
    std::unique_ptr<juce::FileChooser> chooser;
    std::set<std::shared_ptr<Library::Job>> handled;
    bool syncing = false;
    juce::String flashText;
    bool flashError = false;
    juce::int64 flashUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HubEditor)
};
}
