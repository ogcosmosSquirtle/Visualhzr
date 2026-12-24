#include <SuiteAssets.h>

namespace suite
{

Fonts::Fonts()
{
    regular = juce::Typeface::createSystemTypefaceFor (SuiteAssets::JetBrainsMonoRegular_ttf, (size_t) SuiteAssets::JetBrainsMonoRegular_ttfSize);
    bold    = juce::Typeface::createSystemTypefaceFor (SuiteAssets::JetBrainsMonoBold_ttf,    (size_t) SuiteAssets::JetBrainsMonoBold_ttfSize);
    comic   = juce::Typeface::createSystemTypefaceFor (SuiteAssets::BangersRegular_ttf,       (size_t) SuiteAssets::BangersRegular_ttfSize);
    title   = juce::Typeface::createSystemTypefaceFor (SuiteAssets::PlanetKosmos_ttf,         (size_t) SuiteAssets::PlanetKosmos_ttfSize);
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

juce::Font titleFont (float height)
{
    juce::SharedResourcePointer<Fonts> f;
    return juce::Font (juce::FontOptions().withTypeface (f->title).withHeight (height).withKerningFactor (0.04f));
}

juce::Font comicFont (float height)
{
    juce::SharedResourcePointer<Fonts> f;
    return juce::Font (juce::FontOptions().withTypeface (f->comic).withHeight (height).withKerningFactor (0.04f));
}

float textWidth (const juce::Font& f, const juce::String& text)
{
    // the same few texts are measured with every frame, and laying one out costs ten times more than looking it up
    struct Key
    {
        const void* face; float height, stretch, tracking; juce::String text;
        bool operator== (const Key&) const = default;
    };
    struct Hash
    {
        size_t operator() (const Key& k) const noexcept
        {
            return k.text.hash() ^ (std::hash<const void*>() (k.face) * 31) ^ (std::hash<float>() (k.height) * 17) ^ std::hash<float>() (k.tracking + k.stretch * 7.0f);
        }
    };
    struct Entry { juce::Typeface::Ptr face; float width; };         // (keeps the typeface, so that its address stays its own)
    thread_local std::unordered_map<Key, Entry, Hash> known;
    const auto face = f.getTypefacePtr();
    Key key { face.get(), f.getHeight(), f.getHorizontalScale(), f.getExtraKerningFactor(), text };
    if (const auto it = known.find (key); it != known.end()) return it->second.width;
    if (known.size() > 4000) known.clear();                          // (numbers that keep changing)
    const auto width = juce::GlyphArrangement::getStringWidth (f, text);
    known.emplace (std::move (key), Entry { face, width });
    return width;
}

} // namespace suite
