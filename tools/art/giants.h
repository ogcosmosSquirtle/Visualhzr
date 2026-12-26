// The giants on Rust's horizon: old machines, buried up to their heads in the sand.  Each hears one band and stretches its
// neck as far as that band is loud.  Our own models, described as distances: x to the right, y up, z away from us; one is
// the step from giant to giant.  Heads: the top of the skull at y = 0, the face towards us.  Necks: four pieces that slide
// out of one another, each with its collar at the top, at y = 0.
#pragma once

static const char* const giants = R"CODE(
// what a surface is: 20 painted plate, 21 bare iron, 22 plate painted ochre, 23 a lit eye, 24 a ring of polished steel, 25 a lamp, 26 black inside
float plate (vec2 p, vec2 b, float r)   { vec2 q = abs (p) - b + r; return length (max (q, all2 (0.0))) + min (max (q.x, q.y), 0.0) - r; }
float drum (vec3 p, float R, float h, float r)              // a cylinder standing up
{
    vec2 q = vec2 (length (p.xz) - R, abs (p.y) - h) + r;
    return min (max (q.x, q.y), 0.0) + length (max (q, all2 (0.0))) - r;
}
float ringZ (vec3 p, float R, float r)                      // a ring that looks at us
{
    return length (vec2 (length (p.xy) - R, p.z)) - r;
}
float lens (vec3 p, float R, float out_)                    // glass, bulging out by `out_`
{
    float S = (R * R + out_ * out_) / (2.0 * out_);
    return max (length (p - vec3 (0.0, 0.0, S - out_)) - S, p.z);
}
float boltsAround (vec3 p, float R, float n, float size)    // on a circle that looks at us
{
    float a = atan (p.y, p.x), k = 6.2831853 / n;
    a = a - k * floor (a / k + 0.5);
    float l = length (p.xy);
    return length (vec3 (l * cos (a) - R, l * sin (a), p.z)) - size;
}
vec2 mast (vec3 p, vec3 foot, float tall, vec2 best)        // its aerial, with a lamp on top
{
    best = nearer (best, rod_ (p, foot, foot + vec3 (0.0, tall, 0.0), 0.011), 21.0);
    best = nearer (best, rod_ (p, foot, foot + vec3 (0.0, 0.10, 0.0), 0.022), 21.0);
    return nearer (best, length (p - foot - vec3 (0.0, tall, 0.0)) - 0.026, 25.0);
}

vec2 watcher (vec3 p, vec2 best)                            // the rover's great-grandfather
{
    float skull = box (p - vec3 (0.0, -0.40, 0.03), vec3 (0.345, 0.335, 0.265), 0.075);
    skull = max (skull, -box (p - vec3 (0.0, -0.375, -0.27), vec3 (0.285, 0.195, 0.045), 0.03));
    skull += 0.007 * smoothstep (0.014, 0.004, min (abs (p.y + 0.62), abs (abs (p.x) - 0.17) + step (-0.62, p.y)));
    best = nearer (best, skull, 20.0);
    best = nearer (best, box (p - vec3 (0.0, -0.375, -0.225), vec3 (0.285, 0.195, 0.02), 0.01), 26.0);
    vec3 e = p - vec3 (-0.115, -0.375, -0.255);
    best = nearer (best, ringZ (e, 0.135, 0.030), 24.0);
    best = nearer (best, lens (e, 0.122, 0.055), 23.0);
    e = p - vec3 (0.165, -0.345, -0.255);
    best = nearer (best, ringZ (e, 0.080, 0.022), 24.0);
    best = nearer (best, lens (e, 0.070, 0.030), 23.0);
    best = nearer (best, box (p - vec3 (0.165, -0.505, -0.250), vec3 (0.075, 0.012, 0.015), 0.006), 21.0);
    vec3 b = p - vec3 (0.0, -0.150, -0.305);
    b.xy = turned (b.xy, 0.07);
    best = nearer (best, box (b, vec3 (0.345, 0.030, 0.090), 0.016), 22.0);
    best = nearer (best, box (p - vec3 (0.0, -0.035, 0.05), vec3 (0.245, 0.035, 0.175), 0.018), 21.0);
    vec3 s = vec3 (abs (p.x), p.y, p.z);
    best = nearer (best, disc ((s - vec3 (0.385, -0.40, 0.06)).zyx, 0.135, 0.045, 0.02), 21.0);
    best = nearer (best, disc ((s - vec3 (0.425, -0.40, 0.06)).zyx, 0.070, 0.022, 0.01), 22.0);
    best = nearer (best, box (p - vec3 (0.0, -0.800, 0.03), vec3 (0.215, 0.085, 0.175), 0.03), 21.0);
    return mast (p, vec3 (0.27, -0.09, 0.14), 0.42, best);
}

