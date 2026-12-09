#include <clap/clap.h>
#include "state_rescan.h"
#include "../src/melodee_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

extern "C"
{
typedef struct hdslave_desktop_debug_api
{
    uint32_t version;
    bool (*ui_open) (const clap_plugin_t* plugin);
    void (*ui_close) (const clap_plugin_t* plugin);
    const uint32_t* (*ui_render) (const clap_plugin_t* plugin, int w, int h, int scale, int* physW, int* physH);
    void (*ui_mouse) (const clap_plugin_t* plugin, int kind, float x, float y, int button, uint32_t mods, float delta, int clicks);
    int (*preset_count) (const clap_plugin_t* plugin);
    bool (*preset_load) (const clap_plugin_t* plugin, int index);
    double (*ms_per_full_render) (const clap_plugin_t* plugin, int w, int h, int scale);
} hdslave_desktop_debug_api_t;
}

namespace
{
constexpr uint64_t kHostCanary = 0x4844534C5544494Full;

struct StrictHostCtx
{
    uint64_t canary = kHostCanary;
    const clap_host_t* expectedHost = nullptr;
    int badHostCalls = 0;
    int paramRescans = 0;
    int flushRequests = 0;
    int processRequests = 0;
    int presetLoadedCalls = 0;
    int stateDirtyCalls = 0;
    int callbackRequests = 0;
    clap_id openGesture = CLAP_INVALID_ID;
    uint32_t lastOutTime = 0;
    int bareParamValues = 0;
    int outParamValues = 0;
};

void checkHostPtr (const clap_host_t* h, const char* fn)
{
    if (!h || !h->host_data)
    {
        std::fprintf (stderr, "FAIL: %s called with null host/host_data!\n", fn);
        std::abort();
    }
    auto* ctx = static_cast<StrictHostCtx*> (h->host_data);
    if (ctx->canary != kHostCanary || h != ctx->expectedHost)
    {
        std::fprintf (stderr, "FAIL: %s called with WRONG clap_host pointer (proxy leak — causes FL Studio crash)!\n", fn);
        std::abort();
    }
}

void CLAP_ABI hParamsRescan (const clap_host_t* h, clap_param_rescan_flags)
{
    checkHostPtr (h, "host_params.rescan");
    ++static_cast<StrictHostCtx*> (h->host_data)->paramRescans;
}
void CLAP_ABI hParamsClear (const clap_host_t* h, clap_id, clap_param_clear_flags)
{
    checkHostPtr (h, "host_params.clear");
}
void CLAP_ABI hParamsFlush (const clap_host_t* h)
{
    checkHostPtr (h, "host_params.request_flush");
    ++static_cast<StrictHostCtx*> (h->host_data)->flushRequests;
}
const clap_host_params_t kHostParams { hParamsRescan, hParamsClear, hParamsFlush };

void CLAP_ABI hPresetError (const clap_host_t* h, uint32_t, const char* loc, const char* key, int32_t, const char*)
{
    checkHostPtr (h, "host_preset_load.on_error");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.on_error received NULL string!\n");
        std::abort();
    }
}
void CLAP_ABI hPresetLoaded (const clap_host_t* h, uint32_t, const char* loc, const char* key)
{
    checkHostPtr (h, "host_preset_load.loaded");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.loaded received NULL location/key (crashes FL Studio)!\n");
        std::abort();
    }
    ++static_cast<StrictHostCtx*> (h->host_data)->presetLoadedCalls;
}
const clap_host_preset_load_t kHostPresetLoad { hPresetError, hPresetLoaded };

void CLAP_ABI hStateDirty (const clap_host_t* h)
{
    checkHostPtr (h, "host_state.mark_dirty");
    ++static_cast<StrictHostCtx*> (h->host_data)->stateDirtyCalls;
}
const clap_host_state_t kHostState { hStateDirty };

const void* CLAP_ABI hostGetExtension (const clap_host_t* h, const char* id)
{
    checkHostPtr (h, "host.get_extension");
    if (!id) return nullptr;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &kHostParams;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &kHostPresetLoad;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &kHostState;
    return nullptr;
}
void CLAP_ABI hostRequestRestart (const clap_host_t* h) { checkHostPtr (h, "host.request_restart"); }
void CLAP_ABI hostRequestProcess (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_process");
    ++static_cast<StrictHostCtx*> (h->host_data)->processRequests;
}
void CLAP_ABI hostRequestCallback (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_callback");
    ++static_cast<StrictHostCtx*> (h->host_data)->callbackRequests;
}

