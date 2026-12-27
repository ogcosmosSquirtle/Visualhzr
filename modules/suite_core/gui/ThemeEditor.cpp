#include "ThemeParts.h"

namespace suite
{

//==============================================================================
namespace detail
{
    /** Small pictures of each theme's Art scene for the preset cards, kept while any card or window is alive
        (shared): drawn by the CPU, with a few frames of simulated music, on a thread of their own.  The interface
        never waits for one: it asks, shows what it has, and is told when the picture is there. */
    struct ThemeThumbCache : private juce::Thread, private juce::AsyncUpdater
    {
        ThemeThumbCache() : juce::Thread ("Theme pictures") {}
        ~ThemeThumbCache() override
        {
            cancelPendingUpdate();
            stopThread (4000);
        }

        struct Listener
        {
            virtual ~Listener() = default;
            virtual void themePictureReady (const juce::String& slot) = 0;
        };
        juce::ListenerList<Listener> listeners;

        /** Where a theme's picture is kept: a user theme may have the name of one of ours. */
        static juce::String slotOf (const Theme& t, bool isUser)     { return (isUser ? "u:" : "f:") + t.name; }

        /** The picture; while the right one is being made, the last one there was, or none.
            `now`: it is on screen (these are made first). */
        juce::Image get (const juce::String& slot, const Theme& t, int w, int h, bool now)
        {
            JUCE_ASSERT_MESSAGE_THREAD
            const auto key = slot + "|" + juce::String (w) + "x" + juce::String (h);
            auto& e = entries[key];
            e.used = ++clock;
            const bool right = e.image.isValid() && e.colours == t.colours && e.art == t.artKind();
            const auto image = e.image;
            if (! right) request ({ key, slot, t, juce::jmax (1, w), juce::jmax (1, h), now });
            return image;
        }

    private:
        struct Entry { juce::Image image; decltype (Theme::colours) colours {}; int art = -1; juce::uint32 used = 0; };
        struct Job   { juce::String key, slot; Theme theme; int w = 1, h = 1; bool now = false; juce::Image result {}; };

        void request (Job j)
        {
            {
                const juce::ScopedLock sl (lock);
                auto same = [&j] (const Job& o) { return o.key == j.key && o.theme.colours == j.theme.colours && o.theme.artKind() == j.theme.artKind(); };
                if (busy && same (current)) return;
                for (auto& d : done) if (same (d)) return;
                for (auto it = jobs.begin(); it != jobs.end(); ++it)
                    if (it->key == j.key)
                    {
                        // a colour being edited asks again and again: only its latest state is made
                        j.now = j.now || it->now;
                        if (same (*it)) { it->now = j.now; return; }
                        jobs.erase (it);
                        break;
                    }
                jobs.push_back (std::move (j));
            }
            if (! isThreadRunning()) startThread (juce::Thread::Priority::low);
            notify();
        }

        void run() override
        {
            while (! threadShouldExit())
            {
                {
                    const juce::ScopedLock sl (lock);
                    busy = ! jobs.empty();
                    if (busy)
                    {
                        auto next = std::find_if (jobs.begin(), jobs.end(), [] (const Job& j) { return j.now; });
                        if (next == jobs.end()) next = jobs.begin();
                        current = std::move (*next);
                        jobs.erase (next);
                    }
                }
                if (! busy) { wait (-1); continue; }
                auto picture = draw (current);
                if (threadShouldExit()) return;
                {
                    const juce::ScopedLock sl (lock);
                    current.result = std::move (picture);
                    done.push_back (std::move (current));
                    current = {};
                    busy = false;
                }
                triggerAsyncUpdate();
            }
        }

        void handleAsyncUpdate() override
        {
            std::vector<Job> ready;
            {
                const juce::ScopedLock sl (lock);
                ready.swap (done);
            }
            for (auto& j : ready)
            {
                auto& e = entries[j.key];
                // kept in the renderer's own image type: on the GPU renderer (Windows) a CPU image was sent to the
                // graphics card again every time a card was drawn
                e.image = juce::NativeImageType().convert (j.result);
                e.colours = j.theme.colours;
                e.art = j.theme.artKind();
            }
            while (entries.size() > 240)            // (windows of many widths, themes come and gone)
                entries.erase (std::min_element (entries.begin(), entries.end(), [] (const auto& a, const auto& b) { return a.second.used < b.second.used; }));
            for (auto& j : ready)
                listeners.call ([&j] (Listener& l) { l.themePictureReady (j.slot); });
        }

        juce::Image draw (const Job& j) const       { return scene::still (j.theme, j.w, j.h, [this] { return threadShouldExit(); }); }

        std::map<juce::String, Entry> entries;      // the interface's thread only
        juce::uint32 clock = 0;

        juce::CriticalSection lock;                 // guards the rest
        std::deque<Job> jobs;
        std::vector<Job> done;
        Job current;
        bool busy = false;
    };
}

static constexpr int scrollBarWidth = 6, marginLeft = 16, marginRight = 10;     // (the scroll bar takes the rest of the right one)

/** One theme as a little instrument: its body around its Art, and its name below. */
class ThemeEditor::PresetCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int tileH = 96, gap = 12;
    static int columns (int width)                    { return juce::jmax (1, width / 128); }
    static int tileWidth (int width)                  { const int n = columns (width); return (width - (n - 1) * gap) / n; }

    /** `draftId`: a theme that was changed and not saved yet (0: one from the lists). */
    PresetCard (Theme t, bool user, int draftId) : preview (std::move (t)), isUser (user), draft (draftId)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Load \"" + preview.name + "\"" + (draft != 0 ? " (changed, not saved yet)" : isUser ? " (right-click to delete it)" : ""));
        setComponentID ((draft != 0 ? "draft:" : "theme:") + preview.name);
        slot = draft != 0 ? "d:" + juce::String (draft) : detail::ThemeThumbCache::slotOf (preview, isUser);
    }

    /** The size of the picture of a theme's Art on a tile this wide, in the screen's own pixels. */
    static juce::Point<int> pictureSize (int width, float scale)
    {
        const auto d = art ((float) width);
        return { juce::roundToInt (d.getWidth() * scale), juce::roundToInt (d.getHeight() * scale) };
    }

    juce::String slot;      // where its picture is kept
    Theme preview;
    bool isUser = false;
    int draft = 0;

    std::function<void (const PresetCard&)> onPick, onDelete;
    std::function<void()> onAnimate;
    bool active = false, hover = false;
    float lit = 0.0f;       // its Art: 0 = at rest, 1 = lit (under the mouse, or the theme that is on)

    /** Its picture has come, or the theme that is on (whose colours its name is written in) is another. */
    void refresh()                                    { front = {}; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->shown();
        // (the screen's own pixels: on a Windows screen set to 125 or 150 % the names stay sharp)
        const float scale = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (front.isNull() || ! juce::exactlyEqual (scale, frontScale)) make (scale);
        const auto r = getLocalBounds().toFloat(), f = frame (r.getWidth());
        g.setOpacity (1.0f);
        g.drawImage (front, r);
        if (lit < 0.99f)
        {
            // (its Art only, and in black: in a light theme a light veil made fog of the dark ones)
            g.setColour (juce::Colours::black.withAlpha (0.24f * (1.0f - lit)));
            g.fillRoundedRectangle (f.reduced (bezel), corner - bezel);
        }
        if (active || lit > 0.01f)
        {
            g.setColour (active ? t[Role::accent] : t[Role::label].withAlpha (0.55f * lit));
            g.drawRoundedRectangle (f.expanded (active ? 1.0f : 0.5f), corner + (active ? 1.0f : 0.5f), active ? 2.0f : 1.0f);
        }
        auto line = r.withTop (f.getBottom() + 2.0f).reduced (2.0f, 0.0f);
        if (isUser || draft != 0)
        {
            // theirs: two changes of one theme have the same Art and nearly the same name, so three of its colours too
            auto dots = line.removeFromRight (30.0f);
            for (auto role : { Role::beamAlt, Role::beam, Role::accent })
            {
                const auto dot = dots.removeFromRight (10.0f).withSizeKeepingCentre (7.0f, 7.0f);
                g.setColour (preview[role]);
                g.fillEllipse (dot);
                g.setColour (t[Role::label].withAlpha (0.3f));
                g.drawEllipse (dot, 0.8f);
            }
        }
        const auto font = mono (12.0f, active);
        auto name = preview.name;
        if (textWidth (font, name) > line.getWidth())
        {
            while (name.isNotEmpty() && textWidth (font, name + "...") > line.getWidth()) name = name.dropLastCharacters (1);
            name = name.trimEnd() + "...";
        }
        g.setFont (font);
        g.setColour (active || hover ? t[Role::label] : t.figures());
        g.drawText (name, line, juce::Justification::centredLeft, false);
    }

    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); if (onAnimate) onAnimate(); }
    void mouseExit  (const juce::MouseEvent&) override  { hover = false; repaint(); if (onAnimate) onAnimate(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (! isUser && draft == 0) return;
            juce::PopupMenu m;
            m.addItem ("Use it", [sp = safe()] { if (sp && sp->onPick) sp->onPick (*sp); });
            m.addItem ((draft != 0 ? "Throw away \"" : "Delete \"") + preview.name + "\"", [sp = safe()] { if (sp && sp->onDelete) sp->onDelete (*sp); });
            showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this));
            return;
        }
        if (e.mouseWasClicked() && onPick) onPick (*this);
    }

