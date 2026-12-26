#pragma once

namespace suite
{
/** Procedural textures for the "used future" look (grain, scratches, dust), generated once. */
struct Textures
{
    const juce::Image& grain();
    const juce::Image& scratches();
    const juce::Image& brushed();
    const juce::Image& halftone();
    const juce::Image& wood();
    /** One of them for a screen with this many pixels to a point. */
    juce::Image scaled (const juce::Image&, float scale);

private:
    juce::Image grainImg, scratchesImg, brushedImg, halftoneImg, woodImg;
    std::map<std::pair<const void*, int>, juce::Image> copies;
};
}

namespace suite::draw
{

/** The animation clock as a float phase, wrapped every 4.5 hours: a float of a clock that keeps
    counting loses precision (after a few days motion visibly steps).  The wrap is one jump in the
    animations' phases every 4.5 hours, and differences of times are taken in double, not with this. */
inline float animClock (double seconds)   { return (float) std::fmod (seconds, 16384.0); }

/** True if `c` lives in a window with per-pixel transparency (the detached monitors).  On Windows
    those are drawn through a different Direct2D path that cannot show GPU images made elsewhere. */
bool inTransparentWindow (const juce::Component& c);
/** True if the graphics card paints this component's window (Windows, all but the transparent ones): stretching a
    picture costs nothing there, sending it over does.  Everywhere else the processor paints: the other way round. */
bool paintedByCard (const juce::Component& c);

/** An image for caching drawings that `c` will paint: a plain memory image in transparent windows,
    the platform's fastest kind everywhere else. */
juce::Image cacheImage (const juce::Component& c, juce::Image::PixelFormat, int width, int height, bool clear);

/** How many pixels of the screen there are to a point of this component, one way: its own scale times the window's (on a
    Windows screen set to 150 %: 1.5).  What is made at this scale is copied to the screen, not stretched.  (On a Mac
    the window's own scale is left out: the system stretches there.) */
float pixelScale (const juce::Component&);

/** What is drawn once and shown many times (materials, bezels, the body of a window): drawn by the processor with our
    own renderer, then handed over in the format the window of `c` takes, so that a card receives it once - drawn by
    the card itself, every texture went to it again for every surface. */
juce::Image painted (const juce::Component& c, juce::Image::PixelFormat, int width, int height, const std::function<void (juce::Graphics&)>& paint);

/** Contrast of two opaque colours: 1 (the same) .. 21 (black on white), the web guidelines' formula. */
float contrast (juce::Colour a, juce::Colour b) noexcept;

/** A text colour that reads on `surface`: `c` as it would be seen there if its contrast is at least `ratio`,
    else the same hue made stronger only as far as needed (less see-through, then lighter or darker). */
juce::Colour readable (juce::Colour c, juce::Colour surface, float ratio = 4.8f) noexcept;

/** Outline of a panel in the theme's style: cut corners (chamfer) or rounded. */
juce::Path shape (juce::Rectangle<float> r, const Theme& t, float extraInset = 0.0f);

/** Body of the instrument: light falloff + grain/scratches by theme grit. */
void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** A recessed display with bezel, vignette, grime and HUD marks.  Returns the usable inner area. */
juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** The usable inner area screen() returns for the same rectangle, without drawing anything. */
juce::Rectangle<float> screenInner (juce::Rectangle<float> r, const Theme& t);

/** The part of a card() that content may use (a comic card leaves room for its ink border and hard shadow). */
juce::Rectangle<float> cardInner (juce::Rectangle<float> r, const Theme& t);

/** A small plate of the display's own colour: text on it reads whatever is drawn underneath. */
void plate (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, float alpha = 0.86f);

/** CRT scanlines + glass reflection drawn over a screen's content. */
void screenOverlay (juce::Graphics& g, juce::Rectangle<float> inner, const Theme& t);

/** Strokes a trace like a phosphor beam: halo + core, using theme glow/width. */
void beam (juce::Graphics& g, const juce::Path& p, juce::Colour c, const Theme& t, float widthScale = 1.0f);

/** The first of these wordings (longest first) that fits `width` whole; empty if none does.  A name is
    shortened to a known short form, never cut in the middle or run into its neighbour. */
juce::String fitting (const juce::Font& f, std::initializer_list<juce::String> wordings, float width);

/** Upper-case, except the units: those keep the one way they are spelt (dB, dBFS, dBTP, Hz, kHz, ms, s). */
juce::String capitals (const juce::String& text);

/** A number with its unit right beside it, both standing on the same line, as large as `height` allows.  When they do
    not both fit the unit goes first, then the number shrinks: it is what the reader came for. */
void figure (juce::Graphics& g, const juce::String& value, const juce::String& unit, juce::Rectangle<float> r, float height,
             juce::Colour number, juce::Colour unitColour, const Theme& t);
/** The room a figure takes when it is drawn at `height`. */
float figureWidth (const juce::String& value, const juce::String& unit, float height, const Theme& t);

/** Engraved uppercase label on the chassis. */
void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height = 10.0f, juce::Justification j = juce::Justification::centredLeft, bool bold = true);

/** Text with a slight chromatic split (glitch), for logos and big titles. */
void glitchText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
                 const juce::Font& f, juce::Justification j, float amount);

/** Small glowing status LED. */
void led (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour c, bool on, const Theme& t);

/** Panel / card in the chassis colour family (shape, grit, edge, HUD brackets). */
void card (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool highlighted = false, juce::Colour highlight = {});

/** Shows a picture made for `at` at the screen's own scale, moved to the nearest whole pixel (less than half a
    pixel): it is then copied, not resampled - several times faster in the windows the processor paints, and sharp.
    A picture of another size is stretched over `at`. */