vec2 cyclops (vec3 p, vec2 best)
{
    vec3 c = p - vec3 (0.0, -0.43, 0.0);
    float dome = (length (c * vec3 (1.0, 0.95, 1.0)) - 0.375) * 0.95;
    dome = max (dome, -p.y - 0.72);
    dome += 0.008 * smoothstep (0.016, 0.004, min (abs (p.y + 0.24), abs (abs (p.x) - 0.235)));
    dome = max (dome, -(length (p.xy + vec2 (0.0, 0.415)) - 0.235 + 3.0 * step (0.0, p.z)));
    best = nearer (best, dome, 20.0);
    best = nearer (best, length (c - vec3 (0.0, 0.0, 0.03)) - 0.335, 26.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.655, 0.0), 0.360, 0.050, 0.02), 21.0);
    vec3 e = p - vec3 (0.0, -0.415, -0.320);
    best = nearer (best, ringZ (e, 0.222, 0.045), 21.0);
    best = nearer (best, boltsAround (e - vec3 (0.0, 0.0, -0.040), 0.222, 10.0, 0.018), 24.0);
    best = nearer (best, ringZ (e - vec3 (0.0, 0.0, 0.010), 0.150, 0.018), 24.0);
    best = nearer (best, lens (e - vec3 (0.0, 0.0, 0.015), 0.145, 0.075), 23.0);
    // half a lid
    float lid = max (max (length (e - vec3 (0.0, 0.0, 0.10)) - 0.232, 0.205 - length (e - vec3 (0.0, 0.0, 0.10))), 0.075 - e.y + 0.16 * e.x);
    best = nearer (best, lid * 0.9, 22.0);
    // a crest from the brow to the neck
    float crest = max (abs (p.x) - 0.036, max (length (c.yz * vec2 (0.95, 1.0)) - 0.4085, -(c.y - 0.12)));
    best = nearer (best, crest, 22.0);
    vec3 s = vec3 (abs (p.x), p.y, p.z);
    best = nearer (best, rod_ (s, vec3 (0.355, -0.52, 0.06), vec3 (0.405, -0.36, 0.10), 0.045), 21.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.800, 0.0), 0.250, 0.10, 0.03), 21.0);
    return mast (p, vec3 (-0.22, -0.16, 0.14), 0.50, best);
}

vec2 knight (vec3 p, vec2 best)
{
    float R = 0.345 - 0.035 * smoothstep (-0.55, -0.05, p.y), l = length (p.xz * vec2 (1.0, 0.94));
    vec2 q = vec2 (l - R, abs (p.y + 0.42) - 0.375) + 0.05;
    float helm = min (max (q.x, q.y), 0.0) + length (max (q, all2 (0.0))) - 0.05;
    float front = step (p.z, 0.0);
    // the slot it sees through, and the one it breathes through
    float slot = plate (p.xy + vec2 (0.0, 0.345), vec2 (0.285, 0.050), 0.03), breath = plate (p.xy + vec2 (0.0, 0.58), vec2 (0.032, 0.20), 0.015);
    float cut = min (slot, breath) + 3.0 * (1.0 - front);
    helm = max (helm, -max (cut, -(l - 0.27)));
    helm += 0.007 * smoothstep (0.013, 0.004, min (abs (p.y + 0.20), abs (abs (p.x) - 0.10) + step (-0.42, p.y)));
    best = nearer (best, helm * 0.95, 20.0);
    best = nearer (best, length (p.xz) - 0.268 + 4.0 * step (0.38, abs (p.y + 0.42)), 26.0);
    // light moves behind the slot: two eyes close together
    vec3 e = vec3 (abs (p.x) - 0.105, p.y + 0.345, p.z + 0.262);
    best = nearer (best, box (e, vec3 (0.066, 0.028, 0.022), 0.018), 23.0);
    // a brow, and a keel over the top
    vec3 b = vec3 (abs (p.x), p.y, p.z);
    float brow = max (max (abs (p.y + 0.265 - 0.12 * (0.30 - b.x)) - 0.028, l - 0.375), 0.30 - l) + 3.0 * step (0.06, p.z);
    best = nearer (best, brow * 0.9, 22.0);
    best = nearer (best, box (p - vec3 (0.0, -0.045, 0.0), vec3 (0.045, 0.045, 0.235), 0.02), 21.0);
    // two horns
    best = nearer (best, rod_ (b, vec3 (0.33, -0.30, 0.03), vec3 (0.415, -0.20, 0.04), 0.050), 21.0);
    best = nearer (best, rod_ (b, vec3 (0.415, -0.20, 0.04), vec3 (0.430, 0.030, 0.05), 0.028), 24.0);
    // holes it breathes through, on its cheeks
    vec3 h = vec3 (b.x - 0.165, p.y + 0.60, p.z);
    h.y = h.y - 0.075 * clamp (floor (h.y / 0.075 + 0.5), -1.0, 1.0);
    if (length (h.xy) < 0.022 && front > 0.5) best.y = 26.0;
    best = nearer (best, drum (p - vec3 (0.0, -0.84, 0.0), 0.245, 0.08, 0.03), 21.0);
    return mast (p, vec3 (0.16, -0.10, 0.22), 0.46, best);
}

