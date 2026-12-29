// Necronomicon on the 780 x 285 DriftOS canvas. Edits cross to the host through process or flush.
// All artwork, visual feedback and damage tracking stay on the main thread.
#pragma once

#include "sp16_layout.h"
#include "orbits.h"
#include "liquid_art.h"

#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>

#include <atomic>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <memory>
#include <new>

namespace necronomicon
{
// Preserve the existing four-bar clock for idle wheels.
constexpr int paletteSubsteps = 8;
constexpr int colorCycleSteps = int (std::size (art::driftPalette)) * paletteSubsteps;

namespace sp16
{
// The page's edits, in order: written on the main thread (touch), sent to the host from process or flush (one
// producer, one consumer). One gesture is open at a time.
struct Edits
{
    struct Event { uint32_t id; uint16_t type; float value; unsigned generation; bool cancelled; };
    static constexpr unsigned capacity = 256;
    Event items[capacity] {};
    std::atomic<unsigned> written { 0 }, read { 0 }, generation { 0 };
    // Main thread only.
    bool open = false, changed = false;
    uint32_t id = none;
    float last = 0;

    unsigned room() const { return capacity - (written.load (std::memory_order_relaxed) - read.load (std::memory_order_acquire)); }
    void push (uint32_t param, uint16_t type, float value = 0)
    {
        const unsigned at = written.load (std::memory_order_relaxed);
        items[at % capacity] = { param, type, value, generation.load (std::memory_order_relaxed), false };
        written.store (at + 1, std::memory_order_release);
    }
    // Room for the begin, a value and the end, so a gesture always closes.
    bool begin (const std::atomic<float>* values, uint32_t param)
    {
        if (open || room() < 3) return false;
        id = param;
        open = true;
        last = values[paramIndex (param)].load (std::memory_order_relaxed);
        push (param, CLAP_EVENT_PARAM_GESTURE_BEGIN);
        return true;
    }
    // From process or flush. A value the host sends for the same parameter in this block wins over the page's; a
    // state or preset loaded since (the generation) drops the page's values but not its gesture brackets. Non-cancelled
    // matching-generation values are applied authoritatively on the audio thread as they are sent. What the host
    // refuses stays queued, and the main thread is asked to wake the host again (pluginMainThread).
    template <typename Apply, typename Cancel>
    void send (const clap_host* host, const clap_input_events* in, const clap_output_events* out, Apply&& apply, Cancel&& cancel)
    {
        const unsigned end = written.load (std::memory_order_acquire);
        unsigned r = read.load (std::memory_order_relaxed);
        if (r == end) return;
        const unsigned gen = generation.load (std::memory_order_acquire);
        if (in)
        {
            std::bitset<paramCount> moved;
            const unsigned count = in->size (in);
            for (unsigned i = 0; i < count; ++i)
            {
                const auto* h = in->get (in, i);
                if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE
                    || h->size < sizeof (clap_event_param_value)) continue;
                const int index = paramIndex (reinterpret_cast<const clap_event_param_value*> (h)->param_id);
                if (index >= 0) moved[size_t (index)] = true;
            }
            for (unsigned i = r; i != end; ++i)
            {
                auto& e = items[i % capacity];
                if (e.type == CLAP_EVENT_PARAM_VALUE && moved[size_t (paramIndex (e.id))])
                {
                    e.cancelled = true;
                    if (e.generation == gen) cancel (e.id);
                }
            }
        }
        while (r != end && out && out->try_push)
        {
            const Event& e = items[r % capacity];
            if (e.type == CLAP_EVENT_PARAM_VALUE)
            {
                if (! e.cancelled && e.generation == gen)
                {
                    clap_event_param_value event {};
                    event.header = { sizeof event, 0, CLAP_CORE_EVENT_SPACE_ID, e.type, CLAP_EVENT_IS_LIVE };
                    event.param_id = e.id;
                    event.note_id = event.port_index = event.channel = event.key = -1;
                    event.value = e.value;
                    if (! out->try_push (out, &event.header)) break;
                    apply (e.id, e.value);
                }
            }
            else
            {
                clap_event_param_gesture event { { sizeof event, 0, CLAP_CORE_EVENT_SPACE_ID, e.type, CLAP_EVENT_IS_LIVE }, e.id };
                if (! out->try_push (out, &event.header)) break;
            }
            ++r;
        }
        read.store (r, std::memory_order_release);
        // With no queue at all (a flush may have none) they wait without asking: a host that answered with another
        // such flush would loop.
        if (r != end && out && host->request_callback) host->request_callback (host);
    }
};

inline constexpr const char* waveNames[] = { "SQUARE", "PULSE/SAW", "SAW" };

// The page: what it shows and where the finger is. Main thread only.
class Editor
{
public:
    int page = 0, w = 0, h = 0;
    int remembered[tabCount] {}; // each tab's last page
    // The finger: the parameter it holds (none: a tap on a tab, bank or title), where it landed, the axis it chose.
    bool down = false;
    uint32_t held = none;
    int direction = 0, originX = 0, originY = 0;
    float from = 0; // the value as the drag began
    bool animate = false; // host timer available

