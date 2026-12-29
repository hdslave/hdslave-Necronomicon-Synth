// Drawing for the SP-16 page (NECRONOMICON_SP16 only): 780 x 285 physical pixels, 0xAARRGGBB, always opaque. Every
// call clips to the canvas and to the region being painted, so a region never writes outside the rectangle it reports.
#pragma once

#include "sp16_font.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace necronomicon::sp16
{
using Ink = uint32_t;
enum Type { Label = 0, Control = 1, Value = 2 }; // Barlow SemiBold 13, 16 and 22 px (sp16_font.h)

// Smoked glass, silver and the two signal paths. Keep the lane colours stable across all banks.
namespace ink
{
constexpr Ink bg = 0xff120b34, panel = 0xff22192f, face = 0xff392947, edge = 0xff937fa9, track = 0xff594663;
constexpr Ink paper = 0xfffff2e6, label = 0xfff4dff5, muted = 0xffbfafce, silver = 0xffe3d1f5, shadow = 0xff0c071a;
constexpr Ink lane[] = { 0xff6be4d1, 0xffffa16f };
}

constexpr Ink mix (Ink a, Ink b, unsigned weight) // weight 0..256 of b
{
    constexpr Ink rb = 0x00ff00ff, g = 0x0000ff00;
    const unsigned other = 256 - weight;
    return 0xff000000 | ((((a & rb) * other + (b & rb) * weight) >> 8) & rb) | ((((a & g) * other + (b & g) * weight) >> 8) & g);
}

struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
    bool contains (int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    Rect meet (const Rect& o) const
    {
        const int l = std::max (x, o.x), t = std::max (y, o.y), r = std::min (x + w, o.x + o.w), b = std::min (y + h, o.y + o.h);
        return r > l && b > t ? Rect { l, t, r - l, b - t } : Rect {};
    }
    Rect join (const Rect& o) const
    {
        if (empty()) return o;
        if (o.empty()) return *this;
        const int l = std::min (x, o.x), t = std::min (y, o.y), r = std::max (x + w, o.x + o.w), b = std::max (y + h, o.y + o.h);
        return { l, t, r - l, b - t };
    }
};

struct Canvas
{
    Ink* px = nullptr;
    int w = 0, h = 0, stride = 0;
    Rect clip {};

    Canvas (Ink* pixels, int width, int height, int rowPixels) : px (pixels), w (width), h (height), stride (rowPixels), clip { 0, 0, width, height } {}
    void only (const Rect& r) { clip = r.meet ({ 0, 0, w, h }); }

    void dot (int x, int y, Ink c) const
    {
        if (clip.contains (x, y)) px[y * stride + x] = c;
    }
    void blend (int x, int y, Ink c, unsigned weight) const
    {
        if (clip.contains (x, y))
        {
            Ink& d = px[y * stride + x];
            d = mix (d, c, weight);
        }
    }
    void box (int x, int y, int wide, int high, Ink c) const
    {
        const Rect r = Rect { x, y, wide, high }.meet (clip);
        for (int j = r.y; j < r.y + r.h; ++j)
            std::fill_n (px + j * stride + r.x, r.w, c);
    }
    void frame (int x, int y, int wide, int high, Ink c) const
    {
        box (x, y, wide, 1, c), box (x, y + high - 1, wide, 1, c);
        box (x, y, 1, high, c), box (x + wide - 1, y, 1, high, c);
    }
    // Chamfered enamel with a narrow polished lip. The centre stays quiet behind the lettering.
    void plate (int x, int y, int wide, int high, Ink face, Ink edge, int cut = 4) const
    {
        const bool silver = face == ink::silver;
        for (int j = 0; j < high; ++j)
        {
            const int d = std::min (j, high - j - 1), inset = std::max (0, cut - d);
            const int left = x + inset, right = x + wide - 1 - inset;
            const Ink rim = j < high / 2 ? mix (edge, ink::paper, j == 0 ? 74 : 20) : mix (edge, ink::shadow, 70);
            Ink surface = mix (face, ink::paper, 36 * (high - j) / high);
            if (j > high / 2) surface = mix (face, ink::shadow, 38 * (j - high / 2) / (high / 2));
            if (silver) surface = mix (0xff8b70ae, ink::paper, 70 + 132 * (high - j) / high);
            if (d == 1) surface = mix (face, ink::shadow, 145);
            box (left, y + j, right - left + 1, 1, d == 0 ? rim : surface);
            if (d > 0)
            {
                dot (left, y + j, rim);
                dot (right, y + j, rim);
                dot (left + 1, y + j, ink::shadow);
                dot (right - 1, y + j, ink::shadow);
            }
        }
    }
    // RGB bytes, `pitch` pixels a row.
    void print (int x, int y, const unsigned char* rgb, int pitch, int wide, int high) const
    {
        const Rect r = Rect { x, y, wide, high }.meet (clip);
        for (int j = r.y; j < r.y + r.h; ++j)
        {
            const unsigned char* s = rgb + 3 * ((j - y) * pitch + (r.x - x));
            Ink* d = px + j * stride + r.x;
            for (int i = 0; i < r.w; ++i, s += 3)
                d[i] = 0xff000000u | (Ink (s[0]) << 16) | (Ink (s[1]) << 8) | s[2];
        }
    }
    // Antialiased stroke, round ends.
    void line (float ax, float ay, float bx, float by, float thick, Ink c) const
    {
        const float dx = bx - ax, dy = by - ay, length2 = dx * dx + dy * dy;
        const float outer = (thick + 1.0f) * 0.5f, inner = std::max (0.0f, outer - 1.0f);
        const int left = (int) std::floor (std::min (ax, bx) - outer), right = (int) std::ceil (std::max (ax, bx) + outer);
        const int top = (int) std::floor (std::min (ay, by) - outer), bottom = (int) std::ceil (std::max (ay, by) + outer);
        for (int y = std::max (top, clip.y); y <= std::min (bottom, clip.y + clip.h - 1); ++y)
            for (int x = std::max (left, clip.x); x <= std::min (right, clip.x + clip.w - 1); ++x)
            {
                const float t = length2 > 0.0f ? std::clamp (((x - ax) * dx + (y - ay) * dy) / length2, 0.0f, 1.0f) : 0.0f;
                const float ex = x - (ax + t * dx), ey = y - (ay + t * dy), d2 = ex * ex + ey * ey;
                if (d2 < outer * outer)
                    blend (x, y, c, d2 <= inner * inner ? 256u : (unsigned) ((outer - std::sqrt (d2)) * 256.0f));
            }
    }

    static const font::Glyph& glyph (char ch, Type size)
    {
        const unsigned code = (unsigned char) ch;
        return font::glyphs[size][(code >= 32 && code < 127 ? code : '?') - 32];
    }
    static int measure (const char* s, Type size)
    {
        int width = 0;
        while (*s) width += glyph (*s++, size).advance;
        return width;
    }
    // `y` is the top of the capitals.
    void text (int x, int y, const char* s, Ink c, Type size = Label) const
    {
        for (; *s; ++s)
        {
            const auto& g = glyph (*s, size);
            const auto* mask = font::masks + g.offset;
            for (int j = 0; j < g.h; ++j)
                for (int i = 0; i < g.w; ++i)
                {
                    const int at = j * g.w + i;
                    const unsigned a = (at & 1) ? mask[at / 2] & 15u : mask[at / 2] >> 4;
                    if (a) blend (x + g.x + i, y + g.y + j, c, a == 15 ? 256u : a * 17u);
                }
            x += g.advance;
        }
    }
    void right (int end, int y, const char* s, Ink c, Type size = Label) const { text (end - measure (s, size), y, s, c, size); }
    void center (int x, int y, int wide, const char* s, Ink c, Type size = Label) const { text (x + (wide - measure (s, size)) / 2, y, s, c, size); }
};

// Cuts `s` (in place) until it fits `wide` pixels at `size`.
inline void fit (char* s, int wide, Type size)
{
    for (int n = (int) std::strlen (s); n > 0 && Canvas::measure (s, size) > wide; --n)
        s[n - 1] = 0;
}
} // namespace necronomicon::sp16