private:
    juce::Component::SafePointer<PresetCard> safe()     { return { this }; }

    static constexpr float foot = 20.0f, bezel = 4.0f, corner = 8.0f;

    /** The body of the little instrument, and the Art in it, on a tile this wide. */
    static juce::Rectangle<float> frame (float width)   { return juce::Rectangle<float> (0.0f, 0.0f, width, (float) tileH - foot).reduced (2.0f); }
    static juce::Rectangle<float> art (float width)     { return frame (width).reduced (bezel); }

    void make (float scale)
    {
        frontScale = scale;
        front = draw::cacheImage (*this, juce::Image::ARGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), true);
        juce::Graphics g (front);
        g.addTransform (juce::AffineTransform::scale ((float) front.getWidth() / (float) getWidth(), (float) front.getHeight() / (float) getHeight()));
        const auto& p = preview;
        const auto f = frame ((float) getWidth()), a = art ((float) getWidth());

        g.setColour (p[Role::chassis]);
        g.fillRoundedRectangle (f, corner);
        g.setColour (p[Role::chassisEdge]);
        g.drawRoundedRectangle (f.reduced (0.5f), corner - 0.5f, 1.0f);
        const auto size = pictureSize (getWidth(), scale);
        if (const auto img = thumbs->get (slot, p, size.x, size.y, true); img.isValid()) picture = img;
        juce::Path screen;
        screen.addRoundedRectangle (a, corner - bezel);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (screen);
        g.setColour (p[Role::screen]);
        g.fillRect (a);
        if (picture.isValid())          // (moved to a screen with other pixels: the one there was, until the right one comes)
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.setOpacity (1.0f);
            g.drawImage (picture, a, juce::RectanglePlacement::fillDestination);
        }
    }

    void resized() override                             { front = {}; }

    juce::SharedResourcePointer<ThemeManager> manager;
    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    juce::Image front, picture;
    float frontScale = 0.0f;
};

//==============================================================================
/** The first page: every theme, one click each. */
class ThemeEditor::Gallery : public juce::Component, private juce::Timer, private detail::ThemeThumbCache::Listener
{
public:
    explicit Gallery (ThemeEditor& o) : owner (o)       { setWantsKeyboardFocus (true); thumbs->listeners.add (this); rebuild(); }
    ~Gallery() override                                 { thumbs->listeners.remove (this); }

    void rebuild()
    {
        for (auto* c : cards) removeChildComponent (c);
        cards.clear();
        sections.clear();
        auto add = [this] (const Theme& t, bool isUser, int draft)
        {
            auto* card = cards.add (new PresetCard (t, isUser, draft));
            card->onPick = [this] (const PresetCard& c) { owner.choose (c.preview, c.draft); };
            card->onAnimate = [this] { startTimerHz (60); };
            card->onDelete = [this] (const PresetCard& c)
            {
                // its menu named the theme: that was the question.  (This rebuilds the list, the card included:
                // not from inside its own click.)
                juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ThemeEditor> (&owner), name = c.preview.name, draft = c.draft]
                {
                    if (sp == nullptr) return;
                    if (draft != 0) sp->throwAway (draft); else sp->doDelete (name);
                });
            };
            addAndMakeVisible (card);
        };
        // theirs first: what they made is what they come back for
        for (auto& d : owner.history->drafts) if (! owner.isListed (d.theme)) add (d.theme, false, d.id);
        const int unsaved = cards.size();
        for (auto& t : owner.usersThemes) add (t, true, 0);
        const int mine = cards.size();
        for (auto& t : Theme::factoryPresets()) add (t, false, 0);
        if (unsaved > 0)     sections.push_back ({ "Not saved yet", 0 });
        if (mine > unsaved)  sections.push_back ({ "Yours", unsaved });
        sections.push_back ({ mine > 0 ? "Included" : "", mine });
        snapNext = true;            // fresh tiles: the one that is on is lit at once, no animation
        if (getWidth() > 0) layout (getWidth());
        sync();
    }

    void sync()
    {
        const auto& t = owner.themeManager().current();
        const int draft = owner.history->draft;
        for (auto* c : cards)
        {
            // (one that is being changed in another window: that tile alone)
            if (const auto* d = c->draft != 0 ? owner.history->find (c->draft) : nullptr; d != nullptr && ! (d->theme == c->preview)) { c->preview = d->theme; c->refresh(); }
            c->active = draft != 0 && ! owner.isListed (t) ? c->draft == draft : c->draft == 0 && c->preview == t;
            c->repaint();
        }
        if (std::exchange (snapNext, false)) for (auto* c : cards) c->lit = c->active || c->hover ? 1.0f : 0.0f;
        else                                 startTimerHz (60);
        repaint();
    }

    /** The tile of the theme that is on. */
    juce::Rectangle<int> activeTile() const
    {
        for (auto* c : cards) if (c->active) return c->getBounds();
        return {};
    }

    /** Lays itself out for a width, and takes the height it needs. */
    void layout (int width)
    {
        const int x = marginLeft, w = width - marginLeft - marginRight;
        const int n = PresetCard::columns (w), tw = PresetCard::tileWidth (w);
        int y = 12;
        for (size_t s = 0; s < sections.size(); ++s)
        {
            sections[s].y = y;
            if (sections[s].title.isNotEmpty()) y += 24;
            const int from = sections[s].from, to = s + 1 < sections.size() ? sections[s + 1].from : cards.size();
            for (int i = from; i < to; ++i)
                cards[i]->setBounds (x + ((i - from) % n) * (tw + PresetCard::gap), y + ((i - from) / n) * (PresetCard::tileH + PresetCard::gap), tw, PresetCard::tileH);
            y += (to - from + n - 1) / n * (PresetCard::tileH + PresetCard::gap) + 4;
        }
        setSize (width, y);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = owner.theme();
        g.setColour (t[Role::label]);
        g.setFont (mono (12.0f, true));
        for (auto& s : sections) g.drawText (s.title, marginLeft + 2, s.y, 200, 16, juce::Justification::centredLeft, false);
    }

private:
    struct Section { juce::String title; int from = 0, y = 0; };

    void themePictureReady (const juce::String& slot) override
    {
        for (auto* c : cards) if (c->slot == slot) c->refresh();
    }

    void timerCallback() override
    {
        // a tile lights up under the mouse, or when its theme is chosen
        bool moving = false;
        for (auto* c : cards)
        {
            const float to = c->active || c->hover ? 1.0f : 0.0f;
            if (juce::exactlyEqual (c->lit, to)) continue;
            c->lit = std::abs (c->lit - to) < 0.004f ? to : c->lit + (to - c->lit) * 0.18f;
            c->repaint();
            moving = true;
        }
        if (! moving) stopTimer();
    }

    ThemeEditor& owner;
    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    juce::OwnedArray<PresetCard> cards;
    std::vector<Section> sections;
    bool snapNext = true;
};

//==============================================================================
/** The second page: the theme that is on, taken apart in four small tables. */
class ThemeEditor::Workshop : public juce::Component, private detail::ThemeThumbCache::Listener
{
public:
    enum Tab { colours = 0, body, screen, art };

