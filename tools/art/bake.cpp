// Takes the pictures that the processor's scenes show of things described for the graphics card (GpuMars.h, scope.h):
//   bake <what> <file.png> [scale]      what: rover, scope, or a part of either with "look:" before it, to look at it
// Built and run by hand after a change to those descriptions (see README.md next to this file); the program itself only
// contains the pictures.
#include <cstdio>
#include <map>
#include <suite_core/suite_core.h>
#define final                   // (the studio is a card with programs of its own, and the program's own card is there as well)
#define cardNames studioCards
#define openDevice openStudio
#include <suite_core/gui/GpuOpenGL.h>
#undef final
#undef cardNames
#undef openDevice
#include <suite_core/gui/GpuMars.h>
#include <suite_core/gui/MarsPictures.h>
#include <suite_core/gui/ScopePictures.h>

using namespace suite;
#include "scope.h"
#include "giants.h"

struct Studio : gpu::OpenGL
{
    std::map<std::string, int> known;
    int programFor (const std::string& text)
    {
        if (auto i = known.find (text); i != known.end()) return i->second;
        auto compile = [&] (gpu::GL::uint kind, std::vector<const char*> parts)
        {
            const auto s = gl.CreateShader (kind);
            gl.ShaderSource (s, (int) parts.size(), parts.data(), nullptr);
            gl.CompileShader (s);
            int ok = 0;
            gl.GetShaderiv (s, gpu::GL::COMPILE_STATUS, &ok);
            if (! ok) { char log[4096] {}; gl.GetShaderInfoLog (s, 4095, nullptr, log); std::fprintf (stderr, "%s\n", log); std::exit (1); }
            return s;
        };
        const int at = 3 + (int) known.size();
        const auto v = compile (gpu::GL::VERTEX_SHADER, { gpu::shaders::glslVertex }), f = compile (gpu::GL::FRAGMENT_SHADER, { gpu::shaders::glsl, gpu::shaders::shared, text.c_str() });
        const auto id = gl.CreateProgram();
        gl.AttachShader (id, v); gl.AttachShader (id, f); gl.LinkProgram (id);
        passes[(size_t) at] = { id, gl.GetUniformLocation (id, "uData") };
        gl.UseProgram (id);
        for (int i = 0; i < 3; ++i) { const auto name = "uTexture" + std::to_string (i); if (const int w = gl.GetUniformLocation (id, name.c_str()); w >= 0) gl.Uniform1i (w, i); }
        known[text] = at;
        return at;
    }

    /** One picture: `u` as the program reads it (u[0].xy: the size, filled in here), `fine` x `fine` points for each. */
    juce::Image take (const std::string& text, int w, int h, float (&u)[64][4], int fine)
    {
        const int pass = programFor (text), W = w * fine, H = h * fine;
        juce::Image big (juce::Image::ARGB, W, H, true, juce::SoftwareImageType());
        // in tiles: a stand-in card draws a large, costly picture for a long time
        make (2, W, H, Points::bytes);
        u[0][0] = (float) W; u[0][1] = (float) H;
        begin(); draw (pass, 2, { 0 }, u); worldDone(); send (2);
        {
            const juce::Image::BitmapData px (big, juce::Image::BitmapData::writeOnly);
            float a, b;
            receive (px.data, px.lineStride, true, a, b);
        }
        juce::Image out (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        const juce::Image::BitmapData s (big, juce::Image::BitmapData::readOnly), d (out, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float sum[4] {};
                for (int j = 0; j < fine; ++j) for (int i = 0; i < fine; ++i) { auto* p = s.getPixelPointer (x * fine + i, y * fine + j); for (int c = 0; c < 4; ++c) sum[c] += p[c]; }
                auto* o = d.getPixelPointer (x, y);
                for (int c = 0; c < 4; ++c) o[c] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (sum[c] / (float) (fine * fine)));
                for (int c = 0; c < 3; ++c) o[c] = juce::jmin (o[c], o[3]);         // (premultiplied)
            }
        return out;
    }
};

// how the light of the evening falls on a thing standing alone, seen from where the scene sees it; alpha where there is something
static const char* const portrait = R"CODE(
#define uRes uData[0].xy
#define uView uData[1]              /* the middle of the picture (metres, right and up of the thing's origin), metres per picture height, the way it is turned */
#define uKind uData[2]              /* 0 rover, 1 stone, 2 only the shadow on the ground, 3 one wheel, 4 the drone; seed; size */
vec2 world (vec3 p);
)CODE";

