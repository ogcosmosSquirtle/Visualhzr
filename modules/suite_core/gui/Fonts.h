#pragma once

namespace suite
{

/** Typefaces embedded in the binary (JetBrains Mono, SIL OFL 1.1), shared by every plugin. */
struct Fonts
{
    Fonts();
    juce::Typeface::Ptr regular, bold, comic, title;
};

/** Monospaced instrument font. */
juce::Font mono (float height, bool bold = false);

/** Small uppercase "engraved" label font with wide tracking. */
juce::Font labelFont (float height, bool bold = true);

/** The product wordmark (Planet Kosmos, Mads Rydahl / The Planet - see resources/fonts/PlanetKosmos-LICENSE-NOTES.txt). */
juce::Font titleFont (float height);

/** Comic-book lettering (Bangers, SIL OFL 1.1): captions, sound effects, speech bubbles. */
juce::Font comicFont (float height);

float textWidth (const juce::Font& f, const juce::String& text);

} // namespace suite
