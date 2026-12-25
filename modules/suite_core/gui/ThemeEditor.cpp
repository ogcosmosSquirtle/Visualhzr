namespace suite
{

//==============================================================================
namespace
{
    /** ColourSelector wrapper that reports every change (live editing). */
    class ColourPopup : public juce::Component, private juce::ChangeListener
    {
    public:
        ColourPopup (juce::Colour initial, std::function<void (juce::Colour)> cb) : callback (std::move (cb))
        {
            selector.setCurrentColour (initial, juce::dontSendNotification);
            selector.addChangeListener (this);
            addAndMakeVisible (selector);
            setSize (250, 290);
        }
        ~ColourPopup() override   { selector.removeChangeListener (this); }
        void resized() override   { selector.setBounds (getLocalBounds()); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            if (callback) callback (selector.getCurrentColour().withAlpha (1.0f));
        }

        juce::ColourSelector selector { juce::ColourSelector::showColourAtTop
                                      | juce::ColourSelector::editableColour
                                      | juce::ColourSelector::showSliders
                                      | juce::ColourSelector::showColourspace };
        std::function<void (juce::Colour)> callback;
    };
}

static constexpr int contentMargin = 14, scrollBarWidth = 6;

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

/** One theme as a sample of itself: its Art, its name and its three main colours on a tile of its own material and
    corners.  Everything that stands still is one picture, made once; the mouse only lights the Art up. */
class ThemeEditor::PresetCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int tileH = 68, gap = 8;
    static int columns (int width)                    { return juce::jmax (1, width / 128); }
    static int tileWidth (int width)                  { const int n = columns (width); return (width - (n - 1) * gap) / n; }

    PresetCard (Theme t, bool user) : preview (std::move (t)), isUser (user)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Load \"" + preview.name + "\"" + (isUser ? " (right-click to delete it)" : ""));
        slot = detail::ThemeThumbCache::slotOf (preview, isUser);
    }

    /** The size of the picture of a theme's Art on a tile this wide, in the screen's own pixels. */
    static juce::Point<int> pictureSize (int width, float scale)
    {
        const auto d = art ((float) width);
        return { juce::roundToInt (d.getWidth() * scale), juce::roundToInt (d.getHeight() * scale) };
    }

    juce::String slot;      // where its picture is kept

    std::function<void (const Theme&)> onPick;
    std::function<void (const Theme&)> onDelete;
    std::function<void()> onAnimate;
    bool active = false, hover = false;
    float lit = 0.0f;       // its Art: 0 = at rest, 1 = lit (under the mouse, or the theme that is on)

    /** Its picture has come, or it was chosen: the tile is made again. */
    void refresh()                                    { front = {}; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto& p = preview;
        // (the screen's own pixels: on a Windows screen set to 125 or 150 % the names stay sharp)
        const float scale = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (front.isNull() || ! juce::exactlyEqual (scale, frontScale)) make (scale);
        const auto r = getLocalBounds().toFloat();
        g.setOpacity (1.0f);
        g.drawImage (front, r);
        if (lit < 0.99f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.30f * (1.0f - lit)));
            g.fillRoundedRectangle (art ((float) getWidth()), corner());
        }
        if (active || lit > 0.01f)
        {
            g.setColour (active ? p[Role::accent] : draw::readable (p[Role::label], p[Role::chassis], 4.5f).withAlpha (0.55f * lit));
            g.strokePath (draw::shape (r.reduced (active ? 0.9f : 0.6f), p), juce::PathStrokeType (active ? 1.8f : 1.0f));
        }
    }

    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  if (onAnimate) onAnimate(); }
    void mouseExit  (const juce::MouseEvent&) override  { hover = false; if (onAnimate) onAnimate(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (! isUser) return;
            juce::PopupMenu m;
            m.addItem ("Apply", [this] { if (onPick) onPick (preview); });
            m.addItem ("Delete \"" + preview.name + "\"", [this] { if (onDelete) onDelete (preview); });
            showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this));
            return;
        }
        if (e.mouseWasClicked() && onPick) onPick (preview);
    }