    explicit Workshop (ThemeEditor& o)
        : owner (o),
          material ({ { "Plain", "A smooth, even surface" }, { "Metal", "Brushed metal" }, { "Glossy", "Shiny plastic" }, { "Glass", "Frosted glass, lit from behind" },
                      { "Paper", "Comic book: thick ink lines and hard shadows" }, { "Wood", "Wooden planks" } }, 3, 40),
          behind ({ { "The Art", "The picture below also plays behind the panels" }, { "Towers", "Towers of light, standing still" }, { "Cockpit", "A pilot's display, standing still" },
                    { "Crosses", "Faint crosses, like on a technical drawing (they come with the corner marks)" }, { "Nothing", "Only the body" } }, 5, 36),
          picture (artItems(), 3, 56)
    {
        thumbs->listeners.add (this);
        // a click on a picture or a colour gives the keyboard to the page (without this, to the first button on it: Return pressed it)
        setWantsKeyboardFocus (true);

        addAndMakeVisible (instrument);
        instrument.setComponentID ("instrument");
        instrument.onOver = [this] { repaint (hint); };
        instrument.onPick = [this] (Role r)
        {
            part = r;
            wholeOrPart.setSelected (1, juce::dontSendNotification);
            owner.showTab (colours);
            owner.bringIntoView (title.getY(), chooser.getBottom());        // (in a very low window they are further down)
        };

        // colours
        wholeOrPart.setStyle (false);
        wholeOrPart.setCapitals (false);
        wholeOrPart.setComponentID ("whole or part");
        wholeOrPart.onChange = [this] (int) { owner.layoutPage(); };
        addChildComponent (wholeOrPart);
        previous.setComponentID ("previous part");
        next.setComponentID ("next part");
        previous.onClick = [this] { part = (Role) (((int) part + numRoles - 1) % numRoles); syncColours(); };
        next.onClick     = [this] { part = (Role) (((int) part + 1) % numRoles); syncColours(); };
        addChildComponent (previous);
        addChildComponent (next);
        code.setComponentID ("code");
        code.setFont (mono (12.0f));
        code.setIndents (8, 7);
        code.setTooltip ("The colour's code: type one, or copy it into another part or program");
        code.setInputRestrictions (7, CodeField::letters);
        code.setSelectAllWhenFocused (true);
        code.onTextChange = [this]
        {
            const auto typed = code.getText().removeCharacters ("#");
            code.unfinished = typed.length() != 6;
            if (code.unfinished) return;
            owner.step();
            colourChosen (juce::Colour ((juce::uint32) typed.getHexValue32() | 0xff000000u));
        };
        code.onFocusLost = [this] { code.unfinished = false; writeCode(); };
        code.onReturnKey = code.onEscapeKey = [this] { grabKeyboardFocus(); };
        addChildComponent (code);
        chooser.setComponentID ("chooser");
        chooser.onStart = [this] { owner.step(); };
        chooser.onChange = [this] (juce::Colour c) { colourChosen (c); };
        chooser.onEnd = [this] { owner.catchUp(); };
        addChildComponent (chooser);
        bodyTone.setStyle (false);
        bodyTone.setCapitals (false);
        bodyTone.setComponentID ("dark or light");
        bodyTone.onChange = [this] (int) { owner.step(); wholeTheme (wholeColour()); };
        addChildComponent (bodyTone);
        surprise.setComponentID ("surprise");
        surprise.setTooltip ("A colour by chance, and a whole theme from it. Undo brings the last one back");
        surprise.onClick = [this]
        {
            auto& r = juce::Random::getSystemRandom();
            owner.step();
            wholeTheme (juce::Colour::fromHSV (r.nextFloat(), 0.50f + 0.45f * r.nextFloat(), 0.86f + 0.14f * r.nextFloat(), 1.0f));
        };
        surprise.getProperties().set ("plain", true);
        addChildComponent (surprise);

        // body and screen
        material.setComponentID ("material");
        material.paintPicture = [this] (juce::Graphics& g, juce::Rectangle<float> r, int i)
        {
            auto t = owner.theme();
            t.face = i;
            t.grit = juce::jmin (t.grit, 0.1f);         // (the material, not what has been done to it; on a body almost black, with some light on it)
            if (t[Role::chassis].getPerceivedBrightness() < 0.13f) t[Role::chassis] = t[Role::chassis].interpolatedWith (t[Role::label], 0.13f);
            draw::chassis (g, r, t);
            if (i == Theme::comicFace)      // (its ink is what makes it)
            {
                g.setColour (juce::Colour (0xff0b0b0b));
                g.fillRect (r.reduced (18.0f, 9.0f).translated (3.0f, 3.0f));
                g.fillRect (r.reduced (18.0f, 9.0f));
                g.setColour (t[Role::chassis]);
                g.fillRect (r.reduced (20.0f, 11.0f));
            }
        };
        material.onPick = [this] (int i) { change ([i] (Theme& t) { t.face = i; }); };
        addChildComponent (material);

        auto slider = [this] (Row& row, const juce::String& id, double lo, double hi, double by, const juce::String& tip, std::function<void (Theme&, float)> set)
        {
            auto& s = row.slider;
            s.setComponentID (id);
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s.setRange (lo, hi, by);
            s.setTooltip (tip);
            s.setScrollWheelEnabled (false);            // (the wheel scrolls the page: over a slider it changed the theme)
            s.onDragStart = [this] { owner.step(); };
            s.onDragEnd = [this] { owner.catchUp(); };
            s.onValueChange = [this, &s, set] { auto t = owner.themeManager().current(); set (t, (float) s.getValue()); owner.edit (t); };
            addChildComponent (s);
        };
        slider (corners, "corners", -16.0, 16.0, 0.5, "From cut corners to round ones", [this] (Theme& t, float v)
        {
            // (cut: the small round things, like buttons, keep the roundness the theme came with - the same wherever the slider came from)
            t.chamfer = juce::jmax (0.0f, -v);
            t.cornerRadius = v < 0.0f ? owner.themeBefore().cornerRadius : v;
        });
        corners.slider.getProperties().set ("from centre", true);
        slider (wear,  "wear",  0.0, 1.0,  0.01, "From clean to scratched and dusty",                [] (Theme& t, float v) { t.grit = v; });
        slider (glow,  "glow",  0.0, 1.0,  0.01, "The light around every line",                      [] (Theme& t, float v) { t.glow = v; });
        slider (thick, "thickness", 0.5, 4.0, 0.05, "How thick the lines are",                       [] (Theme& t, float v) { t.beamWidth = v; });
        slider (trail, "trail", 0.0, 0.95, 0.01, "How long the X-Y display remembers the light",      [] (Theme& t, float v) { t.persistence = v; });

        auto toggle = [this] (juce::ToggleButton& b, const juce::String& id, const juce::String& tip, std::function<void (Theme&, bool)> set)
        {
            b.setComponentID (id);
            b.setTooltip (tip);
            b.onClick = [this, &b, set] { change ([&] (Theme& t) { set (t, b.getToggleState()); }); };
            addChildComponent (b);
        };
        toggle (marks,     "marks",     "Little brackets in the corners of panels and displays",               [] (Theme& t, bool on) { t.hud = on; });
        toggle (oldScreen, "old screen", "Fine dark lines over the displays, like an old television",          [] (Theme& t, bool on) { t.scanlines = on; });
        toggle (digits,    "digits",    "Big numbers made of segments, like a digital clock",                  [] (Theme& t, bool on) { t.segment = on; });
        toggle (divisions, "divisions", "Oscilloscope divisions on the scope and X-Y displays",                [] (Theme& t, bool on) { t.graticule = on; });
        toggle (dolphin,   "dolphin",   "A dolphin swims across the displays while there is no sound",         [] (Theme& t, bool on) { t.mascot = on ? 1 : 0; });

        // art
        behind.setComponentID ("behind");
        behind.paintPicture = [this] (juce::Graphics& g, juce::Rectangle<float> r, int i)
        {
            const auto& t = owner.theme();
            // (made for a whole window: drawn as large as a small one, shown small)
            const float wide = i == cockpitBehind ? 190.0f : 300.0f;
            const juce::Rectangle<float> window (0.0f, 0.0f, wide, wide * r.getHeight() / r.getWidth());
            juce::Graphics::ScopedSaveState s (g);
            g.addTransform (juce::AffineTransform::scale (r.getWidth() / window.getWidth()).translated (r.getPosition()));
            draw::chassis (g, window, t);
            if (i == artBehind)
            {
                if (artBehindPicture.isValid()) { g.setOpacity (1.0f); g.drawImage (artBehindPicture, window, juce::RectanglePlacement::fillDestination); }
            }
            else if (i == towersBehind)  draw::towers (g, window, t);
            else if (i == cockpitBehind) draw::cockpit (g, window, t);
            else if (i == marksBehind)
            {
                g.setColour (t[Role::labelDim].withAlpha (0.8f));
                for (float y = 30.0f; y < window.getHeight(); y += 60.0f)
                    for (float x = 30.0f; x < window.getWidth(); x += 60.0f)
                    {
                        g.fillRect (x - 10.0f, y - 2.5f, 20.0f, 5.0f);
                        g.fillRect (x - 2.5f, y - 10.0f, 5.0f, 20.0f);
                    }
            }
        };
        behind.onPick = [this] (int i)
        {
            change ([i, this] (Theme& t)
            {
                if (t.scene == 0 && t.backdrop == 0 && i != marksBehind && ! owner.themeBefore().hud) t.hud = false;      // (they came with the crosses)
                t.art = t.artKind();            // (the Art window goes on with the picture it has)
                t.scene = i == artBehind ? t.art : 0;
                if (i == artBehind) return;
                t.backdrop = i == towersBehind ? 1 : i == cockpitBehind ? 3 : i == marksBehind ? 0 : 2;
                if (i == marksBehind) t.hud = true;
            });
        };
        addChildComponent (behind);
        picture.setComponentID ("picture");
        picture.cached = false;
        picture.paintPicture = [this] (juce::Graphics& g, juce::Rectangle<float> r, int i)
        {
            g.setColour (owner.theme()[Role::screen]);
            g.fillRect (r);
            const float scale = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
            if (const auto img = artPicture (i + 1, r, scale); img.isValid()) { g.setOpacity (1.0f); g.drawImage (img, r, juce::RectanglePlacement::fillDestination); }
        };
        picture.onPick = [this] (int i) { change ([i] (Theme& t) { t.art = i + 1; if (t.scene != 0) t.scene = i + 1; }); };
        addChildComponent (picture);
        sync();
    }

