#include <set>
#include <thread>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../plugins/Visualhzr/Source/dsp/SpectrumMath.h"
#include <dsp/AlertRules.h>
#include <dsp/MeterEngine.h>
#include <dsp/TempoKey.h>
#include <ui/Art3D.h>
#include <suite_core/gui/MarsPictures.h>
#include <cstdio>
#include "RendererTests.h"
#include "../tools/Preview/CountingContext.h"

using visualhzr::MeterEngine;

static int failures = 0;
static void check (const char* name, double value, double expected, double tol)
{
    const bool ok = std::abs (value - expected) <= tol;
    if (! ok) ++failures;
    std::printf ("[%s] %-48s %9.3f  (expected %.3f +/- %.2f)\n", ok ? " OK " : "FAIL", name, value, expected, tol);
}

/** Feeds a generator for `seconds` in 512-sample blocks. */
template <typename Gen>
static void run (MeterEngine& e, double fs, double seconds, Gen&& gen)
{
    std::vector<float> l (512), r (512);
    const auto total = (int64_t) (fs * seconds);
    for (int64_t pos = 0; pos < total; pos += 512)
    {
        const int n = (int) std::min<int64_t> (512, total - pos);
        for (int i = 0; i < n; ++i) gen (pos + i, l[(size_t) i], r[(size_t) i]);
        e.process (l.data(), r.data(), n);
    }
}

static float dbToGain (double db) { return (float) std::pow (10.0, db / 20.0); }

/** VisualhzrTests file1.wav file2.wav ... : prints what the engine measures on each file. */
static int analyseFiles (int argc, char** argv)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for (int a = 1; a < argc; ++a)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (argv[a]));
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) { std::printf ("cannot read %s\n", argv[a]); continue; }

        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (reader->sampleRate, (int) reader->numChannels);
        juce::AudioBuffer<float> buf ((int) reader->numChannels, 512);
        float minCorr = 1.0f;
        bool sawSilent = false;
        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += 512)
        {
            const int n = (int) std::min<juce::int64> (512, reader->lengthInSamples - pos);
            reader->read (&buf, 0, n, pos, true, true);
            e.process (buf.getReadPointer (0), buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0), n);
            minCorr = juce::jmin (minCorr, e.out.correlation.load());
            sawSilent = sawSilent || e.out.silent.load();
        }
        const auto tp = suite::gainToDb (e.out.truePeakMax.load()), sp = suite::gainToDb (e.out.samplePeakMax.load());
        std::printf ("%-60s M %6.1f  S %6.1f  Mmax %6.1f  I %6.1f  LRA %4.1f  TP %6.2f  SP %6.2f  PLR %4.1f  corr(end) %+.2f  corr(min) %+.2f  silentSeen %d\n",
                     f.getFileName().toRawUTF8(), e.out.momentary.load(), e.out.shortTerm.load(), e.out.momentaryMax.load(),
                     e.out.integrated.load(), e.out.lra.load(), tp, sp, tp - e.out.integrated.load(),
                     e.out.correlation.load(), minCorr, sawSilent ? 1 : 0);
    }
    return 0;
}

/** VisualhzrTests --keyscan file.wav ... : tempo and key estimates every 5 s, as the BPM & Key panel would show. */
static int keyScan (int argc, char** argv)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for (int a = 2; a < argc; ++a)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (argv[a]));
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) { std::printf ("cannot read %s\n", argv[a]); continue; }
        visualhzr::TempoKeyCore c;
        c.prepare (reader->sampleRate);
        juce::AudioBuffer<float> buf ((int) reader->numChannels, 4096);
        std::vector<float> mono (4096);
        std::printf ("%s\n", f.getFileNameWithoutExtension().toRawUTF8());
        double nextReport = 5.0, nextEstimate = 1.0;
        juce::String keys;
        visualhzr::TempoKeyCore::KeyHold hold;      // as the panel: an estimate every second through the hold
        visualhzr::TempoKeyCore::Result held;
        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += 4096)
        {
            const int n = (int) std::min<juce::int64> (4096, reader->lengthInSamples - pos);
            reader->read (&buf, 0, n, pos, true, true);
            for (int i = 0; i < n; ++i)
                mono[(size_t) i] = buf.getNumChannels() > 1 ? 0.5f * (buf.getSample (0, i) + buf.getSample (1, i)) : buf.getSample (0, i);
            c.process (mono.data(), n);
            if (c.streamSeconds() >= nextEstimate)
            {
                nextEstimate += 1.0;
                held = c.estimate();
                if (std::getenv ("VISUALHZR_NOHOLD") == nullptr) hold.apply (held, c.streamSeconds());
            }
            if (c.streamSeconds() >= nextReport)
            {
                nextReport += 5.0;
                const auto r = held;
                keys << (r.key >= 0 ? visualhzr::TempoKeyCore::keyName (r.key, r.minor).replace (" major", "").replace (" minor", "m") : juce::String ("--"))
                     << "(" << juce::String (r.keyConfidence, 2) << ") ";
            }
        }
        auto r = c.estimate();
        if (std::getenv ("VISUALHZR_NOHOLD") == nullptr) hold.apply (r, c.streamSeconds());
        std::printf ("  over time: %s\n  final: %s%s  conf %.2f  tuning %+.1f c   bpm %.1f (alt %.1f, conf %.2f)\n  chroma:",
                     keys.toRawUTF8(), visualhzr::TempoKeyCore::keyName (r.key, r.minor).toRawUTF8(), r.relativeAsLikely ? " (or relative)" : (r.parallelAsLikely ? " (or parallel)" : ""),
                     r.keyConfidence, r.tuningCents, r.bpm, r.altBpm, r.confidence);
        for (auto v : r.chroma) std::printf (" %.2f", v);
        std::printf ("\n  bass:");
        for (auto v : r.bass) std::printf (" %.2f", v);
        std::printf ("\n");
    }
    return 0;
}

/** VisualhzrTests --tempo-precision : grooves placed sample-exactly at known tempos (as a DAW renders
    them), the estimate printed every few seconds with three decimals - to see the error, not just pass. */
static int tempoPrecision()
{
    const double tp = juce::MathConstants<double>::twoPi;
    struct Groove { const char* name; std::vector<double> kicks, claps; double hatStep; bool b808; };
    const Groove grooves[] = {
        { "four on the floor", { 0.0, 1.0, 2.0, 3.0 }, { 1.0, 3.0 }, 0.5, false },
        { "trap half-time",    { 0.0, 0.75, 2.5 },     { 2.0 },      0.5, true },
        { "trap dotted",       { 0.0, 1.5, 2.75 },     { 2.0 },      1.0 / 3.0, true },
    };
    double worst = 0.0;
    for (double fs : { 44100.0, 48000.0 })
        for (double bpm : { 140.0, 128.0, 93.0, 174.0, 120.0, 86.0, 150.0, 100.0, 100.5, 127.5 })
            for (auto& gv : grooves)
            {
                const double secs = 30.0;
                std::vector<float> x ((size_t) (fs * secs), 0.0f);
                juce::Random r2 (7);
                // every hit at the sample a sequencer would put it on: round (beat position * samples per beat)
                const double spb = 60.0 / bpm * fs;
                auto add = [&] (double beatPos, double len, const std::function<double (double)>& sig)
                {
                    const auto i0 = (size_t) std::llround (beatPos * spb);
                    for (size_t i = 0; i < (size_t) (len * fs) && i0 + i < x.size(); ++i) x[i0 + i] += (float) sig ((double) i / fs);
                };
                const double totalBeats = secs * bpm / 60.0;
                for (double b0 = 0.0; b0 < totalBeats; b0 += 4.0)
                {
                    for (double k : gv.kicks)
                    {
                        add (b0 + k, 0.5, [&] (double t) { double ph = tp * (48.0 * t + 110.0 * 0.02 * (1.0 - std::exp (-t / 0.02))); return std::sin (ph) * std::exp (-t / 0.3) * 0.5; });
                        if (gv.b808) add (b0 + k, 1.0, [&] (double t) { return std::tanh (2.5 * std::sin (tp * 46.25 * t)) * std::exp (-t / 0.9) * 0.3; });
                    }
                    for (double c : gv.claps)
                        add (b0 + c, 0.3, [&] (double t) { return (r2.nextDouble() - 0.5) * 1.4 * std::exp (-t / 0.12) * 0.5; });
                    for (double h = 0.0; h < 3.999; h += gv.hatStep)
                        add (b0 + h, 0.06, [&] (double t) { return (r2.nextDouble() - 0.5) * std::exp (-t / 0.025) * 0.35; });
                }
                for (auto& v : x) v = (float) std::tanh (v * 1.2) * 0.6f;
                visualhzr::TempoKeyCore c;
                c.prepare (fs);
                juce::String line;
                double next = 8.0;
                for (size_t i = 0; i < x.size(); i += 512)
                {
                    c.process (x.data() + i, (int) std::min<size_t> (512, x.size() - i));
                    if (c.streamSeconds() >= next)
                    {
                        next += 4.0;
                        const auto e = c.estimate();
                        line << juce::String (e.bpm, 3) << " ";
                        if (c.streamSeconds() > 11.0) worst = std::max (worst, std::abs ((double) e.bpm - bpm));
                    }
                }
                std::printf ("%5.0f Hz  %6.1f  %-18s %s\n", fs, bpm, gv.name, line.toRawUTF8());
            }
    std::printf ("worst error after 11 s: %.3f BPM\n", worst);
    return 0;
}

/** Small text must read in every theme: at least 4.5 : 1 against the surface it is drawn on, measured here on
    panels and displays of real sizes (the median pixel where the text goes, not what the theme asked for). */
/** Night Drive: the speed and the gear stand clear of everything else, whole, in a window of any size. */
static void dashboardFigures()
{
    int sizes = 0, bad = 0;
    juce::String first;
    for (int w = 140; w <= 2000; w += 7)
        for (int h = 60; h <= 1100; h += 13)
        {
            ++sizes;
            const auto faults = suite::scene::dashboardFaults ((float) w, (float) h);
            if (faults.isEmpty()) continue;
            if (bad++ == 0) first = juce::String (w) + "x" + juce::String (h) + ": " + faults.joinIntoString (", ");
        }
    std::cout << "dashboard figures: " << sizes << " window sizes, " << bad << " with one on top of something" << (bad > 0 ? " (first " + first + ")" : juce::String()) << std::endl;
    if (bad > 0) ++failures;
}

static void legibility (bool table)
{
    using suite::Role;
    using suite::Theme;
    auto drawn = [] (int w, int h, auto&& paint)
    {
        juce::Image img (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
        { juce::Graphics g (img); paint (g); }
        return img;
    };
    auto median = [] (const juce::Image& img, juce::Rectangle<int> area)
    {
        std::vector<juce::Colour> px;
        const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x) px.push_back (bd.getPixelColour (x, y));
        std::nth_element (px.begin(), px.begin() + (std::ptrdiff_t) px.size() / 2, px.end(),
                          [] (juce::Colour a, juce::Colour b) { return a.getPerceivedBrightness() < b.getPerceivedBrightness(); });
        return px[px.size() / 2];
    };

    if (table) std::printf ("%-15s %23s %23s %23s\n", "theme", "names, units (before)", "scales (before)", "titles (before)");
    for (const auto& raw : Theme::factoryPresets())
    {
        const auto t = raw.legible();
        const auto card = drawn (204, 138, [&] (juce::Graphics& g) { g.fillAll (raw[Role::chassis]); suite::draw::card (g, { 1.0f, 1.0f, 202.0f, 136.0f }, raw); });
        const auto body = drawn (1240, 760, [&] (juce::Graphics& g) { suite::draw::chassis (g, { 0.0f, 0.0f, 1240.0f, 760.0f }, raw); });
        const auto disp = drawn (700, 420, [&] (juce::Graphics& g)
        {
            g.fillAll (raw[Role::chassis]);
            suite::draw::screenOverlay (g, suite::draw::screen (g, { 1.0f, 1.0f, 698.0f, 418.0f }, raw), raw);
        });
        const juce::Colour onCard[]    = { median (card, { 12, 8, 100, 12 }), median (card, { 12, 112, 100, 12 }), median (body, { 200, 14, 300, 14 }), median (body, { 60, 736, 300, 14 }) };
        const juce::Colour onDisplay[] = { median (disp, { 14, 10, 110, 12 }), median (disp, { 60, 398, 560, 12 }), median (disp, { 670, 60, 24, 280 }) };

        auto least = [] (juce::Colour text, auto& surfaces)
        {
            float k = 99.0f;
            for (auto s : surfaces) k = juce::jmin (k, suite::draw::contrast (s.overlaidWith (text), s));
            return k;
        };
        const float names  = least (t[Role::labelDim], onCard),    namesWas  = least (raw[Role::labelDim], onCard);
        const float scales = least (t.axis(), onDisplay),          scalesWas = least (raw[Role::screenText].withAlpha (0.45f), onDisplay);
        const float titles = least (t.caption(), onDisplay),       titlesWas = least (raw[Role::screenText].withAlpha (0.6f), onDisplay);
        if (table)
            std::printf ("%-15s %14.1f (%4.1f) %16.1f (%4.1f) %16.1f (%4.1f)\n", raw.name.toRawUTF8(), names, namesWas, scales, scalesWas, titles, titlesWas);
        else
            check (("readable text, " + raw.name + ": least contrast (4.5 or more)").toRawUTF8(),
                   juce::jmin (4.5f, juce::jmin (names, scales, titles)), 4.5, 0.001);
        // the theme itself is untouched: what is saved, compared and edited stays the user's
        if (! (t == [&] { auto same = raw; same[Role::label] = t[Role::label]; same[Role::labelDim] = t[Role::labelDim]; return same; }()))
            check (("legible() changes only text colours: " + raw.name).toRawUTF8(), 0.0, 1.0, 0.0);
    }
}

/** Night Drive as the processor draws it: a car we pass leaves by the edge of the glass, bit by bit.  (It vanished whole at
    a metre and a half, in wide windows still in the middle of its lane: it looked as if we had gone through it.) */