uint32_t CLAP_ABI emptyInSize (const clap_input_events_t*) { return 0; }
const clap_event_header_t* CLAP_ABI emptyInGet (const clap_input_events_t*, uint32_t) { return nullptr; }
bool CLAP_ABI strictOutPush (const clap_output_events_t* list, const clap_event_header_t* h)
{
    auto* ctx = static_cast<StrictHostCtx*> (list->ctx);
    if (!ctx || !h) return false;
    if (h->time < ctx->lastOutTime)
    {
        std::fprintf (stderr, "FAIL: out_events non-monotonic time (%u < %u)!\n", h->time, ctx->lastOutTime);
        std::abort();
    }
    ctx->lastOutTime = h->time;
    if (h->space_id == CLAP_CORE_EVENT_SPACE_ID)
    {
        if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
            ctx->openGesture = reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id;
        else if (h->type == CLAP_EVENT_PARAM_GESTURE_END)
            ctx->openGesture = CLAP_INVALID_ID;
        else if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            ++ctx->outParamValues;
            const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (ctx->openGesture != pv->param_id)
            {
                ++ctx->bareParamValues;
                std::fprintf (stderr, "FAIL: bare CLAP_EVENT_PARAM_VALUE without gesture (id=%u)!\n", pv->param_id);
                std::abort();
            }
        }
    }
    return true;
}

struct MemStream
{
    std::vector<uint8_t> data;
    size_t readPos = 0;

    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        const auto* b = static_cast<const uint8_t*> (buf);
        self->data.insert (self->data.end(), b, b + size);
        return int64_t (size);
    }

    static int64_t CLAP_ABI read (const clap_istream_t* s, void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        size_t avail = (self->readPos < self->data.size()) ? (self->data.size() - self->readPos) : 0;
        size_t n = avail < size ? avail : size_t (size);
        if (n > 0)
        {
            std::memcpy (buf, self->data.data() + self->readPos, n);
            self->readPos += n;
        }
        return int64_t (n);
    }
};

void writePpm (const std::string& path, const uint32_t* argb, int w, int h)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (!f) return;
    std::fprintf (f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row (size_t (w) * 3);
    for (int y = 0; y < h; ++y)
    {
        const uint32_t* src = argb + size_t (y) * size_t (w);
        for (int x = 0; x < w; ++x)
        {
            const uint32_t p = src[x];
            row[size_t (x) * 3 + 0] = uint8_t ((p >> 16) & 0xFFu);
            row[size_t (x) * 3 + 1] = uint8_t ((p >> 8) & 0xFFu);
            row[size_t (x) * 3 + 2] = uint8_t (p & 0xFFu);
        }
        std::fwrite (row.data(), 1, row.size(), f);
    }
    std::fclose (f);
}

std::string resolveBinaryPath (const std::string& clapPath, std::string& baseOut)
{
    size_t slash = clapPath.find_last_of ("/\\");
    std::string base = (slash == std::string::npos) ? clapPath : clapPath.substr (slash + 1);
    if (base.size() > 5 && base.substr (base.size() - 5) == ".clap")
        base = base.substr (0, base.size() - 5);
    baseOut = base;
#ifdef __APPLE__
    return clapPath + "/Contents/MacOS/" + base;
#else
    return clapPath;
#endif
}

// Reports the host refuses (0.1.7) ------------------------------------------------------------------------------
// A host whose output queue is full refuses a report, and a host may flush the plug-in while it is inactive. A
// refused report is kept and sent at the next block or flush, with a request to be run (active) or flushed
// (inactive); a flush with no output queue asks for nothing; a button pressed in an inactive flush reports its release.

