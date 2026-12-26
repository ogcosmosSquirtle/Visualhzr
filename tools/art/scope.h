// The oscilloscope's knobs, switches and sockets, in 3D: x to the right, y up the panel, z out of it.
#pragma once

static const char* const scopeThings = R"CODE(
#define uRes uData[0].xy
#define uView uData[1]              /* the part's middle on the picture (points of it, y down), points for a unit, which part */
#define uHow uData[2]               /* its turn; its colour; lit */

CONSTANT float TILT = 0.30;

float hash3 (vec3 p)        { return hash2 (p.xy + p.z * vec2 (37.0, 17.0)); }
vec2 turned (vec2 p, float a)     { float c = cos (a), s = sin (a); return vec2 (c * p.x + s * p.y, c * p.y - s * p.x); }
float drum (vec3 p, float R, float from, float to, float r)         // a cylinder standing on the panel, its edges rounded
{
    vec2 q = vec2 (length (p.xy) - R, abs (p.z - 0.5 * (from + to)) - 0.5 * (to - from)) + r;
    return min (max (q.x, q.y), 0.0) + length (max (q, all2 (0.0))) - r;
}
float plainly = 0.0;               // (for the shade on the panel: without flutes, which would draw rays on it)
float flutes (vec3 p, float R, float from, float to, float r, float count, float deep, float turn)
{
    if (plainly > 0.5) return drum (p, R - deep * 0.3, from, to, r) * 0.75;
    float a = atan2_ (p.y, p.x) + turn, k = a * count / 6.2831853, f = abs (fract (k) - 0.5) * 2.0;
    return drum (p, R - deep * (1.0 - sqrt (clamp (1.0 - (1.0 - f) * (1.0 - f), 0.0, 1.0))), from, to, r) * 0.75;
}
float rod_ (vec3 p, vec3 a, vec3 b, float r0, float r1)
{
    vec3 d = b - a, q = p - a;
    float k = clamp (dot (q, d) / dot (d, d), 0.0, 1.0);
    return length (q - d * k) - mix (r0, r1, k);
}
vec2 nearer (vec2 a, float d, float what)   { return d < a.x ? vec2 (d, what) : a; }

