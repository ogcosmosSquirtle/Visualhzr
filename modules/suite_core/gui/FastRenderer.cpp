#include "FastRenderer.h"

#if JUCE_INTEL
 #include <emmintrin.h>
#endif

namespace suite::draw
{

namespace
{
    using juce::PixelARGB;
    using juce::PixelRGB;
    using Bitmap = juce::Image::BitmapData;

    //==========================================================================
    //  Loops over pixels.  Amounts go from 0 to 256, so that 256 is the whole and a shift divides.
    //==========================================================================
    inline int amountOf (int alpha255) noexcept     { return alpha255 + (alpha255 >> 7); }

    /** What a stretch of one colour adds to the pixels, and how much of them it keeps. */
    struct Wash
    {
        uint8_t whole[48];              // whole pixels of 3 or of 4 bytes, repeated
        uint16_t add[48];
        int keep = -1;

        void set (const uint8_t* px, int stride, int a, int kept) noexcept
        {
            keep = kept;
            for (int i = 0; i < 48; ++i) { whole[i] = px[i % stride]; add[i] = (uint16_t) (px[i % stride] * a + 128); }
        }
    };

    void washSpan (uint8_t* d, const Wash& wash, int n) noexcept
    {
        if (wash.keep <= 0)
        {
            for (; n >= 48; n -= 48, d += 48) std::memcpy (d, wash.whole, 48);
            std::memcpy (d, wash.whole, (size_t) n);
            return;
        }
        const auto* add = wash.add;
        const int keep = wash.keep;
       #if JUCE_INTEL
        const auto k = _mm_set1_epi16 ((short) keep), zero = _mm_setzero_si128();
        auto block = [&] (uint8_t* to, const uint16_t* plus)
        {
            auto* p = reinterpret_cast<__m128i*> (to);
            const auto x = _mm_loadu_si128 (p);
            const auto lo = _mm_srli_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (x, zero), k), _mm_loadu_si128 (reinterpret_cast<const __m128i*> (plus))), 8);
            const auto hi = _mm_srli_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (x, zero), k), _mm_loadu_si128 (reinterpret_cast<const __m128i*> (plus + 8))), 8);
            _mm_storeu_si128 (p, _mm_packus_epi16 (lo, hi));
        };
        for (; n >= 48; n -= 48, d += 48) { block (d, add); block (d + 16, add + 16); block (d + 32, add + 32); }
        for (; n >= 16; n -= 16, d += 16, add += 16) block (d, add);
       #else
        for (; n >= 48; n -= 48, d += 48)
            for (int i = 0; i < 48; ++i) d[i] = (uint8_t) ((d[i] * keep + add[i]) >> 8);
       #endif
        for (int i = 0; i < n; ++i) d[i] = (uint8_t) ((d[i] * keep + add[i]) >> 8);
    }

    /** d = d + (colour - d) x each pixel's own amount; four at a time, and nothing at all where nothing shows. */
    void blendRun (uint8_t* d, int stride, const uint8_t* px, int alpha, const uint16_t* amounts, int n) noexcept
    {
       #if JUCE_INTEL
        const auto zero = _mm_setzero_si128(), full = _mm_set1_epi16 (256), half = _mm_set1_epi16 (128), al = _mm_set1_epi16 ((short) alpha);
        const auto c4 = _mm_setr_epi16 (px[0], px[1], px[2], px[3], px[0], px[1], px[2], px[3]);
        const auto c3a = _mm_setr_epi16 (px[0], px[1], px[2], px[0], px[1], px[2], px[0], px[1]), c3b = _mm_setr_epi16 (px[2], px[0], px[1], px[2], 0, 0, 0, 0);
        auto mix = [&] (__m128i x, __m128i a, __m128i c)
        {
            return _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (x, _mm_sub_epi16 (full, a)), _mm_mullo_epi16 (c, a)), half), 8);
        };
        for (; n >= 6; n -= 4, amounts += 4, d += 4 * stride)           // (6: sixteen bytes are read, twelve belong to these four)
        {
            juce::uint64 four;
            std::memcpy (&four, amounts, 8);
            if (four == 0) continue;
            auto a = _mm_loadl_epi64 (reinterpret_cast<const __m128i*> (amounts));
            if (alpha < 256) a = _mm_srli_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (a, al), half), 8);
            const auto x = _mm_loadu_si128 (reinterpret_cast<const __m128i*> (d));
            const auto lo = _mm_unpacklo_epi8 (x, zero), hi = _mm_unpackhi_epi8 (x, zero);
            if (stride == 4)
            {
                const auto two = _mm_unpacklo_epi16 (a, a);
                _mm_storeu_si128 (reinterpret_cast<__m128i*> (d), _mm_packus_epi16 (mix (lo, _mm_shuffle_epi32 (two, _MM_SHUFFLE (1, 1, 0, 0)), c4),
                                                                                   mix (hi, _mm_shuffle_epi32 (two, _MM_SHUFFLE (3, 3, 2, 2)), c4)));
            }
            else
            {
                const auto a0 = _mm_unpacklo_epi64 (_mm_shufflelo_epi16 (a, _MM_SHUFFLE (1, 0, 0, 0)), _mm_shufflelo_epi16 (a, _MM_SHUFFLE (2, 2, 1, 1)));
                const auto a1 = _mm_shufflelo_epi16 (a, _MM_SHUFFLE (3, 3, 3, 2));
                const auto out = _mm_packus_epi16 (mix (lo, a0, c3a), mix (hi, a1, c3b));
                _mm_storel_epi64 (reinterpret_cast<__m128i*> (d), out);
                const int last = _mm_cvtsi128_si32 (_mm_srli_si128 (out, 8));
                std::memcpy (d + 8, &last, 4);
            }
        }
       #endif
        for (; n > 0; --n, ++amounts, d += stride)
        {
            const int a = (*amounts * alpha + 128) >> 8, keep = 256 - a;
            if (a == 0) continue;
            for (int k = 0; k < stride; ++k) d[k] = (uint8_t) ((d[k] * keep + px[k] * a + 128) >> 8);
        }
    }

    /** One premultiplied pixel over another. */
    inline void overWhole3 (uint8_t* d, const PixelARGB& s) noexcept
    {
        const uint32_t sa = s.getAlpha();
        if (sa == 0) return;
        const uint32_t keep = 256 - (sa + (sa >> 7));
        const uint32_t rb = ((uint32_t) d[PixelRGB::indexR] << 16) | d[PixelRGB::indexB];
        const uint32_t mixed = ((rb * keep + 0x00800080u) >> 8) & 0x00ff00ffu;
        d[PixelRGB::indexR] = (uint8_t) (s.getRed() + (mixed >> 16));
        d[PixelRGB::indexB] = (uint8_t) (s.getBlue() + (mixed & 0xff));
        d[PixelRGB::indexG] = (uint8_t) (s.getGreen() + ((d[PixelRGB::indexG] * keep + 128) >> 8));
    }

    /** One premultiplied pixel over another, times `a`. */
    template <int stride> inline void over (uint8_t* d, const PixelARGB& s, int a) noexcept
    {
        const int sa = s.getAlpha();
        if (sa == 0) return;
        const int r = (s.getRed() * a + 128) >> 8, g = (s.getGreen() * a + 128) >> 8, b = (s.getBlue() * a + 128) >> 8;
        const int keep = 256 - ((amountOf (sa) * a + 128) >> 8);
        if constexpr (stride == 3)
        {
            d[PixelRGB::indexR] = (uint8_t) juce::jmin (255, r + ((d[PixelRGB::indexR] * keep + 128) >> 8));
            d[PixelRGB::indexG] = (uint8_t) juce::jmin (255, g + ((d[PixelRGB::indexG] * keep + 128) >> 8));
            d[PixelRGB::indexB] = (uint8_t) juce::jmin (255, b + ((d[PixelRGB::indexB] * keep + 128) >> 8));
        }
        else
        {
            d[PixelARGB::indexR] = (uint8_t) juce::jmin (255, r + ((d[PixelARGB::indexR] * keep + 128) >> 8));
            d[PixelARGB::indexG] = (uint8_t) juce::jmin (255, g + ((d[PixelARGB::indexG] * keep + 128) >> 8));
            d[PixelARGB::indexB] = (uint8_t) juce::jmin (255, b + ((d[PixelARGB::indexB] * keep + 128) >> 8));
            d[PixelARGB::indexA] = (uint8_t) juce::jmin (255, ((sa * a + 128) >> 8) + ((d[PixelARGB::indexA] * keep + 128) >> 8));
        }
    }

    /** A row of a picture (3 or 4 bytes a pixel) over a row of the target, times `a`. */
    void layRow (uint8_t* d, int dStride, const uint8_t* s, int sStride, int n, int a) noexcept
    {
        if (a <= 0 || n <= 0) return;
        if (sStride == 3)
        {
            if (dStride == 3)
            {
                if (a >= 256) { std::memcpy (d, s, (size_t) n * 3); return; }
                const int keep = 256 - a;
                for (int i = 0; i < n * 3; ++i) d[i] = (uint8_t) ((d[i] * keep + s[i] * a + 128) >> 8);
                return;
            }
            const int keep = 256 - a;
            if constexpr ((int) PixelARGB::indexB == (int) PixelRGB::indexB && (int) PixelARGB::indexR == (int) PixelRGB::indexR && (int) PixelARGB::indexA == 3 && JUCE_LITTLE_ENDIAN)
                if (a >= 256)           // the same three bytes and a full fourth (all but the last pixel: four are read at a time)
                {
                    for (; n > 1; --n, d += 4, s += 3)
                    {
                        uint32_t v;
                        std::memcpy (&v, s, 4);
                        v |= 0xff000000u;
                        std::memcpy (d, &v, 4);
                    }
                }
            if (a >= 256)
                for (int i = 0; i < n; ++i, d += 4, s += 3)
                {
                    d[PixelARGB::indexR] = s[PixelRGB::indexR]; d[PixelARGB::indexG] = s[PixelRGB::indexG];
                    d[PixelARGB::indexB] = s[PixelRGB::indexB]; d[PixelARGB::indexA] = 255;
                }
            else
                for (int i = 0; i < n; ++i, d += 4, s += 3)
                {
                    d[PixelARGB::indexR] = (uint8_t) ((d[PixelARGB::indexR] * keep + s[PixelRGB::indexR] * a + 128) >> 8);
                    d[PixelARGB::indexG] = (uint8_t) ((d[PixelARGB::indexG] * keep + s[PixelRGB::indexG] * a + 128) >> 8);
                    d[PixelARGB::indexB] = (uint8_t) ((d[PixelARGB::indexB] * keep + s[PixelRGB::indexB] * a + 128) >> 8);
                    d[PixelARGB::indexA] = (uint8_t) ((d[PixelARGB::indexA] * keep + 255 * a + 128) >> 8);
                }
            return;
        }
        const auto* sp = reinterpret_cast<const PixelARGB*> (s);
        if (dStride == 3)
        {
            if (a >= 256) for (int i = 0; i < n; ++i, d += 3) overWhole3 (d, sp[i]);
            else          for (int i = 0; i < n; ++i, d += 3) over<3> (d, sp[i], a);
            return;
        }
       #if JUCE_INTEL
        if (a >= 256)
        {
            static_assert ((int) PixelARGB::indexA == 3);
            const auto zero = _mm_setzero_si128(), white = _mm_set1_epi8 (-1), full = _mm_set1_epi16 (256), half = _mm_set1_epi16 (128);
            auto keepOf = [&] (__m128i px)              // 256 - alpha (0..256), in every channel of its pixel
            {
                auto al = _mm_shufflehi_epi16 (_mm_shufflelo_epi16 (px, 0xff), 0xff);
                return _mm_sub_epi16 (full, _mm_add_epi16 (al, _mm_srli_epi16 (al, 7)));
            };
            for (; n >= 4; n -= 4, d += 16, sp += 4)
            {
                const auto x = _mm_loadu_si128 (reinterpret_cast<const __m128i*> (sp));
                if (_mm_movemask_epi8 (_mm_cmpeq_epi8 (x, zero)) == 0xffff) continue;
                if ((_mm_movemask_epi8 (_mm_cmpeq_epi8 (x, white)) & 0x8888) == 0x8888) { _mm_storeu_si128 (reinterpret_cast<__m128i*> (d), x); continue; }     // four that hide what is there
                const auto y = _mm_loadu_si128 (reinterpret_cast<const __m128i*> (d));
                const auto sl = _mm_unpacklo_epi8 (x, zero), sh = _mm_unpackhi_epi8 (x, zero);
                const auto lo = _mm_srli_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (y, zero), keepOf (sl)), half), 8);
                const auto hi = _mm_srli_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (y, zero), keepOf (sh)), half), 8);
                _mm_storeu_si128 (reinterpret_cast<__m128i*> (d), _mm_adds_epu8 (_mm_packus_epi16 (lo, hi), x));
            }
        }
       #endif
        for (int i = 0; i < n; ++i, d += 4) over<4> (d, sp[i], a);
    }

    struct Column { int at, next, amount; };

    /** A row of a picture made as wide as it is shown (`out` has room for one more pixel). */
    void widenRow (uint8_t* __restrict out, const uint8_t* __restrict p, const Column* __restrict columns, int n, int stride, bool smooth) noexcept
    {
        if (! smooth)
        {
            for (int i = 0; i < n; ++i, out += stride) std::memcpy (out, p + columns[i].at, 4);
            return;
        }
       #if JUCE_INTEL
        const auto zero = _mm_setzero_si128(), half = _mm_set1_epi32 (128);
        for (int i = 0; i < n; ++i, out += stride)
        {
            int a, b;
            std::memcpy (&a, p + columns[i].at, 4);
            std::memcpy (&b, p + columns[i].next, 4);
            const int w = columns[i].amount;
            const auto both = _mm_unpacklo_epi8 (_mm_unpacklo_epi8 (_mm_cvtsi32_si128 (a), _mm_cvtsi32_si128 (b)), zero);
            const auto sum = _mm_srli_epi32 (_mm_add_epi32 (_mm_madd_epi16 (both, _mm_set1_epi32 ((w << 16) | (256 - w))), half), 8);
            const auto packed = _mm_packs_epi32 (sum, sum);
            const int o = _mm_cvtsi128_si32 (_mm_packus_epi16 (packed, packed));
            std::memcpy (out, &o, 4);
        }
       #else
        for (int i = 0; i < n; ++i, out += stride)
        {
            const uint8_t* a = p + columns[i].at; const uint8_t* b = p + columns[i].next;
            const int w = columns[i].amount, v = 256 - w;
            for (int k = 0; k < 4; ++k) out[k] = (uint8_t) ((a[k] * v + b[k] * w + 128) >> 8);
        }
       #endif
    }

    /** out = a + (b - a) x w, over n bytes. */
    void mixRows (uint8_t* out, const uint8_t* a, const uint8_t* b, int n, int w) noexcept
    {
        const int v = 256 - w;
        int i = 0;
       #if JUCE_INTEL
        const auto wa = _mm_set1_epi16 ((short) v), wb = _mm_set1_epi16 ((short) w), half = _mm_set1_epi16 (128), zero = _mm_setzero_si128();
        for (; i + 16 <= n; i += 16)
        {
            const auto x = _mm_loadu_si128 (reinterpret_cast<const __m128i*> (a + i)), y = _mm_loadu_si128 (reinterpret_cast<const __m128i*> (b + i));
            const auto lo = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (x, zero), wa), _mm_mullo_epi16 (_mm_unpacklo_epi8 (y, zero), wb)), half), 8);
            const auto hi = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (x, zero), wa), _mm_mullo_epi16 (_mm_unpackhi_epi8 (y, zero), wb)), half), 8);
            _mm_storeu_si128 (reinterpret_cast<__m128i*> (out + i), _mm_packus_epi16 (lo, hi));
        }
       #endif
        for (; i < n; ++i) out[i] = (uint8_t) ((a[i] * v + b[i] * w + 128) >> 8);
    }

    //==========================================================================
    /** How much of each pixel a shape covers.  Every edge adds, in the pixels it crosses, the change of coverage
        from there to the right; a running sum along the row then gives the exact area. Rows and pixels that no
        edge touches cost next to nothing, and there is nothing to sort. */
    struct Coverage
    {
        std::vector<float> change;                  // always zero between two shapes
        struct Row { int from, to; };
        std::vector<Row> rows;
        std::vector<uint16_t> amounts;
        int w = 0, h = 0, stride = 0;

        void begin (int width, int height)
        {
            w = width; h = height; stride = w + 2;
            if (change.size() < (size_t) stride * (size_t) h) change.resize ((size_t) stride * (size_t) h, 0.0f);
            if (amounts.size() < (size_t) stride + 8) amounts.resize ((size_t) stride + 8);
            rows.assign ((size_t) h, { std::numeric_limits<int>::max(), -1 });
        }

        void edge (float x0, float y0, float x1, float y1) noexcept
        {
            float dir = 1.0f;
            if (y0 > y1) { std::swap (x0, x1); std::swap (y0, y1); dir = -1.0f; }
            const auto W = (float) w, H = (float) h;
            if (! (y1 > y0) || y1 <= 0.0f || y0 >= H) return;
            const float slope = (x1 - x0) / (y1 - y0);
            if (y0 < 0.0f) { x0 -= y0 * slope; y0 = 0.0f; }
            if (y1 > H)    { x1 -= (y1 - H) * slope; y1 = H; }
            if (x0 >= W && x1 >= W) return;                                             // nothing to its right shows
            if (x0 <= 0.0f && x1 <= 0.0f) { walk (0.0f, y0, y1, 0.0f, dir); return; }     // all of the row is to its right
            if (x0 < 0.0f)      { const float y = juce::jlimit (y0, y1, y0 - x0 / slope); walk (0.0f, y0, y, 0.0f, dir); x0 = 0.0f; y0 = y; }
            else if (x1 < 0.0f) { const float y = juce::jlimit (y0, y1, y0 - x0 / slope); walk (0.0f, y, y1, 0.0f, dir); y1 = y; }
            if (x0 > W)         { const float y = juce::jlimit (y0, y1, y0 + (W - x0) / slope); x0 = W; y0 = y; }
            else if (x1 > W)    { y1 = juce::jlimit (y0, y1, y0 + (W - x0) / slope); }
            walk (x0, y0, y1, slope, dir);
        }

        void walk (float x, float y0, float y1, float slope, float dir) noexcept
        {
            if (! (y1 > y0)) return;
            const auto W = (float) w;
            auto up = [] (float v) noexcept { const int i = (int) v; return (float) i < v ? i + 1 : i; };       // (never negative here)
            const int last = juce::jmin (h, up (y1));
            for (int y = (int) y0; y < last; ++y)
            {
                const float dy = juce::jmin ((float) (y + 1), y1) - juce::jmax ((float) y, y0);
                const float next = juce::jlimit (0.0f, W, x + slope * dy);
                const float d = dy * dir;
                const float xa = juce::jmin (x, next), xb = juce::jmax (x, next);
                const int ia = (int) xa, ib = up (xb);
                float* c = change.data() + (size_t) y * (size_t) stride;
                auto& row = rows[(size_t) y];
                row.from = juce::jmin (row.from, ia);
                row.to = juce::jmax (row.to, juce::jmax (ib, ia + 1));
                if (ib <= ia + 1)
                {
                    const float left = 0.5f * (xa + xb) - (float) ia;
                    c[ia]     += d * (1.0f - left);
                    c[ia + 1] += d * left;
                }
                else
                {
                    const float s = 1.0f / (xb - xa), f0 = xa - (float) ia, f1 = xb - (float) (ib - 1);
                    const float first = 0.5f * s * (1.0f - f0) * (1.0f - f0), end = 0.5f * s * f1 * f1;
                    c[ia] += d * first;
                    if (ib == ia + 2)
                        c[ia + 1] += d * (1.0f - first - end);
                    else
                    {
                        const float second = s * (1.5f - f0);
                        c[ia + 1] += d * (second - first);
                        for (int i = ia + 2; i < ib - 1; ++i) c[i] += d * s;
                        c[ib - 1] += d * (1.0f - (second + (float) (ib - ia - 3) * s) - end);
                    }
                    c[ib] += d * end;
                }
                x = next;
            }
        }

        static int amount (float sum, bool nonZero) noexcept
        {
            float v = std::abs (sum);
            if (! nonZero) { v = std::fmod (v, 2.0f); if (v > 1.0f) v = 2.0f - v; }
            return juce::jmin (256, (int) (v * 256.0f + 0.5f));
        }

        /** Hands over what is covered: `same (y, from, to, amount)` for a stretch, `run (y, from, to, amounts)` else.
            It goes in fours: most of them hold no change, and those cost one look. */
        template <typename Same, typename Run> void finish (bool nonZero, Same&& same, Run&& run)
        {
            for (int y = 0; y < h; ++y)
            {
                const auto row = rows[(size_t) y];
                if (row.to < 0) continue;
                float* c = change.data() + (size_t) y * (size_t) stride;
                const int end = juce::jmin (row.to + 1, stride);            // one past the last change
                float sum = 0.0f;
                int x = row.from, start = x, now = 0;
                auto flush = [&] (int to) { to = juce::jmin (to, w); if (to > start) run (y, start, to, (const uint16_t*) amounts.data() + start); };
                auto still = [&c] (int i) { juce::uint64 v[2]; std::memcpy (v, c + i, 16); return (v[0] | v[1]) == 0; };
                while (x + 4 <= end)
                {
                    if (still (x))
                    {
                        int e = x + 4;
                        while (e + 4 <= end && still (e)) e += 4;
                        if (e - x >= 16 || now == 0)
                        {
                            flush (x);
                            if (now > 0 && x < w) same (y, x, juce::jmin (e, w), now);
                            start = e;
                        }
                        else std::fill (amounts.begin() + x, amounts.begin() + e, (uint16_t) now);
                        x = e;
                        continue;
                    }
                   #if JUCE_INTEL
                    if (nonZero)
                    {
                        auto v = _mm_loadu_ps (c + x);
                        _mm_storeu_ps (c + x, _mm_setzero_ps());
                        v = _mm_add_ps (v, _mm_castsi128_ps (_mm_slli_si128 (_mm_castps_si128 (v), 4)));
                        v = _mm_add_ps (v, _mm_castsi128_ps (_mm_slli_si128 (_mm_castps_si128 (v), 8)));
                        v = _mm_add_ps (v, _mm_set1_ps (sum));
                        sum = _mm_cvtss_f32 (_mm_shuffle_ps (v, v, _MM_SHUFFLE (3, 3, 3, 3)));
                        const auto whole = _mm_min_ps (_mm_andnot_ps (_mm_set1_ps (-0.0f), v), _mm_set1_ps (1.0f));
                        const auto i32 = _mm_cvttps_epi32 (_mm_add_ps (_mm_mul_ps (whole, _mm_set1_ps (256.0f)), _mm_set1_ps (0.5f)));
                        _mm_storel_epi64 (reinterpret_cast<__m128i*> (amounts.data() + x), _mm_packs_epi32 (i32, i32));
                        x += 4;
                        now = amounts[(size_t) x - 1];
                        continue;
                    }
                   #endif
                    for (const int to = x + 4; x < to; ++x)
                    {
                        sum += c[x];
                        c[x] = 0.0f;
                        amounts[(size_t) x] = (uint16_t) amount (sum, nonZero);
                    }
                    now = amounts[(size_t) x - 1];
                }
                for (; x < end; ++x)
                {
                    sum += c[x];
                    c[x] = 0.0f;
                    now = amount (sum, nonZero);
                    amounts[(size_t) x] = (uint16_t) now;
                }
                flush (end);
                if (now > 0 && end < w) same (y, end, w, now);              // it goes on beyond the right edge
            }
        }
    };

    /** The edges of a path, in pixels from the corner of the box; every part of it closed. */
    void addEdges (Coverage& cov, const juce::Path& path, const juce::AffineTransform& xf)
    {
        float sx = 0, sy = 0, x = 0, y = 0;
        juce::Path::Iterator it (path);
        auto at = [&xf] (float& px, float& py) { xf.transformPoint (px, py); };
        while (it.next())
        {
            switch (it.elementType)
            {
                case juce::Path::Iterator::startNewSubPath:
                    cov.edge (x, y, sx, sy);
                    sx = it.x1; sy = it.y1; at (sx, sy); x = sx; y = sy;
                    break;
                case juce::Path::Iterator::lineTo:
                {
                    float nx = it.x1, ny = it.y1; at (nx, ny);
                    cov.edge (x, y, nx, ny); x = nx; y = ny;
                    break;
                }
                case juce::Path::Iterator::quadraticTo:
                {
                    float cx = it.x1, cy = it.y1, nx = it.x2, ny = it.y2; at (cx, cy); at (nx, ny);
                    // as many pieces as keep them within a tenth of a pixel of the curve
                    const float bend = std::abs (x - 2.0f * cx + nx) + std::abs (y - 2.0f * cy + ny);
                    const int n = juce::jlimit (1, 64, (int) std::ceil (std::sqrt (bend * 2.5f)));
                    const float x0 = x, y0 = y;
                    for (int i = 1; i <= n; ++i)
                    {
                        const float t = (float) i / (float) n, u = 1.0f - t;
                        const float qx = i == n ? nx : u * u * x0 + 2.0f * u * t * cx + t * t * nx, qy = i == n ? ny : u * u * y0 + 2.0f * u * t * cy + t * t * ny;
                        cov.edge (x, y, qx, qy); x = qx; y = qy;
                    }
                    break;
                }
                case juce::Path::Iterator::cubicTo:
                {
                    float ax = it.x1, ay = it.y1, bx = it.x2, by = it.y2, nx = it.x3, ny = it.y3; at (ax, ay); at (bx, by); at (nx, ny);
                    const float bend = juce::jmax (std::abs (x - 2.0f * ax + bx) + std::abs (y - 2.0f * ay + by), std::abs (ax - 2.0f * bx + nx) + std::abs (ay - 2.0f * by + ny));
                    const int n = juce::jlimit (1, 96, (int) std::ceil (std::sqrt (bend * 7.5f)));
                    const float x0 = x, y0 = y;
                    for (int i = 1; i <= n; ++i)
                    {
                        const float t = (float) i / (float) n, u = 1.0f - t, k0 = u * u * u, k1 = 3.0f * u * u * t, k2 = 3.0f * u * t * t, k3 = t * t * t;
                        const float qx = i == n ? nx : k0 * x0 + k1 * ax + k2 * bx + k3 * nx, qy = i == n ? ny : k0 * y0 + k1 * ay + k2 * by + k3 * ny;
                        cov.edge (x, y, qx, qy); x = qx; y = qy;
                    }
                    break;
                }
                case juce::Path::Iterator::closePath:
                    cov.edge (x, y, sx, sy); x = sx; y = sy;
                    break;
            }
        }
        cov.edge (x, y, sx, sy);
    }

    /** A row of a picture, times `a` and times the clip. */
    void layPixels (uint8_t* d, int dStride, const uint8_t* s, int sStride, int n, int a, const uint16_t* mask) noexcept
    {
        if (mask == nullptr) { layRow (d, dStride, s, sStride, n, a); return; }
        for (int i = 0; i < n; ++i) layRow (d + i * dStride, dStride, s + i * sStride, sStride, 1, (a * mask[i] + 128) >> 8);
    }

    bool level (const juce::AffineTransform& t) noexcept      { return juce::exactlyEqual (t.mat01, 0.0f) && juce::exactlyEqual (t.mat10, 0.0f); }
    bool straight (const juce::AffineTransform& t) noexcept   { return level (t) && t.mat00 > 0.0f && t.mat11 > 0.0f; }

    //==========================================================================
    //  What a shape is filled with
    //==========================================================================
    struct PlainInk
    {
        int stride, alpha;
        uint8_t px[4] {};
        mutable Wash wash;              // for the amount asked last: nearly always the same one
        mutable int washed = -1;

        PlainInk (juce::Colour c, int s) : stride (s), alpha (amountOf (c.getAlpha()))
        {
            if (s == 3) { px[PixelRGB::indexR] = c.getRed(); px[PixelRGB::indexG] = c.getGreen(); px[PixelRGB::indexB] = c.getBlue(); }
            else        { px[PixelARGB::indexR] = c.getRed(); px[PixelARGB::indexG] = c.getGreen(); px[PixelARGB::indexB] = c.getBlue(); px[PixelARGB::indexA] = 255; }
        }
        void stretch (uint8_t* d, int, int, int n, int amount) const noexcept
        {
            if (amount != washed)
            {
                const int a = (amount * alpha + 128) >> 8;
                if (n <= 12)                // a dot: not worth preparing for
                {
                    const int keep = 256 - a;
                    int add[4];
                    for (int k = 0; k < stride; ++k) add[k] = px[k] * a + 128;
                    for (; n > 0; --n, d += stride)
                        for (int k = 0; k < stride; ++k) d[k] = (uint8_t) ((d[k] * keep + add[k]) >> 8);
                    return;
                }
                wash.set (px, stride, a, 256 - a);
                washed = amount;
            }
            washSpan (d, wash, n * stride);
        }
        void run (uint8_t* d, int, int, int n, const uint16_t* amounts) const noexcept     { blendRun (d, stride, px, alpha, amounts, n); }
    };

    /** The place of each pixel in a gradient goes along the row in even steps. */
    struct GradientInk
    {
        static constexpr int entries = 512;
        PixelARGB table[entries];
        juce::AffineTransform toUser;
        juce::Point<float> p1, v;
        float norm = 0.0f;
        int stride;
        bool radial;

        static bool possible (const juce::FillType& f)
        {
            const auto v = f.gradient->point2 - f.gradient->point1;
            return v.x * v.x + v.y * v.y > 1.0e-9f && f.gradient->getNumColours() > 1;
        }
        GradientInk (const juce::FillType& f, const juce::AffineTransform& xf, int s)
            : toUser (f.transform.followedBy (xf).inverted()), p1 (f.gradient->point1), v (f.gradient->point2 - f.gradient->point1), stride (s), radial (f.gradient->isRadial)
        {
            const float len2 = v.x * v.x + v.y * v.y;
            norm = radial ? (float) (entries - 1) / std::sqrt (len2) : (float) (entries - 1) / len2;
            if (f.getOpacity() < 1.0f) { auto g2 = *f.gradient; g2.multiplyOpacity (f.getOpacity()); g2.createLookupTable (table, entries); }
            else                       f.gradient->createLookupTable (table, entries);
        }
        template <typename At> void each (uint8_t* d, int x, int y, int n, At&& at) const noexcept
        {
            float ux = (float) x + 0.5f, uy = (float) y + 0.5f;
            toUser.transformPoint (ux, uy);
            ux -= p1.x; uy -= p1.y;
            for (int i = 0; i < n; ++i, d += stride)
            {
                const float px = ux + (float) i * toUser.mat00, py = uy + (float) i * toUser.mat10;
                const float place = (radial ? std::sqrt (px * px + py * py) : px * v.x + py * v.y) * norm;
                const auto& c = table[place <= 0.0f ? 0 : (place >= (float) (entries - 1) ? entries - 1 : (int) (place + 0.5f))];
                if (stride == 3) over<3> (d, c, at (i)); else over<4> (d, c, at (i));
            }
        }
        void stretch (uint8_t* d, int x, int y, int n, int amount) const noexcept
        {
            if (! radial && std::abs (toUser.mat00 * v.x + toUser.mat10 * v.y) * norm * (float) n < 0.5f)       // from top to bottom: one colour a row
            {
                float ux = (float) x + 0.5f, uy = (float) y + 0.5f;
                toUser.transformPoint (ux, uy);
                const auto& c = table[juce::jlimit (0, entries - 1, (int) (((ux - p1.x) * v.x + (uy - p1.y) * v.y) * norm + 0.5f))];
                uint8_t px[4] {};
                if (stride == 3) { px[PixelRGB::indexR] = c.getRed(); px[PixelRGB::indexG] = c.getGreen(); px[PixelRGB::indexB] = c.getBlue(); }
                else             { px[PixelARGB::indexR] = c.getRed(); px[PixelARGB::indexG] = c.getGreen(); px[PixelARGB::indexB] = c.getBlue(); px[PixelARGB::indexA] = c.getAlpha(); }
                Wash wash;
                wash.set (px, stride, amount, 256 - ((amountOf (c.getAlpha()) * amount + 128) >> 8));
                washSpan (d, wash, n * stride);
                return;
            }
            if (amount >= 256 && n >= 8) { whole (d, x, y, n); return; }
            each (d, x, y, n, [amount] (int) { return amount; });
        }
        /** The same as each() at the full amount: first the colours of a piece of the row, then all of them laid down at once. */
        void whole (uint8_t* d, int x, int y, int n) const noexcept
        {
            float ux = (float) x + 0.5f, uy = (float) y + 0.5f;
            toUser.transformPoint (ux, uy);
            ux -= p1.x; uy -= p1.y;
            PixelARGB colours[256];
            for (int done = 0; done < n;)
            {
                const int k = juce::jmin (256, n - done);
                int i = 0;
               #if JUCE_INTEL
                const auto dx = _mm_set1_ps (toUser.mat00), dy = _mm_set1_ps (toUser.mat10), vx = _mm_set1_ps (v.x), vy = _mm_set1_ps (v.y);
                const auto ux4 = _mm_set1_ps (ux), uy4 = _mm_set1_ps (uy), norm4 = _mm_set1_ps (norm), last = _mm_set1_ps ((float) (entries - 1)), half = _mm_set1_ps (0.5f);
                auto at = _mm_add_ps (_mm_set1_ps ((float) done), _mm_setr_ps (0.0f, 1.0f, 2.0f, 3.0f));
                for (; i + 4 <= k; i += 4, at = _mm_add_ps (at, _mm_set1_ps (4.0f)))
                {
                    const auto px = _mm_add_ps (ux4, _mm_mul_ps (at, dx)), py = _mm_add_ps (uy4, _mm_mul_ps (at, dy));
                    auto place = radial ? _mm_sqrt_ps (_mm_add_ps (_mm_mul_ps (px, px), _mm_mul_ps (py, py))) : _mm_add_ps (_mm_mul_ps (px, vx), _mm_mul_ps (py, vy));
                    place = _mm_min_ps (_mm_max_ps (_mm_mul_ps (place, norm4), _mm_setzero_ps()), last);
                    alignas (16) int index[4];
                    _mm_store_si128 (reinterpret_cast<__m128i*> (index), _mm_cvttps_epi32 (_mm_add_ps (place, half)));
                    for (int j = 0; j < 4; ++j) colours[i + j] = table[index[j]];
                }
               #endif
                for (; i < k; ++i)
                {
                    const float px = ux + (float) (done + i) * toUser.mat00, py = uy + (float) (done + i) * toUser.mat10;
                    const float place = (radial ? std::sqrt (px * px + py * py) : px * v.x + py * v.y) * norm;
                    colours[i] = table[place <= 0.0f ? 0 : (place >= (float) (entries - 1) ? entries - 1 : (int) (place + 0.5f))];
                }
                layRow (d + done * stride, stride, reinterpret_cast<const uint8_t*> (colours), 4, k, 256);
                done += k;
            }
        }
        void run (uint8_t* d, int x, int y, int n, const uint16_t* amounts) const noexcept  { each (d, x, y, n, [amounts] (int i) { return (int) amounts[i]; }); }
    };

    /** A picture repeated in both directions, pixel on pixel. */
    struct TileInk
    {
        const Bitmap tile;
        int left = 0, top = 0, stride, alpha;
        // its rows times the amount asked, each worked out once: whole rows are then laid down four pixels at a time
        mutable std::vector<uint8_t> faint, have;
        mutable int faintAmount = -1;

        static bool possible (const juce::FillType& f, const juce::AffineTransform& xf)
        {
            if (! f.isTiledImage() || ! f.image.isValid() || f.image.isSingleChannel()) return false;
            const auto t = f.transform.followedBy (xf);
            auto whole = [] (float v) { return std::abs (v) < 1.0e6f && std::abs (v - std::round (v)) < 0.001f; };
            return std::abs (t.mat00 - 1.0f) + std::abs (t.mat11 - 1.0f) + std::abs (t.mat01) + std::abs (t.mat10) < 1.0e-5f && whole (t.mat02) && whole (t.mat12);
        }
        TileInk (const juce::FillType& f, const juce::AffineTransform& xf, int s) : tile (f.image, Bitmap::readOnly), stride (s), alpha (amountOf (f.colour.getAlpha()))
        {
            const auto t = f.transform.followedBy (xf);
            left = juce::roundToInt (t.mat02); top = juce::roundToInt (t.mat12);
        }
        /** Row y from x on, one piece of the tile after the other. */
        template <typename Fn> void pieces (int x, int y, int n, Fn&& fn) const
        {
            const auto* row = tile.getLinePointer (juce::negativeAwareModulo (y - top, tile.height));
            int from = juce::negativeAwareModulo (x - left, tile.width);
            for (int done = 0; done < n; from = 0)
            {
                const int k = juce::jmin (n - done, tile.width - from);
                fn (done, row + from * tile.pixelStride, k);
                done += k;
            }
        }
        void stretch (uint8_t* d, int x, int y, int n, int amount) const
        {
            const int a = (amount * alpha + 128) >> 8;
            if (a <= 0) return;
            if (a >= 256 || tile.pixelStride != 4 || n < tile.width / 2)
            {
                pieces (x, y, n, [&] (int at, const uint8_t* s, int k) { layRow (d + at * stride, stride, s, tile.pixelStride, k, a); });
                return;
            }
            const int bytes = tile.width * 4, row = juce::negativeAwareModulo (y - top, tile.height);
            if (faintAmount != a) { faintAmount = a; faint.resize ((size_t) (bytes * tile.height)); have.assign ((size_t) tile.height, 0); }
            auto* f = faint.data() + (size_t) row * (size_t) bytes;
            const auto* whole = tile.getLinePointer (row);
            if (! std::exchange (have[(size_t) row], (uint8_t) 1))
                for (int i = 0; i < bytes; ++i) f[i] = (uint8_t) ((whole[i] * a + 128) >> 8);
            pieces (x, y, n, [&] (int at, const uint8_t* s, int k) { layRow (d + at * stride, stride, f + (s - whole), 4, k, 256); });
        }
        void run (uint8_t* d, int x, int y, int n, const uint16_t* amounts) const
        {
            pieces (x, y, n, [&] (int at, const uint8_t* s, int k) { layPixels (d + at * stride, stride, s, tile.pixelStride, k, alpha, amounts + at); });
        }
    };

    bool canInk (const juce::FillType& f, const juce::AffineTransform& xf)
    {
        return f.isColour() || (f.isGradient() && GradientInk::possible (f)) || TileInk::possible (f, xf);
    }

    Coverage& coverage()     { thread_local Coverage c; return c; }

    /** The pixels a path may touch, inside `limits`. */
    juce::Rectangle<int> boxOf (const juce::Path& path, const juce::AffineTransform& toPixels, juce::Rectangle<int> limits)
    {
        const auto r = path.getBoundsTransformed (toPixels);
        if (! (std::isfinite (r.getX()) && std::isfinite (r.getY()) && std::isfinite (r.getWidth()) && std::isfinite (r.getHeight()))) return {};
        return r.getIntersection (limits.toFloat()).getSmallestIntegerContainer().getIntersection (limits);
    }
}