vec2 binoculars (vec3 p, vec2 best)
{
    vec3 s = vec3 (abs (p.x) - 0.198, p.y + 0.385, p.z);
    float tube = disc (s - vec3 (0.0, 0.0, 0.02), 0.205, 0.265, 0.03);
    tube += 0.007 * smoothstep (0.014, 0.004, abs (s.z - 0.10));
    tube = max (tube, -disc (s - vec3 (0.0, 0.0, -0.26), 0.165, 0.045, 0.01));
    best = nearer (best, tube, 20.0);
    best = nearer (best, disc (s - vec3 (0.0, 0.0, 0.05), 0.220, 0.035, 0.012), 21.0);
    best = nearer (best, ringZ (s - vec3 (0.0, 0.0, -0.215), 0.145, 0.022), 24.0);
    best = nearer (best, lens (s - vec3 (0.0, 0.0, -0.195), 0.140, 0.045), 23.0);
    // shutters over them, one hangs lower than the other
    float tip = p.x < 0.0 ? 0.030 : 0.075;
    vec3 h = s - vec3 (0.0, 0.0, -0.305);
    float shut = max (max (abs (length (s.xy) - 0.212) - 0.013, tip - s.y + (p.x < 0.0 ? 0.30 : -0.25) * s.x), abs (h.z + 0.005) - 0.085);
    best = nearer (best, shut * 0.9, 22.0);
    // what holds them together
    best = nearer (best, box (p - vec3 (0.0, -0.36, 0.08), vec3 (0.10, 0.20, 0.16), 0.03), 21.0);
    best = nearer (best, box (p - vec3 (0.0, -0.075, 0.06), vec3 (0.155, 0.075, 0.150), 0.03), 21.0);
    best = nearer (best, box (p - vec3 (0.0, -0.045, -0.085), vec3 (0.085, 0.030, 0.012), 0.008), 22.0);
    best = nearer (best, box (p - vec3 (0.0, -0.680, 0.06), vec3 (0.165, 0.130, 0.150), 0.04), 21.0);
    best = nearer (best, rod_ (vec3 (abs (p.x), p.yz), vec3 (0.10, -0.78, -0.06), vec3 (0.22, -0.56, -0.02), 0.022), 24.0);
    return mast (p, vec3 (0.11, -0.05, 0.15), 0.42, best);
}