private:
    static constexpr float edge = 5.0f, foot = 19.0f;

    /** Where the Art is on a tile this wide. */
    static juce::Rectangle<float> art (float width)     { return { edge, edge, width - 2.0f * edge, (float) tileH - edge - foot }; }

    float corner() const                                { return juce::jlimit (0.0f, 5.0f, preview.cornerRadius * 0.6f); }

    void make (float scale)
    {
        frontScale = scale;
        front = draw::cacheImage (*this, juce::Image::ARGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), true);
        juce::Graphics g (front);
        g.addTransform (juce::AffineTransform::scale ((float) front.getWidth() / (float) getWidth(), (float) front.getHeight() / (float) getHeight()));
        const auto& p = preview;
        const auto r = getLocalBounds().toFloat(), a = art (r.getWidth());

        // the tile: the theme's chassis, a little light on its upper edge
        const auto outline = draw::shape (r.reduced (0.5f), p);
        g.setGradientFill (juce::ColourGradient::vertical (p[Role::chassis].brighter (0.07f), 0.0f, p[Role::chassis].darker (0.06f), r.getBottom()));
        g.fillPath (outline);
        g.setColour (p[Role::chassisEdge]);
        g.strokePath (outline, juce::PathStrokeType (1.0f));

        // its Art
        g.setColour (p[Role::screen]);
        g.fillRoundedRectangle (a, corner());
        const auto size = pictureSize (getWidth(), scale);
        if (const auto img = thumbs->get (slot, p, size.x, size.y, true); img.isValid()) picture = img;
        if (picture.isValid())          // (moved to a screen with other pixels: the one there was, until the right one comes)
        {
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path window;
            window.addRoundedRectangle (a, corner());
            g.reduceClipRegion (window);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (picture, a, juce::RectanglePlacement::fillDestination);
        }
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawRoundedRectangle (a, corner(), 1.0f);

        // its three main colours, then the name in what is left
        auto line = juce::Rectangle<float> (a.getX() + 3.0f, a.getBottom(), a.getWidth() - 5.0f, foot);
        const Role mains[] = { Role::accent, Role::beamAlt, Role::beam };
        for (auto role : mains)
        {
            const auto dot = line.removeFromRight (9.0f).withSizeKeepingCentre (6.0f, 6.0f);
            g.setColour (p[role]);
            g.fillRoundedRectangle (dot, juce::jmin (3.0f, corner()));
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.drawRoundedRectangle (dot, juce::jmin (3.0f, corner()), 0.7f);
        }
        line.removeFromRight (5.0f);
        const auto font = labelFont (10.0f, active);
        auto name = p.name.toUpperCase();
        if (textWidth (font, name) > line.getWidth())
        {
            while (name.isNotEmpty() && textWidth (font, name + "...") > line.getWidth()) name = name.dropLastCharacters (1);
            name = name.trimEnd() + "...";
        }
        draw::label (g, name, line, draw::readable (p[Role::label], p[Role::chassis], 6.5f), 10.0f, juce::Justification::centredLeft, active);
    }

    void resized() override                             { front = {}; }

    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    juce::Image front, picture;
    float frontScale = 0.0f;
    Theme preview;
    bool isUser = false;
};

//==============================================================================
class ThemeEditor::ColourRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    ColourRow (Role r) : role (r)
    {
        setTooltip (getRoleInfo (r).help);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void (ColourRow&)> onClick;
    Role role;

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->current();
        auto r = getLocalBounds().toFloat().reduced (2.0f, 1.0f);
        if (hover)
        {
            g.setColour (t[Role::label].withAlpha (0.06f));
            g.fillRoundedRectangle (r, 4.0f);
        }

        auto sw = r.removeFromLeft (r.getHeight()).reduced (3.0f);
        g.setColour (t[role]);
        g.fillRoundedRectangle (sw, 3.0f);
        g.setColour (t[Role::chassisEdge]);
        g.drawRoundedRectangle (sw, 3.0f, 1.0f);

        r.removeFromLeft (8.0f);
        g.setColour (t[Role::label]);
        g.setFont (mono (12.0f));
        g.drawText (getRoleInfo (role).label, r, juce::Justification::centredLeft);
        g.setColour (t[Role::labelDim]);
        g.drawText ("#" + t[role].toDisplayString (false), r.withTrimmedRight (4.0f), juce::Justification::centredRight);
    }

    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp    (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick (*this); }