    Editor()
    {
        for (int t = 0; t < tabCount; ++t) remembered[t] = firstPage (t);
    }
    void select (int next)
    {
        page = next;
        remembered[pages[next].tab] = next;
    }
    void recall() { previousPage = -1; }
    void linger (uint32_t id)
    {
        recent = id;
        focusTicks = animate ? 45 : 0;
    }
    bool tick (uint64_t position)
    {
        const bool expired = focusTicks > 0 && --focusTicks == 0;
        return expired || position != pos;
    }

    void open (int canvasW, int canvasH, uint64_t position)
    {
        w = canvasW;
        h = canvasH;
        if ((w != width || h != height) && ! big) big.reset (new (std::nothrow) uint32_t[size_t (width) * height]);
        pos = position;
        previousPage = -1;
        focusTicks = 0;
        for (auto& s : shown) s = 0; // a reopened page's surface is new: the first render paints whole
    }
    void close()
    {
        down = false;
        held = none;
        for (auto& s : shown) s = 0;
    }

    // Use exactly the same dependencies for host notifications and incremental rendering.
    template <typename F>
    void forControls (int r, F add) const
    {
        if (r >= rWheel && r < rLink)
            for (int k = 0; k < 3; ++k) add (rhythmId (r - rWheel, k));
        else if (r >= rSeq && r < rBanks)
        {
            const int row = r - rSeq;
            if (voices (page))
            {
                add (waveId (row));
                for (int k = 0; k < 3; ++k)
                    for (bool level : { false, true }) add (vcoId (row, k, level));
            }
            else
            {
                for (int k = 0; k < 4; ++k) add (stepId (row, k));
                if (routes (page))
                    for (int k = 0; k < 3; ++k) add (routeId (row, k));
            }
        }
        else if (r == rStatus)
            for (auto id : transportIds) add (id);
        else if (r >= rCard)
        {
            const auto id = pages[page].ids[r - rCard];
            add (id);
            if (paramTable[paramIndex (id)].unit == Unit::step) add (I::seqOct);
        }
    }
    uint64_t visibleMask() const
    {
        uint64_t mask = 0;
        for (int r = 0; r < regionCount; ++r)
            forControls (r, [&] (uint32_t id) { mask |= uint64_t (1) << paramIndex (id); });
        return mask;
    }