vec2 diver (vec3 p, vec2 best)
{
    vec3 c = p - vec3 (0.0, -0.445, 0.0);
    float globe = length (c) - 0.365;
    globe += 0.008 * smoothstep (0.016, 0.004, min (abs (c.y - 0.205), abs (c.x) + step (0.12, c.y * -1.0) + step (c.y, 0.20)));
    best = nearer (best, globe, 20.0);
    // three windows
    for (int i = -1; i < 2; ++i)
    {
        vec3 e = c;
        e.xz = turned (e.xz, float (i) * -1.02);
        if (i != 0) e.y += 0.02;
        float R = i == 0 ? 0.150 : 0.105, z = i == 0 ? -0.345 : -0.362;
        e.z -= z;
        best = nearer (best, max (disc (e, R + 0.038, 0.035, 0.012), R - length (e.xy)), 21.0);
        best = nearer (best, boltsAround (e - vec3 (0.0, 0.0, -0.036), R + 0.020, i == 0 ? 8.0 : 6.0, 0.013), 24.0);
        best = nearer (best, lens (e - vec3 (0.0, 0.0, 0.010), R, 0.030), 23.0);
        if (i == 0) best = nearer (best, min (box (e - vec3 (0.0, 0.0, -0.030), vec3 (0.010, R, 0.008), 0.004), box (e - vec3 (0.0, 0.0, -0.030), vec3 (R, 0.010, 0.008), 0.004)), 21.0);
    }
    // a valve on top, a pipe over the shoulder, a grille for a mouth
    best = nearer (best, drum (p - vec3 (0.0, -0.065, 0.0), 0.155, 0.045, 0.02), 21.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.018, 0.0), 0.135, 0.018, 0.008), 22.0);
    vec3 m = c - vec3 (0.0, -0.265, -0.215);
    m.yz = turned (m.yz, -0.75);
    float bars = abs (fract (m.x * 16.0) - 0.5) / 16.0;
    best = nearer (best, box (m, vec3 (0.125, 0.045, 0.05), 0.02) + 0.010 * smoothstep (0.012, 0.018, bars), 21.0);
    best = nearer (best, rod_ (p, vec3 (0.27, -0.24, 0.16), vec3 (0.405, -0.42, 0.12), 0.045), 21.0);
    best = nearer (best, rod_ (p, vec3 (0.405, -0.42, 0.12), vec3 (0.395, -0.86, 0.10), 0.045), 21.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.80, 0.0), 0.300, 0.040, 0.02), 22.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.88, 0.0), 0.260, 0.06, 0.02), 21.0);
    return mast (p, vec3 (-0.18, -0.16, 0.14), 0.50, best);
}

vec2 elder (vec3 p, vec2 best)                              // a long face, as those on another island
{
    float w = 0.245 + 0.035 * smoothstep (-0.15, -0.75, p.y) + 0.020 * smoothstep (-0.45, -0.25, p.y);
    float head = box (p - vec3 (0.0, -0.53, 0.05), vec3 (w, 0.52, 0.245), 0.085);
    // hollows for the eyes, under a heavy brow
    vec3 s = vec3 (abs (p.x), p.y, p.z);
    head = max (head, -(length ((s - vec3 (0.135, -0.385, -0.225)) * vec3 (1.0, 1.35, 0.9)) - 0.110));
    head += 0.007 * smoothstep (0.013, 0.004, min (abs (p.y + 0.15), abs (p.y + 0.93)));
    best = nearer (best, head * 0.85, 20.0);
    best = nearer (best, box (p - vec3 (0.0, -0.265, -0.205), vec3 (0.275, 0.045, 0.080), 0.035), 21.0);
    // a nose
    float along = clamp ((-0.30 - p.y) / 0.36, 0.0, 1.0);
    float nose = max (box (p - vec3 (0.0, -0.480, -0.215), vec3 (0.045 + 0.035 * along, 0.185, 0.035 + 0.075 * along), 0.03), -p.y - 0.670);
    best = nearer (best, nose * 0.8, 20.0);
    // a mouth that has seen worse; a chin
    best = nearer (best, box (p - vec3 (0.0, -0.785, -0.205), vec3 (0.135, 0.016, 0.022), 0.008), 26.0);
    best = nearer (best, box (p - vec3 (0.0, -0.830, -0.200), vec3 (0.125, 0.024, 0.030), 0.018), 21.0);
    // its eyes: narrow, bright
    best = nearer (best, box (s - vec3 (0.135, -0.385, -0.140), vec3 (0.068, 0.026, 0.03), 0.02), 23.0);
    // long ears
    best = nearer (best, box (s - vec3 (0.305, -0.50, 0.07), vec3 (0.035, 0.235, 0.080), 0.025), 21.0);
    best = nearer (best, disc ((s - vec3 (0.345, -0.62, 0.07)).zyx, 0.050, 0.016, 0.008), 22.0);
    best = nearer (best, box (p - vec3 (0.0, -0.030, 0.05), vec3 (0.200, 0.030, 0.190), 0.02), 22.0);
    best = nearer (best, box (p - vec3 (0.0, -1.06, 0.05), vec3 (0.22, 0.06, 0.18), 0.03), 21.0);
    return mast (p, vec3 (-0.15, -0.06, 0.17), 0.42, best);
}

