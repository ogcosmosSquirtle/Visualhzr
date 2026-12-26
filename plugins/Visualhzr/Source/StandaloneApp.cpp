/*
    The Standalone app.  Same as JUCE's default one, except that a waiting screen (the logo
    and "by hyzer") appears the instant the app is launched: opening the audio device and
    building the window happen afterwards, behind it, instead of in front of an empty screen.
*/
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <suite_core/suite_core.h>
#include <SuiteAssets.h>
#include "ui/PluginEditor.h"

namespace visualhzr
{

/** The HZR icon, set on the windows themselves: the taskbar shows it even when Windows
    does not pick it up from the .exe (icon cache, reinstall over an older version...). */
static juce::Image appIcon()
{
    static const auto img = juce::ImageCache::getFromMemory (SuiteAssets::icon_256_png, SuiteAssets::icon_256_pngSize);
    return img;
}

/** A small borderless window in the middle of the screen with the logo. */
class SplashWindow : public juce::Component,
                     private juce::Timer,
                     private suite::ThemeListener
{
public:
    SplashWindow()
    {
        setOpaque (true);
        setSize (560, 300);
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            setCentrePosition (d->userBounds.getCentre().toInt());
        addToDesktop (juce::ComponentPeer::windowHasDropShadow);
        if (auto* peer = getPeer()) peer->setIcon (appIcon());
        setVisible (true);
        toFront (false);
        shownAt = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    void paint (juce::Graphics& g) override
    {
        suite::draw::splash (g, getLocalBounds().toFloat(), theme(), (juce::Time::getMillisecondCounterHiRes() - shownAt) / 1000.0,
                             "VISUAL", "HZR", "by hyzer", "v" VHZ_VERSION_STRING);
        g.setColour (theme()[suite::Role::chassisEdge]);
        g.drawRect (getLocalBounds(), 1);
    }

    /** Make sure the logo is really on screen before the app gets busy. */
    void paintNow()
    {
        if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
    }

    void fadeOutAndClose (std::function<void()> done)
    {
        onClosed = std::move (done);
        fadeFrom = juce::Time::getMillisecondCounterHiRes();
    }

private:
    void timerCallback() override
    {
        repaint();
        if (fadeFrom < 0.0) return;
        const auto a = 1.0f - (float) ((juce::Time::getMillisecondCounterHiRes() - fadeFrom) / 180.0);
        if (a > 0.0f) { setAlpha (a); return; }
        stopTimer();
        setVisible (false);
        if (onClosed) { auto f = std::move (onClosed); f(); }   // may delete this
    }
    void themeChanged() override   { repaint(); }

    double shownAt = 0.0, fadeFrom = -1.0;
    std::function<void()> onClosed;
};

//==============================================================================
/** The program's window, without a title bar of its own: the app's top bar is one, in the look of the theme. */
class AppWindow final : public juce::StandaloneFilterWindow,
                        private suite::ThemeListener
{
public:
    AppWindow (const juce::String& title, juce::Colour background, std::unique_ptr<juce::StandalonePluginHolder> holder)
        : juce::StandaloneFilterWindow (title, background, std::move (holder))
    {
        // (without its bar the window is as much lower: the app keeps its size, which is also what gets remembered)
        const auto content = getContentComponent() != nullptr ? getContentComponent()->getBounds() : juce::Rectangle<int>();
        setTitleBarHeight (0);
        for (auto* c : getChildren()) if (auto* b = dynamic_cast<juce::Button*> (c)) b->setVisible (false);      // (JUCE's "Options", minimise, close)
        attach();
        if (! content.isEmpty()) setContentComponentSize (content.getWidth(), content.getHeight());
    }

    /** (all that shows of it is a thin edge) */
    void paint (juce::Graphics& g) override   { g.fillAll (theme()[suite::Role::chassisEdge]); }

    /** What lies under the mouse, for the system: dragging, snapping to the sides of the screen and shaking work as with any
        window (Windows). */
    WindowControlKind findControlAtPoint (juce::Point<float> p) const override
    {
        const auto kind = juce::StandaloneFilterWindow::findControlAtPoint (p);
        if (kind != WindowControlKind::client) return kind;
        if (auto* editor = currentEditor())
        {
            auto& bar = editor->windowBar();
            if (bar.isGrip (bar.getLocalPoint (this, p).roundToInt())) return WindowControlKind::caption;
        }
        return kind;
    }

private:
    VisualhzrEditor* currentEditor() const
    {
        auto* processor = getAudioProcessor();
        return processor != nullptr ? dynamic_cast<VisualhzrEditor*> (processor->getActiveEditor()) : nullptr;
    }

    void attach()
    {
        auto* editor = currentEditor();
        if (editor == nullptr) return;
        TopBar::Window w;
        w.minimise = [this] { setMinimised (true); };
        w.close    = [this] { closeButtonPressed(); };
        w.fillMenu = [this] (juce::PopupMenu& m)
        {
            m.addSectionHeader ("Visualhzr " VHZ_VERSION_STRING);
            auto add = [&] (const char* name, int what) { m.addItem (name, [safe = juce::Component::SafePointer<AppWindow> (this), what] { if (safe != nullptr) safe->choose (what); }); };
            add ("Audio input...", 1);
            m.addSeparator();
            add ("Save this setup...", 2);
            add ("Open a setup...", 3);
            add ("Start over: everything as it was at first", 4);
            m.addSeparator();
            add ("Close Visualhzr", 5);
        };
        editor->windowBar().setWindow (std::move (w));
    }

    void choose (int what)
    {
        if (what == 5) { closeButtonPressed(); return; }
        // (our own window for it: JUCE's also offers an output, MIDI and a test tone, which mean nothing here)
        if (what == 1) { if (auto* p = dynamic_cast<VisualhzrProcessor*> (getAudioProcessor())) p->showInputSettings(); return; }
        if (what != 4) { handleMenuResult (what); return; }
        question = juce::NativeMessageBox::showScopedAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Start over?")
                                               .withMessage ("The pages, the settings and the detached windows go back to how they were the first time. Your themes and clips stay.")
                                               .withButton ("Start over", 1).withButton ("Cancel", 0).withAssociatedComponent (this),
                                           [safe = juce::Component::SafePointer<AppWindow> (this)] (int button)
                                           {
                                               if (safe == nullptr || button != 1) return;
                                               safe->handleMenuResult (4);
                                               safe->attach();                                // (it has a new editor)
                                           });
    }

    void themeChanged() override   { repaint(); }

    juce::ScopedMessageBox question;
};

//==============================================================================
class StandaloneApp final : public juce::JUCEApplication
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName          = "~/.config";
       #else
        options.folderName          = "";
       #endif
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override              { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override           { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override                    { return true; }
    void anotherInstanceStarted (const juce::String&) override    {}

    void initialise (const juce::String&) override
    {
        {
            juce::SharedResourcePointer<suite::ThemeManager> m;
            suite::crashlog::install (m->getSuiteSettings().getFile().getSiblingFile ("last-crash.txt"),
                                      "Visualhzr " VHZ_VERSION_STRING " (" VHZ_BUILD_ID "), " + juce::SystemStats::getOperatingSystemName());
        }
        if (! juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            splash = std::make_unique<SplashWindow>();
            splash->paintNow();
        }
        // the heavy part (audio device, plugin window) runs once the logo is visible
        juce::Timer::callAfterDelay (splash != nullptr ? 30 : 0, [this] { openMainWindow(); });
    }

    void shutdown() override
    {
        splash = nullptr;
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (pluginHolder != nullptr)
            pluginHolder->savePluginState();
        if (mainWindow != nullptr)
            mainWindow->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay (100, []
            {
                if (auto app = juce::JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

private:
    void openMainWindow()
    {
        if (! juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            mainWindow = std::make_unique<AppWindow> (getApplicationName() + "  " VHZ_VERSION_STRING,
                                                                         juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                                                                         createPluginHolder());
            mainWindow->setVisible (true);
            if (auto* peer = mainWindow->getPeer()) peer->setIcon (appIcon());     // taskbar / alt-tab icon
            mainWindow->toFront (true);
        }
        else
        {
            pluginHolder = createPluginHolder();
        }

        if (splash != nullptr)
            splash->fadeOutAndClose ([this] { juce::MessageManager::callAsync ([this] { splash = nullptr; }); });
    }

    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
       #ifdef JucePlugin_PreferredChannelConfigurations
        constexpr juce::StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig (channels, juce::numElementsInArray (channels));
       #else
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channelConfig;
       #endif
        // no microphone at start (macOS would ask for it even to someone who only wants System audio):
        // the input is opened when "Audio input" is chosen as the source
        juce::AudioDeviceManager::AudioDeviceSetup noInput;
        noInput.useDefaultInputChannels = false;
        noInput.inputChannels.clear();
        return std::make_unique<juce::StandalonePluginHolder> (appProperties.getUserSettings(), false, juce::String{}, &noInput, channelConfig, false);
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<SplashWindow> splash;
    std::unique_ptr<AppWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
};

} // namespace visualhzr

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication()   { return new visualhzr::StandaloneApp(); }

#endif