//==============================================================================
struct FastRenderer::Mask
{
    struct Row { int from = 0, fullFrom = 0, fullTo = 0, to = 0, left = 0, right = 0; };
    juce::Rectangle<int> box;
    std::vector<Row> rows;
    std::vector<uint16_t> amounts;                                      // of the pixels outside the stretch that shows whole
    std::vector<std::pair<juce::Path, juce::AffineTransform>> shapes;   // for JUCE's renderer, if it is needed

    int at (int x, int y) const noexcept
    {
        const auto& r = rows[(size_t) (y - box.getY())];
        if (x < r.from || x >= r.to) return 0;
        if (x < r.fullFrom) return amounts[(size_t) (r.left + x - r.from)];
        return x < r.fullTo ? 256 : amounts[(size_t) (r.right + x - r.fullTo)];
    }

    static std::shared_ptr<const Mask> make (const juce::Path& path, const juce::AffineTransform& toPixels, juce::Rectangle<int> box, const std::shared_ptr<const Mask>& old)
    {
        auto m = std::make_shared<Mask>();
        m->box = box;
        m->rows.resize ((size_t) box.getHeight());
        if (old != nullptr) m->shapes = old->shapes;
        m->shapes.emplace_back (path, toPixels);
        auto& cov = coverage();
        cov.begin (box.getWidth(), box.getHeight());
        addEdges (cov, path, toPixels.translated ((float) -box.getX(), (float) -box.getY()));
        std::vector<uint16_t> line ((size_t) box.getWidth(), 0);
        int y = -1, from = 0, to = 0, fullFrom = 0, fullTo = 0;
        auto endRow = [&]
        {
            if (y < 0) return;
            auto& r = m->rows[(size_t) y];
            const int by = y + box.getY(), bx = box.getX();
            int f0 = fullFrom, f1 = fullTo;
            if (old != nullptr)                 // what shows whole through both; the rest pixel by pixel
            {
                const auto& o = old->rows[(size_t) (by - old->box.getY())];
                f0 = juce::jmax (f0, o.fullFrom - bx); f1 = juce::jmin (f1, o.fullTo - bx);
            }
            if (f1 <= f0) f0 = f1 = to;
            r.from = from + bx; r.to = to + bx; r.fullFrom = f0 + bx; r.fullTo = f1 + bx;
            auto keep = [&] (int a, int b)
            {
                const int start = (int) m->amounts.size();
                for (int x = a; x < b; ++x)
                {
                    const int v = x >= fullFrom && x < fullTo ? 256 : line[(size_t) x];
                    m->amounts.push_back ((uint16_t) (old != nullptr ? (v * old->at (x + bx, by) + 128) >> 8 : v));
                }
                return start;
            };
            r.left = keep (from, f0);
            r.right = keep (f1, to);
            for (int x = from; x < juce::jmin (to, fullFrom); ++x) line[(size_t) x] = 0;
            for (int x = juce::jmax (from, fullTo); x < to; ++x) line[(size_t) x] = 0;
            fullFrom = fullTo = 0;
        };
        auto begin = [&] (int row, int a) { if (row != y) { endRow(); y = row; from = a; } };
        cov.finish (path.isUsingNonZeroWinding(),
            [&] (int row, int a, int b, int amount)
            {
                begin (row, a);
                to = b;
                if (amount == 256 && b - a > fullTo - fullFrom)
                {
                    std::fill (line.begin() + fullFrom, line.begin() + fullTo, (uint16_t) 256);     // the one before was not the longest
                    fullFrom = a; fullTo = b;
                }
                else std::fill (line.begin() + a, line.begin() + b, (uint16_t) amount);
            },
            [&] (int row, int a, int b, const uint16_t* amounts)
            {
                begin (row, a);
                to = b;
                std::copy (amounts, amounts + (b - a), line.begin() + a);
            });
        endRow();
        return m;
    }
};