vec2 giantHead (vec3 p, float which)
{
    vec2 best = vec2 (100.0, 0.0);
    if (which < 0.5) return watcher (p, best);
    if (which < 1.5) return cyclops (p, best);
    if (which < 2.5) return knight (p, best);
    if (which < 3.5) return binoculars (p, best);
    if (which < 4.5) return diver (p, best);
    return elder (p, best);
}

// a piece of a neck: 0 the lowest and widest .. 3 the uppermost; two kinds (a smooth one with a ladder, a ribbed one)
vec2 giantNeck (vec3 p, float which)
{
    float k = mod (which, 4.0), kind = floor (which / 4.0), R = 0.232 - 0.030 * k;
    vec2 best = vec2 (100.0, 0.0);
    float l = length (p.xz), down = -p.y;
    float seam = down / 0.62 - 0.35, s = abs (seam - floor (seam + 0.5)) * 0.62;
    float tube = l - R + 0.008 * smoothstep (0.014, 0.004, s);
    if (kind > 0.5) { tube += 0.016 * (0.5 + 0.5 * cos (p.y * 62.0)); }                     // (a bellows)
    tube = max (tube, p.y + 0.10);
    best = nearer (best, tube * 0.9, 20.5);
    // bands with bolts at the seams
    float band = max (l - R - 0.014, s - 0.030 + 4.0 * step (0.28, 0.35 - seam));
    best = nearer (best, max (band, p.y + 0.2) * 0.9, 21.0);
    // the collar that holds the next one
    best = nearer (best, drum (p - vec3 (0.0, -0.085, 0.0), R + 0.045, 0.085, 0.018), 22.5);
    best = nearer (best, drum (p - vec3 (0.0, -0.198, 0.0), R + 0.026, 0.026, 0.01), 21.0);
    float a = atan (p.z, p.x), n = 6.2831853 / 14.0; a -= n * floor (a / n + 0.5);
    best = nearer (best, length (vec3 (l * cos (a) - R - 0.045, p.y + 0.085, l * sin (a))) - 0.018, 24.0);
    // on one kind a ladder, on the other a hose
    if (kind < 0.5)
    {
        vec3 q = vec3 (abs (p.x + 0.05) - 0.052, p.y, p.z + R + 0.030);
        float rails = max (length (q.xz) - 0.011, p.y + 0.23), y = p.y - 0.115 * floor (p.y / 0.115 + 0.5);
        best = nearer (best, rails, 21.0);
        best = nearer (best, max (max (length (vec2 (y, q.z)) - 0.010, abs (p.x + 0.05) - 0.052), p.y + 0.23), 21.0);
    }
    else
    {
        float x = 0.10 + 0.045 * sin (p.y * 2.3 + k), z = -sqrt (max (R * R - x * x, 0.0)) - 0.024;
        best = nearer (best, max (length (vec2 (p.x - x, p.z - z)) - 0.036 + 0.006 * sin (p.y * 130.0), p.y + 0.23) * 0.8, 21.0);
    }
    return best;
}

