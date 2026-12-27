#include <set>
// Visualhzr Preview — runs the plugin with a synthetic programme signal (no audio
// device needed) and optionally saves screenshots.  Used for development,
// visual regression checks and marketing images.

#include <juce_audio_formats/juce_audio_formats.h>
#include <PluginProcessor.h>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #undef near                     // (words of 16-bit times, still taken)
 #undef far
#else
 #include <sys/resource.h>
#endif
#include <ui/PluginEditor.h>
#include <ui/Workspace.h>
#include <ui/WindowGroup.h>
#include <ui/Art3D.h>
#include <ui/GraphicsCard.h>
#include <ui/GhostMode.h>
#include "CountingContext.h"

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

/** CPU time the calling thread has used, in seconds. */
static double threadCpuSeconds()
{
   #if JUCE_WINDOWS
    FILETIME a, b, k, u;
    GetThreadTimes (GetCurrentThread(), &a, &b, &k, &u);
    auto secs = [] (FILETIME f) { return (double) (((juce::uint64) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7; };
    return secs (k) + secs (u);
   #else
    timespec t {};
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec + (double) t.tv_nsec * 1.0e-9;
   #endif
}

namespace
{
//==============================================================================
/** Counts and times the paints of a component (its children included) as the running program makes them. */
struct PaintCounter final : juce::CachedComponentImage
{
    PaintCounter (juce::Component& comp, juce::String n) : c (comp), name (std::move (n))   {}
    void paint (juce::Graphics& g) override
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        if (counting)
        {
            CountingContext::Orders now;
            CountingContext context (g.getInternalContext(), now);
            juce::Graphics counted (context);
            c.paintEntireComponent (counted, false);
            orders.add (now);
            if (now.all() > most.all()) most = now;
        }
        else
            c.paintEntireComponent (g, false);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        if (last > 0.0) gaps.push_back (t0 - last);
        last = t0;
        ms += t1 - t0; worst = juce::jmax (worst, t1 - t0); ++count;
    }
    bool invalidateAll() override                              { return true; }
    bool invalidate (const juce::Rectangle<int>&) override      { return true; }
    void releaseResources() override                           {}
    void restart()   { ms = worst = last = 0.0; count = 0; gaps.clear(); orders = most = {}; }

    juce::Component& c;
    juce::String name;
    double ms = 0.0, worst = 0.0, last = 0.0;
    int count = 0;
    std::vector<double> gaps;
    static inline bool counting = false;             // --orders: what each picture asks of the graphics card
    CountingContext::Orders orders, most;
};

/** A small 120 BPM groove: kick, snare, hats, bass and a stereo pad. */
class ProgrammeSignal
{
public:
    double sr = 48000.0;
    bool hot = false, phaseIssue = false, quiet = false;      // quiet: no sound at all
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
        if (quiet) { juce::FloatVectorOperations::clear (L, n); juce::FloatVectorOperations::clear (R, n); return; }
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
        suite::crashlog::install (juce::File::getCurrentWorkingDirectory().getChildFile ("preview-crash.txt"), "Visualhzr Preview " + cmd);
        auto arg = [this] (const juce::String& k, const juce::String& def = {}) {
            const auto i = args.indexOf (k);
            return i >= 0 && i + 1 < args.size() ? args[i + 1].unquoted() : def;
        };

        auto tmTheme = [] (const juce::String& name)
        {
            for (auto& t : suite::Theme::factoryPresets()) if (t.name == name) return t;
            return suite::Theme::factoryPresets().front();
        };
        juce::Desktop::setMousePosition ({ 4000, 4000 });   // no hover/tooltips in screenshots
        if (auto out = arg ("--gpu-stills"); out.isNotEmpty())         // a theme's world by the graphics card on its own: a few seconds of a set sound, one picture per moment
        {
            using Renderer = suite::gpu::SceneRenderer;
            Renderer::allowSoftware = args.contains ("--gpu-any");
            const auto wh = juce::StringArray::fromTokens (arg ("--size", "640x420"), "x", "");
            const int w = wh[0].getIntValue(), h = wh[1].getIntValue();
            const auto t = tmTheme (arg ("--theme", "Night Drive"));
            const int kind = t.artKind();
            const auto world = suite::scene::worldOf (kind);
            Renderer card;
            suite::scene::State st;
            st.byCard = true;
            suite::scene::Input in;
            const juce::Rectangle<float> area (0.0f, 0.0f, (float) w, (float) h);
            const float loud = arg ("--loud", "0.6").getFloatValue();
            juce::Image small (juce::Image::RGB, juce::jmax (1, w / 8), juce::jmax (1, h / 8), true, juce::SoftwareImageType());
            auto run = [&] (double seconds)
            {
                for (int i = 0; i < (int) (seconds * 60.0); ++i)
                {
                    in.seconds += 1.0 / 60.0;
                    const auto s = (float) in.seconds;
                    in.silent = loud <= 0.0f;
                    in.beat = loud * std::exp (-std::fmod (s, 0.5f) * 7.0f) * 1.7f; in.beat = juce::jmin (1.0f, in.beat);
                    in.level = loud * (0.85f + 0.25f * in.beat); in.low = loud * (0.7f + 0.5f * in.beat); in.mid = loud * 0.8f; in.high = loud * 0.6f;
                    in.balance = 0.25f * std::sin (s * 0.4f);
                    for (size_t b = 0; b < in.bands.size(); ++b)
                        in.bands[b] = juce::jlimit (0.0f, 1.0f, loud * (1.35f - 0.8f * (float) b / 24.0f + 0.45f * std::sin ((float) b * 1.7f + s * 2.1f) * std::sin (s * 1.3f + (float) b)));
                    juce::Graphics g (small);
                    g.addTransform (juce::AffineTransform::scale (0.125f));
                    suite::scene::paint (g, area, t, in, st, kind, false);
                }
            };
            run (6.0);
            const int stills = juce::jmax (1, arg ("--stills", "4").getIntValue());
            for (int k = 0; k < stills && world; ++k)
            {
                run (1.23);
                const auto before = card.latest (*world);
                card.submit (suite::scene::worldFrame (kind, area, t, in, st, w, h));
                for (int n = 0; n < 900 && card.status().state != Renderer::Status::State::unavailable
                                && (card.latest (*world).isNull() || card.latest (*world) == before); ++n) juce::Thread::sleep (50);
                const auto s = card.status();
                std::printf ("GPU still %d: %s %s, %.1f ms\n", k, s.card.toRawUTF8(), s.why.isEmpty() ? "ok" : s.why.toRawUTF8(), s.ms);
                if (card.latest (*world).isNull()) break;
                juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (out + juce::String (k) + ".png"));
                f.deleteFile();
                if (auto os = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (card.latest (*world), *os);
            }
            std::printf ("GPU report: %s\n", Renderer::report().toRawUTF8());
            std::fflush (stdout);
            quit();
            return;
        }
        if (args.contains ("--gpu-test"))                   // the worlds by the graphics card (--gpu-any: also by a processor pretending)
        {
            visualhzr::Art3D::forced = true;
            suite::gpu::SceneRenderer::allowSoftware = args.contains ("--gpu-any");
            suite::gpu::SceneRenderer::budgetForTests = arg ("--gpu-budget").getFloatValue();        // (a stand-in chooses its detail as a card would)
        }
        if (auto names = arg ("--gpu-cards"); names.isNotEmpty())       // "One_card|Another_card": what a computer with two would show
            visualhzr::GraphicsCard::pretend = juce::StringArray::fromTokens (names.replaceCharacter ('_', ' '), "|", "");
        juce::SharedResourcePointer<suite::ThemeManager> tm;
        juce::SharedResourcePointer<suite::Fonts> fontsKeepAlive;   // as the plugin does
        tm->getSuiteSettings().setValue ("guideSeen3", ! args.contains ("--first-run"));
        // like a Windows screen set to 125 or 150 %: a point of the program is that many pixels
        if (args.contains ("--screen-scale")) juce::Desktop::getInstance().setGlobalScaleFactor (juce::jmax (1.0f, arg ("--screen-scale").getFloatValue()));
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

        // as if other windows were before all of ours, or (--covered main) before the main one only
        if (args.contains ("--covered"))
            visualhzr::ghost::pretendCovered = [mainOnly = arg ("--covered") == "main"] (juce::Component& c) { return ! mainOnly || dynamic_cast<visualhzr::VisualhzrEditor*> (&c) != nullptr; };
        if (args.contains ("--bench-scenes"))
        {
            // CPU cost of one frame of every theme scene (full window, panel-sized and background)
            for (const auto& t : tm->getAllThemes())
            {
                const int kind = t.artKind();
                if (const auto only = arg ("--only"); only.isNotEmpty() && ! t.name.equalsIgnoreCase (only)) continue;
                // a panel, the top strip, a tall side window, and the background (at the renderer's ~0.6 scale)
                const bool allSizes = args.contains ("--all-sizes");
                std::vector<juce::Rectangle<int>> sizes { { 0, 0, 620, 420 } };
                if (allSizes) { sizes.push_back ({ 0, 0, 950, 135 }); sizes.push_back ({ 0, 0, 300, 700 }); sizes.push_back ({ 0, 0, 1152, 640 }); }
                for (auto size : sizes)
                {
                    juce::Image img (juce::Image::RGB, size.getWidth(), size.getHeight(), true, juce::SoftwareImageType());
                    suite::scene::Canvas canvas (img); auto& g = canvas.g;
                    suite::scene::State st;
                    st.softwareImages = true; st.target = &img;             // as the app's own thread does
                    suite::scene::Input in;
                    in.silent = false; in.level = 0.6f; in.low = 0.7f; in.mid = 0.5f; in.high = 0.4f;
                    for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = 0.75f - 0.5f * (float) b / 24.0f + 0.2f * std::sin ((float) b);
                    for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = std::sin ((float) k * 0.4f);
                    for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = 0.8f * std::sin ((float) k * 0.15f); in.right[k] = 0.7f * std::sin ((float) k * 0.1f + 0.6f); }
                    const int frames = arg ("--frames").isNotEmpty() ? arg ("--frames").getIntValue() : 60;
                    std::vector<double> times;
                    for (int i = 0; i < frames + 5; ++i)
                    {
                        in.seconds = 10.0 + i / 60.0;
                        in.beat = (i % 20 == 0) ? 1.0f : in.beat * 0.8f;
                        const auto t0 = juce::Time::getMillisecondCounterHiRes();
                        const bool bgSize = size.getWidth() > 1000;
                        suite::scene::paint (g, size.toFloat(), t, in, st, bgSize ? t.scene : kind, bgSize);
                        if (i >= 5) times.push_back (juce::Time::getMillisecondCounterHiRes() - t0);
                    }
                    // the middle of the faster half: what the drawing itself takes, whatever else this computer is doing
                    std::sort (times.begin(), times.end());
                    std::printf ("%-14s %4dx%-4d  %.2f ms/frame\n", t.name.toRawUTF8(), size.getWidth(), size.getHeight(), times[times.size() / 4]);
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
                suite::scene::Canvas canvas (img); auto& g = canvas.g;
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
        if (args.contains ("--diag")) s.set (visualhzr::id::diag, true);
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
        signal.quiet = args.contains ("--quiet");
        if (args.contains ("--frozen")) juce::Timer::callAfterDelay (3000, [this] { proc->analyzer.frozen = true; });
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
        const bool benchUi = args.contains ("--bench-ui") || args.contains ("--soak") || args.contains ("--selector-test");
        // (not in the frame rate test: that one measures what the running program delivers by itself)
        if (! args.contains ("--bench-fps") && ! args.contains ("--spectrogram-test")) frameDriver = std::make_unique<FrameDriver> ([this, benchUi]
        {
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get()))
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                if (selectorPhase.isNotEmpty())
                {
                    if (selectorLast > 0.0) selectorGaps.push_back (t0 - selectorLast);
                    selectorLast = t0;
                }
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
                juce::SharedResourcePointer<suite::ThemeManager> themes;
                std::printf ("SOAK t=%5.0fs  %-14s page %d  ui %.2f ms/frame (worst %.1f)  frames %d  rss %.1f MB\n",
                             (juce::Time::getMillisecondCounterHiRes() - soakEnd) / 1000.0 + soakTotal, themes->current().name.toRawUTF8(),
                             proc->settings.getInt (visualhzr::id::page), soakMs / juce::jmax (1, soakFrames), soakMax, soakFrames, rssMb());
                std::fflush (stdout);
                soakMs = 0.0; soakFrames = 0; soakMax = 0.0;
                if (cycle)
                {
                    static const char* names[] = { "Fighter Jet", "Hyperdrive", "OG Towers", "Comic Villain", "Boi Burro", "Night Drive", "Rust", "Dolphin", "Lab Cream", "Oscilloscope" };
                    ++soakStep;
                    const auto want = juce::String (names[soakStep % 10]);
                    for (auto& t : themes->getAllThemes())
                        if (t.name.equalsIgnoreCase (want)) themes->setCurrent (t);
                    proc->settings.set (visualhzr::id::page, (soakStep / 10) % 2 == 0 ? 5 : 0);
                }
                if (juce::Time::getMillisecondCounterHiRes() > soakEnd) quit();
            });
            soakTotal = secs;
            soakTimer->startTimer (every * 1000);
        }
        else if (benchUi && ! args.contains ("--selector-test"))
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

        // another theme while it runs: --then-theme "Lab Cream" [--then-after 2]
        if (const auto then = arg ("--then-theme"); then.isNotEmpty())
            juce::Timer::callAfterDelay ((int) (1000.0 * arg ("--then-after", "2").getDoubleValue()), [then]
            {
                juce::SharedResourcePointer<suite::ThemeManager> themes;
                for (auto& t : themes->getAllThemes()) if (t.name == then) { themes->setCurrent (t); break; }
            });

        if (args.contains ("--minibar"))
        {
            if (const int w = arg ("--minibar-width", "0").getIntValue(); w > 0) proc->settings.set (visualhzr::id::miniW, w);
            proc->setMiniBarVisible (true);
        }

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

        if (args.contains ("--magnet-test"))
        {
            for (auto v : { visualhzr::ViewType::scope, visualhzr::ViewType::art, visualhzr::ViewType::vu, visualhzr::ViewType::spectrogram, visualhzr::ViewType::spectrum })
            {
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) v;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                proc->detachPanel (ps.toVar(), { 0, 0, 200, 200 });
            }
            proc->setMiniBarVisible (true);
            juce::Timer::callAfterDelay (1500, [this] { testMagnet(); quit(); });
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
                // while the drops still reach out; with --liquid-seq also every 80 ms while they draw back
                std::vector<int> when { 400 };
                if (args.contains ("--liquid-seq") && gaps.size() == 1) for (int k = 700; k <= 1260; k += 80) when.push_back (k);
                for (const int ms : when)
                juce::Timer::callAfterDelay (1500 + 900 * i + ms, [this, gap, out, ms]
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
                    juce::FileOutputStream os (out.getChildFile ("liquid_" + juce::String (gap).paddedLeft ('0', 3) + (ms == 400 ? juce::String() : "_" + juce::String (ms).paddedLeft ('0', 4)) + ".png"));
                    os.setPosition (0); os.truncate();
                    juce::PNGImageFormat().writeImageToStream (canvas, os);
                });
            }
            // left alone, the drops must draw back: nothing painted over the windows, nothing redrawn for them
            juce::Timer::callAfterDelay (1500 + 900 * gaps.size() + 1500, [this, last = gaps[gaps.size() - 1].getIntValue()]
            {
                int moving = 0;
                for (auto* w : proc->getFloatingWindows()) moving += proc->liquid.isAnimating (w) ? 1 : 0;
                std::printf ("liquid-test: windows left %d px apart, 2 s later: %s\n", last, moving == 0 ? "at rest, ok" : "STILL MOVING, wrong");
                quit();
            });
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

        if (args.contains ("--top-set"))
        {
            // a real set-up: a wide Art and four little monitors in a row along the top of the screen
            const int m = visualhzr::FloatingPanel::margin;
            int x = 20;
            for (auto [v, w] : { std::pair (visualhzr::ViewType::stereometer, 180), std::pair (visualhzr::ViewType::scope, 180), std::pair (visualhzr::ViewType::art, 940),
                                 std::pair (visualhzr::ViewType::xy, 160), std::pair (visualhzr::ViewType::spectrogram, 200) })
            {
                visualhzr::PanelSpec ps;
                ps.kind = visualhzr::PanelKind::display;
                ps.type = (int) v;
                ps.rel = { 0.0f, 0.0f, 0.5f, 0.5f };
                proc->detachPanel (ps.toVar(), { x - m, 20 - m, w + 2 * m, 150 + 2 * m });
                x += w;
            }
        }

        if (args.contains ("--bench-fps"))
        {
            PaintCounter::counting = args.contains ("--orders");
            // what the running program delivers: pictures per second and the longest gap between two, for every
            // window and display, with the screen's own refresh, plus the time the interface's thread is busy
            juce::Timer::callAfterDelay (1500, [this]
            {
                std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                {
                    if (auto* d = dynamic_cast<visualhzr::Display*> (&c))
                    {
                        auto pc = std::make_unique<PaintCounter> (c, "  " + visualhzr::viewNames()[(int) d->type()] + " " + juce::String (c.getWidth()) + "x" + juce::String (c.getHeight()));
                        counters.push_back (pc.get());
                        c.setCachedComponentImage (pc.release());
                        return;
                    }
                    for (auto* child : c.getChildren()) if (child->isVisible()) visit (*child);
                };
                std::vector<juce::Component*> tops { editor.get() };
                for (auto* w : proc->getFloatingWindows()) tops.push_back (w);
                for (auto* t : tops) if (t->isShowing()) visit (*t);
            });
            juce::Timer::callAfterDelay (2500, [this]
            {
                for (auto* c : counters) c->restart();
                benchCpu0 = processCpuSeconds(); benchUi0 = threadCpuSeconds(); benchStart = juce::Time::getMillisecondCounterHiRes();
                const auto secs = juce::jmax (1.0, args[args.indexOf ("--bench-fps") + 1].getDoubleValue());
                juce::Timer::callAfterDelay ((int) (secs * 1000.0), [this]
                {
                    const auto dt = (juce::Time::getMillisecondCounterHiRes() - benchStart) / 1000.0;
                    std::printf ("FPS %-14s interface thread busy %.0f%%, whole program %.0f%% of a core\n", juce::SharedResourcePointer<suite::ThemeManager>()->current().name.toRawUTF8(),
                                 (threadCpuSeconds() - benchUi0) / dt * 100.0, (processCpuSeconds() - benchCpu0) / dt * 100.0);
                    for (auto& l : suite::scene::Stage::report()) std::printf ("  scene: %s\n", l.toRawUTF8());
                    for (auto* c : counters)
                    {
                        auto g = c->gaps;
                        std::sort (g.begin(), g.end());
                        auto at = [&g] (double q) { return g.empty() ? 0.0 : g[juce::jmin (g.size() - 1, (size_t) (q * (double) g.size()))]; };
                        std::printf ("  %-30s %5.1f per second   %.2f ms each (worst %.1f)   gap: typical %.0f, 1 in 20 over %.0f, worst %.0f ms\n", c->name.toRawUTF8(), c->count / dt,
                                     c->ms / juce::jmax (1, c->count), c->worst, at (0.5), at (0.95), g.empty() ? 0.0 : g.back());
                        if (! PaintCounter::counting) continue;
                        const double k = juce::jmax (1, c->count);
                        std::printf ("  %-30s orders %5.0f a picture (most %d): rectangles %.0f, lists %.0f of %.0f, shapes %.0f and lines %.0f of %.0f points, pictures %.0f, texts %.0f, clips %.0f, layers %.0f\n", "",
                                     c->orders.all() / k, c->most.all(), c->orders.rects / k, c->orders.lists / k, c->orders.listRects / k, c->orders.paths / k, (c->orders.strokes + c->orders.lines) / k,
                                     c->orders.points / k, c->orders.images / k, c->orders.texts / k, c->orders.clips / k, c->orders.layers / k);
                    }
                    std::fflush (stdout);
                    quit();
                });
            });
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
            // with --reopen-test: closes everything and opens it again from the saved state
            const bool setTest = args.contains ("--winset-test"), reopenTest = args.contains ("--reopen-test");
            juce::Timer::callAfterDelay (1800, [this, ar, setTest, reopenTest]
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
                juce::Timer::callAfterDelay (600, [this, print, setTest, reopenTest]
                {
                    print ("after arranging:");
                    if (reopenTest) { testReopening(); return; }
                    if (! setTest) return;
                    proc->saveWindowSet ("preview test set");
                    for (auto* w : proc->getFloatingWindows()) w->setTopLeftPosition (w->getX() + 200, w->getY() + 150);
                    if (proc->isMiniBarVisible()) proc->getFloatingWindows().back()->setTopLeftPosition (500, 20);   // where a row on top will land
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

        if (args.contains ("--carry-test"))
        {
            // the Art's scene goes on: in a window of its own, back on its page, in another size, after another page (run it with --page 5)
            juce::Timer::callAfterDelay (3000, [this]
            {
                visualhzr::Workspace* ws = nullptr;
                std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* w = dynamic_cast<visualhzr::Workspace*> (&c)) ws = w; for (auto* k : c.getChildren()) look (*k); };
                look (*editor);
                auto made = std::make_shared<int> (suite::scene::Stage::made ("Visualhzr art"));
                auto good = std::make_shared<bool> (true);
                auto check = [made, good] (const char* what)
                {
                    const int now = suite::scene::Stage::made ("Visualhzr art");
                    std::printf ("%-44s %s\n", what, now == *made ? "the same scene goes on  ok" : "STARTED AGAIN");
                    *good = *good && now == *made; *made = now;
                };
                const int home = ws->getPage();
                juce::Timer::callAfterDelay (0, [ws]
                {
                    for (auto* ch : ws->getChildren())
                        if (auto* f = dynamic_cast<visualhzr::PanelFrame*> (ch); f != nullptr && f->spec.kind == visualhzr::PanelKind::display && f->spec.type == (int) visualhzr::ViewType::art) { ws->detachPanel (*f); return; }
                    std::printf ("no Art on this page\n");
                });
                juce::Timer::callAfterDelay (1500, [this, check] { check ("detached"); for (auto* w : proc->getFloatingWindows()) w->setSize (w->getWidth() * 3 / 2, w->getHeight() * 2 / 3); });
                juce::Timer::callAfterDelay (2700, [this, check] { check ("in another size"); for (auto* w : proc->getFloatingWindows()) if (auto* p = dynamic_cast<visualhzr::FloatingPanel*> (w)) { p->dockBack(); break; } });
                juce::Timer::callAfterDelay (4200, [this, ws, check, home]
                {
                    // (on a computer that is too busy the window may still be there: then there really are two of them)
                    if (! proc->getFloatingWindows().empty()) { std::printf ("carry-test: not judged, this computer is too busy\n"); std::fflush (stdout); quit(); return; }
                    check ("back on its page"); ws->setPage (home == 0 ? 1 : 0); });
                juce::Timer::callAfterDelay (5400, [ws, home] { ws->setPage (home); });
                // two of them on the page, and a long time away
                juce::Timer::callAfterDelay (6900, [ws, check] { check ("after a look at another page"); ws->addPanel ({ visualhzr::PanelKind::display, (int) visualhzr::ViewType::art, {} }); });
                juce::Timer::callAfterDelay (8500, [ws, made, home] { *made = suite::scene::Stage::made ("Visualhzr art"); ws->setPage (home == 0 ? 1 : 0); });
                juce::Timer::callAfterDelay (22500, [ws, home] { ws->setPage (home); });
                juce::Timer::callAfterDelay (24000, [this, check, good] { check ("two of them, 14 seconds on another page"); std::printf ("carry-test: %s\n", *good ? "all ok" : "FAILED"); std::fflush (stdout); quit(); });
            });
        }
        if (args.contains ("--selector-test")) startSelectorTest();
        if (args.contains ("--freeze-test")) startFreezeTest();
        if (args.contains ("--spectrogram-test"))
        {
            // a second of the spectrogram is as wide while nobody sees its window (run it with --page 4 --float-view 8)
            juce::Timer::callAfterDelay (2500, [this]
            {
                visualhzr::SpectrogramDisplay* found = nullptr;
                std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* d = dynamic_cast<visualhzr::SpectrogramDisplay*> (&c)) if (d->isShowing()) found = d; for (auto* k : c.getChildren()) look (*k); };
                look (*editor);
                if (found == nullptr) { std::printf ("spectrogram-test: no spectrogram on this page\n"); quit(); return; }
                struct Run { std::array<double, 4> rate {}; double at = 0.0; juce::int64 columns = 0; };
                auto run = std::make_shared<Run>();
                auto start = [run, found] { run->at = juce::Time::getMillisecondCounterHiRes(); run->columns = found->getColumns(); };
                auto stop  = [run, found] (int k) { run->rate[(size_t) k] = (double) (found->getColumns() - run->columns) * 1000.0 / (juce::Time::getMillisecondCounterHiRes() - run->at); };
                auto cover = [] (int how) { visualhzr::ghost::pretendCovered = [how] (juce::Component& c) { return how == 2 || (how == 1 && dynamic_cast<visualhzr::VisualhzrEditor*> (&c) != nullptr); }; };
                const int hows[] = { 0, 1, 2, 0 };
                for (int k = 0; k < 4; ++k)
                {
                    juce::Timer::callAfterDelay (k * 4000,        [cover, how = hows[k]] { cover (how); });
                    juce::Timer::callAfterDelay (k * 4000 + 700,  start);
                    juce::Timer::callAfterDelay (k * 4000 + 3900, [stop, k] { stop (k); });
                }
                juce::Timer::callAfterDelay (16100, [this, run]
                {
                    const char* const what[] = { "seen", "its window covered, another one seen", "all covered", "seen again" };
                    bool ok = true;
                    for (int k = 0; k < 4; ++k)
                    {
                        const bool good = std::abs (run->rate[(size_t) k] / run->rate[0] - 1.0) < 0.08;
                        ok = ok && good;
                        std::printf ("%-40s %5.1f columns a second  %s\n", what[k], run->rate[(size_t) k], good ? "ok" : "WRONG");
                    }
                    std::printf ("spectrogram-test: %s\n", ok ? "all ok" : "FAILED");
                    std::fflush (stdout);
                    quit();
                });
            });
        }
        if (args.contains ("--ghost-test"))
        {
            // see-through mode: how clear the windows get, at once and only then
            juce::Timer::callAfterDelay (1500, [this]
            {
                juce::SharedResourcePointer<visualhzr::GhostMode> ghost;
                auto alphas = [this, &ghost] { ghost->dispatchPendingMessages(); juce::String all; for (auto* w : proc->getFloatingWindows()) all << juce::roundToInt (w->getAlpha() * 100.0f) << " "; return all.trim(); };
                bool ok = true;
                auto look = [&] (const char* what, const char* expected) { const auto is = alphas(); const bool good = is == expected; ok = ok && good; std::printf ("%-44s %s  %s\n", what, is.toRawUTF8(), good ? "ok" : "WRONG"); };
                ghost->setActive (false); ghost->setClearness (70);
                look ("as usual:", "100 100 100");
                ghost->setActive (true);    look ("see-through, 70 % clear:", "30 30 30");
                ghost->setClearness (40);   look ("40 % clear, at once:", "60 60 60");
                ghost->setClearness (300);  look ("never quite gone (95 %):", "5 5 5");
                ghost->setActive (false);   look ("back:", "100 100 100");
                ghost->setClearness (55); ghost->setTrying (true);  look ("while its slider is dragged:", "45 45 45");
                ghost->setTrying (false);   look ("let go:", "100 100 100");
                juce::SharedResourcePointer<suite::ThemeManager> themes;
                const bool kept = themes->getSuiteSettings().getIntValue ("ghostClearness") == 55;
                std::printf ("%-44s %s\nghost-test: %s\n", "remembered:", kept ? "ok" : "WRONG", ok && kept ? "all ok" : "FAILED");
                std::fflush (stdout);
                quit();
            });
        }
        if (args.contains ("--resize-test")) startResizeTest (arg ("--resize-test", "20").getDoubleValue(), juce::StringArray::fromTokens (arg ("--themes"), ",", ""), arg ("--largest", "0").getIntValue());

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

        // --press "customise;tabs@0.4,0.5;instrument@0.3,0.4": clicks, a third of a second apart, on the components with these
        // IDs (@: where on them, as fractions).  "over:..." only brings the mouse there
        if (auto press = arg ("--press"); press.isNotEmpty())
        {
            int at = 1500;
            for (auto& what : juce::StringArray::fromTokens (press, ";", ""))
                juce::Timer::callAfterDelay (at += 330, [this, what] { pressOn (*editor, what); });
        }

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
    std::vector<PaintCounter*> counters;       // (owned by the components they count)
    double benchUi0 = 0.0;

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
    /** The magnet: a window dropped around its place (anywhere within the magnet's reach) at the end of a row or a
        column must end glued to it and level with it - whatever else is close by: the mini bar, another window. */
    void testMagnet()
    {
        using visualhzr::WindowGroupDrag;
        using R = juce::Rectangle<int>;
        using P = juce::Point<int>;
        const int m = visualhzr::FloatingPanel::margin;
        const auto wins = proc->getFloatingWindows();                 // five displays and, last, the mini bar
        if (wins.size() != 6) { std::printf ("magnet-test: windows missing\n"); return; }
        auto* mini = proc->getMiniBar();
        auto* D = wins[3];
        auto* L = wins[4];
        auto place = [m, mini] (juce::Component* w, R body) { w->setBounds (w == mini ? body : body.expanded (m)); };
        auto bodyOf = [] (juce::Component* w) { return WindowGroupDrag::bodyOf (*w); };
        auto finish = [&] { for (auto* w : wins) visualhzr::WindowGlider::cancel (w, true); };
        auto away = [&] { place (mini, { 40, 930, 620, 64 }); place (L, { 1300, 780, 250, 200 }); place (D, { 1340, 560, 250, 200 }); };
        auto row = [&] (int x, int y) { for (int i = 0; i < 3; ++i) place (wins[(size_t) i], { x + 300 * i, y, 300, 200 }); };
        auto column = [&] (int x, int y) { for (int i = 0; i < 3; ++i) place (wins[(size_t) i], { x, y + 180 * i, 300, 180 }); };

        int failures = 0;
        // drops `who` (with `with`, if any, glued to it) around `slot`; `want` says, for how far off it was dropped,
        // whether it ended where it must.  Nobody else moves, unless it is slotted in between two others.
        using Want = std::function<bool (P)>;
        auto sweep = [&] (const char* what, std::function<void()> layout, juce::Component* who, R slot, Want want,
                          P from, juce::Component* with = nullptr, R withSlot = {}, bool othersMove = false)
        {
            int wrong = 0, total = 0;
            juce::String first;
            for (int ox : { -13, -9, -5, -2, 0, 2, 5, 9, 13 })
                for (int oy : { -13, -9, -5, -2, 0, 2, 5, 9, 13 })
                {
                    away();
                    layout();
                    std::vector<R> before;
                    place (who, slot + from);
                    if (with != nullptr) place (with, withSlot + from);
                    for (auto* w : wins) before.push_back (w->getBounds());
                    WindowGroupDrag d;
                    const auto grab = bodyOf (who).getCentre();
                    d.begin (*who, wins, grab, false);
                    const P to (ox - from.x, oy - from.y);
                    for (int i = 1; i <= 6; ++i) d.drag (grab + to * i / 6);
                    d.end();
                    finish();
                    bool ok = want ({ ox, oy });
                    for (size_t i = 0; i < wins.size(); ++i)
                        if (wins[i] != who && wins[i] != with && ! othersMove) ok = ok && wins[i]->getBounds() == before[i];
                    ++total;
                    if (! ok && wrong++ == 0) first << "e.g. dropped " << ox << "," << oy << " off: ended at " << bodyOf (who).toString();
                }
            failures += wrong;
            std::printf ("%-64s %s\n", what, wrong == 0 ? ("ok   (" + juce::String (total) + " drops)").toRawUTF8()
                                                         : ("FAIL " + juce::String (wrong) + " of " + juce::String (total) + ", " + first).toRawUTF8());
        };
        auto is = [&] (juce::Component* w, R r) -> Want { return [&bodyOf, w, r] (P) { return bodyOf (w) == r; }; };
        // two places it could go to: `r` when it was dropped nearer to it (5 px or less off), else the other one will do as
        // well - but nothing in between
        auto isOr = [&] (juce::Component* w, R r, R other) -> Want
        {
            return [&bodyOf, w, r, other] (P off)
            {
                const auto far = [off, r] (R to) { return std::abs (r.getX() + off.x - to.getX()) + std::abs (r.getY() + off.y - to.getY()); };
                const bool nearer = std::abs (off.x) <= 5 && std::abs (off.y) <= 5 && far (r) < far (other);
                return bodyOf (w) == r || (! nearer && bodyOf (w) == other);
            };
        };
        const R atLeft (150, 300, 250, 220), atRight (1300, 300, 250, 220);
        const auto leftDone = is (D, atLeft.withHeight (200)), rightDone = is (D, atRight.withHeight (200));

        sweep ("left end of a row, nothing near:",                      [&] { row (400, 300); }, D, atLeft, leftDone, { -80, 60 });
        sweep ("left end, mini bar 8 px under the row:",                [&] { row (400, 300); place (mini, { 396, 508, 620, 64 }); }, D, atLeft, leftDone, { -80, 0 });
        sweep ("right end, mini bar 8 px under the row:",               [&] { row (400, 300); place (mini, { 684, 508, 620, 64 }); }, D, atRight, rightDone, { 40, -80 });
        sweep ("left end, mini bar 8 px over the row:",                 [&] { row (400, 300); place (mini, { 396, 228, 620, 64 }); }, D, atLeft, leftDone, { -80, 60 });
        sweep ("left end, mini bar glued under the row:",               [&] { row (400, 300); place (mini, { 400, 500, 620, 64 }); }, D, atLeft, leftDone, { -80, 0 });
        sweep ("left end, mini bar glued under it, 30 px further out:", [&] { row (400, 300); place (mini, { 370, 500, 620, 64 }); }, D, atLeft, leftDone, { -80, 0 });
        sweep ("left end, mini bar under all of its place, 12 px further out:", [&] { row (400, 300); place (mini, { 138, 500, 620, 64 }); }, D, { 150, 300, 250, 200 },
               [&] (P off) { const auto b = bodyOf (D); return b == R (150, 300, 250, 200) || (off.x < -9 && b == R (138, 300, 250, 200)); }, { -80, -60 });
        sweep ("left end of a row at the top, mini bar under it:",      [&] { row (400, 0); place (mini, { 396, 208, 620, 64 }); }, D, atLeft.withY (0), is (D, { 150, 0, 250, 200 }), { -80, 60 });
        sweep ("just out of the row's reach, by the mini bar under it:", [&] { row (400, 0); place (mini, { 396, 208, 620, 64 }); }, D, { 134, 20, 250, 220 },
               [&] (P off) { return bodyOf (D) == (off.x >= 2 ? R (150, 0, 250, 200) : R (134 + off.x, 20 + off.y, 250, 220)); }, { -80, 60 });
        sweep ("right end, another window 10 px under its place:",      [&] { row (400, 300); place (L, { 1310, 510, 250, 200 }); }, D, atRight,
               isOr (D, atRight.withHeight (200), { 1310, 290, 250, 220 }), { 40, -80 });
        sweep ("left end of a row standing on a wide window:",          [&] { row (400, 300); place (L, { 100, 500, 1200, 150 }); }, D, atLeft, leftDone, { -60, -80 });
        sweep ("under a column, mini bar 8 px beside its place:",       [&] { column (200, 100); place (mini, { 508, 646, 620, 64 }); }, D, { 200, 640, 300, 220 }, is (D, { 200, 640, 300, 220 }), { 0, 60 });
        sweep ("under a column on the edge, mini bar beside its place:", [&] { column (0, 100); place (mini, { 308, 646, 620, 64 }); }, D, { 0, 640, 300, 220 }, is (D, { 0, 640, 300, 220 }), { 0, 60 });
        sweep ("over a column, another window 10 px beside its place:", [&] { column (200, 300); place (L, { 510, 90, 250, 200 }); }, D, { 200, 80, 300, 220 },
               isOr (D, { 200, 80, 300, 220 }, { 210, 90, 300, 200 }), { -100, -40 });
        sweep ("into the corner between a row and a column:",
               [&] { place (wins[0], { 400, 100, 300, 200 }); place (wins[1], { 700, 100, 300, 200 }); place (wins[2], { 400, 300, 300, 200 }); },
               D, { 700, 300, 250, 220 }, [&] (P) { const auto b = bodyOf (D); return b.getPosition() == P (700, 300) && (b.getWidth() == 300 || b.getHeight() == 200); }, { 60, 80 });
        sweep ("a low window over a row, its middle over a seam:",      [&] { row (400, 300); }, D, { 575, 220, 250, 80 },
               [&] (P) { const auto b = bodyOf (D); return b == R (400, 220, 300, 80) || b == R (700, 220, 300, 80); }, { 0, -60 });

        sweep ("over a row, 8 px short of room under the screen's edge:", [&] { row (400, 212); }, D, { 400, 0, 250, 220 },
               [&] (P off) { return bodyOf (D) == (off.y <= 6 ? R (400, 0, 300, 212) : R (400 + off.x, off.y, 250, 220)); }, { -60, 20 });

        // the mini bar keeps its size, and lines up only when it is nearly there already
        sweep ("mini bar under a row:",                                 [&] { row (400, 300); }, mini, { 400, 500, 620, 64 }, is (mini, { 400, 500, 620, 64 }), { -30, 80 });
        sweep ("mini bar over a row:",                                  [&] { row (400, 300); }, mini, { 400, 236, 620, 64 }, is (mini, { 400, 236, 620, 64 }), { -30, -80 });
        sweep ("mini bar under the middle of a row:",                   [&] { row (400, 300); }, mini, { 540, 500, 620, 64 }, [&] (P off) { return bodyOf (mini) == R (540 + off.x, 500, 620, 64); }, { 0, 80 });
        sweep ("mini bar under a row, another window 10 px beside it:", [&] { row (400, 300); place (L, { 1030, 506, 250, 150 }); }, mini, { 400, 500, 620, 64 }, is (mini, { 400, 500, 620, 64 }), { -30, 80 });
        sweep ("a window under the right half of the mini bar:",        [&] { row (40, 40); place (mini, { 400, 500, 620, 64 }); }, D, { 760, 564, 250, 220 },
               [&] (P off) { return bodyOf (D) == R (760 + off.x, 564, 250, 220); }, { 0, 60 });
        sweep ("mini bar between two windows, one over the other:",
               [&] { place (wins[0], { 400, 200, 620, 200 }); place (wins[1], { 400, 400, 620, 200 }); place (wins[2], { 1200, 40, 300, 200 }); }, mini, { 400, 368, 620, 64 },
               [&] (P) { const auto b = bodyOf (mini); return b.getWidth() == 620 && b.getHeight() == 64 && b.getX() == 400 && bodyOf (wins[0]).getBottom() == b.getY() && bodyOf (wins[1]).getY() == b.getBottom(); },
               { -500, 0 }, nullptr, {}, true);
        sweep ("mini bar into a row, between two windows:",             [&] { row (400, 300); }, mini, { 390, 368, 620, 64 },
               [&] (P) { const auto b = bodyOf (mini); return b.getWidth() == 620 && b.getHeight() == 64 && b.getY() == 300 && bodyOf (wins[0]).getRight() == b.getX() && bodyOf (wins[1]).getX() == b.getRight(); },
               { 0, 260 }, nullptr, {}, true);

        // two glued windows, held by the one next to the row or by the other one: they line up and keep their size
        for (const bool nearOne : { true, false })
        {
            const R a (100, 300, 150, 220), b (250, 300, 150, 220);
            sweep (nearOne ? "a pair at the left end, held by the near one:" : "a pair at the left end, held by the far one:",
                   [&] { row (400, 300); place (mini, { 396, 508, 620, 64 }); }, nearOne ? L : D, nearOne ? b : a,
                   [&, a, b] (P) { return bodyOf (D) == a && bodyOf (L) == b; }, { -60, -80 }, nearOne ? D : L, nearOne ? a : b);
            const R c (400, 500, 150, 220), e (550, 500, 150, 220);
            sweep (nearOne ? "a pair under a row, held by the first:" : "a pair under a row, held by the second:",
                   [&] { row (400, 300); }, nearOne ? D : L, nearOne ? c : e,
                   [&, c, e] (P) { return bodyOf (D) == c && bodyOf (L) == e; }, { -60, 80 }, nearOne ? L : D, nearOne ? e : c);
        }

        // resizing one window alone (Shift or Ctrl): its edge goes level with the windows it is glued to
        {
            int wrong = 0;
            place (wins[0], { 60, 508, 200, 150 });                                                             // its top is 8 px under the row's foot
            place (wins[1], { 400, 300, 300, 200 }); place (wins[2], { 700, 300, 300, 200 }); place (D, { 1000, 300, 250, 260 });
            for (int k = -13; k <= 13; ++k)
                wrong += WindowGroupDrag::snapResize (R (1000, 300, 250, 200 + k).expanded (m), 8, *D, wins).reduced (m).getBottom() == 500 ? 0 : 1;
            failures += wrong;
            std::printf ("%-64s %s\n", "resized alone in a row, another edge 8 px away:", wrong == 0 ? "ok   (27 sizes)" : ("FAIL " + juce::String (wrong) + " of 27").toRawUTF8());
        }
        // drawn at random (always the same draw): a row or a column of three, the mini bar and another window somewhere
        // around it, a window dropped along one of its sides.  Wherever it ends: on the screen, covering nobody it did
        // not already cover, in line with a window it is glued to (if there was a free place in line with one), nobody
        // else pushed aside, and no small hole left to a window beside it because the mini bar held it
        {
            juce::Random rnd (20261224);
            auto between = [&rnd] (int lo, int hi) { return lo + rnd.nextInt (hi - lo + 1); };
            const auto scr = WindowGroupDrag::screenArea ({ 0, 0, 100, 100 });
            const int total = 4000;
            int out = 0, covering = 0, crooked = 0, pushed = 0, holes = 0, joined = 0, inserted = 0;
            juce::StringArray examples;
            for (int n = 0; n < total; ++n)
            {
                const bool asRow = rnd.nextBool();
                R u;
                {
                    int x = between (0, 3) == 0 ? 0 : between (0, 700), y = between (0, 2) == 0 ? 0 : between (0, 350);
                    const int across = asRow ? between (120, 260) : between (150, 320);
                    for (int i = 0; i < 3; ++i)
                    {
                        const R r (x, y, asRow ? between (150, 280) : across, asRow ? across : between (120, 200));
                        place (wins[(size_t) i], r);
                        u = u.isEmpty() ? r : u.getUnion (r);
                        (asRow ? x : y) += asRow ? r.getWidth() : r.getHeight();
                    }
                }
                // the other window and the mini bar: next to the group, a few pixels off, or away from it
                std::vector<R> taken { u };
                auto somewhere = [&] (juce::Component* w, int wd, int ht)
                {
                    for (int tries = 0; tries < 60; ++tries)
                    {
                        const auto& t = taken[(size_t) rnd.nextInt ((int) taken.size())];
                        const int g = between (0, 3) == 0 ? 0 : between (1, 24), k = between (0, 4);
                        const R r = k == 0 ? R (t.getX() + between (-60, 60), t.getBottom() + g, wd, ht)
                                  : k == 1 ? R (t.getX() + between (-60, 60), t.getY() - ht - g, wd, ht)
                                  : k == 2 ? R (t.getRight() + g, t.getY() + between (-60, 60), wd, ht)
                                  : k == 3 ? R (t.getX() - wd - g, t.getY() + between (-60, 60), wd, ht)
                                           : R (between (0, scr.getRight() - wd), between (0, scr.getBottom() - ht), wd, ht);
                        if (! scr.contains (r) || std::any_of (taken.begin(), taken.end(), [r] (R x) { return x.intersects (r); })) continue;
                        place (w, r);
                        taken.push_back (r);
                        return true;
                    }
                    return false;
                };
                if (! somewhere (mini, 620, 64) || ! somewhere (L, between (150, 300), between (120, 240))) continue;

                const auto side = bodyOf (wins[(size_t) between (0, 4) == 4 ? 4 : (size_t) between (0, 2)]);
                const int wd = between (150, 320), ht = between (100, 260), k = between (0, 3);
                const P to = k == 0 ? P (side.getRight() + between (-16, 16), side.getY() + between (-ht / 2, side.getHeight() / 2))
                           : k == 1 ? P (side.getX() - wd + between (-16, 16), side.getY() + between (-ht / 2, side.getHeight() / 2))
                           : k == 2 ? P (side.getX() + between (-wd / 2, side.getWidth() / 2), side.getBottom() + between (-16, 16))
                                    : P (side.getX() + between (-wd / 2, side.getWidth() / 2), side.getY() - ht + between (-16, 16));
                place (D, { between (0, scr.getRight() - wd), between (0, scr.getBottom() - ht), wd, ht });
                std::vector<R> before;
                for (auto* w : wins) before.push_back (bodyOf (w));
                WindowGroupDrag d;
                const auto b0 = bodyOf (D);
                d.begin (*D, wins, b0.getCentre(), true);
                for (int i = 1; i <= 5; ++i) d.drag (b0.getCentre() + (to - b0.getPosition()) * i / 5);
                const bool slotted = d.isInserting();
                d.end();
                finish();

                const auto b = bodyOf (D);
                const R raw = R (to.x, to.y, wd, ht).constrainedWithin (scr);
                bool cover = false, glued = false, line = false, others = false, better = false, onDisplay = false, hole = false;
                auto isFree = [&] (R r)
                {
                    bool f = scr.contains (r);
                    for (size_t i = 0; i < wins.size(); ++i) f = f && (wins[i] == D || ! before[i].reduced (1).intersects (r.reduced (1)));
                    return f;
                };
                for (size_t i = 0; i < wins.size(); ++i)
                {
                    if (wins[i] == D) continue;
                    const auto o = bodyOf (wins[i]);
                    others = others || o != before[i];
                    cover = cover || (! slotted && o.reduced (1).intersects (b.reduced (1)) && ! before[i].reduced (1).intersects (raw.reduced (1)));
                    const int v = juce::jmin (b.getBottom(), o.getBottom()) - juce::jmax (b.getY(), o.getY());
                    const int h = juce::jmin (b.getRight(), o.getRight()) - juce::jmax (b.getX(), o.getX());
                    if (wins[i] != mini)                                                         // a hole up to the magnet's reach, side by side
                    {
                        const int g = juce::jmax (b.getX() - o.getRight(), o.getX() - b.getRight());
                        const R there = o.getX() > b.getX() ? b.withRightX (o.getX()).withY (o.getY()) : b.withX (o.getRight()).withY (o.getY());
                        hole = hole || (g > 2 && g < 10 && std::abs (b.getY() - o.getY()) < 5 && isFree (there));
                    }
                    const bool beside = v > 4 && (std::abs (b.getRight() - o.getX()) <= 2 || std::abs (o.getRight() - b.getX()) <= 2);
                    const bool stacked = h > 4 && (std::abs (b.getBottom() - o.getY()) <= 2 || std::abs (o.getBottom() - b.getY()) <= 2);
                    const int whole = beside ? juce::jmin (b.getHeight(), o.getHeight()) : juce::jmin (b.getWidth(), o.getWidth());
                    if ((! beside && ! stacked) || (beside ? v : h) < whole / 3) continue;     // (a corner that happens to be near)
                    glued = true;
                    onDisplay = onDisplay || wins[i] != mini;
                    line = line || (beside && b.getY() == o.getY()) || (stacked && b.getX() == o.getX());
                    // was there a free place in line with it?  (under or over the mini bar a window hangs where it was put)
                    if (wins[i] != mini)
                        better = better || (beside ? isFree (b.withY (o.getY()).withHeight (o.getHeight())) || isFree (b.withY (o.getY()))
                                                   : isFree (b.withX (o.getX()).withWidth (o.getWidth())));
                }
                joined += glued ? 1 : 0;
                inserted += slotted ? 1 : 0;
                juce::String bad;
                if (! scr.contains (b))                  { ++out;      bad << "off the screen; "; }
                if (cover)                               { ++covering; bad << "covers another; "; }
                if (glued && ! line && better)           { ++crooked;  bad << "out of line; "; }
                if (others && ! slotted)                 { ++pushed;   bad << "pushed another; "; }
                if (hole && glued && ! onDisplay)        { ++holes;    bad << "held by the mini bar, a hole left to the window beside it; "; }
                if (bad.isNotEmpty() && examples.size() < 6)
                    examples.add (bad + "dropped at " + raw.toString() + ", ended at " + b.toString() + "; windows " + before[0].toString() + " | " + before[1].toString() + " | " + before[2].toString()
                                  + " | other " + before[4].toString() + " | bar " + before[5].toString());
            }
            const int wrong = out + covering + crooked + pushed + holes;
            failures += wrong;
            std::printf ("%-64s %s (%d joined, %d slotted in; off the screen %d, covering %d, out of line %d, pushed %d, holes %d)\n", "4000 drops drawn at random:",
                         wrong == 0 ? "ok  " : "FAIL", joined, inserted, out, covering, crooked, pushed, holes);
            for (auto& e : examples) std::printf ("    %s\n", e.toRawUTF8());
        }
        std::printf ("magnet-test: %s\n", failures == 0 ? "all ok" : (juce::String (failures) + " wrong").toRawUTF8());
        std::fflush (stdout);
    }

    /** Opens a second instance from what the first one saves: every window must come back where it was,
        and the mini bar must not end up behind the others. */
    void testReopening()
    {
        juce::MemoryBlock state;
        proc->getStateInformation (state);
        reopened = std::make_unique<visualhzr::VisualhzrProcessor>();
        reopened->setStateInformation (state.getData(), (int) state.getSize());
        juce::Timer::callAfterDelay (700, [this]
        {
            using G = visualhzr::WindowGroupDrag;
            const auto was = proc->getFloatingWindows(), now = reopened->getFloatingWindows();
            int wrong = was.size() == now.size() ? 0 : 1;
            std::printf ("after closing and opening again (%d windows, %d before):\n", (int) now.size(), (int) was.size());
            for (size_t i = 0; i < juce::jmin (was.size(), now.size()); ++i)
            {
                const auto a = G::bodyOf (*was[i]), b = G::bodyOf (*now[i]);
                if (a != b) ++wrong;
                std::printf ("  %-14s x %5d  y %5d  w %4d  h %4d   %s\n", now[i]->getName().toRawUTF8(), b.getX(), b.getY(), b.getWidth(), b.getHeight(),
                             a == b ? "ok" : ("WRONG, it was at " + a.toString()).toRawUTF8());
            }
            // front to back: the mini bar (the last of the list) above every other window of its instance
            if (reopened->isMiniBarVisible())
            {
                auto& desk = juce::Desktop::getInstance();
                auto depth = [&desk] (juce::Component* c) { for (int i = 0; i < desk.getNumComponents(); ++i) if (desk.getComponent (i) == c) return i; return -1; };
                bool front = true;
                for (auto* w : now) front = front && depth (w) <= depth (now.back());
                if (! front) ++wrong;
                std::printf ("  the mini bar is %s\n", front ? "in front: ok" : "BEHIND the other windows: WRONG");
            }
            std::printf ("reopen-test: %s\n", wrong == 0 ? "all ok" : (juce::String (wrong) + " wrong").toRawUTF8());
            std::fflush (stdout);
            reopened.reset();
        });
    }

    static void save (const juce::Image& img, const juce::String& path)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (path));
        f.deleteFile();
        juce::FileOutputStream out (f);
        juce::PNGImageFormat().writeImageToStream (img, out);
    }

    juce::StringArray args;
    ProgrammeSignal signal;
    std::unique_ptr<visualhzr::VisualhzrProcessor> proc, reopened;
    std::unique_ptr<AudioPump> pump;
    std::unique_ptr<juce::DocumentWindow> window;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    //==============================================================================
    /** The theme selector as a person uses it: opened, the mouse over the themes, scrolled, five themes chosen.
        Prints, for each of these, how many frames a second were drawn and the longest pause between two. */
    /** Every display that says FROZEN is: its picture one second after freezing and four seconds after are the same
        (and, before freezing, two pictures a second apart are not). */
    /** Windows dragged larger and smaller without a rest, from next to nothing to more than a screen, now evenly and now in
        leaps, for `--resize-test <seconds>`; with `--themes "A,B"` another theme every two seconds.  Every size is said
        before it is taken: the last line is the one that a crash happened at. */
    void startResizeTest (double seconds, juce::StringArray themes, int largest)
    {
        struct Dragger final : juce::Timer
        {
            Dragger (visualhzr::VisualhzrProcessor& p, juce::Component& main, double secs, juce::StringArray t, std::function<void()> done)
                : proc (p), window (main), themes (std::move (t)), end (juce::Time::getMillisecondCounterHiRes() + secs * 1000.0), finished (std::move (done))   { startTimer (12); }
            void timerCallback() override
            {
                const auto now = juce::Time::getMillisecondCounterHiRes();
                if (now > end)
                {
                    stopTimer();
                    std::printf ("resize-test: %d sizes, still running: ok   (graphics card: %s)\n", steps, suite::gpu::SceneRenderer::report().toRawUTF8());
                    std::fflush (stdout);
                    finished();
                    return;
                }
                if (themes.size() > 1 && now - themeSince > 2000.0)
                {
                    themeSince = now;
                    juce::SharedResourcePointer<suite::ThemeManager> tm;
                    const auto name = themes[(turn++) % themes.size()];
                    for (auto& t : tm->getAllThemes()) if (t.name == name) { tm->setCurrent (t); break; }
                    std::printf ("%s\n", name.toRawUTF8());
                }
                if (--left <= 0)
                {
                    // a new way to go: slowly over, a leap, next to nothing, a whole screen
                    static const int sizes[][2] = { { 620, 420 }, { 940, 150 }, { 300, 560 }, { 230, 120 }, { 60, 60 }, { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }, { 24, 700 }, { 1900, 40 }, { 5120, 1440 }, { 90, 24 } };
                    const auto& to = sizes[random.nextInt ((int) std::size (sizes))];
                    if (largest > 0 && to[0] * to[1] > largest) return;
                    from = at; target = { (float) to[0], (float) to[1] };
                    left = all = random.nextInt (3) == 0 ? 1 : 10 + random.nextInt (40);
                }
                const float k = 1.0f - (float) left / (float) all;
                at = from + (target - from) * (left == 1 ? 1.0f : k);
                const int w = juce::jmax (1, juce::roundToInt (at.x)), h = juce::jmax (1, juce::roundToInt (at.y));
                std::printf ("%d x %d\n", w, h);
                std::fflush (stdout);
                ++steps;
                const auto floats = proc.getFloatingWindows();
                for (auto* f : floats) f->setSize (w, h);
                if (floats.empty()) window.setSize (w, h);
            }
            visualhzr::VisualhzrProcessor& proc;
            juce::Component& window;
            juce::StringArray themes;
            double end, themeSince = 0.0;
            std::function<void()> finished;
            juce::Random random { 5 };
            juce::Point<float> at { 620.0f, 420.0f }, from, target;
            int left = 0, all = 1, steps = 0, turn = 0, largest = 0;
        };
        auto made = std::make_unique<Dragger> (*proc, *editor, seconds, std::move (themes), [this] { quit(); });
        made->largest = largest;
        dragger = std::move (made);
    }

    void startFreezeTest()
    {
        auto pictures = [this]
        {
            std::map<juce::String, juce::Image> all;
            std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
            {
                if (auto* d = dynamic_cast<visualhzr::Display*> (&c); d != nullptr && d->isShowing())
                    all[visualhzr::viewNames()[(int) d->type()]] = d->createComponentSnapshot (d->getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
                for (auto* child : c.getChildren()) visit (*child);
            };
            visit (*editor);
            return all;
        };
        auto differ = [] (const juce::Image& x, const juce::Image& y)
        {
            int n = 0;
            const juce::Image::BitmapData px (x, juce::Image::BitmapData::readOnly), py (y, juce::Image::BitmapData::readOnly);
            for (int j = 0; j < px.height; ++j)
                for (int i = 0; i < px.width; ++i)
                {
                    const auto p = px.getPixelColour (i, j), q = py.getPixelColour (i, j);
                    if (std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue()) > 12) ++n;
                }
            return n;
        };
        juce::Timer::callAfterDelay (4000, [this, pictures] { frozenPictures[0] = pictures(); });
        juce::Timer::callAfterDelay (5000, [this, pictures] { frozenPictures[1] = pictures(); proc->analyzer.frozen = true; });
        juce::Timer::callAfterDelay (6500, [this, pictures] { frozenPictures[2] = pictures(); });
        juce::Timer::callAfterDelay (9500, [this, pictures, differ]
        {
            const auto last = pictures();
            bool ok = last.size() > 3;
            for (auto& [name, image] : last)
            {
                const int live = differ (frozenPictures[0][name], frozenPictures[1][name]), held = differ (frozenPictures[2][name], image);
                std::printf ("%-14s live: %6d points change in 1 s   frozen: %6d in 3 s   %s\n", name.toRawUTF8(), live, held, held == 0 ? "ok" : "STILL MOVES");
                ok = ok && held == 0;
            }
            std::printf ("freeze-test: %s\n", ok ? "all ok" : "FAILED");
            std::fflush (stdout);
            quit();
        });
    }
    std::map<juce::String, juce::Image> frozenPictures[3];

    void startSelectorTest()
    {
        auto phase = [this] (const juce::String& name)
        {
            if (selectorPhase.isNotEmpty() && ! selectorGaps.empty())
            {
                double sum = 0.0, worst = 0.0; int slow = 0;
                for (auto x : selectorGaps) { sum += x; worst = juce::jmax (worst, x); if (x > 34.0) ++slow; }
                std::printf ("SELECTOR %-22s %5.1f frames/s   longest pause %4.0f ms   pauses over 34 ms: %d\n",
                             selectorPhase.toRawUTF8(), 1000.0 * (double) selectorGaps.size() / sum, worst, slow);
                std::fflush (stdout);
            }
            selectorPhase = name; selectorGaps.clear(); selectorLast = 0.0;
        };
        auto cards = [this]
        {
            std::vector<juce::Component*> out;
            if (auto* vp = selectorViewport())
                for (auto* c : vp->getViewedComponent()->getChildren())
                    if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (c))
                        if (tip->getTooltip().startsWith ("Load \"")) out.push_back (c);
            return out;
        };
        auto event = [] (juce::Component* c)
        {
            const juce::Point<float> p (40.0f, 12.0f);
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier,
                                     juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, p, now, 1, false);
        };
        auto at = [this] (double seconds, std::function<void()> f)
        {
            juce::Timer::callAfterDelay ((int) (seconds * 1000.0), std::move (f));
        };

        at (2.5, [this, phase]
        {
            if (auto* peer = editor->getPeer())
                std::printf ("SELECTOR renderer: %s, scale %.2f\n", peer->getAvailableRenderingEngines()[peer->getCurrentRenderingEngine()].toRawUTF8(), peer->getPlatformScaleFactor());
            phase ("closed");
        });
        at (4.5, [this, phase]
        {
            phase ("opening");
            selectorLast = juce::Time::getMillisecondCounterHiRes();
            if (auto* e = dynamic_cast<visualhzr::VisualhzrEditor*> (editor.get())) e->keyPressed (juce::KeyPress ('t', {}, 't'));
        });
        at (5.5, [phase] { phase ("open, nothing moving"); });
        at (7.5, [this, phase, cards, event]
        {
            phase ("mouse over the themes");
            selectorStep = 0;
            selectorTimer = std::make_unique<LambdaTimer> ([this, cards, event]
            {
                const auto all = cards();
                const auto view = selectorViewport()->getViewArea();
                std::vector<juce::Component*> seen;
                for (auto* c : all) if (view.contains (c->getBounds())) seen.push_back (c);
                if (seen.empty()) return;
                const auto n = seen.size();
                seen[(size_t) selectorStep % n]->mouseExit (event (seen[(size_t) selectorStep % n]));
                ++selectorStep;
                seen[(size_t) selectorStep % n]->mouseEnter (event (seen[(size_t) selectorStep % n]));
            });
            selectorTimer->startTimer (120);
        });
        at (9.5, [this, phase]
        {
            phase ("scrolling");
            selectorTimer = std::make_unique<LambdaTimer> ([this]
            {
                auto* vp = selectorViewport();
                vp->setViewPosition (0, vp->getViewPositionY() + 9);
            });
            selectorTimer->startTimer (16);
        });
        at (12.0, [this, phase, cards, event]
        {
            phase ("choosing five themes");
            selectorStep = 0;
            auto pick = [this, cards, event]
            {
                const auto all = cards();
                if (all.empty() || selectorStep >= 5) return;
                auto* c = all[(size_t) (selectorStep * 3 + 2) % all.size()];
                selectorViewport()->setViewPosition (0, juce::jmax (0, c->getY() - 120));
                ++selectorStep;
                const auto before = juce::SharedResourcePointer<suite::ThemeManager>()->current().name;
                c->mouseUp (event (c));
                if (juce::SharedResourcePointer<suite::ThemeManager>()->current().name != before) ++selectorChosen;
            };
            selectorTimer = std::make_unique<LambdaTimer> (pick);
            pick();
            selectorTimer->startTimer (800);
        });
        // the second page: a colour dragged at the rate of a quick mouse, then the pictures of the Art table
        at (16.2, [this, phase, cards]
        {
            selectorTimer.reset();
            phase ({});
            selectorListed = (int) cards().size();
            pressOn (*editor, "customise");
        });
        at (16.8, [this, phase]
        {
            phase ("dragging a colour");
            selectorStep = 0;
            auto* c = withID (*editor, "chooser");
            if (c == nullptr) return;
            const auto drag = [c] (int k, int what)
            {
                const auto a = (float) k * 0.05f;
                const juce::Point<float> p ((0.5f + 0.4f * std::cos (a)) * (float) c->getWidth(), (0.3f + 0.2f * std::sin (a)) * (float) c->getHeight());
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, juce::MouseInputSource::defaultPressure,
                                          0.0f, 0.0f, 0.0f, 0.0f, c, c, now, p, now, 1, true);
                if (what == 0) c->mouseDown (e); else if (what == 1) c->mouseDrag (e); else c->mouseUp (e);
            };
            drag (0, 0);
            selectorDragged = juce::SharedResourcePointer<suite::ThemeManager>()->current().name;
            selectorTimer = std::make_unique<LambdaTimer> ([this, drag] { drag (++selectorStep, 1); });
            selectorTimer->startTimer (4);
        });
        at (20.8, [this, phase]
        {
            selectorTimer.reset();
            phase ("the Art table's pictures");
            pressOn (*editor, "tabs@0.93,0.5");
            selectorLast = 0.0;
            const auto opened = juce::Time::getMillisecondCounterHiRes();
            selectorTimer = std::make_unique<LambdaTimer> ([this, opened]
            {
                auto* c = withID (*editor, "picture");
                if (c == nullptr || selectorPictures > 0.0) return;
                const auto shot = c->createComponentSnapshot (c->getLocalBounds().withHeight (juce::jmin (c->getHeight(), 300)), true, 1.0f);
                int there = 0;
                for (int k = 0; k < 9; ++k)
                {
                    std::set<juce::uint32> colours;
                    for (int x = 0; x < 80; x += 2) colours.insert (shot.getPixelAt (k % 3 * (c->getWidth() + 8) / 3 + 6 + x, k / 3 * 80 + 30).getARGB());
                    there += colours.size() > 4 ? 1 : 0;
                }
                if (there >= 8) selectorPictures = juce::Time::getMillisecondCounterHiRes() - opened;
            });
            selectorTimer->startTimer (50);
        });
        at (25.0, [this, phase]
        {
            selectorTimer.reset();
            phase ({});
            // (a test that finds no theme to choose measures nothing: it once passed like that)
            const bool ok = selectorListed >= (int) suite::Theme::factoryPresets().size() && selectorChosen == 5 && selectorStep > 200 && selectorPictures > 0.0;
            std::printf ("SELECTOR %d moves of the mouse; the first pictures of the Art table all there after %.0f ms\n", selectorStep, selectorPictures);
            std::printf ("selector-test: %d themes in the list, %d of 5 chosen: %s\n", selectorListed, selectorChosen, ok ? "ok" : "FAILED");
            std::fflush (stdout);
            quit();
        });
    }

    static juce::Component* withID (juce::Component& c, const juce::String& id)
    {
        if (c.getComponentID() == id && c.isShowing()) return &c;
        for (auto* child : c.getChildren()) if (auto* found = withID (*child, id)) return found;
        return nullptr;
    }

    static void pressOn (juce::Component& root, juce::String what)
    {
        const bool only = what.startsWith ("over:");
        if (only) what = what.substring (5);
        auto* c = withID (root, what.upToFirstOccurrenceOf ("@", false, false));
        if (c == nullptr) { std::printf ("press: no \"%s\" on screen\n", what.toRawUTF8()); std::fflush (stdout); return; }
        if (auto* b = dynamic_cast<juce::Button*> (c)) { if (b->isEnabled()) b->triggerClick(); else std::printf ("press: \"%s\" is off\n", what.toRawUTF8()); return; }
        const auto at = juce::StringArray::fromTokens (what.fromFirstOccurrenceOf ("@", false, false), ",", "");
        const juce::Point<float> p ((float) c->getWidth() * (at.size() > 1 ? at[0].getFloatValue() : 0.5f), (float) c->getHeight() * (at.size() > 1 ? at[1].getFloatValue() : 0.5f));
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, juce::MouseInputSource::defaultPressure,
                                  0.0f, 0.0f, 0.0f, 0.0f, c, c, now, p, now, 1, false);
        juce::Component::SafePointer<juce::Component> alive (c);
        c->mouseMove (e);
        if (only) return;
        c->mouseDown (e);
        if (alive != nullptr) c->mouseUp (e);
    }

    juce::Viewport* selectorViewport()
    {
        for (auto* c : editor->getChildren())
            if (auto* t = dynamic_cast<suite::ThemeEditor*> (c))
                for (auto* v : t->getChildren())
                    if (auto* vp = dynamic_cast<juce::Viewport*> (v)) return vp;
        return nullptr;
    }

    juce::String selectorPhase;
    double selectorLast = 0.0;
    std::vector<double> selectorGaps;
    int selectorStep = 0, selectorChosen = 0, selectorListed = 0;
    double selectorPictures = 0.0;
    juce::String selectorDragged;
    std::unique_ptr<LambdaTimer> selectorTimer;

    std::unique_ptr<FrameDriver> frameDriver;
    std::unique_ptr<juce::Timer> dragger;
    uint32_t drivenFrames = 0;
};
} // namespace

START_JUCE_APPLICATION (PreviewApp)
