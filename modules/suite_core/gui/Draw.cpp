#include "LogoShapes.h"

namespace suite
{

// Generated on first use only (a theme that never shows wood never pays for it), on the message thread.
const juce::Image& Textures::grain()
{
    if (grainImg.isValid()) return grainImg;
    juce::Random rnd (0x5eed);
    grainImg = juce::Image (juce::Image::ARGB, 128, 128, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData bd (grainImg, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
            {
                const auto v = rnd.nextFloat() * 2.0f - 1.0f;
                const auto a = (juce::uint8) (std::pow (std::abs (v), 2.2f) * 70.0f);
                bd.setPixelColour (x, y, (v > 0 ? juce::Colours::white : juce::Colours::black).withAlpha (a));
            }
    }
    return grainImg;
}

const juce::Image& Textures::scratches()
{
    if (scratchesImg.isValid()) return scratchesImg;
    juce::Random rnd (0x5eed1);
    scratchesImg = juce::Image (juce::Image::ARGB, 512, 512, true, juce::SoftwareImageType());
    {
        juce::Graphics g (scratchesImg);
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
    return scratchesImg;
}

const juce::Image& Textures::brushed()
{
    if (brushedImg.isValid()) return brushedImg;
    juce::Random rnd (0x5eed2);
    brushedImg = juce::Image (juce::Image::ARGB, 512, 96, true, juce::SoftwareImageType());
    {
        juce::Graphics g (brushedImg);
        for (int i = 0; i < 900; ++i)
        {
            const auto y = rnd.nextFloat() * 96.0f, x = rnd.nextFloat() * 512.0f, len = 30.0f + rnd.nextFloat() * 260.0f;
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.02f + rnd.nextFloat() * 0.05f));
            g.fillRect (x, y, len, 0.6f + rnd.nextFloat() * 0.5f);
            if (x + len > 512.0f) g.fillRect (x - 512.0f, y, len, 0.8f);   // seamless tile
        }
    }

    // printed comic paper: a fine regular dot screen (tiles seamlessly)
    return brushedImg;
}

const juce::Image& Textures::halftone()
{
    if (halftoneImg.isValid()) return halftoneImg;
    juce::Random rnd (0x5eed3);
    halftoneImg = juce::Image (juce::Image::ARGB, 24, 24, true, juce::SoftwareImageType());
    {
        juce::Graphics g (halftoneImg);
        g.setColour (juce::Colours::black.withAlpha (0.10f));
        for (auto c : { juce::Point<float> (6.0f, 6.0f), juce::Point<float> (18.0f, 18.0f) })
            g.fillEllipse (c.x - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
    }

    // wooden planks: grain lines, a few knots, dark joints between boards (tiles vertically)
    return halftoneImg;
}

juce::Image Textures::scaled (const juce::Image& image, float scale)
{
    if (std::abs (scale - 1.0f) < 0.01f) return image;
    auto& e = copies[{ image.getPixelData().get(), juce::roundToInt (scale * 100.0f) }];
    if (e.isNull())
    {
        const int w = juce::jmax (1, juce::roundToInt ((float) image.getWidth() * scale)), h = juce::jmax (1, juce::roundToInt ((float) image.getHeight() * scale));
        e = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        juce::Graphics g (e);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        // (its neighbours too: it goes on over its edges)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) g.drawImage (image, juce::Rectangle<float> ((float) w, (float) h).translated ((float) (x * w), (float) (y * h)));
    }
    return e;
}

const juce::Image& Textures::wood()
{
    if (woodImg.isValid()) return woodImg;
    juce::Random rnd (0x5eed4);
    woodImg = juce::Image (juce::Image::ARGB, 512, 192, true, juce::SoftwareImageType());
    {
        juce::Graphics g (woodImg);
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
    return woodImg;
}

namespace draw
{

static float luminance (juce::Colour c) noexcept
{
    auto lin = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin (c.getFloatRed()) + 0.7152f * lin (c.getFloatGreen()) + 0.0722f * lin (c.getFloatBlue());
}

float contrast (juce::Colour a, juce::Colour b) noexcept
{
    const float la = luminance (a), lb = luminance (b);
    return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
}

juce::Colour readable (juce::Colour c, juce::Colour surface, float ratio) noexcept
{
    const auto under = surface.withAlpha (1.0f), solid = c.withAlpha (1.0f);
    const auto seen = under.overlaidWith (c);
    if (contrast (seen, under) >= ratio) return seen;

    // toward white or black: the side the text is already on, unless there is no room for the ratio there
    const float ls = luminance (under);
    const float roomUp = 1.05f / (ls + 0.05f), roomDown = (ls + 0.05f) / 0.05f;
    bool up = luminance (solid) >= ls;
    if ((up ? roomUp : roomDown) < ratio && (up ? roomDown : roomUp) > (up ? roomUp : roomDown)) up = ! up;
    const auto end = up ? juce::Colours::white : juce::Colours::black;

    auto good = [&] (juce::Colour x) { return (luminance (x) >= ls) == up && contrast (x, under) >= ratio; };
    for (int i = 1; i <= 16; ++i)
        if (const auto x = seen.interpolatedWith (solid, (float) i / 16.0f); good (x)) return x;
    for (int i = 1; i <= 32; ++i)
        if (const auto x = solid.interpolatedWith (end, (float) i / 32.0f); good (x)) return x;
    return end;
}

bool inTransparentWindow (const juce::Component& c)
{
    if (auto* top = c.getTopLevelComponent())
        if (auto* peer = top->getPeer())
            return (peer->getStyleFlags() & juce::ComponentPeer::windowIsSemiTransparent) != 0;
    return false;
}

bool paintedByCard ([[maybe_unused]] const juce::Component& c)
{
   #if JUCE_WINDOWS
    return ! inTransparentWindow (c);
   #else
    return false;
   #endif
}

juce::Image cacheImage (const juce::Component& c, juce::Image::PixelFormat format, int width, int height, bool clear)
{
    width = juce::jmax (1, width);
    height = juce::jmax (1, height);
    if (inTransparentWindow (c))
        return juce::Image (format, width, height, clear, juce::SoftwareImageType());
    return juce::Image (format, width, height, clear);
}

float pixelScale (const juce::Component& c)
{
    float scale = juce::Component::getApproximateScaleFactorForComponent (&c) * juce::Desktop::getInstance().getGlobalScaleFactor();
   #if ! JUCE_MAC
    if (auto* top = c.getTopLevelComponent())
        if (auto* peer = top->getPeer()) scale *= (float) peer->getPlatformScaleFactor();
   #endif
    return scale;
}

juce::Image painted (const juce::Component& c, juce::Image::PixelFormat format, int width, int height, const std::function<void (juce::Graphics&)>& paint)
{
    // (four bytes a pixel while it is drawn, also for what has no holes: twice as fast)
    juce::Image image (juce::Image::ARGB, juce::jmax (1, width), juce::jmax (1, height), true, juce::SoftwareImageType());
    {
        FastRenderer renderer (image, false);
        juce::Graphics g (renderer);
        paint (g);
    }
    if (format == juce::Image::RGB)
    {
        const juce::Image whole (juce::Image::RGB, image.getWidth(), image.getHeight(), false, juce::SoftwareImageType());
        {
            const juce::Image::BitmapData from (image, juce::Image::BitmapData::readOnly), to (whole, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < from.height; ++y)
            {
                const auto* s = reinterpret_cast<const juce::PixelARGB*> (from.getLinePointer (y));
                auto* d = to.getLinePointer (y);
                for (int x = 0; x < from.width; ++x, d += to.pixelStride)
                {
                    d[juce::PixelRGB::indexR] = s[x].getRed(); d[juce::PixelRGB::indexG] = s[x].getGreen(); d[juce::PixelRGB::indexB] = s[x].getBlue();
                }
            }
        }
        image = whole;
    }
    return inTransparentWindow (c) ? image : juce::NativeImageType().convert (image);
}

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

/** Fills with a texture, one point of it on each pixel of the screen: at 125 or 150 % it is not stretched (which took
    several times as long) but laid down as it is, or, where its size matters, a copy made for that scale. */
static void texture (juce::Graphics& g, juce::Rectangle<float> r, const juce::Image& image, float amount, bool keepSize)
{
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    juce::SharedResourcePointer<Textures> tex;
    juce::FillType fill (keepSize ? tex->scaled (image, scale) : image, juce::AffineTransform::scale (1.0f / juce::jmax (0.01f, scale)));
    fill.setOpacity (juce::jlimit (0.0f, 1.0f, amount));
    g.setFillType (fill);
    g.fillRect (r);
}

void grime (juce::Graphics& g, juce::Rectangle<float> r, const Theme&, float amount)
{
    if (amount < 0.01f) return;
    juce::SharedResourcePointer<Textures> tex;
    texture (g, r, tex->grain(), amount * 0.9f, false);
    texture (g, r, tex->scratches(), amount, false);
}

void surface (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, bool isCard)
{
    switch (t.face)
    {
        case Theme::brushedFace:
        {
            juce::SharedResourcePointer<Textures> tex;
            texture (g, r, tex->brushed(), isCard ? 0.8f : 1.0f, false);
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
            texture (g, r, tex->halftone(), isCard ? 0.9f : 1.0f, true);
            break;
        }
        case Theme::woodFace:
        {
            juce::SharedResourcePointer<Textures> tex;
            texture (g, r, tex->wood(), 1.0f, true);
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

juce::Rectangle<float> screenInner (juce::Rectangle<float> r, const Theme& t)
{
    if (t.face == Theme::comicFace)
        return r.withTrimmedRight (5.0f).withTrimmedBottom (5.0f).reduced (4.0f);
    return r.reduced (1.5f);
}

juce::Rectangle<float> cardInner (juce::Rectangle<float> r, const Theme& t)
{
    return t.face == Theme::comicFace ? r.withTrimmedRight (5.0f).withTrimmedBottom (5.0f).reduced (1.0f) : r;
}

void plate (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, float alpha)
{
    g.setColour (t[Role::screen].withAlpha (alpha));
    g.fillRoundedRectangle (r, juce::jmin (4.0f, t.cornerRadius));
}

juce::Rectangle<float> screen (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t)
{
    if (t.face == Theme::comicFace)
    {
        // comic: the display is a black panel with a heavy ink frame and a hard print shadow
        const auto ink = juce::Colour (0xff0b0b0b);
        r = r.withTrimmedRight (5.0f).withTrimmedBottom (5.0f);
        g.setColour (ink);
        g.fillRect (r.translated (5.0f, 5.0f));
        g.fillRect (r);
        auto inner = r.reduced (3.0f);
        g.setColour (t[Role::screen]);
        g.fillRect (inner);
        g.setColour (t[Role::chassis]);
        g.drawRect (inner.expanded (1.0f), 1.0f);       // thin paper gap inside the ink frame
        return inner.reduced (1.0f);
    }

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
        // (in its own state: JUCE draws images with the alpha of the last colour set, and a faint
        // tick colour left behind dimmed whatever image the caller drew next - the Art of every
        // theme with HUD marks, in detached windows)
        juce::Graphics::ScopedSaveState hudState (g);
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

juce::String fitting (const juce::Font& f, std::initializer_list<juce::String> wordings, float width)
{
    for (auto& w : wordings)
        if (textWidth (f, w) <= width) return w;
    return {};
}

void label (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour c,
            float height, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (labelFont (height, bold));
    g.drawText (capitals (text), r, j, false);
}

juce::String capitals (const juce::String& text)
{
    static const juce::StringArray units { "dB", "dBFS", "dBTP", "Hz", "kHz", "ms", "s", "oct" };
    juce::String out, word;
    auto flush = [&] { out << (units.contains (word) ? word : word.toUpperCase()); word.clear(); };
    for (auto ch : text)
    {
        if (juce::CharacterFunctions::isLetter (ch)) { word << ch; continue; }
        flush();
        out << ch;
    }
    flush();
    return out;
}

namespace
{
    juce::Font figureUnitFont (float height)   { return labelFont (juce::jmax (9.5f, height * 0.36f), false); }
    float figureGap (float height)             { return juce::jmax (3.0f, height * 0.16f); }
    constexpr float segmentShare = 0.82f;      // the lit digits are drawn without the font's empty rows
}

float figureWidth (const juce::String& value, const juce::String& unit, float height, const Theme& t)
{
    const auto number = t.segment && segmentCanShow (value) ? segmentWidth (value, height * segmentShare) : textWidth (mono (height, true), value);
    return number + (unit.isEmpty() ? 0.0f : figureGap (height) + textWidth (figureUnitFont (height), unit));
}

void figure (juce::Graphics& g, const juce::String& value, const juce::String& wantedUnit, juce::Rectangle<float> r, float height,
             juce::Colour number, juce::Colour unitColour, const Theme& t)
{
    auto unit = wantedUnit;
    if (unit.isNotEmpty() && figureWidth (value, unit, juce::jmin (height, 14.0f), t) > r.getWidth()) unit = {};
    while (figureWidth (value, unit, height, t) > r.getWidth() && height > 8.5f) height -= 0.5f;

    float baseline;
    if (t.segment && segmentCanShow (value))
    {
        const auto digits = r.withSizeKeepingCentre (r.getWidth(), height * segmentShare);
        segmentText (g, value, digits, number, juce::Justification::centredLeft, 0.08f);
        baseline = digits.getBottom();
    }
    else
    {
        const auto font = mono (height, true);
        g.setColour (number);
        g.setFont (font);
        g.drawText (value, r, juce::Justification::centredLeft, false);
        baseline = r.getCentreY() - font.getHeight() * 0.5f + font.getAscent();
    }
    if (unit.isEmpty()) return;
    const auto font = figureUnitFont (height);
    g.setColour (unitColour);
    g.setFont (font);
    g.drawText (unit, juce::Rectangle<float> (r.getX() + figureWidth (value, {}, height, t) + figureGap (height), baseline - font.getAscent(),
                                              textWidth (font, unit) + 2.0f, font.getHeight()), juce::Justification::centredLeft, false);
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
        const auto inner = r.withTrimmedRight (5.0f).withTrimmedBottom (5.0f);
        g.setColour (ink);
        g.fillRect (inner.translated (5.0f, 5.0f));
        g.setColour (base.brighter (0.04f));
        g.fillRect (inner);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (inner.toNearestInt());
            surface (g, inner, t, true);
        }
        g.setColour (highlighted ? highlight : ink);
        g.drawRect (inner, highlighted ? 3.0f : 2.5f);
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
    DrawingCache::draw (g, r, owner, [&] (juce::Graphics& ig) { card (ig, r, t); });
}

void ChassisCache::draw (juce::Graphics& g, juce::Rectangle<float> r, const Theme& t, const juce::Component& owner)
{
    DrawingCache::draw (g, r, owner, [&] (juce::Graphics& ig) { chassis (ig, r, t); });
}

void blit (juce::Graphics& g, const juce::Image& picture, juce::Rectangle<float> at, const juce::Component& owner)
{
    g.setOpacity (1.0f);             // images take the alpha of the current colour
    const auto scale = pixelScale (owner);
    if (std::abs ((float) picture.getWidth() - at.getWidth() * scale) < 1.01f && std::abs ((float) picture.getHeight() - at.getHeight() * scale) < 1.01f)
    {
        const auto* top = owner.getTopLevelComponent();
        const auto p = (top != nullptr ? top->getLocalPoint (&owner, at.getPosition()) : at.getPosition()) * scale;
        const juce::Point<float> toPixel ((std::round (p.x) - p.x) / scale, (std::round (p.y) - p.y) / scale);
        g.drawImageTransformed (picture, juce::AffineTransform::scale (1.0f / scale).translated (at.getPosition() + toPixel));
    }
    else
        g.drawImage (picture, at);
}

void DrawingCache::draw (juce::Graphics& g, juce::Rectangle<float> r, const juce::Component& owner, const std::function<void (juce::Graphics&)>& paint)
{
    const auto scale = juce::jlimit (1.0f, 2.0f, pixelScale (owner));
    if (! image.isValid() || r != lastRect || ! juce::exactlyEqual (scale, lastScale))
    {
        lastRect = r;
        lastScale = scale;
        image = painted (owner, juce::Image::ARGB, juce::roundToInt (r.getRight() * scale), juce::roundToInt (r.getBottom() * scale), [&] (juce::Graphics& ig)
        {
            ig.addTransform (juce::AffineTransform::scale (scale));
            paint (ig);
        });
    }
    blit (g, image, { 0.0f, 0.0f, (float) image.getWidth() / scale, (float) image.getHeight() / scale }, owner);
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

float segmentWidth (const juce::String& text, float h)
{
    float total = 0.0f;
    for (auto ch : text) total += (ch == '.' || ch == ':') ? juce::jmax (1.5f, h * 0.11f) * 1.8f : h * 0.56f + h * 0.12f;
    return total;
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

    const float total = segmentWidth (text, h);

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
    // dotted division lines, centre axes with minor ticks (5 per division): two orders, not hundreds
    DotBatch dots;
    const auto faint = col.withAlpha (0.55f), strong = col.withAlpha (0.8f);
    for (int i = 1; i < divX; ++i)
    {
        const auto x = plot.getX() + plot.getWidth() * (float) i / (float) divX;
        for (auto y = plot.getY(); y < plot.getBottom(); y += 4.0f) dots.add ({ x, y, 1.0f, 1.0f }, faint);
    }
    for (int i = 1; i < divY; ++i)
    {
        const auto y = plot.getY() + plot.getHeight() * (float) i / (float) divY;
        for (auto x = plot.getX(); x < plot.getRight(); x += 4.0f) dots.add ({ x, y, 1.0f, 1.0f }, faint);
    }
    const auto cx = plot.getCentreX(), cy = plot.getCentreY();
    dots.add ({ plot.getX(), cy, plot.getWidth(), 1.0f }, strong);
    dots.add ({ cx, plot.getY(), 1.0f, plot.getHeight() }, strong);
    const auto stepX = plot.getWidth() / (float) (divX * 5), stepY = plot.getHeight() / (float) (divY * 5);
    for (int i = 0; i <= divX * 5; ++i) dots.add ({ plot.getX() + stepX * (float) i, cy - 3.0f, 1.0f, 7.0f }, strong);
    for (int i = 0; i <= divY * 5; ++i) dots.add ({ cx - 3.0f, plot.getY() + stepY * (float) i, 7.0f, 1.0f }, strong);
    dots.flush (g);
    g.setColour (strong);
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

namespace
{
    /** Bottlenose dolphin, facing right, about 2 units long (x -1..1), y down. */
    const juce::Path& dolphinOutline()
    {
        static const juce::Path p = []
        {
            juce::Path d;
            d.startNewSubPath (1.00f, 0.03f);                                       // beak tip
            d.cubicTo (0.90f, -0.01f, 0.80f, -0.03f, 0.74f, -0.08f);               // upper beak
            d.cubicTo (0.70f, -0.17f, 0.62f, -0.22f, 0.50f, -0.24f);               // melon / forehead
            d.cubicTo (0.36f, -0.27f, 0.22f, -0.27f, 0.12f, -0.26f);               // back
            d.cubicTo (0.06f, -0.38f, -0.02f, -0.50f, -0.10f, -0.54f);             // dorsal fin, leading edge
            d.cubicTo (-0.10f, -0.42f, -0.12f, -0.30f, -0.20f, -0.23f);            // dorsal fin, trailing edge
            d.cubicTo (-0.40f, -0.18f, -0.62f, -0.10f, -0.80f, -0.04f);            // tail stock
            d.cubicTo (-0.88f, -0.10f, -0.96f, -0.20f, -1.06f, -0.22f);            // upper fluke
            d.cubicTo (-1.02f, -0.12f, -0.98f, -0.04f, -0.95f, 0.00f);             // notch
            d.cubicTo (-0.98f, 0.06f, -1.02f, 0.14f, -1.06f, 0.24f);               // lower fluke
            d.cubicTo (-0.96f, 0.20f, -0.88f, 0.12f, -0.80f, 0.06f);
            d.cubicTo (-0.60f, 0.12f, -0.36f, 0.20f, -0.10f, 0.21f);               // belly
            d.cubicTo (0.04f, 0.21f, 0.14f, 0.20f, 0.22f, 0.18f);
            d.cubicTo (0.18f, 0.26f, 0.10f, 0.34f, 0.04f, 0.40f);                  // pectoral fin
            d.cubicTo (0.16f, 0.36f, 0.28f, 0.26f, 0.36f, 0.17f);
            d.cubicTo (0.50f, 0.15f, 0.62f, 0.12f, 0.72f, 0.08f);                  // throat / chin
            d.cubicTo (0.84f, 0.06f, 0.94f, 0.05f, 1.00f, 0.03f);                  // lower jaw
            d.closeSubPath();
            return d;
        }();
        return p;
    }

    /** The dots that make the dolphin: its outline plus a sparser fill, like an LCD matrix. */
    const std::vector<juce::Point<float>>& dolphinDots()
    {
        static const std::vector<juce::Point<float>> dots = []
        {
            std::vector<juce::Point<float>> v;
            const auto& p = dolphinOutline();
            const auto len = p.getLength();
            for (float d = 0.0f; d < len; d += 0.028f)
                v.push_back (p.getPointAlongPath (d));
            const auto b = p.getBounds();
            for (float y = b.getY() + 0.04f; y < b.getBottom(); y += 0.07f)
                for (float x = b.getX() + 0.04f; x < b.getRight(); x += 0.07f)
                {
                    const juce::Point<float> q { x + (std::fmod (y * 100.0f, 2.0f) < 1.0f ? 0.0f : 0.035f), y };
                    juce::Point<float> onPath;
                    if (p.contains (q) && p.getNearestPoint (q, onPath, {}, 0.005f) > 0.03f) v.push_back (q);
                }
            return v;
        }();
        return dots;
    }

    float waterLineFor (juce::Rectangle<float> area)   { return area.getBottom() - juce::jlimit (16.0f, 34.0f, area.getHeight() * 0.12f); }
}

const std::vector<juce::Point<float>>& dolphinDotPoints()   { return dolphinDots(); }

juce::AffineTransform dolphin (juce::Graphics& g, juce::Rectangle<float> area, double seconds, juce::Colour c, const Theme& t)
{
    // one crossing every 6 s: swims in under the water, leaps in the middle, dives back in
    const auto period = 6.0;
    const auto ph = (float) std::fmod (seconds, period) / (float) period;
    const auto size = juce::jlimit (16.0f, 64.0f, juce::jmin (area.getHeight() * 0.2f, area.getWidth() * 0.12f));
    const auto water = waterLineFor (area);
    const auto x = area.getX() - size * 1.2f + (area.getWidth() + size * 2.4f) * ph;
    const auto leap = juce::jlimit (0.0f, 1.0f, (ph - 0.2f) / 0.6f);                 // 0..1 while in the air
    const auto height = juce::jmin (area.getHeight() * 0.55f, water - area.getY() - size * 0.8f);
    const auto y = water + size * 0.25f - std::sin (leap * juce::MathConstants<float>::pi) * (height + size * 0.25f);
    const auto slope = -std::cos (leap * juce::MathConstants<float>::pi) * (height + size * 0.25f) * juce::MathConstants<float>::pi
                       / (area.getWidth() * 0.6f + size * 1.44f);
    const auto angle = (leap > 0.0f && leap < 1.0f) ? std::atan (slope) : 0.0f;
    const auto pose = juce::AffineTransform::scale (size, size).rotated (angle).translated (x, y);

    const float dot = juce::jlimit (1.4f, 3.0f, size * 0.055f);
    // the water: a dotted line with ripples where the dolphin breaks the surface
    const auto ripple = [&] (float wx) { return std::exp (-std::pow ((wx - x) / (size * 0.9f), 2.0f)) * (leap > 0.02f && leap < 0.98f ? 0.0f : 3.0f); };
    DotBatch dots;
    for (float wx = area.getX() + 4.0f; wx < area.getRight() - 4.0f; wx += dot * 2.6f)
        dots.add ({ wx, water + std::sin (wx * 0.05f + animClock (seconds) * 2.0f) * 1.2f - ripple (wx), dot, dot }, c.withAlpha (0.35f));
    // splashes when it leaves / re-enters the water
    for (float edge : { 0.0f, 1.0f })
    {
        const float sp = 1.0f - std::abs (leap - edge) / 0.12f;
        if (sp <= 0.0f || leap <= 0.0f || leap >= 1.0f) continue;
        const float sx = area.getX() - size * 1.2f + (area.getWidth() + size * 2.4f) * (0.2f + edge * 0.6f);
        for (int i = 0; i < 7; ++i)
        {
            const float a = juce::MathConstants<float>::pi * (0.15f + 0.7f * (float) i / 6.0f);
            const float rr = size * 0.6f * (1.0f - sp * 0.5f);
            dots.add ({ sx - std::cos (a) * rr, water - std::sin (a) * rr * sp, dot, dot }, c.withAlpha (0.6f * sp));
        }
    }

    // the dolphin: dots above the water, faint below it, their glow beneath them all
    const auto halo = c.withAlpha (0.16f * t.glow), lit = c.withAlpha (0.9f), deep = c.withAlpha (0.12f);
    DotBatch halos;
    for (const auto& p0 : dolphinDots())
    {
        const auto p = p0.transformedBy (pose);
        if (p.x < area.getX() || p.x > area.getRight()) continue;
        const bool under = p.y > water;
        if (t.glow > 0.01f && ! under) halos.add (p, dot * 2.0f, halo);
        dots.add (p, dot, under ? deep : lit);
    }
    halos.flush (g);
    dots.flush (g);
    // the eye
    const auto eye = juce::Point<float> (0.6f, -0.07f).transformedBy (pose);
    if (eye.y < water)
    {
        g.setColour (t[Role::screen]);
        g.fillRect (eye.x - dot * 0.6f, eye.y - dot * 0.6f, dot * 1.2f, dot * 1.2f);
    }
    return pose;
}

void dolphinDissolve (juce::Graphics& g, juce::Rectangle<float> area, const juce::AffineTransform& pose, float progress,
                      const float* wave, int waveSize, juce::Colour c, const Theme& t)
{
    const auto& dots = dolphinDots();
    if (dots.empty() || progress >= 1.0f) return;
    DotBatch halos, lit;
    struct D { juce::Point<float> from; int index; };
    std::vector<D> list;
    list.reserve (dots.size());
    for (size_t i = 0; i < dots.size(); ++i) list.push_back ({ dots[i].transformedBy (pose), (int) i });
    std::sort (list.begin(), list.end(), [] (const D& a, const D& b) { return a.from.x < b.from.x; });

    float peak = 1.0e-3f;
    for (int i = 0; i < waveSize; ++i) peak = juce::jmax (peak, std::abs (wave[i]));
    const auto n = (int) list.size();
    const float dot = juce::jlimit (1.4f, 3.0f, area.getHeight() * 0.012f);
    const auto mid = area.getCentreY();
    const auto amp = area.getHeight() * 0.32f;

    for (int i = 0; i < n; ++i)
    {
        const float u = (float) i / (float) juce::jmax (1, n - 1);
        const int wi = juce::jlimit (0, juce::jmax (0, waveSize - 1), (int) (u * (float) (waveSize - 1)));
        const juce::Point<float> to { area.getX() + 6.0f + u * (area.getWidth() - 12.0f), mid - (waveSize > 0 ? wave[wi] / peak : 0.0f) * amp };
        // a wave of release from the tail to the beak, each dot easing into the waveform
        const float k = juce::jlimit (0.0f, 1.0f, (progress - 0.25f * u) / 0.6f);
        const float e = k < 0.5f ? 4.0f * k * k * k : 1.0f - std::pow (-2.0f * k + 2.0f, 3.0f) * 0.5f;
        const float swirl = std::sin ((float) list[(size_t) i].index * 1.7f) * 24.0f * std::sin (e * juce::MathConstants<float>::pi);
        const auto p = list[(size_t) i].from + (to - list[(size_t) i].from) * e + juce::Point<float> (0.0f, swirl);
        const float alpha = progress < 0.7f ? 1.0f : juce::jlimit (0.0f, 1.0f, 1.0f - (progress - 0.7f) / 0.3f);
        if (t.glow > 0.01f) halos.add (p, dot * 2.0f, c.withAlpha (0.18f * t.glow * alpha));
        lit.add (p, dot, c.withAlpha (0.9f * alpha));
    }
    halos.flush (g);
    lit.flush (g);
}

juce::Colour brandColour (const Theme& t)
{
    auto usable = [] (juce::Colour c)
    {
        const float h = c.getHue(), sat = c.getSaturation(), v = c.getBrightness();
        const bool orange = h > 0.012f && h < 0.145f && sat > 0.4f;
        return ! orange && sat > 0.3f && v > 0.35f;
    };
    for (auto r : { Role::accent, Role::beam, Role::beamAlt, Role::good, Role::meterHigh })
        if (usable (t[r])) return t[r];
    return juce::Colour (0xff2ee6ff);
}

namespace
{
    struct Logo
    {
        juce::Path visual, letters, wave, markLetters, markWave;
        Logo()
        {
            auto from = [] (const char* text) { auto p = juce::Drawable::parseSVGPath (juce::String (text)); p.setUsingNonZeroWinding (false); return p; };
            visual = juce::Drawable::parseSVGPath (juce::String (logo::visual));
            letters = from (logo::letters);           wave = from (logo::wave);
            markLetters = from (logo::markLetters);   markWave = from (logo::markWave);
        }
    };
    const Logo& logoPaths()     { static const Logo l; return l; }
}

float titleWidth (float height)     { return logo::titleWidth * height * 0.01f; }

void title (juce::Graphics& g, juce::Point<float> foot, float height, const Theme& t, float glitch, float wave)
{
    const auto& l = logoPaths();
    const auto place = juce::AffineTransform::scale (height * 0.01f).translated (foot);
    if (glitch > 0.01f)
        for (auto [colour, dx, dy] : { std::tuple (0xff00e5ffu, -1.2f, 0.0f), std::tuple (0xffff2a4du, 1.2f, 0.4f) })
        {
            g.setColour (juce::Colour (colour).withAlpha (0.45f * glitch));
            for (auto* p : { &l.visual, &l.letters, &l.wave }) g.fillPath (*p, place.translated (dx, dy));
        }
    g.setColour (t[Role::label]);
    g.fillPath (l.visual, place);
    g.fillPath (l.letters, place);
    const auto colour = brandColour (t);
    if (wave < 1.0f)
    {
        g.setColour (colour.withAlpha (0.22f));
        g.fillPath (l.wave, place);
        const auto all = l.wave.getBoundsTransformed (place);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (all.withWidth (all.getWidth() * wave).getSmallestIntegerContainer());
        g.setColour (colour);
        g.fillPath (l.wave, place);
        return;
    }
    g.setColour (colour);
    g.fillPath (l.wave, place);
}

void mark (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t)
{
    const auto& l = logoPaths();
    const float k = juce::jmin (area.getWidth() / logo::markWidth, area.getHeight() / logo::markHeight);
    const auto place = juce::AffineTransform::translation (-logo::markLeft - logo::markWidth * 0.5f, -logo::markTop - logo::markHeight * 0.5f).scaled (k).translated (area.getCentre());
    g.setColour (t[Role::label]);
    g.fillPath (l.markLetters, place);
    g.setColour (brandColour (t));
    g.fillPath (l.markWave, place);
}

void splash (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t, double seconds, const juce::String& byline, const juce::String& footnote)
{
    // background: the theme's body, darkened towards the edges
    const auto base = t[Role::chassis];
    g.setColour (base);
    g.fillRect (area);
    juce::ColourGradient vignette (base.brighter (t.isLightChassis() ? 0.05f : 0.12f), area.getCentreX(), area.getCentreY(),
                                   base.darker (0.35f), area.getX(), area.getY(), true);
    g.setGradientFill (vignette);
    g.fillRect (area);

    // the name; the wave runs through its last three letters while the rest gets ready, and starts anew
    const float height = juce::jlimit (22.0f, 78.0f, juce::jmin (area.getWidth() * 0.70f / titleWidth (1.0f), area.getHeight() * 0.22f));
    const auto c = area.getCentre();
    const juce::Point<float> foot (c.x - titleWidth (height) * 0.5f, c.y + height * 0.30f);
    const float turn = juce::jmin (1.0f, (float) std::fmod (seconds, 1.5) / 0.95f);
    title (g, foot, height, t, t.grit * 0.6f, turn * turn * (3.0f - 2.0f * turn));

    // "by hyzer", smaller, centred under the name
    const auto small = titleFont (juce::jmax (11.0f, height * 0.40f)).withExtraKerningFactor (0.12f);
    g.setFont (small);
    g.setColour (t[Role::labelDim]);
    g.drawText (byline, juce::Rectangle<float> (area.getWidth(), small.getHeight() * 1.6f).withCentre ({ c.x, foot.y + height * 0.24f + small.getHeight() }),
                juce::Justification::centred, false);

    if (footnote.isNotEmpty())
    {
        g.setFont (mono (juce::jmax (9.0f, area.getHeight() * 0.035f)));
        g.setColour (t[Role::labelDim].withAlpha (0.7f));
        g.drawText (footnote, area.reduced (10.0f, 6.0f).removeFromBottom (area.getHeight() * 0.06f), juce::Justification::centredRight, false);
    }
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

//==============================================================================
Theme Theme::legible() const
{
    auto t = *this;

    // the surfaces as they are really drawn, in ordinary memory images (no window or screen needed)
    auto drawn = [] (int w, int h, auto&& paint)
    {
        juce::Image img (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
        draw::FastRenderer renderer (img, false);
        juce::Graphics g (renderer);
        paint (g);
        return img;
    };
    auto average = [] (const juce::Image& img, juce::Rectangle<int> area)
    {
        const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        area = area.getIntersection (img.getBounds());
        double r = 0, g = 0, b = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto c = bd.getPixelColour (x, y);
                r += c.getFloatRed(); g += c.getFloatGreen(); b += c.getFloatBlue();
            }
        const auto n = (double) juce::jmax (1, area.getWidth() * area.getHeight());
        return juce::Colour::fromFloatRGBA ((float) (r / n), (float) (g / n), (float) (b / n), 1.0f);
    };

    const auto card = drawn (190, 110, [&] (juce::Graphics& g)
    {
        draw::chassis (g, { 0.0f, 0.0f, 190.0f, 110.0f }, t);
        draw::card (g, { 1.0f, 1.0f, 188.0f, 108.0f }, t);
    });
    const auto body = drawn (190, 380, [&] (juce::Graphics& g) { draw::chassis (g, { 0.0f, 0.0f, 190.0f, 380.0f }, t); });
    const auto display = drawn (260, 150, [&] (juce::Graphics& g)
    {
        const juce::Rectangle<float> r { 0.0f, 0.0f, 260.0f, 150.0f };
        draw::chassis (g, r, t);
        draw::screenOverlay (g, draw::screen (g, r.reduced (1.0f), t), t);
    });

    // where small text sits on them: along the top (titles) and along the bottom (scales, maxima, units)
    const juce::Colour cards[]   = { average (card, { 14, 8, 130, 12 }), average (card, { 14, 86, 130, 14 }) };
    const juce::Colour bodies[]  = { average (body, { 14, 6, 160, 24 }), average (body, { 14, 350, 160, 24 }) };
    const juce::Colour screens[] = { average (display, { 16, 10, 220, 12 }), average (display, { 16, 60, 220, 20 }), average (display, { 16, 126, 220, 12 }) };

    // the surface on which `c` is hardest to read
    auto hardest = [] (juce::Colour c, auto&... groups)
    {
        juce::Colour worst;
        float least = 1.0e9f;
        auto look = [&] (auto& group) { for (auto s : group) if (const float k = draw::contrast (c.withAlpha (1.0f), s); k < least) { least = k; worst = s; } };
        (look (groups), ...);
        return worst;
    };
    t.cardSeen   = hardest (t[Role::label], cards);
    t.bodySeen   = hardest (t[Role::label], bodies);
    t.screenSeen = hardest (t[Role::screenText], screens);

    t[Role::label]    = draw::readable (draw::readable (t[Role::label], t.cardSeen, 6.0f), t.bodySeen, 6.0f);
    t[Role::labelDim] = draw::readable (draw::readable (t[Role::labelDim], t.cardSeen), t.bodySeen);
    // the strokes of thin, small figures are narrower than a pixel: drawn, they keep about 60 % of the contrast
    t.figureText      = draw::readable (draw::readable (t[Role::labelDim], t.cardSeen, 7.5f), t.bodySeen, 7.5f);
    t.axisText        = draw::readable (t[Role::screenText].withAlpha (0.55f), t.screenSeen, 8.2f);
    t.captionText     = draw::readable (t[Role::screenText].withAlpha (0.70f), t.screenSeen, 6.0f);
    return t;
}

} // namespace suite
