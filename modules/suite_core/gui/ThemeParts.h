#pragma once

// The pieces of the theme editor (included by ThemeEditor.cpp only)

namespace suite::detail
{

//==============================================================================
/** A drawing kept as a picture in the screen's own pixels (on a Mac's fine screen too), made again after invalidate(). */
struct KeptDrawing
{
    void invalidate()                       { image = {}; }
    void draw (juce::Graphics& g, juce::Rectangle<float> r, const juce::Component& owner, const std::function<void (juce::Graphics&)>& paint)
    {
        const float s = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (image.isNull() || r != area || ! juce::exactlyEqual (s, scale))
        {
            area = r;
            scale = s;
            image = draw::painted (owner, juce::Image::ARGB, juce::roundToInt (r.getWidth() * s), juce::roundToInt (r.getHeight() * s), [&] (juce::Graphics& ig)
            {
                ig.addTransform (juce::AffineTransform::translation (-r.getX(), -r.getY()).scaled (s));
                paint (ig);
            });
        }
        draw::blit (g, image, r, owner);
    }
private:
    juce::Image image;
    juce::Rectangle<float> area;
    float scale = 0.0f;
};

//==============================================================================
/** The instrument in small, in the theme that is on, made so that every colour of a theme is somewhere in it.  The part
    under the mouse stands out from the rest; a click chooses it. */
class InstrumentPicture : public juce::Component
{
public:
    static constexpr int height = 152, least = 104;      // (`least`: in a short window)

    std::function<void (Role)> onPick;
    std::function<void()> onOver;

    InstrumentPicture()                     { setMouseCursor (juce::MouseCursor::PointingHandCursor); setRepaintsOnMouseActivity (false); }

    int getOver() const                     { return over; }
    void setChosen (int role)               { if (std::exchange (chosen, role) != role) repaint(); }
    /** With the light its line leaves behind (only where that is being set: it is one more thing to look at). */
    void setTrail (bool on)                 { if (std::exchange (trail, on) != on) refresh(); }
    void refresh()                          { cache.invalidate(); repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->shown();
        cache.draw (g, getLocalBounds().toFloat(), *this, [&] (juce::Graphics& ig) { draw (ig, t, over); });
        if (chosen < 0 || over >= 0) return;
        // what was chosen: a ring round it (round all of a word, not over it)
        const auto l = places();
        const auto part = (Role) chosen;
        const auto ring = part == Role::label      ? l.title.expanded (5.0f, 1.0f)
                        : part == Role::labelDim   ? l.small.expanded (5.0f, 1.0f)
                        : part == Role::screenText ? l.number.withTrimmedLeft (4.0f).expanded (3.0f, 2.0f)
                        : part == Role::accent     ? l.button.expanded (4.0f)
                                                   : juce::Rectangle<float> (19.0f, 19.0f).withCentre (l.pin (part));
        const auto round = juce::jmin (9.5f, ring.getHeight() * 0.5f);
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.drawRoundedRectangle (ring, round, 3.6f);
        g.setColour (juce::Colours::white);
        g.drawRoundedRectangle (ring, round, 1.6f);
    }