static const char* const portraitNoise = R"CODE(
vec3 toThing (vec3 p)        { p.xz = turned (p.xz, uView.w); return p; }
vec3 fromThing (vec3 p)      { p.xz = turned (p.xz, -uView.w); return p; }

float grain3 (vec3 p)
{
    vec3 i = floor (p), f = fract (p); f = f * f * (3.0 - 2.0 * f);
    #define G(a, b, c) hash2 (i.xy + vec2 (a, b) + (i.z + c) * vec2 (37.0, 17.0))
    return mix (mix (mix (G(0.0,0.0,0.0), G(1.0,0.0,0.0), f.x), mix (G(0.0,1.0,0.0), G(1.0,1.0,0.0), f.x), f.y),
                mix (mix (G(0.0,0.0,1.0), G(1.0,0.0,1.0), f.x), mix (G(0.0,1.0,1.0), G(1.0,1.0,1.0), f.x), f.y), f.z);
}
float rough3 (vec3 p)   { return grain3 (p) * 0.5 + grain3 (p * 2.1) * 0.27 + grain3 (p * 4.3) * 0.15 + grain3 (p * 8.9) * 0.08; }

)CODE";

static const char* const portraitLight = R"CODE(
float cragged (vec3 p)      { return rough3 (p); }

vec2 world (vec3 p)
{
    if (uKind.x > 10.5) { vec3 k = toThing (p); return keeperCap (vec3 (-k.x, k.yz), vec2 (100.0, 0.0)); }
    if (uKind.x > 9.5) return keeperHand (p);
    if (uKind.x > 8.5) return keeperArm (p);
    if (uKind.x > 7.5) return keeperBody (toThing (p), uKind.z > 1.5 ? 1.0 : 0.0);
    if (uKind.x > 6.5) return shoulders (p, uKind.y);
    if (uKind.x > 5.5) return giantNeck (p, uKind.y);
    if (uKind.x > 4.5) return giantHead (toThing (p), uKind.y);
    if (uKind.x > 3.5) return drone (toThing (p));
    if (uKind.x > 2.5) return wheel (toThing (p) - vec3 (0.0, 0.0, 0.0), uBody.w, vec2 (100.0, 0.0));
    if (uKind.x > 0.5 && uKind.x < 1.5) return vec2 (stone (p - vec3 (0.0, 0.10 * uKind.z, 0.0), uKind.y, uKind.z), 8.0);
    return rover (toThing (p));
}

float shade_ (vec3 p, vec3 l, float soft, float reach)
{
    float k = 1.0, t = 0.015;
    for (int i = 0; i < 90; ++i)
    {
        float h = world (p + l * t).x;
        k = min (k, 0.5 + 0.5 * h / (soft * t));
        if (k < 0.0 || t > reach) break;
        t += clamp (h, 0.006, 0.08);
    }
    k = clamp (k, 0.0, 1.0);
    return k * k * (3.0 - 2.0 * k);
}
float open_ (vec3 p, vec3 n)
{
    float sum = 0.0, w = 1.0;
    for (int i = 1; i <= 6; ++i) { float h = 0.028 * float (i) * float (i) * 0.55; sum += (h - world (p + n * h).x) * w; w *= 0.72; }
    return clamp (1.0 - 1.9 * sum, 0.0, 1.0);
}
CONSTANT vec3 KEY = vec3 (-0.6262, 0.5010, -0.5975);
CONSTANT vec3 RIM = vec3 (-0.6509, 0.3037, 0.6958);

