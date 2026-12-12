namespace suite
{

Textures::Textures()
{
    juce::Random rnd (0x5eed);

    grain = juce::Image (juce::Image::ARGB, 128, 128, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData bd (grain, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
            {
                const auto v = rnd.nextFloat() * 2.0f - 1.0f;
                const auto a = (juce::uint8) (std::pow (std::abs (v), 2.2f) * 70.0f);
                bd.setPixelColour (x, y, (v > 0 ? juce::Colours::white : juce::Colours::black).withAlpha (a));
            }
    }

    scratches = juce::Image (juce::Image::ARGB, 512, 512, true, juce::SoftwareImageType());
    {
        juce::Graphics g (scratches);
        for (int i = 0; i < 70; ++i)
        {
            const auto x = rnd.nextFloat() * 512.0f, y = rnd.nextFloat() * 512.0f;
            const auto len = 10.0f + rnd.nextFloat() * 120.0f;
            const auto ang = -0.6f + rnd.nextFloat() * 0.35f + (rnd.nextBool() ? 0.0f : juce::MathConstants<float>::pi * 0.5f);
            g.setColour (juce::Colours::white.withAlpha (0.03f + rnd.nextFloat() * 0.07f));
            g.drawLine (x, y, x + std::cos (ang) * len, y + std::sin (ang) * len, 0.6f + rnd.nextFloat() * 0.5f);
        }
        for (int i = 0; i < 220; ++i)   // dust
        {
            const auto x = rnd.nextFloat() * 512.0f, y = rnd.nextFloat() * 512.0f, s = 0.6f + rnd.nextFloat() * 1.6f;
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.05f + rnd.nextFloat() * 0.12f));
            g.fillEllipse (x, y, s, s);
        }
        for (int i = 0; i < 6; ++i)     // smudges
        {
            const auto x = rnd.nextFloat() * 512.0f, y = rnd.nextFloat() * 512.0f, s = 40.0f + rnd.nextFloat() * 120.0f;
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.025f), x, y, juce::Colours::transparentWhite, x + s * 0.5f, y, true));
            g.fillEllipse (x - s * 0.5f, y - s * 0.5f, s, s);
        }
    }

    brushed = juce::Image (juce::Image::ARGB, 512, 96, true, juce::SoftwareImageType());
    {
        juce::Graphics g (brushed);
        for (int i = 0; i < 900; ++i)
        {
            const auto y = rnd.nextFloat() * 96.0f, x = rnd.nextFloat() * 512.0f, len = 30.0f + rnd.nextFloat() * 260.0f;
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.02f + rnd.nextFloat() * 0.05f));
            g.fillRect (x, y, len, 0.6f + rnd.nextFloat() * 0.5f);
            if (x + len > 512.0f) g.fillRect (x - 512.0f, y, len, 0.8f);   // seamless tile
        }
    }

    // printed comic paper: a fine regular dot screen (tiles seamlessly)
    halftone = juce::Image (juce::Image::ARGB, 24, 24, true, juce::SoftwareImageType());
    {
        juce::Graphics g (halftone);
        g.setColour (juce::Colours::black.withAlpha (0.10f));
        for (auto c : { juce::Point<float> (6.0f, 6.0f), juce::Point<float> (18.0f, 18.0f) })
            g.fillEllipse (c.x - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
    }

    // wooden planks: grain lines, a few knots, dark joints between boards (tiles vertically)
    wood = juce::Image (juce::Image::ARGB, 512, 192, true, juce::SoftwareImageType());
    {
        juce::Graphics g (wood);
        const float plankH = 48.0f;
        for (int p = 0; p < 4; ++p)
        {
            const float y0 = (float) p * plankH;
            for (int i = 0; i < 26; ++i)
            {
                const float y = y0 + 3.0f + rnd.nextFloat() * (plankH - 6.0f);
                juce::Path grainLine;
                grainLine.startNewSubPath (0.0f, y);
                for (float x = 0.0f; x <= 512.0f; x += 32.0f)
                    grainLine.lineTo (x, y + std::sin (x * 0.012f + (float) i) * 2.2f * rnd.nextFloat());
                g.setColour ((rnd.nextBool() ? juce::Colours::black : juce::Colours::white).withAlpha (0.04f + rnd.nextFloat() * 0.06f));
                g.strokePath (grainLine, juce::PathStrokeType (0.6f + rnd.nextFloat() * 0.9f));
            }
            for (int k = 0; k < 2; ++k)
            {
                const float kx = rnd.nextFloat() * 480.0f + 16.0f, ky = y0 + 10.0f + rnd.nextFloat() * (plankH - 20.0f);
                for (int ring = 0; ring < 4; ++ring)
                {
                    g.setColour (juce::Colours::black.withAlpha (0.10f - (float) ring * 0.02f));
                    g.drawEllipse (kx - 4.0f - (float) ring * 3.0f, ky - 2.0f - (float) ring * 1.6f, 8.0f + (float) ring * 6.0f, 4.0f + (float) ring * 3.2f, 0.8f);
                }
            }
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (0.0f, y0 + plankH - 1.5f, 512.0f, 1.5f);
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRect (0.0f, y0, 512.0f, 1.0f);
            // board ends
            const float cut = 60.0f + rnd.nextFloat() * 380.0f;
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            g.fillRect (cut, y0, 1.5f, plankH);
        }
    }
}

