#include "Liquid.h"

namespace visualhzr
{
using suite::Role;

static int opposite (int side)   { return side ^ 1; }   // 0<->1 (left/right), 2<->3 (top/bottom)

void LiquidField::update (const std::vector<juce::Component*>& windows)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastUpdate < 8.0) return;          // once per frame for all windows
    lastUpdate = now;

    links.clear();
    std::map<std::pair<const juce::Component*, const juce::Component*>, double> stillTouching;

    for (size_t i = 0; i < windows.size(); ++i)
        for (size_t j = i + 1; j < windows.size(); ++j)
        {
            auto* wa = windows[i];
            auto* wb = windows[j];
            if (wa == nullptr || wb == nullptr || ! wa->isShowing() || ! wb->isShowing()) continue;

            const auto A = wa->getScreenBounds(), B = wb->getScreenBounds();
            Link l;
            l.a = wa; l.b = wb;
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

            if (l.distance <= 2)
            {
                const auto key = std::make_pair (std::min<const juce::Component*> (wa, wb), std::max<const juce::Component*> (wa, wb));
                auto it = touchingSince.find (key);
                // already grouped when the plugin opened: no merge animation, just the seam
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

void LiquidField::paint (juce::Graphics& g, const juce::Component& w, const suite::Theme& t) const
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto c = t[Role::accent];
    const auto W = (float) w.getWidth(), H = (float) w.getHeight();

    for (auto& l : links)
    {
        if (l.a != &w && l.b != &w) continue;
        const auto side = (l.a == &w) ? l.sideA : opposite (l.sideA);
        const bool vertical = side <= 1;            // the shared edge is vertical (left/right)

        // span in local coordinates along the edge
        const auto offset = vertical ? w.getScreenY() : w.getScreenX();
        const auto s0 = (float) (l.span.getStart() - offset), s1 = (float) (l.span.getEnd() - offset);
        const auto mid = (s0 + s1) * 0.5f, len = s1 - s0;

        float depth = 0, widthFrac = 1, alpha = 0;
        bool seamOnly = false;
        if (l.distance > 2)
        {
            // drops reaching for each other: the closer, the bigger and brighter
            const auto k = std::pow (1.0f - (float) l.distance / (float) reach, 1.5f);
            depth = 3.0f + 10.0f * k;
            widthFrac = 0.3f + 0.45f * k;
            alpha = 0.10f + 0.50f * k;
        }
        else
        {
            const auto age = now - l.touchStart;
            if (age < mergeMs)
            {
                // the merge: the bridge swells, wobbles like water and settles
                const auto u = (float) (age / mergeMs);
                const auto swell = std::sin (juce::jmin (1.0f, u * 2.5f) * juce::MathConstants<float>::halfPi);
                const auto decay = std::exp (-3.2f * u);
                depth = 2.0f + 18.0f * swell * decay * (0.7f + 0.3f * std::cos (u * 17.0f));
                widthFrac = 0.75f + 0.25f * (1.0f - std::pow (1.0f - u, 3.0f));
                alpha = 0.3f + 0.55f * decay;
            }
            else
                seamOnly = true;
        }

        const auto edgePos = side == 0 ? 0.0f : side == 1 ? W : side == 2 ? 0.0f : H;
        const auto inward  = (side == 0 || side == 2) ? 1.0f : -1.0f;
        auto pt = [&] (float along, float in) -> juce::Point<float>
        {
            const auto across = edgePos + inward * in;
            return vertical ? juce::Point<float> (across, along) : juce::Point<float> (along, across);
        };

        if (seamOnly)
        {
            // grouped: a fine luminous seam on the shared edge
            g.setColour (c.withAlpha (0.35f));
            const auto a = pt (s0, 0.5f), b = pt (s1, 0.5f);
            g.drawLine ({ a, b }, 1.5f);
            continue;
        }

        const auto half = len * widthFrac * 0.5f;
        const auto a0 = mid - half, a1 = mid + half;

        // drop profile: flat at the ends, round in the middle
        juce::Path drop;
        drop.startNewSubPath (pt (a0, 0.0f));
        drop.cubicTo (pt (a0 + half * 0.35f, 0.0f), pt (mid - half * 0.55f, depth), pt (mid, depth));
        drop.cubicTo (pt (mid + half * 0.55f, depth), pt (a1 - half * 0.35f, 0.0f), pt (a1, 0.0f));
        drop.closeSubPath();

        const auto edgeP = pt (mid, 0.0f), tipP = pt (mid, depth + 6.0f);
        g.setGradientFill (juce::ColourGradient (c.withAlpha (alpha), edgeP, c.withAlpha (0.0f), tipP, false));
        g.fillPath (drop);
        g.setColour (c.withAlpha (juce::jmin (1.0f, alpha * 1.4f)));
        g.strokePath (drop, juce::PathStrokeType (1.2f));

        // specular glint: makes it read as liquid
        g.setColour (juce::Colours::white.withAlpha (0.35f * alpha));
        const auto glint = juce::jmax (2.0f, half * 0.25f);
        g.fillEllipse ((vertical ? juce::Rectangle<float> (2.0f, glint) : juce::Rectangle<float> (glint, 2.0f)).withCentre (pt (mid - half * 0.2f, depth * 0.55f)));
    }
}

} // namespace visualhzr
