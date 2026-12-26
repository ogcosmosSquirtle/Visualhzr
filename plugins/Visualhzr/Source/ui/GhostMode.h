#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

namespace ghost
{
    /** The shortcut that works whichever program has the focus (platform code). */
    class HotKey
    {
    public:
        HotKey();
        ~HotKey();
        /** (An invalid one: none; every other program has it to itself.) */
        void set (const juce::KeyPress&);
        /** Another program has this shortcut: ours does not get it. */
        bool isTaken() const;
        std::function<bool()> isOn;                 // what it switches is on now
        std::function<void (bool)> onChange;        // it was pressed: this is how it should be from now on
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        JUCE_DECLARE_NON_COPYABLE (HotKey)
    };
}

/**
    See-through mode for the detached monitors and the mini bar.

    A global shortcut (works while another app has the focus, e.g. the browser;
    default Ctrl+Alt+V, changeable in Settings) makes every floating Visualhzr
    window faint and click-through, so whatever is behind it can be used
    without moving it.  The same shortcut brings them back.  How faint: a
    slider in Settings.
*/
class GhostMode : public juce::ChangeBroadcaster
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
    bool isKeyTaken() const                { return hotKey.isTaken(); }

    /** Applies the current state to one floating window (alpha + mouse pass-through). */
    void applyTo (juce::Component& window) const;

    /** How much of what is behind shows through a window then, in per cent; remembered on this computer. */
    int getClearness() const               { return clearness; }
    void setClearness (int percent);
    static constexpr int least = 10, most = 95, usual = 70;       // (never quite gone: one could not find it again)

    /** While its slider is dragged: the windows show it, without letting the mouse through. */
    void setTrying (bool);

    /** A window that this is for came, or went.  Without any the shortcut is left to the other programs. */
    void windowCame()                      { if (++windows == 1) hotKey.set (key); }
    void windowWent()                      { if (--windows == 0) hotKey.set ({}); }

private:
    juce::SharedResourcePointer<suite::ThemeManager> manager;   // suite-wide settings file
    juce::KeyPress key;
    int clearness = usual, windows = 0;
    bool active = false, trying = false;
    ghost::HotKey hotKey;
};

/** Keeps one floating window in step with the see-through mode (member of the window). */
class GhostFollower : private juce::ChangeListener
{
public:
    explicit GhostFollower (juce::Component& w) : window (w)   { ghost->addChangeListener (this); ghost->windowCame(); }
    ~GhostFollower() override                                   { ghost->windowWent(); ghost->removeChangeListener (this); }
    void apply()                                                { ghost->applyTo (window); }
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override   { apply(); }
    juce::Component& window;
    juce::SharedResourcePointer<GhostMode> ghost;
};

namespace ghost
{
    /** Let mouse clicks pass through the window to whatever is behind it (platform code). */
    void setClickThrough (juce::Component& window, bool);
    /** Puts an always-on-top window back at the top of the always-on-top windows, without taking the
        focus (Windows can let another window cover it, e.g. one that turns itself topmost). */
    void keepOnTop (juce::Component& window);
    /** For the diagnostics: how often that was needed, and because of what. */
    juce::String keptOnTop();
    /** Nothing of this window can be seen: minimised, on another desktop, or wholly behind other windows (platform code;
        false where the system does not tell). */
    bool nothingShows (juce::Component& window);
    /** Tools: behave as if other windows covered these of ours. */
    inline std::function<bool (juce::Component&)> pretendCovered;
}

/** Whether a window is out of sight just now, asked a few times a second: nobody sees it move then, and a few pictures a
    second are enough (its histories go on, and who records it from behind other windows still gets it). */
class OutOfSight
{
public:
    bool check (juce::Component& window)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - asked < (hidden ? 60.0 : 300.0)) return hidden;
        asked = now;
        return hidden = (ghost::pretendCovered != nullptr && ghost::pretendCovered (window)) || ghost::nothingShows (window);
    }
    /** Pictures a second for a window: as wished, or hardly any. */
    double rate (juce::Component& window, double wished)     { return check (window) ? 10.0 : wished; }
private:
    double asked = 0.0;
    bool hidden = false;
};

} // namespace visualhzr