namespace draw
{

juce::Path shape (juce::Rectangle<float> r, const Theme& t, float extraInset)
{
    r = r.reduced (extraInset);
    juce::Path p;
    if (t.chamfer > 0.5f)
    {
        const auto c  = juce::jmin (t.chamfer, juce::jmin (r.getWidth(), r.getHeight()) * 0.3f);
        const auto c2 = c * 0.35f;
        p.startNewSubPath (r.getX() + c, r.getY());
        p.lineTo (r.getRight() - c2, r.getY());
        p.lineTo (r.getRight(), r.getY() + c2);
        p.lineTo (r.getRight(), r.getBottom() - c);
        p.lineTo (r.getRight() - c, r.getBottom());
        p.lineTo (r.getX() + c2, r.getBottom());
        p.lineTo (r.getX(), r.getBottom() - c2);
        p.lineTo (r.getX(), r.getY() + c);
        p.closeSubPath();
    }
    else
        p.addRoundedRectangle (r, juce::jmax (0.0f, t.cornerRadius - extraInset));
    return p;
}

void grime (juce::Graphics& g, juce::Rectangle<float> r, const Theme&, float amount)
{
    if (amount < 0.01f) return;
    juce::SharedResourcePointer<Textures> tex;
    g.setTiledImageFill (tex->grain, 0, 0, juce::jlimit (0.0f, 1.0f, amount * 0.9f));
    g.fillRect (r);
    g.setTiledImageFill (tex->scratches, 0, 0, juce::jlimit (0.0f, 1.0f, amount));
    g.fillRect (r);
}

void surface (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool isCard)
{
    switch (t.face)
    {
        case Theme::brushedFace:
        {
            juce::SharedResourcePointer<Textures> tex;
            g.setTiledImageFill (tex->brushed, 0, 0, isCard ? 0.8f : 1.0f);
            g.fillRect (r);
            // machined edge highlight
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRect (r.withHeight (1.0f));
            break;
        }
        case Theme::glossyFace:
        {
            // plastic: a bright reflection band over the top half, a soft dark bottom
            juce::ColourGradient refl (juce::Colours::white.withAlpha (isCard ? 0.09f : 0.06f), r.getX(), r.getY(),
                                       juce::Colours::white.withAlpha (0.0f), r.getX(), r.getY() + r.getHeight() * 0.48f, false);
            g.setGradientFill (refl);
            g.fillRect (r.withHeight (r.getHeight() * 0.48f));
            g.setColour (juce::Colours::white.withAlpha (isCard ? 0.10f : 0.05f));
            g.fillRect (r.getX(), r.getY() + 1.0f, r.getWidth(), 1.0f);
            break;
        }
        case Theme::frostedFace:
        {
            // frosted glass lit from behind by the accent colour
            const auto glowC = t[Role::accent];
            juce::ColourGradient a (glowC.withAlpha (isCard ? 0.10f : 0.13f), r.getX() + r.getWidth() * 0.2f, r.getY() + r.getHeight() * 0.1f,
                                    glowC.withAlpha (0.0f), r.getX() + r.getWidth() * 0.75f, r.getBottom(), true);
            g.setGradientFill (a);
            g.fillRect (r);
            juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.05f), r.getX(), r.getY(),
                                        juce::Colours::white.withAlpha (0.0f), r.getX() + r.getWidth() * 0.4f, r.getY() + r.getHeight() * 0.6f, false);
            g.setGradientFill (sheen);
            g.fillRect (r);
            break;
        }
        case Theme::comicFace:
        {
            juce::SharedResourcePointer<Textures> tex;
            g.setTiledImageFill (tex->halftone, 0, 0, isCard ? 0.9f : 1.0f);
            g.fillRect (r);
            break;
        }
        case Theme::woodFace:
        {
            juce::SharedResourcePointer<Textures> tex;
            g.setTiledImageFill (tex->wood, 0, 0, 1.0f);
            g.fillRect (r);
            break;
        }
        default: break;
    }
}

