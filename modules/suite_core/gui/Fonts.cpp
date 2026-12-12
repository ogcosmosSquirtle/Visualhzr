#include <SuiteAssets.h>

namespace suite
{

Fonts::Fonts()
{
    regular = juce::Typeface::createSystemTypefaceFor (SuiteAssets::JetBrainsMonoRegular_ttf, (size_t) SuiteAssets::JetBrainsMonoRegular_ttfSize);
    bold    = juce::Typeface::createSystemTypefaceFor (SuiteAssets::JetBrainsMonoBold_ttf,    (size_t) SuiteAssets::JetBrainsMonoBold_ttfSize);
}

// Cheap: the look-and-feel keeps one SharedResourcePointer alive for the lifetime of
// every editor, so this only bumps a reference count.  No static objects are used,
// which keeps plugin unloading clean in every host.

juce::Font mono (float height, bool isBold)
{
    juce::SharedResourcePointer<Fonts> f;
    return juce::Font (juce::FontOptions().withTypeface (isBold ? f->bold : f->regular).withHeight (height));
}

juce::Font labelFont (float height, bool isBold)
{
    juce::SharedResourcePointer<Fonts> f;
    return juce::Font (juce::FontOptions().withTypeface (isBold ? f->bold : f->regular)
                                          .withHeight (height)
                                          .withKerningFactor (0.06f));
}

float textWidth (const juce::Font& f, const juce::String& text)
{
    return juce::GlyphArrangement::getStringWidth (f, text);
}

} // namespace suite
