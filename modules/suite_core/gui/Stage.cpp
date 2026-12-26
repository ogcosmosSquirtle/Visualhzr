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
    struct Stages { juce::CriticalSection lock; std::vector<const Stage*> all; std::map<juce::String, int> made; };
    Stages& stages()   { static Stages s; return s; }
}

int Stage::made (const juce::String& name)
{
    const juce::ScopedLock sl (stages().lock);
    return stages().made[name];
}

Stage::Stage (const juce::String& name) : juce::Thread (name, 4 * 1024 * 1024)
{
    {
        const juce::ScopedLock sl (stages().lock);
        stages().all.push_back (this);
        ++stages().made[name];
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
        if (j.first) j.first (state);
        draw (j);
    }
}

juce::Image Stage::draw (const Job& j)
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const int w = juce::jmax (1, j.width), h = juce::jmax (1, j.height);
    const int sw = j.shownWidth > 0 ? j.shownWidth : w, sh = j.shownHeight > 0 ? j.shownHeight : h;
    const auto world = j.card != nullptr ? worldOf (j.kind) : std::nullopt;
    int number = -1;
    state.world = world ? j.card->latest (*world, &number) : juce::Image();         // (null until the card is ready, or if it cannot: drawn as usual)
    const bool carded = state.world.isValid();
    state.byCard = world.has_value();
    // (the scenes draw straight into three bytes a pixel; over a picture from the card there are only instruments to draw)
    const auto shownFormat = j.argb ? juce::Image::ARGB : juce::Image::RGB, drawnFormat = state.world.isValid() ? shownFormat : juce::Image::RGB;
    const bool same = sw == w && sh == h && drawnFormat == shownFormat;            // what is drawn is what is shown

    // pictures take turns: one the interface still holds is never drawn into, and none is allocated per frame
    auto ready = [] (juce::Image& im, juce::Image::PixelFormat f, int iw, int ih)
    {
        if (! im.isValid() || im.getFormat() != f || im.getWidth() != iw || im.getHeight() != ih || im.getReferenceCount() > 1)
            im = juce::Image (f, iw, ih, f == juce::Image::RGB, juce::SoftwareImageType());
    };
    auto finish = [&] (juce::Graphics& g, juce::Image& whole)
    {
        if (! j.veil.isTransparent()) { g.setColour (j.veil); g.fillAll(); }
        if (j.overlay.isValid() && draw::laidOver (whole, j.overlay, j.overlayAt, &*helper)) return;
        if (j.overlay.isValid())      { g.setOpacity (1.0f);  g.drawImageAt (j.overlay, -j.overlayAt.x, -j.overlayAt.y); }
    };
    auto& canvas = same ? back : work;
    // a picture of the card is ours to draw upon, once, if nothing else is to be done with it: at the size of a screen, copying
    // it first took longer than drawing on it.  And without a new one there is nothing new to show: the scene only goes on
    const bool upon = same && state.world.isValid() && byCard && ! before.isValid() && j.veil.isTransparent()
                   && state.world.getFormat() == drawnFormat && state.world.getWidth() == w && state.world.getHeight() == h;
    const bool idle = upon && number == worldSeen && front.isValid() && frontKind == j.kind && front.getWidth() == w && front.getHeight() == h;
    // another size (or a glass over it) before the card has sent its next picture: the last one has its instruments already,
    // so what was shown is shown on, stretched, for the moment that it takes
    const bool again = ! idle && carded && number == worldUsed && front.isValid() && frontKind == j.kind;
    if (upon && ! idle && ! again) { canvas = state.world; worldUsed = number; } else ready (canvas, drawnFormat, w, h);
    worldSeen = state.world.isValid() ? number : -1;
    {
        Canvas c (canvas);
        const auto xf = juce::AffineTransform::translation (-j.area.getX(), -j.area.getY())
                            .scaled ((float) w / j.area.getWidth(), (float) h / j.area.getHeight());
        c.g.addTransform (xf);
        // behind the panels the scenes' cached pictures (skies, walls, glows) are resampled without filtering, at
        // half the cost: they are smooth, and there it shows no difference
        if (j.background) c.g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        if (idle || again) c.g.reduceClipRegion (juce::Rectangle<int>());
        state.softwareImages = true;
        state.target = &canvas;
        state.targetXf = xf;
        state.helper = &*helper;
        scene::paint (c.g, j.area, j.theme, j.in, state, j.kind, j.background, j.characters);
        state.target = nullptr;
        if (world) j.card->submit (worldFrame (j.kind, j.area, j.theme, j.in, state, w, h));      // shown with the next picture
        state.world = {};
    }
    if (idle) { if (j.then) j.then(); return front; }
    if (again)
    {
        ready (back, shownFormat, sw, sh);
        {
            Canvas c (back);
            c.g.drawImage (front, back.getBounds().toFloat());
        }
        if (j.then) j.then();
        const juce::ScopedLock sl (lock);
        std::swap (front, back);
        fresh.store (true);
        return front;
    }
    const auto composed = juce::Time::getMillisecondCounterHiRes();
    if (same)
    {
        Canvas c (canvas);
        finish (c.g, canvas);
    }
    else
    {
        // at the size and in the format the window takes: it then only copies the pixels that show
        ready (back, shownFormat, sw, sh);
        if (! j.veil.isTransparent() || ! draw::stretched (canvas, back, j.overlay, j.overlayAt, &*helper))
        {
            Canvas c (back);
            c.g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            if (! draw::stretched (canvas, back)) c.g.drawImage (canvas, back.getBounds().toFloat());
            finish (c.g, back);
        }
    }
    // from one drawing of the scene to the other: no cut
    constexpr double fadeMs = 350.0;
    if (carded != byCard)
    {
        byCard = ! byCard;
        before = frontKind == j.kind ? front : juce::Image();           // (front is ours to read: only this thread replaces it)
        fadeFrom = composed;
    }
    if (before.isValid())
    {
        const auto left = 1.0 - (composed - fadeFrom) / fadeMs;
        if (left <= 0.0) before = {};
        else
        {
            Canvas c (back);
            c.g.setOpacity ((float) (left * left * (3.0 - 2.0 * left)));
            if (before.getBounds() == back.getBounds()) c.g.drawImageAt (before, 0, 0);
            else                                        c.g.drawImage (before, back.getBounds().toFloat());
        }
    }
    if (j.then) j.then();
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
    fixedMs.store ((float) (now - composed));
    fresh.store (true);
    return shown;
}

