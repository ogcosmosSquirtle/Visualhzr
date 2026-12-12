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

void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto base = t[Role::chassis];
    const bool light = t.isLightChassis();
    juce::ColourGradient grad (base.brighter (light ? 0.04f : 0.10f), r.getX(), r.getY(),
                               base.darker   (light ? 0.06f : 0.25f), r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (r);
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
    const auto body  = shape (r, t);

    g.setColour (light ? base.brighter (0.06f) : base.brighter (0.07f));
    g.fillPath (body);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (body);
        grime (g, r, t, t.grit * 0.7f);
    }

    g.setColour (highlighted ? highlight : t[Role::chassisEdge]);
    g.strokePath (shape (r, t, 0.5f), juce::PathStrokeType (highlighted ? 1.6f : 1.0f));

    if (t.hud)
        brackets (g, r.reduced (3.0f), (highlighted ? highlight : t[Role::labelDim]).withMultipliedAlpha (0.55f), 5.0f, 1.0f);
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
