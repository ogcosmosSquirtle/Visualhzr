#pragma once

namespace suite::draw
{

/** A software renderer for the pictures and the windows that the processor paints, several times faster than JUCE's
    and with the same result to the eye: shapes, lines, text, plain colours and gradients, and pictures laid down
    straight or stretched are done by plain loops of our own, through any clip made of rectangles and shapes.
    What is rare (turned pictures, stretched tiles, layers, clips made of a picture) goes to JUCE's renderer, underneath.

    `anyThread`: never touches what JUCE shares between renderers without a lock (its glyph cache), so that a
    picture can be drawn on a thread of its own. */
class FastRenderer final : public juce::LowLevelGraphicsSoftwareRenderer
{
public:
    FastRenderer (const juce::Image& image, bool anyThread);
    FastRenderer (const juce::Image& image, juce::Point<int> origin, const juce::RectangleList<int>& clip, bool anyThread);
    ~FastRenderer() override;

    juce::Rectangle<int> getClipBounds() const override;
    bool isClipEmpty() const override;
    void setOrigin (juce::Point<int>) override;
    void addTransform (const juce::AffineTransform&) override;
    float getPhysicalPixelScaleFactor() const override;
    bool clipRegionIntersects (const juce::Rectangle<int>&) override;
    bool clipToRectangle (const juce::Rectangle<int>&) override;
    bool clipToRectangleList (const juce::RectangleList<int>&) override;
    void excludeClipRectangle (const juce::Rectangle<int>&) override;
    void clipToPath (const juce::Path&, const juce::AffineTransform&) override;
    void clipToImageAlpha (const juce::Image&, const juce::AffineTransform&) override;
    void saveState() override;
    void restoreState() override;
    void beginTransparencyLayer (float opacity) override;
    void endTransparencyLayer() override;
    void setFill (const juce::FillType&) override;
    void setImageBlendMode (juce::BlendMode) override;
    void setOpacity (float) override;
    void setInterpolationQuality (juce::Graphics::ResamplingQuality) override;
    void fillRect (const juce::Rectangle<int>&, bool replace) override;
    void fillRect (const juce::Rectangle<float>&) override;
    void fillRectList (const juce::RectangleList<float>&) override;
    void fillPath (const juce::Path&, const juce::AffineTransform&) override;
    void drawImage (const juce::Image&, const juce::AffineTransform&) override;
    void drawLine (const juce::Line<float>&) override;
    void setFont (const juce::Font&) override;
    const juce::Font& getFont() override;
    void drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform&) override;

    /** A clip made of shapes: how much of each pixel shows.  Every row has one stretch that shows whole. */
    struct Mask;

private:
    using Base = juce::LowLevelGraphicsSoftwareRenderer;

    struct State
    {
        juce::AffineTransform xf;                                       // to the image's pixels
        juce::Rectangle<int> bounds;                                    // of the clip, in the image's pixels
        std::shared_ptr<const juce::RectangleList<int>> parts;          // only if the clip is more than one rectangle
        std::shared_ptr<const Mask> mask;                               // only if shapes cut it
        juce::FillType fill;
        juce::Font font { juce::FontOptions {} };
        juce::Graphics::ResamplingQuality quality = juce::Graphics::mediumResamplingQuality;
        juce::BlendMode blend = juce::BlendMode::sourceOver;
        bool inBase = false;                                            // JUCE's renderer has taken over, until this state ends
        bool entered = false;                                           // ...and it did in this very state
    };
    State& now() noexcept               { return states.back(); }
    const State& now() const noexcept   { return states.back(); }
    void init (juce::Point<int> origin, const juce::RectangleList<int>& clip);
    void setClip (juce::RectangleList<int>);
    /** Brings JUCE's renderer to where we are (inside a saveState of its own). */
    void prepareBase();
    template <typename Fn> void withBase (Fn&&);

    template <typename Fn> void forEachPart (int y, int from, int to, Fn&&) const;      // fn (from, to, amounts or null)
    template <typename Ink> void lay (const Ink&, int y, int from, int to, int amount) const;
    template <typename Ink> void lay (const Ink&, int y, int from, int to, const uint16_t* amounts) const;
    template <typename Fn> void withInk (juce::Rectangle<int> box, Fn&&) const;
    template <typename Ink> void fillBox (const Ink&, juce::Rectangle<float> inPixels) const;

    juce::Image target;
    std::unique_ptr<juce::Image::BitmapData> pixels;                    // null: a format we do not know
    std::vector<State> states;
    juce::Point<int> baseOrigin;
    const bool anyThread;
};

/** One thread that takes half of the rows of a large picture, for whoever asks first (the others do theirs alone). */
class RowHelper final : private juce::Thread
{
public:
    RowHelper();
    ~RowHelper() override;
    /** Runs both at once and returns when both are done.  False: it is busy with another picture, nothing done. */
    bool share (const std::function<void()>& mine, const std::function<void()>& its);

private:
    void run() override;
    juce::CriticalSection lock;
    juce::WaitableEvent wake, done;
    const std::function<void()>* job = nullptr;
};

/** The whole of a picture of three bytes a pixel over the whole of one of four, stretched and smoothed like drawImage()
    does it, in a fraction of the time, and `over` (may be null; its point `corner` on the target's first one) on top of
    it.  A large one is shared with the helper, if there is one.  False if they are not such pictures: nothing done. */
bool stretched (const juce::Image& from, juce::Image& to, const juce::Image& over = {}, juce::Point<int> corner = {}, RowHelper* = nullptr);

/** `rows (first, last)` for all of `height` rows: a large picture (`width` x `height`) is shared with the helper, if there is one. */
void byRows (int width, int height, RowHelper*, const std::function<void (int, int)>& rows);

/** `over` (its point `corner` on the target's first one) on top of a picture of four bytes a pixel that hides everything. False: not such pictures, nothing done. */
bool laidOver (juce::Image& target, const juce::Image& over, juce::Point<int> corner, RowHelper*);

} // namespace suite::draw
