#include "Stage.h"
#include "GpuScene.h"

namespace suite::scene
{

namespace
{
    std::unique_ptr<juce::LowLevelGraphicsContext> contextFor (const juce::Image& image)
    {
        if (image.getPixelData()->createType()->getTypeID() == juce::SoftwareImageType().getTypeID())
            return std::make_unique<draw::FastRenderer> (image, true);
        return image.createLowLevelContext();
    }
}

Canvas::Canvas (const juce::Image& image) : context (contextFor (image)), g (*context)   {}

//==============================================================================
namespace
{
    struct Stages { juce::CriticalSection lock; std::vector<const Stage*> all; };
    Stages& stages()   { static Stages s; return s; }
}

Stage::Stage (const juce::String& name) : juce::Thread (name)
{
    {
        const juce::ScopedLock sl (stages().lock);
        stages().all.push_back (this);
    }
    startThread (juce::Thread::Priority::normal);
}

Stage::~Stage()
{
    {
        const juce::ScopedLock sl (stages().lock);
        std::erase (stages().all, this);
    }
    signalThreadShouldExit();
    notify();
    stopThread (5000);
}

juce::StringArray Stage::report()
{
    juce::StringArray lines;
    const juce::ScopedLock sl (stages().lock);
    for (auto* s : stages().all)
    {
        const juce::ScopedLock sl2 (s->lock);
        if (s->speed.isNotEmpty()) lines.add (s->getThreadName().fromLastOccurrenceOf (" ", false, false) + " " + s->speed);
    }
    return lines;
}

void Stage::post (Job j)
{
    {
        const juce::ScopedLock sl (lock);
        job = std::move (j);
        hasJob = true;
    }
    notify();
}

void Stage::restart()   { resetRequested.store (true); }

void Stage::withState (const std::function<void (State&)>& fn)
{
    const juce::ScopedLock sl (drawing);
    fn (state);
}

juce::Image Stage::latest (int* kind) const
{
    const juce::ScopedLock sl (lock);
    if (kind != nullptr) *kind = frontKind;
    return front;
}

juce::Image Stage::paintNow (const Job& j, const std::function<void (State&)>& with)
{
    const juce::ScopedLock sl (drawing);
    if (resetRequested.exchange (false)) state = {};
    if (with) with (state);
    return draw (j);
}

void Stage::run()
{
    while (! threadShouldExit())
    {
        Job j;
        bool got = false;
        {
            const juce::ScopedLock sl (lock);
            if (hasJob) { j = std::move (job); job = {}; hasJob = false; got = true; }
        }
        if (! got) { wait (-1); continue; }
        const juce::ScopedLock sl (drawing);
        if (resetRequested.exchange (false)) state = {};
        draw (j);
    }
}

juce::Image Stage::draw (const Job& j)
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const int w = juce::jmax (1, j.width), h = juce::jmax (1, j.height);
    const int sw = j.shownWidth > 0 ? j.shownWidth : w, sh = j.shownHeight > 0 ? j.shownHeight : h;
    const bool same = sw == w && sh == h && ! j.argb;           // what is drawn is what is shown

    // pictures take turns: one the interface still holds is never drawn into, and none is allocated per frame
    auto ready = [] (juce::Image& im, juce::Image::PixelFormat f, int iw, int ih)
    {
        if (! im.isValid() || im.getFormat() != f || im.getWidth() != iw || im.getHeight() != ih || im.getReferenceCount() > 1)
            im = juce::Image (f, iw, ih, f == juce::Image::RGB, juce::SoftwareImageType());
    };
    auto finish = [&j] (juce::Graphics& g)
    {
        if (! j.veil.isTransparent()) { g.setColour (j.veil); g.fillAll(); }
        if (j.overlay.isValid())      { g.setOpacity (1.0f);  g.drawImageAt (j.overlay, -j.overlayAt.x, -j.overlayAt.y); }
    };
    auto& canvas = same ? back : work;
    ready (canvas, juce::Image::RGB, w, h);
    {
        Canvas c (canvas);
        const auto xf = juce::AffineTransform::translation (-j.area.getX(), -j.area.getY())
                            .scaled ((float) w / j.area.getWidth(), (float) h / j.area.getHeight());
        c.g.addTransform (xf);
        // behind the panels the scenes' cached pictures (skies, walls, glows) are resampled without filtering, at
        // half the cost: they are smooth, and there it shows no difference
        if (j.background) c.g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        state.softwareImages = true;
        state.world = j.road != nullptr ? j.road->latest() : juce::Image();     // (null until the card is ready, or if it cannot: the usual road)
        state.target = &canvas;
        state.targetXf = xf;
        scene::paint (c.g, j.area, j.theme, j.in, state, j.kind, j.background, j.characters);
        state.target = nullptr;
        if (j.road != nullptr) j.road->submit (roadFrame (j.area, j.theme, j.in, state, w, h));        // shown with the next picture
    }
    if (same)
    {
        Canvas c (canvas);
        finish (c.g);
    }
    else
    {
        // at the size and in the format the window takes: it then only copies the pixels that show
        ready (back, j.argb ? juce::Image::ARGB : juce::Image::RGB, sw, sh);
        Canvas c (back);
        c.g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        c.g.drawImage (canvas, back.getBounds().toFloat());
        finish (c.g);
    }
    juce::Image shown;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    windowMs += now - t0;
    ++windowCount;
    {
        const juce::ScopedLock sl (lock);
        std::swap (front, back);
        frontKind = j.kind;
        shown = front;
        if (now - windowStart > 1000.0)
        {
            const auto over = now - windowStart;
            speed = over < 3000.0 ? juce::String (w) + "x" + juce::String (h) + ": " + juce::String (juce::roundToInt (windowCount * 1000.0 / over)) + " per second, "
                                        + juce::String (windowMs / windowCount, 1) + " ms each"
                                  : juce::String();
            windowStart = now; windowMs = 0.0; windowCount = 0;
        }
    }
    pictureMs.store ((float) (now - t0));
    fresh.store (true);
    return shown;
}

} // namespace suite::scene