//==============================================================================
FastRenderer::FastRenderer (const juce::Image& image, bool any)
    : Base (image), target (image), anyThread (any)                                         { init ({}, image.getBounds()); }

FastRenderer::FastRenderer (const juce::Image& image, juce::Point<int> origin, const juce::RectangleList<int>& clip, bool any)
    : Base (image, origin, clip), target (image), baseOrigin (origin), anyThread (any)      { init (origin, clip); }

FastRenderer::~FastRenderer() = default;

void FastRenderer::init (juce::Point<int> origin, const juce::RectangleList<int>& clip)
{
    pixels = std::make_unique<Bitmap> (target, Bitmap::readWrite);
    states.reserve (16);
    states.push_back ({});
    now().xf = juce::AffineTransform::translation (origin);
    now().fill = juce::FillType (juce::Colours::black);
    if (! ((pixels->pixelFormat == juce::Image::RGB && pixels->pixelStride == 3) || (pixels->pixelFormat == juce::Image::ARGB && pixels->pixelStride == 4)))
    {
        now().inBase = true;            // a format we do not know: JUCE's renderer does it all
        return;
    }
    auto c = clip;
    c.clipTo (target.getBounds());
    setClip (std::move (c));
}

void FastRenderer::setClip (juce::RectangleList<int> list)
{
    auto& s = now();
    s.bounds = list.getBounds();
    s.parts = list.getNumRectangles() > 1 ? std::make_shared<const juce::RectangleList<int>> (std::move (list)) : nullptr;
}