    /** The part at a point of the picture. */
    Role partAt (juce::Point<float> p) const
    {
        const auto l = places();
        const Role lights[] = { Role::good, Role::warn, Role::bad };
        int near = 0;
        for (int i = 1; i < 3; ++i) if (l.light (i).getDistanceFrom (p) < l.light (near).getDistanceFrom (p)) near = i;
        if (l.light (near).getDistanceFrom (p) < 14.0f) return lights[near];
        if (l.button.expanded (4.0f).contains (p))      return Role::accent;
        if (l.meter.expanded (4.0f, 0.0f).contains (p))
        {
            const auto up = (l.meter.getBottom() - p.y) / l.meter.getHeight();
            return up < lowEnd ? Role::meterLow : up < midEnd ? Role::meterMid : Role::meterHigh;
        }
        if (l.title.expanded (4.0f).contains (p))       return Role::label;
        if (l.small.expanded (4.0f).contains (p))       return Role::labelDim;
        if (l.display.contains (p))
        {
            if (l.number.expanded (3.0f).contains (p))  return Role::screenText;
            const auto x = (p.x - l.plot.getX()) / l.plot.getWidth();
            const auto main = std::abs (l.at (x, trace (x)).y - p.y), second = std::abs (l.at (x, trace2 (x)).y - p.y);
            if (juce::jmin (main, second) < 7.0f)       return main <= second ? Role::beam : Role::beamAlt;
            for (int i = 1; i < across; ++i) if (std::abs (l.at ((float) i / across, 0.0f).x - p.x) < 3.0f) return Role::grid;
            for (int i = 1; i < down; ++i)   if (std::abs (l.at (0.0f, (float) i / down).y - p.y) < 3.0f)   return Role::grid;
            return Role::screen;
        }
        return l.body.reduced (6.0f).contains (p) ? Role::chassis : Role::chassisEdge;
    }

    /** Where a part is touched for sure. */
    juce::Point<float> pinOf (Role r) const             { return places().pin (r); }

private:
    static constexpr int across = 6, down = 4;
    static constexpr float lowEnd = 0.45f, midEnd = 0.78f;

    static float hill (float x, float at, float w)      { const auto d = (x - at) / w; return std::exp (-d * d); }
    static float trace (float x)                        { return 0.14f + 0.55f * hill (x, 0.14f, 0.07f) + 0.42f * hill (x, 0.40f, 0.06f) + 0.26f * hill (x, 0.66f, 0.08f) + 0.10f * hill (x, 0.90f, 0.09f); }
    static float trace2 (float x)                       { return trace (x) * 0.86f + 0.19f; }

    struct Places
    {
        juce::Rectangle<float> body, title, small, button, display, plot, number, meter;
        juce::Point<float> at (float x, float up) const { return { plot.getX() + plot.getWidth() * x, plot.getBottom() - plot.getHeight() * up }; }
        juce::Point<float> light (int i) const          { return { meter.getRight() + (body.getRight() - meter.getRight()) * 0.5f, meter.getY() + meter.getHeight() * (0.16f + 0.34f * (float) i) }; }
        juce::Point<float> pin (Role r) const
        {
            switch (r)
            {
                case Role::chassis:     return { button.getX() - 14.0f, button.getCentreY() };
                case Role::chassisEdge: return { body.getX() + 3.0f, body.getCentreY() + 10.0f };
                case Role::screen:      return at (0.955f, 0.60f);
                case Role::grid:        return at (0.5f, 0.75f);
                case Role::label:       return title.getCentre();
                case Role::labelDim:    return small.getCentre();
                case Role::screenText:  return number.getCentre();
                case Role::beam:        return at (0.40f, trace (0.40f));
                case Role::beamAlt:     return at (0.80f, trace2 (0.80f));
                case Role::accent:      return button.getCentre();
                case Role::good:        return light (0);
                case Role::warn:        return light (1);
                case Role::bad:         return light (2);
                case Role::meterLow:    return { meter.getCentreX(), meter.getBottom() - meter.getHeight() * lowEnd * 0.5f };
                case Role::meterMid:    return { meter.getCentreX(), meter.getBottom() - meter.getHeight() * (lowEnd + midEnd) * 0.5f };
                case Role::meterHigh:   return { meter.getCentreX(), meter.getBottom() - meter.getHeight() * (midEnd + 1.0f) * 0.5f };
                case Role::numRoles:    break;
            }
            return body.getCentre();
        }
    };