private:
    juce::SharedResourcePointer<ThemeManager> manager;
    bool hover = false;
};

//==============================================================================
class ThemeEditor::Content : public juce::Component, private juce::Timer, private detail::ThemeThumbCache::Listener
{
public:
    ~Content() override     { thumbs->listeners.remove (this); }

    explicit Content (ThemeEditor& o) : owner (o)
    {
        thumbs->listeners.add (this);
        auto setupSlider = [this] (juce::Slider& s, double lo, double hi, double step, const juce::String& tip)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s.setRange (lo, hi, step);
            s.setTooltip (tip);
            s.onValueChange = [this] { pushStyle(); };
            addAndMakeVisible (s);
        };
        setupSlider (glow,        0.0, 1.0,  0.01, "Bloom around every trace");
        setupSlider (width,       0.5, 4.0,  0.05, "Thickness of the beam");
        setupSlider (persistence, 0.0, 0.95, 0.01, "Phosphor afterglow on the X-Y display");
        setupSlider (corner,      0.0, 16.0, 0.5,  "Roundness of panels and displays");
        setupSlider (grit,        0.0, 1.0,  0.01, "Grain, scratches and dust: from clean to well-worn");
        setupSlider (chamfer,     0.0, 16.0, 0.5,  "Cut corners (futuristic). 0 = rounded corners");

        surface.addItemList ({ "Plain", "Brushed metal", "Glossy plastic", "Frosted glass", "Comic ink (paper)", "Wood planks" }, 1);
        surface.setTooltip ("Material of the body and panels");
        surface.onChange = [this] { pushStyle(); };
        addAndMakeVisible (surface);
        background.addItemList ({ "HUD grid", "Light towers", "Clean", "Cockpit HUD" }, 1);
        background.setTooltip ("What is drawn behind the panels");
        background.onChange = [this] { pushStyle(); };
        addAndMakeVisible (background);
        sceneBox.addItemList (scene::names(), 1);
        sceneBox.setTooltip ("Living artwork that reacts to the music: behind the panels and in the Art monitor (+ > Art)");
        sceneBox.onChange = [this] { pushStyle(); };
        addAndMakeVisible (sceneBox);
        artBox.addItemList (scene::names(), 1);
        artBox.setTooltip ("What the Art monitor shows (+ > Art) when the theme has no scene behind the panels");
        artBox.onChange = [this] { pushStyle(); };
        addAndMakeVisible (artBox);
        for (auto* b : { &lcd, &grat, &mascot })
        {
            b->onClick = [this] { pushStyle(); };
            addAndMakeVisible (b);
        }
        lcd.setButtonText ("LCD numbers");
        lcd.setTooltip ("Big readouts as 7-segment display digits");
        grat.setButtonText ("Scope graticule");
        grat.setTooltip ("Oscilloscope-style divisions and minor ticks on the scope and X-Y displays");
        mascot.setButtonText ("Dolphin");
        mascot.setTooltip ("A dolphin swims across the displays while there is no sound");

        hud.setButtonText ("HUD marks");
        hud.setTooltip ("Corner brackets and tick marks on panels and displays");
        hud.onClick = [this] { pushStyle(); };
        addAndMakeVisible (hud);

        scan.setButtonText ("CRT scanlines");
        scan.onClick = [this] { pushStyle(); };
        addAndMakeVisible (scan);

        lightBody.setButtonText ("Light body");
        lightBody.setTooltip ("Used by ONE COLOUR: light (cream) or dark chassis");
        addAndMakeVisible (lightBody);

