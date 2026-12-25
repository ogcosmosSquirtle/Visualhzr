#pragma once

#include "../PluginProcessor.h"

namespace visualhzr
{

/** When a meter may skip pictures: the sound stopped a while ago and everything has fallen to its place. */
struct Rest
{
    bool skips (const VisualAnalyzer& an, const Settings& s, double nowMs) noexcept
    {
        if (! an.isStandby() || ! s.getBool (id::standby)) { silentSinceMs = -1.0; return false; }
        if (silentSinceMs < 0.0) silentSinceMs = nowMs;
        if (nowMs - silentSinceMs < 2500.0) return false;       // (needles and bars are still falling)
        if (nowMs - lastMs < 95.0) return true;
        lastMs = nowMs;
        return false;
    }
    double silentSinceMs = -1.0, lastMs = 0.0;
};

} // namespace visualhzr
