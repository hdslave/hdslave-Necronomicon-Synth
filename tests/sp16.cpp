// The SP-16 edition's page against a small host, through the built .clap only (the page plan, sp16_layout.h, says
// where the controls are): the encoder pages, the selector, every touch control's drag and tap, gestures and
// mark_dirty, a drag cut short (page closed, preset loaded), state, the dirty rectangles against whole paints, what
// asks for a paint, a small canvas, the older screen API, and the panel captures (PNG, in OUT_FOLDER).
//   sp16 Necronomicon-sp16.clap OUT_FOLDER
#include "../src/sp16_layout.h"
#include "png.h"

#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace necronomicon;
namespace L = necronomicon::sp16;
namespace I = necronomicon::ParamId;
int checks = 0, failures = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define REQUIRE(c) do { ++checks; if (! (c)) { std::printf ("FAIL %s:%d  %s (stopping)\n", __FILE__, __LINE__, #c); std::exit (1); } } while (0)

const clap_plugin_factory* factory = nullptr;
std::string out;

// The host: what the plug-in asks of it, counted.
int paints = 0, wakes = 0, flushes = 0, callbacks = 0, marks = 0, timers = 0, textRescans = 0;
bool offerTimers = true, offerDisplay = true;
clap_id suggested = CLAP_INVALID_ID;
const void* extension (const clap_host*, const char* id)
{
    static const clap_host_remote_controls remote { [] (const clap_host*) {}, [] (const clap_host*, clap_id page) { suggested = page; } };
    static const clap_host_params params { [] (const clap_host*, clap_param_rescan_flags f) { textRescans += (f & CLAP_PARAM_RESCAN_TEXT) != 0; },
                                           [] (const clap_host*, clap_id, clap_param_clear_flags) {}, [] (const clap_host*) { ++flushes; } };
    static const clap_host_state state { [] (const clap_host*) { ++marks; } };
    static const sixteen_host_screen_t display { sizeof display, SIXTEEN_SCREEN_VERSION, [] (const void*) { ++paints; } };
    static const clap_host_timer_support timer {
        [] (const clap_host*, uint32_t ms, clap_id* t) { CHECK (ms > 0 && timers == 0); *t = 42; ++timers; return true; },
        [] (const clap_host*, clap_id t) { CHECK (t == 42 && timers == 1); --timers; return true; }
    };
    if (! std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS)) return &remote;
    if (! std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
    if (! std::strcmp (id, CLAP_EXT_STATE)) return &state;
    if (! std::strcmp (id, SIXTEEN_EXT_SCREEN_HOST)) return offerDisplay ? &display : nullptr;
    if (! std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return offerTimers ? &timer : nullptr;
    return nullptr;
}
const clap_host host { CLAP_VERSION, nullptr, "Necronomicon SP-16 test", "tests", "", "1", extension,
                       [] (const clap_host*) {}, [] (const clap_host*) { ++wakes; }, [] (const clap_host*) { ++callbacks; } };

struct Inputs
{
    std::vector<const clap_event_header*> list;
    clap_input_events in { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Inputs*> (e->ctx)->list.size(); },
                           [] (const clap_input_events* e, uint32_t i) { return static_cast<const Inputs*> (e->ctx)->list[i]; } };
};

// What the plug-in sends: each gesture must open before its values and close once; `room` events, then refusals.
struct Output
{
    std::set<clap_id> open;
    std::vector<clap_id> changes, began, ended;
    int loose = 0; // values outside a gesture
    unsigned room = 100000;
    clap_output_events events { this, [] (const clap_output_events* o, const clap_event_header* e) {
        auto& self = *static_cast<Output*> (o->ctx);
        if (! self.room) return false;
        --self.room;
        CHECK (e->time == 0 && e->space_id == CLAP_CORE_EVENT_SPACE_ID);
        if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto& v = *reinterpret_cast<const clap_event_param_value*> (e);
            CHECK (v.note_id == -1 && v.key == -1 && v.channel == -1 && v.port_index == -1);
            if (! self.open.count (v.param_id)) ++self.loose;
            self.changes.push_back (v.param_id);
        }
        else if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || e->type == CLAP_EVENT_PARAM_GESTURE_END)
        {
            const auto id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
            if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) { CHECK (self.open.insert (id).second); self.began.push_back (id); }
            else { CHECK (self.open.erase (id) == 1); self.ended.push_back (id); }
        }
        else CHECK (! "an unexpected output event");
        return true;
    } };
    void clear() { changes.clear(), began.clear(), ended.clear(); }
};

struct Host
{
    const clap_plugin* p = nullptr;
    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const sixteen_plugin_screen_t* screen = nullptr;
    const sixteen_plugin_screen_v1_t* legacy = nullptr;
    const clap_plugin_remote_controls* pages = nullptr;
    const clap_plugin_timer_support* timer = nullptr;
    Output output;
    std::vector<float> left;
    double beats = 0;
    bool playing = false;

    explicit Host (bool activate = true)
    {
        p = factory->create_plugin (factory, &host, "com.hdslave.necronomicon");
        REQUIRE (p && p->init (p));
        params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
        screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        legacy = static_cast<const sixteen_plugin_screen_v1_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN_V1));
        pages = static_cast<const clap_plugin_remote_controls*> (p->get_extension (p, CLAP_EXT_REMOTE_CONTROLS));
        timer = static_cast<const clap_plugin_timer_support*> (p->get_extension (p, CLAP_EXT_TIMER_SUPPORT));
        REQUIRE (params && state && screen && legacy && pages && timer);
        REQUIRE (screen->struct_size == sizeof (sixteen_plugin_screen_t) && screen->version == SIXTEEN_SCREEN_VERSION);
        if (activate) start();
    }
    void start() { REQUIRE (p->activate (p, 44100, 1, 64) && p->start_processing (p)); }
    ~Host()
    {
        if (! p) return; // destroyed by hand (test 7): nothing left to stop
        p->stop_processing (p);
        p->deactivate (p);
        p->destroy (p);
    }
    double get (clap_id id)
    {
        double v = -99;
        CHECK (params->get_value (p, id, &v));
        return v;
    }
    std::vector<double> all()
    {
        std::vector<double> v;
        for (uint32_t i = 0; i < paramCount; ++i) v.push_back (get (paramTable[i].id));
        return v;
    }
    // A value from the host, as a flush between blocks.
    void set (clap_id id, double value)
    {
        clap_event_param_value v {};
        v.header = { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.param_id = id;
        v.value = value;
        Inputs input;
        input.list.push_back (&v.header);
        params->flush (p, &input.in, &output.events);
    }
    bool preset (const char* key)
    {
        auto* load = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
        return load && load->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key);
    }
    // One block at 120 BPM in 4/4, playing or not; returns its peak.
    float block (uint32_t n = 64, const clap_event_header* event = nullptr)
    {
        Inputs input;
        if (event) input.list.push_back (event);
        float l[64] {}, r[64] {};
        float* channels[] = { l, r };
        clap_audio_buffer port {};
        port.data32 = channels;
        port.channel_count = 2;
        clap_event_transport t {};
        t.header = { sizeof t, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE
                | (playing ? uint32_t (CLAP_TRANSPORT_IS_PLAYING) : 0u);
        t.tempo = 120;
        t.tsig_num = t.tsig_denom = 4;
        t.song_pos_beats = std::llround (beats * CLAP_BEATTIME_FACTOR);
        t.bar_number = int32_t (beats / 4);
        t.bar_start = std::llround (std::floor (beats / 4) * 4 * CLAP_BEATTIME_FACTOR);
        clap_process run {};
        run.frames_count = n;
        run.transport = &t;
        run.audio_outputs = &port;
        run.audio_outputs_count = 1;
        run.in_events = &input.in;
        run.out_events = &output.events;
        CHECK (p->process (p, &run) == CLAP_PROCESS_CONTINUE);
        float peak = 0;
        for (uint32_t i = 0; i < n; ++i)
        {
            CHECK (std::isfinite (l[i]) && l[i] == r[i]);
            peak = std::max (peak, std::fabs (l[i]));
        }
        left.insert (left.end(), l, l + n);
        if (playing) beats += n * 2.0 / 44100.0;
        return peak;
    }
    bool down (int x, int y) { return screen->touch (p, SIXTEEN_TOUCH_DOWN, x, y); }
    bool move (int x, int y) { return screen->touch (p, SIXTEEN_TOUCH_MOVE, x, y); }
    bool up (int x, int y) { return screen->touch (p, SIXTEEN_TOUCH_UP, x, y); }
    // A tap counts by its touch: a lift that changes nothing more is not consumed.
    bool tap (int x, int y)
    {
        const bool taken = down (x, y);
        up (x, y);
        return taken;
    }
    // The page the host was last told about.
    int page() const
    {
        for (int i = 0; i < L::pageCount; ++i)
            if (suggested == L::pageId (i)) return i;
        return -1;
    }
    void go (int target)
    {
        for (int i = 0; i < L::pageCount && page() != target; ++i) CHECK (screen->selector_turn (p, 1));
        REQUIRE (page() == target);
    }
};

struct Surface
{
    int w, h, stride;
    std::vector<uint32_t> pixels;
    sixteen_screen_surface_t s;
    Surface (int width = 780, int height = 285, int extra = 7)
        : w (width), h (height), stride (width + extra), pixels (size_t (stride) * height, 0x12345678u),
          s { sizeof s, SIXTEEN_SCREEN_VERSION, pixels.data(), uint16_t (width), uint16_t (height), uint16_t (stride), 0, 0 } {}
    uint32_t at (int x, int y) const { return pixels[size_t (y) * stride + x]; }
    // Nothing past each row's width (the host's), every pixel opaque.
    bool clean() const
    {
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
                if (at (x, y) >> 24 != 255) return false;
            for (int x = w; x < stride; ++x)
                if (at (x, y) != 0x12345678u) return false;
        }
        return true;
    }
};

L::Zone center (const L::Zone& z, int& x, int& y)
{
    x = z.r.x + z.r.w / 2;
    y = z.r.y + z.r.h / 2;
    return z;
}