        oneColour.setTooltip ("Pick a single colour and get a complete, legible theme built around it");
        oneColour.onClick = [this]
        {
            owner.openColourPicker (manager->current()[Role::accent], oneColour.getScreenBounds(), [this, name = manager->freeName ("Custom")] (juce::Colour c)
            {
                auto t = Theme::derivedFrom (c, lightBody.getToggleState(), name);
                t.glow = manager->current().glow; t.beamWidth = manager->current().beamWidth;
                t.persistence = manager->current().persistence; t.cornerRadius = manager->current().cornerRadius;
                t.scanlines = manager->current().scanlines;
                t.grit = manager->current().grit; t.chamfer = manager->current().chamfer; t.hud = manager->current().hud;
                t.face = manager->current().face; t.segment = manager->current().segment; t.graticule = manager->current().graticule;
                t.backdrop = manager->current().backdrop; t.mascot = manager->current().mascot;
                t.scene = manager->current().scene; t.art = manager->current().art;
                manager->setCurrent (t);
            });
        };
        addAndMakeVisible (oneColour);

        for (int i = 0; i < numRoles; ++i)
        {
            auto* row = rows.add (new ColourRow ((Role) i));
            row->onClick = [this] (ColourRow& rw)
            {
                const auto role = rw.role;
                owner.openColourPicker (manager->current()[role], rw.getScreenBounds(), [this, role] (juce::Colour c)
                {
                    auto t = manager->current();
                    if (t[role] == c) return;
                    t[role] = c;
                    manager->setCurrent (manager->asUserTheme (t));
                });
            };
            addAndMakeVisible (row);
        }