void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto base = t[Role::chassis];
    const bool light = t.isLightChassis();
    juce::ColourGradient grad (base.brighter (light ? 0.04f : 0.10f), r.getX(), r.getY(),
                               base.darker   (light ? 0.06f : 0.25f), r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (r);
    surface (g, r, t, false);
    grime (g, r, t, t.grit * (light ? 0.5f : 0.75f));
}

juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto edge  = t[Role::chassisEdge];
    const bool light = t.isLightChassis();

    // recess: darker lip at the top, lighter lip at the bottom (engraved look)
    g.setColour (light ? edge.darker (0.25f) : juce::Colours::black.withAlpha (0.6f));
    g.fillPath (shape (r, t));
    g.setColour (light ? juce::Colours::white.withAlpha (0.55f) : edge.withAlpha (0.7f));
    g.fillPath (shape (r.withTrimmedTop (1.5f), t));

    auto inner = r.reduced (1.5f);
    const auto innerShape = shape (inner, t);
    g.setColour (t[Role::screen]);
    g.fillPath (innerShape);

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (innerShape);

        // vignette: centre slightly lifted, corners sink
        juce::ColourGradient vignette (t[Role::screen].brighter (0.22f).withAlpha (0.35f), inner.getCentreX(), inner.getCentreY(),
                                       juce::Colours::black.withAlpha (0.4f), inner.getX(), inner.getY(), true);
        g.setGradientFill (vignette);
        g.fillRect (inner);
        grime (g, inner, t, t.grit * 0.55f);
    }

    if (t.face == Theme::comicFace)
    {
        g.setColour (juce::Colour (0xff111111));
        g.strokePath (shape (r.reduced (0.5f), t), juce::PathStrokeType (3.0f));
    }

    if (t.hud)
    {
        const auto hudCol = t[Role::screenText].withAlpha (0.3f);
        brackets (g, inner.reduced (5.0f), hudCol, 9.0f, 1.0f);
        // tick ruler along the bottom edge
        g.setColour (hudCol.withMultipliedAlpha (0.6f));
        const auto tickArea = inner.reduced (inner.getWidth() * 0.25f, 0.0f);
        for (int i = 0; i <= 20; ++i)
        {
            const auto x = tickArea.getX() + tickArea.getWidth() * (float) i / 20.0f;
            const auto h = (i % 5 == 0) ? 4.0f : 2.0f;
            g.fillRect (x, inner.getBottom() - 3.0f - h, 1.0f, h);
        }
    }

    return inner;
}

void screenOverlay (juce::Graphics& g, juce::Rectangle<float> inner, const Theme& t)
{
    if (t.scanlines)
    {
        g.setColour (juce::Colours::black.withAlpha (0.2f));
        for (auto y = inner.getY(); y < inner.getBottom(); y += 3.0f)
            g.fillRect (inner.getX(), y, inner.getWidth(), 1.0f);
    }

    // glass reflection across the top
    juce::ColourGradient glass (juce::Colours::white.withAlpha (0.045f), inner.getX(), inner.getY(),
                                juce::Colours::transparentWhite, inner.getX(), inner.getY() + inner.getHeight() * 0.45f, false);
    g.setGradientFill (glass);
    g.fillPath (shape (inner, t));
}