    ~Workshop() override                                { thumbs->listeners.remove (this); }

    Tab tab = colours;

    /** Lays the open table out for a width, with this much height in view, and takes the height it needs. */
    void layout (int width, int inView)
    {
        // a short window: a lower picture, closer rows, and what can be left out is
        const bool isShort = inView < 470;
        const int x = marginLeft, w = width - marginLeft - marginRight;
        const int near = 4, apart = isShort ? 8 : 12, below = isShort ? 8 : 16;
        const bool whole = wholeOrPart.getSelected() == 0;
        const bool onColours = tab == colours, onBody = tab == body, onScreen = tab == screen, onArt = tab == art;
        captions.clear();
        rows.clear();

        instrument.setVisible (! onArt);
        instrument.setTrail (onScreen);
        for (auto* c : std::initializer_list<juce::Component*> { &wholeOrPart, &chooser }) c->setVisible (onColours);
        for (auto* c : std::initializer_list<juce::Component*> { &previous, &next, &code }) c->setVisible (onColours && ! whole);
        for (auto* c : std::initializer_list<juce::Component*> { &bodyTone, &surprise })    c->setVisible (onColours && whole);
        for (auto* c : std::initializer_list<juce::Component*> { &material, &corners.slider, &wear.slider, &marks }) c->setVisible (onBody);
        for (auto* c : std::initializer_list<juce::Component*> { &glow.slider, &thick.slider, &trail.slider, &oldScreen, &digits, &divisions, &dolphin }) c->setVisible (onScreen);
        for (auto* c : std::initializer_list<juce::Component*> { &behind, &picture }) c->setVisible (onArt);

        int y = apart;
        hint = {};
        if (! onArt)
        {
            instrument.setBounds (x, y, w, juce::jlimit (detail::InstrumentPicture::least, detail::InstrumentPicture::height, inView - (isShort ? 276 : 304)));
            y += instrument.getHeight() + near;
            hint = { x, y, w, 16 };
            y += 16 + apart;
        }
        auto caption = [&] (const juce::String& text) { captions.push_back ({ text, y }); y += 20; };
        auto row = [&] (Row& r)
        {
            rows.push_back ({ &r, { x, y, w, 32 } });
            r.slider.setBounds (x + 100, y, w - 100 - 20, 32);
            y += 32;
        };
        auto line = [&] (juce::ToggleButton& b) { b.setBounds (x - 2, y, w + 2, 28); y += 28; };       // (its switch is drawn 2 in)
        if (onColours)
        {
            wholeOrPart.setBounds (x, y, w, 28);
            y += 28 + apart;
            title = { x, y, w, 28 };
            previous.setBounds (x - 6, y, 28, 28);
            next.setBounds (x + 142, y, 28, 28);
            code.setBounds (x + w - 76, y, 76, 28);
            y += 28;
            help = isShort ? juce::Rectangle<int>() : juce::Rectangle<int> (x, y, w, 16);
            y += isShort ? near : 16 + 8;
            // the square takes what is left, so that the page needs no scrolling in a window of any usual size
            const int rest = detail::ColourChooser::heightFor (0) + (whole ? apart + 28 : 0) + below;
            const int square = juce::jlimit (56, 132, inView - y - rest);
            chooser.setBounds (juce::Rectangle<int> (x, y, w, detail::ColourChooser::heightFor (square)).expanded (detail::ColourChooser::room));
            y += detail::ColourChooser::heightFor (square);
            if (whole)
            {
                y += apart;
                bodyTone.setBounds (x, y, 176, 28);
                surprise.setBounds (x + 184, y, w - 184, 28);
                y += 28;
            }
        }
        else if (onBody)
        {
            caption ("Material");
            material.setHigh (isShort ? 34 : 40);
            material.setBounds (x, y, w, material.heightNeeded());
            y += material.getHeight() + apart;
            row (corners);
            row (wear);
            line (marks);
        }
        else if (onScreen)
        {
            for (auto* r : { &glow, &thick, &trail }) row (*r);
            y += apart - near;
            for (auto* b : { &oldScreen, &digits, &divisions, &dolphin }) line (*b);
        }
        else
        {
            caption ("Behind the panels");
            behind.setBounds (x, y, w, behind.heightNeeded());
            y += behind.getHeight() + 16;
            caption ("The Art window");
            picture.setBounds (x, y, w, picture.heightNeeded());
            y += picture.getHeight();
        }
        setSize (width, y + below);
        sync();
    }

    void sync()
    {
        const auto& t = owner.themeManager().current();
        instrument.refresh();
        instrument.setChosen (tab == colours && wholeOrPart.getSelected() == 1 ? (int) part : -1);
        // (one that is being dragged is ahead of the theme)
        auto show = [] (Row& r, float v) { if (! r.slider.isMouseButtonDown()) r.slider.setValue (v, juce::dontSendNotification); };
        show (corners, t.chamfer > 0.5f ? -t.chamfer : t.cornerRadius);
        show (wear, t.grit);
        show (glow, t.glow);
        show (thick, t.beamWidth);
        show (trail, t.persistence);
        marks.setToggleState (t.hud, juce::dontSendNotification);
        oldScreen.setToggleState (t.scanlines, juce::dontSendNotification);
        digits.setToggleState (t.segment, juce::dontSendNotification);
        divisions.setToggleState (t.graticule, juce::dontSendNotification);
        dolphin.setToggleState (t.mascot == 1, juce::dontSendNotification);
        material.setSelected (t.face);
        material.refresh();
        behind.setSelected (t.scene != 0 ? artBehind : t.backdrop == 1 ? towersBehind : t.backdrop == 3 ? cockpitBehind : t.backdrop == 0 && t.hud ? marksBehind : nothingBehind);
        picture.setSelected (t.artKind() - 1);
        if (tab == art)
        {
            artBehindPicture = artPicture (t.artKind(), picture.cell (0).withHeight (56.0f).reduced (1.5f), 1.0f);
            behind.refresh();
        }
        syncColours();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = owner.theme();
        g.setFont (mono (12.0f, true));
        g.setColour (t[Role::label]);
        for (auto& c : captions) g.drawText (c.text, marginLeft, c.y, 240, 16, juce::Justification::centredLeft, false);

        if (! hint.isEmpty())
        {
            const int over = instrument.getOver();
            g.setFont (mono (11.0f));
            g.setColour (over >= 0 ? t[Role::label] : t.figures());
            g.drawText (over >= 0 ? getRoleInfo ((Role) over).label : "Click the part you want to colour", hint, juce::Justification::centred, false);
        }
        for (auto& r : rows)
        {
            auto a = r.area.toFloat();
            g.setColour (t[Role::label]);
            g.setFont (mono (12.0f));
            g.drawText (r.row->name, a, juce::Justification::centredLeft, false);
            const auto s = r.row->slider.getBounds().toFloat();
            detail::drawEnd (g, r.row->from, { s.getX() - 18.0f, a.getY(), 16.0f, a.getHeight() }, t.figures());
            detail::drawEnd (g, r.row->to,   { s.getRight() + 3.0f, a.getY(), 16.0f, a.getHeight() }, t.figures());
        }
        if (tab != colours) return;
        const bool whole = wholeOrPart.getSelected() == 0;
        g.setFont (mono (12.0f, true));
        g.setColour (t[Role::label]);
        if (whole) g.drawText ("Pick one colour", title, juce::Justification::centredLeft, false);
        else       g.drawText (getRoleInfo (part).label, title.withTrimmedLeft (22).withWidth (120), juce::Justification::centred, false);
        g.setFont (mono (11.0f));
        g.setColour (t.figures());
        const bool stronger = ! whole && t[part] != owner.themeManager().current()[part];
        g.drawText (whole ? (wholeColour() == owner.themeManager().current()[Role::accent] ? "The whole theme follows it" : "Its buttons are stronger, so that they show") : stronger ? "Shown a little stronger, so that it reads" : getRoleInfo (part).help, help, juce::Justification::centredLeft, false);
    }

    Role getPart() const                                { return part; }

private:
    struct Row { juce::String name; detail::End from, to; juce::Slider slider; };
    enum Behind { artBehind = 0, towersBehind, cockpitBehind, marksBehind, nothingBehind };

    static std::vector<detail::PictureChoice::Item> artItems()
    {
        std::vector<detail::PictureChoice::Item> items;
        const auto names = scene::names();
        for (int i = 1; i < scene::numKinds; ++i)
        {
            auto name = names[i].upToFirstOccurrenceOf (" (", false, false);
            if (i == scene::skyline)   name = "Bars in depth";
            if (i == scene::sphere)    name = "Sphere";
            if (i == scene::broadcast) name = "Broadcast";
            items.push_back ({ name, names[i] });
        }
        return items;
    }

