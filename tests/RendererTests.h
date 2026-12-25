#pragma once
/** Our fast renderer against JUCE's: the same drawings must come out the same (to the eye: a few levels at the edges). */
struct RendererTests
{
    static double worstMean (const juce::Image& a, const juce::Image& b, int& worst)
    {
        const juce::Image::BitmapData x (a, juce::Image::BitmapData::readOnly), y (b, juce::Image::BitmapData::readOnly);
        double sum = 0; worst = 0;
        for (int j = 0; j < x.height; ++j)
            for (int i = 0; i < x.width * x.pixelStride; ++i)            // as they lie there: premultiplied
            {
                const int d = std::abs (x.getLinePointer (j)[i] - y.getLinePointer (j)[i]);
                sum += d; worst = juce::jmax (worst, d);
            }
        return sum / (x.width * x.pixelStride * x.height);
    }

    static void drawing (juce::Graphics& g, int which, const juce::Image& picture, const juce::Image& glass)
    {
        juce::Random r (which * 977 + 5);
        auto rnd = [&r] (float a, float b) { return a + (b - a) * r.nextFloat(); };
        auto colour = [&] { return juce::Colour::fromFloatRGBA (r.nextFloat(), r.nextFloat(), r.nextFloat(), r.nextBool() ? 1.0f : rnd (0.1f, 1.0f)); };
        for (int round = 0; round < 3; ++round)
        {
            juce::Graphics::ScopedSaveState state (g);
            const int kind = which % 12;
            if (kind == 7)  { juce::Path c; c.addRoundedRectangle (20.0f, 14.0f, 250.0f, 160.0f, 18.0f); g.reduceClipRegion (c); }
            if (kind == 8)  { g.excludeClipRegion ({ 40, 40, 60, 30 }); g.excludeClipRegion ({ 150, 90, 70, 60 }); juce::Path c; c.addEllipse (10.0f, 10.0f, 260.0f, 170.0f); g.reduceClipRegion (c); }
            if (kind == 9)  g.addTransform (juce::AffineTransform::scale (1.37f, 0.83f).translated (3.3f, 7.1f));
            if (kind == 10) g.addTransform (juce::AffineTransform::rotation (0.3f, 100.0f, 80.0f));
            if (kind == 11) { juce::Path c; c.addStar ({ 140.0f, 95.0f }, 6, 40.0f, 110.0f, 0.2f); g.reduceClipRegion (c); g.reduceClipRegion (juce::Rectangle<int> (30, 20, 200, 120)); juce::Path c2; c2.addEllipse (60.0f, 20.0f, 160.0f, 140.0f); g.reduceClipRegion (c2); }
            for (int i = 0; i < 14; ++i)
            {
                g.setColour (colour());
                if (i % 5 == 4)
                    g.setGradientFill (r.nextBool() ? juce::ColourGradient (colour(), rnd (0, 250), rnd (0, 150), colour(), rnd (0, 280), rnd (0, 180), r.nextBool())
                                                    : juce::ColourGradient::vertical (colour(), 0.0f, colour(), 180.0f));
                if (which >= 48 && i % 3 != 2)          // the textures of the windows and displays: a picture repeated
                    g.setTiledImageFill (r.nextBool() ? glass : picture, r.nextInt (90) - 40, r.nextInt (60) - 30, r.nextBool() ? 1.0f : rnd (0.1f, 1.0f));
                juce::Path p;
                switch ((kind + i) % 9)
                {
                    case 0: p.addTriangle (rnd (-40, 300), rnd (-40, 220), rnd (-40, 300), rnd (-40, 220), rnd (-40, 300), rnd (-40, 220)); g.fillPath (p); break;
                    case 1: p.addStar ({ rnd (0, 280), rnd (0, 190) }, 5, 12.0f, rnd (20, 60), rnd (0, 3)); p.addEllipse (rnd (0, 200), rnd (0, 150), 50.0f, 40.0f); p.setUsingNonZeroWinding (i % 2 == 0); g.fillPath (p); break;
                    case 2: g.fillRect (rnd (-10, 250), rnd (-10, 170), rnd (0.3f, 90), rnd (0.3f, 60)); break;
                    case 3: g.drawLine (rnd (0, 280), rnd (0, 190), rnd (0, 280), rnd (0, 190), rnd (0.5f, 4.0f)); break;
                    case 4: p.startNewSubPath (rnd (0, 280), rnd (0, 190)); for (int k = 0; k < 12; ++k) p.lineTo (rnd (0, 280), rnd (0, 190)); g.strokePath (p, juce::PathStrokeType (rnd (0.7f, 3.0f))); break;
                    case 5: g.setFont (suite::mono (rnd (9, 30))); g.drawText ("Aq -14.0 LUFS", juce::Rectangle<float> (rnd (0, 120), rnd (0, 160), 200.0f, 30.0f), juce::Justification::centred, false); break;
                    case 6: g.fillEllipse (rnd (-20, 250), rnd (-20, 170), rnd (3, 90), rnd (3, 90)); g.drawRoundedRectangle (rnd (0, 200), rnd (0, 150), 70.0f, 40.0f, 9.0f, 1.3f); break;
                    case 7: g.drawImage (picture, juce::Rectangle<float> ((float) r.nextInt (120), (float) r.nextInt (80), rnd (30, 160), rnd (30, 110))); break;
                    default: g.setOpacity (r.nextBool() ? 1.0f : 0.6f); g.drawImageAt (glass, r.nextInt (120), r.nextInt (80)); break;
                }
            }
        }
    }