void FastRenderer::prepareBase()
{
    const auto& s = now();
    const auto back = juce::AffineTransform::translation (-baseOrigin);
    Base::saveState();
    auto list = s.parts != nullptr ? *s.parts : juce::RectangleList<int> (s.bounds);
    list.offsetAll (-baseOrigin);
    Base::clipToRectangleList (list);
    if (s.mask != nullptr)
        for (const auto& [path, toPixels] : s.mask->shapes) Base::clipToPath (path, toPixels.followedBy (back));
    Base::addTransform (s.xf.followedBy (back));
    Base::setFill (s.fill);
    Base::setInterpolationQuality (s.quality);
    Base::setImageBlendMode (s.blend);
    Base::setFont (s.font);
}

template <typename Fn> void FastRenderer::withBase (Fn&& fn)
{
    prepareBase();
    fn();
    Base::restoreState();
}

template <typename Fn> void FastRenderer::forEachPart (int y, int from, int to, Fn&& fn) const
{
    const auto& s = now();
    auto part = [&] (int a, int b)
    {
        if (b <= a) return;
        if (s.mask == nullptr) { fn (a, b, (const uint16_t*) nullptr); return; }
        const auto& r = s.mask->rows[(size_t) (y - s.mask->box.getY())];
        const auto* amounts = s.mask->amounts.data();
        a = juce::jmax (a, r.from); b = juce::jmin (b, r.to);
        if (int e = juce::jmin (b, r.fullFrom); e > a) { fn (a, e, amounts + r.left + (a - r.from)); a = e; }
        if (int e = juce::jmin (b, r.fullTo); e > a)   { fn (a, e, (const uint16_t*) nullptr); a = e; }
        if (b > a) fn (a, b, amounts + r.right + (a - r.fullTo));
    };
    if (s.parts == nullptr)
    {
        if (y >= s.bounds.getY() && y < s.bounds.getBottom()) part (juce::jmax (from, s.bounds.getX()), juce::jmin (to, s.bounds.getRight()));
    }
    else
        for (const auto& r : *s.parts)
            if (y >= r.getY() && y < r.getBottom()) part (juce::jmax (from, r.getX()), juce::jmin (to, r.getRight()));
}

