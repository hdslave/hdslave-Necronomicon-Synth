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

int checks = 0; // retryCheck's, told at the end
bool retryCheck (bool ok, const char* what, const char* detail = "")
{
    ++checks;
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

// A page edit and the host's own value (automation) for the same parameter in one block or flush: the engine and the
// host end on the same value. The host applies its own as it sends it, and what the plug-in tells it after that.
bool testPageEditWithHostValue (const clap_plugin_entry_t* inner)
{
    if (!inner) return true; // told as skipped by testReportRetry
    bool ok = true;
    struct Case { const char* name; bool process, active; uint32_t at; };
    for (const Case c : { Case { "a block, frame 0", true, true, 0 }, Case { "a block, frame 50", true, true, 50 },
                          Case { "an active flush", false, true, 0 }, Case { "an inactive flush", false, false, 0 } })
    {
        RetryInstance a (inner);
        if (!retryCheck (a.ok(), "page edit and host value: plug-in")) return false;
        const auto* screen = static_cast<const melodee_screen_t*> (a.plug->get_extension (a.plug, MELODEE_SCREEN_CLAP));
        if (!retryCheck (screen && screen->input, "page edit and host value: screen")) return false;
        if (!c.active) a.deactivate();
        auto input = [&] (uint32_t kind, int v) { const melodee_screen_input_t e { kind, v, 0 }; return screen->input (a.plug, &e); };
        ok &= retryCheck (input (MELODEE_SCREEN_WHEEL, 2) && input (MELODEE_SCREEN_PUSH, 0) && input (MELODEE_SCREEN_WHEEL, 2),
                          "page edit and host value: input", c.name);
        const clap_id rhythm = a.id ("Rhythm 3");
        ok &= retryCheck (a.value (rhythm) == 7.0, "page edit and host value: the page set Rhythm 3", c.name);
        double shown = -1.0; // the host's own copy
        auto call = [&] (bool own) {
            ParamIn in;
            RetryOut out;
            if (own) in.add (c.at, rhythm, 5.0), shown = 5.0;
            if (c.process) a.block (&in.list, &out.list);
            else a.params->flush (a.plug, &in.list, &out.list);
            for (const auto& v : out.values) if (v.first == rhythm) shown = v.second;
        };
        call (true);
        ok &= retryCheck (shown == 5.0 && a.value (rhythm) == 5.0, "the host's value is the last both heard:", c.name);
        call (false);
        ok &= retryCheck (shown == 5.0 && a.value (rhythm) == 5.0, "...and stays:", c.name);
        ok &= retryCheck (input (MELODEE_SCREEN_WHEEL, 2), "page edit and host value: next input", c.name);
        call (false);
        ok &= retryCheck (shown == 7.0 && a.value (rhythm) == 7.0, "the page's next edit is told as ever:", c.name);
    }
    return ok;
}

// The desktop panel's own edit (a knob dragged) and the host's value for the same parameter in one call. The panel's
// goes in at frame 0, after the host's own events there, so the host's value later in the call is the last the plug-in
// takes: the panel's older one is not told. Drags the first control found on the panel that moves a parameter.
bool testPanelEditWithHostValue (const clap_plugin_entry_t* entry)
{
    struct Panel : RetryInstance
    {
        const hdslave_desktop_debug_api_t* debug = nullptr;
        explicit Panel (const clap_plugin_entry_t* e) : RetryInstance (e)
        {
            if (!ok()) return;
            debug = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
            int w = 0, h = 0;
            if (debug && !(debug->ui_open (plug) && debug->ui_render (plug, 1352, 708, 1, &w, &h))) debug = nullptr;
        }
        ~Panel() { if (debug) debug->ui_close (plug); }
        void drag (float x, float y)
        {
            debug->ui_mouse (plug, 0, x, y, 0, 0, 0, 1);
            debug->ui_mouse (plug, 1, x, y - 12.0f, 0, 0, 0, 1);
            debug->ui_mouse (plug, 2, x, y - 12.0f, 0, 0, 0, 1);
        }
        void call (bool process, ParamIn& in, RetryOut& out)
        {
            if (process) block (&in.list, &out.list);
            else params->flush (plug, &in.list, &out.list);
        }
    };
    // A continuous parameter's knob: one drag, its values told.
    float atX = 0.0f, atY = 0.0f;
    clap_id id = CLAP_INVALID_ID;
    for (float y = 40.0f; y < 700.0f && id == CLAP_INVALID_ID; y += 24.0f)
        for (float x = 24.0f; x < 1340.0f && id == CLAP_INVALID_ID; x += 48.0f)
        {
            Panel a (entry);
            if (!retryCheck (a.ok() && a.debug, "panel edit and host value: panel")) return false;
            ParamIn none;
            RetryOut out;
            a.drag (x, y);
            a.call (true, none, out);
            clap_param_info_t info {};
            for (uint32_t i = 0; !out.values.empty() && i < a.params->count (a.plug); ++i)
                if (a.params->get_info (a.plug, i, &info) && info.id == out.values.back().first && !(info.flags & CLAP_PARAM_IS_STEPPED)
                    && info.min_value == 0.0 && info.max_value == 1.0 && out.values.back().second != info.default_value)
                    atX = x, atY = y, id = info.id;
        }
    if (!retryCheck (id != CLAP_INVALID_ID, "panel edit and host value: no knob found")) return false;
    bool ok = true;
    struct Case { const char* name; bool process; uint32_t at; bool hostEnds; };
    for (const Case c : { Case { "a block, frame 0", true, 0, false }, Case { "a block, frame 50", true, 50, true },
                          Case { "a flush, time 0", false, 0, false }, Case { "a flush, time 50", false, 50, true } })
    {
        Panel a (entry);
        if (!retryCheck (a.ok() && a.debug, "panel edit and host value: panel")) return false;
        const double own = 0.123;
        auto same = [] (double x, double y) { return std::fabs (x - y) < 1.0e-6; };
        ParamIn in, none;
        RetryOut out;
        in.add (c.at, id, own);
        a.drag (atX, atY);
        a.call (c.process, in, out);
        double shown = own; // the host applies its own as it sends it, then what it is told
        for (const auto& v : out.values) if (v.first == id) shown = v.second;
        ok &= retryCheck (same (shown, a.value (id)) && same (shown, own) == c.hostEnds, "the panel's edit and the host's value end the same:", c.name);
        RetryOut next;
        a.drag (atX, atY); // the panel's next edit is told as ever
        a.call (c.process, none, next);
        ok &= retryCheck (!next.values.empty() && next.values.back().first == id && same (next.values.back().second, a.value (id))
                              && !same (a.value (id), own), "the panel's next edit is told:", c.name);
    }
    // A mapped controller's value (CC 20 at full, at frame 30) the same way: the state's last 128 words are the map.
    Panel a (entry);
    const auto* state = static_cast<const clap_plugin_state_t*> (a.plug->get_extension (a.plug, CLAP_EXT_STATE));
    Bytes saved;
    clap_ostream_t os { &saved, Bytes::write };
    clap_istream_t is { &saved, Bytes::read };
    if (!retryCheck (state->save (a.plug, &os) && saved.data.size() > 512, "controller and host value:", "state save")) return false;
    std::memcpy (saved.data.data() + saved.data.size() - 512 + 20 * 4, &id, 4);
    ok &= retryCheck (state->load (a.plug, &is), "controller and host value:", "state load");
    for (const uint32_t at : { 10u, 30u, 50u })
    {
        clap_event_midi_t cc {};
        cc.header = { sizeof (cc), 30, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        cc.data[0] = 0xb0, cc.data[1] = 20, cc.data[2] = 127;
        ParamIn host;
        host.add (at, id, 0.123);
        const clap_event_header_t* events[2] = { &cc.header, &host.events[0].header };
        if (at <= 30) std::swap (events[0], events[1]);
        const clap_input_events_t in { events, [] (const clap_input_events_t*) -> uint32_t { return 2; },
                                       [] (const clap_input_events_t* l, uint32_t i) { return static_cast<const clap_event_header_t**> (l->ctx)[i]; } };
        RetryOut out;
        a.block (&in, &out.list);
        double shown = 0.123;
        for (const auto& v : out.values) if (v.first == id) shown = v.second;
        const char* when = at > 30 ? "the host's after" : at < 30 ? "the host's before" : "on one frame";
        ok &= retryCheck (std::fabs (a.value (id) - (at > 30 ? 0.123 : 1.0)) < 1.0e-6, "the later of a controller and the host's value stands:", when);
        ok &= retryCheck (std::fabs (shown - a.value (id)) < 1.0e-6, "a controller and the host's value end the same:", when);
    }
    return ok;
}

// A note moves the pitch, and it stays there once let go. A state loaded then starts from the patch as saved: what a
// released note left goes. A note still held keeps its pitch, and rings out at it to the bit as with no load; what
// sounds after it (at once, with EG: Hold, which has no end to ring out to) plays the patch as loaded.
bool testLoadDropsTransposition (const clap_plugin_entry_t* entry)
{
    struct Event { int type, key; uint8_t midi[3]; }; // a note event's type, or -1: a MIDI message
    // `frames` in blocks of 128, stopped or playing from the top (120 BPM), one event at the first frame.
    auto play = [] (RetryInstance& a, uint32_t frames, const Event* event = nullptr, bool playing = false) {
        std::vector<float> l (frames), r (frames);
        for (uint32_t at = 0; at + 128 <= frames; at += 128)
        {
            clap_event_note_t note {};
            clap_event_midi_t midi {};
            const clap_event_header_t* first = nullptr;
            if (at == 0 && event && event->type >= 0)
            {
                note.header = { sizeof (note), 0, CLAP_CORE_EVENT_SPACE_ID, uint16_t (event->type), 0 };
                note.note_id = -1, note.key = int16_t (event->key), note.velocity = 0.8;
                first = &note.header;
            }
            else if (at == 0 && event)
            {
                midi.header = { sizeof (midi), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
                std::copy (event->midi, event->midi + 3, midi.data);
                first = &midi.header;
            }
            const clap_input_events_t in { const_cast<clap_event_header_t*> (first),
                                           [] (const clap_input_events_t* e) -> uint32_t { return e->ctx ? 1 : 0; },
                                           [] (const clap_input_events_t* e, uint32_t) { return static_cast<const clap_event_header_t*> (e->ctx); } };
            RetryOut out;
            clap_event_transport_t t {};
            t.header = { sizeof (t), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
            t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
            t.tempo = 120.0;
            t.song_pos_beats = playing ? clap_beattime (std::llround (double (at) / 24000.0 * double (CLAP_BEATTIME_FACTOR))) : 0;
            float* outs[2] = { l.data() + at, r.data() + at };
            clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
            clap_process_t proc {};
            proc.frames_count = 128;
            proc.transport = &t;
            proc.audio_outputs = &buffer;
            proc.audio_outputs_count = 1;
            proc.in_events = &in;
            proc.out_events = &out.list;
            a.plug->process (a.plug, &proc);
        }
        return l;
    };
    auto hz = [] (const std::vector<float>& x, size_t from) {
        double first = -1.0, last = -1.0;
        long periods = -1;
        for (size_t i = from + 1; i < x.size(); ++i)
            if (x[i - 1] <= 0.0f && x[i] > 0.0f)
            {
                last = double (i - 1) + double (x[i - 1]) / (double (x[i - 1]) - double (x[i]));
                if (first < 0.0) first = last;
                ++periods;
            }
        return periods > 0 ? periods * 48000.0 / (last - first) : 0.0;
    };
    auto pitchNear = [] (double got, double want) { return std::fabs (got / want - 1.0) < 0.01; };
    auto set = [] (RetryInstance& a, std::initializer_list<std::pair<const char*, double>> values) {
        ParamIn in;
        RetryOut out;
        for (const auto& v : values) in.add (0, a.id (v.first), v.second);
        a.block (&in.list, &out.list);
    };
    auto choice = [] (RetryInstance& a, const char* name, const char* text) {
        double v = -1.0;
        a.params->text_to_value (a.plug, a.id (name), text, &v);
        return v;
    };
    auto reload = [] (RetryInstance& a) { // the state as it is
        const auto* state = static_cast<const clap_plugin_state_t*> (a.plug->get_extension (a.plug, CLAP_EXT_STATE));
        Bytes saved;
        clap_ostream_t os { &saved, Bytes::write };
        clap_istream_t is { &saved, Bytes::read };
        return retryCheck (state && state->save (a.plug, &os) && state->load (a.plug, &is), "load after a note:", "state round trip");
    };
    // VCO 1 alone, square, at C5; Rhythm 1 steps Seq 1, whose steps are all at 0.
    const double c5 = 523.2511;
    auto patch = [&] (RetryInstance& a, const char* eg, double decay) {
        for (const char* r : { "Rhythm 1 > Seq 1", "Rhythm 2 > Seq 1", "Rhythm 3 > Seq 1", "Rhythm 4 > Seq 1", "Rhythm 1 > Seq 2",
                               "Rhythm 2 > Seq 2", "Rhythm 3 > Seq 2", "Rhythm 4 > Seq 2" })
            set (a, { { r, std::strcmp (r, "Rhythm 1 > Seq 1") == 0 ? 1.0 : 0.0 } });
        set (a, { { "Rhythm 1", 1.0 }, { "VCO 1 Freq", 0.25 }, { "VCO 1 Level", 1.0 }, { "VCO 1 Sub 1 Level", 0.0 }, { "VCO 1 Sub 2 Level", 0.0 },
                  { "VCO 2 Level", 0.0 }, { "VCO 2 Sub 1 Level", 0.0 }, { "VCO 2 Sub 2 Level", 0.0 }, { "VCO 1 Wave", choice (a, "VCO 1 Wave", "Square") },
                  { "Quantize", choice (a, "Quantize", "12-ET") }, { "Seq 1 Step 1", 0.0 }, { "Seq 1 Step 2", 0.0 }, { "Seq 1 Step 3", 0.0 },
                  { "Seq 1 Step 4", 0.0 }, { "Cutoff", 1.0 }, { "Resonance", 0.0 }, { "VCF EG Amt", 0.0 }, { "EG", choice (a, "EG", eg) },
                  { "VCA Decay", decay }, { "Volume", 0.6 } });
    };
    auto pitch = [&] (RetryInstance& a) { return hz (play (a, 128 * 100), 4000); };
    const Event on { CLAP_EVENT_NOTE_ON, 36, {} }, off { CLAP_EVENT_NOTE_OFF, 36, {} }, other { CLAP_EVENT_NOTE_OFF, 40, {} }, on48 { CLAP_EVENT_NOTE_ON, 48, {} };
    struct Release { const char* name; Event event; };
    bool ok = true;
    // EG: Hold, the key let go before the load, or loaded over while held.
    for (const Release& release : { Release { "note off", off }, Release { "note off, every key", { CLAP_EVENT_NOTE_OFF, -1, {} } },
                                    Release { "choke", { CLAP_EVENT_NOTE_CHOKE, 36, {} } }, Release { "MIDI note off", { -1, 0, { 0x80, 36, 64 } } },
                                    Release { "MIDI note on at 0", { -1, 0, { 0x90, 36, 0 } } }, Release { "CC 120", { -1, 0, { 0xb0, 120, 0 } } },
                                    Release { "CC 123", { -1, 0, { 0xb0, 123, 0 } } } })
        for (const bool under : { false, true })
        {
            RetryInstance a (entry);
            if (!retryCheck (a.ok(), "load after a note: plug-in")) return false;
            patch (a, "Hold", 0.5);
            ok &= retryCheck (pitchNear (pitch (a), c5), "load after a note: the patch's pitch before", release.name);
            play (a, 1280, &on);
            play (a, 1280, &other); // another key let go is not it
            if (under) ok &= reload (a);
            ok &= retryCheck (pitchNear (pitch (a), c5 / 4.0), "a held note keeps its pitch:", release.name);
            play (a, 1280, &release.event);
            ok &= retryCheck (pitchNear (pitch (a), under ? c5 : c5 / 4.0), under ? "let go after a load, the drone is the patch's:" : "let go, the pitch stays:", release.name);
            ok &= reload (a);
            ok &= retryCheck (pitchNear (pitch (a), c5), "a load after a note plays as saved:", release.name);
            play (a, 1280, &on48);
            ok &= retryCheck (pitchNear (pitch (a), c5 / 2.0), "the keys play on from there:", release.name);
        }
    // On the envelope: loaded under the held note, which rings out as it was.
    enum class Then { trigger, hold, step };
    struct Next { const char* name; Then then; };
    for (const Next next : { Next { "Trigger", Then::trigger }, Next { "EG: Hold", Then::hold }, Next { "a step", Then::step } })
        for (const double decay : { 0.9, 0.2 }) // still ringing when the next thing sounds, or over
        {
            std::vector<float> rung[2];
            for (int loaded = 0; loaded < 2; ++loaded)
            {
                RetryInstance a (entry);
                if (!retryCheck (a.ok(), "load under a note: plug-in")) return false;
                patch (a, "On", decay);
                play (a, 4096, &on);
                if (loaded) ok &= reload (a);
                play (a, 4096);
                rung[loaded] = play (a, decay > 0.5 ? 128 * 188 : 128 * 750, &off);
                set (a, { { "VCA Decay", 0.9 } }); // long enough to measure
                if (next.then == Then::trigger) set (a, { { "Trigger", 1.0 } });
                if (next.then == Then::hold) set (a, { { "EG", choice (a, "EG", "Hold") } });
                const double got = hz (play (a, 128 * 40, nullptr, next.then == Then::step), 1000);
                ok &= retryCheck (pitchNear (got, loaded ? c5 : c5 / 4.0), loaded ? "after a note loaded under, as loaded:" : "after a note, at its pitch:", next.name);
            }
            ok &= retryCheck (rung[0] == rung[1], "a note loaded under rings out as it was, before", next.name);
        }
    return ok;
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

    // 8. A page or panel edit against the host's own value in one call, and a load after or under a note
    checks = 0;
    const bool page = testPageEditWithHostValue (innerEntry), panel = testPanelEditWithHostValue (entry), notes = testLoadDropsTransposition (entry);
    std::printf ("%s  %-22s  edits against the host's values, loads after a note (%d checks)\n", page && panel && notes ? "PASS" : "FAIL", desc->name, checks);
    entry->deinit();
    if (!retried || !flushed || !page || !panel || !notes) return false;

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