// 1 black plastic, 2 turned aluminium, 3 red plastic, 4 chrome, 5 gold, 6 nothing but dark, 7 glass, 8 rubber
vec2 part (vec3 p)
{
    vec2 b = vec2 (100.0, 0.0);
    float kind = uView.w, turn = uHow.x;
    if (kind < 0.5)
    {
        // the large knob: a skirt, the fluted grip, a disc of metal on it, and a red one on top that turns finer
        b = nearer (b, drum (p, 1.0, 0.0, 0.13, 0.035), 1.0);
        b = nearer (b, flutes (p, 0.90, 0.10, 0.62, 0.050, 20.0, 0.060, turn), 1.0);
        b = nearer (b, drum (p, 0.66, 0.55, 0.632, 0.012), 2.0);
        b = nearer (b, flutes (p, 0.36, 0.60, 1.02, 0.045, 10.0, 0.045, turn), 3.0);
        return nearer (b, drum (p, 0.235, 0.98, 1.035, 0.012), 2.0);
    }
    if (kind < 1.5)
    {
        b = nearer (b, drum (p, 1.0, 0.0, 0.14, 0.04), 1.0);
        b = nearer (b, flutes (p, 0.80 - 0.05 * p.z, 0.10, 0.95, 0.060, 16.0, 0.060, turn), 1.0);
        return nearer (b, drum (p, 0.56, 0.90, 0.965, 0.014), 2.0);
    }
    if (kind < 2.5)
    {
        // a switch: washer, nut, bush, lever
        b = nearer (b, drum (p, 0.66, 0.0, 0.05, 0.02), 4.0);
        vec2 h = abs (p.xy);
        float nut = max (max (h.x * 0.866025 + h.y * 0.5, h.y) - 0.50, abs (p.z - 0.12) - 0.09) - 0.012;
        b = nearer (b, nut, 4.0);
        b = nearer (b, drum (p, 0.33, 0.10, 0.42, 0.03), 4.0);
        float up = uHow.x;
        return nearer (b, rod_ (p, vec3 (0.0, 0.0, 0.36), vec3 (0.0, 0.98 * up, 1.16), 0.105, 0.185) * 0.95, 4.0);
    }
    if (kind < 3.5)
    {
        // a plug in its socket: flange, nut, the knurled ring with its two notches, an elbow with the strain relief
        b = nearer (b, drum (p, 0.80, 0.0, 0.07, 0.02), 4.0);
        vec2 h = abs (p.yx);
        b = nearer (b, max (max (h.x * 0.866025 + h.y * 0.5, h.y) - 0.60, abs (p.z - 0.16) - 0.09) - 0.012, 4.0);
        b = nearer (b, flutes (p, 0.60, 0.24, 0.78, 0.040, 26.0, 0.030, 0.0), 4.0);
        b = nearer (b, drum (p, 0.44, 0.70, 1.02, 0.05), 1.0);
        b = nearer (b, rod_ (p, vec3 (0.0, 0.0, 0.98), vec3 (0.0, -0.80, 0.98), 0.30, 0.27), 1.0);
        float y = -p.y - 0.80, ribs = 0.022 * step (0.0, y) * smoothstep (0.35, 0.5, abs (fract (y * 5.0) - 0.5));
        b = nearer (b, max (length (vec2 (p.x, p.z - 0.98)) - 0.235 + 0.05 * clamp (y, 0.0, 1.5) - ribs, max (-y, y - 1.45)) * 0.9, 8.0);
        return nearer (b, max (length (vec2 (p.x, p.z - 0.98)) - 0.292, abs (p.y + 0.62) - 0.055), uHow.y < 0.5 ? 9.0 : 10.0);
    }
    if (kind < 4.5)
    {
        // a lamp: a collar and a cut jewel
        float collar = max (drum (p, 0.78, 0.0, 0.26, 0.06), 0.50 - length (p.xy));
        b = nearer (b, collar, 4.0);
        float a = atan2_ (p.y, p.x), k = floor (a * 8.0 / 6.2831853 + 0.5) * 6.2831853 / 8.0;
        vec2 q = turned (p.xy, k);
        float cut = max (dot (vec2 (q.x, p.z), vec2 (0.62, 0.785)) - 0.47, max (dot (vec2 (q.x, p.z), vec2 (0.30, 0.954)) - 0.475, length (p.xy) - 0.53));
        return nearer (b, max (cut, -p.z), 7.0);
    }
    // a screw
    b = nearer (b, max (length (p - vec3 (0.0, 0.0, -1.35)) - 1.72, length (p.xy) - 1.0), 4.0);
    p.xy = turned (p.xy, uHow.x);
    float slot = max (abs (p.x) - 0.13, 0.16 - p.z);
    return vec2 (max (b.x, -slot), b.y);
}

float shade_ (vec3 p, vec3 l, float soft, float reach)
{
    float k = 1.0, t = 0.02;
    for (int i = 0; i < 80; ++i)
    {
        float h = min (part (p + l * t).x, 100.0);
        k = min (k, 0.5 + 0.5 * h / (soft * t));
        if (k < 0.0 || t > reach) break;
        t += clamp (h, 0.01, 0.12);
    }
    k = clamp (k, 0.0, 1.0);
    return k * k * (3.0 - 2.0 * k);
}
float open_ (vec3 p, vec3 n)
{
    float sum = 0.0, w = 1.0;
    for (int i = 1; i <= 6; ++i) { float h = 0.018 * float (i) * float (i); sum += (h - min (min (part (p + n * h).x, (p + n * h).z), 100.0)) * w; w *= 0.75; }
    return clamp (1.0 - 1.7 * sum, 0.0, 1.0);
}

