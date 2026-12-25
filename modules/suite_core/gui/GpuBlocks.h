// Lab Cream's world for the graphics card: the spectrum and its last moments as lacquered blocks on a table, lit by one
// lamp: their shadows fall over each other.  Seen without perspective, exactly as the processor lays the field out
// (`uAt`, `uBand`, `uBack`, `uUp`: where the corner, a band, a moment and the full level lie on the picture), so that
// the scales drawn over it are true for both.
#pragma once
#include "GpuWorld.h"

namespace suite::gpu::shaders
{

static const char* const blocksWorld = R"CODE(
#define uAt uData[8].xy             /* all in heights of the picture, y down */
#define uBand uData[8].zw
#define uBack uData[9].xy
#define uUp uData[9].zw
#define uSizes uData[10]            /* moments; the gap between blocks; how far the paper swallows the old ones; a band's size on the picture */
#define uLamp uData[11].xyz         /* towards the lamp, in bands, levels and moments */
#define uPaper uData[12].xyz
#define uShape uData[13].xyz        /* a block's sides as they would be measured: along the bands, up, along the moments */
/* uTexture0: a level for every band (x) and moment (y; 0 the newest) */
CONSTANT float BANDS = 24.0;

float level (vec2 cell)
{
    if (cell.x < 0.0 || cell.y < 0.0 || cell.x >= BANDS || cell.y >= uSizes.x) return 0.0;
    return max (LOOK (0, (cell + 0.5) / vec2 (BANDS, uSizes.x), 0.0).r, 0.012);
}

struct Hit { float t; int face; vec2 cell; float high; };        // face: 0 nothing, 1 an end, 2 a side along the bands, 3 along the moments, 4 the table

// p, d: band, level, moment
Hit walk (vec3 p, vec3 d, int steps, bool table)
{
    Hit h;
    h.t = 1e4; h.face = 0; h.cell = all2 (-1.0); h.high = 0.0;
    d = vec3 (abs (d.x) < 1e-5 ? 1e-5 : d.x, abs (d.y) < 1e-5 ? 1e-5 : d.y, abs (d.z) < 1e-5 ? 1e-5 : d.z);
    vec2 cell = floor (p.xz), way = sign (d.xz), next = (cell + max (way, all2 (0.0)) - p.xz) / d.xz, along = all2 (1.0) / abs (d.xz);
    float t = 0.0, down = d.y < 0.0 ? -p.y / d.y : 1e4;
    LOOP for (int i = 0; i < steps; ++i)
    {
        float te = min (next.x, next.y);
        if (d.y > 0.0 && p.y + d.y * t > 1.0) break;
        float lvl = level (cell);
        if (lvl > 0.0 && p.y + min (d.y * t, d.y * te) < lvl)
        {
            // the block that stands in this square
            vec3 lo = (vec3 (cell.x + uSizes.y, 0.0, cell.y + uSizes.y) - p) / d, hi = (vec3 (cell.x + 1.0 - uSizes.y, lvl, cell.y + 1.0 - uSizes.y) - p) / d;
            vec3 a = min (lo, hi), b = max (lo, hi);
            float in_ = max (a.x, max (a.y, a.z)), out_ = min (b.x, min (b.y, b.z));
            if (in_ < out_ && out_ > 1e-3 && in_ > -1e-3)
            {
                h.t = in_; h.cell = cell; h.high = lvl;
                h.face = in_ == a.y ? 1 : (in_ == a.x ? 3 : 2);
                return h;
            }
        }
        if (te > down) break;
        if ((way.x > 0.0 && cell.x > BANDS) || (way.x < 0.0 && cell.x < -1.0) || (way.y > 0.0 && cell.y > uSizes.x) || (way.y < 0.0 && cell.y < -1.0)) { if (! table) break; if (down < 1e3) break; }
        if (next.x < next.y) { t = next.x; next.x += along.x; cell.x += way.x; }
        else                 { t = next.y; next.y += along.y; cell.y += way.y; }
    }
    if (table && down < 1e3) { h.t = down; h.face = 4; h.cell = floor (p.xz + d.xz * down); }
    return h;
}

// how much of the lamp's cloth a point sees: a few looks towards different parts of it
float lampSeen (vec3 p, float jitter)
{
    float s = 0.0;
    LOOP for (int i = 0; i < 4; ++i)
    {
        float a = 6.28318 * (float (i) + jitter) / 4.0, r = 0.16 * sqrt ((float (i) + 0.5) / 4.0);
        vec3 d = uLamp + vec3 (cos (a) * r / uShape.x, 0.0, sin (a) * r / uShape.z);
        Hit h = walk (p, d, 22, false);
        s += h.face == 0 ? 0.25 : 0.0;
    }
    return s;
}

vec4 shade (vec2 at)
{
    vec2 s = vec2 (at.x, uRes.y - at.y) / uRes.y - uAt;
    // the one direction that nothing on the picture changes along, away from us
    vec3 d = vec3 (uUp.x * uBack.y - uUp.y * uBack.x, uBack.x * uBand.y - uBack.y * uBand.x, uBand.x * uUp.y - uBand.y * uUp.x);
    d *= d.z < 0.0 ? -1.0 : 1.0;
    d /= max (max (abs (d.x), abs (d.y)), abs (d.z));
    // a point that looks like this one: on the table, then back along it until it is in front of everything
    float det = uBand.x * uBack.y - uBand.y * uBack.x;
    vec3 p;
    if (abs (det) > 1e-5 && abs (d.y) > 0.02) p = vec3 ((s.x * uBack.y - s.y * uBack.x) / det, 0.0, (uBand.x * s.y - uBand.y * s.x) / det);
    else                                      { float e = uBand.x * uUp.y - uBand.y * uUp.x; p = vec3 ((s.x * uUp.y - s.y * uUp.x) / e, (uBand.x * s.y - uBand.y * s.x) / e, 0.0); }
    float over = d.y < -0.02 ? (1.05 - p.y) / d.y : -1e3, before = (-1.0 - p.z) / max (d.z, 1e-3);
    p += d * min (max (over, before), 0.0);

    Hit h = walk (p, d, 60, true);
    vec3 paper = uPaper * (0.80 + 0.45 * smoothstep (1.1, 0.0, length (s + uAt - vec2 (0.42 * uRes.x / uRes.y, 0.30)) / max (1.0, 0.7 * uRes.x / uRes.y)));
    float jitter = hash2 (at + fract (uTime.x) * 37.0);
    if (h.face == 0) return vec4 (paper, 0.0);
    vec3 q = p + d * h.t;
    if (h.face == 4)
    {
        // the table: the paper it is all printed on, with its squares, and the shadows
        vec2 g = abs (fract (q.xz + 0.5) - 0.5), size = all2 (uSizes.w * uRes.y);
        bool on = q.x > -0.01 && q.z > -0.01 && q.x < BANDS + 0.01 && q.z < uSizes.x + 0.01;
        float line_ = on ? max (smoothstep (1.1, 0.2, g.x * size.x), smoothstep (1.1, 0.2, g.y * size.y)) : 0.0;
        float seen = lampSeen (q + vec3 (0.0, 0.002, 0.0), jitter);
        // colours reach the table next to them
        vec2 c0 = floor (q.xz);
        vec3 spill = all3 (0.0);
        LOOP for (int i = 0; i < 4; ++i)
        {
            vec2 c = c0 + (i == 0 ? vec2 (1, 0) : i == 1 ? vec2 (-1, 0) : i == 2 ? vec2 (0, 1) : vec2 (0, -1));
            float l = level (c), dist = length (max (abs (q.xz - c - 0.5) - 0.5, all2 (0.0)));
            spill += heat (l) * l * exp (-dist * 3.0) * 0.05;
        }
        return vec4 (paper * mix (0.34, 1.10, seen) + line_ * 0.022 + spill, 0.0);
    }
    vec2 f = (fract (q.xz) - uSizes.y) / (1.0 - 2.0 * uSizes.y);
    vec3 n = h.face == 1 ? vec3 (0, 1, 0) : (h.face == 3 ? vec3 (-sign (d.x), 0, 0) : vec3 (0, 0, -sign (d.z)));
    // rounded edges: near one the face begins to look the way of its neighbour
    vec3 side = uShape * vec3 (1.0 - 2.0 * uSizes.y, h.high, 1.0 - 2.0 * uSizes.y), mid = vec3 (f.x - 0.5, q.y / h.high - 0.5, f.y - 0.5) * side, rim = 0.5 * side - abs (mid);
    float round_ = min (0.085, 0.3 * min (side.x, side.z));
    n = normalize (n + sign (mid) * smoothstep (all3 (round_), all3 (0.0), rim) * (all3 (1.0) - abs (n)) * 0.9);
    float age = q.z / max (uSizes.x - 1.0, 1.0);
    vec3 lamp = normalize (uLamp * uShape), view = normalize (-d * uShape), base = heat (h.high) * 0.62;
    float seen = dot (n, lamp) > 0.0 ? lampSeen (q + n / uShape * 0.012, jitter) : 0.0;
    float direct = max (dot (n, lamp), 0.0) * seen;
    // what else is lit: the room from above, and the table's paper from below; less of it deep between blocks
    float open = h.face == 1 ? 1.0 : clamp (0.35 + 0.65 * q.y / max (h.high, 0.02), 0.0, 1.0);
    vec3 c = base * (direct * 1.35 + (0.11 + 0.10 * n.y) * open);
    c += base * base * 0.22 * (1.0 - direct) * open;                       // a little light goes through
    // lacquer: the lamp's cloth in it
    vec3 r = reflect (-view, n);
    float mirror = 0.045 + 0.955 * pow (1.0 - max (dot (n, view), 0.0), 5.0);
    c += (smoothstep (0.80, 0.97, dot (r, lamp)) * 2.2 * seen + 0.10) * mirror;
    // the newest row lives: it glows a little, more on the beat
    float now = smoothstep (1.0, 0.9, q.z);
    c += heat (h.high) * now * (0.05 + 0.38 * uSound.w) * h.high * (h.face == 1 ? 1.0 : 0.45);
    c = mix (c, paper, clamp (age, 0.0, 1.0) * uSizes.z);
    return vec4 (c, 0.0);
}
)CODE";

} // namespace suite::gpu::shaders
