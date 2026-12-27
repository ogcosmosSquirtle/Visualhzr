#pragma once

#include "ThemeHistory.h"

namespace suite
{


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
    struct Kept;
    std::unique_ptr<Kept> kept;
    JUCE_DECLARE_NON_COPYABLE (ThemeThumbnailKeeper)
};

/**
    Side panel to choose a theme, and to make one's own without knowing the name of anything.

    - the first page shows every theme: one click puts it on, everywhere, at once
    - "Customise" opens the theme that is on in four small tables: Colours (one colour for everything, or one part at a
      time: it is clicked in a picture of the instrument), Body, Screen and Art.  Nothing there is a name in a list that
      could be shown instead
    - nothing tried out is lost: every step can be undone, and a theme that was changed stays among the themes, under
      "Not saved yet", until it is saved or thrown away
    - themes are kept as small .json files, shared between users and between every plugin of the suite; none is replaced
      or deleted without a second word, and every button says what it did
*/
class ThemeEditor : public juce::Component,
                    private ThemeListener
{
public:
    ThemeEditor();
    ~ThemeEditor() override;

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;       // undo and redo

    /** Adds a theme file to the user's themes and puts it on. */
    void importFrom (const juce::File&);

    static constexpr int preferredWidth = 330;

private:
    friend class ThemeThumbnailKeeper;
    class Gallery;
    class Workshop;
    class PresetCard;
    static constexpr int shadow = 6;        // its left edge

    void themeChanged() override;
    void open (bool workshopPage);
    void showTab (int);
    void layoutPage();
    void bringIntoView (int top, int bottom);       // of the page
    void syncFooter();
    void showActive();                      // scrolls the list to the theme that is on
    void showMore();

    // what is done to the theme goes through here, so that all of it can be undone
    void step();                            // what comes next is one step (a click, or a whole drag)
    void edit (Theme);                      // the theme that is on, changed
    void choose (const Theme&, int draft);  // another one
    void undo();
    void redo();
    void remember (int made);
    detail::ThemeHistory::Step asItIs (int made) const;
    void restore (const detail::ThemeHistory::Step&);
    void put (const Theme&);
    void catchUp();                         // the last change of a drag, if it was still to come
    void adopt();
    void readLists();
    bool isListed (const Theme&) const;     // one of ours, or saved, exactly as it is
    const Theme& themeBefore() const;       // what the theme that is on was made of
    std::pair<Theme, bool> cameFrom (int draft) const;      // where throwing it away leads, and whether it was made of that one
    juce::String typedName() const;
    void showName();

    void doSave();
    void doImport();
    void doExport();
    void doDelete (const juce::String& name);
    void throwAway (int draft);

    /** One or two lines above the buttons, for a few seconds: what was done, or why it was not. */
    void say (const juce::String& text, bool warning = false);
    /** What cannot be undone takes a second click: the first one only says what the next will do. */
    bool confirmed (const juce::String& action, const juce::String& question);

    juce::SharedResourcePointer<detail::ThemeHistory> history;
    std::optional<Theme> waiting;
    double lastPut = 0.0, apart = 32.0;     // when the last one was made, and the least time between two while dragging (ms)
    bool toBeShown = false, nameTyped = false;      // (`nameTyped`: a name was typed that is not the theme's yet)
    double askedAt = 0.0;
    std::vector<Theme> usersThemes;         // as they were when last read (every look at them reads the files)

    IconButton closeButton { Icon::close, "Close the themes (T)" }, backButton { Icon::back, "Back to the themes" },
               undoButton { Icon::undo, "Undo" }, redoButton { Icon::redo, "Do it again" }, moreButton { Icon::menu, "Import, export and delete" };
    Segmented tabs { { "Colours", "Body", "Screen", "Art" }, { "Every colour", "What the instrument is made of", "Lines and displays", "The pictures that move with the music" } };
    juce::Viewport viewport;

    /** What was done, over the foot of the page (nothing under it moves); a click puts it away. */
    struct Notice : public juce::Component, private ThemeListener
    {
        std::function<void()> onClick;
        void set (const juce::String&, bool isWarning);
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override     { if (onClick) onClick(); }
    private:
        void themeChanged() override                        { repaint(); }
        juce::String text;
        bool warning = false;
    };
    Notice notice;
    std::unique_ptr<Gallery> gallery;
    std::unique_ptr<Workshop> workshop;

    juce::TextEditor nameField;
    juce::TextButton customiseButton, saveButton { "Save" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String asked;                     // the action waiting for its second click
    juce::String galleryShows;              // the tiles that were made
    bool opened = false, customising = false, stepBegins = true, ownChange = false;
    int messageId = 0, galleryAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThemeEditor)
};

} // namespace suite