// The plug-in's reports, with their flags and frames. `rejected`'s values are refused, as a full queue would refuse
// them; gestures are taken.
struct RetryOut
{
    std::vector<std::pair<clap_id, double>> values;
    std::vector<uint32_t> flags, times;
    clap_id rejected = CLAP_INVALID_ID;
    static bool CLAP_ABI push (const clap_output_events_t* list, const clap_event_header_t* h)
    {
        auto& self = *static_cast<RetryOut*> (list->ctx);
        if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto* v = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (v->param_id == self.rejected) return false;
            self.values.push_back ({ v->param_id, v->value });
            self.flags.push_back (h->flags);
            self.times.push_back (h->time);
        }
        return true;
    }
    clap_output_events_t list { this, push };
    long count (clap_id id, double value) const
    {
        return long (std::count (values.begin(), values.end(), std::pair<clap_id, double> { id, value }));
    }
    bool recordable (clap_id id, double value, uint32_t time) const
    {
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i] == std::pair<clap_id, double> { id, value } && (flags[i] != 0 || times[i] != time)) return false;
        return true;
    }
};

struct ParamIn
{
    std::vector<clap_event_param_value_t> events;
    void add (uint32_t time, clap_id id, double value)
    {
        clap_event_param_value_t e {};
        e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id;
        e.note_id = -1; e.port_index = -1; e.channel = -1; e.key = -1;
        e.value = value;
        events.push_back (e);
    }
    static uint32_t CLAP_ABI size (const clap_input_events_t* l) { return uint32_t (static_cast<const ParamIn*> (l->ctx)->events.size()); }
    static const clap_event_header_t* CLAP_ABI get (const clap_input_events_t* l, uint32_t i)
    {
        return &static_cast<const ParamIn*> (l->ctx)->events[i].header;
    }
    clap_input_events_t list { this, size, get };
};

// One plug-in from `entry` (the desktop build, or the MPC plug-in inside it) on its own strict host, active.
struct RetryInstance
{
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    const clap_plugin_t* plug = nullptr;
    const clap_plugin_params_t* params = nullptr;
    bool active = false;
    explicit RetryInstance (const clap_plugin_entry_t* entry)
    {
        ctx.expectedHost = &host;
        const auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
        const auto* desc = factory ? factory->get_plugin_descriptor (factory, 0) : nullptr;
        plug = desc ? factory->create_plugin (factory, &host, desc->id) : nullptr;
        if (plug && !plug->init (plug)) { plug->destroy (plug); plug = nullptr; }
        if (plug) params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
        if (plug && params) activate();
    }
    RetryInstance (const RetryInstance&) = delete;
    ~RetryInstance()
    {
        if (!plug) return;
        deactivate();
        plug->destroy (plug);
    }
    bool ok() const { return plug && params && active; }
    void activate() { active = plug->activate (plug, 48000.0, 1, 512) && plug->start_processing (plug); }
    void deactivate()
    {
        if (!active) return;
        plug->stop_processing (plug);
        plug->deactivate (plug);
        active = false;
    }
    clap_id id (const char* name) const
    {
        for (uint32_t i = 0; i < params->count (plug); ++i)
        {
            clap_param_info_t info {};
            if (params->get_info (plug, i, &info) && std::strcmp (info.name, name) == 0) return info.id;
        }
        return CLAP_INVALID_ID;
    }
    double value (clap_id id) const
    {
        double v = -1.0;
        params->get_value (plug, id, &v);
        return v;
    }
    void block (const clap_input_events_t* in, const clap_output_events_t* out)
    {
        float left[128] {}, right[128] {};
        float* outs[2] = { left, right };
        clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
        clap_process_t proc {};
        proc.frames_count = 128;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = in;
        proc.out_events = out;
        plug->process (plug, &proc);
    }
};

bool retryCheck (bool ok, const char* what, const char* detail = "")
{
    if (!ok) std::fprintf (stderr, "FAIL: %s %s\n", what, detail);
    return ok;
}