void beam (juce::Graphics& g, const juce::Path& p, juce::Colour c, const Theme& t, float widthScale)
{
    const auto w = t.beamWidth * widthScale;

    // two passes (halo + core) with cheap joints: most of the look, a fraction of the cost
    if (t.glow > 0.01f)
    {
        g.setColour (c.withMultipliedAlpha (0.13f * t.glow));
        g.strokePath (p, juce::PathStrokeType (w * 4.2f, juce::PathStrokeType::beveled, juce::PathStrokeType::butt));
    }

    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::beveled, juce::PathStrokeType::rounded));
}

void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (labelFont (height, bold));
    g.drawText (text.toUpperCase(), r, j, false);
}

void glitchText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
                 const juce::Font& f, juce::Justification j, float amount)
{
    g.setFont (f);
    if (amount > 0.01f)
    {
        g.setColour (juce::Colour (0xff00e5ff).withAlpha (0.45f * amount));
        g.drawText (text, r.translated (-1.2f, 0.0f), j, false);
        g.setColour (juce::Colour (0xffff2a4d).withAlpha (0.45f * amount));
        g.drawText (text, r.translated (1.2f, 0.4f), j, false);
    }
    g.setColour (c);
    g.drawText (text, r, j, false);
}

void led (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour c, bool on, const Theme& t)
{
    const auto r = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre);
    if (on)
    {
        if (t.glow > 0.01f)
        {
            g.setColour (c.withAlpha (0.25f * t.glow));
            g.fillEllipse (r.expanded (radius * 1.2f));
        }
        g.setColour (c);
        g.fillEllipse (r);
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.fillEllipse (r.reduced (radius * 0.55f).translated (-radius * 0.2f, -radius * 0.2f));
    }
    else
    {
        g.setColour (c.withAlpha (0.18f));
        g.fillEllipse (r);
        g.setColour (t[Role::chassisEdge]);
        g.drawEllipse (r, 0.8f);
    }
}

void card (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool highlighted, juce::Colour highlight)
{
    const bool light = t.isLightChassis();
    const auto base  = t[Role::chassis];

    if (t.face == Theme::comicFace)
    {
        // comic panel: paper, heavy ink border and a hard offset shadow
        const auto ink = juce::Colour (0xff111111);
        const auto inner = r.withTrimmedRight (3.0f).withTrimmedBottom (3.0f);
        g.setColour (ink);
        g.fillRect (inner.translated (3.0f, 3.0f));
        g.setColour (base.brighter (0.04f));
        g.fillRect (inner);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (inner.toNearestInt());
            surface (g, inner, t, true);
        }
        g.setColour (highlighted ? highlight : ink);
        g.drawRect (inner, highlighted ? 3.0f : 2.2f);
        return;
    }

    const auto body  = shape (r, t);

    g.setColour (light ? base.brighter (0.06f) : base.brighter (0.07f));
    g.fillPath (body);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (body);
        surface (g, r, t, true);
        grime (g, r, t, t.grit * 0.7f);
    }

    g.setColour (highlighted ? highlight : t[Role::chassisEdge]);
    g.strokePath (shape (r, t, 0.5f), juce::PathStrokeType (highlighted ? 1.6f : 1.0f));

    if (t.hud)
        brackets (g, r.reduced (3.0f), (highlighted ? highlight : t[Role::labelDim]).withMultipliedAlpha (0.55f), 5.0f, 1.0f);

    if (t.face == Theme::woodFace && r.getWidth() > 40.0f && r.getHeight() > 30.0f)
        for (auto c : { r.getTopLeft().translated (6.0f, 6.0f), r.getTopRight().translated (-6.0f, 6.0f),
                        r.getBottomLeft().translated (6.0f, -6.0f), r.getBottomRight().translated (-6.0f, -6.0f) })
        {
            // nail heads
            g.setColour (juce::Colour (0xff2a241e));
            g.fillEllipse (c.x - 2.4f, c.y - 2.4f, 4.8f, 4.8f);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillEllipse (c.x - 1.4f, c.y - 1.6f, 1.6f, 1.4f);
        }
}

