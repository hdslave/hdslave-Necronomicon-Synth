// After the host loads a state, is it told the values moved, and only then? (shared by the hdslave desktop host tests)
//
// A host that keeps its own copy of the values (generic editors, automation lanes, controller maps, clap-validator)
// re-reads them only on clap_host_params::rescan(CLAP_PARAM_RESCAN_VALUES). This sets a value on every writable
// parameter through params.flush, saves the state and loads it into a fresh instance (inactive, then active), running
// the main loop the way a host does (on_main_thread while request_callback was called, ten rounds at most, as
// clap-validator). It requires:
//  1. after the load: one rescan VALUES, sent when the values are the loaded ones (never rescan ALL while active), the
//     saved values back, and no mark_dirty, since the host made the load itself;
//  2. after a load that fails: no rescan VALUES, no mark_dirty and the values as they were;
//  3. a panel preset pick still waiting for its main-thread callback when the host loads a state: no mark_dirty after
//     the load, which replaced the pick;
//  4. the same pick waiting when a load fails: its mark_dirty still sent.
// 3 and 4 pick through the desktop shell's debug interface, and are skipped (with a note) where it has none.
#pragma once
#include <clap/clap.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace staterescan
{
struct Host
{
    clap_host_t host {};
    bool callbackRequested = false;
    bool active = false;
    uint32_t rescanFlags = 0;
    int rescans = 0;       // rescan calls of any kind
    int valueRescans = 0;  // those that carry VALUES or ALL
    int allWhileActive = 0;
    int staleAtRescan = 0; // VALUES rescans that came while a value still differed from `expect`
    int dirty = 0;
    // Read back when a VALUES rescan arrives, if `expect` is set.
    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_params_t* params = nullptr;
    const std::vector<clap_param_info_t>* infos = nullptr;
    const std::vector<double>* expect = nullptr;

    void reset (const std::vector<double>* e)
    {
        rescanFlags = 0;
        rescans = valueRescans = allWhileActive = staleAtRescan = dirty = 0;
        expect = e;
    }
};

inline Host* hostOf (const clap_host_t* h) { return static_cast<Host*> (h->host_data); }
inline void CLAP_ABI rescan (const clap_host_t* h, clap_param_rescan_flags f)
{
    auto& host = *hostOf (h);
    host.rescanFlags |= f;
    ++host.rescans;
    if ((f & CLAP_PARAM_RESCAN_ALL) && host.active) ++host.allWhileActive;
    if (!(f & (CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_ALL))) return;
    ++host.valueRescans;
    if (!host.expect) return;
    for (size_t k = 0; k < host.infos->size(); ++k)
    {
        double x = 0.0;
        host.params->get_value (host.plugin, (*host.infos)[k].id, &x);
        if (std::fabs (x - (*host.expect)[k]) > 1e-6)
        {
            ++host.staleAtRescan;
            return;
        }
    }
}
inline void CLAP_ABI clear (const clap_host_t*, clap_id, clap_param_clear_flags) {}
inline void CLAP_ABI requestFlush (const clap_host_t*) {}
inline void CLAP_ABI markDirty (const clap_host_t* h) { ++hostOf (h)->dirty; }
inline bool CLAP_ABI isMain (const clap_host_t*) { return true; }
inline bool CLAP_ABI isAudio (const clap_host_t*) { return false; }
inline void CLAP_ABI log (const clap_host_t*, clap_log_severity, const char*) {}
inline const void* CLAP_ABI extension (const clap_host_t*, const char* id)
{
    static const clap_host_params_t params { rescan, clear, requestFlush };
    static const clap_host_state_t state { markDirty };
    static const clap_host_thread_check_t threads { isMain, isAudio };
    static const clap_host_log_t logs { log };
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &state;
    if (std::strcmp (id, CLAP_EXT_THREAD_CHECK) == 0) return &threads;
    if (std::strcmp (id, CLAP_EXT_LOG) == 0) return &logs;
    return nullptr;
}
inline void CLAP_ABI requestRestart (const clap_host_t*) {}
inline void CLAP_ABI requestProcess (const clap_host_t*) {}
inline void CLAP_ABI requestCallback (const clap_host_t* h) { hostOf (h)->callbackRequested = true; }

inline void pump (const clap_plugin_t* p, Host& h)
{
    for (int i = 0; i < 10 && h.callbackRequested; ++i)
    {
        h.callbackRequested = false;
        p->on_main_thread (p);
    }
}

struct Events
{
    std::vector<clap_event_param_value_t> list;
    static uint32_t CLAP_ABI size (const clap_input_events_t* in) { return uint32_t (static_cast<Events*> (in->ctx)->list.size()); }
    static const clap_event_header_t* CLAP_ABI get (const clap_input_events_t* in, uint32_t i)
    {
        return &static_cast<Events*> (in->ctx)->list[i].header;
    }
    static bool CLAP_ABI drop (const clap_output_events_t*, const clap_event_header_t*) { return true; }
};

struct Buffer
{
    std::vector<uint8_t> data;
    size_t pos = 0;
    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* b, uint64_t n)
    {
        auto* self = static_cast<Buffer*> (s->ctx);
        self->data.insert (self->data.end(), static_cast<const uint8_t*> (b), static_cast<const uint8_t*> (b) + n);
        return int64_t (n);
    }
    static int64_t CLAP_ABI read (const clap_istream_t* s, void* b, uint64_t n)
    {
        auto* self = static_cast<Buffer*> (s->ctx);
        const size_t left = self->data.size() - self->pos;
        const size_t take = size_t (n) < left ? size_t (n) : left;
        if (take) std::memcpy (b, self->data.data() + self->pos, take);
        self->pos += take;
        return int64_t (take);
    }
};