    // Paints what changed since the last render (everything on force) and lists it in `rects`. A canvas other than
    // 780 x 285 shows the page scaled from a full-size copy.
    uint32_t render (const sixteen_screen_surface_t& s, bool force, sixteen_screen_rect_t* rects, uint32_t maxRects,
                     const std::atomic<float>* values, uint64_t position, int colors)
    {
        // One changed value on this bank can be a knob turn or automation. A bank switch or a
        // multi-control recall should never light an arbitrary target. A finger always takes priority.
        uint32_t moved = none;
        int changes = 0;
        for (uint32_t i = 0; i < paramCount; ++i)
        {
            const auto id = paramTable[i].id;
            const float value = values[i].load (std::memory_order_relaxed);
            if (v[id] != value && paramTable[i].kind != Kind::button)
                for (auto control : pages[page].ids)
                    if (control == id) { moved = id; ++changes; break; }
            v[id] = value;
        }
        if (! animate || previousPage != page || held != none || changes > 1) focusTicks = 0;
        else if (changes == 1) linger (moved);
        previousPage = page;
        pos = position;
        colorStep = colors;

        const bool direct = s.width == width && s.height == height;
        if (! direct && ! big)
        {
            if (! force) return 0;
            Canvas c (s.pixels, s.width, s.height, s.stride);
            c.box (0, 0, s.width, s.height, ink::bg);
            rects[0] = { 0, 0, s.width, s.height };
            return 1;
        }
        Canvas c (direct ? s.pixels : big.get(), width, height, direct ? s.stride : width);
        Rect changed[regionCount];
        int count = 0;
        for (int r = 0; r < regionCount; ++r)
        {
            const uint64_t sig = signature (r);
            const bool repaint = force || sig != shown[r];
            if (r >= rWheel && r < rLink)
            {
                const int g = r - rWheel;
                const uint64_t motion = (uint64_t (phase (g)) << 32) | (route (g) ? 0u : unsigned (colorStep));
                const bool moved = motion != lastMotion[g];
                lastMotion[g] = motion;
                // Between hits only the opaque glass moves. Its corners already
                // contain the unchanged metalwork from the last complete paint.
                if (! repaint && moved)
                {
                    const auto dial = regionRect (r);
                    const Rect lens { dial.x + 20, dial.y + 14, 72, 72 };
                    c.only (lens);
                    wheel (c, g, true);
                    changed[count++] = lens;
                }
            }
            if (! repaint) continue;
            shown[r] = sig;
            c.only (regionRect (r));
            c.box (0, 0, width, height, ink::bg);
            paint (c, r);
            changed[count++] = regionRect (r);
        }
        if (! count) return 0;
        if (! direct)
        {
            for (int y = 0; y < s.height; ++y)
            {
                const uint32_t* from = big.get() + size_t (y * height / s.height) * width;
                uint32_t* to = s.pixels + size_t (y) * s.stride;
                for (int x = 0; x < s.width; ++x) to[x] = from[x * width / s.width];
            }
            rects[0] = { 0, 0, s.width, s.height };
            return 1;
        }
        if (force)
        {
            rects[0] = { 0, 0, width, height };
            return 1;
        }
        if (uint32_t (count) > maxRects)
        {
            for (int i = 1; i < count; ++i) changed[0] = changed[0].join (changed[i]);
            count = 1;
        }
        for (int i = 0; i < count; ++i)
            rects[i] = { int16_t (changed[i].x), int16_t (changed[i].y), uint16_t (changed[i].w), uint16_t (changed[i].h) };
        return uint32_t (count);
    }

private:
    std::unique_ptr<uint32_t[]> big;
    uint64_t shown[regionCount] {}, lastMotion[4] {};
    uint64_t pos = 0;
    int colorStep = 0, previousPage = -1, focusTicks = 0;
    uint32_t recent = none;
    uint32_t current() const { return held != none ? held : focusTicks > 0 ? recent : none; }
    bool focused (uint32_t id) const { return current() == id; }
    float v[I::count] {};

    struct Hash
    {
        uint64_t h = 1469598103934665603ull;
        void add (uint64_t x)
        {
            for (int i = 0; i < 8; ++i) h = (h ^ ((x >> (8 * i)) & 255)) * 1099511628211ull;
        }
        void value (float f)
        {
            uint32_t bits;
            std::memcpy (&bits, &f, sizeof bits);
            add (bits);
        }
    };

    int route (int g) const { return int (v[rhythmId (g, 1)]) * 2 + int (v[rhythmId (g, 2)]); }
    int divisor (int g) const { return std::clamp (int (v[rhythmId (g, 0)]), 1, 16); }
    int stepOn (int s) const { return int ((pos >> (2 * s)) & 3); }

    uint64_t signature (int r) const
    {
        Hash k;
        k.add (uint64_t (r));
        forControls (r, [&] (uint32_t id) {
            k.add (id);
            k.value (v[id]);
            k.add (focused (id));
        });
        if (r == rTitle)
        {
            const auto id = current();
            k.add (id);
            if (id != none)
            {
                k.add (page);
                k.value (v[id]);
                if (paramTable[paramIndex (id)].unit == Unit::step) k.value (v[I::seqOct]);
            }
        }
        else if (r == rTabs)
        {
            k.add (pages[page].tab);
            for (int t = 0; t < tabCount; ++t) k.add (remembered[t]);
        }
        else if (r >= rWheel && r < rLink)
        {
            const int g = r - rWheel;
            k.add (page == g / 2);
            const unsigned hits = history (g);
            k.add (hits);
            if (hits) k.value (v[I::clockDiv]);
            // The route jewel changes only during the first tick after a hit.
            if (hits & 3) k.add (std::min (4096u, phase (g) % (4096u * divisor (g))));
        }
        else if (r >= rSeq && r < rBanks)
        {
            k.add (page);
            if (! voices (page)) k.add (stepOn (r - rSeq));
        }
        else if (r >= rBanks) k.add (page);
        return k.h;
    }