void CardCache::draw (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, const juce::Component& owner)
{
    const auto scale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (&owner));
    if (! image.isValid() || r != lastRect || ! juce::exactlyEqual (scale, lastScale))
    {
        lastRect = r;
        lastScale = scale;
        image = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (r.getRight() * scale)),
                             juce::jmax (1, juce::roundToInt (r.getBottom() * scale)), true);
        juce::Graphics ig (image);
        ig.addTransform (juce::AffineTransform::scale (scale));
        card (ig, r, t);
    }
    g.drawImage (image, juce::Rectangle<float> (0.0f, 0.0f, (float) image.getWidth() / scale, (float) image.getHeight() / scale));
}

void brackets (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float len, float th)
{
    g.setColour (c);
    const auto x0 = r.getX(), y0 = r.getY(), x1 = r.getRight(), y1 = r.getBottom();
    g.fillRect (x0, y0, len, th);           g.fillRect (x0, y0, th, len);
    g.fillRect (x1 - len, y0, len, th);     g.fillRect (x1 - th, y0, th, len);
    g.fillRect (x0, y1 - th, len, th);      g.fillRect (x0, y1 - len, th, len);
    g.fillRect (x1 - len, y1 - th, len, th); g.fillRect (x1 - th, y1 - len, th, len);
}

void hazard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float spacing)
{
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (r.toNearestInt());
    juce::Path p;
    for (auto x = r.getX() - r.getHeight(); x < r.getRight(); x += spacing * 2.0f)
    {
        p.startNewSubPath (x, r.getBottom());
        p.lineTo (x + r.getHeight(), r.getY());
        p.lineTo (x + r.getHeight() + spacing, r.getY());
        p.lineTo (x + spacing, r.getBottom());
        p.closeSubPath();
    }
    g.setColour (c);
    g.fillPath (p);
}

//==============================================================================
bool segmentCanShow (const juce::String& text)
{
    return text.containsOnly ("0123456789-+.: ");
}

float segmentText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
                   juce::Justification j, float ghostAlpha)
{
    if (! segmentCanShow (text))
    {
        g.setColour (c);
        g.setFont (mono (r.getHeight(), true));
        g.drawText (text, r, j, false);
        return textWidth (mono (r.getHeight(), true), text);
    }

    const auto h = r.getHeight();
    const auto cw = h * 0.56f, gap = h * 0.12f, th = juce::jmax (1.5f, h * 0.11f), slant = h * 0.08f;
    auto advance = [&] (juce::juce_wchar ch) { return (ch == '.' || ch == ':') ? th * 1.8f : cw + gap; };

    float total = 0.0f;
    for (auto ch : text) total += advance (ch);

    float x = r.getX();
    if (j.testFlags (juce::Justification::right)) x = r.getRight() - total;
    else if (j.testFlags (juce::Justification::horizontallyCentred)) x = r.getCentreX() - total * 0.5f;
    const auto y0 = r.getY();

    // segment polygons a..g (classic hexagonal bars), slanted like an LCD
    auto seg = [&] (float x0, int index) -> juce::Path
    {
        const auto w = cw, half = h * 0.5f, e = th * 0.5f;
        juce::Point<float> p1, p2;
        bool horizontal = true;
        switch (index)
        {
            case 0: p1 = { x0 + e, y0 + e };        p2 = { x0 + w - e, y0 + e };        break;             // a
            case 1: p1 = { x0 + w - e, y0 + e };    p2 = { x0 + w - e, y0 + half };     horizontal = false; break; // b
            case 2: p1 = { x0 + w - e, y0 + half }; p2 = { x0 + w - e, y0 + h - e };    horizontal = false; break; // c
            case 3: p1 = { x0 + e, y0 + h - e };    p2 = { x0 + w - e, y0 + h - e };    break;             // d
            case 4: p1 = { x0 + e, y0 + half };     p2 = { x0 + e, y0 + h - e };        horizontal = false; break; // e
            case 5: p1 = { x0 + e, y0 + e };        p2 = { x0 + e, y0 + half };         horizontal = false; break; // f
            default: p1 = { x0 + e, y0 + half };    p2 = { x0 + w - e, y0 + half };     break;             // g
        }
        const auto inset = e * 1.15f;
        juce::Path p;
        if (horizontal)
        {
            p.startNewSubPath (p1.x + inset - e, p1.y); p.lineTo (p1.x + inset, p1.y - e); p.lineTo (p2.x - inset, p2.y - e);
            p.lineTo (p2.x - inset + e, p2.y); p.lineTo (p2.x - inset, p2.y + e); p.lineTo (p1.x + inset, p1.y + e);
        }
        else
        {
            p.startNewSubPath (p1.x, p1.y + inset - e); p.lineTo (p1.x + e, p1.y + inset); p.lineTo (p2.x + e, p2.y - inset);
            p.lineTo (p2.x, p2.y - inset + e); p.lineTo (p2.x - e, p2.y - inset); p.lineTo (p1.x - e, p1.y + inset);
        }
        p.closeSubPath();
        // slant: shear around the vertical centre
        p.applyTransform (juce::AffineTransform::shear (-slant / h, 0.0f).translated (slant * (y0 + h) / h, 0.0f));
        return p;
    };

    static const juce::uint8 masks[] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };  // gfedcba

    for (auto ch : text)
    {
        juce::uint8 mask = 0;
        bool drawCell = true;
        if (ch >= '0' && ch <= '9') mask = masks[ch - '0'];
        else if (ch == '-') mask = 0x40;
        else if (ch == '+') mask = 0x40;
        else if (ch == ' ') mask = 0;
        else drawCell = false;

        if (drawCell)
        {
            for (int sgi = 0; sgi < 7; ++sgi)
            {
                const bool on = (mask >> sgi) & 1;
                if (! on && ghostAlpha <= 0.0f) continue;
                g.setColour (on ? c : c.withMultipliedAlpha (ghostAlpha));
                g.fillPath (seg (x, sgi));
            }
            if (ch == '+')
            {
                g.setColour (c);
                g.fillRect (x + cw * 0.5f - th * 0.5f, y0 + h * 0.3f, th, h * 0.4f);
            }
        }
        else if (ch == '.')
        {
            g.setColour (c);
            g.fillRect (x - gap * 0.2f, y0 + h - th, th, th);
        }
        else if (ch == ':')
        {
            g.setColour (c);
            g.fillRect (x, y0 + h * 0.3f, th, th);
            g.fillRect (x, y0 + h * 0.65f, th, th);
        }
        x += advance (ch);
    }
    return total;
}