/** Amounts seen through a clip, for one stretch of a row. */
static const uint16_t* through (const uint16_t* mask, const uint16_t* amounts, int amount, int n)
{
    thread_local std::vector<uint16_t> both;
    if (both.size() < (size_t) n) both.resize ((size_t) n);
    for (int i = 0; i < n; ++i) both[(size_t) i] = (uint16_t) ((mask[i] * (amounts != nullptr ? amounts[i] : amount) + 128) >> 8);
    return both.data();
}

template <typename Ink> void FastRenderer::lay (const Ink& ink, int y, int from, int to, int amount) const
{
    if (amount <= 0) return;
    auto* row = pixels->getLinePointer (y);
    forEachPart (y, from, to, [&] (int a, int b, const uint16_t* mask)
    {
        auto* d = row + a * pixels->pixelStride;
        if (mask == nullptr) ink.stretch (d, a, y, b - a, amount);
        else                 ink.run (d, a, y, b - a, through (mask, nullptr, amount, b - a));
    });
}

template <typename Ink> void FastRenderer::lay (const Ink& ink, int y, int from, int to, const uint16_t* amounts) const
{
    auto* row = pixels->getLinePointer (y);
    forEachPart (y, from, to, [&] (int a, int b, const uint16_t* mask)
    {
        const auto* m = amounts + (a - from);
        ink.run (row + a * pixels->pixelStride, a, y, b - a, mask != nullptr ? through (mask, m, 0, b - a) : m);
    });
}