// The first fields of the desktop shells' "com.hdslave.desktop.debug/1" (desktop/desktop_wrapper.h): a panel preset pick.
struct DesktopDebug
{
    uint32_t version;
    void (*unused[4]) ();
    int (*preset_count) (const clap_plugin_t* plugin);
    bool (*preset_load) (const clap_plugin_t* plugin, int index);
};

struct Instance
{
    Host host;
    const clap_plugin_t* p = nullptr;
    const clap_plugin_params_t* params = nullptr;
    const clap_plugin_state_t* state = nullptr;

    bool open (const clap_plugin_factory_t* f, const char* id)
    {
        host.host = { CLAP_VERSION, &host, "hdslave state-rescan check", "hdslave", "", "1",
                      extension, requestRestart, requestProcess, requestCallback };
        p = f->create_plugin (f, &host.host, id);
        if (!p) return false;
        if (!p->init (p)) { p->destroy (p); p = nullptr; return false; }
        params = static_cast<const clap_plugin_params_t*> (p->get_extension (p, CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state_t*> (p->get_extension (p, CLAP_EXT_STATE));
        host.plugin = p;
        host.params = params;
        pump (p, host);
        return params && state;
    }
    ~Instance() { if (p) p->destroy (p); }
    bool load (Buffer& from)
    {
        from.pos = 0;
        const clap_istream_t is { &from, Buffer::read };
        return state->load (p, &is);
    }
    std::vector<double> values (const std::vector<clap_param_info_t>& infos) const
    {
        std::vector<double> v;
        for (const auto& info : infos)
        {
            double x = 0.0;
            params->get_value (p, info.id, &x);
            v.push_back (x);
        }
        return v;
    }
};

// One load, into an inactive (active = false) or an active instance. Returns the number of failures.
inline int checkOnce (const clap_plugin_factory_t* f, const char* id, bool active)
{
    const char* mode = active ? "active" : "inactive";
    Buffer saved;
    std::vector<clap_param_info_t> infos;
    std::vector<double> expect;
    {
        Instance a;
        if (!a.open (f, id)) { std::printf ("FAIL state-rescan: %s has no params or state\n", id); return 1; }
        for (uint32_t k = 0; k < a.params->count (a.p); ++k)
        {
            clap_param_info_t info {};
            if (a.params->get_info (a.p, k, &info)) infos.push_back (info);
        }
        // Every writable parameter to another value: the next step (wrapping) of a stepped one, a third of the
        // way along a continuous one (six tenths if it is there already).
        const std::vector<double> start = a.values (infos);
        Events ev;
        for (size_t k = 0; k < infos.size(); ++k)
        {
            const auto& info = infos[k];
            if (info.flags & CLAP_PARAM_IS_READONLY) continue;
            const double span = info.max_value - info.min_value;
            double v = info.min_value + span / 3.0;
            if (info.flags & CLAP_PARAM_IS_STEPPED)
                v = start[k] + 1.0 <= info.max_value ? start[k] + 1.0 : info.min_value;
            else if (std::fabs (start[k] - v) < 1e-9)
                v = info.min_value + span * 0.6;
            clap_event_param_value_t e {};
            e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
            e.param_id = info.id;
            e.cookie = info.cookie;
            e.note_id = -1;
            e.port_index = -1;
            e.channel = -1;
            e.key = -1;
            e.value = v;
            ev.list.push_back (e);
        }
        const clap_input_events_t in { &ev, Events::size, Events::get };
        const clap_output_events_t out { nullptr, Events::drop };
        a.params->flush (a.p, &in, &out);
        pump (a.p, a.host);
        expect = a.values (infos);
        const clap_ostream_t os { &saved, Buffer::write };
        if (!a.state->save (a.p, &os)) { std::printf ("FAIL state-rescan: state save\n"); return 1; }
    }

    Instance b;
    if (!b.open (f, id)) { std::printf ("FAIL state-rescan: second instance\n"); return 1; }
    if (active && !b.p->activate (b.p, 48000.0, 1, 512)) { std::printf ("FAIL state-rescan: activate\n"); return 1; }
    b.host.active = active;
    b.host.infos = &infos;
    pump (b.p, b.host);
    int failures = 0;
    auto fail = [&] (const char* what) { std::printf ("FAIL state-rescan %s: %s\n", mode, what); ++failures; };
    auto differ = [&] (const std::vector<double>& now, const std::vector<double>& want, const char* what) {
        int wrong = 0;
        for (size_t k = 0; k < infos.size(); ++k)
            if (std::fabs (now[k] - want[k]) > 1e-6 && wrong++ < 3)
                std::printf ("  %s: %s %g, expected %g\n", infos[k].name, what, now[k], want[k]);
        return wrong;
    };

    // 1. The host's own load.
    const std::vector<double> before = b.values (infos);
    b.host.reset (&expect);
    const bool loaded = b.load (saved);
    pump (b.p, b.host);
    const std::vector<double> after = b.values (infos);
    int moved = 0;
    for (size_t k = 0; k < infos.size(); ++k)
        moved += std::fabs (after[k] - before[k]) > 1e-9;
    std::printf ("state-rescan %-8s: %d of %zu values moved, rescan flags 0x%x in %d call(s), mark_dirty %d\n",
                 mode, moved, infos.size(), unsigned (b.host.rescanFlags), b.host.rescans, b.host.dirty);
    if (!loaded) fail ("state load");
    if (moved == 0) fail ("the load moved no value, so nothing was checked");
    if (moved > 0 && b.host.valueRescans == 0) fail ("values moved without rescan(VALUES)");
    if (b.host.valueRescans > 1) fail ("more than one rescan(VALUES) for one load");
    if (b.host.staleAtRescan) fail ("rescan(VALUES) came before the values were the loaded ones");
    if (b.host.allWhileActive) fail ("rescan(ALL) while active");
    if (differ (after, expect, "loaded")) fail ("values differ from the saved state");
    if (b.host.dirty) fail ("mark_dirty after a load the host made");

    // 2. A load that fails changes nothing and tells the host nothing.
    Buffer junk;
    junk.data.assign (64, 0x5a);
    const std::vector<double> held = b.values (infos);
    b.host.reset (nullptr);
    if (b.load (junk)) fail ("a state of junk bytes loaded");
    pump (b.p, b.host);
    if (b.host.valueRescans) fail ("rescan(VALUES) after a load that failed");
    if (b.host.dirty) fail ("mark_dirty after a load that failed");
    if (differ (b.values (infos), held, "after a failed load")) fail ("a load that failed changed values");

    // 3 and 4. A panel preset pick still waiting for its callback when the host loads.
    const auto* debug = static_cast<const DesktopDebug*> (b.p->get_extension (b.p, "com.hdslave.desktop.debug/1"));
    if (!debug || !debug->preset_count || !debug->preset_load || debug->preset_count (b.p) < 2)
    {
        std::printf ("state-rescan %-8s: no panel presets to pick, checks 3 and 4 skipped\n", mode);
    }
    else
    {
        b.host.reset (&expect);
        if (!debug->preset_load (b.p, 1)) fail ("panel preset pick");
        if (!b.load (saved)) fail ("state load after a panel pick");
        pump (b.p, b.host);
        if (b.host.dirty) fail ("mark_dirty for a panel pick the host's load replaced");
        if (b.host.staleAtRescan) fail ("rescan(VALUES) came before the values were the loaded ones (after a pick)");
        if (differ (b.values (infos), expect, "loaded after a pick")) fail ("values differ from the saved state after a pick");

        b.host.reset (nullptr);
        if (!debug->preset_load (b.p, 1)) fail ("panel preset pick");
        const std::vector<double> picked = b.values (infos);
        b.host.expect = &picked;
        if (b.load (junk)) fail ("a state of junk bytes loaded");
        pump (b.p, b.host);
        if (b.host.dirty != 1) fail ("a panel pick waiting when a load failed was not reported (mark_dirty)");
        if (b.host.valueRescans != 1 || b.host.staleAtRescan) fail ("a panel pick waiting when a load failed: rescan(VALUES)");
        if (differ (b.values (infos), picked, "after a failed load")) fail ("a load that failed changed the picked values");
    }
    if (active) b.p->deactivate (b.p);
    b.host.expect = nullptr;
    return failures;
}

inline bool stateLoadRescanCheck (const clap_plugin_factory_t* f, const char* id)
{
    return checkOnce (f, id, false) + checkOnce (f, id, true) == 0;
}
} // namespace staterescan