std::vector<L::Zone> zonesOf (int page)
{
    L::Zone z[L::maxZones];
    const int n = L::zones (page, z);
    return { z, z + n };
}

// The remote-control pages: twelve, each six parameters that exist and differ, two empty slots; every parameter on
// one; ids unique; the older API's six knobs follow the page the selector picks.
void testPages()
{
    Host h;
    const uint32_t count = h.pages->count (h.p);
    CHECK (count == uint32_t (L::pageCount) && count == 12);
    std::set<clap_id> all, ids;
    clap_remote_controls_page page {};
    for (uint32_t i = 0; i < count; ++i)
    {
        REQUIRE (h.pages->get (h.p, i, &page));
        CHECK (ids.insert (page.page_id).second && page.page_id == L::pageId (int (i)));
        CHECK (page.page_name[0] && page.section_name[0] && ! page.is_for_preset);
        std::set<clap_id> here;
        for (int k = 0; k < 6; ++k)
        {
            CHECK (paramIndex (page.param_ids[k]) >= 0);
            CHECK (here.insert (page.param_ids[k]).second);
            all.insert (page.param_ids[k]);
        }
        CHECK (page.param_ids[6] == CLAP_INVALID_ID && page.param_ids[7] == CLAP_INVALID_ID);
        // No brand or instrument names where a player reads.
        for (const char* banned : { "Moog", "Subharmonicon", "Pioneer", "TORAIZ", "Akai", "MPC" })
            CHECK (! std::strstr (page.page_name, banned) && ! std::strstr (page.section_name, banned));
    }
    CHECK (! h.pages->get (h.p, count, &page) && all.size() == paramCount);
    for (unsigned row : { 3u, 4u })
    {
        REQUIRE (h.pages->get (h.p, row, &page));
        CHECK (page.param_ids[4] == I::swing && page.param_ids[5] == I::humanize);
    }
    REQUIRE (h.pages->get (h.p, 11, &page));
    CHECK (page.param_ids[4] == I::accentShape && page.param_ids[5] == I::accentDepth);

    h.screen->on_open (h.p, 780, 285);
    CHECK (timers == 1 && suggested == L::pageId (0));
    for (int step = 1; step <= 2 * L::pageCount; ++step)
    {
        CHECK (h.screen->selector_turn (h.p, 1) && h.page() == step % L::pageCount);
        uint32_t knobs[6] {};
        char title[SIXTEEN_SCREEN_V1_TAB_NAME_SIZE] {};
        CHECK (h.legacy->knobs (h.p, knobs, title) && std::strlen (title) > 0);
        REQUIRE (h.pages->get (h.p, uint32_t (h.page()), &page));
        CHECK (std::equal (knobs, knobs + 6, page.param_ids));
    }
    CHECK (h.screen->selector_turn (h.p, -1) && h.page() == L::pageCount - 1);
    CHECK (h.screen->selector_turn (h.p, 13) && h.page() == 0);
    CHECK (! h.screen->selector_turn (h.p, 0));
    // Tabs pick their first page, then the one last used; a bank chip picks its page.
    const auto zones = zonesOf (0);
    for (const auto& z : zones)
        if (z.kind == L::ZoneKind::tab)
        {
            int x, y;
            center (z, x, y);
            CHECK (h.tap (x, y) && L::pages[h.page()].tab == z.index);
        }
    h.go (3);
    for (const auto& z : zonesOf (3))
        if (z.kind == L::ZoneKind::bank)
        {
            int x, y;
            center (z, x, y);
            CHECK (h.tap (x, y) && h.page() == z.index);
        }
    h.go (0);
    const L::Rect seqTab = L::tabRect (1);
    CHECK (h.tap (seqTab.x + 10, seqTab.y + 10) && h.page() == 5); // SEQ remembers ROUTE
    // Nothing above sends a value.
    h.block();
    CHECK (h.output.changes.empty() && h.output.began.empty());
    h.screen->on_close (h.p);
    CHECK (timers == 0);
    std::printf ("%u pages cover all %u parameters; the selector, tabs, banks and the older API's knobs follow them.\n", count, paramCount);
}

// Check the glass independently of the encoder list. All active targets are disjoint and every
// bank has the same physical K1-K6 centres. Exercise a few landmarks by actual panel coordinates.
void testPanelLayout()
{
    Host h;
    h.screen->on_open (h.p, L::width, L::height);
    for (int page = 0; page < L::pageCount; ++page)
    {
        const auto zones = zonesOf (page);
        CHECK (zones.size() <= L::maxZones);
        for (size_t i = 0; i < zones.size(); ++i)
        {
            const auto& z = zones[i];
            CHECK (z.r.x >= 0 && z.r.x + z.r.w <= L::width && z.r.y >= 0 && z.r.y + z.r.h <= L::height);
            CHECK (z.r.w >= 52 && z.r.h >= 27);
            for (size_t j = 0; j < i; ++j) CHECK (z.r.meet (zones[j].r).empty());
            if (z.kind == L::ZoneKind::param && z.index >= 0)
            {
                CHECK (z.r.contains (65 + 130 * z.index, 257));
                CHECK (L::Canvas::measure (L::shortNames[z.id], L::Control) <= 94);
                for (bool on : { false, true }) CHECK (L::Canvas::measure (L::purpose (z.id, on), L::Control) <= 242);
            }
        }
        h.go (page);
        // Simulate another page winning on the host. Tapping the same bank must bind it again.
        suggested = CLAP_INVALID_ID;
        if (page < 9) CHECK (h.tap (56 + page % 3 * 112, 237) && h.page() == page);
        else CHECK (h.tap (559 + (page - 9) * 87, 20) && h.page() == page);
        CHECK (h.tap (728, 237) && h.page() == page); // Trigger does not change banks.
        h.block();
    }
    h.go (0);
    const auto sent = h.get (I::rhythm3Seq2);
    CHECK (h.tap (280, 205) && h.page() == 1 && h.get (I::rhythm3Seq2) != sent);
    CHECK (h.tap (579, 87) && h.page() == 3); // tapping a pitch opens its sequencer
    const auto was = h.get (I::seq2Sub2);
    CHECK (h.tap (741, 147) && h.page() == 5 && h.get (I::seq2Sub2) != was);
    CHECK (h.tap (510, 175) && h.page() == 4);
    CHECK (h.tap (477, 20) && h.page() == 8); // recalls Tune from the bank check
    CHECK (h.tap (510, 57) && h.page() == 6);
    CHECK (h.tap (710, 139) && h.page() == 8); // second oscillator's wave goes to Tune
    CHECK (h.tap (559, 20) && h.page() == 9);
    CHECK (h.tap (638, 110) && h.page() == 9); // level edits stay in Mix
    CHECK (h.tap (646, 20) && h.page() == 10);
    CHECK (h.tap (738, 20) && h.page() == 11);
    CHECK (h.tap (646, 20) && h.page() == 10);
    CHECK (h.tap (309, 102) && h.page() == 1);
    h.screen->on_close (h.p);
}

// One four-way stroke on a control: the value moves during the drag the right way and stays; exactly that parameter
// changes, in one gesture, and the state is marked dirty once.
void strokes (Host& h, const L::Zone& z, int page)
{
    const auto& info = paramTable[paramIndex (z.id)];
    int x, y;
    center (z, x, y);
    const int failed = failures;
    struct Stroke { int dx, dy; };
    for (const auto d : { Stroke { 0, -16 }, Stroke { 16, 0 }, Stroke { 0, 16 }, Stroke { -16, 0 } })
    {
        const bool increase = d.dx > 0 || d.dy < 0;
        h.go (page);
        h.set (z.id, increase ? info.min : info.max);
        h.block();
        h.output.clear();
        const auto before = h.all();
        const int dirty = marks;
        CHECK (h.down (x, y) && h.get (z.id) == before[size_t (paramIndex (z.id))]);
        CHECK (h.move (x + d.dx, y + d.dy));
        const double moved = h.get (z.id);
        CHECK (increase ? moved > info.min : moved < info.max);
        h.block();
        CHECK (h.output.open.size() == 1 && h.output.open.count (z.id));
        CHECK (h.up (x + d.dx, y + d.dy));
        h.block();
        CHECK (h.get (z.id) == moved && h.output.open.empty() && h.output.loose == 0);
        CHECK (h.output.began == std::vector<clap_id> { z.id } && h.output.ended == std::vector<clap_id> { z.id });
        CHECK (! h.output.changes.empty());
        for (auto id : h.output.changes) CHECK (id == z.id);
        CHECK (marks == dirty + 1);
        auto after = h.all();
        after[size_t (paramIndex (z.id))] = before[size_t (paramIndex (z.id))];
        CHECK (after == before);
        if (failures != failed) { std::printf ("  (control %s on page %d, stroke %+d %+d)\n", L::shortNames[z.id], page, d.dx, d.dy); return; }
    }
}

void testControls()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    std::set<clap_id> dragged, pressed;
    int controls = 0;
    for (int page = 0; page < L::pageCount; ++page)
    {
        h.go (page);
        for (const auto& z : zonesOf (page))
        {
            if (z.kind != L::ZoneKind::param) continue;
            ++controls;
            if (paramTable[paramIndex (z.id)].kind == Kind::button)
            {
                // A press: no value, no gesture (the button acts in the next block).
                int x, y;
                center (z, x, y);
                h.output.clear();
                CHECK (h.down (x, y) && h.move (x, y - 20) && h.up (x, y - 20));
                h.block();
                CHECK (h.output.changes.empty() && h.output.began.empty());
                pressed.insert (z.id);
                continue;
            }
            strokes (h, z, page);
            dragged.insert (z.id);
        }
    }
    CHECK (pressed.size() == 3 && dragged.size() + pressed.size() == paramCount);

    // Taps: a choice steps round (in a gesture of its own); a number stays as it is and sends nothing.
    for (int page = 0; page < L::pageCount; ++page)
        for (const auto& z : zonesOf (page))
        {
            if (z.kind != L::ZoneKind::param) continue;
            const auto& info = paramTable[paramIndex (z.id)];
            if (info.kind == Kind::button) continue;
            h.go (page);
            int x, y;
            center (z, x, y);
            const double was = h.get (z.id);
            h.output.clear();
            const int dirty = marks;
            CHECK (h.down (x, y) && h.move (x + 3, y - 3) && h.up (x + 3, y - 3)); // inside the dead zone
            h.block();
            if (info.kind == Kind::choice)
            {
                CHECK (h.get (z.id) == (was >= info.max ? info.min : was + 1));
                CHECK (h.output.began.size() == 1 && h.output.changes == std::vector<clap_id> { z.id } && marks == dirty + 1);
            }
            else
                CHECK (h.get (z.id) == was && h.output.changes.empty() && h.output.began.empty() && marks == dirty);
        }
    h.screen->on_close (h.p);
    std::printf ("%d touch controls on %d pages: four-way drags on %zu parameters and taps passed; %zu buttons press.\n",
                 controls, L::pageCount, dragged.size(), pressed.size());
}

