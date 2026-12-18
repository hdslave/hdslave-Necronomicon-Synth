// The SP-16 edition's page (NECRONOMICON_SP16 only): Necronomicon on the 780 x 285 canvas of the
// org.sixteen.screen extension. The four rhythm generators turn their stained-glass wheels as on the MPC page, the
// two VCOs show their subharmonics, the sequencers show their steps and the one playing, and six cards follow the
// encoders' page. The page edits through Edits: gestures and values the audio side sends to the host.
#pragma once

#include "sp16_layout.h"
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
// The unrouted wheels' colours go round once in four bars, as on the MPC page.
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
    int flash = 0;        // a clock just struck: the wheels' current dots flare, smaller at each timer tick
    bool animate = false; // the host gives timers: without them the dots do not flare

    Editor()
    {
        for (int t = 0; t < tabCount; ++t) remembered[t] = firstPage (t);
    }
    void select (int next)
    {
        page = next;
        remembered[pages[next].tab] = next;
    }
    bool moving() const { return flash > 0; }

    void open (int canvasW, int canvasH, uint64_t pos)
    {
        w = canvasW;
        h = canvasH;
        if ((w != width || h != height) && ! big) big.reset (new (std::nothrow) uint32_t[size_t (width) * height]);
        lastClocks = pos >> 4;
        flash = 0;
        for (auto& s : shown) s = 0; // a reopened page's surface is new: the first render paints whole
    }
    void close()
    {
        flash = 0;
        down = false;
        held = none;
        for (auto& s : shown) s = 0;
    }

    // The parameters the page shows now, one bit each by table row: a host's change to any other needs no paint.
    uint64_t visibleMask() const
    {
        uint64_t mask = 0;
        auto add = [&] (uint32_t id) { mask |= uint64_t (1) << paramIndex (id); };
        for (int g = 0; g < 4; ++g)
            for (int k = 0; k < 3; ++k) add (rhythmId (g, k));
        for (int v = 0; v < 2; ++v)
        {
            add (waveId (v));
            for (int c = 0; c < 3; ++c) add (vcoId (v, c, false)), add (vcoId (v, c, true));
        }
        for (int s = 0; s < 2; ++s)
            for (int k = 0; k < 4; ++k) add (stepId (s, k)), add (routeId (s, k % 3));
        for (uint32_t id : { I::seqOct, I::clockDiv, I::rhythmLogic, I::run }) add (id);
        for (uint32_t id : pages[page].ids) add (id);
        return mask;
    }

    // Paints what changed since the last render (everything on force) and lists it in `rects`. A canvas other than
    // 780 x 285 shows the page scaled from a full-size copy.
    uint32_t render (const sixteen_screen_surface_t& s, bool force, sixteen_screen_rect_t* rects, uint32_t maxRects,
                     const std::atomic<float>* values, uint64_t position, int colors)
    {
        for (uint32_t i = 0; i < paramCount; ++i) v[paramTable[i].id] = values[i].load (std::memory_order_relaxed);
        pos = position;
        colorStep = colors;
        if ((pos >> 4) != lastClocks && animate) flash = 2;
        lastClocks = pos >> 4;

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
        if (force)
        {
            c.only ({ 0, 0, width, height });
            background (c);
        }
        Rect changed[regionCount];
        int count = 0;
        for (int r = 0; r < regionCount; ++r)
        {
            const uint64_t sig = signature (r);
            if (! force && sig == shown[r]) continue;
            shown[r] = sig;
            c.only (regionRect (r));
            background (c);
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
    uint64_t shown[regionCount] {};
    uint64_t lastClocks = 0, pos = 0;
    int colorStep = 0;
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

    // Everything a region shows: it is repainted when this changes.
    uint64_t signature (int r) const
    {
        Hash k;
        k.add (uint64_t (r));
        auto hold = [&] (uint32_t id) { k.add (held == id ? 1 : 0); };
        if (r == rStatus)
            for (uint32_t id : { I::clockDiv, I::rhythmLogic, I::run }) k.value (v[id]);
        else if (r == rTabs)
        {
            k.add (uint64_t (page));
            for (int t = 0; t < tabCount; ++t) k.add (uint64_t (remembered[t])); // each tab's lit dot
        }
        else if (r >= rWheel && r < rVco)
        {
            const int g = r - rWheel;
            for (int knob = 0; knob < 3; ++knob) k.value (v[rhythmId (g, knob)]), hold (rhythmId (g, knob));
            k.add (uint64_t (page == g / 2));
            k.add ((pos >> 4) % uint64_t (divisor (g)));
            k.add (uint64_t (flash));
            if (! route (g)) k.add (uint64_t (colorStep));
        }
        else if (r >= rVco && r < rSeq)
        {
            const int n = r - rVco;
            k.value (v[waveId (n)]), hold (waveId (n));
            for (int c = 0; c < 3; ++c)
                for (bool level : { false, true }) k.value (v[vcoId (n, c, level)]), hold (vcoId (n, c, level));
            k.add (uint64_t (page == 6 + n));
        }
        else if (r >= rSeq && r < rBanks)
        {
            const int s = r - rSeq;
            for (int n = 0; n < 4; ++n) k.value (v[stepId (s, n)]), hold (stepId (s, n));
            for (int t = 0; t < 3; ++t) k.value (v[routeId (s, t)]);
            k.value (v[I::seqOct]);
            k.add (uint64_t (stepOn (s)));
            k.add (uint64_t (page == 3 + s));
        }
        else if (r == rBanks)
            k.add (uint64_t (page));
        else if (r >= rCard)
        {
            const uint32_t id = pages[page].ids[r - rCard];
            k.add (id);
            k.value (v[id]);
            k.value (v[I::seqOct]);
            hold (id);
        }
        return k.h;
    }

    static void background (Canvas& c)
    {
        c.box (0, 0, width, height, ink::bg);
        c.box (4, 42, width - 8, 1, ink::rim);
    }

    // A cut-corner chip with centred 13 px text.
    static void chip (Canvas& c, Rect r, const char* text, bool on, bool touched)
    {
        c.plate (r.x, r.y, r.w, r.h, on ? ink::lilac : ink::plateOff, touched ? ink::amber : on ? ink::paper : ink::rimSoft);
        c.center (r.x, r.y + (r.h - 9) / 2, r.w, text, on ? ink::bg : ink::label, Label);
    }

    void paint (Canvas& c, int r) const
    {
        if (r == rTitle) c.print (6, 4, art::titlePrint, 247, 247, 36);
        else if (r == rStatus) status (c);
        else if (r == rTabs) tabs (c);
        else if (r < rVco) wheel (c, r - rWheel);
        else if (r < rSeq) vco (c, r - rVco);
        else if (r < rBanks) sequencer (c, r - rSeq);
        else if (r == rBanks) banks (c);
        else card (c, r - rCard);
    }

    void status (Canvas& c) const
    {
        const bool running = v[I::run] >= 0.5f;
        c.text (262, 8, "CLOCK", ink::muted);
        c.right (372, 7, clockDivChoices[int (v[I::clockDiv])], ink::paper, Control);
        c.text (262, 26, v[I::rhythmLogic] >= 0.5f ? "LOGIC XOR" : "LOGIC OR", ink::soft);
        c.right (372, 26, running ? "RUN" : "STOP", running ? ink::amber : ink::muted);
    }

    void tabs (Canvas& c) const
    {
        const int current = pages[page].tab;
        for (int t = 0; t < tabCount; ++t)
        {
            const Rect r = tabRect (t);
            const bool on = t == current;
            c.plate (r.x, r.y, r.w, r.h, on ? ink::lilac : ink::card, on ? ink::paper : ink::rimSoft);
            c.center (r.x, r.y + 7, r.w, tabNames[t], on ? ink::bg : ink::label);
            const int n = bankCount (t);
            if (n < 2) continue;
            const int left = r.x + (r.w - (12 * n - 4)) / 2;
            for (int i = 0; i < n; ++i)
            {
                const bool lit = firstPage (t) + i == remembered[t];
                const Ink dot = on ? (lit ? ink::bg : mix (ink::lilac, ink::bg, 80)) : (lit ? ink::label : ink::dim);
                c.box (left + 12 * i, r.y + 23, 8, 2, dot);
            }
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

    // A rhythm generator: the MPC page's wheel (the deck's silver ring and the stained-glass lens that turns with
    // the divisor), its count, and two chips routing it to the sequencers.
    void wheel (Canvas& c, int g) const
    {
        const Rect r = regionRect (rWheel + g);
        const int column = g * 80 * 3;
        c.print (r.x, r.y, art::rhythmDeck + column, 320, 80, 110);
        c.box (r.x, r.y + 110, r.w, r.h - 110, 0xff130c26);
        const uint32_t div = rhythmId (g, 0);
        const bool chosen = page == g / 2, editing = held == div;
        if (chosen || editing) c.print (r.x, r.y + 78, (editing ? art::editPlate : art::focusPlate) + column, 320, 80, 14);

        Ink shifted[256];
        const Ink* palette = art::stainedPalette;
        if (! route (g))
        {
            shiftPalette (shifted, colorStep + 11 * g);
            palette = shifted;
        }
        const int d = divisor (g), phase = int ((pos >> 4) % uint64_t (d));
        const int cx = r.x + 43 - 2 * g, cy = r.y + 48;
        constexpr int size = 56;
        const auto* lens = art::lens + (d * (d - 1) / 2 + phase) * size * size;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x, ++lens)
                if (*lens) c.dot (cx - size / 2 + x, cy - size / 2 + y, palette[*lens]);
        for (int n = 0; n < d; ++n)
        {
            const double a = n * 6.283185307179586 / d;
            const int x = cx + int (std::lround (26.1 * std::sin (a))), y = cy - int (std::lround (26.1 * std::cos (a)));
            if (n == phase)
            {
                const int length = 3 + flash;
                c.box (x - length, y, 2 * length + 1, 1, ink::paper);
                c.box (x, y - length, 1, 2 * length + 1, ink::paper);
                c.box (x - 1, y - 1, 3, 3, ink::paper);
            }
            else c.box (x - 1, y, 2, 1, ink::glint);
        }
        char text[24];
        std::snprintf (text, sizeof text, "R%d  /%d", g + 1, d);
        c.center (cx - 40, r.y + 81, 80, text, chosen || editing ? ink::bg : ink::paper);
        for (int k = 0; k < 2; ++k)
        {
            const uint32_t id = rhythmId (g, k + 1);
            const bool on = v[id] >= 0.5f, touched = held == id;
            const Rect plate { r.x + 10 + 35 * k - 2 * g, r.y + 93, 31, 12 };
            c.plate (plate.x, plate.y, plate.w, plate.h, on ? ink::amber : ink::plateOff,
                     touched ? ink::lilac : on ? ink::amberEdge : ink::rimSoft, 2);
            c.center (plate.x, plate.y + 2, plate.w, k ? "S2" : "S1", on ? ink::bg : ink::muted);
        }
    }

    // One cycle shape a column of the VCO panel plays: the VCO and its subs square, the VCO a pulse and its subs
    // sawtooth, or all sawtooth (the three WAVE positions), `cycles` of them across.
    static void trace (Canvas& c, int x, int y, float cycles, int wave, bool sub, Ink color)
    {
        auto at = [&] (int i) {
            const float t = i * cycles / 60.0f, phase = t - std::floor (t);
            if (wave == 0 || (wave == 1 && ! sub)) return (phase < (wave == 0 ? 0.5f : 0.3f)) ? -6.0f : 6.0f;
            return 6.0f - 12.0f * phase;
        };
        for (int i = 0; i < 60; ++i) c.line (float (x + i), y + at (i), float (x + i + 1), y + at (i + 1), 1.2f, color);
    }

    // A VCO: its frequency and wave, its two subharmonics (divisor and pitch), the three levels.
    void vco (Canvas& c, int n) const
    {
        const Rect r = regionRect (rVco + n);
        const bool chosen = page == 6 + n;
        c.plate (r.x, r.y, r.w, r.h, ink::panel, chosen ? ink::glint : ink::rim, 5);
        char text[48];
        std::snprintf (text, sizeof text, "VCO %d", n + 1);
        c.text (r.x + 10, r.y + 6, text, chosen ? ink::lilac : ink::paper, Control);
        const int wave = std::clamp (int (v[waveId (n)]), 0, 2);
        c.plate (r.x + 122, r.y + 4, 92, 18, ink::card, held == waveId (n) ? ink::amber : ink::rimSoft, 3);
        c.center (r.x + 122, r.y + 8, 92, waveNames[wave], ink::label);
        const float hz = vcoHz (v[vcoId (n, 0, false)]);
        for (int col = 0; col < 3; ++col)
        {
            const int x = r.x + 7 + 71 * col;
            const uint32_t pitch = vcoId (n, col, false), level = vcoId (n, col, true);
            c.text (x, r.y + 28, col == 0 ? "OSC" : col == 1 ? "SUB 1" : "SUB 2", ink::muted);
            char big[24], small[24];
            const int div = col ? std::clamp (int (v[pitch]), 1, 16) : 1;
            if (col == 0)
            {
                std::snprintf (big, sizeof big, hz < 1000.0f ? "%.1f" : "%.0f", hz);
                std::snprintf (small, sizeof small, "Hz");
            }
            else
            {
                const float f = hz / float (div);
                std::snprintf (big, sizeof big, "1/%d", div);
                if (f < 1000.0f) std::snprintf (small, sizeof small, "%.1f Hz", f);
                else std::snprintf (small, sizeof small, "%.2f kHz", f / 1000.0f);
            }
            c.text (x, r.y + 42, big, held == pitch ? ink::amber : ink::paper, Value);
            c.text (x, r.y + 62, small, ink::muted);
            const float amount = v[level];
            trace (c, x, r.y + 83, 4.0f / float (div), wave, col != 0, mix (ink::dim, ink::glint, 64 + unsigned (192.0f * amount)));
            const bool touched = held == level;
            c.box (x, r.y + 98, 40, 4, ink::track);
            c.box (x, r.y + 98, int (std::lround (40.0f * amount)), 4, touched ? ink::amber : ink::lilac);
            std::snprintf (text, sizeof text, "%d", int (std::lround (amount * 100.0f)));
            c.right (x + 62, r.y + 95, text, touched ? ink::amber : ink::label);
        }
    }

    // A sequencer: where it is routed, its four steps in semitones with a bipolar bar, the playing step lit.
    void sequencer (Canvas& c, int s) const
    {
        const Rect r = regionRect (rSeq + s);
        const bool chosen = page == 3 + s;
        c.plate (r.x, r.y, r.w, r.h, ink::panel, chosen ? ink::glint : ink::rim, 5);
        c.text (r.x + 8, r.y + 9, s ? "SEQ 2" : "SEQ 1", chosen ? ink::lilac : ink::paper, Control);
        constexpr const char* targets[] = { "OSC", "S1", "S2" };
        constexpr int left[] = { 3, 30, 47 }, wide[] = { 25, 15, 15 };
        for (int t = 0; t < 3; ++t)
        {
            const bool on = v[routeId (s, t)] >= 0.5f;
            c.plate (r.x + left[t], r.y + 34, wide[t], 14, on ? ink::amber : ink::plateOff, on ? ink::amberEdge : ink::rimSoft, 2);
            c.center (r.x + left[t], r.y + 37, wide[t], targets[t], on ? ink::bg : ink::muted);
        }
        const float octaves = stepOctaves (v[I::seqOct]);
        for (int n = 0; n < 4; ++n)
        {
            const Rect cell = stepRect (s, n);
            const uint32_t id = stepId (s, n);
            const bool playing = stepOn (s) == n, touched = held == id;
            c.plate (cell.x, cell.y, cell.w, cell.h, playing ? ink::amber : ink::plateOff,
                     touched ? ink::lilac : playing ? ink::amberEdge : ink::rimSoft, 4);
            const Ink text = playing ? ink::bg : ink::label;
            const char number[] = { char ('1' + n), 0 };
            c.text (cell.x + 6, cell.y + 5, number, text);
            char value[16];
            std::snprintf (value, sizeof value, "%+.1f", double (v[id] * octaves * 12.0f));
            c.text (cell.x + 6, cell.y + 20, value, playing ? ink::bg : touched ? ink::amber : ink::paper, Control);
            c.text (cell.x + 6, cell.y + 38, "st", playing ? ink::bg : ink::muted);
            const int centre = cell.y + 27, length = int (std::lround (std::fabs (v[id]) * 21.0f));
            c.box (cell.x + 52, cell.y + 6, 4, 42, playing ? mix (ink::amber, ink::bg, 64) : ink::track);
            c.box (cell.x + 52, v[id] > 0 ? centre - length : centre, 4, length, playing ? ink::bg : ink::lilac);
            c.box (cell.x + 50, centre, 8, 1, playing ? ink::bg : ink::muted);
        }
    }

    void banks (Canvas& c) const
    {
        const int tab = pages[page].tab, n = bankCount (tab);
        for (int i = 0, at = firstPage (tab); i < n && at + i < pageCount; ++i)
            chip (c, bankRect (i, n), pages[at + i].chip, at + i == page, false);
    }

    // Encoder K1-K6's card: the parameter, its value and a bar (from the middle for the bipolar ones).
    void card (Canvas& c, int slot) const
    {
        const Rect r = regionRect (rCard + slot);
        const uint32_t id = pages[page].ids[slot];
        const auto& info = paramTable[paramIndex (id)];
        const bool touched = held == id, button = info.kind == necronomicon::Kind::button;
        const bool lit = button && touched;
        c.plate (r.x, r.y, r.w, r.h, lit ? ink::amber : touched ? ink::cardOn : ink::card,
                 lit ? ink::amberEdge : touched ? ink::lilac : ink::rimSoft, 4);
        const char tag[] = { 'K', char ('1' + slot), 0 };
        c.text (r.x + 7, r.y + 6, tag, lit ? ink::bg : ink::amber);
        char text[48];
        std::snprintf (text, sizeof text, "%s", shortNames[id]);
        fit (text, r.w - 34, Label);
        c.text (r.x + 28, r.y + 6, text, lit ? ink::bg : ink::label);
        if (button)
        {
            c.text (r.x + 8, r.y + 19, touched ? "PRESSED" : "PRESS", lit ? ink::bg : ink::soft, Value);
            return;
        }
        formatParam (info, v[id], text, sizeof text, stepOctaves (v[I::seqOct]));
        char* unit = std::strchr (text, ' ');
        if (unit) *unit++ = 0;
        const Type size = Canvas::measure (text, Value) <= 130 ? Value : Control;
        c.text (r.x + 8, r.y + (size == Value ? 19 : 23), text, touched ? ink::amber : ink::paper, size);
        if (unit) c.text (r.x + 13 + Canvas::measure (text, size), r.y + 26, unit, ink::muted);
        const float span = info.max - info.min, at = span > 0 ? (v[id] - info.min) / span : 0.0f;
        const int length = int (std::lround (130.0f * std::clamp (at, 0.0f, 1.0f)));
        c.box (r.x + 8, r.y + 40, 130, 3, ink::track);
        const Ink fill = touched ? ink::amber : ink::lilac;
        if (info.min < 0) // bipolar: from the middle
            c.box (std::min (r.x + 8 + 65, r.x + 8 + length), r.y + 40, std::abs (length - 65), 3, fill);
        else
            c.box (r.x + 8, r.y + 40, length, 3, fill);
    }
};
} // namespace sp16
} // namespace necronomicon
