#pragma once

#include "Views.h"
#include "MeterBlocks.h"
#include "RecordControl.h"
#include "WindowGroup.h"
#include "Liquid.h"
#include "GhostMode.h"

namespace visualhzr
{

//==============================================================================
/** What a panel shows and where it sits (relative to the workspace, 0..1). */
enum class PanelKind { display = 0, levels = 1, block = 2 };

struct PanelSpec
{
    PanelKind kind = PanelKind::display;
    int type = 0;                        // ViewType for displays, MeterBlock::Kind for blocks
    juce::Rectangle<float> rel;          // x, y, w, h relative to the workspace
    int homePage = -1;                   // detached panels: the page they came from (they go back there)

    juce::String name() const;
    juce::var toVar() const;
    static PanelSpec fromVar (const juce::var&);
};

/** A page = one tab at the top: a free arrangement of any number of panels. */
struct Page
{
    juce::String name;
    std::vector<PanelSpec> panels;
};

namespace pages
{
    std::vector<Page> defaults();
    Page defaultPage (int index);
    std::vector<Page> load (const Settings&);
    juce::String serialise (const std::vector<Page>&);
}

//==============================================================================
/** The live component of a panel + how to update it each frame. */
struct PanelContent
{
    std::unique_ptr<juce::Component> component;
    std::function<void (bool fullRate)> frame;
    Display* display = nullptr;
};

PanelContent createPanelContent (const PanelSpec&, VisualhzrProcessor&);

class Workspace;

//==============================================================================
/** Hosts one panel's content and its "chrome": a header (drag to move, detach,
    close) that appears on hover and resize edges.  Everything else of the
    content stays fully interactive. */
class PanelFrame : public juce::Component,
                   private suite::ThemeListener
{
public:
    PanelFrame (Workspace&, const PanelSpec&, VisualhzrProcessor&);
    ~PanelFrame() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override  { updateHover(); }
    void mouseExit (const juce::MouseEvent&) override   { updateHover(); }
    void mouseMove (const juce::MouseEvent&) override   { updateHover(); }

    void frame (bool fullRate);
    void flashHighlight();
    void rebuildContent();

    PanelSpec spec;
    PanelContent content;

private:
    friend class Workspace;
    class Chrome;
    void updateHover();
    void themeChanged() override   { repaint(); }

    Workspace& workspace;
    VisualhzrProcessor& proc;
    std::unique_ptr<Chrome> chrome;
    std::unique_ptr<RecordControl> rec;     // monitors and level meters get a REC button
    bool hot = false;
    float flash = 0.0f;
};

//==============================================================================
/** The free canvas between the top bar and the status bar. */
class Workspace : public juce::Component,
                  private suite::ThemeListener
{
public:
    explicit Workspace (VisualhzrProcessor&);
    ~Workspace() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

    int  getNumPages() const noexcept            { return (int) pagesList.size(); }
    int  getPage() const noexcept                { return current; }
    juce::StringArray getPageNames() const;
    void setPage (int);
    /** Creates the panels of the current page (deferred so the window can appear at once). */
    void build();
    bool isBuilt() const noexcept   { return built; }
    void reloadFromSettings();

    void frame (bool fullRate);

    void addPanel (PanelSpec);
    /** Where a new panel of this kind goes: the biggest free space on the page, or else half of the
        biggest panel (which is given its new place in `victim` / `victimRel`). Never on top of another. */
    juce::Rectangle<float> roomFor (PanelKind, PanelFrame*& victim, juce::Rectangle<float>& victimRel) const;
    void showAddMenu (juce::Component* target);
    void showPageMenu (juce::Component* target);
    void resetPage();
    bool reveal (ViewType);
    int  findPageWith (ViewType) const;

    bool locked() const;
    bool isSaving() const noexcept               { return saving; }   // our own settings writes
    juce::Rectangle<int> area() const            { return getLocalBounds().reduced (8); }
    const juce::Image& getBackdrop() const       { return backdrop; }

    // --- used by PanelFrame
    enum Edge { none = 0, left = 1, right = 2, top = 4, bottom = 8, move = 16 };
    void beginInteraction (PanelFrame&);
    juce::Rectangle<int> constrain (PanelFrame&, juce::Rectangle<int> wanted, int edges);
    void endInteraction (PanelFrame&);
    void removePanel (PanelFrame&);
    void detachPanel (PanelFrame&);
    void changePanelType (PanelFrame&, int newType);
    juce::Rectangle<int> boundsFor (const PanelSpec&) const;

    std::function<void()> onPagesChanged;    // tabs need new names / selection

private:
    void themeChanged() override   { backdrop = {}; repaint(); }
    void rebuildFrames();
    void shareMeasures();
    void save();
    void storeRel (PanelFrame&);

    VisualhzrProcessor& proc;
    std::vector<Page> pagesList;
    int current = 0;
    juce::OwnedArray<PanelFrame> frames;
    juce::Image backdrop;
    bool built = false;
    std::unique_ptr<suite::scene::Stage> stage;     // draws the theme's living scene on its own thread
    double lastSceneMs = 0.0;
    float sceneCost = 0.0f;                          // what a picture of it takes, smoothed (ms)
    bool sceneHeavy = false;                         // too long for one with every frame of the screen
    double heavySinceMs = 0.0;
    int scenePictures = 0, sceneOf = -1;             // pictures since this scene, at this size, began
    juce::Point<int> sceneSize;
    bool sceneFits = false;                          // enough of the page is free to show it
    bool sceneActive() const;
    std::vector<juce::Line<float>> guides;      // snapping guides while dragging
    bool saving = false;
};

//==============================================================================
/** A panel pulled out of the plugin window: its own window, anywhere on screen
    (also other monitors).  Owned by the processor, so it stays open with the
    plugin window closed.  Closing it puts the panel back on the current page. */
/** The detached windows' menu (top bar and every window's header): line them all up along an edge
    of the screen in one click, and save / load / delete window sets. */
void showDetachedWindowsMenu (VisualhzrProcessor&, juce::Component* target);

class FloatingPanel : public juce::Component,
                      private suite::ThemeListener
{
public:
    FloatingPanel (VisualhzrProcessor&, const PanelSpec&, juce::Rectangle<int> screenBounds, bool onTop);
    ~FloatingPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void moved() override;
    bool hitTest (int x, int y) override;
    void mouseEnter (const juce::MouseEvent&) override  { updateHover(); }
    void mouseExit (const juce::MouseEvent&) override   { updateHover(); }
    void mouseMove (const juce::MouseEvent&) override   { updateHover(); }

    /** Close = the panel goes back into the plugin window (nothing is lost). */
    void dockBack();
    void setPinned (bool onTop);
    void unstick();

    static constexpr int margin = LiquidField::floatingMargin;   // transparent, for the liquid sides
    juce::Rectangle<int> body() const   { return getLocalBounds().reduced (margin); }

    /** Boi Burro's animals (processor's Roam) moved over this part of the screen: redraw it. */
    void lookForGuests();
    void paintOverChildren (juce::Graphics&) override;

    PanelSpec spec;

private:
    class Chrome;
    class RoamLayer;
    void themeChanged() override;
    void onFrame (double refreshMs);         // (when the screen was refreshed)
    void updateHover();
    void rebuildContent();

    void updateRecLeader();
    void syncPinWithGroup();

    VisualhzrProcessor& proc;
    GhostFollower ghost { *this };
    suite::SuiteLookAndFeel lnf;
    PanelContent content;
    RecordControl rec { proc };             // appears when the mouse is in its corner
    std::unique_ptr<Chrome> chrome;
    std::unique_ptr<RoamLayer> roamLayer;   // the visiting animals, over the content
    suite::draw::DrawingCache frame;        // the shadow and the body behind the content
    OutOfSight sight;
    std::unique_ptr<juce::VBlankAttachment> vblank;
    uint32_t frameIndex = 0;
   #if JUCE_WINDOWS
    suite::draw::FramePacer pacer { true };
   #else
    suite::draw::FramePacer pacer;
   #endif
    double paintStart = 0.0;
    bool hot = false, liquidWasMoving = false;
    uint32_t recCheck = 0;
    unsigned guestsSeen = 0;
};

} // namespace visualhzr