// The CLOCK page's buttons and the selector's push act as the host's own presses at the first frame do (the same
// audio), and change what plays (against no press at all).
void testPresses()
{
    struct Press { int slot; clap_id id; };
    for (const auto press : { Press { 3, I::reset }, Press { 4, I::next }, Press { 5, I::trigger }, Press { -1, I::trigger } })
    {
        Host page, host, none;
        for (Host* x : { &page, &host, &none })
        {
            CHECK (x->preset ("polyrhythm-bass"));
            x->playing = press.id != I::trigger; // Trigger is heard stopped, Reset and Next playing
            for (int i = 0; i < 200; ++i) x->block();
        }
        page.screen->on_open (page.p, 780, 285);
        page.go (2);
        if (press.slot < 0) CHECK (page.screen->selector_push (page.p));
        else
        {
            const L::Rect r = L::regionRect (L::rCard + press.slot);
            CHECK (page.tap (r.x + 20, r.y + 20));
        }
        clap_event_param_value v {};
        v.header = { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.param_id = press.id;
        v.value = 1;
        page.block();
        host.block (64, &v.header);
        none.block();
        for (int i = 0; i < 700; ++i) page.block(), host.block(), none.block();
        CHECK (page.left == host.left && page.left != none.left);
        page.screen->on_close (page.p);
    }
    std::puts ("Reset, Next and Trigger from the page, and the selector's push, play as the host's presses do.");
}

// A drag cut short: the page closing or a preset loading ends its gesture; a value not yet sent gives way to the
// preset's; a stray move or lift after it does nothing.
void testInterrupted()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    const L::Rect card = L::regionRect (L::rCard);
    const clap_id rhythm1 = L::pages[0].ids[0];
    CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y - 30));
    CHECK (h.get (rhythm1) != 4);
    h.output.room = 1;
    h.block();
    CHECK (h.output.open.size() == 1);
    const int dirty = marks;
    h.screen->on_close (h.p);
    CHECK (timers == 0 && marks == dirty + 1);
    h.output.room = 1000;
    h.block();
    CHECK (h.output.open.empty() && h.output.loose == 0);
    CHECK (! h.move (card.x + 70, card.y) && ! h.up (card.x + 70, card.y));
    h.block();
    CHECK (h.output.open.empty());

    h.screen->on_open (h.p, 780, 285);
    h.go (0);
    h.output.clear();
    CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y - 60));
    CHECK (h.preset ("sub-arp"));
    const double loaded = h.get (rhythm1);
    h.block();
    CHECK (h.output.open.empty() && h.get (rhythm1) == loaded);
    for (auto id : h.output.changes) CHECK (id != rhythm1); // the page's value gave way to the preset's
    CHECK (! h.up (card.x + 70, card.y - 60));
    h.block();
    CHECK (h.get (rhythm1) == loaded && h.output.open.empty());
    h.screen->on_close (h.p);
    std::puts ("A drag ends with the page closing or a preset loading, and nothing of it is sent after.");
}

// Edits the host refuses wait (active: a callback asks again; inactive, no queue at all: nothing is asked, so a
// host answering with another empty flush cannot loop) and go out once, in order.
void testRetry()
{
    for (const bool active : { true, false })
    {
        Host h;
        if (! active) h.p->stop_processing (h.p), h.p->deactivate (h.p);
        h.screen->on_open (h.p, 780, 285);
        const L::Rect card = L::regionRect (L::rCard + 3);
        const clap_id rhythm2 = L::pages[0].ids[3];
        CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y + 12) && h.up (card.x + 70, card.y + 12));
        const double dialled = h.get (rhythm2);
        CHECK (dialled == 4);
        Inputs none;
        const int asked = callbacks;
        h.params->flush (h.p, &none.in, nullptr);
        h.params->flush (h.p, &none.in, nullptr);
        CHECK (callbacks == asked);
        h.output.room = 1;
        if (active) h.block(); else h.params->flush (h.p, &none.in, &h.output.events);
        CHECK (callbacks == asked + 1 && h.output.open.size() == 1);
        h.output.room = 1000;
        if (active) h.block(); else h.params->flush (h.p, &none.in, &h.output.events);
        if (active) h.block(); else h.params->flush (h.p, &none.in, &h.output.events);
        CHECK (h.output.changes == std::vector<clap_id> { rhythm2 } && h.output.open.empty() && h.output.began.size() == 1);
        h.screen->on_close (h.p);
        if (! active) CHECK (h.p->activate (h.p, 44100, 1, 64) && h.p->start_processing (h.p));
    }
    std::puts ("Refused edits wait, ask again only with a queue, and go out once.");
}

// What the page sets is saved and loads back the same, in a fresh instance.
void testState()
{
    struct Buffer
    {
        std::vector<char> bytes;
        size_t at = 0;
        clap_ostream out { this, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
            auto& b = *static_cast<Buffer*> (s->ctx);
            b.bytes.insert (b.bytes.end(), static_cast<const char*> (d), static_cast<const char*> (d) + n);
            return int64_t (n);
        } };
        clap_istream in { this, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
            auto& b = *static_cast<Buffer*> (s->ctx);
            const size_t k = std::min<size_t> (n, b.bytes.size() - b.at);
            std::memcpy (d, b.bytes.data() + b.at, k);
            b.at += k;
            return int64_t (k);
        } };
    };
    Host a;
    a.screen->on_open (a.p, 780, 285);
    for (int page : { 3, 6, 10 })
    {
        a.go (page);
        for (int slot = 0; slot < 6; ++slot)
        {
            const L::Rect r = L::regionRect (L::rCard + slot);
            CHECK (a.down (r.x + 70, r.y + 24) && a.move (r.x + 70 + 5 * slot + 9, r.y + 24) && a.up (r.x + 70 + 5 * slot + 9, r.y + 24));
        }
    }
    a.block();
    a.screen->on_close (a.p);
    Buffer saved;
    CHECK (a.state->save (a.p, &saved.out) && saved.bytes.size() == 12 + 8 * paramCount);
    CHECK (std::memcmp (saved.bytes.data(), "NECR", 4) == 0);
    Host b;
    CHECK (b.state->load (b.p, &saved.in));
    CHECK (a.all() == b.all());
    Host fresh;
    CHECK (fresh.all() != a.all());
    std::puts ("State saved after page edits loads back the same.");
}

// Values a host sets before activation (a flush) sound as the same values loaded from a state do: the engine takes
// both at once, so neither eases from the defaults when it starts.
void testFlushedLikeState()
{
    struct Buffer
    {
        std::vector<char> bytes;
        size_t at = 0;
        clap_ostream out { this, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
            auto& b = *static_cast<Buffer*> (s->ctx);
            b.bytes.insert (b.bytes.end(), static_cast<const char*> (d), static_cast<const char*> (d) + n);
            return int64_t (n);
        } };
        clap_istream in { this, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
            auto& b = *static_cast<Buffer*> (s->ctx);
            const size_t k = std::min<size_t> (n, b.bytes.size() - b.at);
            std::memcpy (d, b.bytes.data() + b.at, k);
            b.at += k;
            return int64_t (k);
        } };
    } saved;
    Host flushed (false), loaded (false);
    std::vector<clap_event_param_value> values;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const auto& info = paramTable[i];
        if (info.kind == Kind::button) continue;
        clap_event_param_value v {};
        v.header = { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.param_id = info.id;
        v.value = info.kind == Kind::continuous ? info.def + 0.37 * ((info.max > info.def ? info.max : info.min) - info.def)
                                                : (info.def + 1 <= info.max ? info.def + 1 : info.def - 1);
        values.push_back (v);
    }
    Inputs input;
    for (auto& v : values) input.list.push_back (&v.header);
    flushed.params->flush (flushed.p, &input.in, &flushed.output.events);
    CHECK (flushed.state->save (flushed.p, &saved.out) && loaded.state->load (loaded.p, &saved.in));
    for (Host* h : { &flushed, &loaded })
    {
        h->start();
        h->playing = true;
        for (int i = 0; i < 1100; ++i) h->block();
    }
    CHECK (flushed.left == loaded.left);
    float peak = 0;
    for (float x : flushed.left) peak = std::max (peak, std::fabs (x));
    CHECK (peak > 0.01f);
    std::puts ("Values flushed before activation play as the same values loaded from a state.");
}