void blit (juce::Graphics& g, const juce::Image& picture, juce::Rectangle<float> at, const juce::Component& owner);

/** A drawing kept as a picture (per size + screen scale) and blitted afterwards.  Everything with grain,
    scratches, metal or wood goes through one of these: on Windows' GPU renderer painting a texture sends it
    to the graphics card again every time (a megabyte per panel, per frame). */
struct DrawingCache
{
    /** Draws `paint` over `r`, in its owner's coordinates. */
    void draw (juce::Graphics& g, juce::Rectangle<float> r, const juce::Component& owner, const std::function<void (juce::Graphics&)>& paint);
    void invalidate()   { image = {}; }
private:
    juce::Image image;
    juce::Rectangle<float> lastRect;
    float lastScale = 0.0f;
};

/** card() rendered once into an image (per size + theme) and blitted afterwards. */
struct CardCache : DrawingCache
{
    void draw (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, const juce::Component& owner);
};

/** chassis(), the same way. */
struct ChassisCache : DrawingCache
{
    void draw (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, const juce::Component& owner);
};

/** Grain + scratches texture over an area (amount 0..1). */
void grime (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, float amount);

/** L-shaped HUD brackets in the four corners. */
void brackets (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float length = 8.0f, float thickness = 1.2f);

/** Diagonal hazard stripes (warnings). */
void hazard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float spacing = 7.0f);

/** Material of a surface (theme.face): brushed metal streaks, glossy reflection, frosted glow. */
void surface (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool isCard);

/** 7-segment LCD/VFD digits (0-9 - + . : and space; other text falls back to the mono font).
    Unlit segments are drawn faintly, like a real display.  Returns the width used. */
float segmentText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
                   juce::Justification j, float ghostAlpha = 0.07f);
bool  segmentCanShow (const juce::String& text);
float segmentWidth (const juce::String& text, float height);

/** Oscilloscope graticule: divisions, centre axes with minor ticks. */
/** Many small dots in a few colours, gathered and handed over as one order per colour.  On Windows and the Mac every
    single fillRect travels to the graphics card on its own, from the interface's thread: a thousand of them in a small
    window cost more than all the rest of it. */
struct DotBatch
{
    std::vector<std::pair<juce::uint32, juce::RectangleList<float>>> lists;
    void add (juce::Rectangle<float> r, juce::Colour c)
    {
        const auto argb = c.getARGB();
        for (auto& l : lists)
            if (l.first == argb) { l.second.addWithoutMerging (r); return; }
        lists.push_back ({ argb, {} });
        lists.back().second.addWithoutMerging (r);
    }
    void add (juce::Point<float> p, float d, juce::Colour c)     { add ({ p.x - d * 0.5f, p.y - d * 0.5f, d, d }, c); }
    void flush (juce::Graphics& g)
    {
        for (auto& l : lists) { g.setColour (juce::Colour (l.first)); g.fillRectList (l.second); }
        lists.clear();
    }
    /** For dots that lie on one another and are to add up (a cloud): only the graphics card adds them up when they come in one
        list; the processor would make one flat patch of them.  There one by one costs no more. */
    void flushAdding (juce::Graphics& g, bool byCard)
    {
        if (byCard) { flush (g); return; }
        for (auto& l : lists) { g.setColour (juce::Colour (l.first)); for (auto& r : l.second) g.fillRect (r); }
        lists.clear();
    }
};

void graticule (juce::Graphics& g, juce::Rectangle<float> plot, const Theme& t, int divX = 10, int divY = 8);

/** Background of floating light towers (late-90s console boot screen style). */
void towers (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** Fighter-cockpit head-up display behind the panels: pitch ladder, heading tape, flight path marker. */
void cockpit (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** A leaping dolphin made of display dots (car-stereo style), jumping out of a water line at the
    bottom of `area`; t in seconds.  Returns where the dolphin is (unit space -> screen) so a
    caller can make it dissolve later. */
juce::AffineTransform dolphin (juce::Graphics& g, juce::Rectangle<float> area, double seconds, juce::Colour c, const Theme& t);

/** The dots that draw the dolphin, in its own unit space (about 2 units long, facing right). */
const std::vector<juce::Point<float>>& dolphinDotPoints();

/** The dolphin's dots flying from `pose` into the waveform when sound arrives.
    progress 0..1; wave = newest samples (any length), drawn across `area`. */
void dolphinDissolve (juce::Graphics& g, juce::Rectangle<float> area, const juce::AffineTransform& pose, float progress,
                      const float* wave, int waveSize, juce::Colour c, const Theme& t);

/** The colour of the wave in the mark: the theme's accent, unless it is an
    orange/amber (white + orange on black reads like a well-known adult site's logo); then the
    beam, the second beam or the "OK" colour, whichever is a saturated non-orange; else cyan. */
juce::Colour brandColour (const Theme& t);

/** The name of the program: "visual", and HZR as its mark, the three letters with one sound wave running through them
    (tools/logo).  `height`: from the foot of the letters to the top of the l.  `wave`: how much of the wave is there, 0..1. */
float titleWidth (float height);
void title (juce::Graphics& g, juce::Point<float> foot, float height, const Theme& t, float glitch, float wave = 1.0f);
/** The mark alone, as large as fits into `area`. */
void mark (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t);

/** Waiting screen while a plugin of the suite opens: the name, its wave running through the last three letters again
    and again (seconds since shown), and the maker's line centred underneath. */
void splash (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t, double seconds, const juce::String& byline = "by hyzer",
             const juce::String& footnote = {});      // e.g. the version, tiny, at the bottom

/** Formats a dB / LUFS value, "-inf" when below floor. */
juce::String db (float v, int decimals = 1, float floor = -99.0f);

} // namespace suite::draw