vec4 shade (vec2 at)
{
    vec2 s = vec2 (at.x / uRes.y - 0.5 * uRes.x / uRes.y, at.y / uRes.y - 0.5) * uView.z + uView.xy;
    s.y = (0.5 - at.y / uRes.y) * uView.z + uView.y;
    // a long lens, a little from above
    float tilt = uKind.x > 7.5 ? 0.0 : (uKind.x > 6.5 ? 0.24 : (uKind.x > 4.5 ? -0.10 : 0.21)), far = uKind.x > 4.5 ? 14.0 : 9.0;          // (the giants stand far away, and higher than we do)
    vec3 fwd = normalize (vec3 (0.0, -tilt, 1.0)), up = normalize (vec3 (0.0, 1.0, tilt)), right = vec3 (1.0, 0.0, 0.0);
    vec3 eye = -fwd * far, to = right * s.x + up * s.y, ro = eye, rd = normalize (to - eye);
    if (uKind.x > 4.5) { rd = fwd; ro = to - fwd * 14.0; }
    float t = far - 3.0, what = 0.0;
    for (int i = 0; i < 260; ++i)
    {
        vec2 h = world (ro + rd * t);
        if (h.x < 0.0007) { what = h.y; break; }
        t += h.x * 0.8;
        if (t > far + 4.0) break;
    }
    if (uKind.x > 1.5 && uKind.x < 2.5)
    {
        // only what it does to the ground
        float g = -ro.y / rd.y;
        vec3 p = ro + rd * g;
        float dark = 1.0 - shade_ (p + vec3 (0.0, 0.004, 0.0), KEY, 0.10, 4.5), near_ = 1.0 - open_ (p + vec3 (0.0, 0.002, 0.0), vec3 (0.0, 1.0, 0.0));
        float a = clamp (dark * 0.62 + near_ * 0.55, 0.0, 0.92);
        return vec4 (0.0, 0.0, 0.0, a);
    }
    if (uKind.x > 0.5 && uKind.x < 1.5)
    {
        float g = -ro.y / rd.y;
        if (what < 0.5 || t > g)
        {
            vec3 q = ro + rd * g;
            float dark = 1.0 - shade_ (q + vec3 (0.0, 0.003, 0.0), KEY, 0.10, 2.0), near_ = 1.0 - open_ (q + vec3 (0.0, 0.002, 0.0), vec3 (0.0, 1.0, 0.0));
            return vec4 (0.0, 0.0, 0.0, clamp (dark * 0.60 + near_ * 0.45, 0.0, 0.9) * smoothstep (0.62, 0.40, length (q.xz)));
        }
    }
    if (what < 0.5) return vec4 (0.0, 0.0, 0.0, 0.0);
    vec3 p = ro + rd * t, n = all3 (0.0);
    if (uKind.x > 6.5 && uKind.x < 7.5 && uKind.z > 1.5 && p.z > 0.0) return vec4 (0.0, 0.0, 0.0, 0.0);             // (only what stands before the neck)
    for (int i = 0; i < 4; ++i)
    {
        vec3 e = 0.0011 * vec3 (i == 0 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0, i == 1 || i == 3 ? 1.0 : -1.0);
        n += e * world (p + e).x;
    }
    n = normalize (n);
    vec3 own = toThing (p), m;
    float gloss = 24.0, shine = 0.12, dust = clamp (n.y * 0.9 + 0.1, 0.0, 1.0) * 0.55 + 0.10, glow = 0.0;
    float r1 = rough3 (own * 7.0), r2 = rough3 (own * 26.0 + 3.0);
    if (what < 1.25)      { m = vec3 (0.74, 0.69, 0.61); gloss = 40.0; shine = 0.18; }
    else if (what < 1.75) { m = vec3 (0.72, 0.70, 0.66); gloss = 30.0; shine = 0.20; }
    else if (what < 2.5)  { m = vec3 (0.115, 0.110, 0.108); gloss = 50.0; shine = 0.35; }
    else if (what < 3.5)
    {
        // crumpled foil
        vec3 c = own * 15.0;
        n = normalize (n + (vec3 (grain3 (c), grain3 (c + 11.0), grain3 (c + 23.0)) - 0.5) * 1.05);
        m = vec3 (0.74, 0.30, 0.075); gloss = 34.0; shine = 1.0; dust *= 0.45;
    }
    else if (what < 4.5)  { m = vec3 (0.21, 0.20, 0.195); gloss = 26.0; shine = 0.30; dust = dust * 0.7 + 0.35 * r1; }
    else if (what > 19.5)  { m = giantPaint (own, n, what, uKind.y, gloss, shine); if (what > 22.9 && what < 23.5) { m = vec3 (0.010, 0.028, 0.045); gloss = 200.0; shine = 1.5; } dust *= 0.55; }
    else if (what < 5.8)  { m = vec3 (0.010, 0.028, 0.045); gloss = 420.0; shine = 3.0; dust = 0.0; glow = 1.0; }
    else if (what < 6.5)  { m = vec3 (1.0, 0.93, 0.80); dust = 0.0; glow = 0.55; }
    else if (what < 7.5)  { m = vec3 (0.80, 0.155, 0.028); gloss = 40.0; shine = 0.25; dust *= 0.7; }
    else
    {
        vec3 k = p / uKind.z;
        m = mix (vec3 (0.105, 0.052, 0.034), vec3 (0.235, 0.115, 0.070), rough3 (k * 3.0 + 2.0)) * (0.6 + 0.8 * rough3 (k * 17.0));
        n = normalize (n + (vec3 (rough3 (k * 13.0), rough3 (k * 13.0 + 9.0), rough3 (k * 13.0 + 21.0)) - 0.5) * 0.7);
        gloss = 10.0; shine = 0.03; dust = 0.75 * smoothstep (0.55, 0.95, n.y) + 0.5 * smoothstep (0.13, -0.02, k.y);
    }
    if (uKind.w > 0.5)
    {
        // for parts that the scene lights itself: 1 their colour (darker where little light gets in), 2 which way they face, and what glows
        float ao = open_ (p, n);
        if (uKind.w > 1.5)
        {
            // (the right one is seen in a mirror: the sun with it.  What turns while it moves only knows how open it lies)
            float sees = what > 22.9 && what < 23.5 ? 1.0 : 0.45 * (uKind.x > 8.5 && uKind.x < 10.5 ? smoothstep (0.15, 0.75, ao) : shade_ (p + n * 0.004, vec3 (uKind.y > 0.5 ? -0.798 : 0.798, 0.339, -0.499), 0.07, 1.6));
            return vec4 (n.x * 0.5 + 0.5, n.y * 0.5 + 0.5, sees, 1.0);
        }
        // how sharp an edge it is on: there the paint is gone and the iron bright, in the corners dirt has stayed
        float bend = 0.0, e = 0.011;
        for (int i = 0; i < 3; ++i) { vec3 d = i == 0 ? vec3 (e, 0.0, 0.0) : (i == 1 ? vec3 (0.0, e, 0.0) : vec3 (0.0, 0.0, e)); bend += world (p + d).x + world (p - d).x; }
        bend = (bend - 6.0 * world (p).x) / e;
        bool bare = what > 23.5 || (what > 20.8 && what < 21.5);
        float worn = smoothstep (0.35, 1.10, bend + 0.7 * (r1 - 0.5)) * (what < 25.5 ? 1.0 : 0.0);
        m = mix (m, bare ? vec3 (0.42, 0.37, 0.33) : mix (vec3 (0.36, 0.30, 0.26), vec3 (0.33, 0.115, 0.040), r2), worn * 0.75);
        m *= mix (1.0, 0.45, smoothstep (0.10, 1.0, -bend));
        // sand lies on what faces up, soot runs down from the seams
        float run = rough3 (vec3 (own.x * 21.0, own.y * 1.7, own.z * 21.0));
        m = mix (m, vec3 (0.050, 0.034, 0.028), 0.55 * smoothstep (0.52, 0.74, run) * clamp (1.0 - n.y, 0.0, 1.0));
        m = mix (m, vec3 (0.52, 0.235, 0.115), clamp (smoothstep (0.45, 0.95, n.y) * (0.35 + 0.7 * r1), 0.0, 0.8)) * (0.84 + 0.32 * r2) * (0.22 + 0.78 * ao);
        if (uKind.x > 10.5 && what < 20.4)
        {
            // which channel is its own, on the plate that turns to us
            vec2 q = vec2 ((p.x + 0.010) * (uKind.y > 0.5 ? 1.0 : -1.0), p.y - 0.122) / 0.125;         // (as we see it: the right one is seen in a mirror)
            m = mix (m, vec3 (0.80, 0.75, 0.64) * (0.35 + 0.65 * ao), channelSign (q, uKind.y) * smoothstep (0.80, 0.60, rough3 (own * 9.0 + 4.0)) * 0.94);
        }
        return vec4 (pow (clamp (m, 0.0, 1.0), all3 (1.0 / 2.2)), 1.0);
    }
    // the dust of the road, more of it low down and on what faces up
    dust *= 0.55 + 0.9 * r1;
    if (uKind.x < 0.5) dust += 0.30 * smoothstep (0.75, 0.25, own.y) * r1;
    m = mix (m, vec3 (0.52, 0.235, 0.115), clamp (dust * 0.85, 0.0, 0.85)) * (0.86 + 0.28 * r2);
    shine *= 1.0 - 0.7 * clamp (dust, 0.0, 1.0);
    vec3 key = what > 19.5 ? normalize (vec3 (-0.80, 0.34, -0.50)) : KEY;
    float sun = shade_ (p + n * 0.004, key, 0.055, 3.0) * max (dot (n, key), 0.0), rim = max (dot (n, RIM), 0.0), ao = open_ (p, n);
    rim *= shade_ (p + n * 0.004, RIM, 0.16, 2.0);
    vec3 sky = mix (vec3 (0.42, 0.19, 0.105), vec3 (0.66, 0.50, 0.43), 0.5 + 0.5 * n.y) * (0.30 + 0.70 * ao) * ao * 0.92;
    vec3 c = m * (vec3 (1.00, 0.84, 0.66) * 1.75 * sun + vec3 (0.42, 0.66, 1.0) * 1.05 * rim + sky);
    vec3 h1 = normalize (KEY - rd), h2 = normalize (RIM - rd);
    c += shine * (vec3 (1.0, 0.88, 0.72) * pow (max (dot (n, h1), 0.0), gloss) * min (sun * 2.0, 1.0) * 1.5 + vec3 (0.50, 0.74, 1.0) * pow (max (dot (n, h2), 0.0), gloss) * 0.8 * ao);
    float edge = pow (1.0 - max (dot (-rd, n), 0.0), 3.5);
    c += vec3 (0.48, 0.60, 0.72) * edge * 0.16 * ao;
    if (what > 4.5 && what < 5.8)
    {
        // glass: rings of light deep in it, the sky on it
        vec3 rr = reflect (rd, n);
        c += mix (vec3 (0.30, 0.13, 0.07), vec3 (0.70, 0.55, 0.47), smoothstep (-0.1, 0.5, rr.y)) * (0.10 + 0.5 * edge);
        c += vec3 (0.12, 0.55, 0.85) * 0.55 * pow (max (dot (-rd, n), 0.0), 3.0);
    }
    if (what > 5.8 && what < 6.5) c += vec3 (1.0, 0.86, 0.62) * glow;
    if (what > 22.9 && what < 23.5) c += vec3 (0.22, 0.95, 1.25) * (0.55 + 1.1 * pow (max (dot (-rd, n), 0.0), 2.0));         // awake
    if (what > 24.9 && what < 25.5) c += vec3 (0.9, 0.12, 0.05);
    c = clamp ((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14), 0.0, 1.0);
    float edge_ = what > 29.5 ? smoothstep (0.62, 0.36, length (p.xz * vec2 (0.92, 1.05))) : 1.0;              // (the sand runs out into the plain)
    return vec4 (pow (c, all3 (1.0 / 2.2)) * edge_, edge_);
}
)CODE";