        rebuildPresets();
        syncFromTheme();
    }

    void rebuildPresets()
    {
        for (auto* c : cards) removeChildComponent (c);
        cards.clear();

        auto factory = Theme::factoryPresets();
        auto user = manager->getUserThemes();
        auto add = [this] (const Theme& t, bool isUser)
        {
            auto* card = cards.add (new PresetCard (t, isUser));
            card->onPick = [this] (const Theme& th) { manager->setCurrent (th); };
            card->onAnimate = [this] { startTimerHz (60); };
            card->onDelete = [this] (const Theme& th)
            {
                // its menu named the theme: that was the question.  (Deleting rebuilds the list, this card included:
                // not from inside its own click.)
                juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ThemeEditor> (&owner), name = th.name] { if (sp) sp->doDelete (name); });
            };
            addAndMakeVisible (card);
        };
        for (auto& t : factory) add (t, false);
        for (auto& t : user)    add (t, true);
        numFactory = (int) factory.size();
        snapNext = true;            // fresh tiles: the one that is on is lit at once, no animation
        resized();
    }

    /** The tile of the theme that is on (empty: a theme that is not in the list). */
    juce::Rectangle<int> activeTile() const
    {
        for (auto* c : cards)
            if (c->active) return c->getBounds();
        return {};
    }

    void syncFromTheme()
    {
        const auto& t = manager->current();
        glow.setValue (t.glow, juce::dontSendNotification);
        width.setValue (t.beamWidth, juce::dontSendNotification);
        persistence.setValue (t.persistence, juce::dontSendNotification);
        corner.setValue (t.cornerRadius, juce::dontSendNotification);
        scan.setToggleState (t.scanlines, juce::dontSendNotification);
        grit.setValue (t.grit, juce::dontSendNotification);
        chamfer.setValue (t.chamfer, juce::dontSendNotification);
        hud.setToggleState (t.hud, juce::dontSendNotification);
        surface.setSelectedItemIndex (t.face, juce::dontSendNotification);
        background.setSelectedItemIndex (t.backdrop, juce::dontSendNotification);
        sceneBox.setSelectedItemIndex (t.scene, juce::dontSendNotification);
        artBox.setSelectedItemIndex (t.art, juce::dontSendNotification);
        lcd.setToggleState (t.segment, juce::dontSendNotification);
        grat.setToggleState (t.graticule, juce::dontSendNotification);
        mascot.setToggleState (t.mascot == 1, juce::dontSendNotification);
        lightBody.setToggleState (t.isLightChassis(), juce::dontSendNotification);

        // highlight the tile whose content matches the current theme
        const auto all = manager->getAllThemes();
        for (int i = 0; i < cards.size(); ++i)
        {
            const bool on = i < (int) all.size() && all[(size_t) i].colours == t.colours && all[(size_t) i].name == t.name;
            if (std::exchange (cards[i]->active, on) != on) cards[i]->refresh();
        }

        if (snapNext)
        {
            snapNext = false;
            for (auto* c : cards) c->lit = c->active || c->hover ? 1.0f : 0.0f;
        }
        else
            startTimerHz (60);

        for (auto* r : rows)  r->repaint();
        repaint();
    }

    void timerCallback() override
    {
        // a tile lights up under the mouse, or when its theme is chosen
        bool moving = false;
        auto approach = [] (float& v, float to, float rate)
        {
            if (std::abs (v - to) < 0.004f) { const bool changed = std::abs (v - to) > 0.0f; v = to; return changed; }
            v += (to - v) * rate;
            return true;
        };
        for (auto* c : cards)
        {
            if (approach (c->lit, c->active || c->hover ? 1.0f : 0.0f, 0.18f)) { c->repaint(); moving = true; }
        }
        if (! moving) stopTimer();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (contentMargin, 0);
        int y = 0;

        sections.clear();
        auto section = [&] (const juce::String& title)
        {
            sections.push_back ({ title, juce::Rectangle<int> (r.getX(), y, r.getWidth(), 26) });
            y += 26;
        };

        // a gallery: ours, then theirs
        auto gallery = [&] (int from, int to)
        {
            const int n = PresetCard::columns (r.getWidth()), w = PresetCard::tileWidth (r.getWidth());
            for (int i = from; i < to; ++i)
            {
                const int k = i - from;
                cards[i]->setBounds (r.getX() + (k % n) * (w + PresetCard::gap), y + (k / n) * (PresetCard::tileH + PresetCard::gap), w, PresetCard::tileH);
            }
            y += (to - from + n - 1) / n * (PresetCard::tileH + PresetCard::gap) + 8;
        };
        section ("Factory");
        gallery (0, numFactory);
        if (cards.size() > numFactory)
        {
            section ("Yours");
            gallery (numFactory, cards.size());
        }

        section ("Build from one colour");
        oneColour.setBounds (r.getX(), y, r.getWidth() / 2 - 4, 26);
        lightBody.setBounds (r.getX() + r.getWidth() / 2 + 4, y, r.getWidth() / 2 - 4, 26);
        y += 30 + 12;

        section ("Colours");
        juce::String lastGroup;
        for (auto* row : rows)
        {
            const juce::String group = getRoleInfo (row->role).group;
            if (group != lastGroup && lastGroup.isNotEmpty())
            {
                groupLabels.set (group, y);
                y += 14;
            }
            else if (lastGroup.isEmpty())
            {
                groupLabels.set (group, y);
                y += 14;
            }
            lastGroup = group;
            row->setBounds (r.getX(), y, r.getWidth(), 24);
            y += 24;
        }
        y += 12;

        section ("Style");
        auto styleRow = [&] (juce::Component& c, const juce::String& name)
        {
            styleLabels.set (name, y);
            c.setBounds (r.getX() + 96, y, r.getWidth() - 96, 26);
            y += 30;
        };
        styleRow (glow, "Glow");
        styleRow (width, "Beam");
        styleRow (persistence, "Afterglow");
        styleRow (corner, "Roundness");
        styleRow (grit, "Grit");
        styleRow (chamfer, "Cut corners");
        styleRow (surface, "Surface");
        styleRow (background, "Background");
        styleRow (sceneBox, "Scene");
        styleRow (artBox, "Art");
        scan.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        hud.setBounds (r.getX() + r.getWidth() / 2, y, r.getWidth() / 2, 26);
        y += 30;
        lcd.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        grat.setBounds (r.getX() + r.getWidth() / 2, y, r.getWidth() / 2, 26);
        y += 30;
        mascot.setBounds (r.getX(), y, r.getWidth() / 2, 26);
        y += 30;

        if (getHeight() != y + 20) setSize (getWidth(), y + 20);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->current();
        const auto clip = g.getClipBounds().toFloat();          // (one card that lights up: only what is behind it)
        for (auto& s : sections)
        {
            if (! clip.intersects (s.area.toFloat())) continue;
            draw::label (g, s.title, s.area.toFloat(), t[Role::labelDim], 10.0f, juce::Justification::centredLeft);
            g.setColour (t[Role::chassisEdge].withAlpha (0.6f));
            g.fillRect (s.area.toFloat().withTop ((float) s.area.getBottom() - 4.0f).withHeight (1.0f)
                           .withTrimmedLeft (textWidth (labelFont (10.0f), s.title.toUpperCase()) + 10.0f));
        }
        for (auto it = groupLabels.begin(); it != groupLabels.end(); ++it)
            draw::label (g, it.getKey(), juce::Rectangle<float> (14.0f, (float) it.getValue(), 200.0f, 14.0f),
                         t[Role::labelDim], 9.0f, juce::Justification::centredLeft, false);
        for (auto it = styleLabels.begin(); it != styleLabels.end(); ++it)
        {
            g.setColour (t[Role::label]);
            g.setFont (mono (12.0f));
            g.drawText (it.getKey(), juce::Rectangle<int> (14, it.getValue(), 90, 26), juce::Justification::centredLeft);
        }
    }