vec3 room (vec3 r, float rough_)            // the studio, as metal sees it: two long lights above, a dark floor
{
    float s = 0.05 + rough_;
    float a = smoothstep (0.50 - s, 0.50 + s, r.y) * smoothstep (0.98 + s, 0.86 - s, r.y) * smoothstep (0.75 + s, 0.55 - s, abs (r.x + 0.25));
    float b = smoothstep (-0.95 - s, -0.80 + s, r.x) * smoothstep (-0.35 + s, -0.50 - s, r.x) * smoothstep (0.7 + s, 0.5 - s, abs (r.y));
    vec3 c = mix (vec3 (0.055, 0.060, 0.070), vec3 (0.42, 0.45, 0.50), smoothstep (-0.55, 0.75, r.y));
    return c + vec3 (1.0, 0.98, 0.94) * a * 1.35 + vec3 (0.75, 0.85, 1.0) * b * 0.55;
}

vec4 shade (vec2 at)
{
    vec2 s = (at / (uRes.y / uData[3].y) - uView.xy) / uView.z * vec2 (1.0, -1.0);
    float n1 = 1.0 / sqrt (1.0 + TILT * TILT);
    vec3 rd = vec3 (0.0, -TILT, -1.0) * n1, ro = vec3 (s, 0.0) - rd * 4.0;      // (what lies on the panel is seen where it is)
    float t = 1.6, what = 0.0;
    for (int i = 0; i < 200; ++i)
    {
        vec2 h = part (ro + rd * t);
        if (h.x < 0.0008) { what = h.y; break; }
        t += h.x * 0.85;
        if (t > 4.0) break;
    }
    vec3 KEY = normalize (vec3 (-0.50, 0.72, 0.85));
    if (what < 0.5)
    {
        vec3 p = vec3 (s, 0.0);
        plainly = 1.0;
        float dark = 1.0 - shade_ (p + vec3 (0.0, 0.0, 0.004), KEY, 0.16, 3.0), near_ = 1.0 - open_ (p + vec3 (0.0, 0.0, 0.002), vec3 (0.0, 0.0, 1.0));
        vec2 e = min (at / (uRes.y / uData[3].y), uData[3].xy - at / (uRes.y / uData[3].y));
        float glow = uView.w > 3.5 && uView.w < 4.5 ? uHow.z * exp (-length (s) * 1.9) : 0.0;
        float a = clamp (dark * 0.50 + near_ * 0.50, 0.0, 0.85) * smoothstep (0.0, 26.0, min (e.x, e.y));
        return vec4 (0.0, 0.0, 0.0, a * (1.0 - glow));
    }
    vec3 p = ro + rd * t, n = all3 (0.0);
    for (int i = 0; i < 4; ++i)
    {
        vec3 e = 0.0012 * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0);
        n += e * part (p + e).x;
    }
    n = normalize (n);
    float sun = shade_ (p + n * 0.004, KEY, 0.10, 2.5) * max (dot (n, KEY), 0.0), ao = open_ (p, n), edge = pow (1.0 - max (dot (-rd, n), 0.0), 4.0);
    vec3 r = reflect (rd, n), c;
    if (what < 1.5)
    {
        vec3 m = vec3 (0.018, 0.019, 0.021);
        c = m * (all3 (1.9) * sun + all3 (0.7) * ao) + room (r, 0.30) * (0.035 + 0.30 * edge) * ao + all3 (0.38) * pow (max (dot (r, KEY), 0.0), 26.0) * min (sun * 3.0, 1.0);
    }
    else if (what < 2.5)
    {
        // turned on a lathe: rings, and the light drawn out across them
        float R = length (p.xy), rings = 0.5 + 0.5 * sin (R * 190.0);
        vec3 along = normalize (vec3 (-p.y, p.x, 0.0) + vec3 (0.0001, 0.0, 0.0)), h = normalize (KEY - rd);
        float th = dot (along, h), fan = pow (max (1.0 - th * th, 0.0), 26.0);
        c = vec3 (0.50, 0.51, 0.53) * (0.30 + 0.45 * sun + 0.35 * ao) * (0.90 + 0.10 * rings) + vec3 (1.0, 0.98, 0.95) * fan * 0.55 * ao;
    }
    else if (what < 3.5)
    {
        vec3 m = vec3 (0.42, 0.035, 0.028);
        c = m * (all3 (1.7) * sun + all3 (0.55) * ao) + room (r, 0.22) * (0.045 + 0.35 * edge) * ao + all3 (0.50) * pow (max (dot (r, KEY), 0.0), 40.0) * min (sun * 3.0, 1.0);
    }
    else if (what < 5.5)
    {
        vec3 m = what < 4.5 ? vec3 (0.80, 0.81, 0.83) : vec3 (0.95, 0.70, 0.30);
        c = m * room (r, 0.06) * (0.25 + 0.75 * ao) * 0.95 + m * 0.10 * sun + all3 (1.2) * pow (max (dot (r, KEY), 0.0), 120.0) * min (sun * 3.0, 1.0);
    }
    else if (what < 6.5) c = all3 (0.004);
    else if (what < 7.5)
    {
        vec3 m = uHow.y < 0.5 ? vec3 (0.05, 0.62, 0.16) : (uHow.y < 1.5 ? vec3 (0.95, 0.46, 0.04) : vec3 (0.90, 0.05, 0.035));
        float deep = 0.35 + 0.65 * pow (max (n.z, 0.0), 2.0);
        c = m * (0.10 + 0.30 * sun + 0.10 * ao) * deep + room (r, 0.05) * (0.06 + 0.6 * edge) + all3 (0.9) * pow (max (dot (r, KEY), 0.0), 90.0);
        c += uHow.z * (m * 1.15 * (0.6 + 0.4 * deep) + mix (m, all3 (1.0), 0.45) * 0.9 * exp (-dot (p.xy, p.xy) * 14.0));
    }
    else if (what < 8.5) c = vec3 (0.020, 0.021, 0.023) * (2.2 * sun + 0.9 * ao) + room (r, 0.4) * 0.03 * ao;
    else c = (what < 9.5 ? vec3 (0.85, 0.50, 0.03) : vec3 (0.03, 0.20, 0.62)) * (1.5 * sun + 0.5 * ao) + room (r, 0.2) * 0.06;
    c = clamp ((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
    return vec4 (pow (c, all3 (1.0 / 2.2)), 1.0);
}
)CODE";