    void paint (Canvas& c, int r) const
    {
        if (r == rTitle)
        {
            const uint32_t id = current();
            if (id == none)
            {
                c.print (5, 2, art::titlePrint, 247, 247, 36);
                c.print (0, 40, art::seam, 320, 258, 2);
                return;
            }
            int slot = 0;
            while (slot < 6 && pages[page].ids[slot] != id) ++slot;
            const auto& info = paramTable[paramIndex (id)];
            char text[48];
            formatParam (info, v[id], text, sizeof text, stepOctaves (v[I::seqOct]));
            c.box (0, 0, 258, 41, ink::panel);
            c.box (0, 40, 258, 1, ink::edge);
            if (slot < 6)
            {
                const char number[] = { 'K', char ('1' + slot), 0 };
                c.text (8, 5, number, ink::silver, Control);
            }
            c.text (slot < 6 ? 35 : 8, 5, shortNames[id], ink::paper, Control);
            if (info.kind != Kind::button) c.right (249, 5, text, ink::silver, Control);
            c.text (8, 23, purpose (id, v[id] > .5f), ink::paper, Control);
        }
        else if (r == rTabs) tabs (c);
        else if (r < rLink) wheel (c, r - rWheel);
        else if (r == rLink) paths (c);
        else if (r < rBanks)
        {
            if (voices (page)) oscillator (c, r - rSeq);
            else sequencer (c, r - rSeq);
        }
        else if (r == rBanks) banks (c);
        else if (r == rStatus) status (c);
        else card (c, r - rCard);
    }

    static void diamond (Canvas& c, int x, int y, int size, Ink color)
    {
        for (int i = -size; i <= size; ++i)
        {
            const int d = size - std::abs (i);
            c.box (x - d, y + i, 2 * d + 1, 1, color);
        }
    }

    // Hand-lettered capitals for the fixed legends. Keep dynamic values in the host-size sans face.
    static void legend (Canvas& c, int cx, int top, const unsigned char* mask, Ink color)
    {
        for (int y = 0; y < 17; ++y)
            for (int x = 0; x < 87; ++x, ++mask)
                if (*mask) c.blend (cx - 43 + x, top + y, color, *mask);
    }

    static void jewel (Canvas& c, int x, int y, Ink color)
    {
        diamond (c, x, y, 5, ink::shadow);
        diamond (c, x, y, 4, ink::silver);
        diamond (c, x, y, 3, mix (ink::bg, color, 115));
        diamond (c, x, y - 1, 2, color);
        c.dot (x - 1, y - 1, ink::paper);
    }

    void tabs (Canvas& c) const
    {
        for (int t = 0; t < tabCount; ++t)
        {
            const Rect r = tabRect (t);
            const bool selected = t == pages[page].tab;
            c.print (r.x, r.y, selected ? orbits::selectedTab : orbits::tab, 87, r.w, r.h);
            legend (c, r.x + 43, 13, orbits::legends + t * 87 * 17, selected ? ink::bg : ink::silver);
            if (selected) diamond (c, r.x + 43, 6, 3, ink::bg);
            if (bankCount (t) > 1)
                for (int i = 0; i < 3; ++i)
                    diamond (c, r.x + 34 + i * 9, 32, remembered[t] == firstPage (t) + i ? 2 : 1,
                             remembered[t] == firstPage (t) + i ? (selected ? ink::bg : ink::paper) : ink::edge);
            else c.box (r.x + 32, 32, 23, 1, selected ? ink::bg : ink::edge);
        }
    }

    static void socket (Canvas& c, int x, int y, Ink accent, bool on, unsigned flash)
    {
        c.print (x - 12, y - 12, on ? orbits::socketOn : orbits::socket, 25, 25, 25);
        if (on)
        {
            diamond (c, x, y, 9, mix (ink::bg, accent, 120));
            diamond (c, x, y, 7, accent);
            diamond (c, x, y + 2, 5, mix (ink::bg, accent, 166));
            diamond (c, x, y - 2, 3, mix (accent, ink::paper, 140));
            if (flash) diamond (c, x, y, 8, mix (accent, 0xffffffff, flash));
        }
        else
        {
            diamond (c, x, y, 5, ink::edge);
            diamond (c, x, y, 4, ink::bg);
        }
    }

