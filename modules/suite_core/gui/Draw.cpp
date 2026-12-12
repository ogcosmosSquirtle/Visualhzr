namespace suite::draw
{

void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto base = t[Role::chassis];
    const bool light = t.isLightChassis();
    juce::ColourGradient grad (base.brighter (light ? 0.04f : 0.10f), r.getX(), r.getY(),
                               base.darker   (light ? 0.06f : 0.25f), r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (r);
}

juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    const auto radius = t.cornerRadius;
    const auto edge   = t[Role::chassisEdge];
    const bool light  = t.isLightChassis();

    // recess: darker lip at the top, lighter lip at the bottom (engraved look)
    g.setColour (light ? edge.darker (0.25f) : juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (r, radius + 1.5f);
    g.setColour (light ? juce::Colours::white.withAlpha (0.55f) : edge.withAlpha (0.6f));
    g.fillRoundedRectangle (r.withTrimmedTop (1.5f), radius + 1.5f);

    auto inner = r.reduced (1.5f);
    g.setColour (t[Role::screen]);
    g.fillRoundedRectangle (inner, radius);

    // vignette: centre slightly lifted, corners sink
    juce::ColourGradient vignette (t[Role::screen].brighter (0.22f).withAlpha (0.35f), inner.getCentreX(), inner.getCentreY(),
                                   juce::Colours::black.withAlpha (0.35f), inner.getX(), inner.getY(), true);
    g.setGradientFill (vignette);
    g.fillRoundedRectangle (inner, radius);

    return inner;
}

void screenOverlay (juce::Graphics& g, juce::Rectangle<float> inner, const Theme& t)
{
    if (t.scanlines)
    {
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        for (auto y = inner.getY(); y < inner.getBottom(); y += 3.0f)
            g.fillRect (inner.getX(), y, inner.getWidth(), 1.0f);
    }

    // glass reflection across the top
    juce::ColourGradient glass (juce::Colours::white.withAlpha (0.045f), inner.getX(), inner.getY(),
                                juce::Colours::transparentWhite, inner.getX(), inner.getY() + inner.getHeight() * 0.45f, false);
    g.setGradientFill (glass);
    g.fillRoundedRectangle (inner, t.cornerRadius);
}

void beam (juce::Graphics& g, const juce::Path& p, juce::Colour c, const Theme& t, float widthScale)
{
    const auto w = t.beamWidth * widthScale;

    if (t.glow > 0.01f)
    {
        g.setColour (c.withMultipliedAlpha (0.07f * t.glow));
        g.strokePath (p, juce::PathStrokeType (w * 7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (c.withMultipliedAlpha (0.16f * t.glow));
        g.strokePath (p, juce::PathStrokeType (w * 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (labelFont (height, bold));
    g.drawText (text.toUpperCase(), r, j, false);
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
    g.setColour (light ? base.brighter (0.06f) : base.brighter (0.07f));
    g.fillRoundedRectangle (r, t.cornerRadius);

    g.setColour (highlighted ? highlight : t[Role::chassisEdge]);
    g.drawRoundedRectangle (r.reduced (0.5f), t.cornerRadius, highlighted ? 1.6f : 1.0f);
}

juce::String db (float v, int decimals, float floor)
{
    if (! std::isfinite (v) || v <= floor) return "-inf";
    const auto scale = std::pow (10.0f, (float) decimals);
    const auto rounded = std::round (v * scale) / scale;
    if (std::abs (rounded) < 0.5f / scale) return juce::String (0.0f, decimals);
    return (rounded > 0.0f ? "+" : "") + juce::String (rounded, decimals);
}

} // namespace suite::draw