juce::Image still (const Theme& theme, int width, int height, const std::function<bool()>& stop)
{
    // drawn on a big canvas, then reduced: a miniature of the real Art (labels stay small)
    const float up = juce::jmax (1.0f, 360.0f / (float) width);
    const int bw = juce::roundToInt ((float) width * up), bh = juce::roundToInt ((float) height * up);
    juce::Image img (juce::Image::RGB, juce::jmax (1, bw), juce::jmax (1, bh), true, juce::SoftwareImageType());
    State st;
    st.softwareImages = true;
    Input in;
    in.silent = false;
    in.level = 0.65f; in.low = 0.75f; in.mid = 0.5f; in.high = 0.45f;
    for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.78f - 0.45f * (float) b / 24.0f + 0.15f * std::sin ((float) b * 1.3f);
    for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = 0.7f * std::sin ((float) k * 0.4f);
    for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = 0.7f * std::sin ((float) k * 0.15f); in.right[k] = 0.6f * std::sin ((float) k * 0.1f + 0.6f); }
    in.vuL = -6.0f; in.vuR = -7.0f;
    const auto area = img.getBounds().toFloat();
    const auto patience = juce::Time::getMillisecondCounterHiRes() + 8000.0;
    for (int f = 0; f < 24 && ! stop(); ++f)          // let the scene settle (smoothing, things in motion)
    {
        if (f == 23 && stillEmpty (st) && juce::Time::getMillisecondCounterHiRes() < patience) { juce::Thread::sleep (10); --f; }
        // (a field that shows the last seconds needs some to show)
        in.seconds = f == 0 ? 12.0 : in.seconds + (theme.artKind() == skyline && f < 20 ? 0.17 : 1.0 / 30.0);
        in.beat = (f % 12 == 0) ? 1.0f : in.beat * 0.8f;
        Canvas c (img);         // (never the table of letters that JUCE shares between threads)
        paint (c.g, area, theme, in, st, theme.artKind(), false, true);
    }
    return img.rescaled (width, height, juce::Graphics::highResamplingQuality);
}

} // namespace suite::scene
