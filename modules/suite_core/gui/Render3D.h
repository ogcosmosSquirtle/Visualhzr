#pragma once

/*
    A tiny software 3D helper for theme scenes: vectors, a pinhole camera and
    flat-shaded triangles drawn back to front (painter's algorithm) with
    juce::Graphics.  Enough for low-poly landscapes, terrains and wireframe
    objects behind the meters; no GPU needed, works in every host.
*/
namespace suite::r3d
{

struct V3
{
    float x = 0, y = 0, z = 0;

    V3 operator+ (V3 o) const noexcept    { return { x + o.x, y + o.y, z + o.z }; }
    V3 operator- (V3 o) const noexcept    { return { x - o.x, y - o.y, z - o.z }; }
    V3 operator* (float s) const noexcept { return { x * s, y * s, z * s }; }
    float dot (V3 o) const noexcept       { return x * o.x + y * o.y + z * o.z; }
    V3 cross (V3 o) const noexcept        { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
    float length() const noexcept         { return std::sqrt (dot (*this)); }
    V3 normalized() const noexcept        { const auto l = length(); return l > 1.0e-9f ? *this * (1.0f / l) : V3 {}; }

    V3 rotatedY (float a) const noexcept  { const auto c = std::cos (a), s = std::sin (a); return { c * x + s * z, y, -s * x + c * z }; }
    V3 rotatedX (float a) const noexcept  { const auto c = std::cos (a), s = std::sin (a); return { x, c * y - s * z, s * y + c * z }; }
    V3 rotatedZ (float a) const noexcept  { const auto c = std::cos (a), s = std::sin (a); return { c * x - s * y, s * x + c * y, z }; }
};

/** Pinhole camera looking down +z, tilted by `pitch` (negative = looking down). */
struct Camera
{
    V3 eye { 0.0f, 2.0f, 0.0f };
    float yaw = 0.0f, pitch = 0.0f;
    float focal = 1.0f;                   // relative to half the viewport width
    juce::Rectangle<float> view;
    float horizon = 0.5f;                 // where the optical centre sits (0 top .. 1 bottom)

    V3 toView (V3 p) const noexcept
    {
        p = p - eye;
        p = p.rotatedY (-yaw);
        return p.rotatedX (-pitch);
    }

