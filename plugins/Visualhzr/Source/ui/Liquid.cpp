#include "Liquid.h"

namespace visualhzr
{
using suite::Role;

static int opposite (int side)   { return side ^ 1; }   // 0<->1 (left/right), 2<->3 (top/bottom)

void LiquidField::update (const std::vector<Win>& windows)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastUpdate < 8.0) return;          // once per frame for all windows
    lastUpdate = now;

    links.clear();
    std::map<std::pair<const juce::Component*, const juce::Component*>, double> stillTouching;

    for (size_t i = 0; i < windows.size(); ++i)
        for (size_t j = i + 1; j < windows.size(); ++j)
        {
            auto* wa = windows[i].component;
            auto* wb = windows[j].component;
            if (wa == nullptr || wb == nullptr || ! wa->isShowing() || ! wb->isShowing()) continue;

            // everything is measured on the visible bodies: grouped windows sit body to body
            const auto A = wa->getScreenBounds().reduced (windows[i].margin);
            const auto B = wb->getScreenBounds().reduced (windows[j].margin);
            Link l;
            l.a = wa; l.b = wb;
            l.marginA = windows[i].margin; l.marginB = windows[j].margin;
            bool found = false;

            const juce::Range<int> vSpan (juce::jmax (A.getY(), B.getY()), juce::jmin (A.getBottom(), B.getBottom()));
            const juce::Range<int> hSpan (juce::jmax (A.getX(), B.getX()), juce::jmin (A.getRight(), B.getRight()));

            if (vSpan.getLength() > 12)
            {
                if (A.getRight() <= B.getX() + 2)      { l.sideA = 1; l.distance = B.getX() - A.getRight(); found = true; }
                else if (B.getRight() <= A.getX() + 2) { l.sideA = 0; l.distance = A.getX() - B.getRight(); found = true; }
                l.span = vSpan;
            }
            if (! found && hSpan.getLength() > 12)
            {
                if (A.getBottom() <= B.getY() + 2)      { l.sideA = 3; l.distance = B.getY() - A.getBottom(); found = true; }
                else if (B.getBottom() <= A.getY() + 2) { l.sideA = 2; l.distance = A.getY() - B.getBottom(); found = true; }
                l.span = hSpan;
            }
            if (! found || l.distance > reach) continue;
            l.distance = juce::jmax (0, l.distance);

            if (l.distance <= 1)
            {
                const auto key = std::make_pair (std::min<const juce::Component*> (wa, wb), std::max<const juce::Component*> (wa, wb));
                auto it = touchingSince.find (key);
                // already together when the plugin opened: no merge animation
                const auto start = it != touchingSince.end() ? it->second : (first ? now - 60000.0 : now);
                stillTouching[key] = start;
                l.touchStart = start;
                if (now - start > mergeMs) continue;      // merged: nothing to draw, the windows are one block
            }
            links.push_back (l);
        }

    touchingSince = std::move (stillTouching);
    first = false;
}

bool LiquidField::isAnimating (const juce::Component* w) const
{
    for (auto& l : links)
        if (l.a == w || l.b == w) return true;     // only approaching / merging links are kept
    return false;
}

bool LiquidField::touchesAnything (const juce::Component* w) const
{
    for (auto& l : links)
        if ((l.a == w || l.b == w) && l.distance <= 1) return true;
    return false;
}