static void passing()
{
    using namespace suite;
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    Theme theme;
    for (auto& t : Theme::factoryPresets()) if (t.name == "Night Drive") theme = t;
    for (auto size : { juce::Point<int> (940, 150), juce::Point<int> (640, 420), juce::Point<int> (300, 560) })
        for (int seed : { 3, 2 })               // a car, a lorry
        {
            auto picture = [&] (bool withCar, float z)
            {
                scene::State st;
                st.rng.setSeed (1);
                scene::Input in;
                in.silent = true; in.seconds = 50.0;
                if (withCar)
                {
                    scene::State::Car c;
                    c.lane = st.myLane + 1; c.x = st.camX + 3.6f; c.z = z; c.seed = seed; c.v = c.want = st.speed;
                    st.cars.push_back (c);
                }
                juce::Image img (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
                scene::Canvas canvas (img);
                scene::paint (canvas.g, img.getBounds().toFloat(), theme, in, st, theme.artKind(), false);
                return img;
            };
            const auto road = picture (false, 0.0f);
            const juce::Image::BitmapData r (road, juce::Image::BitmapData::readOnly);
            double before = 0.0, most = 0.0, drop = 0.0;
            for (float z = 16.0f; z > -13.0f; z -= 0.2f)
            {
                const auto img = picture (true, z);
                const juce::Image::BitmapData p (img, juce::Image::BitmapData::readOnly);
                int n = 0;
                for (int y = 0; y < p.height; ++y)
                    for (int x = 0; x < p.width; ++x)
                    {
                        const auto a = p.getPixelColour (x, y), b = r.getPixelColour (x, y);
                        if (std::abs (a.getRed() - b.getRed()) + std::abs (a.getGreen() - b.getGreen()) + std::abs (a.getBlue() - b.getBlue()) > 24) ++n;
                    }
                most = juce::jmax (most, (double) n);
                drop = juce::jmax (drop, before - n);
                before = n;
            }
            const double share = most > 0.0 ? drop / most : 1.0;
            std::printf ("night drive %dx%d, %s: at most %.0f points, the largest loss in 20 cm is %.0f %% of it, %.0f left at the end\n", size.x, size.y, seed == 2 ? "a lorry" : "a car", most, 100.0 * share, before);
            check ("night drive: a car we pass leaves bit by bit (a third at once, at most)", juce::jmax (0.34, share), 0.34, 0.0001);
            check ("night drive: and leaves altogether", before, 0.0, 0.0);
        }
}

/** Night Drive: nobody drives through anybody, whatever the music does and however unevenly the pictures come. */
static void traffic()
{
    using namespace suite;
    // our car: 1.9 m wide, from 2.2 m behind the driver's eyes to 1.9 m ahead of them; a car is 4.5 m long, a lorry 11.8
    auto lorry = [] (const scene::State::Car& c)    { return c.seed % 5 == 2; };
    auto length = [&] (const scene::State::Car& c)  { return lorry (c) ? 11.8f : 4.5f; };
    auto half = [&] (const scene::State::Car& c)    { return lorry (c) ? 1.27f : 0.95f; };
    long steps = 0, ours = 0, theirs = 0, vanished = 0, jumps = 0;
    double driven = 0.0, metres = 0.0, laneChanges = 0.0, closest = 1.0e9, hardest = 0.0;
    float fastest = 0.0f;
    for (int song = 0; song < 60; ++song)
    {
        scene::State st;
        st.rng.setSeed (song * 7919 + 1);
        juce::Random rng (song + 1);
        scene::Input in;
        in.silent = false;
        const float loud = (float) (song % 6) / 5.0f, bpm = 80.0f + 12.0f * (float) (song % 9);
        double t = 0.0, lastBeat = 0.0;
        int lane = st.myLane;
        std::vector<scene::State::Car> before;
        while (t < 150.0)
        {
            // a steady screen; one that stutters; a slow one
            const float dt = song % 3 == 0 ? 1.0f / 60.0f : song % 3 == 1 ? (rng.nextFloat() < 0.03f ? 0.2f : 1.0f / 72.0f) : 0.033f + 0.05f * rng.nextFloat();
            t += dt;
            in.seconds = t;
            in.beat = in.beat * std::exp (-dt / 0.18f);
            if (t - lastBeat >= 60.0 / bpm) { lastBeat = t; in.beat = 1.0f; }
            // the music rises and falls, and stops now and then
            const bool pause = std::fmod (t, 50.0) > 46.0;
            in.silent = pause;
            in.level = pause ? 0.0f : juce::jlimit (0.0f, 1.0f, loud + 0.35f * std::sin ((float) t * 0.21f + (float) song) + 0.2f * (rng.nextFloat() - 0.5f));
            in.low = juce::jlimit (0.0f, 1.0f, in.level * (0.6f + 0.4f * in.beat));
            const float speedBefore = st.speed;
            before = st.cars;
            scene::drive (in, st, dt);
            ++steps; driven += dt; metres += st.speed * dt; fastest = juce::jmax (fastest, st.speed);
            hardest = juce::jmax (hardest, (double) (speedBefore - st.speed) / dt);
            if (st.myLane != lane) { lane = st.myLane; laneChanges += 1.0; }
            for (size_t i = 0; i < st.cars.size(); ++i)
            {
                const auto& c = st.cars[i];
                const bool beside = std::abs (c.x - st.camX) < half (c) + 0.95f;
                const float gap = c.z > -2.2f ? c.z - 1.9f : -2.2f - (c.z + length (c));
                if (beside) { closest = juce::jmin (closest, (double) gap); if (gap < 0.0f) ++ours; }
                for (size_t k = i + 1; k < st.cars.size(); ++k)
                {
                    const auto& o = st.cars[k];
                    if (std::abs (o.x - c.x) < half (c) + half (o) && c.z < o.z + length (o) && o.z < c.z + length (c)) ++theirs;
                }
            }
            for (auto& b : before)
            {
                const scene::State::Car* now = nullptr;
                for (auto& c : st.cars) if (c.seed == b.seed) now = &c;
                if (now == nullptr) { if (b.z + length (b) > -1.0f && b.z < 180.0f) ++vanished; }         // gone while it can still be seen
                else if (std::abs ((now->z - b.z) + (st.speed - b.v) * dt) > 1.5f + 12.0f * dt) ++jumps;   // moved by more than its speed
            }
        }
    }
    std::printf ("night drive: %.0f min, %ld steps: through us %ld, through each other %ld, vanished in sight %ld, jumped %ld\n",
                 driven / 60.0, steps, ours, theirs, vanished, jumps);
    std::printf ("  closest %.2f m, hardest braking %.0f m/s2, lane changes %.1f a minute, average %.0f km/h, fastest %.0f km/h\n",
                 closest, hardest, laneChanges / (driven / 60.0), metres / driven * 3.6, (double) fastest * 3.6);
    check ("night drive: pictures with a car through ours", (double) ours, 0.0, 0.0);
    check ("night drive: pictures with a car through another", (double) theirs, 0.0, 0.0);
    check ("night drive: metres to the nearest one in our way (2.5 or more)", juce::jmin (2.5, closest), 2.5, 0.0);
    check ("night drive: cars that vanish in sight", (double) vanished, 0.0, 0.0);
    check ("night drive: cars that jump", (double) jumps, 0.0, 0.0);
    check ("night drive: it still cuts through the traffic (8 lane changes a minute or more)", juce::jmin (8.0, laneChanges / (driven / 60.0)), 8.0, 0.0);
}

/** Theme files: a theme the user made is never lost, the same file is always the same theme, failures are reported. */
static void themeFiles()
{
    using suite::Theme;
    using suite::ThemeManager;
    std::printf ("\n--- theme files ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = juce::File::createTempFile ("themes");
    folder.createDirectory();
    auto yes = [] (const char* what, bool ok) { check (what, ok ? 1.0 : 0.0, 1.0, 0.0); };
    auto variation = [] (const juce::String& name, float glow) { auto t = Theme::defaultTheme(); t.name = name; t.glow = glow; return t; };
    auto fileOf = [&folder] (const juce::String& name, const juce::String& text) { auto f = folder.getChildFile (name); f.replaceWithText (text); return f; };
    auto glowOf = [] (const ThemeManager& m, const juce::String& name)
    {
        for (auto& t : m.getUserThemes()) if (t.name == name) return t.glow;
        return -1.0f;
    };
    {
        ThemeManager m (folder.getChildFile ("data"));
        auto mine = variation ("My theme", 0.25f);
        yes ("save a theme", m.saveUserTheme (mine).wasOk() && m.current() == mine);

        // a friend's theme with the same name
        const auto friends = folder.getChildFile ("friend.json");
        yes ("export a theme", m.exportTheme (variation ("My theme", 0.75f), friends).wasOk());
        const auto in = m.importTheme (friends);
        yes ("import under a name already taken: both kept", in.result.wasOk() && in.added && in.renamed && in.theme.name == "My theme 2"
             && juce::approximatelyEqual (glowOf (m, "My theme"), 0.25f) && juce::approximatelyEqual (glowOf (m, "My theme 2"), 0.75f) && m.current() == in.theme);
        const auto again = m.importTheme (friends);
        yes ("import it again: no copy", again.result.wasOk() && ! again.added && m.getUserThemes().size() == 2);

        // files that are not themes, or not there at all
        const auto before = m.current();
        bool refused = true;
        for (auto& f : { fileOf ("notes.json", "this is not a theme"), fileOf ("project.json", "{\"name\":\"x\",\"tracks\":[1,2]}"),
                         fileOf ("empty.json", ""), folder.getChildFile ("nowhere.json"), folder })
            refused = refused && m.importTheme (f).result.getErrorMessage().contains (f.getFileName());
        yes ("not a theme: refused, by name, nothing changed", refused && m.getUserThemes().size() == 2 && m.current() == before);

        // a file with only a colour in it, whatever theme is on
        const auto partial = fileOf ("ocean.json", "{\"colours\":{\"accent\":\"#3366CC\"}}");
        const auto one = m.importTheme (partial).theme;
        yes ("a theme without a name: the file's", one.name == "ocean");
        m.deleteUserTheme ("ocean");
        for (auto& f : Theme::factoryPresets()) if (f.name == "Arctic") m.setCurrent (f);
        yes ("the same file is the same theme", m.importTheme (partial).theme == one);
        m.deleteUserTheme ("ocean");

        // changing a factory theme twice gives two themes
        for (float glow : { 0.11f, 0.22f })
        {
            auto t = Theme::defaultTheme();
            t.glow = glow;
            t = m.asUserTheme (t);
            m.saveUserTheme (t);
        }
        const auto base = Theme::defaultTheme().name;
        yes ("two variations of a factory theme: both kept", juce::approximatelyEqual (glowOf (m, base + " edit"), 0.11f) && juce::approximatelyEqual (glowOf (m, base + " edit 2"), 0.22f));

        // names that would share a file, and names as long as they can be
        auto slash = variation ("AC/DC", 0.3f);
        m.saveUserTheme (slash);
        m.importTheme (fileOf ("acdc.json", variation ("ACDC", 0.4f).toJson()));
        const auto longName = juce::String::repeatedString ("0123456789", 5).substring (0, 48);
        for (float glow : { 0.5f, 0.6f }) m.importTheme (fileOf ("long.json", variation (longName, glow).toJson()));
        std::map<juce::String, int> names;
        for (auto& t : m.getUserThemes()) ++names[t.name];
        yes ("names that share a file, or too long: all kept", names.size() == 8 && m.getUserThemes().size() == 8 && juce::approximatelyEqual (glowOf (m, "AC/DC"), 0.3f)
             && juce::approximatelyEqual (glowOf (m, longName), 0.5f));

        yes ("delete one: only that one", m.deleteUserTheme ("AC/DC").wasOk() && ! m.hasUserTheme ("AC/DC") && m.getUserThemes().size() == 7);
        yes ("delete one that is not there: said", m.deleteUserTheme ("Nobody").failed());

        // files copied into the folder by hand: one called like a factory theme, two with the same name inside
        const auto kept = m.getThemesFolder();
        kept.getChildFile ("from a friend.json").replaceWithText (variation (base, 0.71f).toJson());
        kept.getChildFile ("twin a.json").replaceWithText (variation ("Twin", 0.72f).toJson());
        kept.getChildFile ("twin b.json").replaceWithText (variation ("Twin", 0.73f).toJson());
        std::map<juce::String, int> all;
        for (auto& t : m.getAllThemes()) ++all[t.name];
        yes ("copied in by hand: every theme in the list has a name of its own", (int) all.size() == (int) m.getAllThemes().size()
             && juce::approximatelyEqual (glowOf (m, base + " (from a friend)"), 0.71f) && juce::approximatelyEqual (glowOf (m, "Twin"), 0.72f) && juce::approximatelyEqual (glowOf (m, "Twin (twin b)"), 0.73f));
        yes ("the factory theme's name is not one of theirs", ! m.hasUserTheme (base) && m.deleteUserTheme (base).failed());
        yes ("delete one twin: the other stays", m.deleteUserTheme ("Twin (twin b)").wasOk() && juce::approximatelyEqual (glowOf (m, "Twin"), 0.72f) && ! m.hasUserTheme ("Twin (twin b)")
             && kept.getChildFile ("twin a.json").existsAsFile() && ! kept.getChildFile ("twin b.json").existsAsFile());
        // many copies: with one gone, the others keep their names (the theme that is on is deleted by its name)
        for (int i = 1; i <= 6; ++i) kept.getChildFile ("copy " + juce::String (i) + ".json").replaceWithText (variation ("Same", 0.1f * (float) i).toJson());
        std::map<juce::String, float> earlier;
        for (auto& t : m.getUserThemes()) if (t.name.startsWith ("Same")) earlier[t.name] = t.glow;
        const auto gone = std::next (earlier.begin(), 2)->first;
        const bool deleted = m.deleteUserTheme (gone).wasOk();
        int same = 0;
        for (auto& t : m.getUserThemes()) if (const auto e = earlier.find (t.name); e != earlier.end() && juce::approximatelyEqual (e->second, t.glow)) ++same;
        yes ("delete one of six copies: the other five keep their names", earlier.size() == 6 && deleted && same == 5);
        yes ("export where it cannot be written: said", m.exportTheme (mine, folder.getChildFile ("notes.json").getChildFile ("x.json")).failed());
    }
    {
        // the theme that was on, kept by an earlier version: one of ours in its old colours comes back in the new ones
        auto old = Theme::defaultTheme();
        const juce::uint32 colours[] = { 0x141618, 0x2D3236, 0x0A0C0D, 0x1B2226, 0xCFD2C8, 0x6E756F, 0x9DB5A2, 0xE4FF5E, 0x3ED6C8, 0xFF5F1F, 0x8FD14F, 0xFFB000, 0xFF3B30, 0x6FBF4A, 0xE4FF5E, 0xFF3B30 };
        for (size_t i = 0; i < old.colours.size(); ++i) old.colours[i] = juce::Colour (0xff000000u | colours[i]);
        const auto home = folder.getChildFile ("earlier");
        home.createDirectory();
        home.getChildFile ("current-theme.json").replaceWithText (old.toJson());
        { ThemeManager m (home); yes ("a factory theme kept by an earlier version: in its new colours", m.current().colours == Theme::defaultTheme().colours); }
        old.colours[3] = juce::Colour (0xff123456);
        home.getChildFile ("current-theme.json").replaceWithText (old.toJson());
        { ThemeManager m (home); yes ("...but not if a colour of it was changed", m.current().colours == old.colours); }
    }
    {
        // a factory theme that has another name now, and one in new colours: whoever had it on has it on
        auto kept = [&] (const juce::String& name, const std::array<juce::uint32, (size_t) suite::numRoles>& colours)
        {
            auto t = Theme::defaultTheme();
            t.name = name;
            for (size_t i = 0; i < colours.size(); ++i) t.colours[i] = juce::Colour (0xff000000u | colours[i]);
            const auto home = folder.getChildFile ("earlier 2");
            home.createDirectory();
            home.getChildFile ("current-theme.json").replaceWithText (t.toJson());
            ThemeManager m (home);
            return m.current();
        };
        const std::array<juce::uint32, (size_t) suite::numRoles> towers { 0x05070F, 0x1A2140, 0x02040C, 0x0F1838, 0xDFE8FF, 0x6A7499, 0x9FB8FF, 0x8FB7FF, 0xC9A7FF, 0x3D7BFF, 0x6FE0FF, 0xFFD36A, 0xFF4F6D, 0x2B5CFF, 0x8FB7FF, 0xFF4F6D },
                                                          signal { 0x000000, 0xFFFFFF, 0x000000, 0x3A3A3A, 0xFFFFFF, 0xC4C4C4, 0xFFFFFF, 0xFFFF00, 0x00FFFF, 0xFFFF00, 0x00FF66, 0xFFAA00, 0xFF3355, 0x00FF66, 0xFFFF00, 0xFF3355 };
        auto factory = [] (const juce::String& name) { for (auto& t : Theme::factoryPresets()) if (t.name == name) return t; return Theme(); };
        yes ("Tower Boot kept by an earlier version is OG Towers now", kept ("Tower Boot", towers) == factory ("OG Towers") && factory ("OG Towers").artKind() == suite::scene::towers);
        yes ("...and Signal has its new colours", kept ("Signal", signal) == factory ("Signal"));
        const std::array<juce::uint32, (size_t) suite::numRoles> rust { 0x1A1512, 0x3A2C22, 0x0C0907, 0x2A1D14, 0xE8D7C3, 0x8C7560, 0xD9A066, 0xFF9A3D, 0x61C0B5, 0xFF4E1A, 0x9BCB5C, 0xFFC247, 0xFF3D2E, 0xB8742E, 0xFFB347, 0xFF3D2E };
        yes ("...and Rust, whose Art is another one", kept ("Rust", rust) == factory ("Rust") && factory ("Rust").artKind() == suite::scene::rover);
        auto own = towers; own[9] = 0x123456;
        yes ("...but a colour of the user's own stays, with its name", kept ("Tower Boot", own).name == "Tower Boot" && kept ("Tower Boot", own).colours[9] == juce::Colour (0xff123456));
        yes ("no factory theme is called Tower Boot any more", factory ("Tower Boot").name != "Tower Boot");
    }
    {
        ThemeManager blocked (fileOf ("blocked", "a file where the folder should be"));
        auto t = variation ("Lost", 0.5f);
        yes ("save where it cannot be written: said", blocked.saveUserTheme (t).failed());
    }
    folder.deleteRecursively();
}

/** The graphics-card test of Night Drive: it either draws the road, or says why it cannot and nothing breaks. */
/** Pictures evenly apart on every kind of screen: refreshes that arrive up to 1.5 ms late, two minutes of each. */
static void framePacing()
{
    std::printf ("\n--- rhythm of the pictures ---\n");
    juce::Random random (7);
    for (const bool told : { true, false })
    for (const double hz : { 50.0, 59.94, 60.0, 75.0, 90.0, 100.0, 120.0, 144.0, 165.0, 180.0, 240.0, 360.0 })
    {
        suite::draw::FramePacer pacer;
        if (told) pacer.setScreenHz (hz);
        const double late = juce::jmin (1.5, 400.0 / hz);       // (up to 0.4 of a refresh on the fastest screens)
        std::map<int, int> apart;               // refreshes from one picture to the next -> how often
        const int refreshes = (int) (hz * 120.0);
        int last = -1, pictures = 0;
        for (int i = 0; i < refreshes; ++i)
            if (pacer.due (1000.0 * i / hz + late * random.nextDouble(), 60.0) && i > 2 * (int) hz)
            {
                if (last >= 0) { ++apart[i - last]; ++pictures; }
                last = i;
            }
        int most = 0;
        for (const auto& [n, times] : apart) most = juce::jmax (most, times);
        const auto name = juce::String (told ? "told " : "measured ") + juce::String (hz) + " Hz: " + juce::String (pictures / 118.0, 1) + " a second";
        check (name.toRawUTF8(), 100.0 * (pictures - most) / juce::jmax (1, pictures), 0.0, 0.0);      // % out of rhythm
        check ("   between 50 and 90 a second", pictures / 118.0, 70.0, 20.5);
    }
    // six windows on one screen, painted by one thread, the see-through ones at the refresh after their frame; a refresh that
    // comes while the last one is still being painted is lost.  They share the refreshes out, so that hardly any is
    for (const double hz : { 120.0, 144.0, 240.0 })
        for (const double together : { 0.5, 1.1, 1.45 })                 // (what all of it takes, in refreshes)
        {
            const double T = 1000.0 / hz;
            struct Window { std::unique_ptr<suite::draw::FramePacer> pacer; double share; bool through, asked = false; int pictures = 0; };
            std::vector<Window> windows;
            int screen = 0;
            for (const double share : { 0.25, 0.17, 0.17, 0.19, 0.11, 0.11 })
            {
                windows.push_back ({ std::make_unique<suite::draw::FramePacer> (! windows.empty()), share, ! windows.empty() });
                windows.back().pacer->setScreenHz (hz); windows.back().pacer->setScreen (&screen);
            }
            double busy = 0.0;
            const int from = (int) (hz * 12.0), refreshes = (int) (hz * 40.0);
            for (int k = 0; k < refreshes; ++k)
            {
                const double tick = k * T;
                if (tick < busy) continue;
                double now = tick + 0.2 * random.nextDouble();
                for (auto& w : windows)
                {
                    const bool due = w.pacer->due (tick, 60.0);
                    const double paint = together * T * w.share * (0.9 + 0.2 * random.nextDouble());
                    if (w.asked) { now += paint; w.asked = false; w.pacer->painted (paint); }
                    if (! due) continue;
                    if (k >= from) ++w.pictures;
                    if (w.through) w.asked = true; else { now += paint; w.pacer->painted (paint); }
                }
                busy = now;
            }
            const double wanted = hz / suite::draw::FramePacer::refreshesFor (hz, 60.0);
            double least = 1.0e9;
            for (auto& w : windows) least = juce::jmin (least, w.pictures / 28.0);
            const auto name = "six windows, " + juce::String (hz, 0) + " Hz, painting " + juce::String (together, 2) + " refreshes: the slowest";
            check (name.toRawUTF8(), least, wanted, wanted * 0.02);
        }
    // the word of a refresh comes early or late: not one picture more than without that
    for (const double hz : { 60.0, 100.0, 144.0 })
    {
        suite::draw::FramePacer p;
        p.setScreenHz (hz);
        int pictures = 0;
        for (int k = 0; k < (int) (hz * 60.0); ++k) pictures += p.due (1000.0 * k / hz + 0.42 * (random.nextDouble() - 0.5) * 2.0 * 1000.0 / hz, 60.0) ? 1 : 0;
        const auto name = juce::String (hz, 0) + " Hz, heard of early or late: pictures a second";
        const double wanted = hz / suite::draw::FramePacer::refreshesFor (hz, 60.0);
        check (name.toRawUTF8(), pictures / 60.0, wanted, wanted * 0.02);
    }
    // a busy computer: four refreshes in ten never arrive; the screen's rate is still found
    for (const double hz : { 60.0, 120.0 })
    {
        suite::draw::FramePacer pacer;
        for (int i = 0; i < (int) hz * 20; ++i)
            if (random.nextDouble() > 0.4) pacer.due (1000.0 * i / hz + 1.0 * random.nextDouble(), 60.0);
        check ("a busy computer: the screen's rate", pacer.hz(), hz, hz * 0.07);
    }
}

/** Every picture that is made behind the window's back, while the window writes text of its own: JUCE keeps one table of
    letters for the whole program and hands a letter out after letting go of its lock, so that a second thread may find it gone
    (the program went down now and then, on a busy computer).  More makers than the computer has cores, on purpose. */
static void picturesBehindTheWindow()
{
    using namespace suite;
    std::printf ("\n--- pictures made in the background while the window writes ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    std::atomic<bool> stop { false }, empty { false };
    std::atomic<int> made { 0 };
    std::vector<std::thread> makers;
    for (int k = 0; k < juce::SystemStats::getNumCpus() + 3; ++k)
        makers.emplace_back ([&, k]
        {
            const auto themes = Theme::factoryPresets();
            for (size_t i = (size_t) k * 5; ! stop.load(); ++i)
            {
                // (those that write the most, more often)
                const auto& t = i % 2 == 0 ? themes[i / 2 % themes.size()] : *std::find_if (themes.begin(), themes.end(), [] (const Theme& x) { return x.name == "Phosphor"; });
                const auto picture = scene::still (t, 180, 60, [&] { return stop.load(); });
                if (stop.load()) return;
                ++made;
                // (a picture taken before the scene had anything to show would stay in the theme selector for good)
                float low = 1.0f, high = 0.0f;
                for (int y = 0; y < picture.getHeight(); y += 3)
                    for (int x = 0; x < picture.getWidth(); x += 3) { const float b = picture.getPixelAt (x, y).getBrightness(); low = juce::jmin (low, b); high = juce::jmax (high, b); }
                if (high - low < 0.15f && ! empty.exchange (true)) std::printf ("%s: an empty picture\n", t.name.toRawUTF8());
            }
        });
    juce::Image page (juce::Image::ARGB, 400, 300, true, juce::SoftwareImageType());
    const auto until = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    for (int n = 0; juce::Time::getMillisecondCounterHiRes() < until; ++n)
    {
        juce::Graphics g (page);
        g.setColour (juce::Colours::white);
        g.setFont (labelFont (8.0f + 0.25f * (float) (n % 60), n % 2 == 0));
        g.drawText ("THE QUICK BROWN FOX 0123456789", page.getBounds(), juce::Justification::centred, false);
    }
    stop = true;
    for (auto& m : makers) m.join();
    std::printf ("%d pictures of themes made meanwhile\n", made.load());
    const bool ok = made.load() > 5;
    std::printf ("%-52s %s\n", "still standing", ok ? "ok" : "FAILED");
    std::printf ("%-52s %s\n", "no picture is empty", empty.load() ? "FAILED" : "ok");
    if (! ok || empty.load()) ++failures;
}

/** Every world but Night Drive's, one after the other by the same renderer, as when the theme changes: each a whole
    picture, and what they show is the sound of this moment. */
static void lightGpuWorlds()
{
    using namespace suite;
    using S = gpu::SceneRenderer::Status::State;
    auto expect = [] (const char* what, bool ok) { std::printf ("%-52s %s\n", what, ok ? "ok" : "FAILED"); if (! ok) ++failures; };
   #if JUCE_MAC
    constexpr double patience = 60000.0;
   #else
    constexpr double patience = 90000.0;
   #endif
    gpu::SceneRenderer::allowSoftware = true;
    gpu::SceneRenderer card;
    auto previous = gpu::World::road;
    for (auto* name : { "OG Towers", "Hyperdrive", "Fighter Jet", "Carbon", "Lab Cream", "Dusk", "Rust" })
    {
        Theme theme;
        for (auto& t : Theme::factoryPresets()) if (t.name == name) theme = t;
        const int kind = theme.artKind();
        const auto world = scene::worldOf (kind);
        if (! world) { expect (name, false); continue; }
        constexpr int w = 480, h = 320;
        const juce::Rectangle<float> area (0.0f, 0.0f, (float) w, (float) h);
        scene::State scene_;
        scene_.byCard = true;
        scene::Input now;
        juce::Image small (juce::Image::RGB, w / 8, h / 8, true, juce::SoftwareImageType());
        now.silent = false; now.level = now.low = now.mid = now.high = 0.6f; now.bands.fill (0.6f);
        for (int i = 0; i < 240; ++i)
        {
            now.seconds += 1.0 / 60.0;
            juce::Graphics g (small);
            g.addTransform (juce::AffineTransform::scale (0.125f));
            scene::paint (g, area, theme, now, scene_, kind, false);
        }
        // the same place twice: the lower bands loud, then the upper ones
        juce::Image pictures[2];
        for (int k = 0; k < 2; ++k)
        {
            for (size_t b = 0; b < now.bands.size(); ++b) now.bands[b] = (b < 12) == (k == 0) ? 0.9f : 0.0f;
            // (Rust shows no bands there but the stereo image: first mono, then wide)
            if (kind == scene::rover) for (size_t j = 0; j < 128; ++j) { const float m = 0.45f * std::sin ((float) j * 0.21f), d = k == 0 ? 0.0f : 0.45f * std::sin ((float) j * 0.37f); now.left[j] = m - d; now.right[j] = m + d; }
            // (blocks that show the last moments, giants that rise and sink: the new sound first has to get there)
            for (int i = 0; i < (kind == scene::skyline ? 20 : (kind == scene::rover ? 60 : 0)); ++i)
            {
                now.seconds += 1.0 / 60.0;
                juce::Graphics g (small);
                scene::paint (g, area, theme, now, scene_, kind, false);
            }
            const auto before = card.latest (*world);
            card.submit (scene::worldFrame (kind, area, theme, now, scene_, w, h));
            const auto until = juce::Time::getMillisecondCounterHiRes() + patience;
            while (juce::Time::getMillisecondCounterHiRes() < until && card.status().state != S::unavailable
                    && (card.latest (*world).isNull() || card.latest (*world) == before)) juce::Thread::sleep (5);
            pictures[k] = card.latest (*world);
        }
        std::printf ("%s: %s\n", name, gpu::SceneRenderer::report().toRawUTF8());
        const auto s = card.status();
        // no card and no stand-in at all: it says so, and there is nothing to look at.  (A card that refuses a scene has a name.)
        if (s.state == S::unavailable && s.card.isEmpty()) { expect ("no graphics card here: it says why", s.why.isNotEmpty()); return; }
       #if JUCE_MAC
        // too slow is not broken: said out loud, so that nobody takes this for a picture that was looked at
        if (s.state == S::starting) { std::printf ("NOT CHECKED: this computer has no graphics card and its stand-in did not finish in time\n"); return; }
       #endif
        expect ("both pictures, the size asked for", pictures[0].getWidth() == w && pictures[1].getHeight() == h && card.status().state == S::running);
        expect ("nothing left of the world before", card.latest (previous).isNull());
        previous = *world;
        if (pictures[0].isNull() || pictures[1].isNull()) continue;
        double light[2] {}, ink = 0.0;
        for (int k = 0; k < 2; ++k)
            for (int y = 0; y < h; y += 2)
                for (int x = 0; x < w; x += 2)
                {
                    const auto c = pictures[k].getPixelAt (x, y);
                    if (c.getAlpha() != 255) ink = -1e9;
                    light[k] += c.getBrightness() / (double) (w * h / 4);
                    ink += std::abs (c.getBrightness() - pictures[0].getPixelAt (w - 1 - x, y).getBrightness()) / (double) (w * h / 2);
                }
        std::printf ("light %.3f / %.3f, uneven %.3f\n", light[0], light[1], ink);
        expect ("opaque, neither black nor burnt, not flat", light[0] > 0.04 && light[0] < 0.75 && light[1] > 0.04 && light[1] < 0.75 && ink > 0.02);
        // where the change shows: the bass stands in the middle (towers), low on the slopes (Hyperdrive), on the left of the
        // cockpit's own spectrum (Fighter Jet)
        auto glow = [&] (int k, juce::Rectangle<float> part_)
        {
            double sum = 0.0; int n = 0;
            const auto r = part_.toNearestInt();
            for (int y = r.getY(); y < r.getBottom(); ++y)
                for (int x = r.getX(); x < r.getRight(); ++x) { sum += pictures[k].getPixelAt (juce::jlimit (0, w - 1, x), juce::jlimit (0, h - 1, y)).getBrightness(); ++n; }
            return sum / juce::jmax (1, n);
        };
        if (*world == gpu::World::fighter)
        {
            // (the instrument panel is the scene's own, over the card's picture and over the processor's alike)
            const auto screen = scene::fighterSpectrum (area);
            const auto left = screen.withWidth (screen.getWidth() * 0.46f), right = screen.withLeft (screen.getX() + screen.getWidth() * 0.54f);
            for (const bool byCard : { true, false })
            {
                for (int k = 0; k < 2; ++k)
                {
                    for (size_t band = 0; band < now.bands.size(); ++band) now.bands[band] = (band < 12) == (k == 0) ? 0.9f : 0.0f;
                    juce::Image whole (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
                    scene_.world = byCard ? card.latest (*world) : juce::Image();
                    { scene::Canvas c (whole); scene::paint (c.g, area, theme, now, scene_, kind, false); }
                    pictures[k] = whole;
                }
                scene_.world = {};
                std::printf ("bass: %.3f | %.3f   highs: %.3f | %.3f\n", glow (0, left), glow (0, right), glow (1, left), glow (1, right));
                expect (byCard ? "the cockpit's spectrum shows the bands" : "...without the card too", glow (0, left) > 2.0 * glow (0, right) && glow (1, right) > 2.0 * glow (1, left));
            }
        }
        else
        {
            double change = 0.0;
            for (int y = 0; y < h; y += 2)
                for (int x = 0; x < w; x += 2)
                    change += std::abs (pictures[0].getPixelAt (x, y).getBrightness() - pictures[1].getPixelAt (x, y).getBrightness()) / (double) (w * h / 4);
            std::printf ("change %.3f\n", change);
            expect ("other bands, other lights", change > (kind == scene::rover ? 0.01 : 0.02));
        }
        if (*world == gpu::World::mars)
        {
            // the portal that the card draws is the one that the scene has worked out: its bright edge, looking up and to the sides from its middle
            constexpr int W = 960, H = 640;
            const juce::Rectangle<float> all (0.0f, 0.0f, (float) W, (float) H);
            const auto place = scene::gatePlace (all);
            auto listen = [&] (float mid, float side, bool silent, int frames)
            {
                now.silent = silent; now.level = silent ? 0.0f : 0.8f; now.beat = 0.0f; now.vuL = silent ? -40.0f : -8.0f; now.vuR = silent ? -40.0f : -14.0f;
                for (size_t j = 0; j < 128; ++j) { const float m = mid * std::sin ((float) j * 0.21f), d = side * std::sin ((float) j * 0.37f); now.left[j] = m - d; now.right[j] = m + d; }
                for (int i = 0; i < frames; ++i) { now.seconds += 1.0 / 60.0; juce::Graphics g (small); scene::paint (g, all, theme, now, scene_, kind, false); }
                const auto before = card.latest (*world);
                card.submit (scene::worldFrame (kind, all, theme, now, scene_, W, H));
                const auto until = juce::Time::getMillisecondCounterHiRes() + patience;
                while (juce::Time::getMillisecondCounterHiRes() < until && card.latest (*world) == before) juce::Thread::sleep (5);
                return card.latest (*world);
            };
            auto lit = [&] (const juce::Image& img, juce::Point<float> at) { float sum = 0.0f; for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) sum += img.getPixelAt (juce::roundToInt (at.x) + x, juce::roundToInt (at.y) + y).getBrightness() / 9.0f; return sum; };
            float worst = 0.0f, inside = 0.0f;
            for (const auto& ms : { juce::Point<float> (0.5f, 0.0f), { 0.5f, 0.10f }, { 0.42f, 0.42f } })
            {
                const auto img = listen (ms.x, ms.y, false, 120);
                const auto figure = scene_.mars.gate.figure;
                for (const float lean : { -1.5708f, -0.35f, -0.18f, 0.0f, 0.18f, 0.35f, 1.5708f })
                {
                    const juce::Point<float> way (std::sin (lean), std::cos (lean));
                    float edge = 0.0f, seen = 0.0f, most = -1.0f;
                    for (float r = 0.03f; r < 1.4f; r += 0.01f) if (scene::gateEdge (way * r, figure) < 0.0f) edge = r;
                    if (std::abs (lean) > 0.1f && (std::abs (lean) < 1.0f) == (figure[3] < 0.3f)) continue;      // (their hands are there)
                    for (float r = juce::jmax (0.0f, edge - 0.25f); r < edge + 0.25f; r += 0.01f)
                    {
                        // where it gets darker the most, going out
                        const float fall = lit (img, place.middle + juce::Point<float> (way.x, -way.y) * (r * place.reach)) - lit (img, place.middle + juce::Point<float> (way.x, -way.y) * ((r + 0.05f) * place.reach));
                        if (fall > most) { most = fall; seen = r + 0.025f; }
                    }
                    worst = juce::jmax (worst, std::abs (seen - edge));
                    std::printf ("  side %.2f, leaning %+.2f: worked out %.3f, seen %.3f (falls by %.2f)\n", ms.y, lean, edge, seen, most);
                }
                if (const auto to = juce::SystemStats::getEnvironmentVariable ("VHZ_TEST_PICTURES", {}); to.isNotEmpty()) { juce::File f (to + "/gate" + juce::String (juce::roundToInt (ms.y * 100.0f)) + ".png"); f.deleteFile(); juce::FileOutputStream o (f); juce::PNGImageFormat().writeImageToStream (img, o); }
                inside = lit (img, place.middle);
                if (ms.y < 0.4f) continue;
                // the lamps on their chests, counted on the picture
                int counted[2] {};
                for (int who = 0; who < 2; ++who)
                    for (int k = 0; k < 7; ++k)
                    {
                        const float U = place.reach / 0.55f, side = who == 0 ? -1.0f : 1.0f;
                        // (along the plate of its nearer shoulder; it leans back about a point 0.06 over the sand)
                        namespace K = mars::keeper;
                        const float back = scene_.mars.gate.lean[(size_t) who], x = -K::shoulderX + K::lampAt (k).x, y = K::shoulderY + K::lampAt (k).y - K::hip;
                        if (lit (img, { place.middle.x + side * (K::aside - (std::cos (back) * x - std::sin (back) * y)) * U, place.middle.y + 0.60f * U - (K::hip + std::sin (back) * x + std::cos (back) * y) * U }) > 0.6f) ++counted[who];
                    }
                std::printf ("lamps lit on the picture: %d and %d (-8 and -14 VU)\n", counted[0], counted[1]);
                expect ("the keepers' lamps on the picture are the levels", counted[0] == 4 && counted[1] == 2);
            }
            std::printf ("the portal's edge on the picture against the one worked out: at most %.3f of its reach away\n", worst);
            expect ("the portal on the picture is the X-Y figure's", worst < 0.09f);
            {
                // the strip along the top of the screen: nothing of a neighbouring picture shows above a head (it was green), and the lamps can be told apart from dark ones
                constexpr int sw = 972, sh = 120;
                const juce::Rectangle<float> strip (0.0f, 0.0f, (float) sw, (float) sh);
                const auto at = scene::gatePlace (strip);
                const float U = at.reach / 0.55f;
                int green = 0;
                float lamps[2] {};
                for (int k = 0; k < 2; ++k)
                {
                    now.silent = false; now.level = 0.6f; now.vuL = now.vuR = k == 0 ? -17.0f : -5.0f;       // one lamp, five lamps
                    for (int i = 0; i < 90; ++i) { now.seconds += 1.0 / 60.0; juce::Graphics g (small); scene::paint (g, strip, theme, now, scene_, kind, false); }
                    const auto before = card.latest (*world);
                    card.submit (scene::worldFrame (kind, strip, theme, now, scene_, sw, sh));
                    const auto until = juce::Time::getMillisecondCounterHiRes() + patience;
                    while (juce::Time::getMillisecondCounterHiRes() < until && card.latest (*world) == before) juce::Thread::sleep (5);
                    const auto img = card.latest (*world);
                    for (const float who : { -1.0f, 1.0f })
                    {
                        const float x0 = at.middle.x + who * 0.80f * U, y0 = at.middle.y + 0.60f * U, back = scene_.mars.gate.lean[who < 0.0f ? 0 : 1];
                        for (int y = juce::jmax (0, (int) (y0 - 1.36f * U)); y < (int) (y0 - 1.20f * U); ++y)
                            for (int x = (int) (x0 - 0.30f * U); x < (int) (x0 + 0.30f * U); ++x) { const auto c = img.getPixelAt (x, y); if (c.getGreen() > c.getRed() + 6) ++green; }
                        // the lamps on its shoulder: each of them alight or not
                        namespace K = mars::keeper;
                        for (int i = 0; i < 7; ++i)
                        {
                            const float x = -K::shoulderX + K::lampAt (i).x, y = K::shoulderY + K::lampAt (i).y - K::hip;
                            const auto c = img.getPixelAt (juce::roundToInt (x0 - who * (std::cos (back) * x - std::sin (back) * y) * U - 0.5f), juce::roundToInt (y0 - (K::hip + std::sin (back) * x + std::cos (back) * y) * U - 0.5f));
                            lamps[k] += c.getBrightness() > 0.62f ? 0.5f : 0.0f;
                        }
                    }
                }
                std::printf ("in the strip: %d green points over the heads; %.1f lamps alight at -17 VU, %.1f at -5 VU\n", green, lamps[0], lamps[1]);
                expect ("nothing strange over the keepers' heads in the strip", green == 0);
                expect ("...and their lamps can be read there too", lamps[0] == 1.0f && lamps[1] == 5.0f);
            }
            const auto dark = listen (0.0f, 0.0f, true, 400);
            float brightest = 0.0f;
            for (float a = 0.0f; a < 6.2f; a += 0.3f) for (float r = 0.0f; r < 0.7f; r += 0.05f) brightest = juce::jmax (brightest, lit (dark, place.middle + juce::Point<float> (std::cos (a), std::sin (a)) * (r * place.reach)));
            std::printf ("with sound %.2f in its middle, in silence at most %.2f\n", inside, brightest);
            expect ("...and in silence there is none", brightest < 0.55f * inside && scene_.mars.gate.open == 0.0f);
        }
        if (*world == gpu::World::tunnel)
        {
            // the tunnel's end is its beginning, and its pattern comes round every 120 steps: no light changes its place there
            auto look = [&] (float way)
            {
                scene_.tunnelZ = way;
                const auto before = card.latest (*world);
                card.submit (scene::worldFrame (kind, area, theme, now, scene_, w, h));
                const auto until = juce::Time::getMillisecondCounterHiRes() + patience;
                while (juce::Time::getMillisecondCounterHiRes() < until && card.latest (*world) == before) juce::Thread::sleep (5);
                return card.latest (*world);
            };
            auto change = [&] (float from, float to)
            {
                const auto a = look (from), b = look (to);
                double sum = 0.0;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        sum += std::abs (a.getPixelAt (x, y).getBrightness() - b.getPixelAt (x, y).getBrightness()) / (double) (w * h);
                return sum;
            };
            const double same = change (77.0f, 77.0f), step = change (1000.400f, 1000.402f), round_ = change (119.999f, 120.001f), end = change (3119.999f, 0.001f);
            std::printf ("the same place twice %.4f, a small step %.4f, over 120 steps %.4f, from the end to the beginning %.4f\n", same, step, round_, end);
            expect ("the same place twice is the same picture", same < 0.002);
            expect ("the tunnel closes without a jump", round_ < step * 2.0 + 0.004 && end < step * 2.0 + 0.004);
        }
    }
}

static void expectThat (const char* what, bool ok)    { std::printf ("%-52s %s\n", what, ok ? "ok" : "FAILED"); if (! ok) ++failures; }

/** The 3D versions, as they come and as they are chosen; a card that is too slow; a driver that took the program along. */
static void art3d()
{
    using namespace suite;
    using visualhzr::Art3D;
    std::printf ("\n--- 3D Art: what is on, and when it steps back ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    juce::StringArray first;
    for (int w = 0; w < Art3D::numWorlds; ++w) if (Art3D::on ((gpu::World) w, 1.0e5f)) first.add (Art3D::name (w));
    std::printf ("on to begin with: %s\n", first.joinIntoString (", ").toRawUTF8());
    expectThat ("3D to begin with: the four themes asked for", first == juce::StringArray { "Night Drive", "OG Towers", "Hyperdrive", "Fighter Jet" });
    // every theme is known by the world its scene has
    bool named = true;
    for (auto& t : Theme::factoryPresets())
        if (const auto w = scene::worldOf (t.artKind())) named = named && t.name == Art3D::name ((int) *w);
    expectThat ("each 3D scene under its theme's name", named);
    // too slow in a large window: off there, still on in a small one, and tried again when asked for
    Art3D::tooSlowAt (1.0e6f);
    expectThat ("too slow at a size: basic there, 3D in a small one", ! Art3D::on (gpu::World::road, 0.9e6f) && Art3D::on (gpu::World::road, 1.0e5f));
    Art3D::enable (true);
    expectThat ("switched on again: tried again", Art3D::on (gpu::World::road, 0.9e6f));

    // the renderer itself: over the limit for a while, it gives the scene back and says why
   #if ! JUCE_MAC
    gpu::SceneRenderer::allowSoftware = true;
    gpu::SceneRenderer::limitForTests = 0.01f;
    {
        gpu::SceneRenderer card;
        Theme theme; for (auto& t : Theme::factoryPresets()) if (t.name == "Hyperdrive") theme = t;
        scene::State st;
        scene::Input in;
        juce::Image img (juce::Image::RGB, 96, 64, true, juce::SoftwareImageType());
        const auto until = juce::Time::getMillisecondCounterHiRes() + 60000.0;
        while (juce::Time::getMillisecondCounterHiRes() < until && card.status().state != gpu::SceneRenderer::Status::State::unavailable)
        {
            in.seconds += 1.0 / 60.0;
            juce::Graphics g (img);
            scene::paint (g, img.getBounds().toFloat(), theme, in, st, theme.artKind(), false);
            card.submit (scene::worldFrame (theme.artKind(), img.getBounds().toFloat(), theme, in, st, 96, 64));
            juce::Thread::sleep (2);
        }
        const auto s = card.status();
        std::printf ("%s\n", s.why.toRawUTF8());
        expectThat ("a card that cannot keep up gives the scene back", s.card.isEmpty() || (s.tooSlow && s.why.contains ("too slow") && card.latest (gpu::World::hyperdrive).isNull()));
    }
    gpu::SceneRenderer::limitForTests = 0.0f;
    gpu::SceneRenderer::allowSoftware = false;
   #endif

    // a mark on the disk while a card starts; one left by a program that is gone means a crash
    juce::SharedResourcePointer<ThemeManager> themes;
    const auto mark = themes->getSuiteSettings().getFile().getSiblingFile ("graphics-card.starting");
    {
        Art3D::Starting one, two;
        expectThat ("marked while a card starts", mark.existsAsFile() && gpu::processRuns (mark.loadFileAsString().getLargeIntValue()));
    }
    expectThat ("...and no longer", ! mark.existsAsFile());
    expectThat ("a process that never was does not run", ! gpu::processRuns (0) && ! gpu::processRuns (0x7ffffff0));
}

/** A window that grows: the card is never asked for more than it has time for, not even once.  (With steps taken now and
    then, a small window's fine detail was kept, and the first pictures of a large one took ten times as long.) */
static void gpuGrowing()
{
    using namespace suite;
    using S = gpu::SceneRenderer::Status::State;
    gpu::SceneRenderer::allowSoftware = true;
    gpu::SceneRenderer::budgetForTests = 60.0f;
    Theme theme;
    for (auto& t : Theme::factoryPresets()) if (t.name == "OG Towers") theme = t;
    const int kind = theme.artKind();
    const auto world = *scene::worldOf (kind);
    scene::State st;
    scene::Input in;
    in.silent = false; in.level = in.low = 0.5f; in.bands.fill (0.5f);
    gpu::SceneRenderer card;
    auto next = [&] (int w, int h)                  // one more picture: how long it took
    {
        in.seconds += 1.0 / 60.0;
        const juce::Rectangle<float> area (0.0f, 0.0f, (float) w, (float) h);
        juce::Image small (juce::Image::RGB, w / 8, h / 8, true, juce::SoftwareImageType());
        { juce::Graphics g (small); g.addTransform (juce::AffineTransform::scale (0.125f)); scene::paint (g, area, theme, in, st, kind, false); }
        const auto before = card.latest (world);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        card.submit (scene::worldFrame (kind, area, theme, in, st, w, h));
        while (juce::Time::getMillisecondCounterHiRes() - t0 < 40000.0 && card.status().state != S::unavailable && (card.latest (world).isNull() || card.latest (world) == before)) juce::Thread::sleep (1);
        return juce::Time::getMillisecondCounterHiRes() - t0;
    };
    for (int i = 0; i < 140 && card.status().state != S::unavailable; ++i) next (240, 128);
    const auto s = card.status();
    if (s.state != S::running) { std::printf ("growing window: NOT CHECKED (%s)\n", s.why.toRawUTF8()); gpu::SceneRenderer::budgetForTests = 0.0f; return; }
    const float fine = s.detail;
    double usual = 0.0, grown = 0.0;
    for (int i = 0; i < 5; ++i) usual = juce::jmax (usual, next (240, 128));
    std::vector<double> large;
    for (int i = 0; i < 5; ++i) large.push_back (next (1600, 900));
    std::sort (large.begin(), large.end());
    grown = large[2];
    const float coarse = card.status().detail;
    for (int i = 0; i < 80; ++i) next (240, 128);
    const float again = card.status().detail;
    std::printf ("growing window: detail %.2f at 240x128 (%.0f ms a picture), %.2f at 1600x900 (%.0f ms), %.2f back at 240x128\n", fine, usual, coarse, grown, again);
    check ("a window that grows: at most four times the time meant for a picture", grown <= 240.0 ? 1.0 : 0.0, 1.0, 0.0);
    check ("a window that shrinks again: as fine as before", again > fine * 0.8f ? 1.0 : 0.0, 1.0, 0.0);
    gpu::SceneRenderer::budgetForTests = 0.0f;
}

/** The instruments are drawn upon the card's own picture.  When the window changes its size before the card's next picture
    has come, that one has them already: they must not be drawn a second time, in the places of the new size. */
static void instrumentsOnce()
{
    using namespace suite;
    gpu::SceneRenderer::allowSoftware = true;
    Theme theme;
    for (auto& t : Theme::factoryPresets()) if (t.name == "Fighter Jet") theme = t;
    scene::Stage stage ("test");
    scene::Stage::Job j;
    j.theme = theme; j.kind = theme.artKind(); j.argb = true;
    j.in.silent = false; j.in.level = j.in.low = 0.5f; j.in.bands.fill (0.5f);
    j.card = std::make_shared<gpu::SceneRenderer>();
    auto sized = [&] (int w, int h) { j.width = w; j.height = h; j.area = { 0.0f, 0.0f, (float) w, (float) h }; };
    auto draw = [&] { j.in.seconds += 1.0 / 60.0; return stage.paintNow (j, nullptr); };
    const auto world = *scene::worldOf (j.kind);
    sized (620, 420);
    const auto until = juce::Time::getMillisecondCounterHiRes() + 60000.0;
    while (juce::Time::getMillisecondCounterHiRes() < until && j.card->status().state != gpu::SceneRenderer::Status::State::unavailable && j.card->latest (world).isNull()) { draw(); juce::Thread::sleep (20); }
    if (j.card->latest (world).isNull()) { std::printf ("instruments drawn once: NOT CHECKED (no picture from a card)\n"); return; }
    for (int i = 0; i < 40; ++i) { draw(); juce::Thread::sleep (30); }              // (past the fade from the processor's picture)
    juce::Thread::sleep (400);                                                       // the card is through with everything
    const auto was = draw().createCopy();
    int number = -1, after = -1;
    j.card->latest (world, &number);
    sized (900, 420);
    const auto next = draw();
    j.card->latest (world, &after);
    if (after != number) { std::printf ("instruments drawn once: NOT CHECKED (the next picture was there at once)\n"); return; }
    juce::Image expected (juce::Image::ARGB, 900, 420, true, juce::SoftwareImageType());
    { juce::Graphics g (expected); g.drawImage (was, expected.getBounds().toFloat()); }
    const juce::Image::BitmapData a (expected, juce::Image::BitmapData::readOnly), b (next, juce::Image::BitmapData::readOnly);
    int other = 0;
    for (int y = 0; y < 420; ++y)
        for (int x = 0; x < 900; ++x)
        {
            const auto p = a.getPixelColour (x, y), q = b.getPixelColour (x, y);
            if (std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue()) > 120) ++other;
        }
    std::printf ("another size before the next picture: %.2f %% of the points are other ones\n", other / 3780.0);
    check ("the instruments are never drawn twice", other < 1500 ? 1.0 : 0.0, 1.0, 0.0);
}

static void gpuWorlds()
{
    using namespace suite;
    using S = gpu::SceneRenderer::Status::State;
    std::printf ("\n--- the worlds by the graphics card ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    auto expect = [] (const char* what, bool ok) { std::printf ("%-52s %s\n", what, ok ? "ok" : "FAILED"); if (! ok) ++failures; };

    Theme theme = Theme::factoryPresets().front();
    for (auto& t : Theme::factoryPresets()) if (t.name == "Night Drive") theme = t;
    scene::Input in;
    in.silent = false; in.level = in.low = 0.6f; in.seconds = 50.0;
    in.bands.fill (0.5f);
    scene::State st;
    st.speed = 35.0f; st.travelled = 990.0f;
    scene::State::Car car;
    car.x = st.camX; car.z = 9.0f; car.seed = 3; car.brake = 1.0f;
    st.cars.push_back (car);

   #if ! JUCE_MAC                       // (Apple's stand-in takes minutes over so many)
    gpuGrowing();
    instrumentsOnce();
   #endif
    // the light worlds first: Apple's stand-in stays busy with the road for minutes, and looked at none of them
    lightGpuWorlds();

    // closed, or another card chosen, while the driver is still busy: the window never waits for it
    // (before the road is drawn: a driver is slow over a scene the first time only)
    gpu::SceneRenderer::allowSoftware = true;
    {
        double longest = 0.0;
       #if JUCE_MAC
        for (int after : { 300 })           // (Apple's stand-in stays busy for minutes: one is enough)
       #else
        for (int after : { 60, 300, 700, 1100 })
       #endif
        {
            auto road = std::make_unique<gpu::SceneRenderer>();
            road->submit (scene::worldFrame (scene::highway, { 0.0f, 0.0f, 400.0f, 260.0f }, theme, in, st, 400, 260));
            juce::Thread::sleep (after);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            road = nullptr;
            longest = juce::jmax (longest, juce::Time::getMillisecondCounterHiRes() - t0);
        }
        std::printf ("closing while the driver is busy: %.0f ms at most\n", longest);
        expect ("closing never waits for the driver", longest < 400.0);
    }
    // without a real card (a virtual machine) the program itself refuses; here the slow stand-in is welcome
    for (bool any : { false, true })
    {
        gpu::SceneRenderer::allowSoftware = any;
        gpu::SceneRenderer road;
        juce::Image last;
        bool sizes = true;
       #if JUCE_MAC
        constexpr int part = 2;             // (Apple's stand-in was still at its first picture after seven minutes)
        constexpr double patience = 60000.0;
       #else
        constexpr int part = 1;
        constexpr double patience = 90000.0;
       #endif
        for (auto size : { juce::Point<int> (400, 260) / part, juce::Point<int> (160, 400) / part, juce::Point<int> (900, 120) / part })
        {
            const auto give = juce::Time::getMillisecondCounterHiRes() + patience;
            road.submit (scene::worldFrame (scene::highway, { 0.0f, 0.0f, (float) size.x, (float) size.y }, theme, in, st, size.x, size.y));
            while (juce::Time::getMillisecondCounterHiRes() < give && road.status().state != S::unavailable
                    && (road.latest (gpu::World::road).getWidth() != size.x || road.latest (gpu::World::road).getHeight() != size.y)) juce::Thread::sleep (5);
            if (road.status().state != S::running) break;
            sizes = sizes && road.latest (gpu::World::road).getWidth() == size.x && road.latest (gpu::World::road).getHeight() == size.y;
            if (size.x == 400 / part) last = road.latest (gpu::World::road);
        }
        const auto s = road.status();
        std::printf ("%s: %s\n", any ? "any, a pretend one too" : "a real card only", gpu::SceneRenderer::report().toRawUTF8());
       #if JUCE_MAC
        // too slow is not broken: said out loud, so that nobody takes this for a picture that was looked at
        if (any && s.state == S::starting) { std::printf ("NOT CHECKED: this computer has no graphics card and its stand-in did not finish in time\n"); continue; }
       #endif
        expect ("it draws, or says why not", s.state == S::running || (s.state == S::unavailable && s.why.isNotEmpty() && road.latest (gpu::World::road).isNull()));
        if (s.state != S::running) continue;
        expect ("every size asked for", sizes);
        // a night picture the right way up: the sky dark, the brake lights of the car ahead red, below the horizon
        float sky = 0.0f; int redAbove = 0, redBelow = 0;
        bool opaque = true;
        for (int y = 0; y < last.getHeight(); ++y)
            for (int x = 0; x < last.getWidth(); ++x)
            {
                const auto c = last.getPixelAt (x, y);
                opaque = opaque && c.getAlpha() == 255;
                if (y < 40 / part) sky += c.getBrightness() / ((float) (40 / part) * (float) last.getWidth());
                if (c.getRed() > 170 && c.getGreen() < 110) ++(y < last.getHeight() / 3 ? redAbove : redBelow);
            }
        expect ("opaque", opaque);
        expect ("a dark sky", sky > 0.01f && sky < 0.45f);
        expect ("the brake lights where they belong", redBelow > 20 / (part * part) && redAbove < 5);
    }
    // a card that is no longer there (another computer, an external one unplugged): the first one is used instead
    // (on a Mac the system decides and the name is not looked at)
   #if ! JUCE_MAC
    {
        const auto cards = gpu::cards();
        std::printf ("cards to choose from: %s\n", cards.isEmpty() ? "the system decides" : cards.joinIntoString (", ").toRawUTF8());
        gpu::SceneRenderer road ("A card nobody has"), asked (cards.isEmpty() ? juce::String() : cards[cards.size() - 1]);
        const auto until = juce::Time::getMillisecondCounterHiRes() + 60000.0;
        for (auto* r : { &road, &asked })
        {
            r->submit (scene::worldFrame (scene::highway, { 0.0f, 0.0f, 200.0f, 120.0f }, theme, in, st, 200, 120));
            while (r->status().state == S::starting && juce::Time::getMillisecondCounterHiRes() < until) juce::Thread::sleep (5);
        }
        expect ("a missing card: another one, or says why not", road.status().state == S::running || road.status().why.isNotEmpty());
        expect ("the card asked for is the one used", cards.isEmpty() || asked.status().card == cards[cards.size() - 1] || asked.status().state == S::unavailable);
    }
   #endif
    gpu::SceneRenderer::allowSoftware = false;
    // opened and closed at once, again and again (a window that only flashes by)
    for (int i = 0; i < 6; ++i) { gpu::SceneRenderer r; juce::Thread::sleep (i * 7); }
    expect ("opened and closed in a hurry", true);
}

/** Units are written one way only, and a number never loses its place to its unit. */
static void figuresAndUnits()
{
    using suite::draw::capitals;
    std::printf ("\n--- figures and units ---\n");
    for (auto [text, wanted] : { std::pair<const char*, const char*> { "balance R 0.1 dB", "BALANCE R 0.1 dB" }, { "slope +4.5 dB/oct @ 1 kHz", "SLOPE +4.5 dB/oct @ 1 kHz" },
                                 { "ceiling -1.0 dBTP", "CEILING -1.0 dBTP" }, { "Short-term", "SHORT-TERM" }, { "8 s of sound", "8 s OF SOUND" }, { "", "" } })
    {
        const bool ok = capitals (text) == wanted;
        std::printf ("%s  \"%s\"\n", ok ? "ok  " : "FAIL", capitals (text).toRawUTF8());
        if (! ok) ++failures;
    }
    // drawn: at any width the number is whole inside its box, with or without its unit
    auto seven = juce::SharedResourcePointer<suite::ThemeManager>()->current(), plain = seven;
    seven.segment = true; plain.segment = false;
    for (const auto* t : { &plain, &seven })
        for (int w : { 200, 120, 90, 60, 44 })
        {
            juce::Image img (juce::Image::ARGB, 260, 40, true, juce::SoftwareImageType());
            {
                juce::Graphics g (img);
                suite::draw::figure (g, "-17.4", "LUFS", { 10.0f, 0.0f, (float) w, 40.0f }, 30.0f, juce::Colours::white, juce::Colours::white, *t);
            }
            int right = -1, ink = 0;
            for (int x = 0; x < 260; ++x)
                for (int y = 0; y < 40; ++y)
                    if (img.getPixelAt (x, y).getAlpha() > 60) { right = x; ++ink; }
            const bool ok = ink > 20 && right <= 10 + w + 1;
            std::printf ("%s  %s digits in %d px: ends at %d\n", ok ? "ok  " : "FAIL", t->segment ? "lit" : "printed", w, right - 10);
            if (! ok) ++failures;
        }
}

/** What the interface's thread asks of the graphics card stays small: things made of dots go over in one order per colour, and
    the animals that visit the other windows arrive as finished pictures.  (A thousand single dots in the stereometer, two
    thousand in the Dolphin's windows at rest: there the rate fell from 72 to 48 now and then.) */
static void fewOrders()
{
    using namespace suite;
    std::printf ("\n--- orders to the graphics card ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    auto preset = [] (const juce::String& name) { Theme theme; for (auto& t : Theme::factoryPresets()) if (t.name == name) theme = t; return theme; };
    const auto theme = preset ("Dolphin");
    juce::Image image (juce::Image::RGB, 200, 150, true, juce::SoftwareImageType());
    const auto area = image.getBounds().toFloat();
    auto orders = [&] (const std::function<void (juce::Graphics&)>& paint)
    {
        CountingContext::Orders n;
        scene::Canvas c (image);
        CountingContext counting (*c.context, n);
        juce::Graphics g (counting);
        paint (g);
        return n.all();
    };
    int most = 0;
    juce::AffineTransform pose;
    for (int i = 0; i < 60; ++i) most = juce::jmax (most, orders ([&] (juce::Graphics& g) { pose = draw::dolphin (g, area, 0.1 * i, theme[Role::beam], theme); }));
    std::printf ("the dolphin at rest: %d at most\n", most);
    expectThat ("the dolphin at rest: a handful of orders", most > 0 && most <= 12);
    std::vector<float> wave (256, 0.3f);
    most = 0;
    for (float k : { 0.1f, 0.4f, 0.75f, 0.95f }) most = juce::jmax (most, orders ([&] (juce::Graphics& g) { draw::dolphinDissolve (g, area, pose, k, wave.data(), (int) wave.size(), theme[Role::beam], theme); }));
    expectThat ("the dolphin's dots on their way into the wave", most > 0 && most <= 4);
    expectThat ("the oscilloscope's graticule", orders ([&] (juce::Graphics& g) { draw::graticule (g, area, preset ("Oscilloscope")); }) <= 4);

    // Boi Burro: the animals that are out, as pictures: what paint() draws in each window, no more and no less
    const juce::Rectangle<float> home (380, 120, 440, 150), left (200, 120, 180, 150), right (820, 120, 160, 150);
    std::vector<scene::Roam::Window> others { { left }, { right } };
    scene::Roam roam;
    int me = 0;
    roam.owner = &me;
    scene::State st;
    scene::Input in;
    in.silent = false; in.level = 0.6f; in.low = 0.9f; in.mid = 0.5f; in.high = 0.6f;
    int compared = 0, visits = 0; bool same = true, inside = true;
    for (int i = 0; i < 30 * 40; ++i)
    {
        in.seconds = 10.0 + i / 30.0;
        in.beat = (i % 15 == 0) ? 1.0f : in.beat * 0.8f;
        if (i % 3 == 0) { scene::Canvas c (image); scene::paint (c.g, home.withZeroOrigin(), preset ("Boi Burro"), in, st, scene::farm, false); }
        roam.update (home.reduced (8.0f), home, others, in, st);
        if (i % 20 != 0) continue;
        const auto guests = roam.guests (1.0f);
        visits += (int) guests.size();
        juce::Image direct (juce::Image::ARGB, 1100, 300, true, juce::SoftwareImageType()), pasted (juce::Image::ARGB, 1100, 300, true, juce::SoftwareImageType());
        { scene::Canvas c (direct); for (auto b : { home, left, right }) roam.paint (c.g, b); }
        { scene::Canvas c (pasted); for (auto& guest : guests) { c.g.drawImageAt (guest.picture, guest.area.getX(), guest.area.getY()); inside = inside && (home.contains (guest.area.toFloat()) || left.contains (guest.area.toFloat()) || right.contains (guest.area.toFloat())); } }
        const juce::Image::BitmapData a (direct, juce::Image::BitmapData::readOnly), b (pasted, juce::Image::BitmapData::readOnly);
        int off = 0;
        for (int y = 0; y < 300; ++y) for (int x = 0; x < 1100; ++x)
            if (std::abs (a.getPixelColour (x, y).getAlpha() - b.getPixelColour (x, y).getAlpha()) > 40) ++off;
        same = same && off < 12;
        ++compared;
    }
    std::printf ("%d moments, %d pictures of visitors\n", compared, visits);
    expectThat ("the animals that are out: as painted directly", same && visits > 20);
    expectThat ("each picture inside its own window", inside);
    int another = 0;
    roam.show (&another, roam.guests (1.0f));
    expectThat ("a monitor that is not home any more shows nothing", roam.shown().empty());
}

/** Faults that were seen in the scenes, each as it was provoked. */
static void sceneFaults()
{
    using namespace suite;
    std::printf ("\n--- the scenes: faults that must not come back ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    auto preset = [] (const juce::String& name) { Theme theme; for (auto& t : Theme::factoryPresets()) if (t.name == name) theme = t.legible(); return theme; };
    // music at 120 a minute: every band moves
    auto music = [] (scene::Input& in, double seconds)
    {
        const float s = (float) seconds, loud = 0.8f;
        in.seconds = seconds; in.silent = false;
        in.beat = std::fmod (s, 0.5f) < 1.0f / 30.0f ? 1.0f : in.beat * std::exp (-1.0f / 30.0f / 0.18f);          // (as hard as a kick drum: the scenes answer to that)
        in.level = loud * (0.8f + 0.2f * in.beat); in.low = loud * (0.6f + 0.4f * in.beat); in.mid = in.high = loud * 0.7f;
        for (size_t b = 0; b < in.bands.size(); ++b) in.bands[b] = juce::jlimit (0.0f, 1.0f, loud * (1.1f - 0.03f * (float) b) * (0.75f + 0.25f * std::sin (s * 3.0f + (float) b)));
        for (size_t k = 0; k < in.wave.size(); ++k) in.wave[k] = loud * std::sin ((float) k * 0.4f + s * 9.0f);
        for (size_t k = 0; k < in.left.size(); ++k) { in.left[k] = loud * std::sin ((float) k * 0.15f + s * 5.0f); in.right[k] = loud * std::sin ((float) k * 0.1f + s * 5.0f + 0.6f); }
        in.vuL = -6.0f; in.vuR = -7.0f;
    };
    auto grey = [] (const juce::Image& img, juce::Rectangle<int> part)
    {
        std::vector<float> v;
        part = part.getIntersection (img.getBounds());
        const juce::Image::BitmapData px (img, juce::Image::BitmapData::readOnly);
        for (int y = part.getY(); y < part.getBottom(); y += 2) for (int x = part.getX(); x < part.getRight(); x += 2) v.push_back (px.getPixelColour (x, y).getBrightness());
        return v;
    };

    // the instruments of the jet stand still, whatever the radar shows: over the card's picture and the processor's
    {
        const auto theme = preset ("Fighter Jet");
        double most = 0.0;
        for (auto size : { juce::Point<int> (420, 420), { 620, 420 }, { 230, 120 }, { 300, 300 }, { 400, 400 } })
            for (const bool byCard : { true, false })
            {
                juce::Image img (juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType());
                scene::State st; scene::Input in;
                if (byCard) { st.world = juce::Image (juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType()); st.world.clear (img.getBounds(), juce::Colour (0xff204020)); }
                const auto panel = scene::fighterInstruments (img.getBounds().toFloat()).toNearestInt();
                std::vector<float> before;
                double worst = 0.0;
                for (int i = 0; i < 90; ++i)
                {
                    music (in, 10.0 + i / 30.0);
                    { scene::Canvas c (img); scene::paint (c.g, img.getBounds().toFloat(), theme, in, st, scene::fighter, false); }
                    const auto now = grey (img, panel);
                    if (i > 10) { int moved = 0; for (size_t k = 0; k < now.size(); ++k) moved += std::abs (now[k] - before[k]) > 0.07f ? 1 : 0; worst = juce::jmax (worst, moved / (double) juce::jmax (1, (int) now.size())); }
                    before = now;
                }
                most = juce::jmax (most, worst);
            }
        std::printf ("of the jet's panel, at most %.1f %% changes from one picture to the next\n", most * 100.0);
        expectThat ("the jet's panel stands still", most > 0.0 && most < 0.20);

        // its BASS and HIGH lamps go by the bands, not by the filters that let half of the neighbours through
        juce::Image two[2];
        for (int k = 0; k < 2; ++k)
        {
            two[k] = juce::Image (juce::Image::RGB, 620, 420, true, juce::SoftwareImageType());
            scene::State st; scene::Input in;
            for (int i = 0; i < 30; ++i)
            {
                music (in, 10.0 + i / 30.0);
                in.bands.fill (0.0f); in.bands[4] = 0.9f; in.beat = 0.0f; in.low = 0.5f; in.high = k == 0 ? 0.0f : 0.9f;       // (an 80 Hz tone, as the filters gave it)
                scene::Canvas c (two[k]); scene::paint (c.g, two[k].getBounds().toFloat(), theme, in, st, scene::fighter, false);
            }
        }
        const auto panel = scene::fighterInstruments (two[0].getBounds().toFloat()).toNearestInt();
        const auto a = grey (two[0], panel), b = grey (two[1], panel);
        int lit = 0;
        for (size_t k = 0; k < a.size(); ++k) lit += std::abs (a[k] - b[k]) > 0.2f ? 1 : 0;
        std::printf ("points of the panel that a leaking filter lights: %d\n", lit);
        expectThat ("a bass tone does not light HIGH", lit == 0);
    }

    {
        // a tone between two bands: both know its frequency, not that of the border between them
        std::vector<float> spectrum (200, -100.0f);
        for (int k = 0; k < 200; ++k) { const float off = (float) k - 18.77f; spectrum[(size_t) k] = juce::jmax (-100.0f, -10.0f - 6.0f * off * off); }
        const float below = scene::Loudest::toneIn (spectrum.data(), 200, 15, 18), above = scene::Loudest::toneIn (spectrum.data(), 200, 19, 23), inside = scene::Loudest::toneIn (spectrum.data(), 200, 15, 23);
        std::printf ("a tone at line 18.77: %.2f from the band below, %.2f from the one above, %.2f from one that has it\n", below, above, inside);
        expectThat ("a tone at the border of two bands has one frequency", std::abs (below - 18.77f) < 0.02f && std::abs (above - 18.77f) < 0.02f && std::abs (inside - 18.77f) < 0.02f);
    }
    // Rust: the giants' skulls are as high as their bands are loud, the helicopter is over the loudest, and the clock is right
    {
        const auto rust = preset ("Rust");
        const int W = 960, H = 600;
        auto shown = [&] (const std::array<float, 24>& bands, scene::State& st)
        {
            juce::Image img (juce::Image::RGB, W, H, true, juce::SoftwareImageType());
            scene::Input in;
            in.silent = false; in.level = 0.5f; in.bands = bands;
            for (int i = 0; i < 150; ++i) { in.seconds = 10.0 + i / 30.0; scene::Canvas c (img); scene::paint (c.g, { (float) W, (float) H }, rust, in, st, scene::rover, false); }
            return img;
        };
        std::array<float, 24> none {}, some {};
        none[2] = some[2] = 0.95f;
        for (size_t b = 7; b < 24; ++b) some[b] = 0.20f + 0.60f * (float) ((b * 7) % 11) / 10.0f;
        scene::State a, b;
        const auto before = shown (none, a), after = shown (some, b);
        const float horizon = std::round ((float) H * 0.55f), rise = (float) H * 0.39f, step = (float) W * 0.95f / 24.0f, left = (float) W * 0.025f;
        float worst = 0.0f;
        for (size_t k = 7; k < 24; ++k)
        {
            // the top of its skull: the first row where most of its middle is something else than sky (an aerial is thinner)
            const int x = (int) (left + step * ((float) k + 0.5f));
            int top = 0;
            auto other = [&] (int y)
            {
                int n = 0;
                for (int i = -3; i <= 3; ++i) { const auto p = before.getPixelAt (x + i, y), q = after.getPixelAt (x + i, y); if (std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue()) > 22) ++n; }
                return n >= 5;
            };
            while (top < (int) horizon && ! (other (top) && other (top + 1) && other (top + 2))) ++top;
            worst = juce::jmax (worst, std::abs ((horizon - (float) top) / rise - some[k]));
        }
        check ("Rust: a giant's height against its band (of full height)", worst, 0.0, 0.025);
        expectThat ("...the helicopter is over the loudest band", b.mars.loudest.band == 2 && std::abs (b.mars.drone.x - (left + step * 2.5f)) < step * 0.5f);
        // ...and they look to where it is loudest: those to its right look to the left
        {
            int wrong = 0;
            for (size_t k = 7; k < 24; ++k) if (b.mars.shown[k] % mars::looks >= mars::looks / 2) ++wrong;
            expectThat ("...the giants look at the loudest one, and it at us", wrong == 0 && b.mars.shown[2] % mars::looks == mars::looks / 2);
        }
        // the rover's legs: whatever the ground and the music do, none changes its length, and every wheel stands on its stone
        {
            scene::State s;
            scene::Input in;
            in.silent = false; in.bands.fill (0.5f); in.mid = 0.8f;
            juce::Image img (juce::Image::RGB, 320, 210, true, juce::SoftwareImageType());
            float stretched = 0.0f, high = 0.0f, low = 1.0f, out = -1.0f, least = 1.0f, most = 0.0f, off = 0.0f;
            for (int i = 0; i < 60 * 25; ++i)
            {
                in.seconds = 5.0 + i / 60.0;
                in.beat = juce::jmin (1.0f, std::exp (-std::fmod ((float) i / 60.0f, 0.5f) * 7.0f)); in.level = 0.7f; in.low = 0.5f + 0.5f * in.beat;
                { scene::Canvas c (img); scene::paint (c.g, { 320.0f, 210.0f }, rust, in, s, scene::rover, false); }
                const auto& m = s.mars;
                low = juce::jmin (low, m.lift); out = juce::jmax (out, m.lift);
                for (int side = 0; side < 2; ++side)
                {
                    const auto l = mars::legs (m.feet[(size_t) side], m.lift, m.nose, m.lean, side == 0 ? -1.0f : 1.0f);
                    stretched = juce::jmax (stretched, std::abs (l.pivot.getDistanceFrom (l.knee) - mars::thigh), std::abs (l.knee.getDistanceFrom (l.front) - mars::shin), std::abs (l.pivot.getDistanceFrom (l.joint) - mars::rearBeam));
                    stretched = juce::jmax (stretched, std::abs (l.middle.getDistanceFrom (l.back) - mars::axles));
                    for (size_t k = 0; k < 2; ++k) { const float d = l.springTop[k].getDistanceFrom (l.springFoot[k]); least = juce::jmin (least, d); most = juce::jmax (most, d); }
                    for (size_t k = 0; k < 3; ++k) high = juce::jmax (high, m.feet[(size_t) side][k]);
                    // (the ground under each hub: nothing but the unevenness, 1.5 cm, may lie between it and the stone's own height)
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const float x = (float) m.way + (k == 0 ? 0.80f : (k == 1 ? -0.10f : -0.80f));
                        float up = 0.0f;
                        for (int j = (int) (x / mars::stretch) - 1; j <= (int) (x / mars::stretch) + 1; ++j) { const auto stone = mars::bump (side, j); up = juce::jmax (up, mars::climbed (x - (float) j * mars::stretch - stone.at, stone.high)); }
                        off = juce::jmax (off, std::abs (m.feet[(size_t) side][k] - up));
                    }
                }
            }
            std::printf ("the rover: legs change by %.5f m, wheels climb up to %.3f m, the body rides from %.3f to %.3f m, its springs are %.2f to %.2f m long\n", stretched, high, low, out, least, most);
            expectThat ("...the rover's legs keep their length", stretched < 0.0005f);
            expectThat ("...its wheels climb over the stones in their way", high > 0.06f && off < 0.016f);
            expectThat ("...and its springs give way to the music", low < -0.05f && out > 0.02f && most - least > 0.08f && least > 0.12f && most < 0.42f);
            float gap = 0.0f;
            for (const auto size : { juce::Point<int> (620, 420), { 960, 600 }, { 1900, 1000 }, { 300, 900 }, { 300, 560 }, { 972, 120 } }) gap = juce::jmax (gap, scene::roverGap ({ (float) size.x, (float) size.y }));
            check ("...no wheel hangs over the stone it climbs (points)", gap, 0.0, 0.5);
            // ...and in the picture: right under the near front wheel, when it stands highest, is the stone, in the light, not its shadow
            {
                scene::State w;
                juce::Image whole (juce::Image::RGB, W, H, true, juce::SoftwareImageType());
                float top_ = 0.0f, lit = 0.0f, beside_ = 1.0f;
                for (int i = 0; i < 60 * 14; ++i)
                {
                    in.seconds = 5.0 + i / 60.0; in.beat = 0.0f; in.level = 0.5f; in.low = 0.4f; in.mid = 0.5f;
                    { scene::Canvas c (whole); w.target = &whole; w.targetXf = {}; w.softwareImages = true; scene::paint (c.g, { (float) W, (float) H }, rust, in, w, scene::rover, false); w.target = nullptr; }
                    const float up = w.mars.feet[0][0];
                    if (i < 120 || up <= top_) continue;
                    top_ = up;
                    const float metre = (float) H * 0.166f;                                    // (as the scene lays it out at this size)
                    const auto rim = mars::seen (0.80f, up, -0.68f);
                    const int x = (int) ((float) W * 0.56f + rim.x * metre), y = (int) ((float) H * 0.93f - rim.y * metre);
                    auto bright = [&] (int x0) { float sum = 0.0f; for (int j = 4; j < 9; ++j) for (int k = -3; k <= 3; ++k) sum += whole.getPixelAt (x0 + k, y + j).getPerceivedBrightness(); return sum / 35.0f; };
                    lit = bright (x); beside_ = bright (x + 26);
                }
                std::printf ("under the wheel on its stone (%.3f m): brightness %.2f, in the shadow beside it %.2f\n", top_, lit, beside_);
                expectThat ("...the stone is seen under the wheel", top_ > 0.08f && lit > beside_ * 1.3f);
            }
        }
        // two bands nearly as loud: it goes to the louder one after a moment, but not for a flicker
        {
            scene::Loudest l;
            scene::Input in;
            in.silent = false; in.bands[10] = 0.60f; in.peakHz[10] = 800.0f;
            auto pass = [&] (float s) { for (float q = 0.0f; q < s; q += 0.02f) l.follow (in, 0.02f); };
            pass (2.0f);
            const bool first = l.band == 10 && std::abs (l.hz - 800.0f) < 1.0f;
            in.bands[14] = 0.63f; pass (0.5f);  in.bands[14] = 0.0f; pass (0.3f);
            const bool calm = l.band == 10;
            in.bands[14] = 0.63f; pass (4.0f);
            expectThat ("...which is really the louder of two that are nearly alike", first && calm && l.band == 14);
        }
        // the portal of the 3D version: the shape of the X-Y figure, the size of the sound, shut when there is none
        {
            // (mid and side as they are heard; the shape is read after two seconds)
            auto listen = [&] (scene::State& s, float mid, float side, float level, float seconds, float vuL = -10.0f, float vuR = -10.0f)
            {
                juce::Image img (juce::Image::RGB, 320, 210, true, juce::SoftwareImageType());
                s.byCard = true;
                scene::Input in;
                in.silent = level <= 0.0f; in.level = level; in.vuL = vuL; in.vuR = vuR; in.width = in.silent ? -1.0f : 0.5f;
                const double from = juce::jmax (100.0, s.lastSeconds) + 1.0 / 60.0;
                for (int i = 0; i < (int) (seconds * 60.0f); ++i)
                {
                    in.seconds = from + i / 60.0;
                    for (size_t j = 0; j < 128; ++j)
                    {
                        const float m = mid * std::sin ((float) j * 0.21f + (float) i * 0.7f), d = side * std::sin ((float) j * 0.37f + (float) i * 0.3f);
                        in.left[j] = in.silent ? 0.0f : m - d; in.right[j] = in.silent ? 0.0f : m + d;
                    }
                    scene::Canvas c (img); scene::paint (c.g, { 320.0f, 210.0f }, rust, in, s, scene::rover, false);
                }
                return s.mars.gate;
            };
            scene::State mono_, wide_, against_, one_, quiet_;
            const auto mono = listen (mono_, 0.8f, 0.0f, 0.7f, 2.0f), wide = listen (wide_, 0.42f, 0.42f, 0.7f, 2.0f), against = listen (against_, 0.0f, 0.8f, 0.7f, 2.0f);
            auto broad = [] (const auto& q) { return q.figure[3] / juce::jmax (0.001f, q.figure[2]); };
            std::printf ("the portal, half its width against half its length: mono %.2f, wide %.2f, channels against each other %.2f\n", broad (mono), broad (wide), broad (against));
            expectThat ("Rust: the portal is an upright slit for mono", broad (mono) < 0.08f && std::abs (mono.figure[1]) > 0.999f);
            expectThat ("...round for a wide mix", broad (wide) > 0.80f);
            expectThat ("...and lies down when the channels work against each other", broad (against) < 0.08f && std::abs (against.figure[0]) > 0.999f);
            // one channel alone leans to its own side, as on the X-Y monitor
            for (int side = 0; side < 2; ++side)
            {
                scene::State s;
                s.byCard = true;
                juce::Image img (juce::Image::RGB, 320, 210, true, juce::SoftwareImageType());
                scene::Input in;
                in.silent = false; in.level = 0.7f;
                for (int i = 0; i < 180; ++i)
                {
                    in.seconds = 200.0 + i / 60.0;
                    for (size_t j = 0; j < 128; ++j) { const float v = 0.8f * std::sin ((float) j * 0.21f + (float) i * 0.7f); in.left[j] = side == 0 ? v : 0.0f; in.right[j] = side == 1 ? v : 0.0f; }
                    scene::Canvas c (img); scene::paint (c.g, { 320.0f, 210.0f }, rust, in, s, scene::rover, false);
                }
                const auto& f = s.mars.gate.figure;
                const float across = f[1] >= 0.0f ? f[0] : -f[0];
                expectThat (side == 0 ? "...leans to the left for the left channel alone" : "...and to the right for the right one", std::abs (across - (side == 0 ? -0.7071f : 0.7071f)) < 0.02f);
            }
            // wider mix, wider portal; louder, larger
            float last = -1.0f; bool rises = true;
            for (const float side : { 0.0f, 0.02f, 0.05f, 0.10f, 0.20f, 0.35f }) { scene::State s; const float b = broad (listen (s, 0.5f, side, 0.7f, 2.0f)); rises = rises && b > last; last = b; }
            expectThat ("...each wider mix opens it wider", rises);
            last = 0.0f; rises = true;
            for (const float level : { 0.05f, 0.25f, 0.50f, 0.75f, 1.0f }) { scene::State s; const float a = listen (s, 0.42f, 0.42f, level, 2.0f).figure[2]; std::printf ("  level %.2f: reaches %.2f\n", level, a); rises = rises && a > last + 0.04f; last = a; }
            expectThat ("...and the louder it is, the larger", rises);
            // silence: it shuts, wholly, and stays shut
            const auto shut = listen (wide_, 0.0f, 0.0f, 0.0f, 3.0f);
            expectThat ("...in silence it shuts altogether", shut.open == 0.0f && shut.figure[2] == 0.0f && shut.light == 0.0f && shut.lamps[0] == 0 && shut.lamps[1] == 0);
            const auto never = listen (quiet_, 0.0f, 0.0f, 0.0f, 0.5f);
            expectThat ("...and does not open when nothing was ever heard", never.open == 0.0f && never.figure[2] == 0.0f);
            // the lamps on the keepers' chests: -18 to 0 VU in steps of three
            int wrong = 0;
            for (const auto& v : { std::pair<float, int> { -18.1f, 0 }, { -17.9f, 1 }, { -15.1f, 1 }, { -14.9f, 2 }, { -9.0f, 4 }, { -0.1f, 6 }, { 0.1f, 7 }, { 3.0f, 7 } })
            {
                scene::State s;
                const auto q = listen (s, 0.4f, 0.1f, 0.7f, 0.05f, v.first, -40.0f);
                if (q.lamps[0] != v.second || q.lamps[1] != 0) ++wrong;
            }
            expectThat ("...the lamps on each keeper's chest are its channel's VU", wrong == 0);
        }
        // the helicopter over the portal, and what there is to read, in windows of every shape
        {
            struct Window { int w, h; };
            int cut = 0, dark = 0, looked = 0, covered = 0, clash = 0, outside = 0, unread = 0, moves = 0;
            float leap = 0.0f, shortest = 1.0e9f;
            for (const auto size : { Window { 972, 120 }, { 700, 110 }, { 620, 420 }, { 960, 650 }, { 300, 560 }, { 300, 900 }, { 1900, 1000 }, { 200, 400 }, { 400, 500 }, { 180, 120 }, { 240, 160 }, { 260, 260 } })
                for (const auto& sound : { std::array<float, 3> { 0.70f, 0.02f, 0.62f }, { 0.42f, 0.16f, 0.50f }, { 0.40f, 0.42f, 0.80f }, { 0.02f, 0.70f, 0.62f }, { 0.60f, 0.10f, 1.00f }, { 0.60f, 0.10f, 0.25f } })
                {
                    const juce::Rectangle<float> area (0.0f, 0.0f, (float) size.w, (float) size.h);
                    juce::Image img (juce::Image::RGB, size.w, size.h, true, juce::SoftwareImageType()), world (juce::Image::ARGB, size.w, size.h, true, juce::SoftwareImageType());
                    scene::State s;
                    s.byCard = true;
                    scene::Input in;
                    juce::Random rng (5);
                    in.silent = false; in.level = sound[2]; in.vuL = in.vuR = -6.0f;
                    in.width = sound[1] / (sound[0] + sound[1]);
                    const auto place = scene::gatePlace (area);
                    const float U = place.reach / 0.55f;
                    juce::Point<float> aim, side;
                    for (int i = 0; i < 300; ++i)
                    {
                        in.seconds = 50.0 + i / 60.0;
                        in.beat = std::exp (-std::fmod ((float) i / 60.0f, 0.5f) * 7.0f);
                        // (something like music: two moving tones and a hiss in each of middle and side)
                        for (size_t j = 0; j < 128; ++j)
                        {
                            const float m = sound[0] * (0.8f * std::sin ((float) j * 0.21f + (float) i * 0.7f) + 0.2f * (rng.nextFloat() * 2.0f - 1.0f)), d = sound[1] * (0.8f * std::sin ((float) j * 0.37f + (float) i * 0.3f) + 0.2f * (rng.nextFloat() * 2.0f - 1.0f));
                            in.left[j] = m - d; in.right[j] = m + d;
                        }
                        s.world = world;
                        { scene::Canvas c (img); scene::paint (c.g, area, rust, in, s, scene::rover, false); }
                        s.world = {};
                        if (i < 150) { aim = s.mars.aim; side = s.mars.read.found.getCentre() - s.mars.drone; continue; }
                        ++looked;
                        const auto& read = s.mars.read;
                        leap = juce::jmax (leap, s.mars.aim.getDistanceFrom (aim) / place.reach); aim = s.mars.aim;
                        shortest = juce::jmin (shortest, read.beam / (float) size.h);
                        if (read.beam < juce::jmax (juce::jmin (8.0f, 0.20f * U), 0.10f * U)) ++dark;
                        // every lamp of both is inside the window
                        namespace K = mars::keeper;
                        std::array<juce::Rectangle<float>, 2> plates_;
                        for (int who = 0; who < 2; ++who)
                            for (int k = 0; k < 7; ++k)
                            {
                                const float back = s.mars.gate.lean[(size_t) who], x = -K::shoulderX + K::lampAt (k).x, y = K::shoulderY + K::lampAt (k).y - K::hip;
                                const juce::Point<float> at (place.middle.x + (who == 0 ? -1.0f : 1.0f) * (K::aside - (std::cos (back) * x - std::sin (back) * y)) * U, place.middle.y + 0.60f * U - (K::hip + std::sin (back) * x + std::cos (back) * y) * U);
                                const auto lamp = juce::Rectangle<float> (0.046f * U, 0.046f * U).withCentre (at);
                                if (! area.contains (lamp)) ++cut;
                                plates_[(size_t) who] = k == 0 ? lamp : plates_[(size_t) who].getUnion (lamp);
                            }
                        if (read.found.isEmpty()) { if (size.w >= 300) ++unread; continue; }           // (in a tiny window there may be no room for it)
                        if (read.found.intersects (plates_[0]) || read.found.intersects (plates_[1])) ++covered;
                        if (const auto now = read.found.getCentre() - s.mars.drone; now.getDistanceFrom (side) > 0.5f * U) ++moves; 
                        side = read.found.getCentre() - s.mars.drone;
                        if (! area.contains (read.found)) ++outside;
                        if (read.found.intersects (read.clock)) ++clash;
                        // the faces of the two who hold it: from the chin to the top of the skull, 0.80 of their units from its middle
                        for (const float who : { -1.0f, 1.0f })
                        {
                            const auto middle = juce::Point<float> (place.middle.x + who * 0.78f * U, place.middle.y + 0.60f * U - 1.02f * U);
                            if (read.found.intersects (juce::Rectangle<float> (0.30f * U, 0.28f * U).withCentre (middle))) { ++covered; break; }
                        }
                    }
                }
            std::printf ("%d pictures of the portal: %d lamps cut off, %d without a beam (the shortest %.3f of the height), %d with the width over a face, %d over the clock, %d outside, %d without it; it changed its place %d times, the lamp's aim leapt by %.3f of the portal's reach\n",
                         looked, cut, dark, shortest, covered, clash, outside, unread, moves, leap);
            expectThat ("Rust in 3D: the helicopter's lamp always reaches the portal", dark == 0);
            expectThat ("...the lamp moves smoothly, whatever the shape", leap < 0.06f);
            expectThat ("...every lamp of the two is inside the window", cut == 0);
            expectThat ("...the width is there to read, and hides no face", covered == 0 && unread == 0);
            expectThat ("...nor the clock, whole inside the window, and does not jump about", clash == 0 && outside == 0 && moves < 40);
        }
        // the frequencies under the giants and the clock in the corner
        {
            int clash = 0, figures = 0;
            for (const auto size : { juce::Point<int> (972, 120), { 700, 110 }, { 1300, 160 }, { 1900, 140 }, { 620, 420 }, { 960, 650 }, { 300, 560 } })
            {
                juce::Image img (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
                scene::State s;
                scene::Input in;
                in.silent = false; in.level = 0.6f; in.bands.fill (0.5f);
                for (int i = 0; i < 3; ++i) { in.seconds = 5.0 + i / 60.0; scene::Canvas c (img); scene::paint (c.g, { (float) size.x, (float) size.y }, rust, in, s, scene::rover, false); }
                for (const auto& f : s.mars.read.figures) { ++figures; if (f.expanded (0.5f).intersects (s.mars.read.clock)) ++clash; }
            }
            expectThat ("Rust: the frequencies and the clock do not touch, in windows of every shape", clash == 0 && figures > 15);
        }
        // clipping without a pause: the storm stays (it once began again with every clip, and was never seen)
        {
            scene::State s;
            scene::Input in;
            in.silent = false; in.clip = true; in.level = 0.9f; in.bands.fill (0.7f);
            juce::Image img (juce::Image::RGB, 300, 200, true, juce::SoftwareImageType());
            float least = 1.0f;
            for (int i = 0; i < 150; ++i) { in.seconds = 5.0 + i / 30.0; scene::Canvas c (img); scene::paint (c.g, { 300.0f, 200.0f }, rust, in, s, scene::rover, false); if (i > 45) least = juce::jmin (least, s.mars.storm); }
            expectThat ("...clipping that goes on is a storm that goes on", least > 0.9f);
        }
        expectThat ("...and the time on Mars is the published one (6 January 2000: 23:59; 26 December 2026, 3:00 here: 13:13)", scene::marsClock (947116800000LL) == "23:59" && scene::marsClock (1798254000000LL) == "13:13");
    }

    // the graphics card's picture is what one sees: a window draws its instruments straight upon it, and nothing else first
    {
        juce::StringArray covered;
        for (auto& t : Theme::factoryPresets())
            if (scene::worldOf (t.artKind()))
                for (const auto size : { juce::Point<int> (620, 420), { 972, 120 }, { 240, 560 } })
                {
                    juce::Image card (juce::Image::ARGB, size.x, size.y, true, juce::SoftwareImageType());
                    auto sent = [] (int x, int y) { return juce::Colour ((uint8_t) (90 + (x * 7 + y * 3) % 140), (uint8_t) (90 + (x * 5 + y * 11) % 140), (uint8_t) (90 + (x + y * 13) % 140)); };
                    for (int y = 0; y < size.y; ++y) for (int x = 0; x < size.x; ++x) card.setPixelAt (x, y, sent (x, y));
                    scene::State st;
                    scene::Input in;
                    in.silent = false; in.level = 0.3f; in.bands.fill (0.4f); in.seconds = 4.0;
                    st.world = card; st.target = &card; st.softwareImages = true;
                    { scene::Canvas c (card); scene::paint (c.g, { (float) size.x, (float) size.y }, t, in, st, t.artKind(), false); }
                    int kept = 0;
                    for (int y = 0; y < size.y; ++y) for (int x = 0; x < size.x; ++x) if (card.getPixelAt (x, y) == sent (x, y)) ++kept;
                    if (kept * 100 < size.x * size.y * 40) covered.add (t.name + " " + juce::String (size.x) + "x" + juce::String (size.y) + ": " + juce::String (kept * 100 / (size.x * size.y)) + " % left");
                }
        if (! covered.isEmpty()) std::printf ("  %s\n", covered.joinIntoString (", ").toRawUTF8());
        expectThat ("no 3D Art hides the graphics card's picture", covered.isEmpty());
    }

    // a page squeezed to nothing: no scene closes the program over it, or never comes to an end
    {
        juce::StringArray still;
        for (auto& t : Theme::factoryPresets())
            for (const bool behind : { true, false })
                for (auto size : { juce::Point<float> (900.0f, 0.0f), { 900.0f, 0.4f }, { 0.0f, 300.0f }, { 3.0f, 700.0f }, { 1200.0f, 5.0f }, { 5.0f, 5.0f } })
                {
                    juce::Image img (juce::Image::RGB, juce::jmax (1, (int) size.x), juce::jmax (1, (int) size.y), true, juce::SoftwareImageType());
                    scene::State st; scene::Input in;
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 4; ++i) { music (in, 10.0 + i / 30.0); scene::Canvas c (img); scene::paint (c.g, { size.x, size.y }, t, in, st, behind ? t.scene : t.artKind(), behind); }
                    if (juce::Time::getMillisecondCounterHiRes() - t0 > 1500.0) still.addIfNotAlreadyThere (t.name);
                }
        expectThat ("a page of no size: every scene lets it be", still.isEmpty());
    }

    // every scene gets its spectrum, also when no other monitor asks for it
    {
        juce::StringArray without;
        for (int kind = 1; kind < scene::numKinds; ++kind) if (! scene::needsSpectrum (kind)) without.add (scene::names()[kind]);
        expectThat ("every scene asks for the spectrum", without.isEmpty());
    }

    // Signal: no strobe light, however often it clips; and one work turns into the next without a jump
    {
        const auto theme = preset ("Signal");
        juce::Image img (juce::Image::RGB, 420, 240, true, juce::SoftwareImageType());
        auto flips = [&] (bool clipping, double seconds, double& step, int& works)
        {
            scene::State st; scene::Input in;
            std::vector<float> before;
            int turned = 0; works = 0; step = 0.0;
            bool wasChanging = false;
            for (int i = 0; i < (int) (seconds * 30.0); ++i)
            {
                music (in, 10.0 + i / 30.0);
                in.clip = clipping && i % 7 < 2;                    // (some four hits a second)
                { scene::Canvas c (img); scene::paint (c.g, img.getBounds().toFloat(), theme, in, st, scene::opart, false); }
                const auto now = grey (img, img.getBounds());
                double apart = 0.0;
                if (! before.empty()) for (size_t k = 0; k < now.size(); ++k) apart += std::abs (now[k] - before[k]) / (double) now.size();
                if (apart > 0.55) ++turned; else if (st.opNext >= 0) step = juce::jmax (step, apart);
                if (st.opNext >= 0 && ! wasChanging) ++works;
                wasChanging = st.opNext >= 0;
                before = now;
            }
            return turned;
        };
        double step = 0.0; int works = 0;
        const int strobe = flips (true, 20.0, step, works);
        std::printf ("clipping for 20 s: black and white changed places %d times\n", strobe);
        expectThat ("Signal: under a hard limiter it does not strobe", strobe >= 4 && strobe <= 18);         // (there and back, every 2.5 s at most)
        const int calm = flips (false, 60.0, step, works);
        std::printf ("%d changes of work in 60 s; of the picture, at most %.0f %% changes at once\n", works, step * 100.0);
        expectThat ("Signal: one work melts into the next", works >= 2 && calm == 0 && step < 0.30);

        // where a change begins it is still the old work, and where it ends already the new one: in every corner of the picture
        // (the horizon of the floor turned grey at once, and black again at the end)
        auto still = [&] (int act, int next, float wipe)
        {
            juce::Image shot (juce::Image::RGB, 420, 240, true, juce::SoftwareImageType());
            scene::State st; scene::Input in;
            for (int i = 0; i < 40; ++i)
            {
                music (in, 10.0 + i / 30.0);
                st.opAct = act; st.opNext = i == 39 ? next : -1; st.opSince = in.seconds; st.opWipe = wipe;
                scene::Canvas c (shot); scene::paint (c.g, shot.getBounds().toFloat(), theme, in, st, scene::opart, false);
            }
            return grey (shot, shot.getBounds());
        };
        auto corner = [] (const std::vector<float>& a, const std::vector<float>& b)       // the block of 15 x 15 points that differs most
        {
            float worst = 0.0f;
            for (int y = 0; y + 15 <= 120; y += 15) for (int x = 0; x + 15 <= 210; x += 15)
            {
                float sum = 0.0f;
                for (int j = 0; j < 15; ++j) for (int i = 0; i < 15; ++i) sum += std::abs (a[(size_t) ((y + j) * 210 + x + i)] - b[(size_t) ((y + j) * 210 + x + i)]);
                worst = juce::jmax (worst, sum / 225.0f);
            }
            return worst;
        };
        float begins = 0.0f, ends = 0.0f;
        for (int act = 0; act < 5; ++act)
            for (int next = 0; next < 5; ++next)
                if (act != next)
                {
                    begins = juce::jmax (begins, corner (still (act, -1, 0.0f), still (act, next, 0.0f)));
                    ends = juce::jmax (ends, corner (still (act, next, 0.975f), still (next, -1, 0.0f)));
                }
        std::printf ("a change begins with %.2f and ends with %.2f of a corner changed at once\n", begins, ends);
        expectThat ("Signal: a change begins and ends without a jump", begins < 0.08f && ends < 0.08f);
    }

    // Grime: the close-up shows something, not a square of one grey
    {
        const auto theme = preset ("Grime");
        for (auto size : { juce::Point<int> (620, 420), { 940, 146 } })
        {
            juce::Image img (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
            scene::State st; scene::Input in;
            int looks = 0, blank = 0, named = 0, readable = 0;
            float blink = 0.0f;
            auto names = st.carNames;
            for (int i = 0; i < 30 * 30; ++i)
            {
                music (in, 10.0 + i / 30.0);
                { scene::Canvas c (img); scene::paint (c.g, img.getBounds().toFloat(), theme, in, st, scene::thermal, false); }
                for (size_t k = 0; k < names.size(); ++k)
                {
                    if (st.carNames[k].first < 0 || st.carNames[k].first != names[k].first || i < 60) continue;
                    ++named; readable += st.carNames[k].second > 0.5f ? 1 : 0;
                    blink = juce::jmax (blink, std::abs (st.carNames[k].second - names[k].second));
                }
                names = st.carNames;
                if (i < 60 || i % 5 != 0 || ! st.noise.isValid()) continue;
                const auto v = grey (st.noise, st.noise.getBounds());
                double mean = 0.0, away = 0.0;
                for (float x : v) mean += x / (double) v.size();
                for (float x : v) away += std::abs (x - mean) / (double) v.size();
                ++looks; if (away < 0.06) ++blank;
            }
            std::printf ("%d x %d: %d of %d looks through the close-up were blank\n", size.x, size.y, blank, looks);
            std::printf ("the followed cars' names: %.0f %% of the time to be read, at most %.2f stronger or weaker at once\n", 100.0 * readable / juce::jmax (1, named), blink);
            expectThat ("Grime: the cars' names do not blink", named > 100 && readable * 2 > named && blink < 0.35f);
            expectThat ("Grime: the close-up has something to show", looks > 100 && blank * 10 < looks);
        }
    }

    // a cloud of dots: where many lie on one another it is brighter, with one order for all of them or not
    {
        juce::Image img (juce::Image::ARGB, 40, 20, true, juce::SoftwareImageType());
        {
            juce::Graphics g (img);                     // (as JUCE's own drawing does it, in a see-through window: a list is one patch to it)
            g.fillAll (juce::Colours::black);
            draw::DotBatch dots;
            for (int k = 0; k < 6; ++k) dots.add (juce::Rectangle<float> (10.0f, 5.0f, 8.0f, 8.0f), juce::Colours::white.withAlpha (0.2f));
            dots.add (juce::Rectangle<float> (28.0f, 5.0f, 8.0f, 8.0f), juce::Colours::white.withAlpha (0.2f));
            dots.flushAdding (g, false);
        }
        const float many = img.getPixelAt (14, 9).getBrightness(), one = img.getPixelAt (32, 9).getBrightness();
        std::printf ("six dots on one another %.2f, one %.2f\n", many, one);
        expectThat ("dots on one another add up", many > 0.6f && one > 0.15f && one < 0.25f);
    }

    // behind a monitor nothing is painted (its place is left out): so its glass and frame must hide everything, in every theme
    {
        juce::StringArray open;
        for (auto& t : Theme::factoryPresets())
        {
            juce::Image img (juce::Image::ARGB, 240, 160, true, juce::SoftwareImageType());
            { scene::Canvas c (img); draw::screen (c.g, img.getBounds().toFloat().reduced (1.0f), t); }
            const int in = juce::roundToInt (juce::jmax (t.cornerRadius, t.chamfer)) + 8;
            int least = 255;
            for (int y = in; y < 160 - in; ++y) for (int x = in; x < 240 - in; ++x) least = juce::jmin (least, (int) img.getPixelAt (x, y).getAlpha());
            if (least < 255) open.add (t.name + " " + juce::String (least));
        }
        if (! open.isEmpty()) std::printf ("one can see through: %s\n", open.joinIntoString (", ").toRawUTF8());
        expectThat ("a monitor's glass hides what is behind it", open.isEmpty());
    }
}

/** A window that changes its size: every scene goes on in it, and looks as if it had always had that size.  (It used to start
    over; and a picture kept from the size before would show here.) */
static void anotherSize()
{
    using namespace suite;
    const auto presets = Theme::factoryPresets();
    int again = 0, off = 0;
    for (const auto& t : presets)
    {
        const int kind = t.artKind();
        auto run = [&] (bool changes, juce::Point<int> before, juce::Point<int> after, int frames)
        {
            scene::State st;
            st.softwareImages = true;
            scene::Input in;
            in.silent = false; in.level = 0.6f; in.low = 0.5f; in.mid = 0.45f; in.high = 0.4f; in.vuL = -5.0f; in.vuR = -7.0f; in.bpm = 120.0f;
            juce::Image img;
            // (the fractal is worked out on a thread of its own, more slowly than this goes: at the end it gets the time it needs)
            const int rest = kind == scene::fractal ? 60 : 0;
            for (int n = 0; n < frames + rest; ++n)
            {
                const int i = juce::jmin (n, frames - 1);
                if (n > i) juce::Thread::sleep (25);
                const auto size = changes && i < 40 ? juce::Point<int> (300, 420) : (changes && i < 80 ? before : after);
                if (! img.isValid() || img.getWidth() != size.x || img.getHeight() != size.y) img = juce::Image (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
                in.seconds = 20.0 + i / 30.0;
                in.beat = std::exp (-std::fmod ((float) i / 30.0f, 0.5f) * 7.0f);
                for (size_t b = 0; b < 24; ++b) in.bands[b] = 0.55f + 0.3f * std::sin ((float) b * 0.7f + (float) i * 0.03f);
                for (size_t k = 0; k < 64; ++k) in.wave[k] = 0.7f * std::sin ((float) k * 0.4f + (float) i * 0.2f);
                for (size_t k = 0; k < 128; ++k) { in.left[k] = 0.7f * std::sin ((float) k * 0.15f + (float) i); in.right[k] = 0.6f * std::sin ((float) k * 0.1f + 0.6f + (float) i); }
                st.target = &img; st.targetXf = {};
                { scene::Canvas c (img); scene::paint (c.g, { (float) size.x, (float) size.y }, t, in, st, kind, false); }
                st.target = nullptr;
            }
            return img;
        };
        // (Grime's city, Comic Villain's explosions, the birds and acorns of Boi Burro and the fractal's own thread leave something to
        // chance: only that they are whole)
        const bool chance = kind == scene::thermal || kind == scene::comic || kind == scene::farm || kind == scene::fractal;
        // (a good while after the last change, and a tenth of a second after one: from a square to the strip along the top of the screen)
        for (const bool soon : { false, true })
        {
        const juce::Point<int> before = soon ? juce::Point<int> (380, 240) : juce::Point<int> (640, 120), after = soon ? juce::Point<int> (640, 120) : juce::Point<int> (380, 240);
        const auto a = run (true, before, after, soon ? 83 : 150), b = run (false, before, after, soon ? 83 : 150);
        double sum = 0.0, light = 0.0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
            {
                const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
                sum += (std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue())) / 3.0;
                light += p.getBrightness() - q.getBrightness();
            }
        const double points = (double) (a.getWidth() * a.getHeight());
        if (! chance && sum / points > (soon ? 8.0 : 1.5)) { ++again; std::printf ("%s%s: %.1f of 255 apart\n", t.name.toRawUTF8(), soon ? ", just after" : "", sum / points); }
        if (std::abs (light / points) > 0.12) { ++off; std::printf ("%s: lighter or darker by %.2f\n", t.name.toRawUTF8(), light / points); }
        }
    }
    std::printf ("%-52s %s\n", "another size: every scene goes on, nothing starts over", again == 0 ? "ok" : "FAILED");
    std::printf ("%-52s %s\n", "...and nothing is left of the size before", off == 0 ? "ok" : "FAILED");
    failures += again + off;
}

/** Another theme chosen: its scene looks as if it had been there from the start.  (The Free page's background kept the
    wall of Rust in nearly every theme chosen after it.) */
static void anotherTheme()
{
    using namespace suite;
    std::printf ("\n--- another theme, nothing left of the one before ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    const auto themes = Theme::factoryPresets();
    auto play = [] (const Theme& t, int kind, scene::State& st, bool background, int frames)
    {
        juce::Image img (juce::Image::RGB, 480, 300, true, juce::SoftwareImageType());
        scene::Input in;
        in.silent = false; in.level = 0.5f; in.low = 0.6f; in.mid = 0.4f; in.high = 0.3f; in.seconds = 20.0;
        in.bands.fill (0.5f);
        for (int i = 0; i < frames; ++i)
        {
            in.seconds += 1.0 / 60.0;
            juce::Graphics g (img);
            scene::paint (g, img.getBounds().toFloat(), t, in, st, kind, background);
        }
        return img;
    };
    auto apart = [] (const juce::Image& a, const juce::Image& b)
    {
        double sum = 0.0;
        for (int y = 0; y < a.getHeight(); y += 2)
            for (int x = 0; x < a.getWidth(); x += 2)
            {
                const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
                sum += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
            }
        return sum / (3.0 * 255.0 * a.getWidth() * a.getHeight() / 4.0);
    };
    juce::String left;
    int looked = 0;
    for (auto& before : themes)
        for (auto& after : themes)
        {
            // Rust before every other, and every one before the next
            const bool next = &after == &before + 1;
            if (! (before.name == "Rust" || next) || before.name == after.name) continue;
            for (bool background : { true, false })
            {
                const int k0 = background ? before.scene : before.artKind(), k1 = background ? after.scene : after.artKind();
                if (k0 == 0 || k1 == 0 || k1 == scene::fractal) continue;               // (the fractal is made on a thread of its own)
                scene::State used, fresh;
                play (before, k0, used, background, 8);
                const double d = apart (play (after, k1, used, background, 3), play (after, k1, fresh, background, 3));
                ++looked;
                if (d > 0.0005) left << (left.isEmpty() ? "" : ", ") << before.name << " > " << after.name << (background ? " (background) " : " (Art) ") << juce::String (d, 3);
            }
        }
    std::printf ("%d changes of theme looked at%s%s\n", looked, left.isEmpty() ? "" : "; something was left: ", left.toRawUTF8());
    expectThat ("nothing left of the theme before", looked > 40 && left.isEmpty());

    // the same scene in other colours (a colour changed in the editor, or a theme of the user's with the same scene)
    juce::String stale;
    for (auto& t : themes)
    {
        if (t.artKind() == scene::fractal) continue;
        auto other = t;
        for (auto& c : other.colours) c = c.withRotatedHue (0.45f).withMultipliedBrightness (c.getBrightness() < 0.3f ? 2.2f : 0.7f);
        scene::State used, fresh;
        play (t, t.artKind(), used, false, 8);
        play (other, t.artKind(), fresh, false, 8);
        const double d = apart (play (other, t.artKind(), used, false, 3), play (other, t.artKind(), fresh, false, 3));
        if (d > 0.002) stale << (stale.isEmpty() ? "" : ", ") << t.name << " " << juce::String (d, 3);
    }
    if (stale.isNotEmpty()) std::printf ("still in the old colours: %s\n", stale.toRawUTF8());
    expectThat ("a colour changed: the whole scene follows", stale.isEmpty());
}

/** The Art's figures and warnings at the sizes of small windows, and the theme editor under the mouse wheel. */
/** The theme editor, worked as a person would: with clicks on what is on screen. */
static void themeEditor()
{
    using namespace suite;
    std::printf ("\n--- theme editor ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    auto yes = [] (const juce::String& what, bool ok) { check (what.toRawUTF8(), ok ? 1.0 : 0.0, 1.0, 0.0); };
    juce::SharedResourcePointer<ThemeManager> themes;
    const auto wasOn = themes->current();
    const juce::StringArray made { "Editor test one", "Editor test two" };
    for (auto& n : made) if (themes->hasUserTheme (n)) themes->deleteUserTheme (n);
    auto factory = [] (const juce::String& name) { for (auto& t : Theme::factoryPresets()) if (t.name == name) return t; return Theme::defaultTheme(); };
    themes->setCurrent (factory ("Grime"));
    themes->dispatchPendingMessages();

    auto keeper = std::make_unique<ThemeThumbnailKeeper>();      // (a plugin window keeps one: what was tried out outlives the editor)
    auto editor = std::make_unique<ThemeEditor>();
    editor->setSize (336, 624);

    std::function<juce::Component* (juce::Component&, const juce::String&)> look = [&look] (juce::Component& c, const juce::String& id) -> juce::Component*
    {
        if (c.getComponentID() == id) return &c;
        for (auto* k : c.getChildren()) if (auto* f = look (*k, id)) return f;
        return nullptr;
    };
    auto find = [&] (const juce::String& id) { return look (*editor, id); };
    auto settle = [&] { themes->dispatchPendingMessages(); };
    auto now = [&] { return themes->current(); };
    auto press = [&] (const juce::String& id) -> bool
    {
        auto* b = dynamic_cast<juce::Button*> (find (id));
        if (b == nullptr || ! b->isEnabled() || ! b->isVisible()) return false;
        if (b->onClick) b->onClick();
        settle();
        return true;
    };
    auto event = [] (juce::Component& c, juce::Point<float> p)
    {
        const auto t = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, t, p, t, 1, false);
    };
    auto click = [&] (const juce::String& id, juce::Point<float> at) -> bool        // (fractions of it)
    {
        auto* c = find (id);
        if (c == nullptr || ! c->isVisible()) return false;
        const auto e = event (*c, { at.x * (float) c->getWidth(), at.y * (float) c->getHeight() });
        juce::Component& b = *c;
        juce::Component::SafePointer<juce::Component> alive (c);
        b.mouseMove (e); b.mouseDown (e);
        if (alive != nullptr) b.mouseUp (e);
        settle();
        return true;
    };
    auto select = [&] (const juce::String& id, int i) { auto* s = dynamic_cast<Segmented*> (find (id)); if (s != nullptr) s->setSelected (i); settle(); return s != nullptr; };
    auto type = [&] (const juce::String& id, const juce::String& text) { if (auto* e = dynamic_cast<juce::TextEditor*> (find (id))) { e->setText (text, false); if (e->onTextChange) e->onTextChange(); } settle(); };
    auto written = [&] (const juce::String& id) { auto* e = dynamic_cast<juce::TextEditor*> (find (id)); return e != nullptr ? e->getText() : juce::String(); };

    // the first page
    int tiles = 0;
    for (auto& t : Theme::factoryPresets()) if (find ("theme:" + t.name) != nullptr) ++tiles;
    yes ("every theme has a tile", tiles == (int) Theme::factoryPresets().size());
    yes ("one click puts a theme on", click ("theme:Rust", { 0.5f, 0.3f }) && now() == factory ("Rust"));
    press ("undo");
    yes ("undo: the one before", now() == factory ("Grime"));

    // every colour can be reached by clicking the picture (a theme of sixteen different colours: its code says which part it is)
    press ("customise");
    {
        auto t = factory ("Grime");
        for (int i = 0; i < numRoles; ++i) t.colours[(size_t) i] = juce::Colour ((juce::uint32) (0xff102030 + i * 0x0b0703));
        t.name = "Sixteen";
        for (int height : { 624, 524 })
        {
            editor->setSize (336, height);
            themes->setCurrent (t);
            settle();
            std::set<juce::String> found;
            for (float y = 0.01f; y < 1.0f; y += 0.035f)
                for (float x = 0.005f; x < 1.0f; x += 0.018f)
                    if (click ("instrument", { x, y })) found.insert (written ("code"));
            int reached = 0;
            for (auto& c : t.colours) reached += found.count ("#" + c.toDisplayString (false)) > 0 ? 1 : 0;
            check (("parts of the theme that a click in the picture reaches, window of " + juce::String (height)).toRawUTF8(), reached, numRoles, 0.0);
        }
        std::set<juce::String> stepped;
        for (int i = 0; i < numRoles; ++i) { press ("next part"); stepped.insert (written ("code")); }
        yes ("and the arrows go through all of them", (int) stepped.size() == numRoles);
        editor->setSize (336, 624);
    }

    // one part
    themes->setCurrent (factory ("Grime"));
    settle();
    for (int i = 0; i < numRoles && written ("code") != "#" + factory ("Grime")[Role::beam].toDisplayString (false); ++i) press ("next part");
    type ("code", "#12AB9F");
    auto want = factory ("Grime");
    want[Role::beam] = juce::Colour (0xff12ab9f);
    want.name = "Grime edit";
    yes ("a colour changed: that one alone, in a theme with a name of its own", now() == want);
    press ("undo");
    yes ("undone: exactly as it was", now() == factory ("Grime"));
    press ("back");
    yes ("and nothing of it left in the list", find ("draft:Grime edit") == nullptr);
    press ("redo");
    yes ("done again", now() == want && find ("draft:Grime edit") != nullptr);

    // a whole drag is one step
    press ("customise");
    {
        auto* c = find ("chooser");
        juce::Component& b = *c;
        const auto before = now();
        b.mouseDown (event (*c, { 60.0f, 40.0f }));
        for (int i = 0; i < 40; ++i) { b.mouseDrag (event (*c, { 60.0f + 4.0f * (float) i, 40.0f })); settle(); }
        b.mouseUp (event (*c, { 220.0f, 40.0f }));
        const bool moved = ! (now() == before);
        press ("undo");
        yes ("a drag in the square: one step to undo", moved && now() == before);
    }

    // what was not saved stays, also with another theme on, a second change of the same theme, and the editor closed
    press ("back");
    click ("theme:Lab Cream", { 0.5f, 0.3f });
    yes ("another theme on: the changed one is still in the list", now() == factory ("Lab Cream") && find ("draft:Grime edit") != nullptr);
    click ("theme:Grime", { 0.5f, 0.3f });
    press ("customise");
    select ("whole or part", 0);
    press ("surprise");
    const auto second = now();
    {
        bool style = second.name == "Grime edit 2", all = true;
        auto same = second; same.colours = factory ("Grime").colours; same.name = "Grime";
        style = style && same == factory ("Grime");
        for (auto r : { Role::chassis, Role::label, Role::beam, Role::accent, Role::meterLow }) all = all && second[r] != factory ("Grime")[r];
        yes ("a colour by chance: the whole theme follows, all else stays", style && all);
    }
    editor.reset();
    editor = std::make_unique<ThemeEditor>();
    editor->setSize (336, 624);
    yes ("closed and opened: both changed themes there", find ("draft:Grime edit") != nullptr && find ("draft:Grime edit 2") != nullptr && now() == second);
    click ("draft:Grime edit", { 0.5f, 0.3f });
    yes ("and one click brings one back", now() == want);

    // saving
    press ("customise");
    type ("name", made[0]);
    press ("save");
    want.name = made[0];
    auto saved = [&] (const juce::String& n) { for (auto& t : themes->getUserThemes()) if (t.name == n) return t; return Theme(); };
    yes ("saved under the name typed", now() == want && saved (made[0]) == want);
    press ("back");
    yes ("no longer among the unsaved", find ("draft:Grime edit") == nullptr && find ("draft:" + made[0]) == nullptr && find ("theme:" + made[0]) != nullptr);
    press ("customise");
    yes ("nothing to save: the button is off", ! press ("save"));

    // everything a theme has can be set
    auto with = [&] (const char* what, const std::function<void()>& act, const std::function<bool (const Theme&)>& ok)
    {
        const auto before = now();
        act();
        const bool good = ok (now()) && ! (now() == before);
        press ("undo");
        yes ("set and undone: " + juce::String (what), good && now() == before);
    };
    auto slide = [&] (const juce::String& id, double v) { if (auto* s = dynamic_cast<juce::Slider*> (find (id)); s != nullptr && s->isVisible()) { s->onDragStart(); s->setValue (v, juce::sendNotificationSync); } settle(); };
    auto flip = [&] (const juce::String& id) { if (auto* b = dynamic_cast<juce::ToggleButton*> (find (id)); b != nullptr && b->isVisible()) b->setToggleState (! b->getToggleState(), juce::sendNotificationSync); settle(); };
    const auto base = now();
    select ("tabs", 1);
    for (int i = 0; i < Theme::numFaces; ++i)
        if (i != base.face) with (("material " + juce::String (i)).toRawUTF8(), [&] { click ("material", { (0.5f + (float) (i % 3)) / 3.0f, i < 3 ? 0.2f : 0.7f }); }, [i] (const Theme& t) { return t.face == i; });
    with ("round corners", [&] { slide ("corners", 11.0); },  [] (const Theme& t) { return juce::exactlyEqual (t.chamfer, 0.0f) && juce::exactlyEqual (t.cornerRadius, 11.0f); });
    with ("cut corners",   [&] { slide ("corners", -5.0); },  [] (const Theme& t) { return juce::exactlyEqual (t.chamfer, 5.0f); });
    with ("wear",          [&] { slide ("wear", 0.3); },      [] (const Theme& t) { return juce::approximatelyEqual (t.grit, 0.3f); });
    with ("corner marks",  [&] { flip ("marks"); },           [&] (const Theme& t) { return t.hud != base.hud; });
    select ("tabs", 2);
    with ("glow",          [&] { slide ("glow", 0.2); },      [] (const Theme& t) { return juce::approximatelyEqual (t.glow, 0.2f); });
    with ("thickness",     [&] { slide ("thickness", 3.0); }, [] (const Theme& t) { return juce::approximatelyEqual (t.beamWidth, 3.0f); });
    with ("trail",         [&] { slide ("trail", 0.1); },     [] (const Theme& t) { return juce::approximatelyEqual (t.persistence, 0.1f); });
    with ("television lines", [&] { flip ("old screen"); },   [&] (const Theme& t) { return t.scanlines != base.scanlines; });
    with ("digital numbers",  [&] { flip ("digits"); },       [&] (const Theme& t) { return t.segment != base.segment; });
    with ("divisions",        [&] { flip ("divisions"); },    [&] (const Theme& t) { return t.graticule != base.graticule; });
    with ("dolphin",          [&] { flip ("dolphin"); },      [&] (const Theme& t) { return t.mascot != base.mascot; });
    select ("tabs", 3);
    const int art = base.artKind();
    for (int i = 1; i < 5; ++i)
        with (("behind the panels " + juce::String (i)).toRawUTF8(), [&] { click ("behind", { (0.5f + (float) i) / 5.0f, 0.3f }); },
              [i, art] (const Theme& t) { return t.scene == 0 && t.artKind() == art && t.backdrop == (i == 1 ? 1 : i == 2 ? 3 : i == 3 ? 0 : 2) && (i != 3 || t.hud); });
    int arts = 0;
    const int rows = (scene::numKinds - 1 + 2) / 3;
    for (int k = 1; k < scene::numKinds; ++k)
    {
        if (k == art) { ++arts; continue; }
        click ("picture", { (0.5f + (float) ((k - 1) % 3)) / 3.0f, ((float) ((k - 1) / 3) + 0.3f) / (float) rows });
        arts += now().artKind() == k && now().scene == k ? 1 : 0;
        press ("undo");
    }
    check ("pictures for the Art that can be chosen", arts, scene::numKinds - 1, 0.0);
    yes ("and all of it undone", now() == base);

    press ("back");
    press ("customise");
    yes ("customise opens on the colours, whatever was open last", find ("chooser")->isVisible() && find ("instrument")->isVisible());

    // a theme of theirs, changed: saving it replaces that one; another one's name asks first
    select ("tabs", 2);
    slide ("glow", 0.44);
    press ("save");
    yes ("a change of their own theme: saved in its place", juce::approximatelyEqual (saved (made[0]).glow, 0.44f) && themes->hasUserTheme (made[0]) && ! themes->hasUserTheme (made[1]));
    slide ("glow", 0.11);
    type ("name", made[1]);
    press ("save");
    yes ("under another name: both there", juce::approximatelyEqual (saved (made[0]).glow, 0.44f) && juce::approximatelyEqual (saved (made[1]).glow, 0.11f));
    slide ("glow", 0.77);
    type ("name", made[0]);
    press ("save");
    const bool asked = juce::approximatelyEqual (saved (made[0]).glow, 0.44f);
    juce::Thread::sleep (750);
    press ("save");
    yes ("the name of another one: asked first, replaced at the second click", asked && juce::approximatelyEqual (saved (made[0]).glow, 0.77f));

    // what an independent review found, each as it was found
    {
        auto start = [&] (const juce::String& theme)
        {
            editor.reset();
            keeper.reset();                                             // (a new plugin window: nothing remembered)
            keeper = std::make_unique<ThemeThumbnailKeeper>();
            themes->setCurrent (factory (theme));
            settle();
            editor = std::make_unique<ThemeEditor>();
            editor->setSize (336, 624);
        };
        std::function<int (juce::Component&, const juce::String&)> count = [&count] (juce::Component& c, const juce::String& id)
        {
            int n = c.getComponentID().startsWith (id) ? 1 : 0;
            for (auto* k : c.getChildren()) n += count (*k, id);
            return n;
        };
        auto wait = [] { juce::Thread::sleep (750); };          // (longer than a double click)
        const auto gridOf = [&] (const juce::String& n) { return saved (n).graticule; };

        // a saved theme changed twice: the older change does not replace the newer one unasked
        start ("Rust");
        click ("theme:" + made[0], { 0.5f, 0.3f });
        const auto first = now();
        press ("customise"); select ("tabs", 2); slide ("glow", 0.31); press ("back");              // A, not saved
        click ("theme:" + made[0], { 0.5f, 0.3f });
        press ("customise"); select ("tabs", 2); slide ("glow", 0.62); flip ("divisions"); press ("save"); press ("back");      // B, saved
        const bool newer = juce::approximatelyEqual (saved (made[0]).glow, 0.62f);
        const bool grid = gridOf (made[0]);
        click ("draft:" + made[0], { 0.5f, 0.3f });
        press ("customise"); press ("save");
        yes ("an older change of a theme saved since: asked before replacing it", newer && gridOf (made[0]) == grid && juce::approximatelyEqual (saved (made[0]).glow, 0.62f));
        press ("save");
        yes ("a double click is not an answer", juce::approximatelyEqual (saved (made[0]).glow, 0.62f));
        wait(); press ("save");
        yes ("a second click is", juce::approximatelyEqual (saved (made[0]).glow, 0.31f));
        juce::ignoreUnused (first);

        // everything undone, another theme looked at: it can still be done again
        start ("Grime");
        press ("customise"); select ("tabs", 2);
        for (double v : { 0.1, 0.2, 0.3 }) slide ("glow", v);
        const auto last = now();
        for (int i = 0; i < 3; ++i) press ("undo");
        press ("back");
        click ("theme:Rust", { 0.5f, 0.3f });
        for (int i = 0; i < 3; ++i) press ("redo");
        yes ("all undone, another theme on: what was done can be done again", now() == last && find ("draft:Grime edit") != nullptr);

        // saved, undone, done again: nothing half-finished left in the list
        press ("customise"); type ("name", made[1]); wait(); press ("save"); wait(); press ("save");
        press ("undo"); press ("redo"); press ("back");
        yes ("saved, undone and done again: nothing unsaved left", now().name == made[1] && count (*editor, "draft:") == 0);

        // a white, a grey and a black make greys
        for (auto c : { juce::Colour (0xffffffff), juce::Colour (0xff808080), juce::Colour (0xff000000) })
            for (bool light : { false, true })
            {
                const auto t = Theme::derivedFrom (c, light, "x");
                float most = 0.0f;
                for (int i = 0; i < numRoles; ++i) if ((Role) i < Role::good || ((Role) i > Role::bad && (Role) i != Role::meterHigh)) most = juce::jmax (most, t.colours[(size_t) i].getSaturation());
                check (("a theme made of " + c.toDisplayString (false) + (light ? ", light" : ", dark") + ": colour in it").toRawUTF8(), most, 0.0, 0.03);
                yes ("... and its buttons can be seen", draw::contrast (t[Role::accent], t[Role::chassis]) > 1.7f && t[Role::beam] != t[Role::beamAlt]);
            }

        // the same place of the slider, the same theme, wherever it came from
        start ("Arctic");
        press ("customise"); select ("tabs", 1);
        slide ("corners", -8.0);
        const auto straight = now();
        press ("undo");
        if (auto* s = dynamic_cast<juce::Slider*> (find ("corners"))) { s->onDragStart(); for (double v = 8.0; v >= -8.0; v -= 0.5) { s->setValue (v, juce::sendNotificationSync); juce::Thread::sleep (2); } s->onDragEnd(); }
        settle();
        yes ("corners cut slowly or at once: the same", now() == straight);

        // many changed themes: none goes
        start ("Grime");
        for (int i = 0; i < 16; ++i)
        {
            press ("customise"); select ("tabs", 2);
            slide ("glow", 0.02 + 0.04 * i);
            press ("back");
            click ("theme:Grime", { 0.5f, 0.3f });
        }
        check ("sixteen changed themes, none saved: in the list", count (*editor, "draft:"), 16, 0.0);

        // another program changes the theme, again and again
        start ("Grime");
        for (int i = 0; i < 8; ++i)
        {
            auto t = factory ("Rust");
            t.name = "Rust edit";
            t.glow = 0.1f + 0.05f * (float) i;
            themes->setCurrent (t);
            settle();
        }
        check ("eight changes made by another program: one theme in the list", count (*editor, "draft:"), 1, 0.0);

        // on, changed and changed back, then deleted: gone, and off
        start ("Rust");
        click ("theme:" + made[1], { 0.5f, 0.3f });
        press ("customise"); select ("tabs", 2); flip ("digits"); flip ("digits");
        press ("back");
        themes->deleteUserTheme (made[1]);
        settle();
        yes ("a deleted theme is not in the list as if it were there", find ("theme:" + made[1]) == nullptr);

        // the second round of the review
        {
            start ("Rust");
            auto mine = factory ("Arctic");
            mine.name = made[0];
            themes->saveUserTheme (mine);
            if (themes->hasUserTheme (made[1])) themes->deleteUserTheme (made[1]);
            start ("Rust");
            click ("theme:" + made[0], { 0.5f, 0.3f });
            press ("customise");
            type ("name", made[1]);
            select ("whole or part", 0);
            press ("surprise");
            const auto field = written ("name");
            press ("save");
            yes ("a new name for a theme of theirs, then a colour: a new theme, the old one untouched",
                 field == made[1] && saved (made[0]) == mine && saved (made[1]).name == made[1] && now().name == made[1]);

            start ("Signal");
            press ("customise");
            select ("whole or part", 0);
            const auto white = now()[Role::accent];
            select ("dark or light", 1);
            const auto onLight = now()[Role::accent];
            select ("dark or light", 0);
            yes ("light and dark again: the colour is the same one", onLight != white && now()[Role::accent] == white);

            int changed = 0;
            for (bool light : { false, true })
                for (float hue = 0.0f; hue < 1.0f; hue += 0.05f)
                    for (float bri : { 0.6f, 1.0f })
                    {
                        const auto c = juce::Colour::fromHSV (hue, 0.7f, bri, 1.0f);
                        changed += Theme::derivedFrom (c, light, "x")[Role::accent] == c ? 0 : 1;
                    }
            check ("real colours that are not taken as they are", changed, 0, 0.0);

            // a theme left from the last run, changed here, then changed by another program
            auto left = factory ("Rust");
            left.name = "Left over";
            left.glow = 0.5f;
            editor.reset(); keeper.reset();
            keeper = std::make_unique<ThemeThumbnailKeeper>();
            themes->setCurrent (left);
            settle();
            editor = std::make_unique<ThemeEditor>();
            editor->setSize (336, 624);
            press ("customise"); select ("tabs", 2);
            slide ("glow", 0.9);
            const auto here = now();
            left.glow = 0.2f;
            themes->setCurrent (left);
            settle();
            press ("back");
            yes ("changed here and then by another program: both in the list", count (*editor, "draft:") == 2 && ! (now() == here));
        }

        // a name with a space where names end
        start ("Grime");
        press ("customise"); select ("tabs", 2); slide ("glow", 0.4);
        const auto longName = made[1] + juce::String::repeatedString ("x", 47 - made[1].length()) + " yz";
        type ("name", longName);
        press ("save");
        const auto kept = now().name;
        yes ("a name of 48 letters that ends in a space: saved once, and the button is off", kept.length() == 47 && ! press ("save"));
        themes->deleteUserTheme (kept);

        // the chosen half of a switch reads on every body
        int bad = 0;
        for (auto& f : Theme::factoryPresets())
            for (auto c : { juce::Colour (0xfff2ece0), juce::Colour (0xff101418), juce::Colour (0xff808890), juce::Colour (0xffc05030) })
            {
                auto t = f;
                t[Role::chassis] = c;
                t.name = "x";
                const auto l = t.legible();
                float edge = 0.5f;
                while (edge > 0.15f && draw::contrast (l.bodySeen.overlaidWith (l[Role::chassisEdge].withAlpha (edge)), l.bodySeen) > 1.9f) edge -= 0.05f;
                const auto ground = l.bodySeen.overlaidWith (l[Role::chassisEdge].withAlpha (edge)).overlaidWith (l[Role::label].withAlpha (0.16f));
                themes->setCurrent (t);
                settle();
                Segmented s { { "One", "Two" } };
                s.setStyle (false);
                s.setCapitals (false);
                s.setSize (200, 28);
                const auto pic = s.createComponentSnapshot (s.getLocalBounds(), true, 2.0f);
                float most = 0.0f;
                for (int y = 8; y < 48; ++y) for (int x = 60; x < 140; ++x) most = juce::jmax (most, draw::contrast (l.bodySeen.overlaidWith (pic.getPixelAt (x, y)), ground));
                if (most < 4.0f) ++bad;
            }
        check ("bodies on which the chosen half of a switch does not read", bad, 0, 0.0);
        start ("Grime");
        press ("customise");
    }

    // no scrolling in a window of 900 x 600, whatever its page
    for (int height : { 524, 624, 900 })
    {
        editor->setSize (336, height);
        for (int tab = 0; tab < 3; ++tab)
            for (int part = 0; part < (tab == 0 ? 2 : 1); ++part)
            {
                select ("tabs", tab);
                select ("whole or part", part);
                auto* page = find ("instrument")->getParentComponent();
                auto* view = page->findParentComponentOfClass<juce::Viewport>();
                if (page->getHeight() > view->getHeight()) std::printf ("tab %d part %d: %d in a view of %d\n", tab, part, page->getHeight(), view->getHeight());
                yes ("editor " + juce::String (height) + " high, table " + juce::String (tab) + ": no scrolling", page->getHeight() <= view->getHeight());
            }
    }

    editor.reset();
    keeper.reset();
    for (auto& n : made) if (themes->hasUserTheme (n)) themes->deleteUserTheme (n);
    themes->setCurrent (wasOn);
    settle();
}

static void artAndEditor()
{
    using namespace suite;
    std::printf ("--- small Arts, and the theme editor ---\n");
    juce::ScopedJuceInitialiser_GUI gui;
    juce::SharedResourcePointer<Fonts> fonts;
    auto expect = [] (const juce::String& what, bool ok) { std::printf ("%-52s %s\n", what.toRawUTF8(), ok ? "ok" : "FAILED"); if (! ok) ++failures; };
    auto preset = [] (const juce::String& name) { Theme theme; for (auto& t : Theme::factoryPresets()) if (t.name == name) theme = t; return theme; };

    // Amber: music that swells and falls. Never more contacts than there are bands
    {
        const auto theme = preset ("Amber");
        scene::State st;
        scene::Input in;
        in.silent = false;
        juce::Image img (juce::Image::RGB, 300, 200, true, juce::SoftwareImageType());
        size_t most = 0;
        for (int i = 0; i < 1500; ++i)
        {
            in.seconds += 1.0 / 60.0;
            in.level = i % 300 < 150 ? 1.0f : 0.1f;
            in.bands.fill (in.level > 0.5f ? 0.9f : 0.3f);
            juce::Graphics g (img);
            scene::paint (g, img.getBounds().toFloat(), theme, in, st, theme.artKind(), false);
            most = std::max (most, st.notes.size());
        }
        std::printf ("contacts at most: %d\n", (int) most);
        expect ("Amber: never more contacts than bands", most <= 24);

        // a clip: said in every size
        for (auto size : { juce::Point<int> (230, 120), { 300, 200 }, { 420, 440 }, { 160, 300 }, { 620, 420 }, { 940, 146 } })
        {
            int red = 0;
            juce::Image pic (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
            for (int i = 0; i < 40; ++i)
            {
                in.seconds += 1.0 / 60.0;
                in.clip = true;
                juce::Graphics g (pic);
                scene::paint (g, pic.getBounds().toFloat(), theme, in, st, theme.artKind(), false);
                int now = 0;
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x) { const auto c = pic.getPixelAt (x, y); now += c.getRed() > 130 && c.getRed() > 2 * c.getGreen() ? 1 : 0; }
                red = std::max (red, now);
            }
            in.clip = false;
            expect ("Amber says OVERLOAD at " + juce::String (size.x) + "x" + juce::String (size.y), red > 25);
        }
    }

    // every frequency written beside the bands stands in the band that measures it, and at its place in there
    {
        using B = scene::Bands;
        bool right = juce::approximatelyEqual (B::place (B::lowest), 0.0f) && std::abs (B::place (B::highest) - 24.0f) < 1.0e-3f;
        for (auto& m : B::marks)
        {
            const float place = B::place (m.hz);
            const int band = juce::jlimit (0, 23, (int) (place + 1.0e-4f));
            right = right && std::abs (B::frequency (place) - m.hz) < 0.01f * m.hz && m.hz >= B::frequency ((float) band) * 0.999f && m.hz < B::frequency ((float) band + 1.0f);
        }
        expect ("frequencies stand in the band that measures them", right);
        // Amber's trace with only the band of 2.5 kHz lit: its highest point stands over the figure
        const auto theme = preset ("Amber");
        scene::State st;
        scene::Input in;
        in.silent = false; in.level = 0.5f;
        const int lit = (int) B::place (2500.0f);
        in.bands[(size_t) lit] = 0.95f;
        juce::Image pic (juce::Image::RGB, 620, 420, true, juce::SoftwareImageType());
        for (int i = 0; i < 60; ++i) { in.seconds += 1.0 / 60.0; juce::Graphics g (pic); scene::paint (g, pic.getBounds().toFloat(), theme, in, st, theme.artKind(), false); }
        // the frame of the trace: the lowest box on the right; its own left and right edges are the first and the last bright columns above the figures
        int x0 = 0, x1 = 0, peak = 0; float best = 1.0e9f;
        const int row = 330;
        for (int x = 400; x < 620; ++x) if (pic.getPixelAt (x, row).getBrightness() > 0.30f) { if (x0 == 0) x0 = x; x1 = x; }
        for (int x = x0 + 3; x < x1 - 3; ++x)
            for (int y = 260; y < 395; ++y)
                if (pic.getPixelAt (x, y).getBrightness() > 0.85f) { if ((float) y < best) { best = (float) y; peak = x; } break; }
        const float stands = (float) (peak - x0) / (float) juce::jmax (1, x1 - x0) * 24.0f;
        std::printf ("2.5 kHz: place %.2f, its peak drawn at %.2f\n", B::place (2500.0f), stands);
        expect ("Amber: a tone of 2.5 kHz peaks at 2.5k", std::abs (stands - B::place (2500.0f)) < 0.75f);
    }

    // Dolphin: the sound's own wave, another one in every picture, does not shake the sea
    {
        const auto theme = preset ("Dolphin");
        juce::Image pics[2];
        for (int k = 0; k < 2; ++k)
        {
            scene::State st;
            scene::Input in;
            juce::Random rng (k + 1);
            in.silent = false; in.level = in.low = 0.6f; in.bands.fill (0.4f);
            pics[k] = juce::Image (juce::Image::RGB, 420, 280, true, juce::SoftwareImageType());
            for (int i = 0; i < 90; ++i)
            {
                in.seconds += 1.0 / 60.0;
                for (auto& w : in.wave) w = rng.nextFloat() * 2.0f - 1.0f;
                juce::Graphics g (pics[k]);
                scene::paint (g, pics[k].getBounds().toFloat(), theme, in, st, theme.artKind(), false);
            }
        }
        int other = 0;
        for (int y = 0; y < 280; ++y) for (int x = 0; x < 420; ++x) other += pics[0].getPixelAt (x, y) != pics[1].getPixelAt (x, y) ? 1 : 0;
        expect ("Dolphin: the sea does not shake with the wave", other == 0);
    }

    // Lab Cream: the scale's first figure stands clear of the window's edge
    for (auto size : { juce::Point<int> (420, 440), { 820, 300 }, { 620, 420 }, { 500, 460 } })
    {
        const auto theme = preset ("Lab Cream");
        scene::State st;
        scene::Input in;                    // (silence: no blocks, only the table and its scale)
        juce::Image pic (juce::Image::RGB, size.x, size.y, true, juce::SoftwareImageType());
        for (int i = 0; i < 30; ++i)
        {
            in.seconds += 1.0 / 60.0;
            juce::Graphics g (pic);
            scene::paint (g, pic.getBounds().toFloat(), theme, in, st, theme.artKind(), false);
        }
        int ink = 0;
        for (int y = size.y / 4; y < size.y; ++y)
            for (int x = 0; x < 4; ++x)
                ink += pic.getPixelAt (x, y).getBrightness() > 0.35f ? 1 : 0;
        expect ("Lab Cream " + juce::String (size.x) + "x" + juce::String (size.y) + ": no figure cut by the edge", ink == 0);
    }

    // the mouse wheel over the theme editor scrolls: it never changes the theme
    {
        ThemeEditor editor;
        editor.setSize (330, 600);
        std::vector<juce::Slider*> sliders;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getComponentID() == "customise") b->onClick();       // (they are on its second page)
            if (auto* s = dynamic_cast<juce::Slider*> (&c)) sliders.push_back (s);
            for (int i = 0; i < c.getNumChildComponents(); ++i) look (*c.getChildComponent (i));
        };
        look (editor);
        sliders.clear();
        look (editor);
        int changed = 0;
        for (auto* s : sliders)
        {
            const auto before = s->getValue();
            juce::MouseWheelDetails wheel;
            wheel.deltaX = 0.0f; wheel.isReversed = wheel.isInertial = false; wheel.isSmooth = false;
            const auto now = juce::Time::getCurrentTime();
            for (float d : { 0.4f, -0.4f })
            {
                wheel.deltaY = d;
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), { 10.0f, 5.0f }, {}, juce::MouseInputSource::defaultPressure,
                                          juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                          juce::MouseInputSource::defaultTiltY, s, s, now + juce::RelativeTime::milliseconds (changed + (d > 0 ? 50 : 100)), { 10.0f, 5.0f }, now, 0, false);
                s->mouseWheelMove (e, wheel);
                if (! juce::exactlyEqual (s->getValue(), before)) { ++changed; s->setValue (before, juce::dontSendNotification); }
            }
        }
        std::printf ("sliders %d, changed by the wheel %d times\n", (int) sliders.size(), changed);
        expect ("the wheel leaves the theme alone", sliders.size() >= 5 && changed == 0);
    }
}

int main (int argc, char** argv)
{
    // unbuffered: if anything ever crashes, the log still shows how far it got
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    // MeterEngine holds ~250 KB of history buffers: tests keep them on the heap
    // (Windows threads only have 1 MB of stack)
    if (argc > 2 && juce::String (argv[1]) == "--keyscan") return keyScan (argc, argv);
    if (argc > 1 && juce::String (argv[1]) == "--tempo-precision") return tempoPrecision();
    if (argc > 1 && juce::String (argv[1]) == "--legibility") { legibility (true); return 0; }
    if (argc > 1 && juce::String (argv[1]) == "--renderer") { bool ok = true; RendererTests::run (ok, argc > 2 ? juce::String (argv[2]).getDoubleValue() : 1.0); return ok ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--figures") { figuresAndUnits(); dashboardFigures(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--traffic") { traffic(); passing(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--rhythm") { framePacing(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--threads") { picturesBehindTheWindow(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--gpu") { gpuWorlds(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--themes") { themeFiles(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--3d") { art3d(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--orders") { fewOrders(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--scenes") { sceneFaults(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--sizes") { anotherSize(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--change") { anotherTheme(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--editor") { themeEditor(); return failures == 0 ? 0 : 1; }
    if (argc > 1 && juce::String (argv[1]) == "--art") { artAndEditor(); return failures == 0 ? 0 : 1; }
    if (argc > 1) return analyseFiles (argc, argv);

    const double twoPi = juce::MathConstants<double>::twoPi;

    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n--- %.0f Hz ---\n", fs);

        // EBU 3341 #1: stereo 1 kHz sine at -23 dBFS -> -23.0 LUFS (M, S, I)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            const auto a = dbToGain (-23.0);
            run (e, fs, 20.0, [&] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("1k sine -23 dBFS: momentary", e.out.momentary.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: short-term", e.out.shortTerm.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: integrated", e.out.integrated.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: correlation", e.out.correlation.load(), 1.0, 0.001);
        }

        // EBU 3341 #3-ish: gating. 10 s @ -36, 60 s @ -23, 10 s @ -36 -> -23.0
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 80.0, [&] (int64_t i, float& l, float& r)
            {
                const double t = (double) i / fs;
                const auto a = dbToGain (t < 10.0 || t >= 70.0 ? -36.0 : -23.0);
                l = r = a * (float) std::sin (twoPi * 1000.0 * t);
            });
            check ("gated programme: integrated", e.out.integrated.load(), -23.0, 0.1);
        }

        // relative gate: 20 s @ -72 (absolute-gated) + 20 s @ -23
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 40.0, [&] (int64_t i, float& l, float& r)
            {
                const double t = (double) i / fs;
                l = r = dbToGain (t < 20.0 ? -72.0 : -23.0) * (float) std::sin (twoPi * 1000.0 * t);
            });
            check ("absolute gate -70: integrated", e.out.integrated.load(), -23.0, 0.1);
        }

        // true peak: fs/4 sine with 45 deg phase -> samples at 0.707, true peak 1.0 (0 dBTP)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 1.0, [&] (int64_t i, float& l, float& r)
            {
                l = r = (float) std::sin (twoPi * 0.25 * (double) i + juce::MathConstants<double>::pi / 4.0);
            });
            check ("fs/4 sine 45deg: sample peak dBFS", suite::gainToDb (e.out.samplePeakMax.load()), -3.01, 0.05);
            // the abrupt start really overshoots a little between samples: measure the steady sine
            e.requestTruePeakReset();
            int64_t t0 = (int64_t) fs;
            run (e, fs, 0.5, [&] (int64_t i, float& l, float& r)
            {
                l = r = (float) std::sin (twoPi * 0.25 * (double) (i + t0) + juce::MathConstants<double>::pi / 4.0);
            });
            check ("fs/4 sine 45deg: true peak dBTP", suite::gainToDb (e.out.truePeakMax.load()), 0.0, 0.02);
        }

        // true peak, 997 Hz at -6 dBFS: TP must equal sample peak (within 0.2)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = 0.5f * (float) std::sin (twoPi * 997.0 * (double) i / fs); });
            check ("997 Hz -6 dBFS: true peak", suite::gainToDb (e.out.truePeakMax.load()), -6.02, 0.2);
        }

        // classic VU (AES17): a sine reads its peak level, so a -18 dBFS sine sits on 0 VU (ref -18);
        // 99 % of the reading after 300 ms
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = 0.1f * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: 1k sine, peak -20 dBFS -> reads -20.0 dBFS (AES17)", suite::gainToDb (e.out.vuL.load()), -20.0, 0.1);
            auto e2p = std::make_unique<MeterEngine>(); auto& e2 = *e2p; e2.prepare (fs, 2);
            run (e2, fs, 0.3, [&] (int64_t i, float& l, float& r) { l = r = 0.1f * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: after 300 ms the needle is at 99 % (-0.09 dB)", suite::gainToDb (e2.out.vuL.load()), -20.0 - 0.09, 0.12);
            auto e3p = std::make_unique<MeterEngine>(); auto& e3 = *e3p; e3.prepare (fs, 2);
            const float a18 = dbToGain (-18.0);
            run (e3, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = a18 * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: -18 dBFS sine with 0 VU = -18 dBFS -> 0.0 VU", suite::gainToDb (e3.out.vuL.load()) + 18.0, 0.0, 0.1);
        }

        // spectrum read-out: a tone between two bins is found at its true frequency and level
        // (Hann window, 8192 points, like the Spectrum monitor); the raw nearest bin would be up to 1.42 dB low
        for (double freq : { 1000.0, 1002.9, 61.0, 12345.0 })
        {
            const int N = 8192;
            const double amp = 0.5;                                  // -6.02 dBFS
            std::vector<double> x ((size_t) N);
            double wsum = 0.0;
            for (int i = 0; i < N; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (twoPi * i / (N - 1));
                wsum += w;
                x[(size_t) i] = amp * std::sin (twoPi * freq * i / fs + 0.3) * w;
            }
            auto dbAt = [&] (int k)
            {
                double re = 0, im = 0;
                for (int i = 0; i < N; ++i) { re += x[(size_t) i] * std::cos (twoPi * k * i / N); im -= x[(size_t) i] * std::sin (twoPi * k * i / N); }
                return 20.0 * std::log10 (std::sqrt (re * re + im * im) * 2.0 / wsum + 1.0e-15);
            };
            const auto k = (int) std::round (freq * N / fs);
            const auto p = visualhzr::spectrum::refinePeak (dbAt, k, 3, N / 2);
            const auto name1 = juce::String ("spectrum read-out ") + juce::String (freq, 1) + " Hz: frequency";
            const auto name2 = juce::String ("spectrum read-out ") + juce::String (freq, 1) + " Hz: level (-6.02 dBFS)";
            check (name1.toRawUTF8(), p.bin * fs / N, freq, fs / N * 0.08);
            check (name2.toRawUTF8(), p.db, -6.02, 0.15);
        }

        // waveform history keeps the true peak of each point (the dBTP ceiling is judged on it)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 0.5, [&] (int64_t i, float& l, float& r) { l = r = (float) std::sin (twoPi * fs * 0.25 * (double) i / fs + 0.25 * twoPi * 0.5); });
            std::array<visualhzr::WavePoint, 4> pts {};
            const int got = e.waveHistory.copyLatest (pts.data(), 4);
            float tp = 0, sp = 0;
            for (int k = 0; k < got; ++k) { tp = juce::jmax (tp, pts[(size_t) k].truePeak); sp = juce::jmax (sp, pts[(size_t) k].maxL); }
            check ("waveform point: sample peak of fs/4 @45deg (-3.01)", suite::gainToDb (sp), -3.01, 0.05);
            check ("waveform point: its true peak (0 dBTP)", suite::gainToDb (tp), 0.0, 0.5);
        }

        // correlation / balance / width
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = 0.3f * (float) std::sin (twoPi * 440.0 * (double) i / fs); r = -l; });
            check ("anti-phase: correlation", e.out.correlation.load(), -1.0, 0.01);
            check ("anti-phase: width (side share)", e.out.width.load(), 1.0, 0.01);
        }
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = 0.3f * (float) std::sin (twoPi * 440.0 * (double) i / fs); r = 0.0f; });
            check ("left channel only: correlation (undefined -> 0)", e.out.correlation.load(), 0.0, 0.001);
            check ("left channel only: balance (-1 = hard left)", e.out.balance.load(), -1.0, 0.001);
        }
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            juce::Random rnd (7);
            run (e, fs, 3.0, [&] (int64_t, float& l, float& r) { l = rnd.nextFloat() - 0.5f; r = rnd.nextFloat() - 0.5f; });
            check ("uncorrelated noise: correlation", e.out.correlation.load(), 0.0, 0.08);
        }

        // silence detection: wakes within one block
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 1.0, [&] (int64_t, float& l, float& r) { l = r = 0.0f; });
            const bool asleep = e.out.silent.load();
            std::vector<float> l (64, 0.1f), r (64, 0.1f);
            e.process (l.data(), r.data(), 64);
            const bool awake = ! e.out.silent.load();
            check ("standby after silence, awake after 64 samples", (asleep && awake) ? 1.0 : 0.0, 1.0, 0.0);
        }

        // mono input: a mono -23 dBFS 1 kHz sine = -26 LUFS (single channel)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 1);
            const auto a = dbToGain (-23.0);
            run (e, fs, 10.0, [&] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("mono channel 1k -23 dBFS: integrated", e.out.integrated.load(), -26.01, 0.1);
        }
    }

    // LRA: 20 s @ -20 + 20 s @ -30 (EBU 3342 #1 style -> 10 LU)
    {
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        run (e, fs, 40.0, [&] (int64_t i, float& l, float& r)
        {
            const double t = (double) i / fs;
            l = r = dbToGain (t < 20.0 ? -20.0 : -30.0) * (float) std::sin (twoPi * 1000.0 * t);
        });
        std::printf ("\n");
        check ("LRA 20s@-20 + 20s@-30", e.out.lra.load(), 10.0, 0.2);
    }

    // True peak against the exact answer: a pure sine's continuous peak IS its amplitude.
    // Sweep frequency (up to 20 kHz) and phase at every common sample rate; report the worst error.
    {
        std::printf ("\n");
        for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            double worstUnder = 0.0, worstOver = 0.0;
            for (double f : { 100.0, 1000.0, 3000.0, 6000.0, 10000.0, 14000.0, 17000.0, 19000.0, 20000.0 })
                for (int ph = 0; ph < 12; ++ph)
                {
                    auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
                    const double phase = twoPi * (double) ph / 12.0 + 0.123;
                    // a sine that starts abruptly really has inter-sample overshoot at its first samples
                    // (a step): let it settle, then measure only the steady sine
                    int64_t t = 0;
                    auto gen = [&] (int64_t i, float& l, float& r)
                    {
                        l = r = 0.5f * (float) std::sin (twoPi * f * (double) (i + t) / fs + phase);
                    };
                    run (e, fs, 0.05, gen);
                    t = (int64_t) (fs * 0.05);          // continue exactly where the first part stopped
                    e.requestTruePeakReset();
                    run (e, fs, 0.2, gen);
                    const double err = suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f);
                    worstUnder = std::min (worstUnder, err);
                    worstOver = std::max (worstOver, err);
                }
            char name[96];
            std::snprintf (name, sizeof (name), "true peak sweep %.1f kHz: worst under-read (dB)", fs / 1000.0);
            check (name, worstUnder, 0.0, 0.05);
            std::snprintf (name, sizeof (name), "true peak sweep %.1f kHz: worst over-read (dB)", fs / 1000.0);
            check (name, worstOver, 0.0, 0.02);
        }
    }

    // The hard case: frequencies locked to the sample grid (fs/3, fs/4, fs/6, fs/8), so every peak
    // falls at the same place between two samples, for every such place
    {
        std::printf ("\n");
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            double worstUnder = 0.0, worstOver = 0.0;
            for (double div : { 3.0, 4.0, 6.0, 8.0 })
                for (int k = 0; k < 8; ++k)
                {
                    const double f = fs / div, off = (double) k / 8.0;
                    auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
                    int64_t t = 0;
                    auto gen = [&] (int64_t i, float& l, float& r)
                    {
                        l = r = 0.5f * (float) std::cos (twoPi * f * ((double) (i + t) - off) / fs);
                    };
                    run (e, fs, 0.05, gen);
                    t = (int64_t) (fs * 0.05);
                    e.requestTruePeakReset();
                    run (e, fs, 0.1, gen);
                    const double err = suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f);
                    worstUnder = std::min (worstUnder, err);
                    worstOver = std::max (worstOver, err);
                }
            char name[96];
            std::snprintf (name, sizeof (name), "true peak locked %.1f kHz: worst under-read (dB)", fs / 1000.0);
            check (name, worstUnder, 0.0, 0.05);
            std::snprintf (name, sizeof (name), "true peak locked %.1f kHz: worst over-read (dB)", fs / 1000.0);
            check (name, worstOver, 0.0, 0.02);
        }
    }

    // The meter may start listening in the middle of a sound (the app opened while music plays, another
    // source chosen): it heard nothing before its first sample, so no jump from silence may be counted
    // as a peak. A sound that really starts from silence, on the other hand, really overshoots.
    {
        std::printf ("\n");
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            double worst = -99.0;
            for (double f : { 60.0, 1000.0, 5000.0, 12000.0 })
                for (int k = 0; k < 64; ++k)
                {
                    auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
                    run (e, fs, 0.2, [&] (int64_t i, float& l, float& r)
                    {
                        l = r = 0.5f * (float) std::sin (twoPi * (f * (double) i / fs + (double) k / 64.0));
                    });
                    worst = std::max (worst, (double) (suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f)));
                }
            char name[96];
            std::snprintf (name, sizeof (name), "starts mid-sound %.1f kHz: worst over-read (dB)", fs / 1000.0);
            check (name, worst, 0.0, 0.03);
        }

        // the same abrupt start after real silence: the band-limited wave really goes about 1.1 dB over
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (48000.0, 2);
        run (e, 48000.0, 0.5, [] (int64_t, float& l, float& r) { l = r = 0.0f; });
        run (e, 48000.0, 0.2, [&] (int64_t i, float& l, float& r) { l = r = 0.5f * (float) std::cos (twoPi * 60.0 * (double) i / 48000.0); });
        check ("starts from real silence: the overshoot counts (dB)", suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f), 1.1, 0.1);

        // the host stops the stream and goes on somewhere else (from the bottom of the wave to the top)
        for (bool told : { true, false })
        {
            auto engine2 = std::make_unique<MeterEngine>(); auto& g = *engine2; g.prepare (48000.0, 2);
            run (g, 48000.0, 0.2, [&] (int64_t i, float& l, float& r) { l = r = 0.5f * (float) std::cos (twoPi * 60.0 * (double) (i - 9599) / 48000.0 + juce::MathConstants<double>::pi); });
            if (told) g.noteGap();
            run (g, 48000.0, 0.2, [&] (int64_t i, float& l, float& r) { l = r = 0.5f * (float) std::cos (twoPi * 60.0 * (double) i / 48000.0); });
            const double over = suite::gainToDb (g.out.truePeakMax.load()) - suite::gainToDb (0.5f);
            if (told) check ("another passage after a stop: no peak from the jump (dB)", over, 0.0, 0.03);
            else      check ("a jump inside the sound is a real click (dB)", over, 2.1, 0.2);
        }
    }

    // ---- Tempo + key (the BPM & Key panel): signals whose answer is known
    {
        std::printf ("\n");
        auto feed = [] (visualhzr::TempoKeyCore& c, const std::vector<float>& x)
        {
            for (size_t i = 0; i < x.size(); i += 512)
                c.process (x.data() + i, (int) std::min<size_t> (512, x.size() - i));
        };
        // a drum pattern: kick on every beat, snare on 2 and 4, closed hi-hat on the eighths
        auto drums = [&] (double fs, double bpm, double secs)
        {
            std::vector<float> x ((size_t) (fs * secs));
            juce::Random rnd (3);
            const double beat = 60.0 / bpm;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs;
                const auto b = (int) std::floor (t / beat);
                const double tb = t - b * beat, th = std::fmod (t, beat * 0.5);
                double v = 0.8 * std::sin (twoPi * (50.0 * tb + 3.0 * (1.0 - std::exp (-tb / 0.02)))) * std::exp (-tb / 0.09);
                if (b % 2 == 1) v += (rnd.nextFloat() - 0.5f) * 0.6 * std::exp (-tb / 0.06) + 0.25 * std::sin (twoPi * 190.0 * tb) * std::exp (-tb / 0.05);
                v += (rnd.nextFloat() - 0.5f) * 0.25 * std::exp (-th / 0.012);
                x[i] = (float) v * 0.6f;
            }
            return x;
        };
        struct T { double bpm, fs; };
        for (auto tc : { T { 128.0, 44100.0 }, T { 93.0, 48000.0 }, T { 100.5, 48000.0 }, T { 140.0, 44100.0 }, T { 174.0, 48000.0 }, T { 120.0, 96000.0 } })
        {
            visualhzr::TempoKeyCore c;
            c.prepare (tc.fs);
            feed (c, drums (tc.fs, tc.bpm, 16.0));
            const auto r = c.estimate();
            // the tempo, or an octave of it when the panel also shows the right one as the alternative
            double got = r.bpm;
            if (std::abs (got - tc.bpm) > 1.0 && std::abs (r.altBpm - tc.bpm) < 1.0) got = r.altBpm;
            char name[96];
            std::snprintf (name, sizeof (name), "tempo %.1f BPM drums @ %.1f kHz (shown %.2f / alt %.2f)", tc.bpm, tc.fs / 1000.0, r.bpm, r.altBpm);
            // a whole tempo (what a DAW plays) must read exactly; a half one within a twentieth
            check (name, got, tc.bpm, std::abs (tc.bpm - std::round (tc.bpm)) < 1.0e-9 ? 0.01 : 0.06);
        }

        // no rhythm at all (steady noise): it must not claim a tempo with confidence
        {
            visualhzr::TempoKeyCore c;
            c.prepare (48000.0);
            std::vector<float> x ((size_t) (48000.0 * 16.0));
            juce::Random rnd (11);
            for (auto& v : x) v = (rnd.nextFloat() - 0.5f) * 0.3f;
            feed (c, x);
            check ("tempo: steady noise -> low confidence", c.estimate().confidence, 0.0, 0.3);
        }

        // real grooves (not a kick on every beat): trap's dotted kicks 1.5 beats apart with a
        // half-time clap, an 808 and hat rolls used to read as their dotted pulse (128 -> 85-88)
        {
            struct Groove { const char* name; double bpm; std::vector<double> kicks, claps; double hatStep; bool b808; };
            const Groove grooves[] = {
                { "trap 128, dotted kicks, half-time clap, 808, triplet hats", 128.0, { 0.0, 1.5, 2.75 }, { 2.0 }, 1.0 / 3.0, true },
                { "trap 140, half-time",                                       140.0, { 0.0, 0.75, 2.5 }, { 2.0 }, 0.5, true },
                { "boom bap 88",                                                88.0, { 0.0, 0.75, 2.5 }, { 1.0, 3.0 }, 0.5, false },
                { "house 124",                                                 124.0, { 0.0, 1.0, 2.0, 3.0 }, { 1.0, 3.0 }, 0.5, false },
                { "R&B 72, 16th hats",                                          72.0, { 0.0, 1.75, 2.5 }, { 1.0, 3.0 }, 0.25, false },
            };
            const double fs = 48000.0, tp = juce::MathConstants<double>::twoPi;
            juce::Random r2 (21);
            for (auto& gv : grooves)
            {
                const double beat = 60.0 / gv.bpm, bar = 4.0 * beat, secs = 30.0;
                std::vector<float> x ((size_t) (fs * secs), 0.0f);
                auto add = [&] (double at, double len, const std::function<double (double)>& sig)
                {
                    const auto i0 = (size_t) (at * fs);
                    for (size_t i = 0; i < (size_t) (len * fs) && i0 + i < x.size(); ++i) x[i0 + i] += (float) sig ((double) i / fs);
                };
                for (double b0 = 0.0; b0 < secs; b0 += bar)
                {
                    for (double k : gv.kicks)
                    {
                        add (b0 + k * beat, 0.5, [&] (double t) { double ph = tp * (48.0 * t + 110.0 * 0.02 * (1.0 - std::exp (-t / 0.02))); return std::sin (ph) * std::exp (-t / 0.3) * 0.5; });
                        if (gv.b808) add (b0 + k * beat, 1.0, [&] (double t) { return std::tanh (2.5 * std::sin (tp * 46.25 * t)) * std::exp (-t / 0.9) * 0.3; });
                    }
                    for (double c : gv.claps)
                        add (b0 + c * beat, 0.3, [&] (double t) { return (r2.nextDouble() - 0.5) * 1.4 * std::exp (-t / 0.12) * 0.5; });
                    for (double h = 0.0; h < 3.999; h += gv.hatStep)
                        add (b0 + h * beat, 0.06, [&] (double t) { return (r2.nextDouble() - 0.5) * std::exp (-t / 0.025) * 0.35; });
                }
                for (auto& v : x) v = (float) std::tanh (v * 1.2) * 0.6f;
                visualhzr::TempoKeyCore c;
                c.prepare (fs);
                feed (c, x);
                const auto e = c.estimate();
                char name[160];
                std::snprintf (name, sizeof (name), "tempo, groove: %s (shown %.2f / alt %.2f, confidence %.2f)", gv.name, e.bpm, e.altBpm, e.confidence);
                check (name, e.bpm, gv.bpm, 0.01);
            }
        }

        // chord progressions, each chord 2 s (a bass note + a triad, with a few harmonics)
        auto chords = [&] (double fs, const std::vector<std::vector<int>>& prog, int repeats)
        {
            const double per = 2.0;
            std::vector<float> x ((size_t) (fs * per * (double) prog.size() * repeats));
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs;
                const auto ci = (size_t) (t / per) % prog.size();
                const double tc = std::fmod (t, per);
                const double env = std::min (1.0, tc / 0.01) * std::exp (-tc / 1.5);
                double v = 0.0;
                for (size_t n = 0; n < prog[ci].size(); ++n)
                {
                    const int note = n == 0 ? prog[ci][0] - 12 : prog[ci][n];          // the first is also played as a bass
                    const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                    for (int h = 1; h <= 4; ++h) v += std::sin (twoPi * f * h * t) / (h * 1.5);
                    if (n == 0) for (int h = 1; h <= 4; ++h) v += std::sin (twoPi * f * 2.0 * h * t) / (h * 2.0);
                }
                x[i] = (float) (0.08 * v * env);
            }
            return x;
        };
        struct K { const char* name; std::vector<std::vector<int>> prog; int key; bool minor; };
        const K keys[] = {
            { "C major  (C F G C)",  { { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 60, 64, 67 } }, 0, false },
            { "A minor  (Am Dm E Am)", { { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 } }, 9, true },
            { "F# major (F# B C# F#)", { { 66, 70, 73 }, { 71, 75, 78 }, { 73, 77, 80 }, { 66, 70, 73 } }, 6, false },
            { "E minor  (Em Am B Em)", { { 64, 67, 71 }, { 57, 60, 64 }, { 59, 63, 66 }, { 64, 67, 71 } }, 4, true },
        };
        for (auto& k : keys)
        {
            visualhzr::TempoKeyCore c;
            c.prepare (48000.0);
            feed (c, chords (48000.0, k.prog, 3));
            const auto r = c.estimate();
            const bool ok = r.key == k.key && r.minor == k.minor;
            char name[120];
            std::snprintf (name, sizeof (name), "key %s -> %s (confidence %.2f)", k.name,
                           visualhzr::TempoKeyCore::keyName (r.key, r.minor).toRawUTF8(), r.keyConfidence);
            check (name, ok ? 1.0 : 0.0, 1.0, 0.0);
        }
    }

    // key on song-like material: drums, a bass line, chords with many harmonics, a melody; including
    // the cases that used to fail (a minor key read as its dominant, kick drums read as notes, a
    // tuning far from 440 Hz)
    {
        const double fs = 48000.0, twoPi2 = juce::MathConstants<double>::twoPi;
        juce::Random rnd (11);
        struct Song { const char* name; int key; bool minor; std::vector<std::pair<int, int>> prog; double bpm, a4, drums; bool sub; };
        // chords as (semitones above the key, quality: 0 major, 1 minor, 2 minor 7, 3 major 7)
        const Song songs[] = {
            { "C# minor, i iv V i, no drums",            1, true,  { { 0, 1 }, { 5, 1 }, { 7, 0 }, { 0, 1 } }, 100.0, 440.0, 0.0, false },
            // (Gm7 Bb Ebmaj7 Bb would be no test: twice Bb, its pitches say Bb major as much as G minor)
            { "G minor house, sub bass + heavy drums",   7, true,  { { 0, 2 }, { 8, 0 }, { 5, 1 }, { 0, 1 } }, 124.0, 440.0, 1.4, true  },
            { "A minor hip-hop, loud kicks",             9, true,  { { 0, 2 }, { 0, 2 }, { 5, 2 }, { 7, 1 } },  90.0, 440.0, 1.6, false },
            { "D major pop tuned to A = 432 Hz",         2, false, { { 0, 0 }, { 7, 0 }, { 9, 1 }, { 5, 0 } }, 118.0, 432.0, 1.0, false },
            { "E major rock",                            4, false, { { 0, 0 }, { 5, 0 }, { 7, 0 }, { 5, 0 } }, 140.0, 440.0, 1.3, false },
        };
        for (auto& sg : songs)
        {
            const double secs = 40.0, beat = 60.0 / sg.bpm, bar = 4.0 * beat;
            std::vector<float> x ((size_t) (fs * secs), 0.0f);
            auto hz = [&] (int midi) { return sg.a4 * std::pow (2.0, (midi - 69) / 12.0); };
            static const int scaleMaj[] = { 0, 2, 4, 5, 7, 9, 11 }, scaleMin[] = { 0, 2, 3, 5, 7, 8, 10 };
            int deg = 3, lastHalf = -1;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs;
                const int b = (int) (t / bar);
                const double tb = t - b * bar;
                const auto ch = sg.prog[(size_t) b % sg.prog.size()];
                const int root = (sg.key + ch.first) % 12;
                const int third = ch.second == 0 || ch.second == 3 ? 4 : 3;
                std::vector<int> notes { 57 + (root - 57 + 120) % 12, 0, 0 };
                notes[1] = notes[0] + third; notes[2] = notes[0] + 7;
                if (ch.second == 2) notes.push_back (notes[0] + 10);
                if (ch.second == 3) notes.push_back (notes[0] + 11);
                double v = 0.0;
                // pad: sawtooth-like, 8 partials, two voices slightly detuned
                for (int n : notes)
                    for (double det : { -0.004, 0.004 })
                        for (int h = 1; h <= 8; ++h) v += 0.022 * std::sin (twoPi2 * hz (n) * (1.0 + det) * h * t) / h;
                // bass on every beat, an octave up on the 4th
                const int beatIx = (int) (tb / beat);
                const double tq = tb - beatIx * beat;
                const int bm = 36 + (root - 36 + 120) % 12 + (beatIx == 3 ? 12 : 0);
                const double benv = std::exp (-tq / 0.35);
                v += 0.2 * benv * (std::sin (twoPi2 * hz (bm) * t) + (sg.sub ? 0.0 : 0.3 * std::sin (twoPi2 * hz (bm) * 2.0 * t)));
                // melody: a new scale note every half beat, chord tones half the time
                const int half = (int) (t / (beat * 0.5));
                if (half != lastHalf)
                {
                    lastHalf = half;
                    deg = juce::jlimit (0, 13, deg + rnd.nextInt (5) - 2);
                }
                const int mel = 72 + sg.key + (sg.minor ? scaleMin : scaleMaj)[deg % 7] + 12 * (deg / 7) - 12;
                const double tm = t - half * beat * 0.5;
                const double menv = std::min (1.0, tm / 0.02) * std::exp (-tm / 0.5);
                for (int h = 1; h <= 4; ++h) v += 0.05 * menv * std::sin (twoPi2 * hz (mel) * h * t) / h;
                // drums: kick on the beats (a pitched sweep), snare on 2 and 4, hats on eighths
                if (sg.drums > 0.0)
                {
                    const double fk = 50.0 + 90.0 * std::exp (-tq / 0.03);
                    v += sg.drums * 0.5 * std::sin (twoPi2 * fk * tq) * std::exp (-tq / 0.18);
                    if (beatIx == 1 || beatIx == 3) v += sg.drums * 0.3 * (rnd.nextFloat() - 0.5) * 2.0 * std::exp (-tq / 0.08);
                    const double th = std::fmod (tb, beat * 0.5);
                    v += sg.drums * 0.15 * (rnd.nextFloat() - 0.5) * 2.0 * std::exp (-th / 0.03);
                }
                x[i] = (float) std::tanh (v * 1.6) * 0.7f;
            }
            visualhzr::TempoKeyCore c;
            c.prepare (fs);
            for (size_t i = 0; i < x.size(); i += 512)
                c.process (x.data() + i, (int) std::min<size_t> (512, x.size() - i));
            const auto r = c.estimate();
            const bool ok = r.key == sg.key && r.minor == sg.minor;
            char name[160];
            std::snprintf (name, sizeof (name), "key, song-like: %s -> %s (confidence %.2f, tuning %+.0f cents)", sg.name,
                           visualhzr::TempoKeyCore::keyName (r.key, r.minor).toRawUTF8(), r.keyConfidence, r.tuningCents);
            check (name, ok ? 1.0 : 0.0, 1.0, 0.0);
            if (std::abs (sg.a4 - 440.0) > 0.5)
                check ("  tuning measured (cents)", r.tuningCents, 1200.0 * std::log2 (sg.a4 / 440.0), 3.0);
        }
    }

    // CPU: how much of one core the always-on engine needs
    {
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        juce::Random rnd (1);
        std::vector<float> l (512), r (512);
        for (size_t i = 0; i < 512; ++i) { l[i] = rnd.nextFloat() - 0.5f; r[i] = rnd.nextFloat() - 0.5f; }
        const int blocks = (int) (fs * 60.0 / 512.0);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < blocks; ++b) e.process (l.data(), r.data(), 512);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("\nCPU: 60 s of stereo 48 kHz audio processed in %.1f ms  ->  %.3f %% of one core\n", ms, ms / 600.0);
    }

    std::printf ("\n--- readable text in every theme ---\n");
    legibility (false);

    // "seconds of sound", what every verdict waits for: silence and a level under the -70 LUFS gate do not
    // count, a pause does not start it again, a reset does
    {
        std::printf ("\n--- seconds of sound ---\n");
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        auto tone = [&] (double db) { const auto a = db < -200.0 ? 0.0f : dbToGain (db);
                                      return [a, fs, twoPi] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); }; };
        run (e, fs, 5.0, tone (-300.0));
        check ("silence: seconds of sound", e.out.soundSeconds.load(), 0.0, 0.001);
        run (e, fs, 10.0, tone (-23.0));
        check ("after 10 s of sound", e.out.soundSeconds.load(), 10.0, 0.5);
        run (e, fs, 4.0, tone (-300.0));
        run (e, fs, 4.0, tone (-80.0));
        check ("a pause and a level under the gate do not count", e.out.soundSeconds.load(), 10.0, 0.8);
        run (e, fs, 5.0, tone (-23.0));
        check ("it goes on after the pause", e.out.soundSeconds.load(), 15.0, 1.0);
        e.requestReset();
        run (e, fs, 1.0, tone (-300.0));
        check ("a reset starts it again", e.out.soundSeconds.load(), 0.0, 0.5);
    }

    // "Dynamics" (PLR) = peak - loudness of the same stretch: resetting only the true-peak read-out (a double
    // click on it) does not change it
    {
        std::printf ("\n--- dynamics after resetting the peak alone ---\n");
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        auto tone = [&] (double db) { const auto a = dbToGain (db);
                                      return [a, fs, twoPi] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); }; };
        auto dbOf = [] (float v) { return (double) suite::gainToDb (v); };
        run (e, fs, 10.0, tone (-6.0));
        run (e, fs, 1.0, tone (-40.0));
        e.requestTruePeakReset();
        run (e, fs, 3.0, tone (-40.0));
        check ("the read-out starts again (dBTP)", dbOf (e.out.truePeakMax.load()), -40.0, 0.2);
        check ("the programme's peak stays (dBTP)", dbOf (e.out.programmePeak.load()), -6.0, 0.1);
        e.requestReset();
        run (e, fs, 3.0, tone (-40.0));
        check ("a full reset starts both again (dBTP)", dbOf (e.out.programmePeak.load()), -40.0, 0.2);
    }

    // warnings: said only while they are true, however long they had been true before
    {
        std::printf ("\n--- warnings ---\n");
        const float dt = 1000.0f / 60.0f;
        auto secondsSaid = [&] (visualhzr::Sustained& w, double secs, bool live, bool on, bool still)
        {
            int said = 0;
            const int frames = (int) (secs * 60.0);
            for (int i = 0; i < frames; ++i) said += w.update (live, on, still, dt) ? 1 : 0;
            return said / 60.0;
        };
        visualhzr::Sustained loud { 2000.0f, 1000.0f };
        check ("a loud part of 60 s: said after 2 s", secondsSaid (loud, 60.0, true, true, true), 58.0, 0.1);
        check ("then a quiet part: gone at once", secondsSaid (loud, 30.0, true, false, false), 0.0, 0.0);
        loud.reset();
        secondsSaid (loud, 60.0, true, true, true);
        check ("just under the limit: gone within 1 s", secondsSaid (loud, 30.0, true, false, true), 1.0, 0.1);
        loud.reset();
        secondsSaid (loud, 60.0, true, true, true);
        check ("then silence: gone at once", secondsSaid (loud, 30.0, false, true, true), 0.0, 0.0);
        check ("and it has to last again to be said", secondsSaid (loud, 1.9, true, true, true), 0.0, 0.0);
    }

    figuresAndUnits();
    dashboardFigures();
    traffic();
    passing();
    framePacing();
    picturesBehindTheWindow();
    art3d();
    anotherSize();
    anotherTheme();
    fewOrders();
    sceneFaults();
    artAndEditor();
    themeEditor();
    gpuWorlds();
    { bool ok = true; RendererTests::run (ok); if (! ok) ++failures; }
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