    static void shiftPalette (Ink* colors, int step)
    {
        constexpr int steps = paletteSubsteps, keys = int (std::size (art::driftPalette));
        const int key = step / steps % keys, blend = step % steps;
        const auto& a = art::driftPalette[key];
        const auto& b = art::driftPalette[(key + 1) % keys];
        for (int i = 0; i < 256; ++i)
        {
            auto channel = [&] (int shift) {
                return ((a[i] >> shift & 255) * uint32_t (steps - blend) + (b[i] >> shift & 255) * uint32_t (blend) + steps / 2) / steps;
            };
            colors[i] = 0xff000000u | (channel (16) << 16) | (channel (8) << 8) | channel (0);
        }
    }

    // A /d wheel has d legs and pulses every d clock ticks. Turn by one leg per pulse.
    // The sequencer snapshot carries 4096 subdivisions per tick above the four step bits.
    static unsigned turnLength (int d) { return 4096u * d * d; }
    unsigned phase (int g) const { return unsigned (((pos & positionMask) >> 4) % turnLength (divisor (g))); }

    unsigned history (int g) const { return unsigned (pos >> (historyShift + 4 * g)) & 15; }

    // Each wave starts at the passing leg, then travels independently of rotation.
    // Compute a signed blend once per distance. Each moving pixel supplies
    // its own colours from the same heat palette as the unlit glass.
    struct Ripple
    {
        int16_t bands[256] {}; // positive crest, negative wake

        void add (unsigned sent, unsigned age, unsigned duration)
        {
            if (! sent || age >= duration) return;
            const float t = float (age) / float (duration);
            // The last glass pixel is 57 px from the source. Send both soft
            // bands past that edge so neither is cut off at the next crossing.
            const float radius = 3.f + 79.f * t * (1.12f - .12f * t);
            const float fade = 1.f - .24f * t * t;
            // Blend the soft edges where the wider crest meets the wake.
            // Both peaks keep their original strength and distance apart.
            constexpr float crestWidth = 10.f, wakeWidth = 9.f, spacing = 16.f; // half-widths and spacing in pixels
            auto profile = [] (float u) {
                const float w = std::max (0.f, 1.f - u*u);
                return w*w;
            };
            const int first = std::max (0, int (4 * (radius - spacing - wakeWidth)));
            const int last = std::min (228, int (4 * (radius + crestWidth)));
            for (int i = first; i <= last; ++i)
            {
                const float offset = .25f * i - radius;
                const float crest = profile (offset / crestWidth);
                const float wake = profile ((offset + spacing) / wakeWidth);
                bands[i] = int16_t (std::lround ((187.f * crest - 144.f * wake) * fade));
            }
        }
    };

    // Rotate the whole temperature field beneath the fixed mark at twelve. Interpolate heat
    // before applying the palette so the narrow colour bands stay saturated. Pixel centres
    // are half a pixel off the axis. The fixed-point row increments need no per-pixel trig.
    static void glass (Canvas& c, int x, int y, int d, unsigned angle, const Ink* palette, const Ripple& wave)
    {
        const float a = float (angle) * 6.28318530718f / float (turnLength (d));
        const int co = int (std::lround (4096 * (56.f / 72.f) * std::cos (a)));
        const int sn = int (std::lround (4096 * (56.f / 72.f) * std::sin (a)));
        constexpr int mid = 55 * 2048;
        const auto* heat = art::lens + d * (d - 1) / 2 * 56 * 56;
        for (int j = 0; j < 72; ++j)
        {
            const int start = orbits::inset[j];
            int u = mid + ((2 * start - 71) * co + (2 * j - 71) * sn) / 2;
            int v = mid + ((2 * j - 71) * co - (2 * start - 71) * sn) / 2;
            for (int i = start; i < 72 - start; ++i, u += co, v -= sn)
            {
                const int sx = std::clamp (u, 0, 55 * 4096 - 1);
                const int sy = std::clamp (v, 0, 55 * 4096 - 1);
                const int fx = (sx >> 4) & 255, fy = (sy >> 4) & 255;
                const auto* p = heat + (sy >> 12) * 56 + (sx >> 12);
                const int top = p[0] * (256 - fx) + p[1] * fx;
                const int bottom = p[56] * (256 - fx) + p[57] * fx;
                const int index = (top * (256 - fy) + bottom * fy + 32768) >> 16;
                Ink color = palette[std::max (index, 1)];
                const int band = wave.bands[orbits::radius[j * 72 + i]];
                if (band)
                {
                    const int target = band > 0 ? orbits::crest[index] : orbits::wake[index];
                    color = mix (color, palette[target], unsigned (std::abs (band)));
                }
                c.dot (x - 36 + i, y - 36 + j, color);
            }
        }
    }