void graticule (juce::Graphics& g, juce::Rectangle<float> plot, const Theme& t, int divX, int divY)
{
    const auto col = t[Role::grid].brighter (0.35f);
    // dotted division lines
    g.setColour (col.withAlpha (0.55f));
    for (int i = 1; i < divX; ++i)
    {
        const auto x = plot.getX() + plot.getWidth() * (float) i / (float) divX;
        for (auto y = plot.getY(); y < plot.getBottom(); y += 4.0f) g.fillRect (x, y, 1.0f, 1.0f);
    }
    for (int i = 1; i < divY; ++i)
    {
        const auto y = plot.getY() + plot.getHeight() * (float) i / (float) divY;
        for (auto x = plot.getX(); x < plot.getRight(); x += 4.0f) g.fillRect (x, y, 1.0f, 1.0f);
    }
    // centre axes with minor ticks (5 per division)
    g.setColour (col.withAlpha (0.8f));
    const auto cx = plot.getCentreX(), cy = plot.getCentreY();
    g.fillRect (plot.getX(), cy, plot.getWidth(), 1.0f);
    g.fillRect (cx, plot.getY(), 1.0f, plot.getHeight());
    const auto stepX = plot.getWidth() / (float) (divX * 5), stepY = plot.getHeight() / (float) (divY * 5);
    for (int i = 0; i <= divX * 5; ++i) g.fillRect (plot.getX() + stepX * (float) i, cy - 3.0f, 1.0f, 7.0f);
    for (int i = 0; i <= divY * 5; ++i) g.fillRect (cx - 3.0f, plot.getY() + stepY * (float) i, 7.0f, 1.0f);
    // frame
    g.drawRect (plot, 1.0f);
}

