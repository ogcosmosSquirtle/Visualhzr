#pragma once

/** A drawing context that counts the orders on their way to the real one.

    On Windows and the Mac every order goes to the graphics card on its own, from the interface's thread: a thousand dots
    drawn one by one cost far more there than in this computer's own renderer, where nothing shows. */
class CountingContext final : public juce::LowLevelGraphicsContext
{
public:
    struct Orders
    {
        int rects = 0, lists = 0, listRects = 0, paths = 0, points = 0, strokes = 0, images = 0, lines = 0, texts = 0, letters = 0, clips = 0, layers = 0, fills = 0;
        double imagePixels = 0.0;
        int all() const      { return rects + lists + paths + strokes + images + lines + texts + clips + layers; }
        void add (const Orders& o)
        {
            rects += o.rects; lists += o.lists; listRects += o.listRects; paths += o.paths; points += o.points; strokes += o.strokes; images += o.images; lines += o.lines;
            texts += o.texts; letters += o.letters; clips += o.clips; layers += o.layers; fills += o.fills; imagePixels += o.imagePixels;
        }
    };

    CountingContext (juce::LowLevelGraphicsContext& to, Orders& count) : c (to), n (count) {}

    bool isVectorDevice() const override                                      { return c.isVectorDevice(); }
    void setOrigin (juce::Point<int> p) override                              { c.setOrigin (p); }
    void addTransform (const juce::AffineTransform& t) override               { c.addTransform (t); }
    float getPhysicalPixelScaleFactor() const override                        { return c.getPhysicalPixelScaleFactor(); }
    bool clipToRectangle (const juce::Rectangle<int>& r) override             { return c.clipToRectangle (r); }
    bool clipToRectangleList (const juce::RectangleList<int>& r) override     { return c.clipToRectangleList (r); }
    void excludeClipRectangle (const juce::Rectangle<int>& r) override        { c.excludeClipRectangle (r); }
    void clipToPath (const juce::Path& p, const juce::AffineTransform& t) override          { ++n.clips; c.clipToPath (p, t); }
    void clipToImageAlpha (const juce::Image& i, const juce::AffineTransform& t) override   { ++n.clips; c.clipToImageAlpha (i, t); }
    bool clipRegionIntersects (const juce::Rectangle<int>& r) override        { return c.clipRegionIntersects (r); }
    juce::Rectangle<int> getClipBounds() const override                       { return c.getClipBounds(); }
    bool isClipEmpty() const override                                         { return c.isClipEmpty(); }
    void saveState() override                                                 { c.saveState(); }
    void restoreState() override                                              { c.restoreState(); }
    void beginTransparencyLayer (float o) override                            { ++n.layers; c.beginTransparencyLayer (o); }
    void endTransparencyLayer() override                                      { c.endTransparencyLayer(); }
    void setFill (const juce::FillType& f) override                           { ++n.fills; c.setFill (f); }
    void setOpacity (float o) override                                        { c.setOpacity (o); }
    void setImageBlendMode (juce::BlendMode m) override                       { c.setImageBlendMode (m); }
    void setInterpolationQuality (juce::Graphics::ResamplingQuality q) override             { c.setInterpolationQuality (q); }
    void fillAll() override                                                   { ++n.rects; c.fillAll(); }
    void fillRect (const juce::Rectangle<int>& r, bool x) override            { ++n.rects; c.fillRect (r, x); }
    void fillRect (const juce::Rectangle<float>& r) override                  { ++n.rects; c.fillRect (r); }
    void fillRectList (const juce::RectangleList<float>& l) override          { ++n.lists; n.listRects += l.getNumRectangles(); c.fillRectList (l); }
    void fillPath (const juce::Path& p, const juce::AffineTransform& t) override            { ++n.paths; n.points += pointsOf (p); c.fillPath (p, t); }
    void drawRect (const juce::Rectangle<float>& r, float w) override         { ++n.rects; c.drawRect (r, w); }
    void strokePath (const juce::Path& p, const juce::PathStrokeType& s, const juce::AffineTransform& t) override { ++n.strokes; n.points += pointsOf (p); c.strokePath (p, s, t); }
    void drawImage (const juce::Image& i, const juce::AffineTransform& t) override          { ++n.images; n.imagePixels += i.getWidth() * (double) i.getHeight(); c.drawImage (i, t); }
    void drawLine (const juce::Line<float>& l) override                       { ++n.lines; c.drawLine (l); }
    void drawLineWithThickness (const juce::Line<float>& l, float w) override { ++n.lines; c.drawLineWithThickness (l, w); }
    void setFont (const juce::Font& f) override                               { c.setFont (f); }
    const juce::Font& getFont() override                                      { return c.getFont(); }
    void drawGlyphs (juce::Span<const uint16_t> g, juce::Span<const juce::Point<float>> p, const juce::AffineTransform& t) override { ++n.texts; n.letters += (int) g.size(); c.drawGlyphs (g, p, t); }
    std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override { return c.getPreferredImageTypeForTemporaryImages(); }
    void drawRoundedRectangle (const juce::Rectangle<float>& r, float s, float w) override  { ++n.strokes; c.drawRoundedRectangle (r, s, w); }
    void fillRoundedRectangle (const juce::Rectangle<float>& r, float s) override           { ++n.rects; c.fillRoundedRectangle (r, s); }
    void drawEllipse (const juce::Rectangle<float>& r, float w) override      { ++n.strokes; c.drawEllipse (r, w); }
    void fillEllipse (const juce::Rectangle<float>& r) override               { ++n.rects; c.fillEllipse (r); }
    uint64_t getFrameId() const override                                      { return c.getFrameId(); }

private:
    static int pointsOf (const juce::Path& p)      { int k = 0; for (juce::Path::Iterator i (p); i.next();) ++k; return k; }
    juce::LowLevelGraphicsContext& c;
    Orders& n;
};