    void wheel (Canvas& c, int g, bool glassOnly = false) const
    {
        const auto r = regionRect (rWheel + g);
        const int x = r.x + 56, y = r.y + 50;
        if (! glassOnly) c.print (r.x, r.y, orbits::dial + 3 * r.x, 448, 112, 97);
        const int d = divisor (g);
        Ink shifted[256];
        const Ink* palette = art::stainedPalette;
        if (! route (g))
        {
            shiftPalette (shifted, colorStep + 11 * g);
            palette = shifted;
        }
        const unsigned angle = phase (g);
        const unsigned period = d * 4096u;
        const unsigned age = angle % period;
        const unsigned recent = history (g);
        // One beat at most, with room for a second wave on quick repeats.
        const unsigned beat = unsigned (4096.0 / clockDivBeats[int (v[I::clockDiv])] + .5);
        const unsigned duration = std::min (beat, 2 * period);
        Ripple wave;
        wave.add (recent >> 2, age + period, duration);
        wave.add (recent & 3, age, duration);
        glass (c, x, y, d, angle, palette, wave);
        diamond (c, x, y - 38, 3, ink::paper);
        if (glassOnly) return;

        // The routing jewel belongs only to the tick that triggered the step.
        const unsigned sent = age < 4096 ? recent & 3 : 0;
        const unsigned fraction = age & 4095;
        const unsigned remain = 4096 - fraction;
        // Smoothstep decay leaves the hit bright for the first few display frames.
        const unsigned power = sent ? ((remain * remain >> 16) * (4096 + 2 * fraction) >> 12) : 0;
        const bool selected = page == g / 2;
        char value[24];
        std::snprintf (value, sizeof value, "R%d   /%d", g + 1, d);
        const bool editing = focused (rhythmId (g, 0));
        const auto* plate = editing ? orbits::editDivisor : selected ? orbits::selectedDivisor : orbits::divisor;
        c.print (r.x, 139, plate, 112, 112, 21);
        c.center (r.x, 144, r.w, value, editing || selected ? ink::bg : ink::paper, Control);
        for (int s = 0; s < 2; ++s)
        {
            const auto id = rhythmId (g, s + 1);
            const int cy = sendRect (g, s).y + 15;
            const Ink accent = ink::lane[s];
            const int left = g ? r.x : r.x + 10;
            c.box (left, cy, r.x + r.w - left, 1, mix (ink::bg, accent, 142));
            if (! g) diamond (c, left, cy, 2, accent);
            socket (c, x, cy, accent, v[id] > .5f, sent & (1u << s) ? power : 0);
            if (focused (id)) c.frame (x - 21, cy - 14, 43, 29, ink::paper);
        }
    }

    static void paths (Canvas& c)
    {
        for (int s = 0; s < 2; ++s)
        {
            const int start = sendRect (3, s).y + 15, end = regionRect (rSeq + s).y + 44;
            const int x = 453 + s * 10;
            const Ink line = mix (ink::bg, ink::lane[s], 168);
            c.box (448, start, x - 448 - 2, 1, line);
            c.line (x - 3, start, x, start - 3, 1, line);
            c.box (x, end + 3, 1, start - end - 5, line);
            c.line (x, end + 3, x + 3, end, 1, line);
            c.box (x + 3, end, 472 - x, 1, line);
            for (int j = 0; j < 5; ++j) c.box (470 + j, end - 4 + j, 1, 9 - 2*j, ink::lane[s]);
        }
    }

