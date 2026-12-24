// Visualhzr Preview — runs the plugin with a synthetic programme signal (no audio
// device needed) and optionally saves screenshots.  Used for development,
// visual regression checks and marketing images.

#include <juce_audio_formats/juce_audio_formats.h>
#include <PluginProcessor.h>
#if ! JUCE_WINDOWS
 #include <sys/resource.h>
#endif
#include <ui/PluginEditor.h>
#include <ui/Workspace.h>
#include <ui/WindowGroup.h>

/** CPU time this process has used (user + system), in seconds: what a run really costs, whatever the
    screen or the X server make a frame wait for. */
static double processCpuSeconds()
{
   #if JUCE_WINDOWS
    return 0.0;
   #else
    rusage u {};
    getrusage (RUSAGE_SELF, &u);
    return (double) u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1.0e-6 + (double) u.ru_stime.tv_sec + u.ru_stime.tv_usec * 1.0e-6;
   #endif
}

namespace
{
//==============================================================================
/** A small 120 BPM groove: kick, snare, hats, bass and a stereo pad. */
class ProgrammeSignal
{
public:
    double sr = 48000.0;
    bool hot = false, phaseIssue = false;
    juce::AudioBuffer<float> file;      // if set, this file is looped instead of the groove
    int filePos = 0;

    bool loadFile (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return false;
        file.setSize (2, (int) r->lengthInSamples);
        r->read (&file, 0, (int) r->lengthInSamples, 0, true, true);
        sr = r->sampleRate;
        return true;
    }

    void render (float* L, float* R, int n)
    {
        if (file.getNumSamples() > 0)
        {
            for (int i = 0; i < n; ++i, filePos = (filePos + 1) % file.getNumSamples())
            {
                L[i] = file.getSample (0, filePos);
                R[i] = file.getSample (1, filePos);
            }
            return;
        }

        const double beat = 60.0 / 120.0;
        static const double roots[] = { 55.0, 43.654, 65.406, 48.999 };
        static const double chord[][3] = { { 220.0, 261.63, 329.63 }, { 174.61, 220.0, 261.63 }, { 261.63, 329.63, 392.0 }, { 196.0, 246.94, 293.66 } };

        for (int i = 0; i < n; ++i, t += 1.0 / sr)
        {
            const auto barPos = std::fmod (t, beat * 4.0);
            const auto bar = (int) std::fmod (t / (beat * 4.0), 4.0);
            const auto inBeat = std::fmod (t, beat);
            const auto beatIdx = (int) (barPos / beat);
            const auto in8th = std::fmod (t, beat * 0.5);

            // kick
            const auto kEnv = std::exp (-inBeat * 14.0);
            kickPhase += juce::MathConstants<double>::twoPi * (48.0 + 90.0 * std::exp (-inBeat * 30.0)) / sr;
            const auto kick = std::sin (kickPhase) * kEnv * 0.85;

            // snare on 2 & 4
            const auto sEnv = (beatIdx % 2 == 1) ? std::exp (-inBeat * 18.0) : 0.0;
            const auto noise = rng.nextDouble() * 2.0 - 1.0;
            const auto snare = (noise * 0.5 + std::sin (juce::MathConstants<double>::twoPi * 185.0 * inBeat) * 0.5) * sEnv * 0.5;

            // hats (high-passed noise)
            const auto hEnv = std::exp (-in8th * 60.0);
            const auto hp = noise - lastNoise; lastNoise = noise;
            const auto hat = hp * hEnv * 0.12;

            // bass: filtered saw
            bassPhase += roots[bar] / sr; bassPhase -= std::floor (bassPhase);
            const auto saw = bassPhase * 2.0 - 1.0;
            bassLp += (saw - bassLp) * 0.02;
            const auto bass = bassLp * 0.5 * (0.6 + 0.4 * std::exp (-in8th * 6.0));

            // pad: detuned between L and R for width
            double padL = 0, padR = 0;
            for (int k = 0; k < 3; ++k)
            {
                padPhaseL[k] += chord[bar][k] / sr;        padPhaseL[k] -= std::floor (padPhaseL[k]);
                padPhaseR[k] += chord[bar][k] * 1.004 / sr; padPhaseR[k] -= std::floor (padPhaseR[k]);
                padL += std::sin (juce::MathConstants<double>::twoPi * padPhaseL[k]);
                padR += std::sin (juce::MathConstants<double>::twoPi * padPhaseR[k]);
            }
            const auto trem = 0.75 + 0.25 * std::sin (t * 1.3);
            padL *= 0.06 * trem; padR *= 0.06 * trem;
            if (phaseIssue) padR = -padL * 1.6;

            auto l = kick + snare * 0.9 + hat * 0.6 + bass + padL;
            auto r = kick + snare * 0.9 + hat * 1.0 + bass + padR;

            const auto gain = hot ? 2.6 : 0.5;
            l *= gain; r *= gain;
            if (hot) { l = std::tanh (l * 1.2) * 1.12; r = std::tanh (r * 1.2) * 1.12; }
            L[i] = (float) l; R[i] = (float) r;
        }
    }

private:
    double t = 0, kickPhase = 0, bassPhase = 0, bassLp = 0, lastNoise = 0;
    double padPhaseL[3] {}, padPhaseR[3] {};
    juce::Random rng { 1234 };
};

//==============================================================================
class AudioPump : private juce::HighResolutionTimer
{
public:
    AudioPump (visualhzr::VisualhzrProcessor& p, ProgrammeSignal& s) : proc (p), sig (s)
    {
        proc.setPlayConfigDetails (2, 2, sig.sr, block);
        proc.prepareToPlay (sig.sr, block);
        buffer.setSize (2, block);
        start = juce::Time::getMillisecondCounterHiRes();
        startTimer (5);
    }
    ~AudioPump() override   { stopTimer(); }

    std::atomic<bool> running { true };

private:
    void hiResTimerCallback() override
    {
        if (! running) return;
        const auto due = (juce::int64) ((juce::Time::getMillisecondCounterHiRes() - start) * 0.001 * sig.sr);
        while (rendered + block <= due)
        {
            sig.render (buffer.getWritePointer (0), buffer.getWritePointer (1), block);
            proc.processBlock (buffer, midi);
            rendered += block;
        }
    }