    static void run (bool& ok, double limit = 1.0)
    {
        juce::Image picture (juce::Image::RGB, 60, 40, true, juce::SoftwareImageType()), glass (juce::Image::ARGB, 130, 90, true, juce::SoftwareImageType());
        { juce::Graphics g (picture); g.setGradientFill ({ juce::Colours::orange, 0, 0, juce::Colours::blue, 60, 40, false }); g.fillAll(); }
        { juce::Graphics g (glass); g.setGradientFill ({ juce::Colours::white.withAlpha (0.8f), 0, 0, juce::Colours::black.withAlpha (0.0f), 130, 90, false }); g.fillAll(); g.setColour (juce::Colours::red); g.fillEllipse (30, 20, 50, 50); }
        double worstOfAll = 0;
        for (auto format : { juce::Image::RGB, juce::Image::ARGB })
            for (bool anyThread : { false, true })
                for (int which = 0; which < 72; ++which)
                {
                    juce::Image a (format, 287, 191, true, juce::SoftwareImageType()), b (format, 287, 191, true, juce::SoftwareImageType());
                    for (auto* im : { &a, &b })
                    {
                        std::unique_ptr<juce::LowLevelGraphicsContext> c;
                        if (im == &a) c = std::make_unique<juce::LowLevelGraphicsSoftwareRenderer> (*im);
                        else          c = std::make_unique<suite::draw::FastRenderer> (*im, anyThread);
                        juce::Graphics g (*c);
                        if (format == juce::Image::RGB || which % 2 == 0) g.fillAll (juce::Colour (0xff223344));
                        drawing (g, which, picture, glass);
                    }
                    int worst = 0;
                    const double mean = worstMean (a, b, worst);
                    worstOfAll = juce::jmax (worstOfAll, mean);
                    if (mean > limit)
                    {
                        ok = false;
                        std::printf ("FAIL renderer: drawing %d (%s%s) differs from JUCE's by %.2f levels on average, %d at worst\n", which, format == juce::Image::RGB ? "rgb" : "argb", anyThread ? ", any thread" : "", mean, worst);
                        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("RENDERER_OUT", {}); dir.isNotEmpty())
                            for (auto* im : { &a, &b })
                            {
                                juce::File f (juce::File (dir).getChildFile ("r" + juce::String (which) + (format == juce::Image::RGB ? "rgb" : "argb") + (im == &a ? "_juce.png" : "_ours.png")));
                                f.deleteFile();
                                juce::FileOutputStream out (f);
                                juce::PNGImageFormat().writeImageToStream (*im, out);
                            }
                    }
                }
        // a whole picture stretched, against JUCE's own way
        for (auto size : { juce::Point<int> (120, 80), juce::Point<int> (119, 81), juce::Point<int> (101, 66), juce::Point<int> (173, 97), juce::Point<int> (60, 40) })
        {
            juce::Image a (juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType()), b (a.createCopy());
            {
                juce::Graphics g (a);
                g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                g.drawImageTransformed (picture, juce::AffineTransform::scale ((float) size.x / 60.0f, (float) size.y / 40.0f));
            }
            const bool done = suite::draw::stretched (picture, b);
            int worst = 0;
            const auto inside = a.getBounds().reduced (4);          // (JUCE lets the outermost pixels fade into nothing)
            const double mean = worstMean (a.getClippedImage (inside).createCopy(), b.getClippedImage (inside).createCopy(), worst);
            if (! done || mean > 1.6 || worst > 5) { ok = false; std::printf ("FAIL renderer: a stretched picture (%d x %d) differs from JUCE's by %.2f levels on average, %d at worst\n", size.x, size.y, mean, worst); }
        }
        std::printf ("renderer: 288 drawings against JUCE's, at worst %.2f levels apart on average%s\n", worstOfAll, ok ? "" : " - NOT ok");
    }
};