// what of them the sand leaves free: shoulders round the hole their neck comes out of (three kinds), and the sand that has
// blown up against them.  The hole's rim is at y = 0; from a little above
float dunes (vec3 p, float which)
{
    float r = length (p.xz * vec2 (0.80, 1.0)), up = -0.40 + 0.235 * exp (-r * r * 6.0) + 0.05 * (rough3 (vec3 (p.x * 3.0 + which * 5.0, 0.0, p.z * 3.0)) - 0.5) + 0.012 * sin ((p.x * 0.8 + p.z) * 34.0 + 5.0 * rough3 (p * 2.0));
    up += 0.12 * smoothstep (0.20, 0.65, p.x + 0.12 * which) * exp (-pow (p.z + 0.25, 2.0) * 9.0);            // (more of it on the side away from the wind)
    return (p.y - up) * 0.75;
}
vec2 shoulders (vec3 p, float which)
{
    vec2 best = vec2 (100.0, 0.0);
    vec3 s = vec3 (abs (p.x), p.yz);
    // the ring the neck slides in
    best = nearer (best, max (drum (p - vec3 (0.0, -0.045, 0.0), 0.405, 0.045, 0.02), 0.325 - length (p.xz)), 22.5);
    best = nearer (best, max (drum (p - vec3 (0.0, -0.115, 0.0), 0.375, 0.035, 0.01), 0.300 - length (p.xz)), 21.0);
    best = nearer (best, drum (p - vec3 (0.0, -0.10, 0.0), 0.325, 0.02, 0.005), 26.0);
    if (which < 0.5)
    {
        // round shoulders in plates
        vec3 c = p - vec3 (0.0, -0.50, 0.02);
        float back_ = (length (c * vec3 (0.80, 1.0, 1.0)) - 0.42);
        back_ += 0.010 * smoothstep (0.016, 0.004, min (abs (abs (c.x) - 0.20), abs (c.y - 0.20)));
        best = nearer (best, back_ * 0.8, 20.0);
        best = nearer (best, length (s - vec3 (0.43, -0.33, -0.02)) - 0.165, 20.0);
        best = nearer (best, disc ((s - vec3 (0.50, -0.30, -0.10)).zyx, 0.075, 0.09, 0.02), 21.0);
    }
    else if (which < 1.5)
    {
        // square ones, with bolts and a hatch
        float slab = box (p - vec3 (0.0, -0.345, 0.0), vec3 (0.50, 0.185, 0.33), 0.06);
        slab += 0.010 * smoothstep (0.016, 0.004, min (abs (abs (p.x) - 0.27), abs (p.y + 0.30)));
        best = nearer (best, slab, 20.0);
        best = nearer (best, length (vec3 (s.x - 0.40, p.y + 0.235, p.z + 0.325)) - 0.024, 24.0);
        best = nearer (best, box (p - vec3 (0.0, -0.265, -0.335), vec3 (0.13, 0.055, 0.015), 0.01), 22.0);
        best = nearer (best, rod_ (s, vec3 (0.49, -0.25, -0.05), vec3 (0.56, -0.44, -0.08), 0.045), 21.0);
    }
    else
    {
        // a cape of ribs, and hoses that go down into the sand
        vec3 c = p - vec3 (0.0, -0.48, 0.0);
        float cape = length (c * vec3 (0.86, 1.0, 1.0)) - 0.40, a = atan (c.x, -c.z) * 9.0 / 3.14159;
        cape += 0.016 * smoothstep (0.30, 0.08, abs (a - floor (a + 0.5)));
        best = nearer (best, cape * 0.8, 20.0);
        for (int i = -1; i < 2; i += 2)
        {
            float x = 0.30 * float (i);
            best = nearer (best, rod_ (p, vec3 (x, -0.10, -0.22), vec3 (x * 1.55, -0.24, -0.33), 0.036), 21.0);
            best = nearer (best, rod_ (p, vec3 (x * 1.55, -0.24, -0.33), vec3 (x * 1.75, -0.46, -0.36), 0.036), 21.0);
        }
    }
    return nearer (best, dunes (p, which), 30.0);
}