// Reconstructs the host's picture from the reported rectangles only; it must equal the plug-in's surface (nothing
// changed outside them) and a whole paint from scratch (each region shows the state).
struct Painter
{
    Host& h;
    Surface surface, shown, whole;
    std::vector<int> counts;
    explicit Painter (Host& host) : h (host), surface (780, 285, 0), shown (780, 285, 0), whole (780, 285, 0) {}
    uint32_t frame (uint32_t now)
    {
        surface.s.now_ms = now;
        sixteen_screen_rect_t rects[SIXTEEN_SCREEN_MAX_DIRTY] {};
        const uint32_t n = h.screen->render (h.p, &surface.s, false, rects, SIXTEEN_SCREEN_MAX_DIRTY);
        CHECK (n <= SIXTEEN_SCREEN_MAX_DIRTY);
        for (uint32_t i = 0; i < n; ++i)
        {
            const auto& r = rects[i];
            CHECK (r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0 && r.x + r.width <= 780 && r.y + r.height <= 285);
            for (int y = r.y; y < r.y + r.height; ++y)
                std::copy_n (&surface.pixels[size_t (y) * 780 + size_t (r.x)], r.width, &shown.pixels[size_t (y) * 780 + size_t (r.x)]);
        }
        CHECK (surface.pixels == shown.pixels);
        sixteen_screen_rect_t rect {};
        CHECK (h.screen->render (h.p, &whole.s, true, &rect, 1) == 1 && rect.width == 780 && rect.height == 285);
        CHECK (whole.pixels == shown.pixels);
        if (whole.pixels != shown.pixels)
        {
            int count = 0;
            for (int y = 0; y < 285 && count < 5; ++y)
                for (int x = 0; x < 780 && count < 5; ++x)
                    if (whole.at (x, y) != shown.at (x, y)) std::printf ("  differs at %d,%d\n", x, y), ++count;
        }
        CHECK (h.screen->render (h.p, &surface.s, false, rects, SIXTEEN_SCREEN_MAX_DIRTY) == 0); // the same again: nothing
        counts.push_back (int (n));
        return n;
    }
};

void testPainting()
{
    Host h;
    h.preset ("polyrhythm-bass");
    // Not open: nothing is asked for.
    const int closed = paints;
    h.playing = true;
    for (int i = 0; i < 300; ++i) h.block();
    h.set (I::rhythm1, 9);
    CHECK (paints == closed);

    h.screen->on_open (h.p, 780, 285);
    Surface first;
    sixteen_screen_rect_t rect {};
    CHECK (h.screen->render (h.p, &first.s, true, nullptr, 0) == 0 && h.screen->render (h.p, &first.s, true, &rect, 0) == 0);
    CHECK (first.pixels[0] == 0x12345678u);
    CHECK (h.screen->render (h.p, &first.s, true, &rect, 1) == 1 && rect.x == 0 && rect.y == 0 && rect.width == 780 && rect.height == 285);
    CHECK (first.clean());

    Painter paint (h);
    sixteen_screen_rect_t full {};
    CHECK (h.screen->render (h.p, &paint.surface.s, true, &full, 1) == 1);
    paint.shown.pixels = paint.surface.pixels;
    uint32_t now = 1000;
    // Playing: every ask is for a picture that changed; the timer tracks the fractional clock.
    int asked = 0, unchanged = 0;
    for (int i = 0; i < 1400; ++i)
    {
        const int before = paints;
        h.block();
        if (i % 7 == 0 && h.p) // a UI tick: the timer, then a frame if one was asked for
        {
            now += 40;
            h.timer->on_timer (h.p, 42);
        }
        if (paints != before)
        {
            ++asked;
            unchanged += paint.frame (now) == 0;
        }
    }
    CHECK (asked > 20 && unchanged == 0);
    // Stopped, all still: no asks. A value the page does not show asks for nothing either; one it shows does.
    h.playing = false;
    for (int i = 0; i < 50; ++i) h.block(), h.timer->on_timer (h.p, 42);
    paint.frame (now += 40);
    for (int i = 0; i < 50; ++i) h.block(), h.timer->on_timer (h.p, 42);
    int before = paints;
    for (int i = 0; i < 50; ++i) h.block(), h.timer->on_timer (h.p, 42);
    CHECK (paints == before);
    h.go (0);
    paint.frame (now += 40);
    before = paints;
    h.set (I::vcaDecay, 0.2);
    h.block();
    CHECK (paints == before);
    h.set (I::rhythm3, 11);
    h.block();
    CHECK (paints > before && paint.frame (now += 40) > 0);
    // Touch, the selector and loads, each followed by a frame.
    for (int page = 0; page < L::pageCount; ++page)
    {
        CHECK (h.screen->selector_turn (h.p, 1));
        CHECK (paint.frame (now += 40) > 0);
        const int current = h.page();
        for (const auto& z : zonesOf (current))
        {
            if (z.kind != L::ZoneKind::param) continue;
            // A direct edit selects its own bank. Return to the bank under test before every stroke.
            h.go (current);
            int x, y;
            center (z, x, y);
            CHECK (h.down (x, y));
            paint.frame (now += 5);
            CHECK (h.move (x, y - 30));
            paint.frame (now += 5);
            CHECK (h.up (x, y - 30));
            h.block(); // deliver each gesture before selecting another bank
            paint.frame (now += 5);
        }
        h.go (current);
        paint.frame (now += 5);
    }
    // The rhythm view no longer repaints for hidden oscillator and filter parameters.
    h.go (0);
    paint.frame (now += 40);
    before = paints;
    h.set (I::vcfDecay, .3125);
    h.block();
    CHECK (paints == before);
    h.set (I::vco1Freq, .8125);
    h.block();
    CHECK (paints == before);
    h.go (6);
    CHECK (paint.frame (now += 40) > 0);
    before = paints;
    h.set (I::vco1Freq, .75);
    h.block();
    CHECK (paints > before && paint.frame (now += 40) > 0);
    h.go (10);
    CHECK (paint.frame (now += 40) > 0);
    before = paints;
    h.set (I::vcfDecay, .8125);
    h.block();
    CHECK (paints > before && paint.frame (now += 40) > 0);
    h.go (0);
    paint.frame (now += 40);
    // A single host change highlights both the encoder and its on-panel target for 1.44 seconds.
    // The steady interval asks for no repaints. When it expires only that pair and its explanation are dirty.
    h.go (6);
    paint.frame (now += 80);
    h.set (I::vcfDecay, .42); // hidden automation must not suppress a turn of the visible knob
    h.set (I::vco1Freq, .25);
    h.block();
    CHECK (paint.frame (now += 40) == 3);
    const auto strip = L::regionRect (L::rCard);
    const auto pitch = L::vcoRect (0, 0, false);
    CHECK (paint.surface.at (strip.x + 1, strip.y + 1) == L::ink::paper);
    CHECK (paint.surface.at (pitch.x + 2, pitch.y) == L::ink::paper);
    before = paints;
    for (int i = 0; i < 44; ++i) h.timer->on_timer (h.p, 42);
    CHECK (paints == before);
    h.timer->on_timer (h.p, 42);
    CHECK (paints > before && paint.frame (now += 1440) == 3);
    CHECK (paint.surface.at (strip.x + 1, strip.y + 1) != L::ink::paper);
    CHECK (paint.surface.at (pitch.x + 2, pitch.y) != L::ink::paper);
    h.go (0);
    paint.frame (now += 40);
    // Several inputs between two frames: the selector goes round backwards a detent at a time, back to the page
    // shown. Each tab now remembers its first page instead of its last, and the frame shows the dots moved.
    const int shownPage = h.page();
    for (int i = 0; i < L::pageCount; ++i) CHECK (h.screen->selector_turn (h.p, -1));
    CHECK (h.page() == shownPage && paint.frame (now += 40) > 0);
    CHECK (h.preset ("pwm-pad"));
    CHECK (paint.frame (now += 40) > 0);
    h.screen->on_close (h.p);

    // Without timers a clock still draws a new position and any accepted hit.
    offerTimers = false;
    {
        Host k;
        k.preset ("polyrhythm-bass");
        k.screen->on_open (k.p, 780, 285);
        CHECK (timers == 0);
        Painter q (k);
        CHECK (k.screen->render (k.p, &q.surface.s, true, &full, 1) == 1);
        q.shown.pixels = q.surface.pixels;
        k.playing = true;
        int frames = 0, still = 0;
        for (int i = 0; i < 1400; ++i)
        {
            const int was = paints;
            k.block();
            if (paints != was) ++frames, still += q.frame (now += 20) == 0;
        }
        CHECK (frames > 10 && still == 0);
        k.screen->on_close (k.p);
    }
    offerTimers = true;
    std::printf ("%d frames while playing, touching and turning: rectangles cover every change, asks only for changes.\n", int (paint.counts.size()));
}

// A smaller canvas shows the whole page scaled and maps touches back; the older API paints 780 x 285.
void testCanvasSizes()
{
    Host h;
    h.screen->on_open (h.p, 390, 143);
    Surface small (390, 143);
    sixteen_screen_rect_t rect {};
    CHECK (h.screen->render (h.p, &small.s, true, &rect, 4) == 1 && rect.width == 390 && rect.height == 143);
    CHECK (small.clean());
    CHECK (h.screen->render (h.p, &small.s, false, &rect, 4) == 0);
    const L::Rect card = L::regionRect (L::rCard);
    const int x = (card.x + 70) / 2, y = (card.y + 24) / 2;
    const double was = h.get (L::pages[0].ids[0]);
    CHECK (h.down (x, y) && h.move (x, y - 8) && h.up (x, y - 8));
    CHECK (h.get (L::pages[0].ids[0]) == was + 1);
    CHECK (h.screen->render (h.p, &small.s, false, &rect, 4) == 1 && rect.width == 390);
    CHECK (writePng ((out + "/small.png").c_str(), small.pixels.data(), 390, 143, small.stride));
    h.screen->on_close (h.p);

    h.legacy->on_open (h.p);
    CHECK (timers == 1);
    std::vector<uint32_t> pixels (790 * 285, 0x12345678u);
    sixteen_screen_surface_v1_t v1 { pixels.data(), 780, 285, 790, 0 };
    CHECK (h.legacy->render (h.p, &v1, true) && ! h.legacy->render (h.p, &v1, false));
    for (int row = 0; row < 285; ++row)
        for (int i = 780; i < 790; ++i) CHECK (pixels[size_t (row) * 790 + size_t (i)] == 0x12345678u);
    h.legacy->on_close (h.p);
    CHECK (timers == 0);
    std::puts ("A 390 x 143 canvas and the older 780 x 285 API paint inside their canvas.");
}

