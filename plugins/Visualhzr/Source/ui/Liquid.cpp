#include "Liquid.h"

namespace visualhzr
{
using suite::Role;

static int opposite (int side)   { return side ^ 1; }   // 0<->1 (left/right), 2<->3 (top/bottom)

void LiquidField::update (const std::vector<Win>& windows)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastUpdate < 8.0) return;          // once per frame for all windows
    const float dt = (float) juce::jlimit (0.0, 0.1, (now - lastUpdate) / 1000.0);
    lastUpdate = now;

    links.clear();
    std::map<Pair, double> stillTouching;
    std::map<Pair, Eased> stillEased;
    std::map<Pair, Pose> stillPoses;
    const bool held = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();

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
            const auto key = std::make_pair (std::min<const juce::Component*> (wa, wb), std::max<const juce::Component*> (wa, wb));

            // the drops reach out only while the two move relative to each other, or while one is being held
            // close to the other; left where they are, they draw back (drops that stayed covered the mini bar's
            // meters and kept both windows redrawing for nothing)
            Pose pose { A - A.getPosition(), B - A.getPosition() };
            if (const auto p = poses.find (key); p != poses.end())
            {
                const bool moved = p->second.a != pose.a || p->second.b != pose.b;
                pose.awake = p->second.awake;
                pose.changed = moved || (held && now - p->second.changed < restAfterMs) ? now : p->second.changed;
            }
            pose.awake = juce::jlimit (0.0f, 1.0f, pose.awake + (now - pose.changed < restAfterMs ? dt / 0.10f : -dt / 0.45f));
            stillPoses[key] = pose;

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
            if (l.distance > 1 && pose.awake <= 0.0f) continue;      // at rest: nothing to draw

            // the shape eases towards where the gap says it should be (a spring, not a jump: the magnet
            // can close the last pixels in one frame, the liquid still flows)
            {
                const float M = (float) juce::jmin (l.marginA, l.marginB);
                const float gap = (float) l.distance;
                float bulgeTarget = 0.0f, neckTarget = 0.0f;
                if (M > 0.5f)
                {
                    if (gap > 2.0f * M)
                    {
                        // each side swells towards the other, reaching the midline just as the gap is 2 margins
                        float a = juce::jlimit (0.0f, 1.0f, ((float) reach - gap) / ((float) reach - 2.0f * M));
                        a = a * a * (3.0f - 2.0f * a);
                        bulgeTarget = M * a;
                    }
                    else
                    {
                        // touching at the midline: a neck forms there and thickens as the gap closes
                        bulgeTarget = gap * 0.5f;
                        neckTarget = 0.85f * std::pow (juce::jlimit (0.0f, 1.0f, 1.0f - gap / (2.0f * M)), 0.6f);
                    }
                }
                Eased e = eased.count (key) ? eased[key] : Eased {};
                const float kb = 1.0f - std::exp (-dt / 0.05f), kn = 1.0f - std::exp (-dt / 0.07f);
                e.bulge += (bulgeTarget - e.bulge) * kb;
                // a neck only exists while the drops touch; it opens from nothing and closes quickly
                e.neck = gap <= 2.0f * M ? e.neck + (neckTarget - e.neck) * kn : 0.0f;
                if (gap <= 2.0f * M) e.bulge = gap * 0.5f;          // the halves always meet exactly at the midline
                stillEased[key] = e;
                // drawing back: the bridge thins and breaks first, then each drop sinks into its side
                l.awake = pose.awake * pose.awake * (3.0f - 2.0f * pose.awake);
                l.bulge = e.bulge * juce::jmin (1.0f, l.awake / 0.45f);
                l.neck  = e.neck  * juce::jmax (0.0f, (l.awake - 0.45f) / 0.55f);
                l.seed = (float) ((reinterpret_cast<uintptr_t> (key.first) >> 4) % 97) * 0.37f;
            }

            if (l.distance <= 1)
            {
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
    eased = std::move (stillEased);
    poses = std::move (stillPoses);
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
            // two drops reaching for each other.  Each window draws its own half, up to the midline of the
            // gap: a rounded swelling while apart; once they touch, a neck at the midline (both halves
            // meet there with the same width and an upright tangent, so the bridge reads as one piece)
            // that thickens as the gap closes - like two drops joining.  Eased frame to frame, with a slight
            // living wobble, a glossy streak and a rim on the outside only
            const float p = juce::jlimit (0.0f, 1.0f, 1.0f - (float) l.distance / (float) reach);
            const float wob = 1.0f + 0.05f * std::sin ((float) (now * 0.011) + l.seed) * (1.0f - 0.6f * l.neck);
            // half-width where it leaves my edge: a drop, not a bracket along the whole side
            const float foot = juce::jlimit (6.0f, juce::jmax (6.0f, len * 0.35f), M * (1.5f + 2.3f * p));

            if (M < 0.5f)
            {
                // no margin (mini bar): glow inside the edge instead
                juce::Path p2;
                auto in = [&] (float along, float depth) { return pt (along, -depth); };
                const auto depth = (3.0f + 8.0f * p) * l.awake;
                p2.startNewSubPath (in (mid - foot, 0.0f));
                p2.cubicTo (in (mid - foot * 0.4f, 0.0f), in (mid - foot * 0.5f, depth), in (mid, depth));
                p2.cubicTo (in (mid + foot * 0.5f, depth), in (mid + foot * 0.4f, 0.0f), in (mid + foot, 0.0f));
                p2.closeSubPath();
                g.setColour (rim.withAlpha ((0.15f + 0.4f * p) * l.awake));
                g.fillPath (p2);
                continue;
            }

            const float h = juce::jmax (0.0f, l.bulge) * (l.neck > 0.0f ? 1.0f : wob);
            if (h < 0.3f) continue;
            const float fade = juce::jmin (1.0f, l.awake / 0.45f);    // light and rim go out as the drop sinks back
            const float skirt = foot * 1.55f;                         // where the swelling blends into my edge
            juce::Path shape, flanks;
            if (l.neck <= 0.001f)
            {
                // a drop: soft shoulders, a round top
                shape.startNewSubPath (pt (mid - skirt, -1.0f));
                shape.cubicTo (pt (mid - foot * 0.55f, -1.0f), pt (mid - foot * 0.95f, h), pt (mid, h));
                shape.cubicTo (pt (mid + foot * 0.95f, h), pt (mid + foot * 0.55f, -1.0f), pt (mid + skirt, -1.0f));
                flanks = shape;
                shape.closeSubPath();
            }
            else
            {
                // the bridge: concave flanks from my edge to the neck at the midline (upright there)
                const float wn = juce::jmax (0.8f, foot * l.neck * wob);
                const float half = h;
                shape.startNewSubPath (pt (mid - skirt, -1.0f));
                shape.cubicTo (pt (mid - foot * 0.5f, -1.0f), pt (mid - wn, half * 0.35f), pt (mid - wn, half + 0.5f));
                shape.lineTo (pt (mid + wn, half + 0.5f));
                shape.cubicTo (pt (mid + wn, half * 0.35f), pt (mid + foot * 0.5f, -1.0f), pt (mid + skirt, -1.0f));
                shape.closeSubPath();
                flanks.startNewSubPath (pt (mid - skirt, -1.0f));
                flanks.cubicTo (pt (mid - foot * 0.5f, -1.0f), pt (mid - wn, half * 0.35f), pt (mid - wn, half + 0.5f));
                flanks.startNewSubPath (pt (mid + wn, half + 0.5f));
                flanks.cubicTo (pt (mid + wn, half * 0.35f), pt (mid + foot * 0.5f, -1.0f), pt (mid + skirt, -1.0f));
            }
            // the liquid: the panel's material, a little lighter towards the tip / the neck
            g.setGradientFill (juce::ColourGradient (material, pt (mid, 0.0f), material.brighter (0.3f), pt (mid, h + 1.0f), false));
            g.fillPath (shape);
            // light inside it: a soft glow of the accent near the tip / along the neck
            {
                const auto glowAt = pt (mid, h * 0.7f);
                const float gr = juce::jmax (3.0f, (l.neck > 0.001f ? foot * (0.4f + 0.5f * l.neck) : foot * 0.6f));
                g.setGradientFill (juce::ColourGradient (rim.withAlpha ((0.10f + 0.18f * p) * fade), glowAt, rim.withAlpha (0.0f), glowAt.translated (gr, 0.0f), true));
                g.fillPath (shape);
            }
            // the rim, strongest while the drops reach for each other, fading as the bridge fills in
            g.setColour (rim.withAlpha ((0.3f + 0.5f * p) * (1.0f - 0.75f * l.neck) * fade));
            g.strokePath (flanks, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