    void sequencer (Canvas& c, int s) const
    {
        const Rect r = regionRect (rSeq + s);
        const Ink accent = ink::lane[s];
        c.print (r.x, r.y, orbits::casework, 304, 304, 89);
        legend (c, r.x + 34, r.y + 36, s ? orbits::seqTwo : orbits::seqOne, accent);
        if (page == 3 + s) c.box (r.x + 14, r.y + 56, 40, 2, accent);
        if (routes (page))
        {
            constexpr const char* names[] = { "OSC", "SUB 1", "SUB 2" };
            for (int k = 0; k < 3; ++k)
            {
                const auto id = routeId (s, k);
                const auto p = routeRect (s, k);
                const bool on = v[id] > .5f;
                c.plate (p.x + 3, p.y + 5, p.w - 7, 24, on ? accent : ink::panel,
                         focused (id) ? ink::paper : on ? accent : ink::edge);
                c.center (p.x, p.y + 11, p.w, names[k], on ? ink::bg : ink::label, Control);
                if (focused (id)) c.frame (p.x + 1, p.y + 3, p.w - 3, 28, ink::paper);
            }
        }

        int previous = 0;
        for (int k = 0; k < 4; ++k)
        {
            const auto p = stepRect (s, k, routes (page));
            const uint32_t id = stepId (s, k);
            const bool active = stepOn (s) == k;
            const int x = p.x + 29, mid = p.y + p.h / 2 - 3;
            const int y = mid - int (std::lround (v[id] * (p.h / 2 - 15)));
            if (active)
            {
                for (int j = 6; j < p.h - 5; ++j)
                    c.box (p.x + 2, p.y + j, 53, 1, mix (ink::bg, accent, 10 + j * 48 / p.h));
                c.box (p.x + 5, p.y + p.h - 8, 47, 3, accent);
            }
            else c.box (p.x + 9, p.y + p.h - 7, 40, 1, ink::track);
            for (int dy : { -1, 0, 1 })
                c.box (x - 4, mid + dy * (p.h / 2 - 16), 9, 1, ink::track);
            c.box (x, p.y + 11, 1, p.h - 26, ink::track);
            if (k)
            {
                c.box (x - 33, previous - 1, 4, 2, accent);
                c.box (x - 30, std::min (y, previous) - 1, 2, std::abs (y - previous) + 2, accent);
                c.box (x - 29, y - 1, 3, 2, accent);
            }
            c.box (x - 27, y - 1, 54, 2, accent);
            previous = y;
            if (active)
            {
                diamond (c, x, y, 10, ink::bg);
                diamond (c, x, y, 9, accent);
                diamond (c, x, y, 5, ink::paper);
            }
            else jewel (c, x, y, accent);
            if (focused (id)) c.frame (p.x + 2, p.y + 4, 54, p.h - 8, ink::paper);
        }
    }

    void oscillator (Canvas& c, int s) const
    {
        const auto r = regionRect (rSeq + s);
        const Ink accent = ink::lane[s];
        const int wave = int (v[waveId (s)]);
        c.print (r.x, r.y, orbits::casework, 304, 304, 89);
        legend (c, r.x + 35, r.y + 7, s ? orbits::vcoTwo : orbits::vcoOne, accent);
        if (page == 6 + s) c.box (r.x + 14, r.y + 25, 42, 2, accent);
        if (focused (waveId (s))) c.frame (r.x + 80, r.y + 3, 220, 25, ink::paper);
        c.right (r.x + 287, r.y + 10, waveNames[wave], ink::label, Control);
        int last = 0;
        for (int i = 0; i < 88; ++i)
        {
            const int t = i % 44;
            const int y = r.y + 9 + (wave == 2 ? 12 - t * 12 / 43 : t < (wave ? 12 : 22) ? 0 : 12);
            if (i) c.box (r.x + 98 + i, std::min (y, last), 1, std::abs (y - last) + 1, accent);
            last = y;
        }
        for (int k = 0; k < 3; ++k)
        {
            const auto p = vcoRect (s, k, false), l = vcoRect (s, k, true);
            const auto pitch = vcoId (s, k, false), level = vcoId (s, k, true);
            char text[32];
            if (! k) formatParam (paramTable[paramIndex (pitch)], v[pitch], text, sizeof text);
            else std::snprintf (text, sizeof text, "Sub %d   /%d", k, int (v[pitch]));
            if (focused (pitch)) c.frame (p.x + 2, p.y, p.w - 5, p.h, ink::paper);
            c.center (p.x, p.y + 10, p.w, text, ink::paper, Control);
            if (focused (level)) c.frame (l.x + 2, l.y, l.w - 5, l.h - 3, ink::paper);
            const int span = int (std::lround (v[level] * 72));
            c.box (l.x + 14, l.y + 12, 72, 3, ink::track);
            c.box (l.x + 14, l.y + 12, span, 3, accent);
            jewel (c, l.x + 14 + span, l.y + 13, accent);
        }
    }

