#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

/** The displays the user can put on screen. */
enum class ViewType { scope = 0, xy, spectrum, spectrogram, loudness, waveform, vu, stereometer, art, tempo, count };

inline juce::StringArray viewNames()      { return { "Scope", "X-Y", "Spectrum", "Spectrogram", "Loudness", "Waveform", "VU", "Stereometer", "Art", "BPM & Key" }; }
inline juce::StringArray viewTooltips()
{
    return { "Oscilloscope: the waveform in real time, triggered so it stands still (1)",
             "X-Y / goniometer: stereo image with phosphor afterglow (2)",
             "Spectrum analyser: frequency balance, hover for note + dB (3)",
             "Spectrogram: frequency content over time (4)",
             "Loudness history: momentary + short-term vs your target (5)",
             "Waveform history: the last seconds of audio (6)",
             "Classic VU meter: analog needles with 300 ms ballistics, 0 VU = your reference level (7)",
             "Stereometer: where the sound sits left/right, how wide it is, phase and balance (8)",
             "Art: the theme's living scene, reacting to the music (choose a scene in the theme editor)",
             "BPM & Key: the tempo and the key of what is playing, with how sure it is. Runs only while it is switched on" };
}

//==============================================================================
/** Loudness targets: one click instead of remembering numbers. */
struct TargetPreset { const char* name; float lufs; float ceiling; const char* help; };

inline const std::array<TargetPreset, 8>& targetPresets()
{
    static const std::array<TargetPreset, 8> p {{
        { "Streaming",  -14.0f, -1.0f, "Spotify, YouTube, Tidal, Amazon: -14 LUFS, -1 dBTP" },
        { "Apple",      -16.0f, -1.0f, "Apple Music / Podcasts: -16 LUFS, -1 dBTP" },
        { "Loud master", -9.0f, -1.0f, "Competitive / club master: around -9 LUFS" },
        { "Club",        -7.0f, -0.3f, "DJ / club playback: very loud, -0.3 dBTP" },
        { "EBU R128",   -23.0f, -1.0f, "European broadcast: -23 LUFS, -1 dBTP" },
        { "ATSC A/85",  -24.0f, -2.0f, "US broadcast: -24 LKFS, -2 dBTP" },
        { "Mixing",     -18.0f, -6.0f, "Healthy mix bus with headroom for mastering" },
        { "Custom",     -14.0f, -1.0f, "Your own values (set them in Settings)" },
    }};
    return p;
}

//==============================================================================
/** All per-instance preferences, stored with the DAW project. */
namespace id
{
    #define VHZ_ID(n) inline const juce::Identifier n { #n };
    VHZ_ID (VisualhzrState)
    VHZ_ID (viewA) VHZ_ID (viewB) VHZ_ID (split) VHZ_ID (focus)
    VHZ_ID (target) VHZ_ID (customLufs) VHZ_ID (customCeiling)
    VHZ_ID (slope) VHZ_ID (fftOrder) VHZ_ID (specSmoothing) VHZ_ID (specMode) VHZ_ID (peakHold) VHZ_ID (specFloor)
    VHZ_ID (scopeMs) VHZ_ID (scopeMode)
    VHZ_ID (xyAutoGain) VHZ_ID (xyDots)
    VHZ_ID (vuRef) VHZ_ID (vuFace) VHZ_ID (vuMono) VHZ_ID (stMode) VHZ_ID (sceneAnim) VHZ_ID (tempoOn)
    VHZ_ID (waveSeconds) VHZ_ID (loudMinutes)
    VHZ_ID (autoReset) VHZ_ID (standby) VHZ_ID (smart) VHZ_ID (fps) VHZ_ID (diag) VHZ_ID (source) VHZ_ID (inputDevice)
    VHZ_ID (layouts) VHZ_ID (blocksMask) VHZ_ID (sameLayout)
    VHZ_ID (pages) VHZ_ID (pagesVersion) VHZ_ID (page) VHZ_ID (locked) VHZ_ID (floating)
    VHZ_ID (width) VHZ_ID (height)
    VHZ_ID (miniOpen) VHZ_ID (miniX) VHZ_ID (miniY) VHZ_ID (miniW) VHZ_ID (miniDock)
    #undef VHZ_ID
}

