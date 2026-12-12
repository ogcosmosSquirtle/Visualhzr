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

            const auto A = wa->getScreenBounds(), B = wb->getScreenBounds();
            const auto bodyA = A.reduced (windows[i].margin), bodyB = B.reduced (windows[j].margin);
            Link l;
            l.a = wa; l.b = wb;
            l.marginA = windows[i].margin; l.marginB = windows[j].margin;
            bool found = false;

            // shared stretch measured on the visible bodies
            const juce::Range<int> vSpan (juce::jmax (bodyA.getY(), bodyB.getY()), juce::jmin (bodyA.getBottom(), bodyB.getBottom()));
            const juce::Range<int> hSpan (juce::jmax (bodyA.getX(), bodyB.getX()), juce::jmin (bodyA.getRight(), bodyB.getRight()));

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

            if (l.distance <= 2)
            {
                const auto key = std::make_pair (std::min<const juce::Component*> (wa, wb), std::max<const juce::Component*> (wa, wb));
                auto it = touchingSince.find (key);
                // already grouped when the plugin opened: no merge animation, just the bridge
                const auto start = it != touchingSince.end() ? it->second : (first ? now - 60000.0 : now);
                stillTouching[key] = start;
                l.touchStart = start;
            }
            links.push_back (l);
        }

    touchingSince = std::move (stillTouching);
    first = false;
}

bool LiquidField::isAnimating (const juce::Component* w) const
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (auto& l : links)
        if (l.a == w || l.b == w)
            if (l.distance > 2 || now - l.touchStart < mergeMs) return true;
    return false;
}

bool LiquidField::touchesAnything (const juce::Component* w) const
{
    for (auto& l : links)
        if ((l.a == w || l.b == w) && l.distance <= 2) return true;
    return false;
}

//==============================================================================
static float easeOutBack (float u)
{
    const float c1 = 1.9f, c3 = c1 + 1.0f;
    return 1.0f + c3 * std::pow (u - 1.0f, 3.0f) + c1 * std::pow (u - 1.0f, 2.0f);
}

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

        const auto edgePos = side == 0 ? 0.0f : side == 1 ? W : side == 2 ? 0.0f : H;   // window edge
        const auto inward  = (side == 0 || side == 2) ? 1.0f : -1.0f;
        // out = distance travelled from the BODY edge towards the neighbour (0 .. M)
        auto pt = [&] (float along, float out) -> juce::Point<float>
        {
            const auto across = edgePos + inward * (M - out);
            return vertical ? juce::Point<float> (across, along) : juce::Point<float> (along, across);
        };

        //======================================================================
        if (M < 1.0f)
        {
            // window without a margin (mini bar): glow inside the edge
            const auto k = l.distance > 2 ? std::pow (1.0f - (float) l.distance / (float) reach, 1.5f) : 0.5f;
            juce::Path p;
            auto in = [&] (float along, float depth) -> juce::Point<float>
            {
                const auto across = edgePos + inward * depth;
                return vertical ? juce::Point<float> (across, along) : juce::Point<float> (along, across);
            };
            const auto half = len * (0.3f + 0.4f * k) * 0.5f, depth = 3.0f + 8.0f * k;
            p.startNewSubPath (in (mid - half, 0.0f));
            p.cubicTo (in (mid - half * 0.4f, 0.0f), in (mid - half * 0.5f, depth), in (mid, depth));
            p.cubicTo (in (mid + half * 0.5f, depth), in (mid + half * 0.4f, 0.0f), in (mid + half, 0.0f));
            p.closeSubPath();
            g.setColour (rim.withAlpha (0.15f + 0.4f * k));
            g.fillPath (p);
            continue;
        }

        //======================================================================
        juce::Path liquid;
        float rimAlpha = 0.5f;

        if (l.distance > 2)
        {
            // drops reaching for each other: the side swells towards the neighbour
            const auto k = std::pow (1.0f - (float) l.distance / (float) reach, 1.3f);
            const auto height = M * 0.98f * k;
            const auto half = len * (0.22f + 0.4f * k) * 0.5f;
            const auto foot = half * 1.6f;
            liquid.startNewSubPath (pt (mid - foot, -1.0f));
            liquid.cubicTo (pt (mid - foot * 0.45f, -1.0f), pt (mid - half * 0.9f, height), pt (mid, height));
            liquid.cubicTo (pt (mid + half * 0.9f, height), pt (mid + foot * 0.45f, -1.0f), pt (mid + foot, -1.0f));
            liquid.closeSubPath();
            rimAlpha = 0.25f + 0.55f * k;
        }
        else
        {
            // touching: a liquid bridge from my body to the window boundary,
            // pinched at the boundary (meniscus); both halves meet exactly there
            const auto age = now - l.touchStart;
            float neck;    // bridge width at the boundary, fraction of the shared span
            float wobble = 0.0f;
            if (age < mergeMs)
            {
                const auto u = (float) (age / mergeMs);
                neck = juce::jlimit (0.05f, 1.0f, 0.08f + 0.82f * easeOutBack (juce::jmin (1.0f, u * 1.25f)));
                wobble = std::sin (u * 26.0f) * (1.0f - u) * 0.06f;
                rimAlpha = 0.85f - 0.4f * u;
            }
            else
            {
                neck = 0.9f;
                rimAlpha = 0.45f;
            }
            neck = juce::jlimit (0.05f, 1.0f, neck + wobble);

            const auto halfBase = juce::jmin (len * 0.5f, len * neck * 0.5f + M * 1.6f);   // wider where it leaves the body
            const auto halfNeck = len * neck * 0.5f;
            liquid.startNewSubPath (pt (mid - halfBase, -1.0f));
            liquid.cubicTo (pt (mid - halfBase + (halfBase - halfNeck) * 0.15f, M * 0.55f),
                            pt (mid - halfNeck, M * 0.7f), pt (mid - halfNeck, M + 0.5f));
            liquid.lineTo (pt (mid + halfNeck, M + 0.5f));
            liquid.cubicTo (pt (mid + halfNeck, M * 0.7f),
                            pt (mid + halfBase - (halfBase - halfNeck) * 0.15f, M * 0.55f), pt (mid + halfBase, -1.0f));
            liquid.closeSubPath();
        }

        // body material with a liquid sheen and a glowing rim
        const auto bodyEdge = pt (mid, 0.0f), boundary = pt (mid, M);
        g.setGradientFill (juce::ColourGradient (material, bodyEdge, material.brighter (0.25f), boundary, false));
        g.fillPath (liquid);
        g.setColour (rim.withAlpha (rimAlpha));
        g.strokePath (liquid, juce::PathStrokeType (1.3f));
        g.setColour (juce::Colours::white.withAlpha (0.18f * rimAlpha));
        const auto glint = juce::jmax (3.0f, len * 0.08f);
        g.fillEllipse ((vertical ? juce::Rectangle<float> (2.0f, glint) : juce::Rectangle<float> (glint, 2.0f)).withCentre (pt (mid - len * 0.12f, M * 0.45f)));
    }
}

} // namespace visualhzr