bool testReportRetry (const clap_plugin_entry_t* entry, const clap_plugin_entry_t* inner)
{
    bool ok = true;
    // A button's release refused (pressed in a block, in an active flush, in one with no output queue) comes once at
    // the next block, recordable, and the plug-in asks to be run again for it.
    enum class First { process, flush, flushNoOut };
    for (const char* name : { "Reset", "Next", "Trigger" })
        for (const First first : { First::process, First::flush, First::flushNoOut })
        {
            RetryInstance a (entry);
            if (!retryCheck (a.ok(), "release retry: plug-in", name)) return false;
            const clap_id button = a.id (name);
            RetryOut out;
            out.rejected = button;
            ParamIn press, none;
            press.add (first == First::process ? 17 : 0, button, 1.0);
            const int asked = a.ctx.processRequests;
            if (first == First::process) a.block (&press.list, &out.list);
            else a.params->flush (a.plug, &press.list, first == First::flush ? &out.list : nullptr);
            ok &= retryCheck (a.ctx.processRequests > asked, "a refused release asks to be run again:", name);
            out.rejected = CLAP_INVALID_ID;
            a.block (&none.list, &out.list);
            a.params->flush (a.plug, &none.list, &out.list);
            ok &= retryCheck (out.count (button, 0.0) == 1 && out.recordable (button, 0.0, 0), "a refused release comes once:", name);
            ok &= retryCheck (a.value (button) == 0.0, "the button reads released:", name);
        }
    // A button pressed through an inactive flush reports its release (refused: after a request for a flush, at the
    // next one); a value under 0.5 is no press and reports nothing.
    for (const char* name : { "Reset", "Next", "Trigger" })
        for (const bool refuse : { false, true })
        {
            RetryInstance a (entry);
            if (!retryCheck (a.ok(), "inactive release: plug-in", name)) return false;
            a.deactivate();
            const clap_id button = a.id (name);
            RetryOut out;
            if (refuse) out.rejected = button;
            ParamIn low, press, none;
            low.add (0, button, 0.25);
            press.add (0, button, 1.0);
            a.params->flush (a.plug, &low.list, &out.list);
            const int flushes = a.ctx.flushRequests;
            a.params->flush (a.plug, &press.list, &out.list);
            if (refuse) ok &= retryCheck (a.ctx.flushRequests > flushes, "a refused inactive release asks for a flush:", name);
            out.rejected = CLAP_INVALID_ID;
            a.params->flush (a.plug, &none.list, &out.list);
            ok &= retryCheck (out.values.size() == 1 && out.count (button, 0.0) == 1 && out.recordable (button, 0.0, 0),
                              "an inactive press reports its release once:", name);
        }
    // An inactive flush with no output queue keeps a refused release and asks for no flush from inside it (a host that
    // answered with another such flush would loop); the next flush with a queue sends it.
    {
        RetryInstance a (entry);
        if (!retryCheck (a.ok(), "null flush: plug-in")) return false;
        const clap_id button = a.id ("Trigger");
        RetryOut out;
        out.rejected = button;
        ParamIn press, none;
        press.add (0, button, 1.0);
        a.block (&press.list, &out.list);
        a.deactivate();
        const int flushes = a.ctx.flushRequests;
        a.params->flush (a.plug, &none.list, nullptr);
        a.params->flush (a.plug, &none.list, nullptr);
        ok &= retryCheck (a.ctx.flushRequests == flushes, "a flush with no queue asks for no flush");
        out.rejected = CLAP_INVALID_ID;
        a.params->flush (a.plug, &none.list, &out.list);
        ok &= retryCheck (out.count (button, 0.0) == 1, "the kept release comes at the next flush with a queue");
    }
    // A button pressed in such a flush (inactive, no queue) keeps its release the same way, asking for nothing; the
    // next flush with room sends it, once.
    for (const char* name : { "Reset", "Next", "Trigger" })
    {
        RetryInstance a (entry);
        if (!retryCheck (a.ok(), "null-flush press: plug-in", name)) return false;
        a.deactivate();
        const clap_id button = a.id (name);
        ParamIn press, none;
        press.add (0, button, 1.0);
        const int flushes = a.ctx.flushRequests, processes = a.ctx.processRequests;
        a.params->flush (a.plug, &press.list, nullptr);
        ok &= retryCheck (a.ctx.flushRequests == flushes && a.ctx.processRequests == processes,
                          "a press in a flush with no queue asks for nothing:", name);
        RetryOut room;
        a.params->flush (a.plug, &none.list, &room.list);
        a.params->flush (a.plug, &none.list, &room.list);
        ok &= retryCheck (room.values.size() == 1 && room.count (button, 0.0) == 1 && room.recordable (button, 0.0, 0),
                          "its release comes once at the next flush with room:", name);
    }
    // A release waiting when a state is loaded is still sent: a load voids only the page's edits.
    {
        RetryInstance a (entry);
        if (!retryCheck (a.ok(), "load: plug-in")) return false;
        const clap_id button = a.id ("Next");
        RetryOut out;
        out.rejected = button;
        ParamIn press, none;
        press.add (0, button, 1.0);
        a.block (&press.list, &out.list);
        const auto* state = static_cast<const clap_plugin_state_t*> (a.plug->get_extension (a.plug, CLAP_EXT_STATE));
        MemStream ms;
        clap_ostream_t os { &ms, MemStream::write };
        clap_istream_t is { &ms, MemStream::read };
        ok &= retryCheck (state && state->save (a.plug, &os) && state->load (a.plug, &is), "load: state round trip");
        out.rejected = CLAP_INVALID_ID;
        a.block (&none.list, &out.list);
        ok &= retryCheck (out.count (button, 0.0) == 1, "a release waiting at a state load still comes");
    }
    // A value the MPC page set that the host refuses asks to be run again (active) or flushed (inactive). The desktop
    // panel has no page input, so this drives the MPC plug-in inside the build directly.
    if (!inner)
    {
        std::printf ("SKIP  page report retry: the inner plug-in's entry is not exported here\n");
        return ok;
    }
    for (const bool active : { true, false })
    {
        RetryInstance a (inner);
        if (!retryCheck (a.ok(), "page retry: plug-in")) return false;
        const auto* screen = static_cast<const melodee_screen_t*> (a.plug->get_extension (a.plug, MELODEE_SCREEN_CLAP));
        if (!retryCheck (screen && screen->input, "page retry: screen")) return false;
        if (!active) a.deactivate();
        for (const melodee_screen_input_t e : { melodee_screen_input_t { MELODEE_SCREEN_WHEEL, 2, 0 },
                                                 melodee_screen_input_t { MELODEE_SCREEN_PUSH, 0, 0 },
                                                 melodee_screen_input_t { MELODEE_SCREEN_WHEEL, 2, 0 } })
            ok &= retryCheck (screen->input (a.plug, &e), "page retry: input");
        const clap_id rhythm = a.id ("Rhythm 3");
        const double dialled = a.value (rhythm);
        ok &= retryCheck (dialled == 7.0, "page retry: the page set Rhythm 3");
        RetryOut out;
        out.rejected = rhythm;
        ParamIn none;
        const int processes = a.ctx.processRequests, flushes = a.ctx.flushRequests;
        auto callback = [&] { if (active) a.block (&none.list, &out.list); else a.params->flush (a.plug, &none.list, &out.list); };
        callback();
        ok &= retryCheck (active ? a.ctx.processRequests > processes : a.ctx.flushRequests > flushes,
                          "a refused page value asks to be run again:", active ? "active" : "inactive");
        out.rejected = CLAP_INVALID_ID;
        callback();
        callback();
        ok &= retryCheck (out.count (rhythm, dialled) == 1 && out.recordable (rhythm, dialled, 0),
                          "a refused page value comes once:", active ? "active" : "inactive");
    }
    return ok;
}