private:
    void themePictureReady (const juce::String& slot) override
    {
        for (auto* c : cards) if (c->slot == slot) c->refresh();
    }

    void pushStyle()
    {
        auto t = manager->current();
        t.glow = (float) glow.getValue();
        t.beamWidth = (float) width.getValue();
        t.persistence = (float) persistence.getValue();
        t.cornerRadius = (float) corner.getValue();
        t.scanlines = scan.getToggleState();
        t.grit = (float) grit.getValue();
        t.chamfer = (float) chamfer.getValue();
        t.hud = hud.getToggleState();
        t.face = juce::jmax (0, surface.getSelectedItemIndex());
        t.backdrop = juce::jmax (0, background.getSelectedItemIndex());
        t.scene = juce::jmax (0, sceneBox.getSelectedItemIndex());
        t.art = juce::jmax (0, artBox.getSelectedItemIndex());
        t.segment = lcd.getToggleState();
        t.graticule = grat.getToggleState();
        t.mascot = mascot.getToggleState() ? 1 : 0;
        if (! (t == manager->current())) manager->setCurrent (manager->asUserTheme (t));
    }

    struct Section { juce::String title; juce::Rectangle<int> area; };

    ThemeEditor& owner;
    juce::SharedResourcePointer<ThemeManager> manager;
    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    juce::OwnedArray<PresetCard> cards;
    int numFactory = 0;
    bool snapNext = true;
    juce::OwnedArray<ColourRow> rows;
    juce::Slider glow, width, persistence, corner, grit, chamfer;
    juce::ToggleButton scan, lightBody, hud, lcd, grat, mascot;
    juce::ComboBox surface, background, sceneBox, artBox;
    juce::TextButton oneColour { "ONE COLOUR" };
    std::vector<Section> sections;
    juce::HashMap<juce::String, int> groupLabels, styleLabels;
};

//==============================================================================
ThemeThumbnailKeeper::ThemeThumbnailKeeper() : cache (std::make_unique<juce::SharedResourcePointer<detail::ThemeThumbCache>>()) {}
ThemeThumbnailKeeper::~ThemeThumbnailKeeper() = default;

void ThemeThumbnailKeeper::prepare (int editorWidth, float scale)
{
    // a tile's width in a selector this wide: see resized() here and in Content
    const int width = editorWidth - 6 - scrollBarWidth - 2 * contentMargin;
    if (width < 60) return;
    const auto size = ThemeEditor::PresetCard::pictureSize (ThemeEditor::PresetCard::tileWidth (width), juce::jlimit (1.0f, 2.0f, scale));
    juce::SharedResourcePointer<ThemeManager> manager;
    auto ask = [&] (const Theme& t, bool isUser)
    {
        (*cache)->get (detail::ThemeThumbCache::slotOf (t, isUser), t, size.x, size.y, false);
    };
    for (auto& t : Theme::factoryPresets())    ask (t, false);
    for (auto& t : manager->getUserThemes())   ask (t, true);
}

static constexpr int messageHeight = 38;      // room for two lines
static const char* const saveTip = "Save as a user theme (available in every plugin of the suite)";