/** Hands over the ink of this state's fill (only called if canInk). */
template <typename Fn> void FastRenderer::withInk (juce::Rectangle<int>, Fn&& fn) const
{
    const auto& s = now();
    if (s.fill.isColour())          fn (PlainInk (s.fill.colour, pixels->pixelStride));
    else if (s.fill.isTiledImage()) fn (TileInk (s.fill, s.xf, pixels->pixelStride));
    else                            fn (GradientInk (s.fill, s.xf, pixels->pixelStride));
}

//==============================================================================
juce::Rectangle<int> FastRenderer::getClipBounds() const
{
    const auto& s = now();
    if (s.inBase) return Base::getClipBounds();
    if (s.bounds.isEmpty()) return {};
    if (s.xf.isOnlyTranslation()) return s.bounds - juce::Point<int> (juce::roundToInt (s.xf.mat02), juce::roundToInt (s.xf.mat12));
    return s.bounds.toFloat().transformedBy (s.xf.inverted()).getSmallestIntegerContainer();
}
bool FastRenderer::isClipEmpty() const                               { return now().inBase ? Base::isClipEmpty() : now().bounds.isEmpty(); }

void FastRenderer::setOrigin (juce::Point<int> o)
{
    if (now().inBase) { Base::setOrigin (o); return; }
    now().xf = juce::AffineTransform::translation (o).followedBy (now().xf);
}

void FastRenderer::addTransform (const juce::AffineTransform& t)
{
    if (now().inBase) { Base::addTransform (t); return; }
    auto& xf = now().xf;
    xf = t.followedBy (xf);
    if (xf.isOnlyTranslation())         // as good as on a whole pixel: on it
        for (auto* m : { &xf.mat02, &xf.mat12 })
            if (const float r = std::round (*m); std::abs (*m - r) < 0.02f) *m = r;
}

float FastRenderer::getPhysicalPixelScaleFactor() const
{
    const auto& s = now();
    return s.inBase ? Base::getPhysicalPixelScaleFactor() : (s.xf.isOnlyTranslation() ? 1.0f : std::sqrt (std::abs (s.xf.getDeterminant())));
}

bool FastRenderer::clipRegionIntersects (const juce::Rectangle<int>& r)
{
    const auto& s = now();
    if (s.inBase) return Base::clipRegionIntersects (r);
    if (s.bounds.isEmpty()) return false;
    if (! s.xf.isOnlyTranslation()) return getClipBounds().intersects (r);
    const auto box = r.toFloat().translated (s.xf.mat02, s.xf.mat12).getSmallestIntegerContainer();
    return s.parts != nullptr ? s.parts->intersectsRectangle (box) : s.bounds.intersects (box);
}

bool FastRenderer::clipToRectangle (const juce::Rectangle<int>& r)
{
    auto& s = now();
    if (s.inBase) return Base::clipToRectangle (r);
    if (! straight (s.xf))
    {
        juce::Path p;
        p.addRectangle (r);
        clipToPath (p, {});
        return ! isClipEmpty();
    }
    const auto box = r.transformedBy (s.xf);
    if (s.parts == nullptr) s.bounds = s.bounds.getIntersection (box);
    else { auto list = *s.parts; list.clipTo (box); setClip (std::move (list)); }
    return ! s.bounds.isEmpty();
}

bool FastRenderer::clipToRectangleList (const juce::RectangleList<int>& r)
{
    auto& s = now();
    if (s.inBase) return Base::clipToRectangleList (r);
    if (! straight (s.xf)) { clipToPath (r.toPath(), {}); return ! isClipEmpty(); }
    juce::RectangleList<int> list;
    for (const auto& one : r) list.add (one.transformedBy (s.xf));
    if (s.parts == nullptr) list.clipTo (s.bounds); else list.clipTo (*s.parts);
    setClip (std::move (list));
    return ! s.bounds.isEmpty();
}

void FastRenderer::excludeClipRectangle (const juce::Rectangle<int>& r)
{
    auto& s = now();
    if (s.inBase) { Base::excludeClipRectangle (r); return; }
    if (! straight (s.xf))
    {
        juce::Path p;
        p.addRectangle (r.toFloat());
        p.applyTransform (s.xf);
        p.addRectangle (s.bounds.toFloat().expanded (4.0f));
        p.setUsingNonZeroWinding (false);
        clipToPath (p, s.xf.inverted());
        return;
    }
    auto list = s.parts != nullptr ? *s.parts : juce::RectangleList<int> (s.bounds);
    list.subtract (r.transformedBy (s.xf));
    setClip (std::move (list));
}

void FastRenderer::clipToPath (const juce::Path& p, const juce::AffineTransform& t)
{
    auto& s = now();
    if (s.inBase) { Base::clipToPath (p, t); return; }
    const auto toPixels = t.followedBy (s.xf);
    const auto box = boxOf (p, toPixels, s.bounds);
    if (box.isEmpty()) { setClip ({}); s.mask = nullptr; return; }
    s.mask = Mask::make (p, toPixels, box, s.mask);
    if (s.parts == nullptr) s.bounds = box;
    else { auto list = *s.parts; list.clipTo (box); setClip (std::move (list)); }
}

void FastRenderer::clipToImageAlpha (const juce::Image& i, const juce::AffineTransform& t)
{
    if (! now().inBase) { prepareBase(); now().inBase = now().entered = true; }
    Base::clipToImageAlpha (i, t);
}

void FastRenderer::saveState()
{
    if (now().inBase) Base::saveState();
    states.push_back (now());
    now().entered = false;
}

void FastRenderer::restoreState()
{
    if (states.size() < 2) { if (now().inBase) Base::restoreState(); return; }
    if (now().inBase && ! now().entered) Base::restoreState();
    if (now().entered)                   Base::restoreState();
    states.pop_back();
}

void FastRenderer::beginTransparencyLayer (float o)
{
    const bool was = now().inBase;
    if (! was) prepareBase();
    states.push_back (now());
    now().inBase = true;
    now().entered = ! was;
    Base::beginTransparencyLayer (o);
}

void FastRenderer::endTransparencyLayer()
{
    Base::endTransparencyLayer();
    if (now().entered) Base::restoreState();
    if (states.size() > 1) states.pop_back();
}

void FastRenderer::setFill (const juce::FillType& f)                 { if (now().inBase) Base::setFill (f); else now().fill = f; }
void FastRenderer::setOpacity (float o)                              { if (now().inBase) Base::setOpacity (o); else now().fill.setOpacity (o); }
void FastRenderer::setInterpolationQuality (juce::Graphics::ResamplingQuality q)     { if (now().inBase) Base::setInterpolationQuality (q); else now().quality = q; }
void FastRenderer::setImageBlendMode (juce::BlendMode m)             { if (now().inBase) Base::setImageBlendMode (m); else now().blend = m; }
void FastRenderer::setFont (const juce::Font& f)                     { if (now().inBase) Base::setFont (f); else now().font = f; }
const juce::Font& FastRenderer::getFont()                            { return now().inBase ? Base::getFont() : now().font; }
void FastRenderer::drawLine (const juce::Line<float>& l)             { juce::Path p; p.addLineSegment (l, 1.0f); fillPath (p, {}); }

//==============================================================================
/** A rectangle; the pixels its sides cross take their share of it. */
template <typename Ink> void FastRenderer::fillBox (const Ink& ink, juce::Rectangle<float> r) const
{
    const auto& s = now();
    const auto in = r.getIntersection (s.bounds.toFloat());
    const float left = in.getX(), right = in.getRight(), top = in.getY(), bottom = in.getBottom();
    if (! (right > left) || ! (bottom > top)) return;
    const int x0 = (int) std::floor (left), x1 = (int) std::ceil (right), y0 = (int) std::floor (top), y1 = (int) std::ceil (bottom);
    auto share = [] (int pixel, float a, float b) { return juce::jmin ((float) (pixel + 1), b) - juce::jmax ((float) pixel, a); };
    const float first = share (x0, left, right), last = share (x1 - 1, left, right);
    for (int y = y0; y < y1; ++y)
    {
        const float row = 256.0f * share (y, top, bottom);
        auto amount = [row] (float part) { return (int) (row * part + 0.5f); };
        int a = x0, b = x1;
        if (first < 0.999f || x1 - x0 == 1) { lay (ink, y, a, a + 1, amount (first)); ++a; }
        if (b > a && last < 0.999f)         { --b; lay (ink, y, b, b + 1, amount (last)); }
        if (b > a) lay (ink, y, a, b, amount (1.0f));
    }
}

void FastRenderer::fillRect (const juce::Rectangle<int>& r, bool replace)
{
    const auto& s = now();
    if (s.inBase) { Base::fillRect (r, replace); return; }
    if (! replace) { fillRect (r.toFloat()); return; }
    if (! s.fill.isColour() || ! straight (s.xf) || s.mask != nullptr) { withBase ([&] { Base::fillRect (r, replace); }); return; }
    const auto box = r.transformedBy (s.xf).getIntersection (s.bounds);
    const auto c = s.fill.colour.getPixelARGB();
    uint8_t px[4] {};
    const int stride = pixels->pixelStride;
    if (stride == 3) { px[PixelRGB::indexR] = c.getRed(); px[PixelRGB::indexG] = c.getGreen(); px[PixelRGB::indexB] = c.getBlue(); }
    else             { px[PixelARGB::indexR] = c.getRed(); px[PixelARGB::indexG] = c.getGreen(); px[PixelARGB::indexB] = c.getBlue(); px[PixelARGB::indexA] = c.getAlpha(); }
    Wash wash;
    wash.set (px, stride, 256, 0);
    for (int y = box.getY(); y < box.getBottom(); ++y)
        forEachPart (y, box.getX(), box.getRight(), [&] (int a, int b, const uint16_t*) { washSpan (pixels->getLinePointer (y) + a * stride, wash, (b - a) * stride); });
}