    Places places() const
    {
        Places l;
        l.body = getLocalBounds().toFloat().reduced (1.0f);
        auto r = l.body.reduced (13.0f, 0.0f).withTrimmedTop (9.0f).withTrimmedBottom (12.0f);
        auto top = r.removeFromTop (17.0f);
        l.button = top.removeFromRight (34.0f);
        l.title = top.removeFromLeft (textWidth (mono (13.0f, true), titleText) + 2.0f);
        l.small = top.withTrimmedLeft (9.0f).withWidth (textWidth (mono (11.0f), smallText) + 2.0f);
        r.removeFromTop (8.0f);
        l.display = r.removeFromLeft (r.getWidth() - 64.0f);
        r.removeFromLeft (10.0f);
        l.meter = r.removeFromLeft (18.0f);
        l.plot = l.display.reduced (7.0f, 6.0f);
        l.number = { l.display.getRight() - 68.0f, l.display.getY() + 9.0f, 58.0f, 18.0f };
        return l;
    }

    static constexpr const char* titleText = "Levels";
    static constexpr const char* smallText = "last 3 s";

    void draw (juce::Graphics& g, const Theme& t, int only) const
    {
        const auto l = places();
        auto lit = [only] (Role r) { return only < 0 || only == (int) r ? 1.0f : 0.16f; };
        auto colour = [&] (Role r) { return t[r].withMultipliedAlpha (lit (r)); };

        // the body
        const auto outline = draw::shape (l.body, t);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (outline);
            draw::chassis (g, l.body, t);
        }
        g.setColour (t[Role::chassisEdge]);
        g.strokePath (outline, juce::PathStrokeType (only == (int) Role::chassisEdge ? 4.0f : t.face == Theme::comicFace ? 2.5f : 1.2f));
        if (t.hud) draw::brackets (g, l.body.reduced (5.0f), t[Role::labelDim].withAlpha (0.45f), 7.0f, 1.0f);

        g.setColour (colour (Role::label));
        g.setFont (mono (13.0f, true));
        g.drawText (titleText, l.title, juce::Justification::centredLeft, false);
        g.setColour (colour (Role::labelDim));
        g.setFont (mono (11.0f));
        g.drawText (smallText, l.small, juce::Justification::centredLeft, false);

        g.setColour (colour (Role::accent));
        g.fillRoundedRectangle (l.button, juce::jmin (t.cornerRadius, l.button.getHeight() * 0.5f));
        g.setColour (t[Role::accent].contrasting (0.9f).withMultipliedAlpha (lit (Role::accent)));
        g.setFont (mono (11.0f, true));
        g.drawText ("On", l.button, juce::Justification::centred, false);

        // the display
        const auto inner = draw::screen (g, l.display, t);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (draw::shape (inner, t));
            g.setColour (only == (int) Role::grid ? t[Role::grid].brighter (0.6f) : colour (Role::grid));
            for (int i = 1; i < across; ++i) g.fillRect (juce::Rectangle<float> (1.0f, inner.getHeight()).withCentre ({ l.at ((float) i / across, 0.0f).x, inner.getCentreY() }));
            for (int i = 1; i < down; ++i)   g.fillRect (juce::Rectangle<float> (inner.getWidth(), 1.0f).withCentre ({ inner.getCentreX(), l.at (0.0f, (float) i / down).y }));
            if (t.graticule && only < 0) draw::graticule (g, l.plot, t, across, down);

            auto line = [&l] (float (*f) (float), float shift)
            {
                juce::Path p;
                for (int i = 0; i <= 90; ++i)
                {
                    const auto x = (float) i / 90.0f;
                    const auto q = l.at (x, f (x)).translated (shift, 0.0f);
                    if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
                }
                return p;
            };
            const auto main = line (trace, 0.0f);
            {
                auto under = main;
                under.lineTo (l.at (1.0f, -0.2f));
                under.lineTo (l.at (0.0f, -0.2f));
                under.closeSubPath();
                g.setColour (t[Role::beam].withAlpha (0.10f * lit (Role::beam)));
                g.fillPath (under);
            }
            // the trail: where the line has just been
            if (trail && t.persistence > 0.02f)
                for (int k = 4; k >= 1; --k)
                {
                    g.setColour (t[Role::beam].withAlpha (0.5f * std::pow (t.persistence, (float) k)));
                    g.strokePath (line (trace, 5.0f * (float) k), juce::PathStrokeType (1.0f));
                }
            draw::beam (g, line (trace2, 0.0f), colour (Role::beamAlt), t, 0.8f);
            draw::beam (g, main, colour (Role::beam), t);

