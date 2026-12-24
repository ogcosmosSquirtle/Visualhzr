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

        juce::Image draw (const Job& j) const
        {
            // drawn on a big canvas, then reduced: a miniature of the real Art (labels stay small)
            const float up = juce::jmax (1.0f, 360.0f / (float) j.w);
            const int bw = juce::roundToInt ((float) j.w * up), bh = juce::roundToInt ((float) j.h * up);
            juce::Image img (juce::Image::RGB, juce::jmax (1, bw), juce::jmax (1, bh), true, juce::SoftwareImageType());
            scene::State st;
            st.softwareImages = true;
            scene::Input in;
            in.silent = false;
            in.level = 0.65f; in.low = 0.75f; in.mid = 0.5f; in.high = 0.45f;
            for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.78f - 0.45f * (float) b / 24.0f + 0.15f * std::sin ((float) b * 1.3f);
            for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = 0.7f * std::sin ((float) k * 0.4f);
            for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = 0.7f * std::sin ((float) k * 0.15f); in.right[k] = 0.6f * std::sin ((float) k * 0.1f + 0.6f); }
            in.vuL = -6.0f; in.vuR = -7.0f;
            const auto area = img.getBounds().toFloat();
            for (int f = 0; f < 24 && ! threadShouldExit(); ++f)          // let the scene settle (smoothing, things in motion)
            {
                in.seconds = 12.0 + f / 30.0;
                in.beat = (f % 12 == 0) ? 1.0f : in.beat * 0.8f;
                juce::Graphics g (img);
                scene::paint (g, area, j.theme, in, st, j.theme.artKind(), false, true);
            }
            return img.rescaled (j.w, j.h, juce::Graphics::highResamplingQuality);
        }

        std::map<juce::String, Entry> entries;      // the interface's thread only
        juce::uint32 clock = 0;

        juce::CriticalSection lock;                 // guards the rest
        std::deque<Job> jobs;
        std::vector<Job> done;
        Job current;
        bool busy = false;
    };
}

/** One theme as a unit in a studio rack: a 1U front panel in the theme's own material, bolted to the
    rails by its ears, a power LED, two little knobs and a display showing the theme's Art (in standby
    until the mouse comes by). The loaded theme opens to 2U with its display lit. */