    juce::Image artPicture (int kind, juce::Rectangle<float> r, float scale)
    {
        auto t = owner.themeManager().current();
        t.scene = t.art = kind;
        return thumbs->get ("a:" + juce::String (kind), t, juce::roundToInt (r.getWidth() * scale), juce::roundToInt (r.getHeight() * scale), true);
    }
    void themePictureReady (const juce::String& slot) override
    {
        if (tab != art || ! slot.startsWith ("a:")) return;
        const int kind = slot.substring (2).getIntValue();
        if (juce::isPositiveAndBelow (kind - 1, picture.size())) picture.refresh (kind - 1);
        if (kind == owner.themeManager().current().artKind())
        {
            artBehindPicture = artPicture (kind, picture.cell (0).withHeight (56.0f).reduced (1.5f), 1.0f);
            behind.refresh (artBehind);
        }
    }

    /** One click, one step to undo. */
    void change (const std::function<void (Theme&)>& what)
    {
        auto t = owner.themeManager().current();
        what (t);
        owner.step();
        owner.edit (t);
    }

    void colourChosen (juce::Colour c)
    {
        if (wholeOrPart.getSelected() == 0) { wholeTheme (c); return; }
        auto t = owner.themeManager().current();
        t[part] = c;
        owner.edit (t);
    }

    /** Every colour from one; the material, the lines and the pictures stay as they are. */
    void wholeTheme (juce::Colour c)
    {
        auto t = owner.themeManager().current();
        t.colours = Theme::derivedFrom (c, bodyTone.getSelected() == 1, t.name).colours;
        picked = c;
        pickedMade = t.colours;
        owner.edit (t);
    }

    /** The colour the whole theme was made from: the one picked (its buttons may have had to be made stronger), or the theme's own. */
    juce::Colour wholeColour() const
    {
        const auto& t = owner.themeManager().current();
        return t.colours == pickedMade ? picked : t[Role::accent];
    }

    void writeCode()
    {
        const auto text = "#" + owner.themeManager().current()[part].toDisplayString (false);
        if (code.getText() != text) code.setText (text, false);
    }

    void syncColours()
    {
        const auto& t = owner.themeManager().current();
        const bool whole = wholeOrPart.getSelected() == 0;
        instrument.setChosen (tab == colours && ! whole ? (int) part : -1);
        bodyTone.setSelected (t.isLightChassis() ? 1 : 0, juce::dontSendNotification);
        chooser.setSwatches (whole ? wholeSwatches() : partSwatches(), ! whole);
        chooser.show (whole ? wholeColour() : t[part]);
        code.applyColourToAllText (owner.theme()[Role::label]);
        if (! code.unfinished) writeCode();
        repaint();
    }

    /** The code of a colour: undo and redo are the editor's (its own brought back what had just been undone), and a letter that
        is not part of a code does nothing (it emptied the field). */
    struct CodeField : public juce::TextEditor
    {
        static constexpr const char* letters = "#0123456789abcdefABCDEF";
        bool unfinished = false;        // being typed: not a colour yet
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getModifiers().isCommandDown() && (k.isKeyCode ('z') || k.isKeyCode ('Z') || k.isKeyCode ('y') || k.isKeyCode ('Y')))
            {
                unfinished = false;
                return false;
            }
            const auto c = k.getTextCharacter();
            if (c > 32 && c < 127 && ! k.getModifiers().isCommandDown() && ! juce::String (letters).containsChar (c)) return true;
            return juce::TextEditor::keyPressed (k);
        }
    };

    static std::vector<juce::Colour> wholeSwatches()
    {
        std::vector<juce::Colour> s;
        for (float h : { 0.99f, 0.13f, 0.24f, 0.40f, 0.50f, 0.59f, 0.72f, 0.88f }) s.push_back (juce::Colour::fromHSV (h, h > 0.55f && h < 0.8f ? 0.62f : 0.72f, 1.0f, 1.0f));
        return s;
    }

    /** The colour the part had, then seven that go with this theme (as it was: they do not move while one is dragged). */
    std::vector<juce::Colour> partSwatches() const
    {
        const auto& from = owner.themeBefore();
        const auto was = from[part];
        const auto key = from[Role::accent].getSaturation() > 0.2f ? from[Role::accent] : from[Role::beam];
        const float h = key.getHue();
        const bool light = from.isLightChassis();
        std::vector<juce::Colour> s { was };
        auto add = [&s] (juce::Colour c)
        {
            c = c.withAlpha (1.0f);
            if (s.size() < 8 && std::find (s.begin(), s.end(), c) == s.end()) s.push_back (c);
        };
        auto hsv = [] (float hue, float sat, float bri) { return juce::Colour::fromHSV (hue - std::floor (hue), sat, bri, 1.0f); };
        auto around = [&] (juce::Colour c) { for (float d : { 0.03f, -0.03f, 0.06f, -0.06f }) add (c.withRotatedHue (d)); };
        switch (part)
        {
            case Role::chassis:
                add (hsv (h, 0.18f, 0.12f)); add (hsv (h, 0.30f, 0.20f)); add (hsv (h + 0.5f, 0.25f, 0.16f)); add (hsv (h, 0.0f, 0.08f));
                add (hsv (h, 0.10f, 0.91f)); add (hsv (h + 0.5f, 0.06f, 0.93f)); add (hsv (h, 0.35f, 0.55f));
                break;
            case Role::screen:
                add (hsv (h, 0.30f, 0.06f)); add (hsv (h, 0.55f, 0.10f)); add (hsv (h + 0.5f, 0.45f, 0.09f)); add (hsv (h, 0.0f, 0.03f));
                add (hsv (h + 0.33f, 0.45f, 0.08f)); add (hsv (h, 0.10f, 0.14f)); add (hsv (h, 0.08f, 0.22f));
                break;
            case Role::chassisEdge: case Role::grid:
                add (hsv (h, 0.18f, 0.22f)); add (hsv (h, 0.35f, 0.32f)); add (hsv (h + 0.5f, 0.30f, 0.28f)); add (hsv (h, 0.0f, 0.30f));
                add (hsv (h, 0.14f, 0.74f)); add (key.withMultipliedBrightness (0.55f)); add (hsv (h, 0.0f, 0.0f));
                break;
            case Role::label: case Role::labelDim: case Role::screenText:
            {
                const bool dark = light && part != Role::screenText;
                for (float sat : { 0.04f, 0.14f, 0.28f }) add (hsv (h, sat, dark ? 0.16f : 0.95f));
                for (float sat : { 0.10f, 0.22f }) add (hsv (h + 0.5f, sat, dark ? 0.20f : 0.92f));
                add (hsv (h, 0.10f, dark ? 0.40f : 0.62f)); add (key);
                break;
            }
            case Role::beam: case Role::beamAlt: case Role::accent:
                add (from[Role::beam]); add (from[Role::beamAlt]); add (from[Role::accent]); add (from[Role::meterMid]);
                for (float d : { 0.5f, 0.33f, -0.33f, 0.08f, -0.08f }) add (key.withRotatedHue (d));
                break;
            case Role::good:        for (float x : { 0.36f, 0.30f, 0.42f, 0.24f, 0.48f, 0.54f, 0.60f }) add (hsv (x, 0.60f, 0.85f)); break;
            case Role::warn:        for (float x : { 0.11f, 0.13f, 0.15f, 0.09f, 0.07f, 0.17f, 0.80f }) add (hsv (x, 0.75f, 0.96f)); break;
            case Role::bad:         for (float x : { 0.00f, 0.98f, 0.02f, 0.95f, 0.04f, 0.92f, 0.88f }) add (hsv (x, 0.78f, 0.96f)); break;
            case Role::meterLow: case Role::meterMid: case Role::meterHigh:
                add (from[Role::meterLow]); add (from[Role::meterMid]); add (from[Role::meterHigh]); add (from[Role::good]); add (from[Role::beam]); add (from[Role::accent]);
                around (was);
                break;
            case Role::numRoles: break;
        }
        for (float d : { 0.08f, -0.08f, 0.16f, -0.16f, 0.25f, 0.5f, -0.25f }) add (was.withRotatedHue (d));
        for (float d : { 0.2f, 0.4f, 0.6f, 0.8f, 0.9f }) add (was.interpolatedWith (juce::Colours::white, d));
        return s;
    }

    struct Caption { juce::String text; int y; };
    struct Placed { Row* row; juce::Rectangle<int> area; };

    ThemeEditor& owner;
    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    detail::InstrumentPicture instrument;
    Segmented wholeOrPart { { "Whole theme", "One part" }, { "One colour, and the whole theme follows", "Every part on its own: click it in the picture above" } };
    IconButton previous { Icon::back, "The part before" }, next { Icon::forward, "The next part" };
    CodeField code;
    detail::ColourChooser chooser;
    Segmented bodyTone { { "Dark", "Light" }, { "A dark body", "A light body" } };
    juce::TextButton surprise { "Surprise me" };
    detail::PictureChoice material, behind, picture;
    Row corners { "Corners", detail::End::cut, detail::End::round, {} }, wear { "Wear", detail::End::clean, detail::End::worn, {} },
        glow { "Glow", detail::End::dim, detail::End::glowing, {} }, thick { "Thickness", detail::End::thin, detail::End::thick, {} },
        trail { "Trail", detail::End::noTrail, detail::End::trail, {} };
    juce::ToggleButton marks { "Corner marks" }, oldScreen { "Old television lines" }, digits { "Digital clock numbers" },
                       divisions { "Oscilloscope divisions" }, dolphin { "Dolphin when it is quiet" };
    juce::Colour picked;
    decltype (Theme::colours) pickedMade {};
    juce::Image artBehindPicture;
    juce::Rectangle<int> hint, title, help;
    std::vector<Caption> captions;
    std::vector<Placed> rows;
    Role part = Role::beam;
};