// At 120 BPM with a 1/8 clock, R1 /4 should pass one leg through twelve every
// 44100 samples. Check the first sequencer and the glass on the same frame.
void testRotation()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    h.set (I::clockDiv, 3);
    h.set (I::rhythm1, 4);
    h.set (I::rhythm1Seq1, 1);
    for (int g = 1; g < 4; ++g) h.set (L::rhythmId (g, 1), 0);
    h.playing = true;
    Surface s;
    sixteen_screen_rect_t rect {};
    auto render = [&] {
        h.timer->on_timer (h.p, 42);
        CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1 && s.clean());
    };
    render();
    Surface start = s;
    int cursor = 0;
    for (int frame = 1; frame <= 32; ++frame)
    {
        const Surface last = s;
        // Include the sample that fires the pulse. Even frames fall on the clock, odd ones between clocks.
        const int end = 11025 * frame / 2 + 1;
        const int before = paints;
        while (cursor < end)
        {
            const int count = std::min (64, end - cursor);
            h.block (count);
            cursor += count;
        }
        render();
        CHECK (paints > before);
        for (int k = 0; k < 4; ++k)
        {
            const auto r = L::stepRect (0, k);
            const bool lit = s.at (r.x + 12, r.y + r.h - 7) == L::ink::lane[0];
            CHECK (lit == (k == (frame / 8) % 4));
        }
        int changed = 0, mismatch = 0;
        for (int j = 0; j < 72; ++j)
            for (int i = 0; i < 72; ++i)
            {
                if ((2 * i - 71)*(2 * i - 71) + (2 * j - 71)*(2 * j - 71) > 68 * 68) continue;
                const auto pixel = s.at (20 + i, 56 + j);
                changed += pixel != last.at (20 + i, 56 + j);
                // The ripple begins above the hub at the crossing. The lower half stays a rigid rotation.
                if (frame % 8 != 0 || j < 36) continue;
                int x = i, y = j;
                for (int q = 0; q < frame / 8; ++q)
                {
                    const int left = x;
                    x = y;
                    y = 71 - left;
                }
                mismatch += pixel != start.at (20 + x, 56 + y);
            }
        CHECK (changed > 1500);
        CHECK (mismatch == 0);
    }
    h.block (64);
    render();
    h.playing = false;
    const int lit = paints;
    h.block();
    CHECK (paints > lit);
    render(); // one final frame extinguishes the hit on Stop
    const int before = paints;
    for (int i = 0; i < 10; ++i) h.block(), h.timer->on_timer (h.p, 42);
    CHECK (paints == before);
    h.screen->on_close (h.p);
}

// Jump to a quarter revolution for every division, including fractional clocks on odd wheels.
// The lens must match its initial image rotated clockwise, regardless of the display cadence.
void testWheelDivisions()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    h.set (I::clockDiv, 3);
    // Keep the thermal ink but cancel the hits so the entire glass can be compared.
    h.set (I::rhythmLogic, 1);
    h.set (I::rhythm1Seq1, 1);
    h.set (I::rhythm2Seq1, 1);
    h.set (I::rhythm1Seq2, 0);
    h.playing = true;
    Surface top, quarter;
    auto at = [&] (Surface& s, double beats) {
        h.beats = beats;
        h.block (1);
        sixteen_screen_rect_t rect {};
        CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1 && s.clean());
    };
    for (int d = 1; d <= 16; ++d)
    {
        h.set (I::rhythm1, d);
        h.set (I::rhythm2, d);
        at (top, 0);
        at (quarter, 0.5 * d * d / 4);
        int different = 0;
        for (int j = 0; j < 72; ++j)
            for (int i = 0; i < 72; ++i)
                if ((2 * i - 71) * (2 * i - 71) + (2 * j - 71) * (2 * j - 71) <= 68 * 68)
                    different += quarter.at (20 + i, 56 + j) != top.at (20 + j, 56 + 71 - i);
        CHECK (different == 0);
    }
    h.screen->on_close (h.p);
}

// Compare only the glass. The first two wheels share an XOR route to cancel their ripples.
void testWheelTransport()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    h.set (I::rhythm1, 5);
    h.set (I::rhythm2, 5);
    h.set (I::rhythm2Seq1, 1);
    h.set (I::rhythmLogic, 1);
    Surface s;
    auto glass = [&] {
        sixteen_screen_rect_t rect {};
        REQUIRE (h.screen->render (h.p, &s.s, true, &rect, 1) == 1);
        std::vector<uint32_t> result;
        for (int y = -23; y <= 23; ++y)
            for (int x = -23; x <= 23; ++x) result.push_back (s.at (56 + x, 92 + y));
        return result;
    };
    const auto start = glass();
    h.playing = true;
    h.beats = .125;
    h.block (1);
    const auto partial = glass();
    CHECK (start != partial);
    h.playing = false;
    h.block();
    CHECK (partial == glass());
    h.screen->on_close (h.p);
    h.block();
    h.screen->on_open (h.p, 780, 285);
    CHECK (partial == glass());
    h.playing = true;
    h.beats = .125;
    h.block (1);
    h.playing = false;
    h.block();
    h.set (I::reset, 1);
    CHECK (start == glass());
    auto playAt = [&] (int div, bool run) {
        h.p->reset (h.p);
        h.set (I::clockDiv, div);
        h.set (I::run, run);
        h.playing = true;
        h.beats = 2.125;
        h.block (1);
    };
    playAt (5, true);
    h.block (1);
    const auto reference = glass();
    playAt (3, true);
    h.set (I::clockDiv, 5);
    h.block (1);
    CHECK (glass() == reference);
    playAt (5, false);
    h.set (I::run, 1);
    h.block (1);
    CHECK (glass() == reference);
    h.screen->on_close (h.p);
}

// At clock zero, R1 and R2 both feed Seq 1. Only R3 feeds Seq 2. R4 is disconnected.
// Test the actual rendered leg, socket and lower glass against the same stopped position.
void testPulseRipple()
{
    for (int exclusive : { 0, 1 })
    {
        Host h;
        h.screen->on_open (h.p, 780, 285);
        h.set (I::clockDiv, 3);
        h.set (I::rhythmLogic, exclusive);
        for (int g = 0; g < 4; ++g)
        {
            h.set (L::rhythmId (g, 0), 4);
            h.set (L::rhythmId (g, 1), g < 2);
            h.set (L::rhythmId (g, 2), g == 2);
        }
        h.block();
        Surface off, hit, stop;
        sixteen_screen_rect_t rect {};
        auto paint = [&] (Surface& s) {
            CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1 && s.clean());
        };
        paint (off);
        h.playing = true;
        h.block (1);
        paint (hit);
        if (! exclusive)
        {
            // Matching legs keep their own colours even when they drive different rows.
            for (int j = -10; j <= 10; ++j)
                for (int i = -10; i <= 10; ++i)
                    CHECK (hit.at (56 + i, 71 + j) == hit.at (280 + i, 71 + j));
        }
        else
        {
            // R1 and R3 have identical moving glass, but XOR suppresses R1.
            // Sample a beat at 32 fps. The wave should travel beyond the jewel's
            // trigger tick, reach both sides and the bottom rim, then leave cleanly.
            Surface wave;
            int cursor = 1, previous = -1;
            bool left = false, right = false, bottom = false;
            for (int frame = 0; frame <= 16; ++frame)
            {
                const int end = (frame * 22050 + 15) / 16 + 1; // include the first sample on or after the frame
                while (cursor < end)
                {
                    const int count = std::min (64, end - cursor);
                    h.block (count);
                    cursor += count;
                }
                paint (wave);
                int front = -1, peak = 0;
                if (frame >= 8) CHECK (wave.at (280, 205) == off.at (280, 205));
                for (int j = -36; j < 36; ++j)
                    for (int i = -36; i < 36; ++i)
                    {
                        // The two engraved frames differ outside the circular aperture.
                        if ((2*i+1)*(2*i+1) + (2*j+1)*(2*j+1) > 72*72) continue;
                        const auto a = wave.at (56 + i, 92 + j), b = wave.at (280 + i, 92 + j);
                        if (a == b) continue;
                        CHECK (b != 0xffffffff);
                        left |= i == -36;
                        right |= i == 35;
                        bottom |= j == 35;
                        for (int shift : { 0, 8, 16 })
                            peak = std::max (peak, std::abs (int (a >> shift & 255) - int (b >> shift & 255)));
                        front = std::max (front, j + 21);
                    }
                // At the hit the crest is 3 px out. Its soft edge reaches about 13 px.
                if (frame == 0) CHECK (front >= 11 && front <= 12);
                else if (frame < 9) CHECK (front - previous >= 4 && front - previous <= 6);
                if (frame < 16) CHECK (peak > 0 && peak <= 124);
                else CHECK (peak == 0);
                previous = front;
            }
            CHECK (left && right && bottom);
        }
        h.playing = false;
        h.block();
        paint (stop);
        for (int g = 0; g < 4; ++g)
        {
            const int x = 56 + 112 * g;
            const bool accepted = g == 2 || (! exclusive && g < 2);
            CHECK ((hit.at (x + 3, 71) != off.at (x + 3, 71)) == accepted);
            CHECK (hit.at (x, 71) != 0xffffffff);
            if (! exclusive) CHECK (off.at (x, 71) == stop.at (x, 71));
            for (int row = 0; row < 2; ++row)
            {
                const int y = L::sendRect (g, row).y + 15;
                CHECK ((hit.at (x, y) != off.at (x, y)) == (accepted && row == (g == 2)));
            }
            if (g == 3) continue; // an idle wheel has a free-running palette
            int changed = 0, spill = 0;
            for (int j = -36; j < 36; ++j)
                for (int i = -36; i < 36; ++i)
                    if (hit.at (x + i, 92 + j) != off.at (x + i, 92 + j))
                    {
                        ++changed;
                        spill += j >= 0 || (2*i+1)*(2*i+1) + (2*j+1)*(2*j+1) > 72*72;
                    }
            CHECK (spill == 0 && (accepted ? changed > 100 : changed == 0));
        }
        h.screen->on_close (h.p);
    }
}

