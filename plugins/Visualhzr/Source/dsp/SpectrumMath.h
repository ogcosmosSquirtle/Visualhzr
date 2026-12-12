#pragma once

#include <cmath>

/*
    Exact readings from a Hann-windowed FFT.

    A sine that falls between two FFT bins shows up to 1.42 dB too low on the
    nearest bin (the window's "scalloping").  For a read-out we find the
    local maximum, interpolate its true position between the bins (parabola
    through the dB values) and correct the level with the Hann window's own
    response at that offset - exact for a steady tone.
*/
namespace visualhzr::spectrum
{

/** Hann window magnitude response `d` bins away from a sine's frequency, W(0) = 1. */
inline double hannKernel (double d) noexcept
{
    d = std::abs (d);
    if (d < 1.0e-6) return 1.0;
    if (std::abs (d - 1.0) < 1.0e-6) return 0.5;
    const double x = 3.14159265358979323846 * d;
    return std::abs (std::sin (x) / x / (1.0 - d * d));
}

struct Peak
{
    double bin = 0.0;       // fractional bin of the tone
    double db = -150.0;     // its level (the FFT's calibration: a full-scale sine = 0 dB)
    double prominence = 0.0;
    bool found = false;
};

/** The tone near bin `k`: the highest local maximum within +-`range` bins, refined.
    dbAt (i) returns the level of bin i in dB (untilted). */
template <typename DbAt>
Peak refinePeak (DbAt&& dbAt, int k, int range, int numBins) noexcept
{
    int best = -1;
    double bestDb = -1.0e9;
    for (int i = (k - range < 1 ? 1 : k - range); i <= (k + range > numBins - 2 ? numBins - 2 : k + range); ++i)
    {
        const double v = dbAt (i);
        if (v > bestDb && v >= dbAt (i - 1) && v >= dbAt (i + 1)) { best = i; bestDb = v; }
    }
    if (best < 0) return {};
    const double a = dbAt (best - 1), b = bestDb, c = dbAt (best + 1);
    const double den = a - 2.0 * b + c;
    double d = std::abs (den) > 1.0e-9 ? 0.5 * (a - c) / den : 0.0;
    d = d < -0.5 ? -0.5 : (d > 0.5 ? 0.5 : d);
    Peak p;
    p.bin = (double) best + d;
    p.db = b - 20.0 * std::log10 (hannKernel (d));
    p.prominence = b - (a > c ? c : a);
    p.found = true;
    return p;
}

} // namespace visualhzr::spectrum