//==============================================================================
struct ThemeThumbnailKeeper::Kept
{
    juce::SharedResourcePointer<detail::ThemeThumbCache> pictures;
    juce::SharedResourcePointer<detail::ThemeHistory> history;
};

ThemeThumbnailKeeper::ThemeThumbnailKeeper() : kept (std::make_unique<Kept>()) {}
ThemeThumbnailKeeper::~ThemeThumbnailKeeper() = default;

void ThemeThumbnailKeeper::prepare (int editorWidth, float scale)
{
    // a tile's width in a selector this wide: see ThemeEditor::layoutPage() and Gallery::layout()
    const int width = editorWidth - ThemeEditor::shadow - scrollBarWidth - marginLeft - marginRight;
    if (width < 60) return;
    const auto size = ThemeEditor::PresetCard::pictureSize (ThemeEditor::PresetCard::tileWidth (width), juce::jlimit (1.0f, 2.0f, scale));
    juce::SharedResourcePointer<ThemeManager> manager;
    auto ask = [&] (const Theme& t, bool isUser)
    {
        kept->pictures->get (detail::ThemeThumbCache::slotOf (t, isUser), t, size.x, size.y, false);
    };
    for (auto& t : Theme::factoryPresets())    ask (t, false);
    for (auto& t : manager->getUserThemes())   ask (t, true);
}

//==============================================================================
void ThemeEditor::Notice::set (const juce::String& what, bool isWarning)
{
    text = what;
    warning = isWarning;
    setVisible (text.isNotEmpty());
    toFront (false);
    repaint();
}

void ThemeEditor::Notice::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();
    g.setColour (t[Role::chassis].overlaidWith (t[Role::label].withAlpha (0.08f)));
    g.fillRect (r);
    g.setColour (t[Role::label].withAlpha (0.13f));
    g.fillRect (r.withHeight (1.0f));
    r = r.reduced ((float) marginLeft, 8.0f);
    g.setColour (t[warning ? Role::warn : Role::good]);
    g.fillRoundedRectangle (r.removeFromLeft (3.0f), 1.5f);
    g.setColour (t[Role::label]);
    g.setFont (mono (11.0f));
    g.drawFittedText (text, r.withTrimmedLeft (9.0f).toNearestInt(), juce::Justification::centredLeft, 2, 0.85f);
}

//==============================================================================
static constexpr int headerHeight = 44, tabsHeight = 36, footerHeight = 56, messageHeight = 40;      // (the message: room for two lines)

#if JUCE_MAC
 #define SUITE_COMMAND_KEY "Cmd"
#else
 #define SUITE_COMMAND_KEY "Ctrl"
#endif

ThemeEditor::ThemeEditor()
{
    setWantsKeyboardFocus (true);
    readLists();
    adopt();

    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
    backButton.setComponentID ("back");
    backButton.onClick = [this] { open (false); };
    addChildComponent (backButton);
    undoButton.setComponentID ("undo");
    undoButton.setTooltip ("Undo (" SUITE_COMMAND_KEY "+Z)");
    undoButton.onClick = [this] { undo(); };
    redoButton.setComponentID ("redo");
    redoButton.setTooltip ("Do it again (" SUITE_COMMAND_KEY "+Shift+Z)");
    redoButton.onClick = [this] { redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);

    gallery = std::make_unique<Gallery> (*this);
    workshop = std::make_unique<Workshop> (*this);
    viewport.setViewedComponent (gallery.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (scrollBarWidth);
    addAndMakeVisible (viewport);
    notice.setComponentID ("notice");
    notice.onClick = [this] { say ({}); };
    addChildComponent (notice);

    tabs.setComponentID ("tabs");
    tabs.setCapitals (false);
    tabs.onChange = [this] (int i) { showTab (i); };
    addChildComponent (tabs);

    customiseButton.setComponentID ("customise");
    customiseButton.setTooltip ("Change its colours, its material, its lines and its Art");
    customiseButton.setToggleState (true, juce::dontSendNotification);      // (the look of the main button)
    customiseButton.onClick = [this] { open (true); };
    addAndMakeVisible (customiseButton);

    nameField.setComponentID ("name");
    nameField.setFont (mono (12.0f));
    nameField.setTooltip ("The theme's name: what it is saved as");
    nameField.setText (themeManager().current().name, false);
    nameField.setIndents (8, 9);
    nameField.onTextChange = [this] { nameTyped = true; syncFooter(); };
    nameField.onReturnKey = [this]
    {
        if (saveButton.isEnabled()) doSave();
        if (asked.isEmpty()) grabKeyboardFocus();           // (a question: Return again answers it)
    };
    nameField.onEscapeKey = [this] { nameTyped = false; showName(); grabKeyboardFocus(); };
    nameField.onFocusLost = [this]
    {
        // a changed theme is called what they called it, saved or not (one from the lists: once it is changed or saved)
        auto t = themeManager().current();
        const auto typed = typedName();
        if (! nameTyped || typed.isEmpty() || typed == t.name || history->draft == 0) return;
        t.name = typed;
        step();
        edit (t);
        nameTyped = false;
    };
    addChildComponent (nameField);
    saveButton.setComponentID ("save");
    saveButton.onClick = [this] { doSave(); };
    addChildComponent (saveButton);
    moreButton.setComponentID ("more");
    moreButton.onClick = [this] { showMore(); };
    addAndMakeVisible (moreButton);

    for (auto* b : { &customiseButton, &saveButton }) b->getProperties().set ("plain", true);

    themeChanged();
}

ThemeEditor::~ThemeEditor()         { catchUp(); }

//==============================================================================
void ThemeEditor::readLists()
{
    usersThemes = themeManager().getUserThemes();
}

bool ThemeEditor::isListed (const Theme& t) const
{
    for (auto& f : Theme::factoryPresets()) if (f == t) return true;
    return std::find (usersThemes.begin(), usersThemes.end(), t) != usersThemes.end();
}

/** The theme that is on was put there by something else (another window, another program, the last time the app ran):
    if it is in no list, it is one that was changed and not saved. */
void ThemeEditor::adopt()
{
    auto& h = *history;
    const auto& now = themeManager().current();
    if (h.known && h.on == now) return;
    h.on = now;
    h.known = true;
    h.draft = 0;
    if (! isListed (now)) readLists();          // (another window may have saved it a moment ago)
    if (isListed (now)) return;
    for (auto& d : h.drafts) if (d.theme == now) { h.draft = d.id; return; }
    // (one that another program is changing at this moment comes again and again: it is one theme, not many)
    for (auto& d : h.drafts) if (d.found && ! d.changedHere && d.theme.name == now.name) { d.theme = now; h.draft = d.id; return; }
    detail::ThemeHistory::Draft d { ++h.lastId, now, now, {}, true };
    for (auto& u : usersThemes) if (u.name.equalsIgnoreCase (now.name)) { d.from = u; d.replaces = u.name; }
    h.draft = d.id;
    h.keep (d);
}

const Theme& ThemeEditor::themeBefore() const
{
    if (auto* d = history->find (history->draft)) return d->from;
    return history->on;
}

void ThemeEditor::put (const Theme& t)
{
    waiting.reset();
    lastPut = juce::Time::getMillisecondCounterHiRes();
    history->on = t;
    history->known = true;
    if (t == themeManager().current()) return;
    ownChange = true;
    themeManager().setCurrent (t);
}

void ThemeEditor::step()     { catchUp(); stepBegins = true; }

void ThemeEditor::catchUp()
{
    if (waiting) put (Theme (*waiting));
}

detail::ThemeHistory::Step ThemeEditor::asItIs (int made) const
{
    auto* d = history->find (history->draft);
    return { juce::SharedResourcePointer<ThemeManager>()->current(), d != nullptr ? *d : detail::ThemeHistory::Draft(), made };
}

void ThemeEditor::remember (int made)
{
    auto& h = *history;
    h.back.push_back (asItIs (made));
    if (h.back.size() > 200) h.back.erase (h.back.begin());
    h.forward.clear();
    stepBegins = false;
}

void ThemeEditor::edit (Theme t)
{
    if (t == themeManager().current()) { waiting.reset(); if (auto* d = history->find (history->draft)) d->theme = t; return; }
    auto& h = *history;
    if (auto* d = h.find (h.draft))
    {
        const bool began = stepBegins;
        if (began) { remember (0); d = h.find (h.draft); }
        d->theme = t;
        d->changedHere = true;
        // a drag: every window of the app is drawn anew with each change, so they get as many as leave half of the time to
        // the meters (thirty a second at the most); what is dragged follows the mouse
        const auto left = lastPut + apart - juce::Time::getMillisecondCounterHiRes();
        if (began || left <= 1.0) { put (t); return; }
        if (! waiting) juce::Timer::callAfterDelay (juce::jmax (1, (int) left), [sp = juce::Component::SafePointer<ThemeEditor> (this)] { if (sp) sp->catchUp(); });
        waiting = t;
        return;
    }
    // the first change to a theme from the lists: from here on it is another one, with a name of its own
    detail::ThemeHistory::Draft d { ++h.lastId, {}, themeManager().current(), {} };
    const bool theirs = std::any_of (usersThemes.begin(), usersThemes.end(), [&t] (const Theme& u) { return u.name == t.name; });
    const auto typed = nameTyped ? typedName() : juce::String();
    if (theirs)
    {
        d.replaces = t.name;
        if (typed.isNotEmpty()) t.name = typed;         // (under another name it is a new one)
    }
    else
    {
        const auto base = t.name;
        t = themeManager().asUserTheme (t);
        auto taken = [&h] (const juce::String& n) { return std::any_of (h.drafts.begin(), h.drafts.end(), [&n] (const auto& o) { return o.theme.name.equalsIgnoreCase (n); }); };
        for (int i = 2; taken (t.name); ++i) t.name = themeManager().freeName (base + " edit " + juce::String (i));
        if (typed.isNotEmpty() && typed != base) t.name = typed;
    }
    nameTyped = false;
    d.theme = t;
    remember (d.id);
    h.draft = d.id;
    h.keep (d);
    put (t);
}

void ThemeEditor::choose (const Theme& t, int draft)
{
    catchUp();
    auto& h = *history;
    if (t == themeManager().current() && draft == h.draft) return;
    // (what was undone can still be done again: every step is a whole theme, and looking at another one takes nothing away)
    auto undone = std::move (h.forward);
    remember (0);
    h.forward = std::move (undone);
    h.draft = draft;
    put (t);
    nameTyped = false;
    showName();
}

void ThemeEditor::undo()
{
    catchUp();
    auto& h = *history;
    if (h.back.empty()) return;
    auto to = h.back.back();
    h.back.pop_back();
    h.forward.push_back (asItIs (to.made));
    if (to.draft.id != 0 && h.find (to.draft.id) == nullptr) h.forward.back().ended = to.draft.id;       // (it had been saved: done again, it is again)
    if (to.made != 0) h.drop (to.made);         // (undone to the last step: nothing of it is left in the list)
    const int last = h.lastId;
    restore (to);
    if (h.lastId != last) h.forward.back().ended = h.draft;         // (a theme deleted since: back as one not saved, until this is done again)
}

void ThemeEditor::redo()
{
    catchUp();
    auto& h = *history;
    if (h.forward.empty()) return;
    auto to = h.forward.back();
    h.forward.pop_back();
    h.back.push_back (asItIs (to.made));
    if (to.ended != 0) h.drop (to.ended);
    restore (to);
}

void ThemeEditor::restore (const detail::ThemeHistory::Step& s)
{
    auto& h = *history;
    stepBegins = true;
    h.draft = s.draft.id;
    if (s.draft.id != 0) h.keep (s.draft);
    put (s.theme);
    if (h.draft == 0 && ! isListed (s.theme)) { h.known = false; adopt(); }      // (it was deleted since)
    nameTyped = false;
    showName();
    // (the same theme with another draft: no change of theme will be told)
    themeChanged();
}

bool ThemeEditor::keyPressed (const juce::KeyPress& k)
{
    using juce::KeyPress; using juce::ModifierKeys;
    if (k == KeyPress ('z', ModifierKeys::commandModifier, 0))                                       { undo(); return true; }
    if (k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)
        || k == KeyPress ('y', ModifierKeys::commandModifier, 0))                                    { redo(); return true; }
    return false;
}