static bool write (const juce::Image& img, const juce::File& to)
{
    to.deleteFile();
    juce::FileOutputStream out (to);
    juce::PNGImageFormat png;
    return out.openedOk() && png.writeImageToStream (img, out);
}


static bool keep (const juce::Image& all, const juce::File& to)
{
    to.deleteFile();
    juce::FileOutputStream out (to);
    juce::WebPImageFormat webp;
    webp.setQuality (0.90f);
    return out.openedOk() && webp.writeImageToStream (all, out);
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("bake <rover|scope|look:...> <file.png> [scale]"); return 1; }
    juce::ScopedJuceInitialiser_GUI gui;
    Studio studio;
    std::string why;
    if (! studio.open (true, why)) { std::puts (why.c_str()); return 1; }
    const juce::String what (argv[1]);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
    const float scale = argc > 3 ? juce::String (argv[3]).getFloatValue() : 1.0f;
    const std::string thing = std::string (portrait) + gpu::shaders::marsThings + portraitNoise + giants + portraitLight;
    float u[64][4];
    auto fresh = [&] (float cx, float cy, float tall, float kind, float seed = 0, float size = 1)
    {
        std::memset (u, 0, sizeof (u));
        u[1][0] = cx; u[1][1] = cy; u[1][2] = tall; u[1][3] = -mars::heading;
        u[2][0] = kind; u[2][1] = seed; u[2][2] = size;
        for (int side = 0; side < 2; ++side)                    // (it stands on level ground)
        {
            const auto l = mars::legs ({}, 0.0f, 0.0f, 0.0f, side == 0 ? -1.0f : 1.0f);
            auto set = [&] (int i, juce::Point<float> a, juce::Point<float> b) { auto& q = u[55 + side * 4 + i]; q[0] = a.x; q[1] = a.y; q[2] = b.x; q[3] = b.y; };
            set (0, l.pivot, l.knee); set (1, l.joint, l.front); set (2, l.middle, l.back); set (3, l.springTop[0], l.springTop[1]);
        }
    };
    auto px = [&] (float v) { return juce::roundToInt (v * scale); };

    /** A shot of a thing whose origin is at (ox, oy) of what the studio sees, `perMetre` points for a metre. */
    auto shoot = [&] (const mars::Shot& at, float kind, float perMetre, float seed = 0, float size = 1, float ox = 0, float oy = 0)
    {
        fresh (ox + at.left + 0.5f * (float) at.w / perMetre, oy + at.top - 0.5f * (float) at.h / perMetre, (float) at.h / perMetre, kind, seed, size);
    };
    if (what == "rover")
    {
        juce::Image all (juce::Image::ARGB, mars::width, mars::height, true, juce::SoftwareImageType());
        auto put = [&] (const juce::Image& img, int x, int y)
        {
            const juce::Image::BitmapData a (img, juce::Image::BitmapData::readOnly), b (all, juce::Image::BitmapData::readWrite);
            for (int j = 0; j < a.height; ++j) if (y + j < b.height) std::memcpy (b.getPixelPointer (x, y + j), a.getLinePointer (j), (size_t) a.width * 4);
        };
        constexpr int fine = 4;
        {
            shoot (mars::body, 0, mars::perMetre); u[11][0] = 1.0f;
            auto img = studio.take (thing, mars::body.w, mars::body.h, u, fine);
            // its name on its side
            auto on = [&] (float x, float y) { const auto p = mars::seen (x, y, -0.472f); return juce::Point<float> ((p.x - mars::body.left) * mars::perMetre, (mars::body.top - p.y) * mars::perMetre); };
            const auto o = on (-0.70f, 1.075f), a = on (0.30f, 1.075f), b = on (-0.70f, 0.875f);
            juce::Image word (juce::Image::ARGB, 1000, 200, true, juce::SoftwareImageType());
            { juce::Graphics g (word); g.setColour (juce::Colour (0xffb5381a)); g.setFont (mono (190.0f, true)); g.drawText ("HZR", 20, 0, 420, 200, juce::Justification::centredLeft, false);
              for (int i = 0; i < 3; ++i) g.fillRect (740 + i * 46, 60, 26, 80); }
            juce::Graphics g (img);
            g.setOpacity (0.86f);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImageTransformed (word.rescaled (250, 50, juce::Graphics::highResamplingQuality), juce::AffineTransform::fromTargetPoints (0.0f, 0.0f, o.x, o.y, 250.0f, 0.0f, a.x, a.y, 0.0f, 50.0f, b.x, b.y));
            put (img, mars::body.x, mars::body.y);
        }
        shoot (mars::shadow, 2, mars::shadowMetre); put (studio.take (thing, mars::shadow.w, mars::shadow.h, u, 2), mars::shadow.x, mars::shadow.y);
        for (int k = 0; k < mars::stones; ++k)
        {
            shoot (mars::stone, 1, mars::stoneMetre, (float) k + 1.0f, 0.42f); u[1][3] = 0;
            put (studio.take (thing, mars::stone.w, mars::stone.h, u, fine), mars::stone.x + (k % 3) * mars::stone.w, mars::stone.y + (k / 3) * mars::stone.h);
        }
        shoot (mars::drone, 4, mars::perMetre); put (studio.take (thing, mars::drone.w, mars::drone.h, u, fine), mars::drone.x, mars::drone.y);
        const auto neck = mars::seen (mars::neckX, mars::neckY, mars::neckZ);
        for (int mood = 0; mood < mars::moods; ++mood)
            for (int k = 0; k < mars::turns; ++k)
            {
                shoot (mars::head, 0, mars::headMetre, 0, 1, neck.x, neck.y); u[11][0] = 2.0f;
                u[9][0] = mars::firstTurn + mars::turnStep * (float) k; u[9][2] = mood == 0 ? 0.12f : (mood == 1 ? -0.40f : 0.62f);
                put (studio.take (thing, mars::head.w, mars::head.h, u, fine), mars::head.x + k * mars::head.w, mars::head.y + mood * mars::head.h);
            }
        shoot (mars::asleep, 0, mars::headMetre, 0, 1, neck.x, neck.y); u[11][0] = 2.0f; u[9][0] = 0.70f; u[9][1] = -0.42f; u[9][2] = 1.30f;
        put (studio.take (thing, mars::asleep.w, mars::asleep.h, u, fine), mars::asleep.x, mars::asleep.y);
        for (int k = 0; k < mars::wheelSteps; ++k)
        {
            shoot (mars::wheel, 3, mars::perMetre); u[10][3] = juce::MathConstants<float>::twoPi / 5.0f * (float) k / (float) mars::wheelSteps;
            put (studio.take (thing, mars::wheel.w, mars::wheel.h, u, fine), mars::wheel.x + k * mars::wheel.w, mars::wheel.y);
        }
        for (int k = 0; k < mars::pieces * mars::neckKinds; ++k)
        {
            shoot (mars::neck, 6, mars::giantStep, (float) k); u[1][3] = 0;
            put (studio.take (thing, mars::neck.w, mars::neck.h, u, fine), mars::neck.x + k * mars::neck.w, mars::neck.y);
        }
        for (int k = 0; k < mars::giants * mars::looks; ++k)
        {
            shoot (mars::giant, 5, mars::giantStep, (float) (k / mars::looks)); u[1][3] = mars::lookStep * (float) (k % mars::looks - mars::looks / 2);
            put (studio.take (thing, mars::giant.w, mars::giant.h, u, fine), mars::giant.x + (k % mars::looksInRow) * mars::giant.w, mars::giant.y + (k / mars::looksInRow) * mars::giant.h);
        }
        for (int k = 0; k < 6; ++k)
        {
            shoot (mars::hatch, 7, mars::giantStep, (float) (k % 3), k < 3 ? 1.0f : 2.0f); u[1][3] = 0;
            put (studio.take (thing, mars::hatch.w, mars::hatch.h, u, fine), mars::hatch.x + (k % 3) * mars::hatch.w, mars::hatch.y + (k / 3) * mars::hatch.h);
        }
        return keep (all, file) ? 0 : 1;
    }
    if (what == "keepers")
    {
        namespace K = mars::keeper;
        juce::Image all (juce::Image::ARGB, K::width, K::height, true, juce::SoftwareImageType());
        for (int k = 0; k < 2; ++k)
            for (int look = 0; look < 2; ++look)
            {
                const int fine = argc > 3 ? juce::jmax (1, juce::roundToInt (scale)) : 3;          // (1: a quick look)
                auto take = [&] (const K::Part& at, float kind, float per, float seed, float yaw)
                {
                    fresh (at.left * K::unit / per + 0.5f * (float) at.w / per, at.top * K::unit / per - 0.5f * (float) at.h / per, (float) at.h / per, kind, seed);
                    u[1][3] = yaw; u[2][3] = 1.0f + (float) look;
                    const auto img = studio.take (thing, at.w, at.h, u, fine);
                    const juce::Image::BitmapData a (img, juce::Image::BitmapData::readOnly), b (all, juce::Image::BitmapData::readWrite);
                    for (int j = 0; j < a.height; ++j) std::memcpy (b.getPixelPointer (look == 0 ? at.x : at.lookX, (look == 0 ? at.y : at.lookY) + j), a.getLinePointer (j), (size_t) a.width * 4);
                };
                const float paint = k == 0 ? 1.0f : 0.0f;
                take (K::body[(size_t) k], 8, K::unit, paint, K::yaw);
                take (K::cap[(size_t) k], 11, K::unit, paint, K::yaw);
                take (K::arm[(size_t) k], 9, K::unit, paint, 0.0f);
                take (K::hand[(size_t) k], 10, K::unit, paint, 0.0f);
                // (a head's pictures are taken from the top of its skull: here from its chin)
                auto head = K::head[(size_t) k];
                const int who = K::heads[(size_t) k];
                head.top -= mars::chin[(size_t) who] * K::headUnit;
                take (head, 5, K::unit * K::headUnit, (float) who, K::yaw);
            }
        return keep (all, file) ? 0 : 1;
    }
    if (what == "scope") return keep (scopeParts (studio), file) ? 0 : 1;

    if (what == "look:rover")
    {
        fresh (0.02f, 1.10f, 2.55f, 0);
        u[9][0] = 0.75f; u[9][1] = 0.05f; u[9][2] = 0.1f;
        return write (studio.take (thing, px (720), px (560), u, 3), file) ? 0 : 1;
    }
    if (what.startsWith ("look:head"))
    {
        fresh (0.50f, 2.02f, 0.80f, 0);
        u[9][0] = what.fromLastOccurrenceOf (":", false, false).getFloatValue(); u[9][2] = 0.1f; u[11][0] = 2.0f;
        return write (studio.take (thing, px (360), px (300), u, 3), file) ? 0 : 1;
    }
    if (what.startsWith ("look:stone"))
    {
        const float seed = what.fromLastOccurrenceOf (":", false, false).getFloatValue();
        fresh (0.0f, 0.18f, 0.9f, 1, seed, 1.0f); u[1][3] = 0;
        return write (studio.take (thing, px (300), px (200), u, 3), file) ? 0 : 1;
    }
    if (what == "look:shoulders" || what == "look:keepers")
    {
        juce::Image all (juce::Image::ARGB, px (1500), px (900), true, juce::SoftwareImageType());
        juce::Graphics g (all);
        if (what == "look:shoulders")
            for (int k = 0; k < 3; ++k)
            {
                fresh (0.0f, -0.20f, 0.80f, 7, (float) k); u[1][3] = 0;
                g.drawImageAt (studio.take (thing, px (480), px (300), u, 3), k * px (500), 0);
            }
        else
            for (int pass = 0; pass < 3; ++pass)
            {
                fresh (0.0f, 0.55f, 1.20f, 8, 1.0f, 2.0f); u[1][3] = 0.85f; u[2][3] = (float) pass;
                g.drawImageAt (studio.take (thing, px (440), px (440), u, 3), pass * px (450), 0);
                fresh (0.24f, 0.0f, 0.36f, 9, 1.0f); u[1][3] = 0; u[2][3] = (float) pass;
                g.drawImageAt (studio.take (thing, px (440), px (180), u, 3), pass * px (450), px (450));
                fresh (0.28f, 0.0f, 0.36f, 10, 1.0f); u[1][3] = 0; u[2][3] = (float) pass;
                g.drawImageAt (studio.take (thing, px (440), px (180), u, 3), pass * px (450), px (640));
            }
        return write (all, file) ? 0 : 1;
    }
    if (what == "look:giants")
    {
        // the six heads, each turned three ways, over the pieces of their necks
        juce::Image all (juce::Image::ARGB, px (1500), px (1250), true, juce::SoftwareImageType());
        juce::Graphics g (all);
        for (int k = 0; k < 6; ++k)
            for (int i = 0; i < 3; ++i)
            {
                fresh (0.0f, -0.30f, 1.60f, 5, (float) k); u[1][3] = (float) (i - 1) * 0.87f;
                g.drawImageAt (studio.take (thing, px (240), px (400), u, 3), k * px (250), i * px (280));
            }
        for (int k = 0; k < 8; ++k)
        {
            fresh (0.0f, -0.70f, 1.6f, 6, (float) k); u[1][3] = 0;
            g.drawImageAt (studio.take (thing, px (180), px (400), u, 3), k * px (185), px (860));
        }
        return write (all, file) ? 0 : 1;
    }
    if (what == "look:drone")
    {
        fresh (0.0f, 0.36f, 0.95f, 4);
        return write (studio.take (thing, px (300), px (260), u, 3), file) ? 0 : 1;
    }
    std::puts ("nothing by that name");
    return 1;
}