            if (t.segment) draw::segmentText (g, "-14.2", l.number.reduced (0.0f, 1.0f), colour (Role::screenText), juce::Justification::centredRight);
            else
            {
                g.setColour (colour (Role::screenText));
                g.setFont (mono (17.0f, true));
                g.drawText ("-14.2", l.number, juce::Justification::centredRight, false);
            }
            draw::screenOverlay (g, inner, t);
            if (only == (int) Role::chassis || only == (int) Role::chassisEdge)
            {
                g.setColour (t[Role::chassis].withAlpha (0.6f));
                g.fillRect (inner);
            }
        }

        // the meter, and the three lights
        g.setColour (t[Role::screen]);
        g.fillRoundedRectangle (l.meter, juce::jmin (3.0f, t.cornerRadius));
        const auto slot = l.meter.reduced (3.0f);
        for (float y = slot.getBottom() - 3.0f; y > slot.getY(); y -= 4.0f)
        {
            const auto up = (l.meter.getBottom() - y - 1.5f) / l.meter.getHeight();
            const auto part = up < lowEnd ? Role::meterLow : up < midEnd ? Role::meterMid : Role::meterHigh;
            g.setColour (t.meterColourAt (up).withMultipliedAlpha (lit (part)));
            g.fillRect (slot.getX(), y, slot.getWidth(), 3.0f);
        }
        const Role lights[] = { Role::good, Role::warn, Role::bad };
        for (int i = 0; i < 3; ++i)
        {
            const auto c = l.light (i);
            g.setColour (t[lights[i]].withAlpha (0.22f * lit (lights[i])));
            g.fillEllipse (juce::Rectangle<float> (19.0f, 19.0f).withCentre (c));
            g.setColour (colour (lights[i]));
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (c));
        }
    }

    void setOver (int role)
    {
        if (std::exchange (over, role) == role) return;
        cache.invalidate();
        repaint();
        if (onOver) onOver();
    }
    void mouseMove (const juce::MouseEvent& e) override { setOver ((int) partAt (e.position)); }
    void mouseExit (const juce::MouseEvent&) override   { setOver (-1); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! getLocalBounds().toFloat().contains (e.position)) return;
        const auto part = partAt (e.position);
        setOver (-1);               // (the ring shows what was chosen, everything in its true colours)
        if (onPick) onPick (part);
    }

    juce::SharedResourcePointer<ThemeManager> manager;
    KeptDrawing cache;
    int over = -1, chosen = -1;
    bool trail = false;
};

//==============================================================================
/** The corners of the little pictures and colours: the theme's own, within reason. */
inline float cornerOf (const Theme& t)      { return juce::jlimit (2.0f, 6.0f, t.cornerRadius); }

/** A colour chosen by eye: strength and light in the square, the colour in the bar, and a row of ready ones. */
class ColourChooser : public juce::Component
{
public:
    static constexpr int barHeight = 16, swatchHeight = 24, gap = 12, room = 9;      // (`room`: on every side, for the handles)
    static int heightFor (int square)                   { return square + gap + barHeight + gap + swatchHeight; }        // without the room

    std::function<void()> onStart;                      // the mouse went down: one step to undo
    std::function<void (juce::Colour)> onChange;
    std::function<void()> onEnd;                        // and up again

