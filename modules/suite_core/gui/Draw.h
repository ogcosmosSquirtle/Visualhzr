#pragma once

namespace suite::draw
{

/** Body of the instrument: soft vertical light falloff. */
void chassis (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** A recessed display with bezel + vignette.  Returns the usable inner area. */
juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t);

/** Optional CRT scanlines + glass reflection drawn over a screen. */
void screenOverlay (juce::Graphics& g, juce::Rectangle<float> inner, const Theme& t);

/** Strokes a trace like a phosphor beam: halo + core, using theme glow/width. */
void beam (juce::Graphics& g, const juce::Path& p, juce::Colour c, const Theme& t, float widthScale = 1.0f);

/** Engraved uppercase label on the chassis. */
void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height = 10.0f, juce::Justification j = juce::Justification::centredLeft, bool bold = true);

/** Small glowing status LED. */
void led (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour c, bool on, const Theme& t);

/** Panel / card outline in the chassis colour family. */
void card (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool highlighted = false, juce::Colour highlight = {});

/** Formats a dB / LUFS value, "-inf" when below floor. */
juce::String db (float v, int decimals = 1, float floor = -99.0f);

} // namespace suite::draw
