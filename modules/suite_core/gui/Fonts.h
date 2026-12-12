#pragma once

namespace suite
{

/** Typefaces embedded in the binary (JetBrains Mono, SIL OFL 1.1), shared by every plugin. */
struct Fonts
{
    Fonts();
    juce::Typeface::Ptr regular, bold;
};

/** Monospaced instrument font. */
juce::Font mono (float height, bool bold = false);

/** Small uppercase "engraved" label font with wide tracking. */
juce::Font labelFont (float height, bool bold = true);

float textWidth (const juce::Font& f, const juce::String& text);

} // namespace suite
