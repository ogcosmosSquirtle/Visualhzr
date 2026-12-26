// Where the pictures of Rust's rover, stones and mesas lie in resources/art/mars.webp, and how they were taken
// (tools/art/bake.cpp writes that file from the description in GpuMars.h; the processor's scene shows them).
#pragma once

namespace suite::mars
{

constexpr float perMetre = 180.0f;              // points of a picture for a metre, where the rover stands
constexpr float heading = 0.52f;                // the way it drives: to the right and a little towards us (radians)
constexpr float eyeAway = 9.0f, eyeTilt = 0.21f;                // how far away it was seen from, and how much from above (rise / run)

struct Shot { int x, y, w, h; float left, top; };               // in the file; metres from the thing's origin on the ground to the picture's corner

constexpr Shot body   { 0, 0, 504, 400, -1.46f, 2.32f };
constexpr Shot shadow { 504, 0, 440, 112, -1.55f, 0.80f };      // (half as fine)
constexpr Shot stone  { 504, 130, 160, 110, -0.40f, 0.42f };    // six: three beside each other, two rows; a metre is 200 points there
constexpr Shot drone  { 1000, 130, 144, 134, -0.40f, 0.72f };
constexpr Shot asleep { 1150, 130, 100, 92, -0.417f, 0.40f };   // (heads, from the neck: 120 points for a metre)
constexpr Shot head   { 0, 400, 100, 92, -0.417f, 0.40f };      // thirteen turns beside each other, three moods below each other: calm, delighted, frowning
constexpr Shot wheel  { 0, 676, 124, 124, -0.344f, 0.344f };    // nine steps through a fifth of a turn, after which it looks the same (from its hub)
constexpr Shot mesa   { 0, 800, 128, 600, -0.853f, 0.10f };     // eight; from the middle of the top, 75 points for the step from band to band
constexpr int width = 1300, height = 1400;
constexpr int stones = 6, turns = 13, moods = 3, wheelSteps = 9, mesas = 8;
constexpr float firstTurn = -0.35f, turnStep = 0.175f;          // how far the head is turned in each (0: ahead; 1.05: to us)
constexpr float headMetre = 120.0f, shadowMetre = 90.0f;
constexpr float mesaStep = 75.0f, stoneMetre = 200.0f;

constexpr float neckX = 0.53f, neckY = 1.90f, neckZ = -0.06f;

/** Where a place on the rover (metres: x ahead, y up, z away from us) is seen: metres right and up of its origin on the ground. */
inline juce::Point<float> seen (float x, float y, float z)
{
    const float c = std::cos (heading), s = std::sin (heading), n = 1.0f / std::sqrt (1.0f + eyeTilt * eyeTilt);
    const float wx = c * x + s * z, wz = c * z - s * x;
    const float along = (wz - eyeTilt * y) * n + eyeAway, up = (y + eyeTilt * wz) * n, k = eyeAway / along;
    return { wx * k, up * k };
}

} // namespace suite::mars
