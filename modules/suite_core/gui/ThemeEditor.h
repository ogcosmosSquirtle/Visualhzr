#pragma once

namespace suite
{

namespace detail { struct ThemeThumbCache; }

/** Keeps the theme selector's pictures between openings: hold one for as long as the plugin window is
    open (without it every opening drew every theme's picture again - most of a second). */
class ThemeThumbnailKeeper
{
public:
    ThemeThumbnailKeeper();
    ~ThemeThumbnailKeeper();

    /** Has every theme's picture made in the background, for a selector this wide: it then opens with all of them. */
    void prepare (int editorWidth, float scale);

private:
    std::unique_ptr<juce::SharedResourcePointer<detail::ThemeThumbCache>> cache;
    JUCE_DECLARE_NON_COPYABLE (ThemeThumbnailKeeper)
};

/**
    Side panel to browse, tweak, create and share themes.

    - one click on a preset card applies it (live, every open window follows)
    - "ONE COLOUR" builds a complete coherent theme from a single accent
    - every colour role can be edited with a picker; style sliders for glow,
      beam width, phosphor persistence, roundness and CRT scanlines
    - save / import / export as small .json files (shareable between users and
      between every plugin of the suite); nothing is replaced or deleted with one
      click, and every button says what it did
*/
class ThemeEditor : public juce::Component,
                    private ThemeListener
{
public:
    ThemeEditor();
    ~ThemeEditor() override;

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredWidth = 330;

private:
    friend class ThemeThumbnailKeeper;
    class Content;
    class PresetCard;
    class ColourRow;

    void themeChanged() override;
    void rebuild();
    void openColourPicker (juce::Colour initial, juce::Rectangle<int> screenArea, std::function<void (juce::Colour)> onChange);
    void doSave();
    void doImport();
    void doExport();
    void doDelete (const juce::String& name);

    /** One or two lines above the buttons, for a few seconds: what was done, or why it was not. */
    void say (const juce::String& text, bool warning = false);
    /** What cannot be undone takes a second click: the first one only says what the next will do. */
    bool confirmed (const juce::String& action, const juce::String& question);
    void showActive();                  // scrolls the list to the theme that is on

    IconButton closeButton { Icon::close, "Close the theme editor (T)" };
    draw::ChassisCache body;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;

    juce::TextEditor nameField;
    juce::TextButton saveButton { "SAVE" }, importButton { "IMPORT" }, exportButton { "EXPORT" }, deleteButton { "DELETE" };
    std::unique_ptr<juce::FileChooser> chooser;
    int lastThemeCount = -1;
    juce::String message, asked;        // `asked`: the action waiting for its second click
    bool messageIsWarning = false, opened = false;
    int messageId = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThemeEditor)
};

} // namespace suite
