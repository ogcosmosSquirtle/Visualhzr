// Where the pictures of Rust's rover, stones and giants lie in resources/art/mars.webp, and how they were taken
// (tools/art/bake.cpp writes that file from the descriptions in GpuMars.h and giants.h; the processor's scene shows them,
// and the graphics card's the giants); and how the rover's legs stand.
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
constexpr Shot neck   { 0, 800, 88, 528, -0.40f, 0.0f };        // of the giants, eight: the four pieces from the ground up, of two kinds; 110 points for the step from band to band
constexpr Shot giant  { 0, 1328, 130, 176, -0.5909f, 0.50f };   // their heads: six, each turned seven ways, ten beside each other; from the middle of the skull's top
constexpr int width = 1300, height = 2208;
constexpr int stones = 6, turns = 13, moods = 3, wheelSteps = 9;
constexpr int giants = 6, looks = 7, looksInRow = 10, pieces = 4, neckKinds = 2;
constexpr float lookStep = 0.35f;                               // how far a giant's head turns from one picture to the next (the middle one: to us)
constexpr float giantStep = 110.0f;
constexpr std::array<float, giants> chin { 0.80f, 0.82f, 0.86f, 0.74f, 0.87f, 1.03f };          // how far below the top its neck begins, in steps
constexpr std::array<juce::Point<float>, giants> lamp {{ { 0.27f, 0.14f }, { -0.22f, 0.14f }, { 0.16f, 0.22f }, { 0.11f, 0.15f }, { -0.18f, 0.14f }, { -0.15f, 0.17f } }};      // where its aerial stands (right, away)
constexpr float lampUp = 0.35f;
constexpr float firstTurn = -0.35f, turnStep = 0.175f;          // how far the head is turned in each (0: ahead; 1.05: to us)
constexpr float headMetre = 120.0f, shadowMetre = 90.0f;
constexpr float stoneMetre = 200.0f, stoneTop = 0.54f;         // (a stone stands that much of its size out of the sand)

constexpr float neckX = 0.53f, neckY = 1.90f, neckZ = -0.06f;

/** Where a place on the rover (metres: x ahead, y up, z away from us) is seen: metres right and up of its origin on the ground. */
inline juce::Point<float> seen (float x, float y, float z)
{
    const float c = std::cos (heading), s = std::sin (heading), n = 1.0f / std::sqrt (1.0f + eyeTilt * eyeTilt);
    const float wx = c * x + s * z, wz = c * z - s * x;
    const float along = (wz - eyeTilt * y) * n + eyeAway, up = (y + eyeTilt * wz) * n, k = eyeAway / along;
    return { wx * k, up * k };
}

/** One side's legs, seen from that side (metres: x ahead, y up).  A long beam rocks about a pivot on the body; its front end
    is a leg with a knee, its back end carries a short beam with two wheels.  Nothing of it ever changes its length: when the
    wheels climb or the body swings the knee folds and the beams turn, and two springs give way. */
struct Legs
{
    juce::Point<float> pivot, knee, joint, front, middle, back;
    std::array<juce::Point<float>, 2> springTop, springFoot;    // the front one's, the back one's: on the body, on the beam
};
constexpr float wheelR = 0.275f, thigh = 0.6403f, shin = 0.4292f, rearBeam = 0.6041f, axles = 0.70f, saddle = 0.385f, onBeam = 0.75f;

/** Where a place on the body is when it stands `lift` higher, its nose up by `nose` and leaning towards us by `lean` (radians). */
inline juce::Point<float> ridden (float x, float y, float z, float lift, float nose, float lean)
{
    y -= 0.8f;
    const float up = std::cos (lean) * y + std::sin (lean) * z, c = std::cos (nose), s = std::sin (nose);
    return { c * x - s * up, s * x + c * up + 0.8f + lift };
}

/** `feet`: how high the ground is under the wheels, from the front; `side`: -1 ours, +1 the far one. */
inline Legs legs (const std::array<float, 3>& feet, float lift, float nose, float lean, float side)
{
    using P = juce::Point<float>;
    auto on = [&] (float x, float y) { return ridden (x, y, 0.515f * side, lift, nose, lean); };
    Legs l;
    l.pivot = on (0.12f, 0.86f);
    // the front leg: from the pivot to the hub with a knee between them, which points ahead
    l.front = { 0.80f, wheelR + feet[0] };
    const auto to = l.front - l.pivot;
    const float d = juce::jlimit (0.30f, thigh + shin - 0.001f, to.getDistanceFromOrigin());
    const float a = std::atan2 (to.y, to.x) + std::acos (juce::jlimit (-1.0f, 1.0f, (thigh * thigh + d * d - shin * shin) / (2.0f * thigh * d)));
    l.knee = l.pivot + P (std::cos (a), std::sin (a)) * thigh;
    // the two behind: their beam lies as the ground does, and is drawn along by the long one
    const float s = juce::jlimit (-0.6f, 0.6f, (feet[1] - feet[2]) / axles), c = std::sqrt (1.0f - s * s), high = wheelR + 0.5f * (feet[1] + feet[2]) + saddle * c;
    const float drop = juce::jlimit (0.0f, rearBeam * 0.95f, l.pivot.y - high);
    l.joint = { l.pivot.x - std::sqrt (rearBeam * rearBeam - drop * drop), high };
    const P centre = l.joint - P (-s, c) * saddle, half = P (c, s) * (0.5f * axles);
    l.middle = centre + half;
    l.back = centre - half;
    l.springTop = { on (0.42f, 0.985f), on (-0.285f, 0.985f) };
    l.springFoot = { l.pivot + (l.knee - l.pivot) * onBeam, l.pivot + (l.joint - l.pivot) * onBeam };
    return l;
}

/** The stones the wheels climb over: one or none in every two metres of each track, always the same ones.  How far into
    its stretch each lies, and how high it is (0: none). */
struct Bump { float at = 0, high = 0; };
constexpr float stretch = 2.0f;
constexpr int stretches = 2048;                                 // (then its way begins again)
inline Bump bump (int side, int which)
{
    which = ((which % stretches) + stretches) % stretches;
    auto any = [] (juce::uint32 v) { v = (v ^ (v >> 13)) * 0x5bd1e995u; v ^= v >> 15; v *= 0x2c1b3c6du; v ^= v >> 12; return (float) (v & 0xffffu) / 65535.0f; };
    const auto k = (juce::uint32) (which * 2 + side + 17) * 2654435761u;
    if (any (k) < 0.30f) return {};
    return { stretch * (0.15f + 0.70f * any (k + 1u)), 0.045f + 0.070f * any (k + 2u) };
}
/** How high a wheel's hub is lifted by it, `off` metres before or behind its top: the rim rolls over it. */
inline float climbed (float off, float high)
{
    constexpr float round = 0.13f, reach = wheelR + round;
    return high <= 0.0f || std::abs (off) >= reach ? 0.0f : juce::jmax (0.0f, std::sqrt (reach * reach - off * off) + high - reach);
}

} // namespace suite::mars
