// =============================================================================
//  The standalone OBSIDIAN.exe: our own window around the plugin (same idea as
//  the Obsidian app, plugin/Source/Standalone/StandaloneApp.cpp):
//   * no JUCE "Options" bar: the gear in the bar under the amp opens the
//     audio settings (device, inputs, buffer size)
//   * the input is never muted (it's an amp)
//   * first launch: picks ASIO if a driver is installed (e.g. Focusrite USB ASIO)
// =============================================================================
#include <juce_audio_plugin_client/juce_audio_plugin_client.h>

#if JucePlugin_Build_Standalone

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "../PluginProcessor.h"

namespace obsamp
{
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (juce::StandalonePluginHolder& h, juce::PropertySet* props)
        : DocumentWindow ("OBSIDIAN", juce::Colour (0xff0b0b0c), DocumentWindow::allButtons), holder (h), settings (props)
    {
        setUsingNativeTitleBar (true);
        if (auto* p = holder.processor.get())
        {
            editor.reset (p->createEditorIfNeeded());
            if (editor != nullptr)
            {
                setContentNonOwned (editor.get(), true);
                getConstrainer()->setFixedAspectRatio ((double) editor->getWidth() / juce::jmax (1, editor->getHeight()));
            }
        }
        setResizable (true, false);
        setResizeLimits (590, 274, 2360, 1096);
        if (settings != nullptr && settings->containsKey ("windowPos"))
            restoreWindowStateFromString (settings->getValue ("windowPos"));
        else
            centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    ~MainWindow() override
    {
        if (settings != nullptr) settings->setValue ("windowPos", getWindowStateAsString());
        clearContentComponent();
        editor.reset();
    }
    void closeButtonPressed() override  { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
private:
    juce::StandalonePluginHolder& holder;
    juce::PropertySet* settings;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
};

class StandaloneApp : public juce::JUCEApplication
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "standalone";
        o.filenameSuffix = ".settings";
        o.folderName = "OBSIDIAN amp";
        o.osxLibrarySubFolder = "Application Support";
        props.setStorageParameters (o);
    }

    const juce::String getApplicationName() override       { return "OBSIDIAN"; }
    const juce::String getApplicationVersion() override    { return OBSIDIAN_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return false; }
    void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) window->toFront (true); }

    void initialise (const juce::String&) override
    {
        auto* settings = props.getUserSettings();
        const bool firstRun = ! settings->containsKey ("audioSetup");
        holder = std::make_unique<juce::StandalonePluginHolder> (settings, false, juce::String(), nullptr,
                                                                 juce::Array<juce::StandalonePluginHolder::PluginInOuts>(), false);
        holder->getMuteInputValue().setValue (false);
        if (firstRun) preferAsio();
        standaloneDevices = &holder->deviceManager;
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) return;   // headless: audio only
        window = std::make_unique<MainWindow> (*holder, settings);
    }

    void shutdown() override
    {
        if (holder != nullptr) { holder->savePluginState(); holder->saveAudioDeviceState(); }
        window = nullptr;
        standaloneDevices = nullptr;
        holder = nullptr;
        props.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (holder != nullptr) holder->savePluginState();
        quit();
    }

private:
    /** On the very first launch, use ASIO when a driver is present (lowest latency). */
    void preferAsio()
    {
        auto& dm = holder->deviceManager;
        for (auto* type : dm.getAvailableDeviceTypes())
        {
            if (type->getTypeName() != "ASIO") continue;
            type->scanForDevices();
            const auto names = type->getDeviceNames();
            if (names.isEmpty()) return;
            dm.setCurrentAudioDeviceType ("ASIO", true);
            juce::AudioDeviceManager::AudioDeviceSetup s;
            dm.getAudioDeviceSetup (s);
            s.inputDeviceName = s.outputDeviceName = names[0];
            s.useDefaultInputChannels = s.useDefaultOutputChannels = true;
            s.bufferSize = 128;
            if (dm.setAudioDeviceSetup (s, true).isNotEmpty())
            {
                s.bufferSize = 256;
                dm.setAudioDeviceSetup (s, true);
            }
            holder->saveAudioDeviceState();
            return;
        }
    }

    juce::ApplicationProperties props;
    std::unique_ptr<juce::StandalonePluginHolder> holder;
    std::unique_ptr<MainWindow> window;
};
} // namespace obsamp

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new obsamp::StandaloneApp(); }

#endif