// At /3 on sixteenths the second hit comes before the first wave leaves.
// The outgoing band must continue across the far rim without retriggering a jewel.
void testRippleOverlap()
{
    Host h;
    h.screen->on_open (h.p, 780, 285);
    h.set (I::clockDiv, 5);
    h.set (I::rhythmLogic, 1);
    for (int g = 0; g < 4; ++g)
    {
        h.set (L::rhythmId (g, 0), 3);
        h.set (L::rhythmId (g, 1), g == 0);
        h.set (L::rhythmId (g, 2), g == 1 || g == 2);
    }
    h.playing = true;
    Surface s;
    sixteen_screen_rect_t rect {};
    int cursor = 0;
    auto show = [&] (int frame) {
        const int end = (frame * 22050 + 15) / 16 + 1; // include the first sample on or after the frame
        while (cursor < end)
        {
            const int count = std::min (64, end - cursor);
            h.block (count);
            cursor += count;
        }
        CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1 && s.clean());
    };
    auto changed = [&] (int y) { return s.at (56, y) != s.at (168, y); };
    show (0);
    CHECK (changed (71) && ! changed (123));
    show (12); // skip directly to the next crossing as a delayed UI might
    CHECK (changed (71) && changed (123));
    show (13);
    CHECK (changed (127));
    show (16);
    CHECK (! changed (127) && changed (95));
    h.playing = false;
    h.block();
    show (16);
    CHECK (! changed (95) && ! changed (127));
    h.screen->on_close (h.p);
}

// The panel captures for the control guide, while a preset plays.
void captures()
{
    Host h;
    h.preset ("polyrhythm-bass");
    h.screen->on_open (h.p, 780, 285);
    h.playing = true;
    // Capture R1 at its first solo crossing, then show the other views between hits.
    for (int i = 0; i < 259; ++i) h.block();
    Surface s;
    sixteen_screen_rect_t rect {};
    auto shot = [&] (int page, const char* name) {
        h.go (page);
        CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1 && s.clean());
        CHECK (writePng ((out + "/" + name + ".png").c_str(), s.pixels.data(), 780, 285, s.stride));
    };
    shot (0, "rhythm");
    // The heat maps must keep both their hot core and cool contour inside the engraved rim.
    for (int g = 0; g < 3; ++g)
    {
        int hot = 0, cool = 0;
        for (int y = -27; y <= 27; ++y)
            for (int x = -27; x <= 27; ++x)
            {
                if (x * x + y * y > 27 * 27) continue;
                const auto pixel = s.at (56 + 112 * g + x, 92 + y);
                const auto red = (pixel >> 16) & 255, blue = pixel & 255;
                hot += red > 210 && blue < 110;
                cool += blue > 210 && red < 120;
            }
        CHECK (hot > 50 && cool > 50);
    }
    CHECK (s.at (56, 71) != 0xffffffff);
    CHECK ((s.at (56, 175) & 0x00f0f0f0u) == 0x00f0f0f0u); // the routing jewel still flashes
    for (int i = 259; i < 1500; ++i) h.block();
    shot (2, "clock");
    shot (3, "seq");
    shot (5, "route");
    shot (6, "vco");
    shot (8, "tune");
    shot (9, "mix");
    shot (10, "filter");
    shot (11, "amp");
    // A drag in progress: the held control lit.
    h.go (6);
    const L::Rect card = L::regionRect (L::rCard);
    CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y + 4));
    CHECK (h.screen->render (h.p, &s.s, true, &rect, 1) == 1);
    CHECK (writePng ((out + "/drag.png").c_str(), s.pixels.data(), 780, 285, s.stride));
    CHECK (h.up (card.x + 70, card.y + 4));
    h.block();
    // Clock and pitch extremes, both routing colours on the same wheel, longest value strings.
    for (int g = 0; g < 4; ++g)
    {
        h.set (L::rhythmId (g, 0), g < 2 ? g + 1 : 13 + g);
        h.set (L::rhythmId (g, 1), 1);
        h.set (L::rhythmId (g, 2), 1);
        h.set (L::stepId (0, g), g % 2 ? -1 : 1);
    }
    h.set (I::clockDiv, 6);
    h.set (I::rhythmLogic, 1);
    h.set (I::seqOct, 2);
    shot (3, "limits");
    h.screen->on_close (h.p);
}
} // namespace