//==============================================================================
void ThemeEditor::themeChanged()
{
    if (std::exchange (ownChange, false)) toBeShown = true;
    else                                  readLists();
    adopt();

    if (customising) workshop->sync();
    else
    {
        // the tiles there should be now
        juce::String tiles;
        for (auto& d : history->drafts) if (! isListed (d.theme)) tiles << "d" << d.id << d.theme.name << "\n";
        for (auto& u : usersThemes) tiles << "u" << u.name << juce::String::toHexString (u.toJson().hashCode64()) << "\n";
        if (tiles != std::exchange (galleryShows, tiles)) gallery->rebuild();
        else                                              gallery->sync();
    }

    if (! nameTyped) showName();
    nameField.applyColourToAllText (theme()[Role::label]);
    syncFooter();
    repaint();
}

juce::String ThemeEditor::typedName() const         { return nameField.getText().trim().substring (0, 48).trim(); }
void ThemeEditor::showName()                        { if (const auto& n = themeManager().current().name; nameField.getText() != n) nameField.setText (n, false); }

void ThemeEditor::syncFooter()
{
    const auto& now = themeManager().current();
    undoButton.setEnabled (! history->back.empty());
    redoButton.setEnabled (! history->forward.empty());

    const bool changed = ! isListed (now), renamed = nameTyped && typedName() != now.name.trim();
    const bool theirs = std::find (usersThemes.begin(), usersThemes.end(), now) != usersThemes.end();
    saveButton.setButtonText (theirs && ! renamed ? "Saved" : "Save");
    saveButton.setEnabled (changed || renamed);
    saveButton.setToggleState (changed || renamed, juce::dontSendNotification);
    saveButton.setTooltip (notice.isVisible() ? juce::String()                // (it would come up over the line)
                           : changed || renamed ? "Keep it with your themes: every plugin of the suite will have it"
                           : theirs ? "It is with your themes" : "Nothing to save: this theme is as it came");

    const auto label = "Customise " + now.name;
    customiseButton.setButtonText (textWidth (mono (12.0f, true), label) < (float) customiseButton.getWidth() - 24.0f ? label : "Customise");
}

//==============================================================================
void ThemeEditor::open (bool workshopPage)
{
    if (customising == workshopPage) return;
    if (! customising) galleryAt = viewport.getViewPositionY();
    customising = workshopPage;
    viewport.setViewedComponent (customising ? (juce::Component*) workshop.get() : gallery.get(), false);
    backButton.setVisible (customising);
    tabs.setVisible (customising);
    nameField.setVisible (customising);
    saveButton.setVisible (customising);
    customiseButton.setVisible (! customising);
    if (customising) showTab (Workshop::colours);
    resized();
    themeChanged();
    if (! customising) { viewport.setViewPosition (0, galleryAt); showActive(); }
}

void ThemeEditor::showTab (int i)
{
    tabs.setSelected (i, juce::dontSendNotification);
    const bool other = (int) workshop->tab != i;
    workshop->tab = (Workshop::Tab) i;
    layoutPage();
    if (other) viewport.setViewPosition (0, 0);
}

void ThemeEditor::bringIntoView (int top, int bottom)
{
    const auto view = viewport.getViewArea();
    if (bottom > view.getBottom()) viewport.setViewPosition (0, juce::jmin (top - 4, bottom - view.getHeight()));
}

void ThemeEditor::layoutPage()
{
    const int width = viewport.getWidth() - scrollBarWidth;
    if (width < 60) return;
    if (customising) workshop->layout (width, viewport.getHeight());
    else             gallery->layout (width);
}

void ThemeEditor::paint (juce::Graphics& g)
{
    // an even ground: what is to be looked at here are the themes, not the panel they are in
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();
    g.setColour (t[Role::chassis]);
    g.fillRect (r);
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (r.removeFromLeft ((float) shadow));
    const auto line = t[Role::label].withAlpha (0.13f);
    g.setColour (line);
    g.fillRect (r.getX(), r.getY(), 1.0f, r.getHeight());
    const float below = (float) (customising ? tabs.getBottom() : headerHeight);
    g.fillRect (r.getX(), below, r.getWidth(), 1.0f);
    const float footerTop = r.getBottom() - (float) footerHeight;
    g.fillRect (r.getX(), footerTop, r.getWidth(), 1.0f);

    g.setColour (t[Role::label]);
    g.setFont (mono (15.0f, true));
    g.drawText (customising ? "Customise" : "Themes", r.withHeight ((float) headerHeight).withTrimmedLeft (customising ? 42.0f : (float) marginLeft), juce::Justification::centredLeft, false);
}