class ThemeEditor::PresetCard : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr float unitH = 30.0f, openH = 68.0f, ear = 13.0f;

    PresetCard (Theme t, bool user) : preview (std::move (t)), isUser (user)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (isUser ? "Click to load this theme. Right-click to delete." : "Click to load this theme");
        knobSeed = (float) (preview.name.hashCode() & 0xffff) / 65535.0f;
        slot = detail::ThemeThumbCache::slotOf (preview, isUser);
    }

    /** The size of the picture of a theme's Art on a card this wide, in the screen's own pixels. */
    static juce::Point<int> pictureSize (bool tall, int cardWidth, float scale)
    {
        const auto d = layout (tall ? 1.0f : 0.0f, (float) cardWidth).display;
        return { juce::roundToInt (d.getWidth() * scale), juce::roundToInt (d.getHeight() * scale) };
    }

    juce::String slot;      // where its picture is kept

    std::function<void (const Theme&)> onPick;
    std::function<void (const Theme&)> onDelete;
    std::function<void()> onAnimate;
    bool active = false, hover = false;
    float open = 0.0f;      // 0 = 1U, 1 = 2U (the loaded theme)
    float lit = 0.0f;       // display: 0 = standby, 1 = on

    void paint (juce::Graphics& g) override
    {
        const auto& p = preview;
        const auto r = getLocalBounds().toFloat();
        const auto metal = p[Role::chassis].interpolatedWith (juce::Colour (0xff8d9098), 0.3f);
        const float scale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
        if (! juce::exactlyEqual (scale, facesScale) || getWidth() != facesWidth)
        {
            facesScale = scale; facesWidth = getWidth();
            for (auto& f : faces) f = {};
            for (auto& d : displays) d = {};
        }

        // the ears, bolted to the rails: one screw per unit of height
        for (auto e : { r.withWidth (ear), r.withLeft (r.getRight() - ear) })
        {
            g.setColour (metal.darker (0.15f));
            g.fillRect (e);
            g.setColour (metal.brighter (0.25f).withAlpha (0.6f));
            g.fillRect (e.withHeight (1.0f));
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRect (e.withTop (e.getBottom() - 1.0f));
            const int screws = open > 0.5f ? 2 : 1;
            for (int k = 0; k < screws; ++k)
                screw (g, { e.getCentreX(), r.getY() + r.getHeight() * ((float) k + 0.5f) / (float) screws }, 3.3f, metal);
        }

        // the front panel, in the theme's own material and corners: a picture, made once.  While the unit opens or
        // closes: the top of the tall one, then its bottom edge
        const auto body = r.withTrimmedLeft (ear - 1.0f).withTrimmedRight (ear - 1.0f);
        g.setOpacity (1.0f);
        if (juce::exactlyEqual (open, active ? 1.0f : 0.0f))
            g.drawImage (face (active, active), body);
        else
        {
            const auto& tall = face (true, active);
            const float edge = 20.0f;
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (body.withTrimmedBottom (edge).toNearestInt());
                g.drawImage (tall, body.withHeight (openH));
            }
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (body.withTop (body.getBottom() - edge).toNearestInt());
            g.drawImage (tall, body.withTop (body.getBottom() - openH));
        }

        const auto L = layout (open);
        // power LED and the name engraved on the panel
        draw::led (g, L.led, 3.2f, p[Role::accent], lit > 0.5f, p);
        const float nameSize = 10.0f + 1.5f * open;
        draw::label (g, p.name, L.name, p[Role::label].withMultipliedAlpha (0.75f + 0.25f * lit), nameSize,
                     juce::Justification::centredLeft, active);
        if (open > 0.05f)
        {
            const auto names = scene::names();
            const auto art = names[juce::jlimit (0, names.size() - 1, p.artKind())];
            const auto full = art.toUpperCase(), brief = full.upToFirstOccurrenceOf (" (", false, false);
            draw::label (g, draw::fitting (labelFont (8.5f, false), { "ART  " + full, full, "ART  " + brief, brief }, L.info.getWidth()),
                         L.info, draw::readable (p[Role::labelDim], p[Role::chassis], 6.5f).withMultipliedAlpha (open), 8.5f, juce::Justification::centredLeft, false);
        }
        if (isUser)
            draw::label (g, "USER", L.name.withTrimmedLeft (L.name.getWidth() - 30.0f), draw::readable (p[Role::labelDim], p[Role::chassis], 6.5f), 7.5f,
                         juce::Justification::centredRight, false);

        // two small knobs (each theme leaves them where it likes them; they turn as the unit powers up)
        for (int k = 0; k < 2; ++k)
            knob (g, L.knobs[(size_t) k], 5.2f + 1.3f * open, -2.2f + 4.4f * std::fmod (knobSeed * (3.0f + (float) k * 5.0f), 1.0f) + 0.7f * lit, p);

        // the display: the theme's own Art
        const bool tallDisplay = open > 0.5f;                  // two fixed sizes: the pictures are always at hand
        g.setOpacity (1.0f);
        g.drawImage (display (tallDisplay), L.display);
        const auto inner = draw::screenInner (L.display, p);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (inner.toNearestInt());
            auto img = picture (tallDisplay, true);
            if (img.isNull()) img = picture (! tallDisplay, false);
            g.setOpacity (0.6f + 0.4f * lit);
            if (img.isValid()) g.drawImage (img, inner, juce::RectanglePlacement::fillDestination);
            g.setOpacity (1.0f);
            if (lit > 0.03f && lit < 0.97f)
            {
                // the CRT warming up: a bright line opening from the middle
                g.setColour (juce::Colours::white.withAlpha (0.5f * std::sin (lit * juce::MathConstants<float>::pi)));
                g.fillRect (inner.withSizeKeepingCentre (inner.getWidth() * lit, juce::jmax (1.0f, inner.getHeight() * 0.08f)));
            }
        }
        draw::screenOverlay (g, inner, p);

        if (hover && ! active)
        {
            g.setColour (p[Role::label].withAlpha (0.06f));
            g.fillPath (draw::shape (body, p));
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
    struct Layout { juce::Point<float> led; juce::Rectangle<float> name, info, display; std::array<juce::Point<float>, 2> knobs; };

    /** Where everything sits on the front panel, from 1U (0) to 2U (1). */
    Layout layout (float o) const        { return layout (o, (float) getWidth()); }

    static Layout layout (float o, float cardWidth)
    {
        const float W = cardWidth - 2.0f * ear, H = unitH + (openH - unitH) * o;
        const float x0 = ear + 8.0f;
        Layout L;
        const float row = juce::jmin (unitH, H) * 0.5f;              // middle of the first unit
        L.led = { x0 + 3.0f, row + o * 1.0f };
        const float dispW = W * (0.42f + 0.16f * o), dispH = H - 10.0f - 4.0f * o;
        L.display = { ear + W - 6.0f - dispW, (H - dispH) * 0.5f, dispW, dispH };
        const float kx = L.display.getX() - 13.0f;
        // the name stops short of the knobs (1U) or of the display (2U)
        const float nameRight = o < 0.5f ? kx - 24.0f : L.display.getX() - 6.0f;
        L.name = { x0 + 11.0f, row - 8.0f, juce::jmax (20.0f, nameRight - (x0 + 11.0f)), 16.0f };
        L.info = L.name.translated (0.0f, 15.0f).withHeight (12.0f);
        L.knobs[0] = o < 0.5f ? juce::Point<float> (kx - 15.0f, row) : juce::Point<float> (x0 + 12.0f + o * 6.0f, H - 13.0f);
        L.knobs[1] = o < 0.5f ? juce::Point<float> (kx, row) : juce::Point<float> (x0 + 34.0f + o * 6.0f, H - 13.0f);
        if (o > 0.0f && o < 1.0f)
        {
            // glide between the two places
            const auto a = layout (0.0f, cardWidth), b = layout (1.0f, cardWidth);
            for (int k = 0; k < 2; ++k)
                L.knobs[(size_t) k] = a.knobs[(size_t) k] + (b.knobs[(size_t) k] - a.knobs[(size_t) k]) * o;
        }
        return L;
    }

    static void screw (juce::Graphics& g, juce::Point<float> c, float rad, juce::Colour metal)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (juce::Rectangle<float> (rad * 2.0f + 1.5f, rad * 2.0f + 1.5f).withCentre (c.translated (0.4f, 0.6f)));
        g.setColour (metal.brighter (0.35f));
        g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c));
        g.setColour (metal.darker (0.5f));
        g.drawLine ({ c.translated (-rad * 0.6f, -rad * 0.35f), c.translated (rad * 0.6f, rad * 0.35f) }, 1.1f);
    }

    static void knob (juce::Graphics& g, juce::Point<float> c, float rad, float angle, const Theme& p)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (juce::Rectangle<float> (rad * 2.0f + 2.0f, rad * 2.0f + 2.0f).withCentre (c.translated (0.0f, 1.0f)));
        g.setColour (p[Role::chassisEdge].interpolatedWith (p[Role::chassis], 0.3f));
        g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c));
        g.setColour (p[Role::label].withAlpha (0.25f));
        g.drawEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c), 0.8f);
        g.setColour (p[Role::label].withAlpha (0.9f));
        g.drawLine ({ c, c + juce::Point<float> (std::sin (angle), -std::cos (angle)) * rad * 0.8f }, 1.3f);
    }

    /** The front panel at 1U or 2U, with its outline lit or not. */
    const juce::Image& face (bool tall, bool lighted)
    {
        auto& f = faces[(tall ? 2u : 0u) + (lighted ? 1u : 0u)];
        if (! f.isValid())
        {
            const juce::Rectangle<float> body (0.0f, 0.0f, (float) getWidth() - 2.0f * (ear - 1.0f), tall ? openH : unitH);
            f = made (body, [&] (juce::Graphics& ig) { draw::card (ig, body, preview, lighted, preview[Role::accent]); });
        }
        return f;
    }

    /** The display's glass and bezel, dark. */
    const juce::Image& display (bool tall)
    {
        auto& d = displays[tall ? 1u : 0u];
        if (! d.isValid())
        {
            const auto area = layout (tall ? 1.0f : 0.0f).display.withZeroOrigin();
            d = made (area, [&] (juce::Graphics& ig) { draw::screen (ig, area, preview); });
        }
        return d;
    }

    juce::Image made (juce::Rectangle<float> area, const std::function<void (juce::Graphics&)>& paintIt) const
    {
        auto img = draw::cacheImage (*this, juce::Image::ARGB, juce::roundToInt (area.getWidth() * facesScale), juce::roundToInt (area.getHeight() * facesScale), true);
        juce::Graphics ig (img);
        ig.addTransform (juce::AffineTransform::scale ((float) img.getWidth() / area.getWidth(), (float) img.getHeight() / area.getHeight()));
        paintIt (ig);
        return img;
    }

    juce::Image picture (bool tall, bool now)
    {
        const auto size = pictureSize (tall, getWidth(), facesScale);
        return thumbs->get (slot, preview, size.x, size.y, now);
    }

    juce::SharedResourcePointer<detail::ThemeThumbCache> thumbs;
    std::array<juce::Image, 4> faces;
    std::array<juce::Image, 2> displays;
    float facesScale = 0.0f;
    int facesWidth = 0;
    Theme preview;
    bool isUser = false;
    float knobSeed = 0.0f;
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
        snapNext = true;            // a fresh rack: the loaded unit is open at once, no animation
        resized();
    }

    /** The unit of the theme that is on, at its full height (empty: a theme that is not in the list). */
    juce::Rectangle<int> activeUnit() const
    {
        for (auto* c : cards)
            if (c->active) return c->getBounds().withHeight (juce::roundToInt (PresetCard::openH));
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

        for (int i = 0; i < cards.size(); ++i)
        {
            cards[i]->active = false;
        }
        // highlight the card whose content matches the current theme
        auto all = manager->getAllThemes();
        for (int i = 0; i < cards.size() && i < (int) all.size(); ++i)
            cards[i]->active = (all[(size_t) i].colours == t.colours && all[(size_t) i].name == t.name);

        if (snapNext)
        {
            snapNext = false;
            for (auto* c : cards)
            {
                c->open = c->active ? 1.0f : 0.0f;
                c->lit = c->active || c->hover ? 1.0f : 0.0f;
            }
            resized();
        }
        else
            startTimerHz (60);

        for (auto* c : cards) c->repaint();
        for (auto* r : rows)  r->repaint();
        repaint();
    }

    void timerCallback() override
    {
        // the loaded unit opens to 2U, the one left closes; displays power up under the mouse
        bool moving = false, relayout = false;
        auto approach = [] (float& v, float to, float rate)
        {
            if (std::abs (v - to) < 0.004f) { const bool changed = std::abs (v - to) > 0.0f; v = to; return changed; }
            v += (to - v) * rate;
            return true;
        };
        for (auto* c : cards)
        {
            bool changed = false;
            if (approach (c->open, c->active ? 1.0f : 0.0f, 0.2f)) { changed = true; relayout = true; }
            if (approach (c->lit, c->active || c->hover ? 1.0f : 0.0f, 0.18f)) changed = true;
            if (changed) { c->repaint(); moving = true; }
        }
        if (relayout) resized();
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

        section ("Presets");
        // the rack: one unit per theme, stacked on two rails
        rack = { r.getX(), y, r.getWidth(), 0 };
        y += 3;
        // (the edges are rounded, not the heights: while one unit opens as another closes, only those between them move)
        float top = (float) y;
        for (auto* c : cards)
        {
            const float bottom = top + PresetCard::unitH + (PresetCard::openH - PresetCard::unitH) * c->open;
            c->setBounds (r.getX(), juce::roundToInt (top), r.getWidth(), juce::roundToInt (bottom) - juce::roundToInt (top));
            top = bottom + 2.0f;
        }
        y = juce::roundToInt (top) + 1;
        rack.setBottom (y);
        y += 12;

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
        if (! rack.isEmpty() && clip.intersects (rack.toFloat()))
        {
            // the rack: dark depth between two rails punched with square holes (three per unit)
            const auto rr = rack.toFloat();
            g.setColour (juce::Colour (0xff09090b));
            g.fillRect (rr);
            const auto rail = t[Role::chassis].interpolatedWith (juce::Colour (0xff4a4d55), 0.55f);
            const float ear = PresetCard::ear;
            for (auto e : { rr.withWidth (ear), rr.withLeft (rr.getRight() - ear) })
            {
                g.setColour (rail);
                g.fillRect (e);
                g.setColour (rail.brighter (0.3f).withAlpha (0.5f));
                g.fillRect (e.withWidth (1.0f));
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                for (float yy = rr.getY() + 5.0f; yy < rr.getBottom() - 3.0f; yy += 10.0f)
                    if (yy > clip.getY() - 4.0f && yy < clip.getBottom() + 4.0f) g.fillRect (juce::Rectangle<float> (3.6f, 3.6f).withCentre ({ e.getCentreX(), yy }));
            }
        }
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
        for (auto* c : cards) if (c->slot == slot) c->repaint();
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
    juce::Rectangle<int> rack;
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
    // the card's width in a selector this wide: see resized() here and in Content
    const int cardWidth = editorWidth - 6 - scrollBarWidth - 2 * contentMargin;
    if (cardWidth < 60) return;
    juce::SharedResourcePointer<ThemeManager> manager;
    auto ask = [&] (const Theme& t, bool isUser)
    {
        for (const bool tall : { false, true })
        {
            const auto size = ThemeEditor::PresetCard::pictureSize (tall, cardWidth, juce::jlimit (1.0f, 2.0f, scale));
            (*cache)->get (detail::ThemeThumbCache::slotOf (t, isUser), t, size.x, size.y, false);
        }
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
    const auto unit = content->activeUnit();
    if (! unit.isEmpty() && ! viewport.getViewArea().contains (viewport.getViewArea().withY (unit.getY()).withHeight (unit.getHeight())))
        viewport.setViewPosition (0, juce::jmax (0, unit.getCentreY() - viewport.getViewHeight() / 2));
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