//==============================================================================
void LiquidField::paint (juce::Graphics& g, const juce::Component& w, const suite::Theme& t) const
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto W = (float) w.getWidth(), H = (float) w.getHeight();
    const auto material = t[Role::chassis].brighter (t.isLightChassis() ? 0.02f : 0.12f);
    const auto rim = t[Role::accent];

    for (auto& l : links)
    {
        if (l.a != &w && l.b != &w) continue;
        const bool isA = l.a == &w;
        const auto side = isA ? l.sideA : opposite (l.sideA);
        const auto M = (float) (isA ? l.marginA : l.marginB);
        const bool vertical = side <= 1;            // the shared edge is vertical (left/right)

        const auto offset = vertical ? w.getScreenY() : w.getScreenX();
        const auto s0 = (float) (l.span.getStart() - offset), s1 = (float) (l.span.getEnd() - offset);
        const auto mid = (s0 + s1) * 0.5f, len = s1 - s0;

        // my body edge facing the neighbour, and the direction towards it
        const auto bodyEdge = side == 0 ? M : side == 1 ? W - M : side == 2 ? M : H - M;
        const auto out = (side == 0 || side == 2) ? -1.0f : 1.0f;
        auto pt = [&] (float along, float o) -> juce::Point<float>
        {
            const auto across = bodyEdge + out * o;
            return vertical ? juce::Point<float> (across, along) : juce::Point<float> (along, across);
        };

        if (l.distance > 1)
        {
            //==================================================================
            // two drops reaching for each other: the sides swell, and when they are close
            // the swellings meet halfway (a thin bridge that pulls the windows together)
            const auto k = std::pow (1.0f - (float) l.distance / (float) reach, 1.2f);
            const auto maxOut = M > 0.5f ? juce::jmin (M, (float) l.distance * 0.5f + 0.5f) : 0.0f;
            const auto height = maxOut * juce::jlimit (0.0f, 1.0f, k * 1.6f);
            const auto half = len * (0.18f + 0.34f * k) * 0.5f;
            const auto foot = half * 1.7f;

            if (M < 0.5f)
            {
                // no margin (mini bar): glow inside the edge instead
                juce::Path p;
                auto in = [&] (float along, float depth) { return pt (along, -depth); };
                const auto depth = 3.0f + 8.0f * k;
                p.startNewSubPath (in (mid - half, 0.0f));
                p.cubicTo (in (mid - half * 0.4f, 0.0f), in (mid - half * 0.5f, depth), in (mid, depth));
                p.cubicTo (in (mid + half * 0.5f, depth), in (mid + half * 0.4f, 0.0f), in (mid + half, 0.0f));
                p.closeSubPath();
                g.setColour (rim.withAlpha (0.15f + 0.4f * k));
                g.fillPath (p);
                continue;
            }

            juce::Path drop;
            drop.startNewSubPath (pt (mid - foot, -1.0f));
            drop.cubicTo (pt (mid - foot * 0.45f, -1.0f), pt (mid - half * 0.9f, height), pt (mid, height));
            drop.cubicTo (pt (mid + half * 0.9f, height), pt (mid + foot * 0.45f, -1.0f), pt (mid + foot, -1.0f));
            drop.closeSubPath();
            g.setGradientFill (juce::ColourGradient (material, pt (mid, 0.0f), material.brighter (0.25f), pt (mid, height + 1.0f), false));
            g.fillPath (drop);
            g.setColour (rim.withAlpha (0.25f + 0.55f * k));
            g.strokePath (drop, juce::PathStrokeType (1.2f));
            continue;
        }

        //======================================================================
        // just merged: like two drops coalescing, the liquid surges out at both ends of the
        // seam and rings down; a flash runs along the seam.  Then nothing: one block.
        const auto u = (float) juce::jlimit (0.0, 1.0, (now - l.touchStart) / mergeMs);
        // a smooth surge and ring-down: rises softly (no jump at the touch), sways twice and settles to exactly
        // nothing (|sin| made sharp kinks at each zero - the drop seemed to bounce)
        const float attack = juce::jlimit (0.0f, 1.0f, u / 0.16f);
        const auto ring = attack * attack * (3.0f - 2.0f * attack) * std::exp (-3.0f * u) * std::sqrt (1.0f - u)
                          * (0.72f + 0.28f * std::cos (juce::MathConstants<float>::twoPi * 2.0f * u));
        const auto bulge = juce::jmax (2.0f, M) * 1.1f * ring;
        const auto spread = juce::jmax (6.0f, M * 1.6f) * (0.6f + 0.4f * ring);

        g.setColour (rim.withAlpha (0.65f * (1.0f - u)));
        const auto a = pt (s0, 0.0f), b = pt (s1, 0.0f);
        g.drawLine ({ a, b }, 2.0f);

        for (int end = 0; end < 2; ++end)
        {
            const float along = end == 0 ? s0 : s1;
            const float dir = end == 0 ? -1.0f : 1.0f;            // out of the seam's end
            auto q = [&] (float acrossOffset, float alongOffset) -> juce::Point<float>
            {
                return vertical ? juce::Point<float> (bodyEdge + acrossOffset, along + dir * alongOffset)
                                : juce::Point<float> (along + dir * alongOffset, bodyEdge + acrossOffset);
            };
            juce::Path lens;
            lens.startNewSubPath (q (-spread, -1.0f));
            lens.cubicTo (q (-spread * 0.45f, -1.0f), q (-spread * 0.5f, bulge), q (0.0f, bulge));
            lens.cubicTo (q (spread * 0.5f, bulge), q (spread * 0.45f, -1.0f), q (spread, -1.0f));
            lens.closeSubPath();
            g.setColour (material);
            g.fillPath (lens);
            g.setColour (rim.withAlpha (0.7f * (1.0f - u)));
            g.strokePath (lens, juce::PathStrokeType (1.2f));
        }
    }
}

} // namespace visualhzr