    bool project (V3 world, juce::Point<float>& out, float& depth) const noexcept
    {
        const auto v = toView (world);
        if (v.z < 0.05f) return false;
        const auto f = focal * view.getWidth() * 0.5f;
        out = { view.getCentreX() + v.x / v.z * f, view.getY() + view.getHeight() * horizon - v.y / v.z * f };
        depth = v.z;
        return true;
    }
};

struct Tri { V3 a, b, c; juce::Colour colour; };

struct Light
{
    V3 direction { -0.4f, 0.8f, -0.3f };   // towards the light
    float ambient = 0.35f;
    juce::Colour fog;
    float fogNear = 1.0e9f, fogFar = 2.0e9f;
};

/** Flat-shaded triangles, back to front.  Optional thin edges (wireframe over the fill). */
inline void drawTriangles (juce::Graphics& g, const Camera& cam, const std::vector<Tri>& tris, const Light& light,
                           juce::Colour edge = {}, float edgeWidth = 0.0f, bool edgesInOnePass = false)
{
    struct Item { float depth; juce::Point<float> p[3]; juce::Colour c; };
    std::vector<Item> items;
    items.reserve (tris.size());
    const auto L = light.direction.normalized();

    for (const auto& t : tris)
    {
        Item it;
        float d0, d1, d2;
        if (! cam.project (t.a, it.p[0], d0) || ! cam.project (t.b, it.p[1], d1) || ! cam.project (t.c, it.p[2], d2))
            continue;
        const auto n = (t.b - t.a).cross (t.c - t.a).normalized();
        const auto diffuse = std::abs (n.dot (L));
        const auto shade = light.ambient + (1.0f - light.ambient) * diffuse;
        auto col = juce::Colour::fromFloatRGBA (juce::jmin (1.0f, t.colour.getFloatRed() * shade),
                                                juce::jmin (1.0f, t.colour.getFloatGreen() * shade),
                                                juce::jmin (1.0f, t.colour.getFloatBlue() * shade), t.colour.getFloatAlpha());
        it.depth = (d0 + d1 + d2) / 3.0f;
        if (it.depth > light.fogNear)
            col = col.interpolatedWith (light.fog, juce::jlimit (0.0f, 1.0f, (it.depth - light.fogNear) / (light.fogFar - light.fogNear)));
        it.c = col;
        items.push_back (it);
    }

    std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.depth > b.depth; });
    juce::Path p, e;
    juce::Colour pathColour;
    for (const auto& it : items)
    {
        // each triangle grown by ~0.35 px around its centre hides the seams between neighbours
        // (as a same-colour hairline would, without the cost of stroking every triangle)
        const auto c = (it.p[0] + it.p[1] + it.p[2]) / 3.0f;
        juce::Point<float> q[3];
        for (int k = 0; k < 3; ++k)
        {
            const auto d = it.p[k] - c;
            const float len = std::sqrt (d.x * d.x + d.y * d.y);
            q[k] = len > 0.01f ? it.p[k] + d * (0.35f / len) : it.p[k];
        }
        // consecutive triangles of one colour (the two halves of a face, which sort next to each other)
        // are filled together: one fill instead of two, and no doubled overlap on see-through faces
        if (! p.isEmpty() && it.c != pathColour)
        {
            g.setColour (pathColour);
            g.fillPath (p);
            p.clear();
        }
        p.addTriangle (q[0], q[1], q[2]);
        pathColour = it.c;
        if (edgeWidth > 0.0f)
        {
            // the three edges as thin quads, filled once (no stroker, no joints); with edgesInOnePass
            // they are gathered and drawn after every fill, in a single pass (for see-through shapes,
            // where the order does not show: one fill instead of one per triangle)
            if (! edgesInOnePass) e.clear();
            e.addLineSegment ({ it.p[0], it.p[1] }, edgeWidth);
            e.addLineSegment ({ it.p[1], it.p[2] }, edgeWidth);
            e.addLineSegment ({ it.p[2], it.p[0] }, edgeWidth);
            if (! edgesInOnePass)
            {
                g.setColour (pathColour);               // the face first, then its own edges over it
                g.fillPath (p);
                p.clear();
                g.setColour (edge);
                g.fillPath (e);
            }
        }
    }
    if (! p.isEmpty())
    {
        g.setColour (pathColour);
        g.fillPath (p);
    }
    if (edgesInOnePass && ! e.isEmpty())
    {
        g.setColour (edge);
        g.fillPath (e);
    }
}

/** The 12 vertices / 30 edges of an icosahedron (unit radius). */
inline const std::vector<V3>& icosahedron()
{
    static const std::vector<V3> v = []
    {
        const float p = (1.0f + std::sqrt (5.0f)) * 0.5f;
        std::vector<V3> r { { -1, p, 0 }, { 1, p, 0 }, { -1, -p, 0 }, { 1, -p, 0 }, { 0, -1, p }, { 0, 1, p },
                            { 0, -1, -p }, { 0, 1, -p }, { p, 0, -1 }, { p, 0, 1 }, { -p, 0, -1 }, { -p, 0, 1 } };
        for (auto& x : r) x = x.normalized();
        return r;
    }();
    return v;
}

inline std::vector<std::pair<int, int>> edgesOf (const std::vector<V3>& verts, float maxLen)
{
    std::vector<std::pair<int, int>> e;
    for (int i = 0; i < (int) verts.size(); ++i)
        for (int j = i + 1; j < (int) verts.size(); ++j)
            if ((verts[(size_t) i] - verts[(size_t) j]).length() < maxLen) e.push_back ({ i, j });
    return e;
}

} // namespace suite::r3d