void FastRenderer::fillRect (const juce::Rectangle<float>& r)
{
    const auto& s = now();
    if (s.inBase) { Base::fillRect (r); return; }
    if (s.bounds.isEmpty()) return;
    if (level (s.xf) && canInk (s.fill, s.xf))
    {
        if (! (s.fill.isColour() && s.fill.colour.isTransparent())) withInk (s.bounds, [&] (const auto& ink) { fillBox (ink, r.transformedBy (s.xf)); });
        return;
    }
    juce::Path p;
    p.addRectangle (r);
    fillPath (p, {});
}

void FastRenderer::fillRectList (const juce::RectangleList<float>& list)
{
    const auto& s = now();
    if (s.inBase) { Base::fillRectList (list); return; }
    if (s.bounds.isEmpty() || (s.fill.isColour() && s.fill.colour.isTransparent())) return;
    if (! level (s.xf) || ! canInk (s.fill, s.xf)) { for (const auto& r : list) fillRect (r); return; }
    withInk (s.bounds, [&] (const auto& ink) { for (const auto& r : list) fillBox (ink, r.transformedBy (s.xf)); });
}

void FastRenderer::fillPath (const juce::Path& path, const juce::AffineTransform& t)
{
    const auto& s = now();
    if (s.inBase) { Base::fillPath (path, t); return; }
    if (s.fill.isColour() && s.fill.colour.isTransparent()) return;
    const auto toPixels = t.followedBy (s.xf);
    const auto box = boxOf (path, toPixels, s.bounds);
    if (box.isEmpty()) return;
    if (! canInk (s.fill, s.xf)) { withBase ([&] { Base::fillPath (path, t); }); return; }
    auto& cov = coverage();
    cov.begin (box.getWidth(), box.getHeight());
    const int bx = box.getX(), by = box.getY();
    addEdges (cov, path, toPixels.translated ((float) -bx, (float) -by));
    withInk (box, [&] (const auto& ink)
    {
        cov.finish (path.isUsingNonZeroWinding(),
                    [&] (int y, int from, int to, int amount)               { lay (ink, y + by, from + bx, to + bx, amount); },
                    [&] (int y, int from, int to, const uint16_t* amounts)  { lay (ink, y + by, from + bx, to + bx, amounts); });
    });
}

//==============================================================================
void FastRenderer::drawImage (const juce::Image& im, const juce::AffineTransform& t)
{
    const auto& s = now();
    if (s.inBase) { Base::drawImage (im, t); return; }
    const auto xf = t.followedBy (s.xf);
    if (! im.isValid() || s.bounds.isEmpty()) return;
    if (im.isSingleChannel() || s.blend != juce::BlendMode::sourceOver || ! straight (xf)) { withBase ([&] { Base::drawImage (im, t); }); return; }
    const int alpha = amountOf (s.fill.colour.getAlpha());
    if (alpha == 0) return;
    const int iw = im.getWidth(), ih = im.getHeight();

    // where it lands; edges that miss a whole pixel by next to nothing are on it
    auto snap = [] (float v) { const float r = std::round (v); return std::abs (v - r) < 0.02f ? r : v; };
    const float left = snap (xf.mat02), top = snap (xf.mat12), right = snap (xf.mat02 + (float) iw * xf.mat00), bottom = snap (xf.mat12 + (float) ih * xf.mat11);
    if (! (right > left) || ! (bottom > top) || right - left > 1.0e6f || bottom - top > 1.0e6f) return;
    const juce::Rectangle<int> whole = juce::Rectangle<int>::leftTopRightBottom ((int) std::floor (left), (int) std::floor (top), (int) std::ceil (right), (int) std::ceil (bottom));
    const auto box = whole.getIntersection (s.bounds);
    if (box.isEmpty()) return;

    const Bitmap src (im, Bitmap::readOnly);
    const int ss = src.pixelStride, ds = pixels->pixelStride;
    if (! ((src.pixelFormat == juce::Image::RGB && ss == 3) || (src.pixelFormat == juce::Image::ARGB && ss == 4))) { withBase ([&] { Base::drawImage (im, t); }); return; }

    if (whole.getWidth() == iw && whole.getHeight() == ih && juce::exactlyEqual (left, (float) whole.getX()) && juce::exactlyEqual (top, (float) whole.getY())
        && juce::exactlyEqual (right, (float) whole.getRight()) && juce::exactlyEqual (bottom, (float) whole.getBottom()))
    {
        for (int y = box.getY(); y < box.getBottom(); ++y)
            forEachPart (y, box.getX(), box.getRight(), [&] (int x0, int x1, const uint16_t* mask)
            {
                layPixels (pixels->getLinePointer (y) + x0 * ds, ds, src.getLinePointer (y - whole.getY()) + (x0 - whole.getX()) * ss, ss, x1 - x0, alpha, mask);
            });
        return;
    }

    // stretched: rows of the source made as wide as the target (each only once), then mixed two by two
    const int n = box.getWidth();
    const bool smooth = s.quality != juce::Graphics::lowResamplingQuality;
    const float stepX = (float) iw / (right - left), stepY = (float) ih / (bottom - top);
    thread_local std::vector<Column> columns;
    thread_local std::vector<uint8_t> wide[2], mixed;
    columns.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const float x = ((float) (box.getX() + i) + 0.5f - left) * stepX - (smooth ? 0.5f : 0.0f);
        const auto f = std::floor (x);
        const int k = (int) f;
        columns[(size_t) i] = { juce::jlimit (0, iw - 1, k) * ss, juce::jlimit (0, iw - 1, k + 1) * ss, smooth ? (int) ((x - f) * 256.0f + 0.5f) : 0 };
    }
    int held[2] = { -1, -1 };
    for (auto& r : wide) r.resize ((size_t) n * 4 + 4);
    mixed.resize ((size_t) n * 4 + 4);
    thread_local std::vector<uint8_t> lastRow;              // four bytes are read for a pixel of three: past the end of the last row
    auto widen = [&] (int row, std::vector<uint8_t>& out)
    {
        const uint8_t* p = src.getLinePointer (row);
        if (ss == 3 && row == ih - 1)
        {
            lastRow.assign (p, p + iw * 3);
            lastRow.resize ((size_t) iw * 3 + 4, 0);
            p = lastRow.data();
        }
        widenRow (out.data(), p, columns.data(), n, ss, smooth);
    };
    auto rowAt = [&] (int row) -> const uint8_t*
    {
        for (int i = 0; i < 2; ++i) if (held[i] == row) return wide[i].data();
        const int i = held[0] < held[1] ? 0 : 1;            // the one further up is done with
        held[i] = row;
        widen (row, wide[i]);
        return wide[i].data();
    };
    // a pixel that the picture's edge crosses takes its share of it
    auto share = [] (int pixel, float a, float b) { return juce::jlimit (0.0f, 1.0f, juce::jmin ((float) (pixel + 1), b) - juce::jmax ((float) pixel, a)); };
    const float firstShare = share (box.getX(), left, right), lastShare = share (box.getRight() - 1, left, right);
    for (int y = box.getY(); y < box.getBottom(); ++y)
    {
        const float sy = ((float) y + 0.5f - top) * stepY - (smooth ? 0.5f : 0.0f);
        const auto f = std::floor (sy);
        const int r0 = juce::jlimit (0, ih - 1, (int) f), r1 = juce::jlimit (0, ih - 1, (int) f + 1);
        const int w = smooth ? (int) ((sy - f) * 256.0f + 0.5f) : 0;
        const uint8_t* row;
        if (r0 == r1 || w == 0)  row = rowAt (r0);
        else if (w >= 256)       row = rowAt (r1);
        else
        {
            const auto* a = rowAt (r0);
            const auto* b = rowAt (r1);
            mixRows (mixed.data(), a, b, n * ss, w);
            row = mixed.data();
        }
        const float rowShare = share (y, top, bottom);
        const int amount = juce::roundToInt ((float) alpha * rowShare);
        forEachPart (y, box.getX(), box.getRight(), [&] (int x0, int x1, const uint16_t* mask)
        {
            auto* d = pixels->getLinePointer (y);
            if (x0 == box.getX() && firstShare < 1.0f)
            {
                layPixels (d + x0 * ds, ds, row, ss, 1, juce::roundToInt ((float) amount * firstShare), mask);
                ++x0;
                if (mask != nullptr) ++mask;
            }
            if (x1 > x0 && x1 == box.getRight() && lastShare < 1.0f)
            {
                --x1;
                layPixels (d + x1 * ds, ds, row + (x1 - box.getX()) * ss, ss, 1, juce::roundToInt ((float) amount * lastShare), mask != nullptr ? mask + (x1 - x0) : nullptr);
            }
            layPixels (d + x0 * ds, ds, row + (x0 - box.getX()) * ss, ss, x1 - x0, amount, mask);
        });
    }
}

//==============================================================================
namespace
{
    /** Letters already drawn, at their size and quarter of a pixel, as amounts: laying them down is all that is left. */
    struct Letters
    {
        struct Key
        {
            const void* face; float height, width; int glyph, quarter;
            bool operator== (const Key&) const = default;
        };
        struct Hash
        {
            size_t operator() (const Key& k) const noexcept
            {
                return std::hash<const void*>() (k.face) ^ (std::hash<float>() (k.height) * 31) ^ (std::hash<float>() (k.width) * 127) ^ ((size_t) (k.glyph * 4 + k.quarter) * 2654435761u);
            }
        };
        struct Letter
        {
            juce::Typeface::Ptr face;                   // (kept, so that its address stays its own)
            juce::Rectangle<int> box;                   // from the letter's place
            std::vector<uint16_t> amounts;
        };
        std::unordered_map<Key, Letter, Hash> known;

