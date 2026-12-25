#pragma once
#include <suite_core/suite_core.h>

namespace visualhzr
{

/**
    Which scenes the graphics card draws in the Art display (3D), remembered on this computer.

    Four themes come with it on; for the other four that have a 3D version it is there to be asked for.  Three things
    keep it from ever being a burden: a card that cannot keep up gives its scene back to the processor on its own (until
    the window is much smaller, or the user asks again); a program that was closed by a driver while the card was
    starting opens the next time with all of it off; and nothing is drawn by a card that no window shows.
*/
struct Art3D
{
    using World = suite::gpu::World;
    static constexpr int numWorlds = (int) World::numWorlds;

    static const char* name (int world)
    {
        static const char* const names[] = { "Night Drive", "Tower Boot", "Hyperdrive", "Fighter Jet", "Carbon", "Lab Cream", "Dusk", "Rust" };
        return names[world];
    }
    static bool byDefault (int world)        { return world < 4; }

    /** The switch for all of it. */
    static bool enabled()                    { return state().enabled; }
    static void enable (bool on)
    {
        auto& s = state();
        s.enabled = on; s.slowPoints = 0.0f;
        s.note.clear();
        store ("art3d", on ? "1" : "0");
        store ("art3dNote", {});
    }

    /** One scene's own choice. */
    static bool chosen (int world)           { const int c = state().choice[(size_t) world]; return c < 0 ? byDefault (world) : c == 1; }
    static void choose (int world, bool on)
    {
        auto& s = state();
        s.choice[(size_t) world] = on == byDefault (world) ? -1 : (on ? 1 : 0);
        s.slowPoints = 0.0f;
        store (key (world), s.choice[(size_t) world] < 0 ? juce::String() : juce::String ((int) on));
    }
    static int numChosen()                   { int n = 0; for (int w = 0; w < numWorlds; ++w) n += chosen (w) ? 1 : 0; return n; }

    /** Whether the card draws this scene in a picture of so many pixels. */
    static bool on (World world, float pixels)
    {
        const auto& s = state();
        return forced || (s.enabled && chosen ((int) world) && ! (s.slowPoints > 0.0f && pixels > s.slowPoints * 0.5f));
    }
    static void tooSlowAt (float pixels)     { state().slowPoints = pixels; }
    static bool isTooSlowAt (float pixels)   { const auto& s = state(); return s.slowPoints > 0.0f && pixels > s.slowPoints * 0.5f; }
    /** Why it was switched off without anybody asking for that; else empty. */
    static juce::String note()               { return state().note; }

    /** Held while a card starts and draws its first pictures: what a driver crash leaves behind is found the next time. */
    struct Starting
    {
        Starting()
        {
            if (++count() != 1) return;
            mark().getParentDirectory().createDirectory();          // (the very first start on a computer: no folder yet)
            mark().replaceWithText (juce::String (suite::gpu::thisProcess()));
        }
        ~Starting()                          { if (--count() == 0) mark().deleteFile(); }
        JUCE_DECLARE_NON_COPYABLE (Starting)
    private:
        static int& count()                  { static int n = 0; return n; }
    };

    static inline bool forced = false;       // tools: every scene that has a 3D version

private:
    struct State
    {
        bool enabled = true;
        std::array<int, (size_t) numWorlds> choice {};      // -1: as it comes, 0 off, 1 on
        float slowPoints = 0.0f;                            // a picture this large was too much for the card (this session)
        juce::String note;
    };
    static State& state()
    {
        JUCE_ASSERT_MESSAGE_THREAD
        static State s = load();
        return s;
    }
    static State load()
    {
        State s;
        juce::SharedResourcePointer<suite::ThemeManager> m;
        auto& kept = m->getSuiteSettings();
        s.enabled = kept.getValue ("art3d", "1") != "0";
        s.note = kept.getValue ("art3dNote");
        for (int w = 0; w < numWorlds; ++w) { const auto v = kept.getValue (key (w)); s.choice[(size_t) w] = v.isEmpty() ? -1 : (v == "1" ? 1 : 0); }
        if (const auto left = mark(); left.existsAsFile())
        {
            const auto who = left.loadFileAsString().trim().getLargeIntValue();
            if (! suite::gpu::processRuns (who))            // (else another program with the plugin is starting its card right now)
            {
                left.deleteFile();
                s.enabled = false;
                s.note = "The program closed while the graphics card was starting";
                store ("art3d", "0");
                store ("art3dNote", s.note);
            }
        }
        return s;
    }
    static juce::String key (int world)      { static const char* const keys[] = { "road", "towers", "hyperdrive", "fighter", "turbine", "blocks", "tunnel", "reactor" }; return juce::String ("art3d.") + keys[world]; }
    static juce::File mark()                 { juce::SharedResourcePointer<suite::ThemeManager> m; return m->getSuiteSettings().getFile().getSiblingFile ("graphics-card.starting"); }
    static void store (const juce::String& k, const juce::String& v)
    {
        juce::SharedResourcePointer<suite::ThemeManager> m;
        auto& kept = m->getSuiteSettings();
        if (v.isEmpty()) kept.removeValue (k); else kept.setValue (k, v);
        kept.saveIfNeeded();
    }
};

} // namespace visualhzr