// the two that hold the portal of the graphics card's version open: buried to the waist, as high as one from the sand to the
// crown.  In parts, each about the joint it turns on; they face us, and are turned when their pictures are taken
vec2 keeperBody (vec3 p)                                    // the waist's middle on the sand at the origin
{
    vec2 best = vec2 (100.0, 0.0);
    vec3 s = vec3 (abs (p.x), p.yz);
    float ring = 0.5 + 0.5 * cos (p.y * 105.0);
    best = nearer (best, (drum (p - vec3 (0.0, 0.06, 0.02), 0.150, 0.20, 0.02) - 0.012 * ring) * 0.7, 21.0);
    best = nearer (best, drum (p - vec3 (0.0, 0.215, 0.02), 0.200, 0.028, 0.012), 22.5);
    // the chest: broad above, cut below
    vec3 c = p - vec3 (0.0, 0.445, 0.0);
    float chest = box (c, vec3 (0.285, 0.205, 0.185), 0.075);
    chest = max (chest, dot (vec2 (s.x, -c.y), vec2 (0.80, 0.60)) - 0.285);
    chest = max (chest, dot (vec2 (-c.z, -c.y), vec2 (0.86, 0.51)) - 0.205);
    chest += 0.006 * smoothstep (0.009, 0.002, min (abs (s.x - 0.165), abs (c.y + 0.045)));
    best = nearer (best, chest, 20.0);
    best = nearer (best, box (c - vec3 (0.0, 0.055, -0.180), vec3 (0.125, 0.105, 0.020), 0.015), 21.0);
    best = nearer (best, box (c - vec3 (0.0, 0.055, -0.196), vec3 (0.036, 0.090, 0.010), 0.006), 26.0);         // (where the lamps of its channel are)
    best = nearer (best, length (vec3 (s.x - 0.100, abs (c.y - 0.055) - 0.080, p.z + 0.200)) - 0.0095, 24.0);
    best = nearer (best, box (vec3 (s.x - 0.215, c.y - 0.03, p.z + 0.180), vec3 (0.030, 0.070, 0.014), 0.008), 26.0);     // vents
    for (int i = 0; i < 4; ++i) best = nearer (best, box (vec3 (s.x - 0.215, c.y + 0.025 - 0.036 * float (i), p.z + 0.192), vec3 (0.034, 0.006, 0.012), 0.004), 21.0);
    // the shoulders under heavy caps
    best = nearer (best, length (s - vec3 (0.340, 0.575, 0.0)) - 0.098, 21.0);
    vec3 k = s - vec3 (0.345, 0.590, 0.0);
    float cap = max (max (abs (length (k * vec3 (1.0, 1.0, 0.95)) - 0.142) - 0.014, -k.y - 0.012 + 0.35 * -k.x), -k.x - 0.115);
    best = nearer (best, cap * 0.9, 22.0);
    best = nearer (best, length (vec3 (k.x - 0.07, k.y - 0.115, abs (k.z) - 0.05)) - 0.013, 24.0);
    // collar, pipes behind, hoses to the waist
    best = nearer (best, drum (p - vec3 (0.0, 0.660, 0.0), 0.135, 0.030, 0.012), 21.0);
    best = nearer (best, rod_ (s, vec3 (0.145, 0.50, 0.19), vec3 (0.165, 0.86, 0.23), 0.036), 21.0);
    best = nearer (best, drum (s - vec3 (0.166, 0.875, 0.231), 0.046, 0.022, 0.008), 22.0);
    best = nearer (best, rod_ (s, vec3 (0.150, 0.300, -0.10), vec3 (0.185, 0.180, -0.10), 0.022), 21.0);
    return nearer (best, rod_ (s, vec3 (0.185, 0.180, -0.10), vec3 (0.120, 0.050, -0.11), 0.022), 21.0);
}
vec2 keeperArm (vec3 p)                                     // from the shoulder at the origin to the elbow at (0.50, 0)
{
    vec2 best = vec2 (100.0, 0.0);
    best = nearer (best, length (p) - 0.080, 21.0);
    best = nearer (best, rod_ (p, all3 (0.0), vec3 (0.50, 0.0, 0.0), 0.040), 21.0);
    float plate_ = box (p - vec3 (0.245, 0.012, 0.0), vec3 (0.140, 0.066, 0.066), 0.030);
    plate_ += 0.005 * smoothstep (0.008, 0.002, min (abs (p.x - 0.20), abs (p.x - 0.31)));
    best = nearer (best, plate_, 20.0);
    best = nearer (best, rod_ (p, vec3 (0.06, -0.075, 0.0), vec3 (0.44, -0.062, 0.0), 0.017), 24.0);
    best = nearer (best, rod_ (p, vec3 (0.06, -0.075, 0.0), vec3 (0.24, -0.069, 0.0), 0.028), 21.0);
    best = nearer (best, disc (p - vec3 (0.50, 0.0, 0.0), 0.072, 0.075, 0.012), 21.0);
    best = nearer (best, disc (p - vec3 (0.50, 0.0, 0.0), 0.044, 0.088, 0.010), 22.0);
    return best;
}
vec2 keeperHand (vec3 p)                                    // from the elbow at the origin to where it grips, at (0.56, 0)
{
    vec2 best = vec2 (100.0, 0.0);
    best = nearer (best, rod_ (p, all3 (0.0), vec3 (0.40, 0.0, 0.0), 0.038), 21.0);
    float w = 0.082 - 0.050 * clamp (p.x - 0.06, 0.0, 0.3);
    float sleeve = box (p - vec3 (0.205, 0.0, 0.0), vec3 (0.130, w, w), 0.032);
    sleeve += 0.005 * smoothstep (0.008, 0.002, min (abs (p.x - 0.13), abs (p.x - 0.28)));
    best = nearer (best, sleeve, 20.0);
    best = nearer (best, disc (p.zyx - vec3 (0.0, 0.0, 0.355), 0.070, 0.022, 0.008), 22.5);
    best = nearer (best, box (p - vec3 (0.425, 0.0, 0.0), vec3 (0.045, 0.058, 0.040), 0.020), 21.0);
    // three fingers over the edge, a thumb behind it
    for (int i = -1; i < 2; ++i)
    {
        float y = 0.042 * float (i);
        best = nearer (best, rod_ (p, vec3 (0.455, y, -0.020), vec3 (0.530, y * 1.35, -0.062), 0.0175), 21.0);
        best = nearer (best, rod_ (p, vec3 (0.530, y * 1.35, -0.062), vec3 (0.592, y * 1.40, -0.028), 0.0155), 22.0);
        best = nearer (best, length (p - vec3 (0.530, y * 1.35, -0.062)) - 0.021, 24.0);
    }
    best = nearer (best, rod_ (p, vec3 (0.440, -0.045, 0.02), vec3 (0.500, -0.085, 0.040), 0.018), 21.0);
    return nearer (best, rod_ (p, vec3 (0.500, -0.085, 0.040), vec3 (0.560, -0.060, 0.020), 0.015), 22.0);
}

