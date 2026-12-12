#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

/**
    See-through mode for the detached monitors and the mini bar.

    A global shortcut (works while another app has the focus, e.g. the browser;
    default Ctrl+Alt+V, changeable in Settings) makes every floating Visualhzr
    window faint and click-through, so whatever is behind it can be used
    without moving it.  The same shortcut brings them back.
*/
class GhostMode : public juce::ChangeBroadcaster,
                  private juce::Timer
{
public:
    GhostMode();
    ~GhostMode() override;

    bool isActive() const noexcept         { return active; }
    void setActive (bool);
    void toggle()                          { setActive (! active); }

    juce::KeyPress getKey() const          { return key; }
    void setKey (const juce::KeyPress&);
    static juce::KeyPress defaultKey();

    /** Applies the current state to one floating window (alpha + mouse pass-through). */
    void applyTo (juce::Component& window) const;

    static constexpr float ghostAlpha = 0.3f;

private:
    void timerCallback() override;

    juce::SharedResourcePointer<suite::ThemeManager> manager;   // suite-wide settings file
    juce::KeyPress key;
    bool active = false, wasDown = false;
};

/** Keeps one floating window in step with the see-through mode (member of the window). */
class GhostFollower : private juce::ChangeListener
{
public:
    explicit GhostFollower (juce::Component& w) : window (w)   { ghost->addChangeListener (this); }
    ~GhostFollower() override                                   { ghost->removeChangeListener (this); }
    void apply()                                                { ghost->applyTo (window); }
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override   { apply(); }
    juce::Component& window;
    juce::SharedResourcePointer<GhostMode> ghost;
};

namespace ghost
{
    /** Is this key combination held right now, whichever app has the focus? (platform code) */
    bool isComboDown (const juce::KeyPress&);
    /** Let mouse clicks pass through the window to whatever is behind it (platform code). */
    void setClickThrough (juce::Component& window, bool);
    /** Puts an always-on-top window back at the top of the always-on-top windows, without taking the
        focus (Windows can let another window cover it, e.g. one that turns itself topmost). */
    void keepOnTop (juce::Component& window);
}

} // namespace visualhzr