// Values set while inactive (0.1.8) ---------------------------------------------------------------------------
// Values a host flushes while the plug-in is inactive sound as the same values loaded from a state: the engine takes
// both at once, so neither eases from the old values when it starts (as tests/host.cpp's testFlushedLikeState checks
// in the MPC build). Every continuous parameter moves 37 % of the way from its default towards an end; one instance
// takes them by a flush, a second loads the first's saved state, and both play 1,100 blocks of 128 frames at 48 kHz
// and 120 BPM from the top, which must be the same bit for bit.
struct Bytes
{
    std::vector<uint8_t> data;
    size_t at = 0;
    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* d, uint64_t n)
    {
        auto& self = *static_cast<Bytes*> (s->ctx);
        self.data.insert (self.data.end(), static_cast<const uint8_t*> (d), static_cast<const uint8_t*> (d) + n);
        return int64_t (n);
    }
    static int64_t CLAP_ABI read (const clap_istream_t* s, void* to, uint64_t n)
    {
        auto& self = *static_cast<Bytes*> (s->ctx);
        const size_t k = std::min<size_t> (size_t (n), self.data.size() - self.at);
        std::memcpy (to, self.data.data() + self.at, k);
        self.at += k;
        return int64_t (k);
    }
};

bool playFromTop (RetryInstance& a, std::vector<float>& heard)
{
    heard.clear();
    float left[128] {}, right[128] {};
    float* outs[2] = { left, right };
    clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
    ParamIn none;
    RetryOut out;
    for (uint64_t at = 0; at < 128 * 1100; at += 128)
    {
        clap_event_transport_t tr {};
        tr.header = { sizeof (tr), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
        tr.tempo = 120.0;
        tr.song_pos_beats = clap_beattime (std::llround (double (at) * 120.0 / 60.0 / 48000.0 * double (CLAP_BEATTIME_FACTOR)));
        clap_process_t proc {};
        proc.steady_time = int64_t (at);
        proc.frames_count = 128;
        proc.transport = &tr;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = &none.list;
        proc.out_events = &out.list;
        if (a.plug->process (a.plug, &proc) == CLAP_PROCESS_ERROR) return false;
        heard.insert (heard.end(), left, left + 128);
        heard.insert (heard.end(), right, right + 128);
    }
    return true;
}

bool testFlushedLikeState (const clap_plugin_entry_t* entry)
{
    std::vector<float> heard[2];
    Bytes saved;
    for (int loaded = 0; loaded < 2; ++loaded)
    {
        RetryInstance a (entry);
        if (!retryCheck (a.ok(), "flushed values:", "no instance")) return false;
        a.deactivate();
        const auto* state = static_cast<const clap_plugin_state_t*> (a.plug->get_extension (a.plug, CLAP_EXT_STATE));
        if (!retryCheck (state != nullptr, "flushed values:", "no state extension")) return false;
        if (!loaded)
        {
            ParamIn set;
            for (uint32_t i = 0; i < a.params->count (a.plug); ++i)
            {
                clap_param_info_t info {};
                if (!a.params->get_info (a.plug, i, &info) || (info.flags & CLAP_PARAM_IS_STEPPED)) continue;
                const double end = info.max_value > info.default_value ? info.max_value : info.min_value;
                set.add (0, info.id, info.default_value + 0.37 * (end - info.default_value));
            }
            if (!retryCheck (set.events.size() > 8, "flushed values:", "too few continuous parameters")) return false;
            RetryOut out;
            a.params->flush (a.plug, &set.list, &out.list);
            clap_ostream_t os { &saved, Bytes::write };
            if (!retryCheck (state->save (a.plug, &os) && saved.data.size() > 8, "flushed values:", "state save")) return false;
        }
        else
        {
            clap_istream_t is { &saved, Bytes::read };
            if (!retryCheck (state->load (a.plug, &is), "flushed values:", "state load")) return false;
        }
        a.activate();
        if (!retryCheck (a.active && playFromTop (a, heard[loaded]), "flushed values:", "playing")) return false;
    }
    bool sound = false;
    for (float x : heard[0]) sound = sound || std::fabs (x) > 1e-4f;
    size_t first = 0;
    while (first < heard[0].size() && std::memcmp (&heard[0][first], &heard[1][first], sizeof (float)) == 0) ++first;
    char detail[160];
    std::snprintf (detail, sizeof detail, "sound %d, first differing sample %zu of %zu (block %zu)", int (sound), first,
                   heard[0].size(), first / 256);
    return retryCheck (sound && first == heard[0].size(), "values flushed while inactive eased in, unlike the same values loaded:",
                       detail);
}

bool testOnePlugin (const std::string& clapPath, const std::string& snapDir)
{
    std::string baseName;
    const std::string binPath = resolveBinaryPath (clapPath, baseName);

#ifdef _WIN32
    HMODULE lib = LoadLibraryA (binPath.c_str());
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: LoadLibrary(%s) failed\n", binPath.c_str());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (lib, "clap_entry"));
    const auto* innerEntry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (lib, "hdslave_inner_clap_entry"));
#else
    void* lib = dlopen (binPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: dlopen(%s): %s\n", binPath.c_str(), dlerror());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (dlsym (lib, "clap_entry"));
    // The MPC plug-in inside the build (its entry renamed): for what the desktop panel cannot reach, the page's input.
    const auto* innerEntry = reinterpret_cast<const clap_plugin_entry_t*> (dlsym (lib, "hdslave_inner_clap_entry"));
#endif

    if (!entry || !entry->init (clapPath.c_str()))
    {
        std::fprintf (stderr, "FAIL: entry missing or init failed for %s\n", binPath.c_str());
        return false;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    if (!factory || factory->get_plugin_count (factory) == 0)
    {
        std::fprintf (stderr, "FAIL: no plugins in factory for %s\n", clapPath.c_str());
        return false;
    }

    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    if (!staterescan::stateLoadRescanCheck (factory, desc->id))
    {
        std::fprintf (stderr, "FAIL: %s: the state-load checks above failed\n", desc->id);
        return false;
    }
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;

    const clap_plugin_t* plug = factory->create_plugin (factory, &host, desc->id);
    if (!plug || !plug->init (plug))
    {
        std::fprintf (stderr, "FAIL: create/init failed for %s\n", desc->id);
        return false;
    }

    // 1. Verify CLAP_EXT_GUI
    const auto* gui = static_cast<const clap_plugin_gui_t*> (plug->get_extension (plug, CLAP_EXT_GUI));
    const char* api = nullptr;
    bool floating = true;
    uint32_t gw = 0, gh = 0;
    if (!gui || !gui->get_preferred_api (plug, &api, &floating) || floating || !api || !gui->get_size (plug, &gw, &gh) || gw < 1000 || gh < 640)
    {
        std::fprintf (stderr, "FAIL: invalid GUI config for %s (%ux%u)\n", desc->id, gw, gh);
        return false;
    }

    // 2. Verify CLAP_EXT_PARAMS
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    if (!params) return false;
    const uint32_t pCount = params->count (plug);
    std::set<std::string> modules;
    for (uint32_t i = 0; i < pCount; ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info))
            modules.insert (info.module);
    }

    // 3. Verify CLAP_EXT_STATE round-trip
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    MemStream ms;
    clap_ostream_t os { &ms, MemStream::write };
    if (!state || !state->save (plug, &os) || ms.data.size() < 12 || std::memcmp (ms.data.data(), "HDSD", 4) != 0)
    {
        std::fprintf (stderr, "FAIL: state save envelope invalid for %s\n", desc->id);
        return false;
    }
    clap_istream_t is { &ms, MemStream::read };
    if (!state->load (plug, &is))
    {
        std::fprintf (stderr, "FAIL: state load failed for %s\n", desc->id);
        return false;
    }

    // 4. Audio processing
    if (!plug->activate (plug, 48000.0, 32, 512) || !plug->start_processing (plug))
        return false;

    float inL[256] {}, inR[256] {}, outL[256] {}, outR[256] {};
    float* inPtrs[2] = { inL, inR };
    float* outPtrs[2] = { outL, outR };
    clap_audio_buffer_t inBuf { inPtrs, nullptr, 2, 0, 0 };
    clap_audio_buffer_t outBuf { outPtrs, nullptr, 2, 0, 0 };
    clap_input_events_t inEv { nullptr, emptyInSize, emptyInGet };
    clap_output_events_t outEv { &ctx, strictOutPush };

    for (int blk = 0; blk < 4; ++blk)
    {
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = blk * 256;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        for (int i = 0; i < 256; ++i)
        {
            if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                return false;
        }
    }

    // 5. Strict Preset Load stress test (exercises proxy host trampolines + deferred on_main_thread!) + UI render
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    int pPresets = 0;
    double renderMs = 0.0;
    if (dbg)
    {
        if (!dbg->ui_open (plug)) return false;
        pPresets = dbg->preset_count (plug);
        clap_event_note_t testNote {};
        testNote.header = { sizeof (testNote), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
        testNote.note_id = -1;
        testNote.port_index = 0;
        testNote.channel = 0;
        testNote.key = 48;
        testNote.velocity = 0.85;
        auto oneNoteSize = [] (const clap_input_events_t*) -> uint32_t { return 1; };
        auto oneNoteGet = [] (const clap_input_events_t* l, uint32_t) -> const clap_event_header_t* {
            return static_cast<const clap_event_header_t*> (l->ctx);
        };
        clap_input_events_t noteIn { &testNote.header, oneNoteSize, oneNoteGet };

        for (int pi = 0; pi < pPresets; ++pi)
        {
            if (!dbg->preset_load (plug, pi))
            {
                std::fprintf (stderr, "FAIL: preset_load(%d) failed for %s\n", pi, desc->id);
                return false;
            }
            if (plug->on_main_thread) plug->on_main_thread (plug);

            // Render 6 blocks with a note-on + subtle audio input to catch any NaN/Inf in every single preset!
            for (int blk = 0; blk < 6; ++blk)
            {
                for (int i = 0; i < 256; ++i) inL[i] = inR[i] = 0.1f * std::sin (float (i) * 0.05f);
                ctx.lastOutTime = 0;
                clap_process_t proc {};
                proc.steady_time = (pi * 6 + blk) * 256;
                proc.frames_count = 256;
                proc.audio_inputs = &inBuf;
                proc.audio_inputs_count = 1;
                proc.audio_outputs = &outBuf;
                proc.audio_outputs_count = 1;
                proc.in_events = (blk == 0) ? &noteIn : &inEv;
                proc.out_events = &outEv;
                plug->process (plug, &proc);
                for (int i = 0; i < 256; ++i)
                {
                    if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                    {
                        std::fprintf (stderr, "FAIL: non-finite audio on preset %d in %s\n", pi, desc->id);
                        return false;
                    }
                }
            }
        }
        if (pPresets > 0)
        {
            dbg->preset_load (plug, 0);
            if (plug->on_main_thread) plug->on_main_thread (plug);
        }

        // Exercise live screen click/drag + process block to prove SafeOutputEvents brackets every tellHost push
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 1, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 200, 200, 0, 0, 0, 1);
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = 1024;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        if (plug->on_main_thread) plug->on_main_thread (plug);

        int pw = 0, ph = 0;
        const uint32_t* px = dbg->ui_render (plug, int (gw), int (gh), 1, &pw, &ph);
        if (!px || pw != int (gw) || ph != int (gh))
        {
            std::fprintf (stderr, "FAIL: ui_render failed for %s\n", desc->id);
            return false;
        }
        renderMs = dbg->ms_per_full_render (plug, int (gw), int (gh), 1);

        if (!snapDir.empty())
            writePpm (snapDir + "/" + baseName + ".ppm", px, pw, ph);

        dbg->ui_close (plug);
    }

    std::printf ("PASS  %-22s  gui=%s (%ux%u)  params=%3u  mods=%2zu  presets=%2d  render=%.1fms  rescans=%d\n",
                 desc->name, api, gw, gh, pCount, modules.size(), pPresets, renderMs, ctx.paramRescans);

    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);

    // 6. Reports the host refuses, and an inactive host's flushes
    const bool retried = testReportRetry (entry, innerEntry);
    if (retried) std::printf ("PASS  %-22s  refused reports kept and resent, inactive button releases\n", desc->name);

    // 7. Values flushed while inactive sound as the same values loaded from a state
    const bool flushed = retried && testFlushedLikeState (entry);
    if (flushed) std::printf ("PASS  %-22s  values flushed while inactive play as the same values loaded\n", desc->name);
    entry->deinit();
    if (!retried || !flushed) return false;

#ifdef _WIN32
    FreeLibrary (lib);
#else
    dlclose (lib);
#endif
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    std::string snapDir;
    std::vector<std::string> plugins;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--snap") == 0 && i + 1 < argc)
            snapDir = argv[++i];
        else
            plugins.push_back (argv[i]);
    }
    if (plugins.empty())
    {
        std::fprintf (stderr, "Usage: %s [--snap <dir>] <plugin1.clap> ...\n", argv[0]);
        return 1;
    }
    int failures = 0;
    for (const auto& p : plugins)
    {
        if (!testOnePlugin (p, snapDir))
            ++failures;
    }
    if (failures > 0)
    {
        std::fprintf (stderr, "%d plugin(s) failed.\n", failures);
        return 1;
    }
    std::printf ("All %zu plugins passed strict host, preset & UI tests!\n", plugins.size());
    return 0;
}
