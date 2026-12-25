// What all worlds but Night Drive's share (GpuRoadShaders.h explains the language).
// Their numbers come from scene::worldFrame; uTexture0 is the scene's own small picture of heights, uTexture1 unevenness
// that repeats (red: soft, green: ridges, blue: finer, alpha: finest).
#pragma once

namespace suite::gpu::shaders
{

static const char* const worldHead = R"CODE(
#define uRes uData[0].xy            /* this pass, in pixels */
#define uLens uData[1]              /* centre x, horizon, focal length, lean pivot y (all / height, y down) */
#define uSound uData[2]             /* level, low, high, beat */
#define uTime uData[3]              /* seconds, how far we have come, speed, clipping */
#define uBeam uData[4].xyz          /* the theme's colours, as light */
#define uAlt uData[5].xyz
#define uAccent uData[6].xyz
#define uDeep uData[7].xyz
/* 40..45 the 24 bands */
#define uLow uData[46].xyz          /* the meters' colours: quiet, middle, loud */
#define uMid uData[47].xyz
#define uHigh uData[48].xyz

vec3 heat (float v)       { return v < 0.5 ? mix (uLow, uMid, clamp (v, 0.0, 1.0) * 2.0) : mix (uMid, uHigh, clamp (v, 0.0, 1.0) * 2.0 - 1.0); }

float bandAt (int i)      { return uData[40 + i / 4][i % 4]; }
float bandsAt (float m)                     // 0: the lowest .. 1: the highest
{
    float p = clamp (m, 0.0, 1.0) * 22.999;
    int i = int (p);
    return mix (bandAt (i), bandAt (min (i + 1, 23)), fract (p));
}
float pixelAt (float t)   { return t / (uLens.z * uRes.y); }        // a pixel's size at this distance

// where a pixel looks, leaning by `lean` about the horizon's middle: right and up at a distance of 1
vec2 slopeAt (vec2 px, float lean)
{
    vec2 d = px - uLens.xy;
    float cs = cos (-lean), sn = sin (-lean);
    d = vec2 (cs * d.x - sn * d.y, sn * d.x + cs * d.y);
    return vec2 (d.x, -d.y) / uLens.z;
}

float stars (vec2 g)
{
    vec2 id = floor (g);
    float h = hash2 (id);
    vec2 at = vec2 (hash2 (id + 3.1), hash2 (id + 7.7)) * 0.6 + 0.2;
    float twinkle = 0.7 + 0.3 * sin (uTime.x * (1.0 + 3.0 * h) + 40.0 * h);
    return step (0.88, h) * smoothstep (0.15, 0.0, length (fract (g) - at)) * twinkle * (0.12 + 0.88 * pow (hash2 (id + 19.0), 4.0));
}
)CODE";

} // namespace suite::gpu::shaders