/** What it is made of: colour, how it shines; rust eats the paint from the edges and runs down from every seam. */
vec3 giantPaint (vec3 p, vec3 n, float what, float which, out float gloss, out float shine)
{
    vec3 q = p + which * 3.7;
    float patch_ = rough3 (q * 3.4), fine = rough3 (q * 15.0), run = rough3 (vec3 (q.x * 15.0, q.y * 1.5, q.z * 15.0)), low = smoothstep (0.0, -1.1, p.y);
    vec3 rust = mix (vec3 (0.085, 0.026, 0.012), vec3 (0.36, 0.105, 0.028), fine);
    rust = mix (rust, vec3 (0.50, 0.195, 0.055), smoothstep (0.58, 0.80, run) * 0.8);
    vec3 paint;
    int i = int (which + 0.5);
    if (i == 0) paint = vec3 (0.66, 0.60, 0.50); else if (i == 1) paint = vec3 (0.135, 0.30, 0.295); else if (i == 2) paint = vec3 (0.42, 0.43, 0.40);
    else if (i == 3) paint = vec3 (0.60, 0.36, 0.10); else if (i == 4) paint = vec3 (0.40, 0.085, 0.045); else paint = vec3 (0.52, 0.50, 0.43);
    gloss = 18.0; shine = 0.10;
    if (what > 20.4 && what < 20.6) paint = mix (vec3 (0.46, 0.42, 0.36), vec3 (0.30, 0.31, 0.29), step (0.5, floor (which / 4.0)));
    if (what < 20.8)
    {
        float worn = smoothstep (0.44, 0.60, patch_ * 0.55 + run * 0.30 + fine * 0.15 + 0.10 * low + (what > 20.4 ? 0.055 : 0.0));
        vec3 c = mix (paint * (0.72 + 0.5 * fine), rust, worn);
        shine = mix (0.16, 0.03, worn);
        return mix (c, rust * 1.2, 0.35 * smoothstep (0.50, 0.75, run));
    }
    if (what < 21.5) { shine = 0.22; gloss = 26.0; return mix (vec3 (0.085, 0.072, 0.066), rust, smoothstep (0.36, 0.58, patch_ * 0.6 + run * 0.4)); }
    if (what < 22.4) { float worn = smoothstep (0.48, 0.62, patch_ * 0.6 + fine * 0.4); shine = 0.15; return mix (vec3 (0.80, 0.27, 0.045), rust, worn); }
    if (what > 29.5)
    {
        // sand, as on the plain
        shine = 0.0; gloss = 4.0;
        return mix (vec3 (0.30, 0.105, 0.042), vec3 (0.50, 0.205, 0.090), rough3 (p * 5.0)) * (0.80 + 0.35 * rough3 (p * 40.0));
    }
    if (what < 22.8)
    {
        // a warning, in stripes
        float a = atan (p.z, p.x) * 14.0 / 6.2831853 + p.y * 5.0, stripe = smoothstep (0.46, 0.54, abs (fract (a) * 2.0 - 1.0)), worn = smoothstep (0.45, 0.62, patch_ * 0.55 + run * 0.45);
        shine = 0.12;
        return mix (mix (vec3 (0.72, 0.42, 0.075), vec3 (0.050, 0.045, 0.042), stripe), rust, worn * 0.9);
    }
    if (what < 24.5 && what > 23.5) { shine = 0.9; gloss = 60.0; return mix (vec3 (0.42, 0.38, 0.34), rust, 0.5 * smoothstep (0.45, 0.6, fine)); }
    shine = 0.0;
    return vec3 (0.012, 0.010, 0.010);
}
)CODE";