    ColourChooser()                                     { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    /** Shows a colour (what is being dragged stays under the mouse: greys have no colour of their own). */
    void show (juce::Colour c)
    {
        c = c.withAlpha (1.0f);
        if (dragging != 0 || c == made()) return;       // (while it is dragged, the mouse is ahead of the theme)
        float h, s, b;
        c.getHSB (h, s, b);
        if (s > 0.002f && b > 0.002f) hue = h;
        if (b > 0.002f)               sat = s;
        bri = b;
        repaint();
    }
    /** The ready ones.  `first`: the first is the colour it had. */
    void setSwatches (std::vector<juce::Colour> s, bool firstIsBefore)
    {
        if (s == swatches && firstIsBefore == before) return;
        swatches = std::move (s);
        before = firstIsBefore;
        repaint();
    }
    const std::vector<juce::Colour>& getSwatches() const    { return swatches; }

    juce::Rectangle<float> square() const               { return getLocalBounds().reduced (room).toFloat().withTrimmedBottom ((float) heightFor (0)); }
    juce::Rectangle<float> bar() const                  { return square().withY (square().getBottom() + gap).withHeight (barHeight); }
    juce::Rectangle<float> swatch (int i) const
    {
        const auto n = (float) juce::jmax (1, (int) swatches.size());
        const auto w = (square().getWidth() - 6.0f * (n - 1.0f)) / n;
        return { square().getX() + (float) i * (w + 6.0f), bar().getBottom() + gap, w, swatchHeight };
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->shown();
        const auto sq = square(), hb = bar();
        const auto line = t[Role::label].withAlpha (0.22f);
        const auto corner = cornerOf (t);

        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path p;
            p.addRoundedRectangle (sq, corner);
            g.reduceClipRegion (p);
            g.setGradientFill (juce::ColourGradient::horizontal (juce::Colours::white, sq.getX(), juce::Colour::fromHSV (hue, 1.0f, 1.0f, 1.0f), sq.getRight()));
            g.fillRect (sq);
            g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.0f), sq.getY(), juce::Colours::black, sq.getBottom()));
            g.fillRect (sq);
        }
        g.setColour (line);
        g.drawRoundedRectangle (sq.reduced (0.5f), corner, 1.0f);

        juce::ColourGradient rainbow (juce::Colour::fromHSV (0.0f, 1.0f, 1.0f, 1.0f), hb.getX(), 0.0f, juce::Colour::fromHSV (1.0f, 1.0f, 1.0f, 1.0f), hb.getRight(), 0.0f, false);
        for (int i = 1; i < 6; ++i) rainbow.addColour (i / 6.0, juce::Colour::fromHSV ((float) i / 6.0f, 1.0f, 1.0f, 1.0f));
        g.setGradientFill (rainbow);
        g.fillRoundedRectangle (hb, barHeight * 0.5f);

        auto handle = [&g] (juce::Point<float> p, juce::Colour c)
        {
            const auto r = juce::Rectangle<float> (15.0f, 15.0f).withCentre (p);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillEllipse (r.expanded (1.2f));
            g.setColour (juce::Colours::white);
            g.fillEllipse (r);
            g.setColour (c);
            g.fillEllipse (r.reduced (2.5f));
        };
        handle ({ sq.getX() + sq.getWidth() * sat, sq.getY() + sq.getHeight() * (1.0f - bri) }, made());
        handle ({ hb.getX() + 7.5f + (hb.getWidth() - 15.0f) * hue, hb.getCentreY() }, juce::Colour::fromHSV (hue, 1.0f, 1.0f, 1.0f));

        for (int i = 0; i < (int) swatches.size(); ++i)
        {
            const auto r = swatch (i);
            const auto c = swatches[(size_t) i];
            g.setColour (c);
            g.fillRoundedRectangle (r, corner);
            const bool on = c == made();
            g.setColour (on || i == over ? t[Role::label] : line);
            g.drawRoundedRectangle (r.reduced (on ? 1.0f : 0.5f), corner, on ? 2.0f : 1.0f);
            if (i == 0 && before) drawIcon (g, Icon::undo, r.withSizeKeepingCentre (15.0f, 15.0f), draw::readable (c.contrasting (0.8f), c, 4.5f), 1.6f);
        }
    }