    void status (Canvas& c) const
    {
        constexpr const char* tips[] = { "Tap a jewel to connect", "Tap a jewel to connect", "Clock and transport",
                                         "Drag a step to set pitch", "Drag a step to set pitch", "Tap a voice to connect",
                                         "Drag pitch or level", "Drag pitch or level", "Tap a wave to change it" };
        if (page < 9) c.center (336, 233, 222, tips[page], ink::label, Control);
        for (int i = 0; i < 2; ++i)
        {
            const uint32_t id = transportIds[i];
            const auto r = transportRect (i);
            const bool lit = focused (id) || (id == I::run && v[id] > .5f);
            c.print (r.x + 2, r.y + 3, lit ? orbits::litKey : orbits::key, 108, 108, 30);
            legend (c, r.x + 55, r.y + 11, i ? orbits::trigger : v[id] > .5f ? orbits::run : orbits::stop,
                    lit ? ink::bg : ink::label);
            if (focused (id)) c.frame (r.x + 2, r.y + 3, 107, 30, ink::paper);
        }
    }

    void banks (Canvas& c) const
    {
        if (bankCount (pages[page].tab) == 1)
        {
            constexpr const char* tips[] = { "Drag a level to mix the voices", "Shape the filter with the six knobs",
                                             "Shape the volume with the six knobs" };
            c.text (15, 233, tips[page - 9], ink::label, Control);
            return;
        }
        for (int i = 0; i < 3; ++i)
        {
            const Rect r = bankRect (i);
            const int id = bankPage (page, i);
            const bool on = id == page;
            c.print (r.x + 2, r.y + 3, on ? orbits::litKey : orbits::key, 108, 108, 30);
            legend (c, r.x + 56, r.y + 11, orbits::banks + id * 87 * 17, on ? ink::bg : ink::label);
        }
    }

    // One graphical control above each DriftOS knob. An edit shows its full readout in the nameplate.
    void card (Canvas& c, int slot) const
    {
        const Rect r = regionRect (rCard + slot);
        const uint32_t id = pages[page].ids[slot];
        const auto& info = paramTable[paramIndex (id)];
        const bool touched = focused (id);
        Ink accent = ink::silver;
        if (page <= 1 && slot % 3) accent = ink::lane[slot % 3 - 1];
        if (page == 3 || page == 4) accent = ink::lane[page - 3];
        if (page == 5 || page == 9) accent = ink::lane[slot / 3];
        if (page == 6 || page == 7) accent = ink::lane[page - 6];
        if (page == 8 && slot < 2) accent = ink::lane[slot];
        if (page == 10 || page == 11)
            accent = id == I::egMode ? ink::silver : id == I::volume || id == I::vcaAttack || id == I::vcaDecay
                   ? ink::lane[1] : ink::lane[0];
        c.print (r.x, r.y, orbits::strip, 130, 130, 29);
        if (touched) c.frame (r.x + 1, r.y + 1, 128, 27, ink::paper);
        if (info.kind == Kind::button)
        {
            c.plate (r.x + 10, r.y + 3, 110, 23, touched ? accent : ink::face, accent);
            c.center (r.x, r.y + 9, r.w, shortNames[id], touched ? ink::bg : ink::paper, Control);
            return;
        }
        if (info.kind == Kind::choice && info.max == 1)
        {
            const bool on = v[id] >= .5f;
            c.plate (r.x + 38, r.y + 6, 54, 17, on ? mix (ink::panel, accent, 70) : ink::bg, on ? accent : ink::edge);
            c.plate (r.x + (on ? 65 : 40), r.y + 7, 25, 15, on ? accent : ink::muted, ink::silver, 3);
            return;
        }
        if (info.unit == Unit::attack || info.unit == Unit::decay)
        {
            const bool fall = info.unit == Unit::decay;
            const int span = 15 + int (v[id] * 78);
            int previous = 0;
            for (int i = 0; i <= span; ++i)
            {
                const int t = (i * 256 + span / 2) / span;
                const int y = r.y + 23 - (fall ? orbits::fall[t] : orbits::rise[t]) * 17 / 37;
                const int x = r.x + (fall ? 17 + i : 111 - i);
                c.box (x, y, 1, r.y + 24 - y, mix (ink::panel, accent, 64));
                if (i) c.box (x, previous, 1, y - previous + 2, accent);
                previous = y;
            }
            return;
        }
        const float at = (v[id] - info.min) / (info.max - info.min);
        const int end = int (std::lround (98 * at)), start = info.min < 0 ? 49 : 0;
        c.box (r.x + 16, r.y + 13, 98, 3, ink::track);
        c.box (r.x + 16 + std::min (start, end), r.y + 13, std::abs (end - start), 3, accent);
        jewel (c, r.x + 16 + end, r.y + 14, accent);
    }
};
} // namespace sp16
} // namespace necronomicon