    visualhzr::VisualhzrProcessor& proc;
    ProgrammeSignal& sig;
    static constexpr int block = 512;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    double start = 0;
    juce::int64 rendered = 0;
};

//==============================================================================
struct FrameDriver : private juce::Timer
{
    explicit FrameDriver (std::function<void()> f) : fn (std::move (f))   { startTimerHz (60); }
    ~FrameDriver() override   { stopTimer(); }
    void timerCallback() override   { fn(); }
    std::function<void()> fn;
};

class PreviewApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Visualhzr Preview"; }
    const juce::String getApplicationVersion() override { return "0.1"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String& cmd) override
    {
        args = juce::StringArray::fromTokens (cmd, true);
        auto arg = [this] (const juce::String& k, const juce::String& def = {}) {
            const auto i = args.indexOf (k);
            return i >= 0 && i + 1 < args.size() ? args[i + 1].unquoted() : def;
        };

        juce::Desktop::setMousePosition ({ 4000, 4000 });   // no hover/tooltips in screenshots
        juce::SharedResourcePointer<suite::ThemeManager> tm;
        juce::SharedResourcePointer<suite::Fonts> fontsKeepAlive;   // as the plugin does
        tm->getSuiteSettings().setValue ("guideSeen3", ! args.contains ("--first-run"));
        if (auto name = arg ("--theme"); name.isNotEmpty())
            for (auto& t : tm->getAllThemes())
                if (t.name.equalsIgnoreCase (name)) tm->setCurrent (t);

        if (auto h = arg ("--hud"); h.isNotEmpty())
        {
            auto th = tm->current();
            th.hud = h.getIntValue() != 0;
            tm->setCurrent (th);
        }

        if (args.contains ("--bench-anim"))
        {
            // one theme's Art scene over time with a synthetic song (frames every 2 s)
            const auto name = arg ("--bench-anim");
            auto themes = tm->getAllThemes();
            auto t = themes[0];
            for (auto& th : themes) if (th.name == name) t = th.legible();      // as the windows draw it
            const auto sz = arg ("--anim-size", "620x420");
            juce::Image img (juce::Image::RGB, sz.upToFirstOccurrenceOf ("x", false, true).getIntValue(),
                             sz.fromFirstOccurrenceOf ("x", false, true).getIntValue(), true, juce::SoftwareImageType());
            suite::scene::State st;
            suite::scene::Input in;
            if (auto who = arg ("--intruder"); who.isNotEmpty())
            {
                // the comic's rare visitor, forced in at frame 90 (ox, donkey, oxhead, donkeyhead)
                st.intruderStart = 10.0 + 90.0 / 30.0;
                st.nextIntruder = 1.0e9;
                st.intruderOx = who.startsWith ("ox");
                st.intruderHeadOnly = who.endsWith ("head");
            }
            const auto dir = juce::File (arg ("--bench-out"));
            double ms = 0.0; int n = 0;
            const int numFrames = arg ("--frames", "720").getIntValue();
            for (int i = 0; i < numFrames; ++i)
            {
                in.seconds = 10.0 + i / 30.0;
                const float song = i < 60 ? 0.0f : 0.5f + 0.4f * std::sin ((float) i / 90.0f);
                in.silent = song <= 0.0f;
                in.level = song; in.low = song * (0.7f + 0.3f * std::sin ((float) i * 0.21f)); in.mid = song * 0.6f; in.high = song * 0.5f;
                in.beat = (i % 15 == 0 && song > 0.0f) ? 1.0f : in.beat * 0.8f;
                in.clip = (i % 240) == 200;
                for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = song * (0.8f - 0.5f * (float) b / 24.0f + 0.2f * std::sin ((float) b + (float) i * 0.1f));
                for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = song * std::sin ((float) k * 0.4f + (float) i * 0.3f);
                in.vuL = song > 0.0f ? -14.0f + 16.0f * song * (0.7f + 0.3f * std::sin ((float) i * 0.13f)) : -40.0f;
                in.vuR = song > 0.0f ? -14.0f + 16.0f * song * (0.7f + 0.3f * std::cos ((float) i * 0.11f)) : -40.0f;
                juce::Graphics g (img);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                if (! args.contains ("--no-target")) { st.target = &img; st.targetXf = {}; }   // as the Art monitor does
                suite::scene::paint (g, img.getBounds().toFloat(), t, in, st, t.artKind(), false);
                ms += juce::Time::getMillisecondCounterHiRes() - t0; ++n;
                if (args.contains ("--realtime")) juce::Thread::sleep (juce::jmax (0, 33 - (int) (juce::Time::getMillisecondCounterHiRes() - t0)));
                const int every = juce::jmax (1, arg ("--every", "60").getIntValue());
                const int from = arg ("--from", "0").getIntValue(), to = arg ("--to", "100000").getIntValue();
                if (i % every == every - 1 && i >= from && i <= to && dir.isDirectory())
                {
                    juce::FileOutputStream os (dir.getChildFile ("anim_" + juce::String (i).paddedLeft ('0', 4) + ".png"));
                    os.setPosition (0); os.truncate();
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
            }
            std::printf ("%s: %.2f ms/frame\n", t.name.toRawUTF8(), ms / n);
            quit();
            return;
        }

        if (args.contains ("--bench-roam"))
        {
            // Boi Burro visiting a group of windows: renders a fake "screen" with four bodies
            auto themes = tm->getAllThemes();
            auto t = themes[0];
            for (auto& th : themes) if (th.artKind() == suite::scene::farm) t = th;
            const juce::Rectangle<float> home (380, 120, 440, 300), left (100, 120, 280, 300), right (820, 120, 300, 220), below (820, 340, 300, 160);
            const auto scene = home.reduced (8.0f).withTrimmedTop (16.0f);
            std::vector<suite::scene::Roam::Window> others { { left }, { right }, { below } };
            suite::scene::Roam roam;
            suite::scene::State st;
            suite::scene::Input in;
            in.silent = false; in.level = 0.6f; in.low = 0.9f; in.mid = 0.5f; in.high = 0.6f;
            juce::Image img (juce::Image::RGB, 1220, 540, true, juce::SoftwareImageType());
            juce::Image sceneImg (juce::Image::RGB, (int) scene.getWidth(), (int) scene.getHeight(), true, juce::SoftwareImageType());
            const auto dir = juce::File (arg ("--bench-out"));
            int shot = 0;
            double paintMs = 0.0; int paints = 0;
            for (int i = 0; i < 30 * 40; ++i)          // 40 s at 30 fps
            {
                in.seconds = 10.0 + i / 30.0;
                in.beat = (i % 15 == 0) ? 1.0f : in.beat * 0.8f;
                in.clip = (i % 300) == 200;
                {
                    juce::Graphics sg (sceneImg);
                    suite::scene::paint (sg, sceneImg.getBounds().toFloat(), t, in, st, suite::scene::farm, false);
                }
                roam.update (scene, home, others, in, st);
                const bool wanted = i % 45 == 0;
                if (! wanted) continue;
                juce::Graphics g (img);
                g.fillAll (juce::Colour (0xff202020));
                for (auto r : { left, right, below })
                {
                    g.setColour (juce::Colour (0xff0b0f14));
                    g.fillRect (r.reduced (1.0f));
                    g.setColour (juce::Colour (0xff3a4048));
                    g.drawRect (r, 1.0f);
                }
                g.setColour (juce::Colour (0xff0b0f14));
                g.fillRect (home);
                g.drawImageAt (sceneImg, (int) scene.getX(), (int) scene.getY());
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                for (auto r : { home, left, right, below })
                    roam.paint (g, r);
                paintMs += juce::Time::getMillisecondCounterHiRes() - t0; ++paints;
                g.setColour (juce::Colours::white);
                g.setFont (14.0f);
                g.drawText (juce::String (in.seconds - 10.0, 1) + " s", 10, 10, 100, 20, juce::Justification::left);
                if (dir.isDirectory())
                {
                    juce::FileOutputStream os (dir.getChildFile ("roam_" + juce::String (shot++).paddedLeft ('0', 3) + ".png"));
                    os.setPosition (0); os.truncate();
                    juce::PNGImageFormat().writeImageToStream (img, os);
                }
            }
            std::printf ("roam paint (4 windows): %.2f ms\n", paintMs / juce::jmax (1, paints));
            quit();
            return;
        }

        if (args.contains ("--bench-bg"))
        {
            // the background exactly as the workspace's scene thread draws it: 1280x800 at 0.7, with and
            // without the tiny rotation that keeps glyph drawing off the shared glyph cache
            for (const auto& t : tm->getAllThemes())
            {
                const int W = 1280, H = 800; const float k = 0.7f;
                double ms[2] {};
                for (int mode = 0; mode < 2; ++mode)
                {
                    juce::Image img (juce::Image::RGB, juce::roundToInt (W * k), juce::roundToInt (H * k), true, juce::SoftwareImageType());
                    suite::scene::State st; st.softwareImages = true;
                    suite::scene::Input in;
                    in.silent = false; in.level = 0.6f; in.low = 0.7f; in.mid = 0.5f; in.high = 0.4f;
                    for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.75f - 0.5f * (float) b / 24.0f + 0.2f * std::sin ((float) b);
                    double total = 0.0;
                    for (int i = 0; i < 45; ++i)
                    {
                        in.seconds = 10.0 + i / 24.0;
                        juce::Graphics g (img);
                        auto tr = juce::AffineTransform::scale (k);
                        if (mode == 0) tr = tr.rotated (1.0e-6f);
                        g.addTransform (tr);
                        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);     // as the scene thread does
                        const auto t0 = juce::Time::getMillisecondCounterHiRes();
                        suite::scene::paint (g, { 0.0f, 0.0f, (float) W, (float) H }, t, in, st, t.scene, true, true);
                        if (i >= 5) total += juce::Time::getMillisecondCounterHiRes() - t0;
                    }
                    ms[mode] = total / 40.0;
                }
                std::printf ("bg %-14s rotated %6.2f ms   plain scale %6.2f ms\n", t.name.toRawUTF8(), ms[0], ms[1]);
                std::fflush (stdout);
            }
            quit();
            return;
        }

        if (args.contains ("--bench-scenes"))
        {
            // CPU cost of one frame of every theme scene (full window, panel-sized and background)
            for (const auto& t : tm->getAllThemes())
            {
                const int kind = t.artKind();
                // a panel, the top strip, a tall side window, and the background (at the renderer's ~0.6 scale)
                const bool allSizes = args.contains ("--all-sizes");
                std::vector<juce::Rectangle<int>> sizes { { 0, 0, 620, 420 } };
                if (allSizes) { sizes.push_back ({ 0, 0, 950, 135 }); sizes.push_back ({ 0, 0, 300, 700 }); sizes.push_back ({ 0, 0, 1152, 640 }); }
                for (auto size : sizes)
                {
                    juce::Image img (juce::Image::RGB, size.getWidth(), size.getHeight(), true, juce::SoftwareImageType());
                    juce::Graphics g (img);
                    suite::scene::State st;
                    suite::scene::Input in;
                    in.silent = false; in.level = 0.6f; in.low = 0.7f; in.mid = 0.5f; in.high = 0.4f;
                    for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.75f - 0.5f * (float) b / 24.0f + 0.2f * std::sin ((float) b);
                    for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = std::sin ((float) k * 0.4f);
                    for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = 0.8f * std::sin ((float) k * 0.15f); in.right[k] = 0.7f * std::sin ((float) k * 0.1f + 0.6f); }
                    const int frames = 60;
                    double total = 0.0;
                    for (int i = 0; i < frames + 5; ++i)
                    {
                        in.seconds = 10.0 + i / 60.0;
                        in.beat = (i % 20 == 0) ? 1.0f : in.beat * 0.8f;
                        const auto t0 = juce::Time::getMillisecondCounterHiRes();
                        const bool bgSize = size.getWidth() > 1000;
                        suite::scene::paint (g, size.toFloat(), t, in, st, bgSize ? t.scene : kind, bgSize);
                        if (i >= 5) total += juce::Time::getMillisecondCounterHiRes() - t0;
                    }
                    std::printf ("%-14s %4dx%-4d  %.2f ms/frame\n", t.name.toRawUTF8(), size.getWidth(), size.getHeight(), total / frames);
                    if (auto dir = arg ("--bench-out"); dir.isNotEmpty())
                    {
                        juce::FileOutputStream os (juce::File (dir).getChildFile (t.name.replaceCharacter (' ', '_') + "_" + juce::String (size.getWidth()) + ".png"));
                        os.setPosition (0); os.truncate();
                        juce::PNGImageFormat().writeImageToStream (img, os);
                    }
                }
            }
            {
                juce::Image img (juce::Image::RGB, 1280, 720, true, juce::SoftwareImageType());
                juce::Image src (juce::Image::RGB, 1280, 720, true, juce::SoftwareImageType());
                juce::Graphics g (img);
                auto bench = [&] (const char* name, std::function<void()> fn)
                {
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 30; ++i) fn();
                    std::printf ("  %-34s %.2f ms\n", name, (juce::Time::getMillisecondCounterHiRes() - t0) / 30.0);
                };
                bench ("linear gradient 1280x720", [&] { g.setGradientFill (juce::ColourGradient (juce::Colours::red, 0, 0, juce::Colours::blue, 0, 720, false)); g.fillRect (0, 0, 1280, 720); });
                {
                    // the building blocks a scene can choose between (all onto an opaque software image)
                    juce::Image argb (juce::Image::ARGB, 1280, 720, true, juce::SoftwareImageType());
                    { juce::Graphics ag (argb); ag.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), 0, 250, juce::Colours::white.withAlpha (0.35f), 0, 720, false)); ag.fillAll(); }
                    juce::Image half (juce::Image::ARGB, 640, 360, true, juce::SoftwareImageType());
                    { juce::Graphics hg (half); hg.drawImage (argb, half.getBounds().toFloat()); }
                    bench ("ARGB blit 1280x720 (translucent)", [&] { g.drawImageAt (argb, 0, 0); });
                    bench ("ARGB blit, opacity 0.5", [&] { g.setOpacity (0.5f); g.drawImageAt (argb, 0, 0); g.setOpacity (1.0f); });
                    bench ("ARGB half-res x2, low quality", [&] { g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality); g.drawImageTransformed (half, juce::AffineTransform::scale (2.0f)); g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality); });
                    bench ("ARGB half-res x2, medium quality", [&] { g.drawImageTransformed (half, juce::AffineTransform::scale (2.0f)); });
                    bench ("translucent linear gradient fill", [&] { g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), 0, 250, juce::Colours::white.withAlpha (0.35f), 0, 720, false)); g.fillRect (0, 0, 1280, 720); });
                    bench ("translucent radial gradient fill", [&] { g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.3f), 640, 360, juce::Colours::white.withAlpha (0.0f), 1000, 360, true)); g.fillRect (0, 0, 1280, 720); });
                    bench ("translucent solid fillRect", [&] { g.setColour (juce::Colours::white.withAlpha (0.2f)); g.fillRect (0, 0, 1280, 720); });
                    bench ("translucent solid ellipse 700", [&] { g.setColour (juce::Colours::white.withAlpha (0.2f)); g.fillEllipse (290, 10, 700, 700); });
                }
                bench ("image blit 1280x720", [&] { g.drawImageAt (src, 0, 0); });
                juce::Path p; p.startNewSubPath (0, 300); for (int i = 0; i < 1700; ++i) p.lineTo ((float) (i % 1280), 300.0f + (float) ((i * 37) % 200));
                bench ("stroke 1700 segs w=3.5", [&] { g.setColour (juce::Colours::cyan.withAlpha (0.2f)); g.strokePath (p, juce::PathStrokeType (3.5f)); });
                bench ("stroke 1700 segs w=1.2", [&] { g.setColour (juce::Colours::cyan); g.strokePath (p, juce::PathStrokeType (1.2f)); });
            }
            quit();
            return;
        }

        if (args.contains ("--bench-startup"))
        {
            // how long until the plugin window is on screen with real content (one theme per run)
            auto ms = [] { return juce::Time::getMillisecondCounterHiRes(); };
            if (args.contains ("--parts"))
            {
                const auto a = ms();
                juce::SharedResourcePointer<suite::Textures> tex;
                const auto b = ms();
                juce::ignoreUnused (suite::mono (12.0f), suite::labelFont (12.0f, true));
                const auto c = ms();
                std::printf ("textures %.1f ms, fonts %.1f ms\n", b - a, c - b);
            }
            const auto t0 = ms();
            auto p = std::make_unique<visualhzr::VisualhzrProcessor>();
            p->prepareToPlay (48000.0, 512);
            const auto t1 = ms();
            std::unique_ptr<juce::AudioProcessorEditor> e (p->createEditor());
            const auto t2 = ms();
            auto img1 = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);     // the waiting screen
            const auto t3 = ms();
            if (auto f = arg ("--shot"); f.isNotEmpty())
            {
                auto big = e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f);
                juce::File (f).deleteFile();
                juce::FileOutputStream os { juce::File (f) };
                juce::PNGImageFormat().writeImageToStream (big, os);
            }
            auto* ed = dynamic_cast<visualhzr::VisualhzrEditor*> (e.get());
            ed->driveFrame();                                                            // builds the panels
            auto img2 = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
            const auto t4 = ms();
            std::printf ("%-14s processor %.1f ms | editor %.1f ms | splash on screen after %.1f ms | content ready after %.1f ms\n",
                         tm->current().name.toRawUTF8(), t1 - t0, t2 - t1, t3 - t0, t4 - t0);
            e.reset();
            p.reset();
            quit();
            return;
        }

        proc = std::make_unique<visualhzr::VisualhzrProcessor>();
        auto& s = proc->settings;
        if (auto v = arg ("--page"); v.isNotEmpty())  s.set (visualhzr::id::page, v.getIntValue());
        if (auto v = arg ("--view"); v.isNotEmpty())  s.set (visualhzr::id::viewA, v.getIntValue());
        if (auto v = arg ("--viewB"); v.isNotEmpty()) s.set (visualhzr::id::viewB, v.getIntValue());
        s.set (visualhzr::id::split, args.contains ("--split"));
        if (auto v = arg ("--target"); v.isNotEmpty()) s.set (visualhzr::id::target, v.getIntValue());
        if (auto v = arg ("--specMode"); v.isNotEmpty()) s.set (visualhzr::id::specMode, v.getIntValue());
        if (auto v = arg ("--size"); v.isNotEmpty())
        {
            s.set (visualhzr::id::width, v.upToFirstOccurrenceOf ("x", false, true).getIntValue());
            s.set (visualhzr::id::height, v.fromFirstOccurrenceOf ("x", false, true).getIntValue());
        }

        if (auto w = arg ("--wav"); w.isNotEmpty())
            signal.loadFile (juce::File::getCurrentWorkingDirectory().getChildFile (w));
        signal.hot = args.contains ("--hot");
        signal.phaseIssue = args.contains ("--phase");
        pump = std::make_unique<AudioPump> (*proc, signal);

        window = std::make_unique<juce::DocumentWindow> ("Visualhzr Preview", juce::Colours::black, juce::DocumentWindow::allButtons);
        window->setUsingNativeTitleBar (false);
        window->setTitleBarHeight (0);
        editor.reset (proc->createEditor());
        window->setContentNonOwned (editor.get(), true);
        window->setTopLeftPosition (0, 0);
        window->setVisible (true);
        if (args.contains ("--overlay-help"))
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get()))
                e->keyPressed (juce::KeyPress ('h', {}, 'h'));
        if (args.contains ("--overlay-settings"))
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get()))
                e->keyPressed (juce::KeyPress ('g', {}, 'g'));
        if (args.contains ("--overlay-theme"))
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get()))
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                e->keyPressed (juce::KeyPress ('t', {}, 't'));   // the theme selector's shortcut
                juce::ignoreUnused (e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f));
                std::printf ("theme selector opened and drawn in %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - t0);
                std::fflush (stdout);
            }
        // a virtual X server may never send a refresh signal: drive the frames ourselves
        // ...and paint offscreen (a headless X server may not flush repaints), so animations advance like on screen
        const bool benchUi = args.contains ("--bench-ui") || args.contains ("--soak");
        frameDriver = std::make_unique<FrameDriver> ([this, benchUi]
        {
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get()))
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                e->driveFrame();
                if (benchUi)
                {
                    // like the real app: paint only what the frame invalidated
                    if (auto* peer = e->getPeer()) peer->performAnyPendingRepaintsNow();
                }
                else if ((++drivenFrames & 1) == 0) juce::ignoreUnused (e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f));
                if (benchUi && juce::Time::getMillisecondCounterHiRes() > benchStart)
                {
                    const auto dt = juce::Time::getMillisecondCounterHiRes() - t0;
                    benchMs += dt;
                    ++benchFrames;
                    soakMs += dt; ++soakFrames; soakMax = juce::jmax (soakMax, dt);
                }
            }
        });
        if (args.contains ("--soak"))
        {
            // a long run: every --soak-every seconds, the interface's cost per frame (mean and worst) and the
            // process's memory; with --soak-cycle the theme and page change every interval (round the list)
            benchStart = juce::Time::getMillisecondCounterHiRes() + 2000.0;
            const auto secs = juce::jmax (10.0, arg ("--soak").getDoubleValue());
            const int every = juce::jmax (2, arg ("--soak-every", "30").getIntValue());
            const bool cycle = args.contains ("--soak-cycle");
            soakEnd = juce::Time::getMillisecondCounterHiRes() + 2000.0 + secs * 1000.0;
            soakTimer = std::make_unique<LambdaTimer> ([this, cycle]
            {
                auto rssMb = []
                {
                    juce::File statm ("/proc/self/statm");
                    const auto parts = juce::StringArray::fromTokens (statm.loadFileAsString(), false);
                    return parts.size() > 1 ? parts[1].getLargeIntValue() * 4096.0 / (1024.0 * 1024.0) : 0.0;
                };
                juce::SharedResourcePointer<suite::ThemeManager> tm;
                std::printf ("SOAK t=%5.0fs  %-14s page %d  ui %.2f ms/frame (worst %.1f)  frames %d  rss %.1f MB\n",
                             (juce::Time::getMillisecondCounterHiRes() - soakEnd) / 1000.0 + soakTotal, tm->current().name.toRawUTF8(),
                             proc->settings.getInt (visualhzr::id::page), soakMs / juce::jmax (1, soakFrames), soakMax, soakFrames, rssMb());
                std::fflush (stdout);
                soakMs = 0.0; soakFrames = 0; soakMax = 0.0;
                if (cycle)
                {
                    static const char* names[] = { "Fighter Jet", "Hyperdrive", "Tower Boot", "Comic Villain", "Boi Burro", "Night Drive", "Rust", "Dolphin", "Lab Cream", "Oscilloscope" };
                    ++soakStep;
                    const auto want = juce::String (names[soakStep % 10]);
                    for (auto& t : tm->getAllThemes())
                        if (t.name.equalsIgnoreCase (want)) tm->setCurrent (t);
                    proc->settings.set (visualhzr::id::page, (soakStep / 10) % 2 == 0 ? 5 : 0);
                }
                if (juce::Time::getMillisecondCounterHiRes() > soakEnd) quit();
            });
            soakTotal = secs;
            soakTimer->startTimer (every * 1000);
        }
        else if (benchUi)
        {
            // whole interface (every panel + the background) per frame, after a 2 s warm-up
            benchStart = juce::Time::getMillisecondCounterHiRes() + 2000.0;
            juce::Timer::callAfterDelay (2000, [this] { benchCpu0 = processCpuSeconds(); });
            const auto secs = juce::jmax (1.0, arg ("--bench-ui").getDoubleValue());
            juce::Timer::callAfterDelay (2000 + (int) (secs * 1000.0), [this]
            {
                std::printf ("UI %s: %.2f ms/frame over %d frames, process CPU %.2f s\n", juce::SharedResourcePointer<suite::ThemeManager>()->current().name.toRawUTF8(), benchMs / juce::jmax (1, benchFrames), benchFrames, processCpuSeconds() - benchCpu0);
                std::fflush (stdout);
                quit();
            });
        }

        if (args.contains ("--minibar")) proc->setMiniBarVisible (true);

        if (args.contains ("--float-group"))
        {
            // three floating monitors side by side, bodies touching: Spectrum | Art | VU
            const int m = visualhzr::FloatingPanel::margin;
            auto spec = [] (visualhzr::ViewType v)
            {
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) v;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                return ps.toVar();
            };
            const int x0 = 120, y0 = 420, h = args.contains ("--small") ? 140 : 300;
            proc->detachPanel (spec (visualhzr::ViewType::spectrum), { x0 - m, y0 - m, 300 + 2 * m, h + 2 * m });
            proc->detachPanel (spec (visualhzr::ViewType::art),      { x0 + 300 - m, y0 - m, 440 + 2 * m, h + 2 * m });
            proc->detachPanel (spec (visualhzr::ViewType::vu),       { x0 + 740 - m, y0 - m, 320 + 2 * m, juce::jmin (h, 220) + 2 * m });
        }

        if (args.contains ("--join-test"))
        {
            // a row of three detached monitors and a fourth one dropped next to it (15 px off, as in the user's
            // screenshot), below it, into its middle seam; and a group pushed up against the top edge
            const int m = visualhzr::FloatingPanel::margin;
            auto spec = [] (visualhzr::ViewType v)
            {
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) v;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                return ps.toVar();
            };
            for (auto v : { visualhzr::ViewType::scope, visualhzr::ViewType::art, visualhzr::ViewType::vu, visualhzr::ViewType::spectrogram })
                proc->detachPanel (spec (v), { 0, 0, 200, 200 });
            juce::Timer::callAfterDelay (1500, [this, m]
            {
                using visualhzr::WindowGroupDrag;
                auto wins = proc->getFloatingWindows();
                if (wins.size() < 4) { std::printf ("join-test: windows missing\n"); quit(); return; }
                auto body = [m] (juce::Rectangle<int> b) { return b.expanded (m); };
                auto settleAll = []
                {
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    while (visualhzr::WindowGlider::any() && juce::Time::getMillisecondCounterHiRes() - t0 < 1500.0)
                    {
                        visualhzr::WindowGlider::step();
                        juce::Thread::sleep (3);
                    }
                };
                auto reset = [&] (juce::Rectangle<int> w)
                {
                    wins[0]->setBounds (body ({ 400, 100, 300, 200 }));
                    wins[1]->setBounds (body ({ 700, 100, 300, 200 }));
                    wins[2]->setBounds (body ({ 1000, 100, 300, 200 }));
                    wins[3]->setBounds (body (w));
                };
                // drags window `who` so that its body's top-left ends at `to` (grab at its centre)
                auto dragTo = [&] (juce::Component* who, juce::Point<int> to, bool solo = false)
                {
                    WindowGroupDrag d;
                    const auto b = WindowGroupDrag::bodyOf (*who);
                    const auto grab = b.getCentre();
                    d.begin (*who, wins, grab, solo);
                    const int steps = 12;
                    for (int i = 1; i <= steps; ++i)
                        d.drag (grab + (to - b.getPosition()) * i / steps);
                    settleAll();
                    d.end();
                    settleAll();
                };
                auto show = [&] (const char* what, juce::Component* c)
                {
                    const auto b = WindowGroupDrag::bodyOf (*c);
                    std::printf ("%-34s body x=%d y=%d w=%d h=%d\n", what, b.getX(), b.getY(), b.getWidth(), b.getHeight());
                };
                reset ({ 1250, 500, 250, 330 });
                dragTo (wins[3], { 1300, 115 });
                show ("right of the row, 15 px low:", wins[3]);
                reset ({ 1250, 500, 250, 330 });
                dragTo (wins[3], { 400 - 250, 128 });
                show ("left of the row, 28 px low:", wins[3]);
                reset ({ 1250, 500, 250, 330 });
                dragTo (wins[3], { 410, 300 });
                show ("below the first, 10 px right:", wins[3]);
                reset ({ 1250, 500, 250, 330 });
                dragTo (wins[3], { 700 - 125, 40 });
                settleAll();
                show ("into the seam 1|2 (inserted):", wins[3]);
                show ("  first of the row:", wins[0]);
                show ("  second of the row:", wins[1]);
                // the ends of a row that is close to the edge of the screen: less room there than the window needs,
                // so the row slides away from the edge and the window ends level, beside it, on the screen
                {
                    const auto scr = WindowGroupDrag::screenArea (WindowGroupDrag::bodyOf (*wins[0]));
                    auto check = [&] (const char* what, bool vertical)
                    {
                        bool level = true, apart = true, onScreen = true, glued = true;
                        for (size_t i = 0; i < 4; ++i)
                        {
                            const auto a = WindowGroupDrag::bodyOf (*wins[i]);
                            onScreen = onScreen && scr.contains (a);
                            level = level && (vertical ? a.getX() == WindowGroupDrag::bodyOf (*wins[0]).getX() && a.getWidth() == WindowGroupDrag::bodyOf (*wins[0]).getWidth()
                                                       : a.getY() == WindowGroupDrag::bodyOf (*wins[0]).getY() && a.getHeight() == WindowGroupDrag::bodyOf (*wins[0]).getHeight());
                            for (size_t j = i + 1; j < 4; ++j) apart = apart && ! a.reduced (1).intersects (WindowGroupDrag::bodyOf (*wins[j]).reduced (1));
                        }
                        glued = WindowGroupDrag::groupOf (*wins[3], wins).size() == 4;
                        std::printf ("%-44s %s (level %d, no overlap %d, on screen %d, one group %d)  x=%d..%d y=%d\n", what,
                                     level && apart && onScreen && glued ? "ok  " : "FAIL", (int) level, (int) apart, (int) onScreen, (int) glued,
                                     WindowGroupDrag::bodyOf (*wins[3]).getX(), WindowGroupDrag::bodyOf (*wins[3]).getRight(), WindowGroupDrag::bodyOf (*wins[3]).getY());
                    };
                    auto row = [&] (int x, int y) { for (int i = 0; i < 3; ++i) wins[(size_t) i]->setBounds (body ({ x + 300 * i, y, 300, 200 })); };
                    auto column = [&] (int x, int y) { for (int i = 0; i < 3; ++i) wins[(size_t) i]->setBounds (body ({ x, y + 180 * i, 300, 180 })); };
                    const int R = scr.getRight(), B = scr.getBottom();

                    row (R - 900 - 90, 300);  wins[3]->setBounds (body ({ 40, 700, 250, 220 }));
                    dragTo (wins[3], { R - 250, 315 });
                    check ("right end, 90 px free of 250:", false);
                    row (R - 900, 300);  wins[3]->setBounds (body ({ 40, 700, 250, 220 }));
                    dragTo (wins[3], { R - 250, 290 });
                    check ("right end, row against the edge:", false);
                    row (60, 300);  wins[3]->setBounds (body ({ 900, 700, 250, 220 }));
                    dragTo (wins[3], { 0, 306 });
                    check ("left end, 60 px free of 250:", false);
                    column (200, B - 540 - 40);  wins[3]->setBounds (body ({ 900, 60, 260, 200 }));
                    dragTo (wins[3], { 215, B - 200 });
                    check ("bottom of a column, 40 px free of 200:", true);
                    // a full-width row: the four of them shrink to fit side by side
                    for (int i = 0; i < 3; ++i) wins[(size_t) i]->setBounds (body ({ R * i / 3, 0, R / 3, 200 }));
                    wins[3]->setBounds (body ({ 40, 700, 250, 220 }));
                    dragTo (wins[3], { R - 250, 4 });
                    check ("full-width row along the top:", false);
                    // a window wider than the last one of the row, pushed all the way to that end: it is meant for
                    // the end, although its middle is over the seam before the last window
                    auto atTheEnd = [&] (const char* what, bool last)
                    {
                        const int x = WindowGroupDrag::bodyOf (*wins[3]).getX();
                        bool ok = true;
                        for (size_t i = 0; i < 3; ++i) ok = ok && (last ? x > WindowGroupDrag::bodyOf (*wins[i]).getX() : x < WindowGroupDrag::bodyOf (*wins[i]).getX());
                        std::printf ("%-44s %s\n", what, ok ? "ok  " : "FAIL");
                    };
                    auto wideRow = [&] (int x)
                    {
                        const int w[] = { 460, 250, 250 };
                        for (int i = 0; i < 3; x += w[i++]) wins[(size_t) i]->setBounds (body ({ x, 300, w[i], 200 }));
                    };
                    wideRow (R - 960 - 60);  wins[3]->setBounds (body ({ 40, 700, 440, 220 }));
                    dragTo (wins[3], { R - 440, 312 });
                    check ("wide window, right end, 60 px free:", false);
                    atTheEnd ("  it is the last one:", true);
                    wideRow (R - 960 - 60);  wins[3]->setBounds (body ({ 40, 700, 800, 260 }));
                    dragTo (wins[3], { R - 800, 312 });
                    check ("very wide window, right end:", false);
                    atTheEnd ("  it is the last one:", true);
                    for (int i = 0; i < 3; ++i) wins[(size_t) i]->setBounds (body ({ 40 + (i == 0 ? 0 : 250 * i), 300, i == 2 ? 460 : 250, 200 }));
                    wins[3]->setBounds (body ({ 1000, 700, 440, 220 }));
                    dragTo (wins[3], { 0, 312 });
                    check ("wide window, left end, 40 px free:", false);
                    atTheEnd ("  it is the first one:", false);
                    column (200, B - 540 - 40);  wins[3]->setBounds (body ({ 900, 60, 260, 420 }));
                    dragTo (wins[3], { 215, B - 420 });
                    check ("tall window, bottom of a column:", true);
                    {
                        const int y = WindowGroupDrag::bodyOf (*wins[3]).getY();
                        std::printf ("%-44s %s\n", "  it is the last one:", y > WindowGroupDrag::bodyOf (*wins[2]).getY() ? "ok  " : "FAIL");
                    }
                    // a little before the edge, its middle over a seam: between those two
                    wideRow (R - 960 - 60);  wins[3]->setBounds (body ({ 40, 700, 440, 220 }));
                    dragTo (wins[3], { R - 440 - 70, 312 });
                    check ("wide window over the last seam:", false);
                    {
                        const int x = WindowGroupDrag::bodyOf (*wins[3]).getX();
                        std::printf ("%-44s %s\n", "  it is between the last two:", x > WindowGroupDrag::bodyOf (*wins[1]).getX() && x < WindowGroupDrag::bodyOf (*wins[2]).getX() ? "ok  " : "FAIL");
                    }
                    // two rows docked at the top: a window over the seam of the first row goes there, it does not
                    // push both rows down
                    wins[0]->setBounds (body ({ 400, 0, 300, 200 }));  wins[1]->setBounds (body ({ 700, 0, 300, 200 }));
                    wins[2]->setBounds (body ({ 400, 200, 600, 200 })); wins[3]->setBounds (body ({ 40, 700, 250, 220 }));
                    dragTo (wins[3], { 700 - 125, 0 });
                    std::printf ("%-44s %s (rows at y=%d and %d)\n", "over a seam at the top of the screen:",
                                 WindowGroupDrag::bodyOf (*wins[0]).getY() == 0 && WindowGroupDrag::bodyOf (*wins[2]).getY() == 200 ? "ok  " : "FAIL",
                                 WindowGroupDrag::bodyOf (*wins[0]).getY(), WindowGroupDrag::bodyOf (*wins[2]).getY());
                    // only passing by: the row goes back to where it was
                    row (R - 900 - 90, 300);  wins[3]->setBounds (body ({ 40, 700, 250, 220 }));
                    {
                        WindowGroupDrag d;
                        const auto b0 = WindowGroupDrag::bodyOf (*wins[3]);
                        d.begin (*wins[3], wins, b0.getCentre(), false);
                        auto go = [&] (juce::Point<int> to) { for (int i = 0; i < 6; ++i) d.drag (b0.getCentre() + (to - b0.getPosition())); settleAll(); };
                        go ({ R - 250, 315 });
                        const int moved = WindowGroupDrag::bodyOf (*wins[0]).getX();
                        go ({ 300, 720 });
                        d.end();
                        settleAll();
                        const int back = WindowGroupDrag::bodyOf (*wins[0]).getX();
                        std::printf ("%-44s %s (row at %d while over it, back at %d, was %d)\n", "passing by the end:",
                                     moved < R - 990 && back == R - 990 ? "ok  " : "FAIL", moved, back, R - 990);
                    }
                }
                // group against the top edge with a window there to line up with: the row is dragged up past
                // the top (the mouse keeps going) right next to the lone window at the top
                const auto area = WindowGroupDrag::screenArea (WindowGroupDrag::bodyOf (*wins[0]));
                wins[0]->setBounds (body ({ 200, 400, 300, 200 }));
                wins[1]->setBounds (body ({ 500, 400, 300, 200 }));
                wins[2]->setBounds (body ({ 800, 400, 300, 200 }));
                wins[3]->setBounds (body ({ 1100, area.getY(), 250, 180 }));
                for (int over : { 4, 12, 40 })
                {
                    wins[0]->setBounds (body ({ 200, 400, 300, 200 }));
                    wins[1]->setBounds (body ({ 500, 400, 300, 200 }));
                    wins[2]->setBounds (body ({ 800, 400, 300, 200 }));
                    dragTo (wins[1], { 500, area.getY() - over });
                    std::printf ("row pushed %2d px past the top:   row top y=%d (screen top %d), lone top y=%d\n", over,
                                 WindowGroupDrag::bodyOf (*wins[0]).getY(), area.getY(), WindowGroupDrag::bodyOf (*wins[3]).getY());
                }
                std::fflush (stdout);
                quit();
            });
        }

        if (auto lt = arg ("--liquid-test"); lt.isNotEmpty())
        {
            // two detached monitors side by side, the gap between their bodies stepped through the given
            // values (comma separated, px); each step is captured with both windows composited as on screen
            const int m = visualhzr::FloatingPanel::margin;
            auto spec = [] (visualhzr::ViewType v)
            {
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) v;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                return ps.toVar();
            };
            proc->detachPanel (spec (visualhzr::ViewType::spectrum), { 200 - m, 300 - m, 300 + 2 * m, 200 + 2 * m });
            proc->detachPanel (spec (visualhzr::ViewType::vu),       { 560 - m, 300 - m, 300 + 2 * m, 200 + 2 * m });
            auto gaps = juce::StringArray::fromTokens (lt, ",", "");
            const auto out = juce::File (arg ("--liquid-out", "/tmp"));
            for (int i = 0; i < gaps.size(); ++i)
            {
                const int gap = gaps[i].getIntValue();
                juce::Timer::callAfterDelay (1500 + 900 * i, [this, gap, m]
                {
                    auto wins = proc->getFloatingWindows();
                    if (wins.size() >= 2) wins[1]->setBounds (500 + gap - m, 300 - m - 30, 300 + 2 * m, 200 + 2 * m);
                });
                juce::Timer::callAfterDelay (1500 + 900 * i + 700, [this, gap, out]
                {
                    auto wins = proc->getFloatingWindows();
                    if (wins.size() < 2) return;
                    juce::Rectangle<int> all;
                    for (auto* w : wins) all = all.isEmpty() ? w->getBounds() : all.getUnion (w->getBounds());
                    juce::Image canvas (juce::Image::RGB, all.getWidth(), all.getHeight(), true);
                    {
                        juce::Graphics g (canvas);
                        g.fillAll (juce::Colour (0xff2b3036));
                        for (auto* w : wins)
                            g.drawImageAt (w->createComponentSnapshot (w->getLocalBounds(), true, 1.0f), w->getX() - all.getX(), w->getY() - all.getY());
                    }
                    juce::FileOutputStream os (out.getChildFile ("liquid_" + juce::String (gap).paddedLeft ('0', 3) + ".png"));
                    os.setPosition (0); os.truncate();
                    juce::PNGImageFormat().writeImageToStream (canvas, os);
                });
            }
            juce::Timer::callAfterDelay (1500 + 900 * gaps.size() + 300, [this] { quit(); });
        }

        if (auto fv = arg ("--float-view"); fv.isNotEmpty())
        {
            // one display in a floating window (by number, as in viewNames())
            visualhzr::PanelSpec ps;
            ps.kind = visualhzr::PanelKind::display;
            ps.type = fv.getIntValue();
            ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
            const int m = visualhzr::FloatingPanel::margin;
            const auto sz = arg ("--float-size", "520x260");
            proc->detachPanel (ps.toVar(), { 60 - m, 60 - m, sz.upToFirstOccurrenceOf ("x", false, true).getIntValue() + 2 * m,
                                             sz.fromFirstOccurrenceOf ("x", false, true).getIntValue() + 2 * m });
        }

        if (auto mp = arg ("--mouse"); mp.isNotEmpty())
        {
            // put the (virtual) mouse somewhere: the components under it get real mouse-move events
            const juce::Point<float> p (mp.upToFirstOccurrenceOf (",", false, true).getFloatValue(), mp.fromFirstOccurrenceOf (",", false, true).getFloatValue());
            juce::Timer::callAfterDelay (1200, [p] { juce::Desktop::getInstance().getMainMouseSource().setScreenPosition (p); });
            juce::Timer::callAfterDelay (1500, [p] { juce::Desktop::getInstance().getMainMouseSource().setScreenPosition (p + juce::Point<float> (1.0f, 0.0f)); });
        }

        if (auto ar = arg ("--arrange"); ar.isNotEmpty())
        {
            // lines the detached windows up along an edge (top / bottom / left / right), prints where
            // they went; with --winset-test also saves them as a set, scatters them and loads the set back
            const bool setTest = args.contains ("--winset-test");
            juce::Timer::callAfterDelay (1800, [this, ar, setTest]
            {
                using E = visualhzr::VisualhzrProcessor::Edge;
                auto print = [this] (const char* what)
                {
                    std::printf ("%s\n", what);
                    for (auto* w : proc->getFloatingWindows())
                    {
                        const auto b = visualhzr::WindowGroupDrag::bodyOf (*w);
                        std::printf ("  %-14s x %5d  y %5d  w %4d  h %4d\n", w->getName().toRawUTF8(), b.getX(), b.getY(), b.getWidth(), b.getHeight());
                    }
                    std::fflush (stdout);
                };
                print ("before:");
                proc->arrangeFloating (ar == "left" ? E::left : ar == "right" ? E::right : ar == "bottom" ? E::bottom : E::top);
                juce::Timer::callAfterDelay (600, [this, print, setTest]
                {
                    print ("after arranging:");
                    if (! setTest) return;
                    proc->saveWindowSet ("preview test set");
                    for (auto* w : proc->getFloatingWindows()) w->setTopLeftPosition (w->getX() + 200, w->getY() + 150);
                    proc->loadWindowSet ("preview test set");
                    print ("after scattering and loading the set back:");
                    std::printf ("sets: %s\n", proc->getWindowSetNames().joinIntoString (" | ").toRawUTF8());
                    proc->deleteWindowSet ("preview test set");
                    proc->deleteWindowSet (visualhzr::VisualhzrProcessor::previousWindowsSet);
                    std::fflush (stdout);
                });
            });
        }

        if (auto ap = arg ("--add-panels"); ap.isNotEmpty())
        {
            // adds panels one by one to the current page (view numbers, "L" = levels, "B" = a meter block)
            // and prints where every panel ends up: nothing may overlap
            auto tokens = juce::StringArray::fromTokens (ap, ",", "");
            for (int i = 0; i < tokens.size(); ++i)
                juce::Timer::callAfterDelay (1200 + 400 * i, [this, tok = tokens[i]]
                {
                    std::function<visualhzr::Workspace* (juce::Component*)> find = [&find] (juce::Component* c) -> visualhzr::Workspace*
                    {
                        if (auto* w = dynamic_cast<visualhzr::Workspace*> (c)) return w;
                        for (auto* ch : c->getChildren()) if (auto* w = find (ch)) return w;
                        return nullptr;
                    };
                    auto* ws = find (editor.get());
                    if (ws == nullptr) { std::printf ("no workspace\n"); return; }
                    if (tok == "L")      ws->addPanel ({ visualhzr::PanelKind::levels, 0, {} });
                    else if (tok == "B") ws->addPanel ({ visualhzr::PanelKind::block, 1, {} });
                    else                 ws->addPanel ({ visualhzr::PanelKind::display, tok.getIntValue(), {} });
                    juce::Timer::callAfterDelay (300, [ws, tok]
                    {
                        std::printf ("after adding %s:\n", tok.toRawUTF8());
                        std::vector<juce::Rectangle<int>> rs;
                        for (auto* ch : ws->getChildren())
                            if (auto* f = dynamic_cast<visualhzr::PanelFrame*> (ch))
                            {
                                rs.push_back (f->getBounds());
                                std::printf ("  %-22s %4d %4d %4d %4d\n", f->spec.name().toRawUTF8(), f->getX(), f->getY(), f->getWidth(), f->getHeight());
                            }
                        int overlaps = 0;
                        for (size_t a = 0; a < rs.size(); ++a)
                            for (size_t b = a + 1; b < rs.size(); ++b)
                                if (rs[a].intersects (rs[b])) ++overlaps;
                        std::printf ("  overlaps: %d\n", overlaps);
                        std::fflush (stdout);
                    });
                });
        }

        if (args.contains ("--insert-test"))
        {
            // a fourth window dropped on the seam of the group (Spectrum | Art), then the group
            // pushed off the screen: prints the bounds so the behaviour can be checked
            juce::Timer::callAfterDelay (1500, [this]
            {
                const int m = visualhzr::FloatingPanel::margin;
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) visualhzr::ViewType::scope;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                proc->detachPanel (ps.toVar(), { 200 - m, 80 - m, 200 + 2 * m, 160 + 2 * m });
                auto print = [this] (const char* what)
                {
                    std::printf ("%s\n", what);
                    for (auto* w : proc->getFloatingWindows())
                    {
                        const auto b = visualhzr::WindowGroupDrag::bodyOf (*w);
                        std::printf ("  %-12s x %5d  y %5d  w %4d  h %4d   right %5d\n", w->getName().toRawUTF8(), b.getX(), b.getY(), b.getWidth(), b.getHeight(), b.getRight());
                    }
                };
                print ("before:");
                auto all = proc->getFloatingWindows();
                if (all.size() < 4) { std::printf ("insert-test: run it together with --float-group\n"); quit(); return; }
                auto* newcomer = all[3];

                const auto start = visualhzr::WindowGroupDrag::bodyOf (*newcomer).getCentre();
                auto g = std::make_shared<visualhzr::WindowGroupDrag>();
                g->begin (*newcomer, all, start, false, false);
                g->drag ({ 120 + 300, 420 + 100 });            // its centre onto the Spectrum | Art seam
                print ("50 ms into the glide:");
                juce::Timer::callAfterDelay (400, [this, g, all, newcomer, print]
                {
                    g->end();
                    visualhzr::WindowGroupDrag::keepGroupsOnScreen (all);
                    print ("after the glide (dropped on the seam):");
                    for (auto* w : all) if (w != newcomer) w->setBounds (w->getBounds().translated (900, 0));
                    newcomer->setBounds (newcomer->getBounds().translated (900, 0));
                    visualhzr::WindowGroupDrag::keepGroupsOnScreen (all);
                    const auto area = visualhzr::WindowGroupDrag::screenArea (visualhzr::WindowGroupDrag::bodyOf (*all[0]));
                    std::printf ("screen area x %d..%d  y %d..%d\n", area.getX(), area.getRight(), area.getY(), area.getBottom());
                    print ("after pushing the group 900 px to the right (off screen):");
                    std::fflush (stdout);
                    quit();
                });
            });
        }

        if (auto secs = arg ("--record"); secs.isNotEmpty())
        {
            juce::Timer::callAfterDelay (1000, [this] { proc->toggleRecording (nullptr); });
            juce::Timer::callAfterDelay (1000 + (int) (secs.getDoubleValue() * 1000.0), [this]
            {
                proc->toggleRecording (nullptr);
                std::printf ("RECORDED %s (%.2f s)\n", proc->recorder.lastClip.getFullPathName().toRawUTF8(), proc->recorder.lastClipSeconds);
                std::fflush (stdout);
            });
        }

        if (auto k = arg ("--key"); k.isNotEmpty())
            juce::Timer::callAfterDelay (400, [this, k] { editor->keyPressed (juce::KeyPress (k[0], 0, k[0])); });

        if (auto shot = arg ("--shot"); shot.isNotEmpty())
        {
            const auto after = juce::jmax (0.5, arg ("--after", "4").getDoubleValue());
            const auto scale = juce::jmax (1.0f, arg ("--scale", "1").getFloatValue());
            juce::Timer::callAfterDelay ((int) (after * 1000.0), [this, shot, scale]
            {
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, scale), shot);
                if (auto* mb = proc->getMiniBar())
                    save (mb->createComponentSnapshot (mb->getLocalBounds(), true, scale), shot.replace (".png", "-minibar.png"));
                int fi = 0;
                for (auto* w : proc->getFloatingWindows())
                    if (w != proc->getMiniBar())
                        save (w->createComponentSnapshot (w->getLocalBounds(), true, scale), shot.replace (".png", "-float" + juce::String (fi++) + ".png"));
                quit();
            });
        }
    }

    double benchStart = 1.0e300, benchMs = 0.0, benchCpu0 = 0.0;
    int benchFrames = 0;
    double soakMs = 0.0, soakMax = 0.0, soakEnd = 0.0, soakTotal = 0.0;
    int soakFrames = 0, soakStep = 0;
    struct LambdaTimer : juce::Timer
    {
        explicit LambdaTimer (std::function<void()> f) : fn (std::move (f)) {}
        void timerCallback() override   { fn(); }
        std::function<void()> fn;
    };
    std::unique_ptr<LambdaTimer> soakTimer;

    void shutdown() override
    {
        soakTimer.reset();
        pump.reset();
        if (window) window->clearContentComponent();
        frameDriver.reset();
        editor.reset();
        window.reset();
        proc.reset();
    }

private:
    static void save (const juce::Image& img, const juce::String& path)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (path));
        f.deleteFile();
        juce::FileOutputStream out (f);
        juce::PNGImageFormat().writeImageToStream (img, out);
    }

    juce::StringArray args;
    ProgrammeSignal signal;
    std::unique_ptr<visualhzr::VisualhzrProcessor> proc;
    std::unique_ptr<AudioPump> pump;
    std::unique_ptr<juce::DocumentWindow> window;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<FrameDriver> frameDriver;
    uint32_t drivenFrames = 0;
};
} // namespace

START_JUCE_APPLICATION (PreviewApp)