ThemeEditor::ThemeEditor()
{
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (scrollBarWidth);
    addAndMakeVisible (viewport);

    nameField.setFont (mono (12.0f));
    nameField.setTooltip ("Name used when saving this theme");
    nameField.setText (theme().name, false);
    nameField.setIndents (6, 5);
    addAndMakeVisible (nameField);

    saveButton.setTooltip (saveTip);
    saveButton.onClick = [this] { doSave(); };
    importButton.setTooltip ("Load a theme file (.json)");
    importButton.onClick = [this] { doImport(); };
    exportButton.setTooltip ("Save the current theme to a file to share it");
    exportButton.onClick = [this] { doExport(); };
    deleteButton.setTooltip ("Delete this user theme");
    deleteButton.onClick = [this]
    {
        const auto name = theme().name;
        if (confirmed ("delete " + name, "Click again to delete \"" + name + "\".")) doDelete (name);
    };

    for (auto* b : { &saveButton, &importButton, &exportButton, &deleteButton })
        addAndMakeVisible (b);

    themeChanged();
}

ThemeEditor::~ThemeEditor() = default;

void ThemeEditor::rebuild()
{
    content->rebuildPresets();
    content->syncFromTheme();
    resized();
}

void ThemeEditor::themeChanged()
{
    body.invalidate();
    const auto count = (int) themeManager().getAllThemes().size();
    if (count != lastThemeCount)
    {
        lastThemeCount = count;
        content->rebuildPresets();
    }
    content->syncFromTheme();

    if (! nameField.hasKeyboardFocus (true))
        nameField.setText (theme().name, false);

    bool isUser = false;
    for (auto& t : themeManager().getUserThemes())
        if (t.name == theme().name) isUser = true;
    deleteButton.setEnabled (isUser);

    nameField.applyColourToAllText (theme()[Role::label]);
    repaint();
}

void ThemeEditor::paint (juce::Graphics& g)
{

    const auto& t = theme();
    auto r = getLocalBounds().toFloat();

    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (r.removeFromLeft (6.0f));
    body.draw (g, r, t, *this);         // (behind every card that lights up or moves)
    g.setColour (t[Role::chassisEdge]);
    g.fillRect (r.getX(), r.getY(), 1.0f, r.getHeight());

    auto header = r.removeFromTop (44.0f).reduced (14.0f, 0.0f);
    draw::label (g, "Theme", header, t[Role::label], 13.0f);
    g.setColour (t[Role::chassisEdge]);
    g.fillRect (r.getX(), r.getY(), r.getWidth(), 1.0f);
    const float footerTop = (float) viewport.getBottom();
    g.fillRect (r.getX(), footerTop, r.getWidth(), 1.0f);

    if (message.isNotEmpty())
    {
        auto line = juce::Rectangle<float> (r.getX(), footerTop, r.getWidth(), (float) messageHeight).reduced (14.0f, 4.0f).withTrimmedTop (4.0f);
        g.setColour (t[messageIsWarning ? Role::warn : Role::good]);
        g.fillRect (line.removeFromLeft (3.0f));
        g.setColour (t[Role::label]);
        g.setFont (mono (11.0f));
        g.drawFittedText (message, line.withTrimmedLeft (9.0f).toNearestInt(), juce::Justification::centredLeft, 2, 0.85f);
    }
}

void ThemeEditor::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (6);
    auto header = r.removeFromTop (44);
    closeButton.setBounds (header.removeFromRight (44).reduced (10));

    auto footer = r.removeFromBottom (86).reduced (14, 10);
    if (message.isNotEmpty()) r.removeFromBottom (messageHeight);
    auto row1 = footer.removeFromTop (28);
    saveButton.setBounds (row1.removeFromRight (70));
    row1.removeFromRight (6);
    nameField.setBounds (row1);
    footer.removeFromTop (8);
    const int bw = (footer.getWidth() - 12) / 3;
    importButton.setBounds (footer.removeFromLeft (bw));
    footer.removeFromLeft (6);
    exportButton.setBounds (footer.removeFromLeft (bw));
    footer.removeFromLeft (6);
    deleteButton.setBounds (footer);

    viewport.setBounds (r.withTrimmedTop (6));
    content->setSize (viewport.getMaximumVisibleWidth(), 10);
    content->resized();

    if (! opened && viewport.getHeight() > 0) { opened = true; showActive(); }
}