void ThemeEditor::paintOverChildren (juce::Graphics&)
{
    // the last of the window to be drawn: how long the change took, from the mouse to the screen
    if (std::exchange (toBeShown, false)) apart = juce::jlimit (32.0, 110.0, 2.0 * (juce::Time::getMillisecondCounterHiRes() - lastPut));
}

void ThemeEditor::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (shadow);
    auto header = r.removeFromTop (headerHeight).reduced (8, 8);
    closeButton.setBounds (header.removeFromRight (28));
    header.removeFromRight (8);
    redoButton.setBounds (header.removeFromRight (28));
    undoButton.setBounds (header.removeFromRight (28));
    backButton.setBounds (header.removeFromLeft (28));
    if (customising) tabs.setBounds (r.removeFromTop (tabsHeight).reduced (8, 0));

    auto footer = r.removeFromBottom (footerHeight).reduced (marginLeft, 12);
    moreButton.setBounds (footer.removeFromRight (32));
    footer.removeFromRight (6);
    customiseButton.setBounds (footer);
    saveButton.setBounds (footer.removeFromRight (74));
    footer.removeFromRight (8);
    nameField.setBounds (footer);

    notice.setBounds (r.withTop (r.getBottom() - messageHeight));
    viewport.setBounds (r.withTrimmedTop (1));
    layoutPage();
    syncFooter();

    if (! opened && viewport.getHeight() > 0) { opened = true; showActive(); }
}

void ThemeEditor::showActive()
{
    if (customising) return;
    const auto tile = gallery->activeTile();
    if (! tile.isEmpty() && ! viewport.getViewArea().contains (viewport.getViewArea().withY (tile.getY()).withHeight (tile.getHeight())))
        viewport.setViewPosition (0, juce::jmax (0, tile.getCentreY() - viewport.getViewHeight() / 2));
}

//==============================================================================
void ThemeEditor::showMore()
{
    catchUp();
    const auto& now = themeManager().current();
    const bool theirs = std::find (usersThemes.begin(), usersThemes.end(), now) != usersThemes.end();
    auto call = [this] (void (ThemeEditor::*f)()) { return [sp = juce::Component::SafePointer<ThemeEditor> (this), f] { if (sp) (sp.getComponent()->*f)(); }; };
    juce::PopupMenu m;
    m.addItem ("Import a theme file...", call (&ThemeEditor::doImport));
    m.addItem ("Export \"" + now.name + "\" to a file...", call (&ThemeEditor::doExport));
    if (! isListed (now) || theirs) m.addSeparator();
    if (! isListed (now))
        m.addItem (cameFrom (history->draft).second ? "Throw the changes away: back to \"" + cameFrom (history->draft).first.name + "\""
                                                    : "Throw it away and use \"" + cameFrom (history->draft).first.name + "\"", [sp = juce::Component::SafePointer<ThemeEditor> (this), id = history->draft] { if (sp) sp->throwAway (id); });
    if (theirs)
        m.addItem ("Delete \"" + now.name + "\"", [sp = juce::Component::SafePointer<ThemeEditor> (this), name = now.name] { if (sp) sp->doDelete (name); });
    showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (&moreButton));
}

void ThemeEditor::say (const juce::String& text, bool warning)
{
    notice.set (text, warning);
    asked.clear();
    syncFooter();
    if (text.isEmpty()) return;
    juce::Timer::callAfterDelay (7000, [sp = juce::Component::SafePointer<ThemeEditor> (this), id = ++messageId]
    {
        if (sp != nullptr && sp->messageId == id) sp->say ({});
    });
}

bool ThemeEditor::confirmed (const juce::String& action, const juce::String& question)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (asked == action && now - askedAt > 700.0) return true;
    if (asked == action) return false;              // (a double click: nobody has read the question yet)
    say (question, true);
    asked = action;
    askedAt = now;
    return false;
}

std::pair<Theme, bool> ThemeEditor::cameFrom (int draftId) const
{
    const auto* d = history->find (draftId);
    if (d == nullptr || (d->found && d->replaces.isEmpty())) return { Theme::defaultTheme(), false };
    return { d->from, true };
}

void ThemeEditor::doSave()
{
    catchUp();
    auto& h = *history;
    auto t = themeManager().current();
    const auto* d = h.find (h.draft);
    // the theme of theirs that this one is a change of - if it is still the one that was changed (not a newer one with its name)
    readLists();
    juce::String its = d != nullptr ? juce::String() : t.name;
    if (d != nullptr && d->replaces.isNotEmpty() && std::find (usersThemes.begin(), usersThemes.end(), d->from) != usersThemes.end()) its = d->replaces;
    if (typedName().isNotEmpty())                    t.name = typedName();
    else if (nameField.getText().trim().isEmpty())   t.name = themeManager().freeName ("My theme");

    // the name of another theme of theirs than the one they are changing
    if (! t.name.equalsIgnoreCase (its) && themeManager().hasUserTheme (t.name)
        && ! confirmed ("save " + t.name, "You already have a \"" + t.name + "\". Save again to replace it, or change the name."))
        return;

    ownChange = true;
    const auto saved = themeManager().saveUserTheme (t);
    if (saved.wasOk())
    {
        const int was = h.draft;
        h.on = themeManager().current();
        h.known = true;
        h.drop (was);
        h.draft = 0;
        nameTyped = false;
        showName();
    }
    readLists();
    ownChange = true;
    themeChanged();
    say (saved.wasOk() ? "Saved \"" + t.name + "\"" : saved.getErrorMessage(), saved.failed());
}

void ThemeEditor::doDelete (const juce::String& name)
{
    catchUp();
    const auto now = themeManager().current();
    const bool on = now.name == name && std::find (usersThemes.begin(), usersThemes.end(), now) != usersThemes.end();
    const auto deleted = themeManager().deleteUserTheme (name);
    readLists();
    if (deleted.wasOk() && on)
    {
        remember (0);                       // (undo brings its colours back, not saved)
        if (history->draft != 0) history->drop (history->draft);
        put (Theme::defaultTheme());
        nameTyped = false;
    }
    ownChange = true;
    themeChanged();
    showActive();
    say (deleted.wasOk() ? "Deleted \"" + name + "\"" : deleted.getErrorMessage(), deleted.failed());
}

void ThemeEditor::throwAway (int draftId)
{
    auto& h = *history;
    const auto* d = h.find (draftId);
    if (d == nullptr) return;
    const auto name = d->theme.name;
    const auto from = cameFrom (draftId).first;
    if (h.draft == draftId)
    {
        remember (0);                       // (undo brings it back)
        h.drop (draftId);
        put (from);
        if (! isListed (from)) { h.known = false; adopt(); }
        nameTyped = false;
        showName();
    }
    else
        h.drop (draftId);
    ownChange = true;
    themeChanged();
    say ("Thrown away: \"" + name + "\"" + (h.draft == 0 && ! h.back.empty() && h.back.back().draft.id == draftId ? ". Undo brings it back" : ""));
}

void ThemeEditor::doImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import theme", themeManager().getThemesFolder(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [sp = juce::Component::SafePointer<ThemeEditor> (this)] (const juce::FileChooser& fc)
    {
        if (sp != nullptr && fc.getResult() != juce::File()) sp->importFrom (fc.getResult());
    });
}

void ThemeEditor::importFrom (const juce::File& file)
{
    catchUp();
    const auto before = asItIs (0);
    const auto in = themeManager().importTheme (file);
    if (in.result.failed()) { say (in.result.getErrorMessage(), true); return; }
    auto& h = *history;
    if (! (before.theme == in.theme)) h.back.push_back (before);
    h.draft = 0;
    h.on = in.theme;
    h.known = true;
    readLists();
    nameTyped = false;
    showName();
    ownChange = true;
    themeChanged();
    showActive();
    const auto name = "\"" + in.theme.name + "\"";
    say (in.renamed ? "You already had a theme with that name: this one was added as " + name
         : in.added ? "Added to your themes: " + name
                    : "You already have " + name + ": it is on now");
}

void ThemeEditor::doExport()
{
    auto t = themeManager().current();
    if (nameTyped && typedName().isNotEmpty()) t.name = typedName();        // the name they see
    chooser = std::make_unique<juce::FileChooser> ("Export theme",
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                                       .getChildFile (juce::File::createLegalFileName (t.name) + ".json"),
                                                   "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [sp = juce::Component::SafePointer<ThemeEditor> (this), t] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (sp == nullptr || file == juce::File()) return;
        if (! file.hasFileExtension ("json"))      // (added here: the dialog did not ask about replacing this one)
            file = file.getSiblingFile (file.getFileName() + ".json").getNonexistentSibling();
        const auto written = sp->themeManager().exportTheme (t, file);
        sp->say (written.wasOk() ? "Written: " + file.getFileName() + " (in " + file.getParentDirectory().getFileName() + ")" : written.getErrorMessage(), written.failed());
    });
}

} // namespace suite