        const Letter& get (const juce::Typeface::Ptr& face, int glyph, float height, float width, int quarter)
        {
            const Key key { face.get(), height, width, glyph, quarter };
            if (const auto it = known.find (key); it != known.end()) return it->second;
            if (known.size() > 6000) known.clear();     // (sizes that keep changing)
            Letter l;
            l.face = face;
            juce::Path outline;
            face->getOutlineForGlyph (glyph, outline);
            const auto xf = juce::AffineTransform::scale (width, height).translated ((float) quarter * 0.25f, 0.0f);
            l.box = boxOf (outline, xf, { -4096, -4096, 8192, 8192 });
            if (! l.box.isEmpty())
            {
                l.amounts.assign ((size_t) l.box.getWidth() * (size_t) l.box.getHeight(), 0);
                auto& cov = coverage();
                cov.begin (l.box.getWidth(), l.box.getHeight());
                addEdges (cov, outline, xf.translated ((float) -l.box.getX(), (float) -l.box.getY()));
                auto row = [&l] (int y) { return l.amounts.begin() + y * l.box.getWidth(); };
                cov.finish (outline.isUsingNonZeroWinding(),
                            [&] (int y, int from, int to, int amount)               { std::fill (row (y) + from, row (y) + to, (uint16_t) amount); },
                            [&] (int y, int from, int to, const uint16_t* amounts)  { std::copy (amounts, amounts + (to - from), row (y) + from); });
            }
            return known.emplace (key, std::move (l)).first->second;
        }
    };
}

void FastRenderer::drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t)
{
    const auto& s = now();
    auto byJuce = [&]
    {
        // turned text never goes through the shared glyph cache: a millionth of a radian, which nobody sees
        if (anyThread) { Base::saveState(); Base::addTransform (juce::AffineTransform::rotation (1.0e-6f)); }
        Base::drawGlyphs (glyphs, positions, t);
        if (anyThread) Base::restoreState();
    };
    if (s.inBase) { byJuce(); return; }
    if (s.bounds.isEmpty() || (s.fill.isColour() && s.fill.colour.isTransparent())) return;
    const auto face = s.font.getTypefacePtr();
    if (face == nullptr || face->getColourGlyphFormats() != 0 || ! canInk (s.fill, s.xf)) { withBase (byJuce); return; }
    const float height = s.font.getHeightInPoints(), width = height * s.font.getHorizontalScale();
    const auto toPixels = t.followedBy (s.xf);
    const bool flat = straight (toPixels);
    if (! flat || height * toPixels.mat11 > 90.0f)          // turned, or large: its outline
    {
        for (size_t i = 0; i < glyphs.size(); ++i)
        {
            juce::Path outline;
            face->getOutlineForGlyph ((int) glyphs[i], outline);
            auto place = juce::AffineTransform::scale (width, height).translated (positions[i]).followedBy (t);
            if (flat)
            {
                const float y = place.mat12 * s.xf.mat11 + s.xf.mat12;
                place.mat12 += (std::round (y) - y) / s.xf.mat11;
            }
            fillPath (outline, place);
        }
        return;
    }
    thread_local Letters letters;
    withInk (s.bounds, [&] (const auto& ink)
    {
        for (size_t i = 0; i < glyphs.size(); ++i)
        {
            auto p = positions[i];
            toPixels.transformPoint (p.x, p.y);
            const int quarters = (int) std::floor (p.x * 4.0f + 0.5f), x = (int) std::floor ((float) quarters * 0.25f), y = juce::roundToInt (p.y);      // the baseline is on a whole pixel: sharp
            const auto& l = letters.get (face, (int) glyphs[i], height * toPixels.mat11, width * toPixels.mat00, quarters - x * 4);
            const auto box = l.box + juce::Point<int> (x, y);
            if (! box.intersects (s.bounds)) continue;
            const int w = box.getWidth();
            for (int row = juce::jmax (box.getY(), s.bounds.getY()); row < juce::jmin (box.getBottom(), s.bounds.getBottom()); ++row)
                lay (ink, row, box.getX(), box.getRight(), l.amounts.data() + (size_t) (row - box.getY()) * (size_t) w);
        }
    });
}

//==============================================================================
RowHelper::RowHelper() : juce::Thread ("Visualhzr rows") {}
RowHelper::~RowHelper()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (4000);
}

bool RowHelper::share (const std::function<void()>& mine, const std::function<void()>& its)
{
    const juce::ScopedTryLock sl (lock);
    if (! sl.isLocked()) return false;
    if (! isThreadRunning()) startThread (juce::Thread::Priority::normal);
    job = &its;
    wake.signal();
    mine();
    done.wait (-1);
    return true;
}

void RowHelper::run()
{
    for (;;)
    {
        wake.wait (-1);
        if (threadShouldExit()) return;
        (*job)();
        done.signal();
    }
}

bool stretched (const juce::Image& from, juce::Image& to, const juce::Image& over, juce::Point<int> corner, RowHelper* helper)
{
    const int w = from.getWidth(), h = from.getHeight(), tw = to.getWidth(), th = to.getHeight();
    if (w < 2 || h < 2 || tw < 2 || th < 2 || from.getFormat() != juce::Image::RGB || to.getFormat() != juce::Image::ARGB) return false;
    const Bitmap src (from, Bitmap::readOnly), dst (to, Bitmap::writeOnly);
    if (src.pixelStride != 3 || dst.pixelStride != 4) return false;

    // where every pixel of the target looks: the first of two neighbours, and how far on to the second (of 256)
    struct Place { int at; short first, second; };
    auto places = [] (std::vector<Place>& out, int n, int size)
    {
        out.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jlimit (0.0f, (float) (size - 1), ((float) i + 0.5f) * (float) size / (float) n - 0.5f);
            const int k = juce::jmin ((int) x, size - 2), part = juce::roundToInt ((x - (float) k) * 256.0f);
            out[(size_t) i] = { k, (short) (256 - part), (short) part };
        }
    };
    std::vector<Place> across, down;
    places (across, tw, w);
    places (down, th, h);
    const bool covered = over.isValid() && over.getFormat() == juce::Image::ARGB;
    const auto top = covered ? std::make_unique<Bitmap> (over, Bitmap::readOnly) : nullptr;

    auto rows = [&] (int firstRow, int lastRow)
    {
        thread_local std::vector<uint8_t> four, wide[2];
        four.resize ((size_t) w * 4);
        for (auto& r : wide) r.resize ((size_t) tw * 4 + 16);
        int held[2] = { -1, -1 };
        auto row = [&] (int y) -> const uint8_t*            // a row of the source, as wide as the target
        {
            auto& out = wide[y & 1];
            if (std::exchange (held[y & 1], y) == y) return out.data();
            layRow (four.data(), 4, src.getLinePointer (y), 3, w, 256);
            const auto* f = four.data();
            auto* o = out.data();
            int x = 0;
       #if JUCE_INTEL
            const auto zero = _mm_setzero_si128(), half = _mm_set1_epi16 (128);
            auto pair = [&] (const Place& p)                // both neighbours, each times its share
            {
                const auto both = _mm_unpacklo_epi8 (_mm_loadl_epi64 (reinterpret_cast<const __m128i*> (f + p.at * 4)), zero);
                const auto shares = _mm_unpacklo_epi64 (_mm_set1_epi16 (p.first), _mm_set1_epi16 (p.second));
                return _mm_mullo_epi16 (both, shares);
            };
            for (; x + 2 <= tw; x += 2)
            {
                const auto a = pair (across[(size_t) x]), b = pair (across[(size_t) x + 1]);
                const auto sum = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_unpacklo_epi64 (a, b), _mm_unpackhi_epi64 (a, b)), half), 8);
                _mm_storel_epi64 (reinterpret_cast<__m128i*> (o + x * 4), _mm_packus_epi16 (sum, sum));
            }
       #endif
            for (; x < tw; ++x)
            {
                const auto& p = across[(size_t) x];
                for (int k = 0; k < 4; ++k) o[x * 4 + k] = (uint8_t) ((f[p.at * 4 + k] * p.first + f[p.at * 4 + 4 + k] * p.second + 128) >> 8);
            }
            return o;
        };
        for (int y = firstRow; y < lastRow; ++y)
        {
            const auto& p = down[(size_t) y];
            const auto* a = row (p.at);
            auto* d = dst.getLinePointer (y);
            mixRows (d, a, p.second > 0 ? row (p.at + 1) : a, tw * 4, p.second);
            if (top != nullptr && y + corner.y >= 0 && y + corner.y < top->height)
            {
                const int x0 = juce::jmax (0, -corner.x), x1 = juce::jmin (tw, top->width - corner.x);
                layRow (d + x0 * 4, 4, top->getLinePointer (y + corner.y) + (x0 + corner.x) * 4, 4, x1 - x0, 256);
            }
        }
    };
    byRows (tw, th, helper, rows);
    return true;
}

void byRows (int width, int height, RowHelper* helper, const std::function<void (int, int)>& rows)
{
    const int middle = height / 2;
    if (helper != nullptr && (juce::int64) width * height >= 400000 && helper->share ([&] { rows (0, middle); }, [&] { rows (middle, height); })) return;
    rows (0, height);
}

bool laidOver (juce::Image& target, const juce::Image& over, juce::Point<int> corner, RowHelper* helper)
{
    if (target.getFormat() != juce::Image::ARGB || over.getFormat() != juce::Image::ARGB) return false;
    const Bitmap top (over, Bitmap::readOnly), to (target, Bitmap::readWrite);
    if (top.pixelStride != 4 || to.pixelStride != 4) return false;
    const int x0 = juce::jmax (0, -corner.x), x1 = juce::jmin (to.width, top.width - corner.x);
    if (x1 > x0)
        byRows (to.width, to.height, helper, [&] (int first, int last)
        {
            for (int y = juce::jmax (first, -corner.y); y < juce::jmin (last, top.height - corner.y); ++y)
                layRow (to.getLinePointer (y) + x0 * 4, 4, top.getLinePointer (y + corner.y) + (x0 + corner.x) * 4, 4, x1 - x0, 256);
        });
    return true;
}

} // namespace suite::draw
