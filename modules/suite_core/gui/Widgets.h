#pragma once

namespace suite
{

enum class Icon { palette, gear, popout, freeze, reset, split, help, close, save, importFile, exportFile, trash, wand, pin, target,
                  speaker, mic, daw, layout, plus, unlink, windows, menu, chevron, minimise, undo, redo, back, forward };

/** Draws one of the built-in vector icons, centred in r. */
void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c, float stroke = 1.5f);

//==============================================================================
/** Square icon button with hover + toggle state, themed. */
class IconButton : public juce::Button,
                   private ThemeListener
{
public:
    IconButton (Icon i, const juce::String& tooltip, bool isToggle = false);
    void setIcon (Icon i)   { icon = i; repaint(); }
    /** Lights up in the colour of what is wrong under the mouse: a button that closes something. */
    void setWarns()         { warns = true; }

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    void themeChanged() override   { repaint(); }
    Icon icon;
    bool warns = false;
};

//==============================================================================
/** Row of mutually-exclusive options (tabs). */
class Segmented : public juce::Component,
                  public juce::SettableTooltipClient,
                  private ThemeListener
{
public:
    explicit Segmented (juce::StringArray items, juce::StringArray tooltips = {});

    void setSelected (int index, juce::NotificationType n = juce::sendNotification);
    int  getSelected() const noexcept   { return selected; }

    /** Number shown as a small hint under each item (e.g. keyboard shortcut). */
    void setShowShortcuts (bool s)   { showShortcuts = s; repaint(); }
    void setStyle (bool asTabs)      { tabStyle = asTabs; repaint(); }
    /** Off: the names as they are written, in the text's own letters. */
    void setCapitals (bool c)        { capitals = c; measure(); repaint(); }
    void setItems (juce::StringArray newItems, juce::StringArray newTips = {})
    {
        items = std::move (newItems); tips = std::move (newTips);
        selected = juce::jlimit (0, juce::jmax (0, items.size() - 1), selected);
        measure();
        repaint();
    }
    /** The width at which every name is written whole. */
    float fullWidth() const;
    /** Abbreviations used automatically when the full labels do not fit (all of them, or none). */
    void setShortItems (juce::StringArray s)  { shortItems = std::move (s); measure(); repaint(); }

    std::function<void (int)> onChange;

    void paint (juce::Graphics&) override;
    void resized() override   { measure(); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    void themeChanged() override   { repaint(); }
    int indexAt (juce::Point<int>) const;
    juce::Rectangle<float> itemBounds (int i) const;
    float fontHeight() const   { return juce::jlimit (9.0f, 12.0f, (float) getHeight() * 0.42f); }
    void measure();                          // which labels fit, and where each item ends

    std::vector<float> ends;                 // with short labels set: the right edge of each item
    bool useShort = false;
    juce::StringArray items, tips, shortItems;
    int selected = 0, hovered = -1;
    bool showShortcuts = false, tabStyle = true, capitals = true;
};

//==============================================================================
/** Draggable divider between two panels (sits in the gap between them).
    Double-click resets.  Position is reported in the parent's coordinates. */
class Divider : public juce::Component,
                public juce::SettableTooltipClient,
                private ThemeListener
{
public:
    explicit Divider (bool isVertical);

    std::function<void (float positionInParent)> onMove;
    std::function<void()> onReset;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override   { dragging = true; repaint(); }
    void mouseUp (const juce::MouseEvent&) override     { dragging = false; repaint(); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override  { if (onReset) onReset(); }

private:
    void themeChanged() override   { repaint(); }
    bool vertical, hover = false, dragging = false;
};

} // namespace suite
