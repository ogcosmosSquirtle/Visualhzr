#pragma once

#ifndef SUITE_DATA_FOLDER_NAME
 #define SUITE_DATA_FOLDER_NAME "Visualhzr"
#endif

namespace suite
{

//==============================================================================
/**
    One theme for the whole suite.

    Use it through juce::SharedResourcePointer<ThemeManager>: every plugin
    instance loaded in the same process shares the same object, so editing the
    theme in one window instantly restyles every other window (and every other
    plugin of the pack).  The active theme is also written to disk and the file
    is watched, so hosts that run plugins in separate processes stay in sync.

    Files live in the user's application-data folder:
        <appdata>/Visualhzr/current-theme.json
        <appdata>/Visualhzr/Themes/<name>.json     (user themes)
*/
class ThemeManager : public juce::ChangeBroadcaster,
                     private juce::Timer
{
public:
    /** `dataFolder`: where it keeps its files (tests give one of their own; none: the user's). */
    explicit ThemeManager (juce::File dataFolder = {});
    ~ThemeManager() override;

    /** The active theme's data (what is saved and edited). */
    const Theme& current() const noexcept    { return theme; }

    /** The active theme as every window draws it: see Theme::legible().  Message thread. */
    const Theme& shown() const
    {
        if (! shownValid) { shownTheme = theme.legible(); shownValid = true; }
        return shownTheme;
    }

    /** Applies a theme everywhere (live).  Persisted to disk shortly after. */
    void setCurrent (const Theme& t);

    /** Factory presets followed by the user's own themes. */
    std::vector<Theme> getAllThemes() const;
    std::vector<Theme> getUserThemes() const;

    bool hasUserTheme (const juce::String& name) const;

    /** `wanted`, or "wanted 2", "wanted 3"...: the first name no theme has yet. */
    juce::String freeName (const juce::String& wanted) const;

    /** A theme that was changed by hand: a factory one becomes a new theme, with a name of its own (so that saving
        it never lands on an earlier variation of the same factory theme). */
    Theme asUserTheme (Theme t) const;

    /** Saves it with the user's themes and puts it on.  Replaces the user's theme with that name; a factory theme's
        name becomes a free one (`t` tells which). */
    juce::Result saveUserTheme (Theme& t);

    /** To the computer's bin, where there is one. */
    juce::Result deleteUserTheme (const juce::String& name);
    juce::Result exportTheme (const Theme& t, const juce::File& file) const;

    struct Import
    {
        juce::Result result = juce::Result::ok();
        Theme theme;                              // as it is in the list now
        bool added = false, renamed = false;      // not added: it was there already.  Renamed: another one had its name
    };
    /** Adds a theme file to the user's themes and puts it on - never in the place of a theme they already have. */
    Import importTheme (const juce::File& file);

    juce::File getDataFolder() const;
    juce::File getThemesFolder() const;

    /** Suite-wide preferences shared by every plugin (e.g. UI scale). */
    juce::PropertiesFile& getSuiteSettings();

private:
    void timerCallback() override;
    void writeCurrentToDisk();
    void reloadFromDiskIfChanged();
    juce::File getCurrentThemeFile() const;
    struct Stored { juce::File file; Theme theme; };
    std::vector<Stored> stored() const;                           // the user's themes and their files, every name different
    juce::File fileFor (const juce::String& themeName) const;     // the one it is in, or the one it would be saved to
    static juce::String sanitiseFileName (const juce::String&);

    juce::File folder;
    Theme theme;
    mutable Theme shownTheme;
    mutable bool shownValid = false;
    bool dirty = false;
    int  ticksSinceChange = 0;
    juce::Time lastKnownFileTime;
    std::unique_ptr<juce::PropertiesFile> suiteSettings;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThemeManager)
};

//==============================================================================
/** Mix-in for components that need to restyle when the theme changes. */
class ThemeListener : private juce::ChangeListener
{
public:
    ThemeListener()             { manager->addChangeListener (this); }
    ~ThemeListener() override   { manager->removeChangeListener (this); }

    const Theme& theme() const              { return manager->shown(); }
    ThemeManager& themeManager() noexcept   { return *manager; }

protected:
    virtual void themeChanged() = 0;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override  { themeChanged(); }
    juce::SharedResourcePointer<ThemeManager> manager;
};

} // namespace suite