void towers (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    juce::Random rnd (0x2000);
    const auto c = t[Role::beam];
    // fog
    juce::ColourGradient fog (t[Role::accent].withAlpha (0.16f), r.getCentreX(), r.getBottom(),
                              t[Role::accent].withAlpha (0.0f), r.getCentreX(), r.getY(), true);
    g.setGradientFill (fog);
    g.fillRect (r);

    const float cube = 12.0f, gap = 4.0f;
    for (float x = r.getX() + 6.0f; x < r.getRight(); x += cube + gap)
    {
        const auto towerH = (0.15f + std::pow (rnd.nextFloat(), 1.6f) * 0.7f) * r.getHeight();
        const int n = (int) (towerH / (cube + gap));
        for (int k = 0; k < n; ++k)
        {
            const auto y = r.getBottom() - (float) (k + 1) * (cube + gap);
            const auto fade = 1.0f - (float) k / (float) juce::jmax (1, n);
            const auto a = (0.04f + 0.10f * fade) * (0.6f + 0.4f * rnd.nextFloat());
            g.setColour (c.withAlpha (a));
            g.fillRect (x, y, cube, cube);
            g.setColour (c.withAlpha (a * 1.8f));
            g.drawRect (x, y, cube, cube, 0.6f);
        }
        if (n > 0 && rnd.nextFloat() > 0.6f)   // a bright cap on some towers
        {
            g.setColour (c.withAlpha (0.35f));
            g.fillRect (x + 3.0f, r.getBottom() - (float) n * (cube + gap) + 3.0f, cube - 6.0f, cube - 6.0f);
        }
    }
}

void cockpit (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto c = t[Role::beam];
    const auto cx = r.getCentreX(), cy = r.getCentreY();
    const auto step = r.getHeight() / 9.0f;
    g.setFont (mono (11.0f, true));

    // pitch ladder: solid above the horizon, dashed below, numbers at both ends
    for (int k = -4; k <= 4; ++k)
    {
        const auto y = cy - (float) k * step;
        const auto halfW = k == 0 ? r.getWidth() * 0.42f : r.getWidth() * 0.12f;
        const auto gap = r.getWidth() * 0.05f;
        g.setColour (c.withAlpha (k == 0 ? 0.20f : 0.14f));
        if (k >= 0)
        {
            g.fillRect (cx - gap - halfW, y, halfW, 1.5f);
            g.fillRect (cx + gap, y, halfW, 1.5f);
        }
        else
            for (float x = 0.0f; x < halfW; x += 10.0f)
            {
                g.fillRect (cx - gap - halfW + x, y, 6.0f, 1.5f);
                g.fillRect (cx + gap + x, y, 6.0f, 1.5f);
            }
        if (k != 0)
        {
            const auto tick = k > 0 ? 8.0f : -8.0f;
            g.fillRect (cx - gap - halfW, juce::jmin (y, y + tick), 1.5f, std::abs (tick));
            g.fillRect (cx + gap + halfW - 1.5f, juce::jmin (y, y + tick), 1.5f, std::abs (tick));
            const auto txt = juce::String (std::abs (k) * 5);
            g.drawText (txt, juce::Rectangle<float> (cx - gap - halfW - 30.0f, y - 7.0f, 26.0f, 14.0f), juce::Justification::centredRight);
            g.drawText (txt, juce::Rectangle<float> (cx + gap + halfW + 4.0f, y - 7.0f, 26.0f, 14.0f), juce::Justification::centredLeft);
        }
    }

    // flight path marker
    g.setColour (c.withAlpha (0.28f));
    g.drawEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ cx, cy - step * 0.5f }), 1.6f);
    g.fillRect (cx - 24.0f, cy - step * 0.5f - 0.75f, 16.0f, 1.5f);
    g.fillRect (cx + 8.0f, cy - step * 0.5f - 0.75f, 16.0f, 1.5f);
    g.fillRect (cx - 0.75f, cy - step * 0.5f - 16.0f, 1.5f, 8.0f);

    // heading tape along the top
    const auto tapeY = r.getY() + 18.0f;
    g.setColour (c.withAlpha (0.16f));
    for (int i = -12; i <= 12; ++i)
    {
        const auto x = cx + (float) i * r.getWidth() / 26.0f;
        const auto major = (i % 3 == 0);
        g.fillRect (x, tapeY, 1.2f, major ? 10.0f : 5.0f);
        if (major)
        {
            const auto hdg = ((i / 3) * 10 + 360) % 360;
            g.drawText (juce::String (hdg).paddedLeft ('0', 3), juce::Rectangle<float> (x - 16.0f, tapeY + 11.0f, 32.0f, 12.0f), juce::Justification::centred);
        }
    }
    g.fillRect (cx - 0.75f, tapeY - 6.0f, 1.5f, 5.0f);

    // panel screws in the corners + a hazard band along the bottom edge
    auto screw = [&] (float x, float y)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
        g.setColour (t[Role::labelDim].withAlpha (0.6f));
        g.drawEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f, 1.0f);
        g.drawLine (x - 3.0f, y + 2.0f, x + 3.0f, y - 2.0f, 1.2f);
    };
    screw (r.getX() + 12.0f, r.getY() + 12.0f);
    screw (r.getRight() - 12.0f, r.getY() + 12.0f);
    screw (r.getX() + 12.0f, r.getBottom() - 12.0f);
    screw (r.getRight() - 12.0f, r.getBottom() - 12.0f);
    hazard (g, r.withTop (r.getBottom() - 6.0f).reduced (30.0f, 0.0f), t[Role::accent].withAlpha (0.22f), 8.0f);
}