private:
    juce::Colour made() const                           { return juce::Colour::fromHSV (hue, sat, bri, 1.0f); }

    int swatchAt (juce::Point<float> p) const
    {
        for (int i = 0; i < (int) swatches.size(); ++i) if (swatch (i).expanded (3.0f).contains (p)) return i;
        return -1;
    }
    void mouseMove (const juce::MouseEvent& e) override { if (const int i = swatchAt (e.position); std::exchange (over, i) != i) repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { if (std::exchange (over, -1) != -1) repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = 0;
        if (e.mods.isPopupMenu()) return;
        if (const int i = swatchAt (e.position); i >= 0)
        {
            const auto c = swatches[(size_t) i];
            if (onStart) onStart();
            show (c);
            if (onChange) onChange (c);
            return;
        }
        dragging = square().expanded (4.0f).contains (e.position) ? 1 : bar().expanded (4.0f, 5.0f).contains (e.position) ? 2 : 0;
        if (dragging == 0) return;
        if (onStart) onStart();
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging == 0) return;
        if (dragging == 1)
        {
            const auto sq = square();
            sat = juce::jlimit (0.0f, 1.0f, (e.position.x - sq.getX()) / sq.getWidth());
            bri = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - sq.getY()) / sq.getHeight());
        }
        else
            hue = juce::jlimit (0.0f, 1.0f, (e.position.x - bar().getX() - 7.5f) / (bar().getWidth() - 15.0f));
        repaint();
        if (onChange) onChange (made());
    }
    void mouseUp (const juce::MouseEvent&) override     { if (std::exchange (dragging, 0) != 0 && onEnd) onEnd(); }

    juce::SharedResourcePointer<ThemeManager> manager;
    std::vector<juce::Colour> swatches;
    float hue = 0.1f, sat = 0.7f, bri = 1.0f;
    int dragging = 0, over = -1;
    bool before = false;
};

//==============================================================================
/** One of several, each shown as it looks, with its name under it. */
class PictureChoice : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Item { juce::String name, tip; };

    /** The height of its pictures. */
    void setHigh (int h)                                { if (std::exchange (high, h) != h) refresh(); }

    PictureChoice (std::vector<Item> i, int columnCount, int pictureHeight) : items (std::move (i)), columns (columnCount), high (pictureHeight)
    {
        caches.resize (items.size());
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void (juce::Graphics&, juce::Rectangle<float>, int)> paintPicture;
    std::function<void (int)> onPick;
    bool cached = true;             // the pictures are kept (off: `paintPicture` has pictures of its own)

    int heightNeeded() const                            { const int rows = ((int) items.size() + columns - 1) / columns; return rows * rowHeight() - rowGap; }
    void setSelected (int i)                            { if (std::exchange (selected, i) != i) repaint(); }
    int getSelected() const                             { return selected; }
    int size() const                                    { return (int) items.size(); }
    void refresh()                                      { for (auto& c : caches) c.invalidate(); repaint(); }
    void refresh (int i)                                { caches[(size_t) i].invalidate(); repaint (cell (i).getSmallestIntegerContainer().expanded (3)); }

    juce::Rectangle<float> cell (int i) const
    {
        const auto w = ((float) getWidth() - (float) (columns - 1) * 8.0f) / (float) columns;
        return { (float) (i % columns) * (w + 8.0f), (float) (i / columns * rowHeight()), w, (float) (high + nameHeight) };
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = manager->shown();
        const auto clip = g.getClipBounds().toFloat();
        const auto corner = cornerOf (t);
        for (int i = 0; i < size(); ++i)
        {
            const auto whole = cell (i);
            if (! clip.intersects (whole.expanded (3.0f))) continue;
            const auto r = whole.withHeight ((float) high).reduced (1.5f);
            auto inside = [&] (juce::Graphics& ig)
            {
                juce::Graphics::ScopedSaveState s (ig);
                juce::Path p;
                p.addRoundedRectangle (r, corner);
                ig.reduceClipRegion (p);
                if (paintPicture) paintPicture (ig, r, i);
            };
            if (cached) caches[(size_t) i].draw (g, r, *this, inside);
            else        inside (g);

            const bool on = i == selected, hov = i == over;
            g.setColour (on ? t[Role::accent] : t[Role::label].withAlpha (hov ? 0.6f : 0.16f));
            g.drawRoundedRectangle (on ? r.expanded (0.6f) : r, corner, on ? 2.0f : 1.0f);
            g.setColour (on || hov ? t[Role::label] : t.figures());
            g.setFont (mono (11.0f, on));
            g.drawText (items[(size_t) i].name, whole.withTop (whole.getBottom() - (float) nameHeight + 2.0f), juce::Justification::centred, false);
        }
    }

    juce::String getTooltip() override                  { return juce::isPositiveAndBelow (over, size()) ? items[(size_t) over].tip : juce::String(); }

private:
    static constexpr int nameHeight = 16, rowGap = 8;
    int rowHeight() const                               { return high + nameHeight + rowGap; }

    int indexAt (juce::Point<float> p) const
    {
        for (int i = 0; i < size(); ++i) if (cell (i).contains (p)) return i;
        return -1;
    }
    void resized() override                             { refresh(); }
    void mouseMove (const juce::MouseEvent& e) override { if (const int i = indexAt (e.position); std::exchange (over, i) != i) repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { if (std::exchange (over, -1) != -1) repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! e.mouseWasClicked()) return;
        if (const int i = indexAt (e.position); i >= 0 && onPick) onPick (i);
    }

    juce::SharedResourcePointer<ThemeManager> manager;
    std::vector<Item> items;
    std::vector<KeptDrawing> caches;
    int columns, high, selected = -1, over = -1;
};

