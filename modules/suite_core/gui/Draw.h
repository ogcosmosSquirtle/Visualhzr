#pragma once

namespace suite
{
/** Procedural textures for the "used future" look (grain, scratches, dust), generated once. */
struct Textures
{
    Textures();
    juce::Image grain, scratches;
};
}

namespace suite::draw
{

/** Outline of a panel in the theme's style: cut corners (chamfer) or rounded. */
juce::Path shape (juce::Rectangle<float> r, const Theme& t, float extraInset = 0.0f);

/** Body of the instrument: light falloff + grain/scratches by theme grit. */
void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** A recessed display with bezel, vignette, grime and HUD marks.  Returns the usable inner area. */
juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** CRT scanlines + glass reflection drawn over a screen's content. */
void screenOverlay (juce::Graphics& g, juce::Rectangle<float> inner, const Theme& t);

/** Strokes a trace like a phosphor beam: halo + core, using theme glow/width. */
void beam (juce::Graphics& g, const juce::Path& p, juce::Colour c, const Theme& t, float widthScale = 1.0f);

/** Engraved uppercase label on the chassis. */
void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height = 10.0f, juce::Justification j = juce::Justification::centredLeft, bool bold = true);

/** Text with a slight chromatic split (glitch), for logos and big titles. */
void glitchText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
                 const juce::Font& f, juce::Justification j, float amount);

/** Small glowing status LED. */
void led (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour c, bool on, const Theme& t);

/** Panel / card in the chassis colour family (shape, grit, edge, HUD brackets). */
void card (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool highlighted = false, juce::Colour highlight = {});

/** card() rendered once into an image (per size + theme) and blitted afterwards. */
struct CardCache
{
    void draw (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, const juce::Component& owner);
    void invalidate()   { image = {}; }
private:
    juce::Image image;
    juce::Rectangle<float> lastRect;
    float lastScale = 0.0f;
};

/** Grain + scratches texture over an area (amount 0..1). */
void grime (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, float amount);

/** L-shaped HUD brackets in the four corners. */
void brackets (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float length = 8.0f, float thickness = 1.2f);

/** Diagonal hazard stripes (warnings). */
void hazard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float spacing = 7.0f);

/** Formats a dB / LUFS value, "-inf" when below floor. */
juce::String db (float v, int decimals = 1, float floor = -99.0f);

} // namespace suite::draw