/** Everything into one picture. */
template <typename Studio> juce::Image scopeParts (Studio& studio)
{
    juce::Image all (juce::Image::ARGB, scope::width, scope::height, true, juce::SoftwareImageType());
    float u[64][4];
    auto shot = [&] (const scope::Shot& s, int col, int row, float kind, float a, float b = 0, float c = 0)
    {
        std::memset (u, 0, sizeof (u));
        u[1][0] = s.cx; u[1][1] = s.cy; u[1][2] = s.unit; u[1][3] = kind;
        u[2][0] = a; u[2][1] = b; u[2][2] = c;
        u[3][0] = (float) s.w; u[3][1] = (float) s.h;
        const auto img = studio.take (scopeThings, s.w, s.h, u, 4);
        const juce::Image::BitmapData from (img, juce::Image::BitmapData::readOnly), to (all, juce::Image::BitmapData::readWrite);
        for (int j = 0; j < from.height; ++j) if (s.y + row * s.h + j < to.height) std::memcpy (to.getPixelPointer (s.x + col * s.w, s.y + row * s.h + j), from.getLinePointer (j), (size_t) from.width * 4);
    };
    const float round_ = juce::MathConstants<float>::twoPi;
    for (int i = 0; i < scope::dialSteps; ++i) shot (scope::dial, i % 5, i / 5, 0, round_ / 10.0f * (float) i / (float) scope::dialSteps);
    for (int i = 0; i < scope::knobSteps; ++i) shot (scope::knob, i, 0, 1, round_ / 16.0f * (float) i / (float) scope::knobSteps);
    for (int i = 0; i < 2; ++i) shot (scope::lever, i, 0, 2, i == 0 ? 1.0f : -1.0f);
    shot (scope::socket, 0, 0, 3, 0, 0);
    shot (scope::socket2, 0, 0, 3, 0, 1);
    for (int i = 0; i < 6; ++i) shot (scope::lamp, i, 0, 4, 0, (float) (i / 2), (float) (i % 2));
    for (int i = 0; i < 3; ++i) shot (scope::screw, i, 0, 5, 0.5f + (float) i * 0.9f);
    return all;
}