//==============================================================================
/** What a slider goes from and to, drawn at its two ends: read faster than words. */
enum class End { cut, round, clean, worn, dim, glowing, thin, thick, noTrail, trail };

inline void drawEnd (juce::Graphics& g, End e, juce::Rectangle<float> r, juce::Colour c)
{
    r = r.withSizeKeepingCentre (14.0f, 14.0f);
    g.setColour (c);
    juce::Path p;
    switch (e)
    {
        case End::cut:      p.startNewSubPath (r.getX() + 1, r.getBottom()); p.lineTo (r.getX() + 1, r.getY() + 7); p.lineTo (r.getX() + 7, r.getY() + 1); p.lineTo (r.getRight(), r.getY() + 1); break;
        case End::round:    p.startNewSubPath (r.getX(), r.getY() + 1); p.quadraticTo (r.getRight() - 1, r.getY() + 1, r.getRight() - 1, r.getBottom()); break;
        case End::clean:    p.addRoundedRectangle (r.reduced (1.5f), 2.0f); break;
        case End::worn:
        {
            p.addRoundedRectangle (r.reduced (1.5f), 2.0f);
            const float specks[][2] = { { 4, 4 }, { 8, 3 }, { 6, 7 }, { 10, 6 }, { 4, 10 }, { 9, 10 } };
            for (auto& s : specks) g.fillRect (r.getX() + s[0], r.getY() + s[1], 1.6f, 1.6f);
            break;
        }
        case End::dim:      g.fillEllipse (r.withSizeKeepingCentre (4.0f, 4.0f)); return;
        case End::glowing:
            g.fillEllipse (r.withSizeKeepingCentre (4.0f, 4.0f));
            g.setColour (c.withMultipliedAlpha (0.4f));
            g.fillEllipse (r.withSizeKeepingCentre (9.0f, 9.0f));
            g.setColour (c.withMultipliedAlpha (0.22f));
            g.fillEllipse (r);
            return;
        case End::thin:     g.fillRect (r.withSizeKeepingCentre (13.0f, 1.0f)); return;
        case End::thick:    g.fillRoundedRectangle (r.withSizeKeepingCentre (13.0f, 4.0f), 1.5f); return;
        case End::noTrail:  g.fillRect (r.withSizeKeepingCentre (1.5f, 11.0f)); return;
        case End::trail:
            for (int i = 0; i < 4; ++i)
            {
                g.setColour (c.withMultipliedAlpha (1.0f - 0.24f * (float) i));
                g.fillRect (r.getX() + 2.0f + 3.2f * (float) i, r.getY() + 1.5f, 1.5f, 11.0f);
            }
            return;
    }
    g.strokePath (p, juce::PathStrokeType (1.4f));
}

} // namespace suite::detail