void dolphin (juce::Graphics& g, juce::Rectangle<float> area, double seconds, juce::Colour c, const Theme& t)
{
    // one leap every 5 s from left to right, arcing out of a "water line"
    const auto period = 5.0;
    const auto ph = (float) std::fmod (seconds, period) / (float) period;
    const auto size = juce::jlimit (18.0f, 70.0f, area.getHeight() * 0.22f);
    const auto water = area.getY() + area.getHeight() * 0.72f;
    const auto x = area.getX() - size + (area.getWidth() + size * 2.0f) * ph;
    const auto arc = std::sin (ph * juce::MathConstants<float>::pi * 3.0f);
    const auto y = water - std::abs (arc) * area.getHeight() * 0.4f;
    const auto angle = std::cos (ph * juce::MathConstants<float>::pi * 3.0f) * (arc >= 0 ? -0.6f : 0.6f);

    // silhouette in unit space (facing right), then scaled
    juce::Path d;
    d.startNewSubPath (1.0f, 0.0f);                                   // snout
    d.cubicTo (0.8f, -0.12f, 0.55f, -0.28f, 0.2f, -0.25f);          // head / back
    d.lineTo (0.05f, -0.5f); d.lineTo (-0.05f, -0.22f);              // dorsal fin
    d.cubicTo (-0.4f, -0.18f, -0.7f, -0.08f, -0.85f, 0.0f);          // back to tail
    d.lineTo (-1.05f, -0.22f); d.lineTo (-0.95f, 0.05f); d.lineTo (-1.08f, 0.26f);  // fluke
    d.lineTo (-0.82f, 0.08f);
    d.cubicTo (-0.5f, 0.2f, 0.0f, 0.22f, 0.3f, 0.12f);               // belly
    d.lineTo (0.2f, 0.32f); d.lineTo (0.42f, 0.1f);                   // flipper
    d.cubicTo (0.7f, 0.08f, 0.9f, 0.06f, 1.0f, 0.0f);
    d.closeSubPath();
    d.applyTransform (juce::AffineTransform::scale (size, size).rotated (angle).translated (x, y));

    // water line ripples
    g.setColour (c.withAlpha (0.25f));
    for (int i = 0; i < 6; ++i)
    {
        const auto wx = area.getX() + area.getWidth() * (float) std::fmod (ph * 0.3 + i / 6.0, 1.0);
        g.fillRect (wx, water + 6.0f, size * 0.6f, 1.5f);
    }
    if (t.glow > 0.01f)
    {
        g.setColour (c.withAlpha (0.18f * t.glow));
        g.strokePath (d, juce::PathStrokeType (4.0f));
    }
    g.setColour (c.withAlpha (0.85f));
    g.fillPath (d);
}

juce::String db (float v, int decimals, float floor)
{
    if (! std::isfinite (v) || v <= floor) return "-inf";
    const auto scale = std::pow (10.0f, (float) decimals);
    const auto rounded = std::round (v * scale) / scale;
    if (std::abs (rounded) < 0.5f / scale) return juce::String (0.0f, decimals);
    return (rounded > 0.0f ? "+" : "") + juce::String (rounded, decimals);
}

} // namespace draw
} // namespace suite