class Settings
{
public:
    Settings() : tree (id::VisualhzrState)   { applyDefaults(); }

    void applyDefaults()
    {
        auto def = [this] (const juce::Identifier& k, juce::var v) { if (! tree.hasProperty (k)) tree.setProperty (k, v, nullptr); };
        def (id::viewA, (int) ViewType::spectrum);
        def (id::viewB, (int) ViewType::xy);
        def (id::split, false);
        def (id::focus, 0);
        def (id::target, 0);
        def (id::customLufs, -14.0f);
        def (id::customCeiling, -1.0f);
        def (id::slope, 4.5f);
        def (id::fftOrder, 13);
        def (id::specSmoothing, 1);
        def (id::specMode, 0);
        def (id::peakHold, true);
        def (id::specFloor, -90.0f);
        def (id::scopeMs, 20.0f);
        def (id::scopeMode, 0);
        def (id::xyAutoGain, true);
        def (id::xyDots, false);
        def (id::vuRef, -18.0f);        // dBFS that reads 0 VU
        def (id::vuFace, 0);            // 0 follows the theme, 1 classic backlit ivory
        def (id::vuMono, false);
        def (id::stMode, 0);            // 0 polar level, 1 polar dots
        def (id::sceneAnim, true);      // the theme's scene also moves behind the panels
        def (id::tempoOn, true);        // the BPM & Key panel analyses while it is open (it can be switched off)
        def (id::waveSeconds, 8.0f);
        def (id::loudMinutes, 1.0f);
        def (id::autoReset, true);
        def (id::standby, true);
        def (id::smart, true);
        def (id::fps, 60);
        def (id::diag, false);
        def (id::source, -1);           // -1 = default for the mode (DAW in a plugin, system audio standalone)
        def (id::layouts, juce::String());
        def (id::blocksMask, 63);
        def (id::sameLayout, false);
        def (id::pages, juce::String());     // free layouts of every page (JSON), empty = defaults
        def (id::page, 0);
        def (id::pagesVersion, 0);          // layout generation of the saved pages (see pages::upgrade)
        def (id::locked, false);
        def (id::floating, juce::String());  // detached panels (JSON)
        def (id::width, 980);
        def (id::height, 620);
        def (id::miniOpen, false);
        def (id::miniX, -1);
        def (id::miniY, -1);
        def (id::miniW, 620);
        def (id::miniDock, 0);
    }

    juce::var get (const juce::Identifier& k) const        { return tree.getProperty (k); }
    void set (const juce::Identifier& k, juce::var v)      { tree.setProperty (k, std::move (v), nullptr); }

    int   getInt   (const juce::Identifier& k) const       { return (int) tree.getProperty (k); }
    float getFloat (const juce::Identifier& k) const       { return (float) tree.getProperty (k); }
    bool  getBool  (const juce::Identifier& k) const       { return (bool) tree.getProperty (k); }

    float targetLufs() const
    {
        const auto t = juce::jlimit (0, (int) targetPresets().size() - 1, getInt (id::target));
        return t == (int) targetPresets().size() - 1 ? getFloat (id::customLufs) : targetPresets()[(size_t) t].lufs;
    }
    float ceiling() const
    {
        const auto t = juce::jlimit (0, (int) targetPresets().size() - 1, getInt (id::target));
        return t == (int) targetPresets().size() - 1 ? getFloat (id::customCeiling) : targetPresets()[(size_t) t].ceiling;
    }
    juce::String targetName() const
    {
        return targetPresets()[(size_t) juce::jlimit (0, (int) targetPresets().size() - 1, getInt (id::target))].name;
    }

    void replaceState (const juce::ValueTree& t)
    {
        if (! t.hasType (id::VisualhzrState)) return;
        tree.copyPropertiesFrom (t, nullptr);
        applyDefaults();
    }

    juce::ValueTree tree;
};

} // namespace visualhzr