// Regression checks for SP-16 CLAP fixes 1-6: concurrent host-write vs screen-edit, inactive edits & reset/activate
// pending mainChanged, note_id handling, v1/hidden/routed wheelColorStep, null/constant_mask validation, and defensive guards.
void testRegressions()
{
    auto makeNote = [] (uint16_t type, int16_t key, int32_t noteId, uint32_t time = 0) {
        clap_event_note n {};
        n.header = { sizeof n, time, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
        n.note_id = noteId;
        n.port_index = n.channel = 0;
        n.key = key;
        n.velocity = 1.0;
        return n;
    };
    auto makeParam = [] (clap_id id, double value, uint32_t time = 0) {
        clap_event_param_value v {};
        v.header = { sizeof v, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.param_id = id;
        v.value = value;
        return v;
    };

    // 1. Concurrent host-write vs SP-16 screen-edit: a cancelled screen edit must never leak into the audio block.
    {
        Host h, ref;
        for (Host* x : { &h, &ref })
        {
            x->set (I::run, 0.0);
            x->set (I::egMode, 2.0); // Hold: continuous sound so pitch changes are heard on frame 0..31
            x->set (I::vco1Freq, 0.0);
            x->set (I::vco2Level, 0.0);
            x->set (I::vco1Sub1Level, 0.0);
            x->set (I::vco1Sub2Level, 0.0);
            x->set (I::cutoff, 1.0);
            for (int i = 0; i < 20; ++i) x->block();
            x->left.clear();
            x->output.clear();
        }
        h.screen->on_open (h.p, 780, 285);
        h.go (6); // VCO 1 page, K1 is vco1Freq
        const L::Rect card = L::regionRect (L::rCard);
        CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y - 40) && h.up (card.x + 70, card.y - 40));
        CHECK (h.get (I::vco1Freq) > 0.4);
        const clap_event_param_value hostWrite = makeParam (I::vco1Freq, 0.25, 32);
        h.block (64, &hostWrite.header);
        ref.block (64, &hostWrite.header);
        CHECK (h.left == ref.left && h.get (I::vco1Freq) == 0.25);
        for (auto id : h.output.changes) CHECK (id != I::vco1Freq);

        // Also when refused first (room = 1), then cancelled by a host write on the following block.
        h.output.room = 1;
        h.output.clear();
        CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y - 40) && h.up (card.x + 70, card.y - 40));
        h.block();
        ref.block();
        h.output.room = 1000;
        const clap_event_param_value hostWrite2 = makeParam (I::vco1Freq, 0.125, 32);
        h.block (64, &hostWrite2.header);
        ref.block (64, &hostWrite2.header);
        CHECK (h.left == ref.left && h.get (I::vco1Freq) == 0.125);
        for (auto id : h.output.changes) CHECK (id != I::vco1Freq);
        h.screen->on_close (h.p);
    }

    // 2a. Activation starts at the saved cutoff even if a drag preceded deactivation
    // and there was no intervening flush or audio block.
    for (bool active : { false, true })
    {
        struct Buffer
        {
            std::vector<char> bytes;
            size_t at = 0;
            clap_ostream out { this, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
                auto& b = *static_cast<Buffer*> (s->ctx);
                b.bytes.insert (b.bytes.end(), static_cast<const char*> (d), static_cast<const char*> (d) + n);
                return int64_t (n);
            } };
            clap_istream in { this, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
                auto& b = *static_cast<Buffer*> (s->ctx);
                const size_t k = std::min<size_t> (n, b.bytes.size() - b.at);
                std::memcpy (d, b.bytes.data() + b.at, k);
                b.at += k;
                return int64_t (k);
            } };
        } saved;
        Host edited (active), loaded (false);
        edited.screen->on_open (edited.p, 780, 285);
        edited.go (10); // FILTER page, K1 is cutoff (not snapped by clock 0)
        const L::Rect card = L::regionRect (L::rCard);
        CHECK (edited.down (card.x + 70, card.y + 24) && edited.move (card.x + 70, card.y - 40) && edited.up (card.x + 70, card.y - 40));
        edited.screen->on_close (edited.p);
        if (active)
        {
            edited.p->stop_processing (edited.p);
            edited.p->deactivate (edited.p);
        }
        CHECK (edited.state->save (edited.p, &saved.out) && loaded.state->load (loaded.p, &saved.in));
        for (Host* x : { &edited, &loaded })
        {
            x->start();
            x->playing = true;
            for (int i = 0; i < 60; ++i) x->block();
        }
        CHECK (edited.left == loaded.left);
    }

    // 2b. pluginReset() and pluginActivate() sync pending mainChanged before engine.reset()/prepare().
    {
        Host resetHost (true), reactHost (true), ref (false);
        CHECK (resetHost.preset ("sub-arp"));
        resetHost.p->reset (resetHost.p);
        CHECK (reactHost.preset ("sub-arp"));
        reactHost.p->stop_processing (reactHost.p);
        reactHost.p->deactivate (reactHost.p);
        reactHost.start();
        CHECK (ref.preset ("sub-arp"));
        ref.start();
        for (Host* x : { &resetHost, &reactHost, &ref })
        {
            x->playing = true;
            for (int i = 0; i < 60; ++i) x->block();
        }
        CHECK (resetHost.left == ref.left && reactHost.left == ref.left);
    }

    // The last pad on each row lights up without advancing either clock counter.
    {
        Host h;
        h.screen->on_open (h.p, 780, 285);
        Surface screen;
        auto lit = [&] (int row, int step) {
            sixteen_screen_rect_t rect {};
            REQUIRE (h.screen->render (h.p, &screen.s, true, &rect, 1) == 1);
            const auto r = L::stepRect (row, step);
            return screen.at (r.x + 12, r.y + r.h - 7) == L::ink::lane[row];
        };
        CHECK (lit (0, 0));
        const auto a = makeNote (CLAP_EVENT_NOTE_ON, 39, 10), b = makeNote (CLAP_EVENT_NOTE_ON, 42, 20);
        h.block (64, &a.header);
        h.block (64, &b.header);
        CHECK (lit (0, 3) && lit (1, 2));
        auto later = makeNote (CLAP_EVENT_NOTE_ON, 39, 30);
        later.channel = 1;
        h.block (64, &later.header);
        auto release = makeNote (CLAP_EVENT_NOTE_OFF, 39, 10);
        h.block (64, &release.header);
        CHECK (lit (0, 3) && lit (1, 2)); // superseded pad
        release.note_id = 30;
        h.block (64, &release.header);
        CHECK (lit (0, 3) && lit (1, 2)); // wrong channel
        release.channel = 1;
        h.block (64, &release.header);
        CHECK (lit (0, 0) && lit (1, 2));
        auto stop = makeNote (CLAP_EVENT_NOTE_OFF, -1, -1);
        stop.channel = stop.port_index = -1;
        h.block (64, &stop.header);
        CHECK (lit (0, 0) && lit (1, 0));
        h.block (64, &a.header);
        h.block (64, &b.header);
        stop.header.type = CLAP_EVENT_NOTE_CHOKE;
        CHECK (h.block (64, &stop.header) == 0);
        CHECK (lit (0, 0) && lit (1, 0));
        h.block (64, &a.header);
        h.set (I::next, 1);
        CHECK (lit (0, 1) && lit (1, 1));
        h.screen->on_close (h.p);
    }

    // A release on one channel must leave the other channel's copy of the key sounding.
    for (int key : { 60, -1 })
    {
        Host h;
        h.set (I::run, 0);
        h.set (I::vcaDecay, .1);
        auto note = makeNote (CLAP_EVENT_NOTE_ON, 60, -1);
        h.block (64, &note.header);
        note.channel = 1;
        h.block (64, &note.header);
        auto off = makeNote (CLAP_EVENT_NOTE_OFF, int16_t (key), -1);
        h.block (64, &off.header);
        for (int n = 0; n < 440; ++n) h.block();
        CHECK (h.block() > .01f);
        off.channel = 1;
        h.block (64, &off.header);
        for (int n = 0; n < 440; ++n) h.block();
        CHECK (h.block() < .0001f);
    }

    // MIDI note-off and zero-velocity note-on target one channel. The two
    // Stop controllers with value zero are global (sp16plugins 4.5).
    for (int cmd : { 0x80, 0x90, 120, 123 })
    {
        Host h;
        h.set (I::run, 0);
        h.set (I::vcaDecay, .1);
        clap_event_midi m {};
        m.header = { sizeof m, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        m.data[0] = 0x91;
        m.data[1] = 60;
        m.data[2] = 100;
        h.block (64, &m.header);
        m.data[0] = cmd < 128 ? 0xb0 : uint8_t (cmd);
        m.data[1] = cmd < 128 ? uint8_t (cmd) : 60;
        m.data[2] = cmd < 128 ? 1 : 0;
        h.block (64, &m.header);
        for (int n = 0; n < 440; ++n) h.block();
        CHECK (h.block() > .01f);
        if (cmd < 128) m.data[2] = 0; // Stop releases even the other channel.
        else m.data[0] |= 1;
        if (cmd == 120) CHECK (h.block (64, &m.header) == 0);
        else h.block (64, &m.header);
        for (int n = 0; n < 440; ++n) h.block();
        CHECK (h.block() < .0001f);
    }

    // After the top note is released the older key owns the final decay.
    {
        Host h;
        h.set (I::run, 0);
        h.set (I::vcaDecay, .8);
        for (int id : { 1, 2, -2, -1 })
        {
            const auto n = makeNote (id > 0 ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF, 60, std::abs (id));
            h.block (64, &n.header);
        }
        const auto stale = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 2), owner = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 1);
        CHECK (h.block (64, &stale.header) > .01f);
        CHECK (h.block (64, &owner.header) == 0);
    }

    // A delayed choke for an older one-shot must not cut its replacement.
    {
        Host h;
        h.set (I::vcaDecay, .8);
        const auto on = makeNote (CLAP_EVENT_NOTE_ON, 36, 1), newer = makeNote (CLAP_EVENT_NOTE_ON, 37, 2);
        const auto old = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 1), current = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 2);
        h.block (64, &on.header);
        h.block (64, &newer.header);
        for (int n = 0; n < 8; ++n) h.block();
        CHECK (h.block (64, &old.header) > .01f);
        CHECK (h.block (64, &current.header) == 0);
    }

    // A bank B pad must not retune a subsequent keyboard note or a recalled patch.
    for (bool load : { false, true })
    {
        Host a, b;
        for (auto* h : { &a, &b })
        {
            auto pad = makeNote (CLAP_EVENT_NOTE_ON, h == &a ? 52 : 36, 1);
            // Send both events at frame zero via a zero-frame process so no oscillator has moved.
            h->block (0, &pad.header);
            if (load) CHECK (h->preset ("sub-arp"));
            else h->set (I::run, 0);
            auto note = makeNote (CLAP_EVENT_NOTE_ON, load ? 40 : 60, 2);
            h->block (64, &note.header);
            for (int i = 0; i < 12; ++i) h->block();
        }
        CHECK (a.left == b.left);
    }

    // 3. note_id handling in Run: Off (stale note_id doesn't kill overlapping note; key == -1, note_id >= 0 not global).
    {
        auto rmsTail = [] (const std::vector<float>& v, size_t from) {
            double s = 0;
            for (size_t i = from; i < v.size(); ++i) s += double (v[i]) * double (v[i]);
            return std::sqrt (s / double (v.size() - from));
        };
        // Overlapping notes on same key with different note_id: stale note_id=1 off leaves note_id=2 sounding.
        Host h;
        h.set (I::run, 0.0);
        h.set (I::egMode, 1.0);
        h.set (I::vcaDecay, 0.15);
        const auto on1 = makeNote (CLAP_EVENT_NOTE_ON, 60, 1);
        const auto on2 = makeNote (CLAP_EVENT_NOTE_ON, 60, 2);
        const auto off1 = makeNote (CLAP_EVENT_NOTE_OFF, 60, 1);
        const auto off2 = makeNote (CLAP_EVENT_NOTE_OFF, 60, 2);
        h.block (64, &on1.header);
        h.block (64, &on2.header);
        h.block (64, &off1.header);
        for (int i = 0; i < 600; ++i) h.block(); // ~0.87s (> VCA decay if gate closed!)
        CHECK (rmsTail (h.left, h.left.size() - 640) > 0.05);
        h.block (64, &off2.header);
        for (int i = 0; i < 600; ++i) h.block();
        CHECK (rmsTail (h.left, h.left.size() - 640) < 1e-4);

        // key == -1 with specific note_id only releases/chokes that note_id, not all notes.
        Host k;
        k.set (I::run, 0.0);
        k.set (I::egMode, 1.0);
        k.set (I::vcaDecay, 0.15);
        const auto aOn = makeNote (CLAP_EVENT_NOTE_ON, 60, 10);
        const auto bOn = makeNote (CLAP_EVENT_NOTE_ON, 64, 20);
        const auto offKeyWildcardId10 = makeNote (CLAP_EVENT_NOTE_OFF, -1, 10);
        const auto chokeKeyWildcardStale = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 99);
        const auto chokeKeyWildcardId20 = makeNote (CLAP_EVENT_NOTE_CHOKE, -1, 20);
        k.block (64, &aOn.header);
        k.block (64, &bOn.header);
        k.block (64, &offKeyWildcardId10.header);
        for (int i = 0; i < 500; ++i) k.block();
        CHECK (rmsTail (k.left, k.left.size() - 640) > 0.05);
        k.block (64, &chokeKeyWildcardStale.header); // stale note_id must not panic
        k.block();
        CHECK (rmsTail (k.left, k.left.size() - 64) > 0.05);
        k.block (64, &chokeKeyWildcardId20.header); // chokes remaining note -> panics to silence
        CHECK (rmsTail (k.left, k.left.size() - 64) == 0.0);

        // Stale note_id choke on same key does not kill overlapping note.
        Host c;
        c.set (I::run, 0.0);
        c.set (I::egMode, 1.0);
        c.block (64, &on1.header);
        c.block (64, &on2.header);
        const auto choke1 = makeNote (CLAP_EVENT_NOTE_CHOKE, 60, 1);
        c.block (64, &choke1.header);
        c.block();
        CHECK (rmsTail (c.left, c.left.size() - 64) > 0.05);
    }

    // 4. p.colorStep updates on v1 hosts when visible, and skips when hidden or when all 4 wheels are routed.
    {
        offerDisplay = false;
        Host v1;
        v1.set (I::run, 0.0); // keep position 0 so only colorStep can dirty the frame
        v1.legacy->on_open (v1.p);
        std::vector<uint32_t> pix (780 * 285, 0);
        sixteen_screen_surface_v1_t surf { pix.data(), 780, 285, 780, 0 };
        CHECK (v1.legacy->render (v1.p, &surf, true));
        v1.playing = true;
        for (int i = 0; i < 200; ++i) v1.block();
        CHECK (v1.legacy->render (v1.p, &surf, false));
        v1.legacy->on_close (v1.p);
        offerDisplay = true;

        // Hidden (!p.visible) skips wheelColorStep.
        Host hidden, fresh;
        for (Host* x : { &hidden, &fresh }) x->set (I::run, 0.0);
        hidden.playing = true;
        for (int i = 0; i < 200; ++i) hidden.block();
        hidden.playing = false;
        hidden.screen->on_open (hidden.p, 780, 285);
        Surface sHidden, sFresh;
        sixteen_screen_rect_t rect {};
        CHECK (hidden.screen->render (hidden.p, &sHidden.s, true, &rect, 1) == 1);
        hidden.screen->on_close (hidden.p);
        fresh.screen->on_open (fresh.p, 780, 285);
        CHECK (fresh.screen->render (fresh.p, &sFresh.s, true, &rect, 1) == 1);
        CHECK (sHidden.pixels == sFresh.pixels);
        fresh.screen->on_close (fresh.p);

        // All 4 wheels routed skips wheelColorStep.
        Host routed, ref;
        for (Host* x : { &routed, &ref })
        {
            x->set (I::run, 0.0);
            x->set (I::rhythm1Seq1, 1.0);
            x->set (I::rhythm2Seq1, 1.0);
            x->set (I::rhythm3Seq1, 1.0);
            x->set (I::rhythm4Seq1, 1.0);
            x->block();
        }
        routed.screen->on_open (routed.p, 780, 285);
        routed.playing = true;
        for (int i = 0; i < 200; ++i) routed.block();
        routed.playing = false;
        routed.set (I::rhythm3Seq1, 0.0);
        routed.block();
        Surface sRouted, sRef;
        CHECK (routed.screen->render (routed.p, &sRouted.s, true, &rect, 1) == 1);
        routed.screen->on_close (routed.p);
        ref.set (I::rhythm3Seq1, 0.0);
        ref.block();
        ref.screen->on_open (ref.p, 780, 285);
        CHECK (ref.screen->render (ref.p, &sRef.s, true, &rect, 1) == 1);
        CHECK (sRouted.pixels == sRef.pixels);
        ref.screen->on_close (ref.p);
    }

    // 5. Null pointer validation & constant_mask = 0 in pluginProcess.
    {
        Host h;
        CHECK (h.p->process (h.p, nullptr) == CLAP_PROCESS_ERROR);
        clap_audio_buffer badBuf {};
        badBuf.channel_count = 2;
        clap_process bad {};
        bad.frames_count = 64;
        bad.audio_outputs_count = 1;
        bad.audio_outputs = nullptr;
        CHECK (h.p->process (h.p, &bad) == CLAP_PROCESS_ERROR);
        bad.audio_outputs = &badBuf;
        CHECK (h.p->process (h.p, &bad) == CLAP_PROCESS_ERROR);
        float* nullCh[2] = { nullptr, nullptr };
        badBuf.data32 = nullCh;
        CHECK (h.p->process (h.p, &bad) == CLAP_PROCESS_ERROR);

        float l[64] {}, r[64] {};
        float* ch[2] = { l, r };
        badBuf.data32 = ch;
        badBuf.constant_mask = 0x3;
        Inputs emptyIn;
        bad.in_events = &emptyIn.in;
        bad.out_events = &h.output.events;
        CHECK (h.p->process (h.p, &bad) == CLAP_PROCESS_CONTINUE);
        CHECK (badBuf.constant_mask == 0);
    }

    // 6. Defensive fixes: orphan TOUCH_DOWN asks paint, huge selector_turn delta, null request_callback, setAll wake order.
    {
        Host h;
        h.screen->on_open (h.p, 780, 285);
        const L::Rect card = L::regionRect (L::rCard);
        CHECK (h.down (card.x + 70, card.y + 24)); // holds rhythm1
        const int beforePaints = paints;
        CHECK (! h.down (10, 10)); // empty space in title bar clears held and asks paint
        CHECK (paints == beforePaints + 1);
        CHECK (h.screen->selector_turn (h.p, 2147483647));
        CHECK (h.screen->selector_turn (h.p, -2147483647));
        h.screen->on_close (h.p);

        // Null request_callback on host: dragging Seq Oct must not crash.
        clap_host noCb = host;
        noCb.request_callback = nullptr;
        const clap_plugin* p = factory->create_plugin (factory, &noCb, "com.hdslave.necronomicon");
        REQUIRE (p && p->init (p) && p->activate (p, 44100, 1, 64) && p->start_processing (p));
        auto* scr = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        scr->on_open (p, 780, 285);
        scr->selector_turn (p, 3); // page 3: SEQ 1, K5 (card 4) is Seq Oct
        const L::Rect octCard = L::regionRect (L::rCard + 4);
        CHECK (scr->touch (p, SIXTEEN_TOUCH_DOWN, octCard.x + 70, octCard.y + 24));
        CHECK (scr->touch (p, SIXTEEN_TOUCH_MOVE, octCard.x + 70, octCard.y - 20));
        CHECK (scr->touch (p, SIXTEEN_TOUCH_UP, octCard.x + 70, octCard.y - 20));
        scr->on_close (p);
        p->stop_processing (p);
        p->deactivate (p);
        p->destroy (p);

        // setAll() wakes editor only after publishing p.values[] / mainChanged.
        static const clap_plugin* wakePlugin = nullptr;
        static const clap_plugin_params* wakeParams = nullptr;
        static double seenDuringWake = -1.0;
        auto wakeExt = [] (const clap_host* hst, const char* id) -> const void* {
            if (! std::strcmp (id, CLAP_EXT_PARAMS))
            {
                static const clap_host_params hp {
                    [] (const clap_host*, clap_param_rescan_flags) {},
                    [] (const clap_host*, clap_id, clap_param_clear_flags) {},
                    [] (const clap_host*) {
                        if (wakePlugin && wakeParams) wakeParams->get_value (wakePlugin, I::rhythm1, &seenDuringWake);
                    }
                };
                return &hp;
            }
            return extension (hst, id);
        };
        clap_host wakeHost = host;
        wakeHost.get_extension = wakeExt;
        wakeHost.request_process = [] (const clap_host*) {
            if (wakePlugin && wakeParams) wakeParams->get_value (wakePlugin, I::rhythm1, &seenDuringWake);
        };
        wakePlugin = factory->create_plugin (factory, &wakeHost, "com.hdslave.necronomicon");
        REQUIRE (wakePlugin && wakePlugin->init (wakePlugin) && wakePlugin->activate (wakePlugin, 44100, 1, 64) && wakePlugin->start_processing (wakePlugin));
        wakeParams = static_cast<const clap_plugin_params*> (wakePlugin->get_extension (wakePlugin, CLAP_EXT_PARAMS));
        auto* wScr = static_cast<const sixteen_plugin_screen_t*> (wakePlugin->get_extension (wakePlugin, SIXTEEN_EXT_SCREEN));
        auto* wPre = static_cast<const clap_plugin_preset_load*> (wakePlugin->get_extension (wakePlugin, CLAP_EXT_PRESET_LOAD));
        wScr->on_open (wakePlugin, 780, 285);
        CHECK (wScr->touch (wakePlugin, SIXTEEN_TOUCH_DOWN, card.x + 70, card.y + 24));
        CHECK (wScr->touch (wakePlugin, SIXTEEN_TOUCH_MOVE, card.x + 70, card.y - 60));
        double draggedVal = -1.0;
        wakeParams->get_value (wakePlugin, I::rhythm1, &draggedVal);
        seenDuringWake = -1.0;
        CHECK (wPre->from_location (wakePlugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "sub-arp"));
        double presetVal = -1.0;
        wakeParams->get_value (wakePlugin, I::rhythm1, &presetVal);
        CHECK (presetVal != draggedVal && seenDuringWake == presetVal);
        wScr->on_close (wakePlugin);
        wakePlugin->stop_processing (wakePlugin);
        wakePlugin->deactivate (wakePlugin);
        wakePlugin->destroy (wakePlugin);
        wakePlugin = nullptr;
        wakeParams = nullptr;
    }

    std::puts ("Regression tests for SP-16 fixes 1-6 passed.");

    // 7. Destroy with the page open unregisters its timer; a reopened page paints whole.
    {
        Host h;
        Surface surface;
        sixteen_screen_rect_t rects[8];
        h.screen->on_open (h.p, 780, 285);
        CHECK (h.screen->render (h.p, &surface.s, true, rects, 8) > 0);
        const int liveBefore = timers;
        h.screen->on_close (h.p);
        CHECK (timers == liveBefore - 1);
        h.screen->on_open (h.p, 780, 285); // timers back to liveBefore
        uint32_t n = h.screen->render (h.p, &surface.s, false, rects, 8);
        CHECK (n > 0); // first render after a reopen paints, signatures were invalidated
        h.screen->on_close (h.p);
        h.p->stop_processing (h.p); // destroy with the page still open: timer must be unregistered, no CHECK trip
        h.p->deactivate (h.p);
        h.p->destroy (h.p);
        CHECK (timers == 0);
        h.p = nullptr; // ~Host must not double-destroy
    }

    // 8. A screen value queued before deactivation does not land over a value flushed while inactive.
    {
        Host h;
        h.screen->on_open (h.p, 780, 285);
        h.go (6); // VCO 1 page, K1 is vco1Freq
        const L::Rect card = L::regionRect (L::rCard);
        CHECK (h.down (card.x + 70, card.y + 24) && h.move (card.x + 70, card.y - 40));
        h.p->stop_processing (h.p);
        h.p->deactivate (h.p);
        h.set (I::vco1Freq, 0.25); // host flush while inactive: wins
        CHECK (h.get (I::vco1Freq) == 0.25);
        h.start();
        h.up (card.x + 70, card.y - 40);
        h.output.clear();
        h.block();
        CHECK (h.get (I::vco1Freq) == 0.25); // the stale page value was voided on deactivate
        for (auto id : h.output.changes) CHECK (id != I::vco1Freq);
    }
}

int main (int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf (stderr, "usage: sp16 Necronomicon-sp16.clap OUT_FOLDER\n");
        return 2;
    }
    out = argv[2];
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (! lib)
    {
        std::printf ("FAIL dlopen: %s\n", dlerror());
        return 1;
    }
    const auto* entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    REQUIRE (entry && entry->init (argv[1]));
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    REQUIRE (factory && std::strstr (factory->get_plugin_descriptor (factory, 0)->version, "-sp16."));
    testPages();
    testPanelLayout();
    testControls();
    testPresses();
    testInterrupted();
    testRetry();
    testState();
    testFlushedLikeState();
    testPainting();
    testCanvasSizes();
    testRegressions();
    testRotation();
    testWheelDivisions();
    testWheelTransport();
    testPulseRipple();
    testRippleOverlap();
    captures();
    entry->deinit();
    std::printf ("sp16: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
