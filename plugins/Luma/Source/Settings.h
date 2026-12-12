#pragma once

#include <suite_core/suite_core.h>

namespace luma
{

/** The displays the user can put on screen. */
enum class ViewType { scope = 0, xy, spectrum, spectrogram, loudness, waveform, count };

inline juce::StringArray viewNames()      { return { "Scope", "X-Y", "Spectrum", "Spectro", "Loudness", "Wave" }; }
inline juce::StringArray viewTooltips()
{
    return { "Oscilloscope: the waveform in real time, triggered so it stands still (1)",
             "X-Y / goniometer: stereo image with phosphor afterglow (2)",
             "Spectrum analyser: frequency balance, hover for note + dB (3)",
             "Spectrogram: frequency content over time (4)",
             "Loudness history: momentary + short-term vs your target (5)",
             "Waveform history: the last seconds of audio (6)" };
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
    #define LUMA_ID(n) inline const juce::Identifier n { #n };
    LUMA_ID (LumaState)
    LUMA_ID (viewA) LUMA_ID (viewB) LUMA_ID (split) LUMA_ID (focus)
    LUMA_ID (target) LUMA_ID (customLufs) LUMA_ID (customCeiling)
    LUMA_ID (slope) LUMA_ID (fftOrder) LUMA_ID (specSmoothing) LUMA_ID (specMode) LUMA_ID (peakHold) LUMA_ID (specFloor)
    LUMA_ID (scopeMs) LUMA_ID (scopeMode)
    LUMA_ID (xyAutoGain) LUMA_ID (xyDots)
    LUMA_ID (waveSeconds) LUMA_ID (loudMinutes)
    LUMA_ID (autoReset) LUMA_ID (standby) LUMA_ID (smart) LUMA_ID (fps) LUMA_ID (diag)
    LUMA_ID (width) LUMA_ID (height)
    LUMA_ID (miniOpen) LUMA_ID (miniX) LUMA_ID (miniY) LUMA_ID (miniW) LUMA_ID (miniDock)
    #undef LUMA_ID
}

class Settings
{
public:
    Settings() : tree (id::LumaState)   { applyDefaults(); }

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
        def (id::waveSeconds, 8.0f);
        def (id::loudMinutes, 1.0f);
        def (id::autoReset, true);
        def (id::standby, true);
        def (id::smart, true);
        def (id::fps, 60);
        def (id::diag, false);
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
        if (! t.hasType (id::LumaState)) return;
        tree.copyPropertiesFrom (t, nullptr);
        applyDefaults();
    }

    juce::ValueTree tree;
};

} // namespace luma