void ThemeEditor::showActive()
{
    const auto tile = content->activeTile();
    if (! tile.isEmpty() && ! viewport.getViewArea().contains (viewport.getViewArea().withY (tile.getY()).withHeight (tile.getHeight())))
        viewport.setViewPosition (0, juce::jmax (0, tile.getCentreY() - viewport.getViewHeight() / 2));
}

//==============================================================================
void ThemeEditor::say (const juce::String& text, bool warning)
{
    message = text;
    messageIsWarning = warning;
    asked.clear();
    saveButton.setTooltip (text.isEmpty() ? saveTip : "");      // (it would come up over the line)
    resized();
    repaint();
    if (text.isEmpty()) return;
    juce::Timer::callAfterDelay (7000, [sp = juce::Component::SafePointer<ThemeEditor> (this), id = ++messageId]
    {
        if (sp != nullptr && sp->messageId == id) sp->say ({});
    });
}

bool ThemeEditor::confirmed (const juce::String& action, const juce::String& question)
{
    if (asked == action) return true;
    say (question, true);
    asked = action;
    return false;
}

void ThemeEditor::doSave()
{
    auto t = theme();
    const auto before = t.name;
    if (const auto typed = nameField.getText().trim(); typed.isNotEmpty()) t.name = typed.substring (0, 48);
    else                                                                   t.name = themeManager().freeName ("My theme");

    // the name of another theme of theirs than the one they are changing
    if (! t.name.equalsIgnoreCase (before) && themeManager().hasUserTheme (t.name)
        && ! confirmed ("save " + t.name, "You already have a \"" + t.name + "\". SAVE again to replace it, or change the name."))
        return;

    const auto saved = themeManager().saveUserTheme (t);
    rebuild();
    showActive();
    say (saved.wasOk() ? "Saved: \"" + t.name + "\"." : saved.getErrorMessage(), saved.failed());
}

void ThemeEditor::doDelete (const juce::String& name)
{
    const auto deleted = themeManager().deleteUserTheme (name);
    if (deleted.wasOk() && theme().name == name) themeManager().setCurrent (Theme::defaultTheme());
    rebuild();
    showActive();
    say (deleted.wasOk() ? "Deleted: \"" + name + "\"." : deleted.getErrorMessage(), deleted.failed());
}

void ThemeEditor::openColourPicker (juce::Colour initial, juce::Rectangle<int> screenArea, std::function<void (juce::Colour)> onChange)
{
    auto* top = getTopLevelComponent();
    auto popup = std::make_unique<ColourPopup> (initial, std::move (onChange));
    juce::CallOutBox::launchAsynchronously (std::move (popup), top->getLocalArea (nullptr, screenArea), top);
}

void ThemeEditor::doImport()
{
    chooser = std::make_unique<juce::FileChooser> ("Import theme", themeManager().getThemesFolder(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [sp = juce::Component::SafePointer<ThemeEditor> (this)] (const juce::FileChooser& fc)
    {
        if (sp == nullptr || fc.getResult() == juce::File()) return;
        const auto in = sp->themeManager().importTheme (fc.getResult());
        if (in.result.failed()) { sp->say (in.result.getErrorMessage(), true); return; }
        sp->rebuild();
        sp->showActive();
        const auto name = "\"" + in.theme.name + "\"";
        sp->say (in.renamed ? "You already had a theme with that name: this one was added as " + name + "."
                 : in.added ? "Added to your themes: " + name + "."
                            : "You already have " + name + ": it is on now.");
    });
}

void ThemeEditor::doExport()
{
    auto t = theme();
    if (const auto typed = nameField.getText().trim(); typed.isNotEmpty()) t.name = typed.substring (0, 48);      // the name they see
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
        sp->say (written.wasOk() ? "Written: " + file.getFileName() + " (in " + file.getParentDirectory().getFileName() + ")." : written.getErrorMessage(), written.failed());
    });
}

} // namespace suite
