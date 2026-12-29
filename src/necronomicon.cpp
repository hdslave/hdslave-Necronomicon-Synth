// Necronomicon: a polyrhythmic subharmonic synthesizer as a CLAP plug-in, made for the Akai MPC Sample.
// This file is the CLAP side: the factory, ports, parameters, state, presets and the process call, which cuts the
// block at each event so every change lands on its frame. The sound and the sequencers are in engine.h.
// The SP-16 edition shares the original six presets, parameters and state. NECRONOMICON_SP16 selects its
// additional factory bank, signal path and screen (sp16.h, sp16_clap.h).
#ifdef NECRONOMICON_SP16
#include "sp16.h"
#else
#include "screen.h"
#endif
#include "engine.h"
#include "params.h"
#include "presets.h"

#include <clap/clap.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>

namespace necronomicon
{
namespace
{
const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor descriptor {
    CLAP_VERSION, "com.hdslave.necronomicon", "hdslave Necronomicon", "hdslave", "", "", "", NECRONOMICON_VERSION,
    "Two VCOs, each with two subharmonics, a ladder filter and two AD envelopes, played by two 4-step sequencers "
    "and four rhythm generators in time with the host",
    features,
};

// The pads as hdslaveOS (and Melodee) read them from a plug-in's library: with this, a plug-in track on Necronomicon
// plays its pads as notes 36-51 (pads A01-A16) whatever the octave, key or scale, names them on the Keys page, and
// - / + move the bank (B 52-67, C 68-83, D 84-99) instead of the octave. Kept in the binary by padsJson() below.
[[gnu::used]] const char padMapJson[] =
    "{\"pad_layout\":\"drums\",\"name\":\"hdslave Necronomicon\",\"levels\":{"
    "\"p1\":{\"name\":\"S1 Step 1\",\"note\":36},\"p2\":{\"name\":\"S1 Step 2\",\"note\":37},"
    "\"p3\":{\"name\":\"S1 Step 3\",\"note\":38},\"p4\":{\"name\":\"S1 Step 4\",\"note\":39},"
    "\"p5\":{\"name\":\"S2 Step 1\",\"note\":40},\"p6\":{\"name\":\"S2 Step 2\",\"note\":41},"
    "\"p7\":{\"name\":\"S2 Step 3\",\"note\":42},\"p8\":{\"name\":\"S2 Step 4\",\"note\":43},"
    "\"p9\":{\"name\":\"S1 Step 1\",\"note\":44},\"p10\":{\"name\":\"S1 Step 2\",\"note\":45},"
    "\"p11\":{\"name\":\"S1 Step 3\",\"note\":46},\"p12\":{\"name\":\"S1 Step 4\",\"note\":47},"
    "\"p13\":{\"name\":\"S2 Step 1\",\"note\":48},\"p14\":{\"name\":\"S2 Step 2\",\"note\":49},"
    "\"p15\":{\"name\":\"S2 Step 3\",\"note\":50},\"p16\":{\"name\":\"S2 Step 4\",\"note\":51}}}";
const char* padsJson()
{
    const char* volatile json = padMapJson;
    return json;
}

struct Plugin
{
    clap_plugin clap {};
    const clap_host* host = nullptr;
    // Every parameter's value. The audio thread writes it from events; the main thread reads it, and writes it when
    // a state is loaded. The engine notices those at the next block.
    std::atomic<float> values[paramCount];
    std::atomic<bool> mainChanged { false }; // the main thread wrote values (a state, a preset, a flush): look at them
    std::atomic<bool> loaded { false };      // ...and among them a whole state or preset (set before mainChanged)
    std::atomic<bool> textChanged { false }; // Seq Oct moved: the steps' text reads otherwise; tell the host
    float applied[paramCount] {};
    Engine engine;
    bool active = false;
#ifdef NECRONOMICON_SP16
    const sixteen_host_screen_t* display = nullptr;
    const clap_host_remote_controls* remote = nullptr;
    const clap_host_timer_support* timers = nullptr;
    const clap_host_state* hostState = nullptr;
    clap_id timer = CLAP_INVALID_ID;
    sp16::Editor editor;
    sp16::Edits edits;
    std::atomic<bool> visible { false }, paintPending { false };
    // The parameters the page shows (one bit a table row, from the main thread), and those the host moved since the
    // last look (owned by process/flush, as valuesMoved): only a shown one asks for a paint.
    std::atomic<uint64_t> visibleBits { 0 };
    uint64_t movedBits = 0;
#else
    const melodee_screen_host_t* hostScreen = nullptr;
#endif
    const clap_host_params* hostParams = nullptr;
#ifndef NECRONOMICON_SP16
    Screen screen;
#endif
    std::atomic<uint64_t> position { 0 }, outgoing { 0 };
    std::atomic<int> colorStep { 0 };
    bool valuesMoved = false; // owned by process/flush
    // One producer (screen input), one consumer (process). Keep repeated presses in order, even if the host
    // sleeps between them: a press never expires, it is only voided by a state or preset taking its place,
    // or by a reset or reactivation (the generation).
    struct Press { uint32_t id, generation; };
    std::array<Press, 32> presses {};
    std::atomic<uint32_t> written { 0 }, taken { 0 }, generation { 0 };
    // The settings pages' eye animates while the song plays and for screenRestMs after the page is opened, touched or a
    // pot moves; stopped and left alone it rests (no next paint asked for), and Play, a value or any input wakes it.
    // Main thread only (paint and input).
    uint64_t screenBusyMs = 0;
    bool screenTouched = true;
    int16_t shownPots[3] { -2, -2, -2 };
};
constexpr uint64_t screenRestMs = 4000;

Plugin& of (const clap_plugin* p) { return *static_cast<Plugin*> (p->plugin_data); }

static_assert (paramCount <= 64, "page edits use one bit per parameter");

// The momentary buttons' bits in `outgoing`: a release waiting there stays through a state or preset load.
constexpr uint64_t buttonBits = [] {
    uint64_t bits = 0;
    for (uint32_t i = 0; i < paramCount; ++i)
        if (paramTable[i].kind == Kind::button) bits |= uint64_t (1) << i;
    return bits;
}();

#ifdef NECRONOMICON_SP16
void textMoved (Plugin& p);
#include "sp16_clap.h"

void repaint (Plugin& p) { askPaint (p); }

// The sequencers moved, or the host moved a value the page shows, or the unrouted wheels' colours turned: ask for a
// paint (any thread; a closed page asks for nothing).
void publishScreen (Plugin& p, bool colorsMoved = false)
{
    // One atomic snapshot: four routing bits per wheel, 32 whole clock bits,
    // 12 sub-tick bits sampled by the UI timer and the two 2-bit sequencer steps.
    const uint64_t previous = p.position.load (std::memory_order_relaxed);
    const uint64_t whole = p.engine.screenPosition();
    const uint64_t base = (((whole >> 4) << 16) & sp16::positionMask) | (whole & 15)
                        | (uint64_t (p.engine.wheelHits()) << sp16::historyShift);
    const bool moved = base != (previous & ~uint64_t (0xfff0));
    const bool newClock = ((base ^ previous) & (sp16::positionMask & ~uint64_t (0xffff))) != 0;
    const unsigned fraction = p.engine.clockFraction (newClock ? 0 : unsigned (previous >> 4) & 4095u,
                                                      p.visible.load (std::memory_order_relaxed));
    const uint64_t pos = base | (fraction << 4);
    if (pos != previous) p.position.store (pos, std::memory_order_release);
    // Only the playback path can move colours, and it already checked the
    // wheel routes. No need to read the bank mask between parameter changes.
    if (moved || colorsMoved || (p.movedBits && (p.movedBits & p.visibleBits.load (std::memory_order_relaxed))))
        askPaint (p);
    p.valuesMoved = false;
    p.movedBits = 0;
}
#else
void repaint (Plugin& p, uint32_t flags = 0)
{
    if (p.hostScreen && p.hostScreen->redraw) p.hostScreen->redraw (p.host, flags);
}

void publishScreen (Plugin& p, bool colorsMoved = false)
{
    if (!p.hostScreen) return;
    const uint64_t pos = p.engine.screenPosition();
    const bool moved = pos != p.position.load (std::memory_order_relaxed);
    if (moved) p.position.store (pos, std::memory_order_release);
    if (moved || p.valuesMoved || colorsMoved) repaint (p);
    p.valuesMoved = false;
}
#endif

// A report the host refused waits for its next callback: ask for one, since a host may not run a sleeping instrument.
void askToReport (Plugin& p)
{
    if (p.active)
    {
        if (p.host->request_process) p.host->request_process (p.host);
    }
    else if (p.hostParams && p.hostParams->request_flush)
        p.hostParams->request_flush (p.host);
}

// The parameters the host sets itself in this block or flush, in `outgoing`'s bits. A button is not one of them: each
// of its presses has a release of its own to tell.
uint64_t hostRows (const clap_input_events* in)
{
    uint64_t rows = 0;
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE) continue;
        const int index = paramIndex (reinterpret_cast<const clap_event_param_value*> (e)->param_id);
        if (index >= 0) rows |= uint64_t (1) << index;
    }
    return rows & ~buttonBits;
}

// The values the page set, and the buttons' releases the host refused, told to the host: each parameter's latest
// value (a button's is always 0, released), recordable. One the host sets itself in this same call (`in`, whose events
// come after this) is not told: the engine ends on the host's, and the page's older one would leave the host showing
// it. One the host refuses waits for the next block or flush. With no queue at all (a flush may have none) they wait
// without asking: a host that answered with another such flush would loop.
void tellHost (Plugin& p, const clap_input_events* in, const clap_output_events* out)
{
    if (!out || !p.outgoing.load (std::memory_order_relaxed)) return;
    uint64_t bits = p.outgoing.exchange (0, std::memory_order_acquire) & ~hostRows (in);
    bool refused = false;
    while (bits)
    {
        const unsigned i = unsigned (__builtin_ctzll (bits));
        const uint64_t bit = uint64_t (1) << i;
        bits &= ~bit;
        clap_event_param_value e {};
        e.header = { sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = paramTable[i].id; e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = paramTable[i].kind == Kind::button ? 0.0 : p.values[i].load (std::memory_order_relaxed);
        if (!out->try_push (out, &e.header))
        {
            p.outgoing.fetch_or (bit, std::memory_order_release); // again next time
            refused = true;
        }
    }
    if (refused) askToReport (p);
}

// A momentary button reports itself released (0, recordable, at `time`), so the host's copy never stays pressed. One
// the host refuses, or with no queue to send it in, waits in `outgoing` for the next block or flush; only a press, never
// its retry, acts.
void reportRelease (Plugin& p, int index, uint32_t time, const clap_output_events* out)
{
    clap_event_param_value back {};
    back.header = { sizeof (back), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
    back.param_id = paramTable[index].id;
    back.note_id = back.port_index = back.channel = back.key = -1;
    back.value = 0.0;
    if (out && out->try_push (out, &back.header)) return;
    p.outgoing.fetch_or (uint64_t (1) << index, std::memory_order_release);
    if (out || p.active) askToReport (p); // never a flush asked for from inside a flush with no queue
}

void takePresses (Plugin& p)
{
    uint32_t at = p.taken.load (std::memory_order_relaxed);
    const uint32_t end = p.written.load (std::memory_order_acquire);
    if (at == end) return;
    while (at != end)
    {
        const auto press = p.presses[at++ % p.presses.size()];
        if (press.generation == p.generation.load (std::memory_order_acquire))
            p.engine.press (press.id);
    }
    p.taken.store (end, std::memory_order_release);
}

// The octaves a step knob at full turn is worth now: the steps' text depends on Seq Oct.
float octavesNow (const Plugin& p) { return stepOctaves (p.values[paramIndex (ParamId::seqOct)].load (std::memory_order_relaxed)); }

// Seq Oct moved (on any thread): the host should read the steps' text again, from the main thread.
void textMoved (Plugin& p)
{
    p.textChanged.store (true, std::memory_order_release);
#ifdef NECRONOMICON_SP16
    if (p.host && p.host->request_callback) p.host->request_callback (p.host);
#else
    p.host->request_callback (p.host);
#endif
}

#ifdef NECRONOMICON_SP16
void sendScreenEdits (Plugin& p, const clap_input_events* in, const clap_output_events* out)
{
    p.edits.send (p.host, in, out,
                  [&] (uint32_t id, float value) {
                      const int index = paramIndex (id);
                      if (index < 0) return;
                      p.values[index].store (value, std::memory_order_relaxed);
                      p.applied[index] = value;
                      p.engine.set (id, value);
                  },
                  [&] (uint32_t id) {
                      const int index = paramIndex (id);
                      if (index < 0) return;
                      if (p.values[index].load (std::memory_order_relaxed) != p.applied[index])
                      {
                          p.values[index].store (p.applied[index], std::memory_order_relaxed);
                          p.movedBits |= uint64_t (1) << index;
                      }
                  });
}

#endif

// The values the main thread wrote, to the engine: looked through only when it wrote some. A page's edit or a flush is
// only its values; a state or preset loaded (`loaded`) also drops what a released note left (Engine::loaded).
void syncMainChanged (Plugin& p)
{
#ifdef NECRONOMICON_SP16
    // Avoid an exclusive write in every idle callback. The exchange below
    // still acquires all values published before a pending change.
    if (! p.mainChanged.load (std::memory_order_relaxed)) return;
#endif
    if (! p.mainChanged.exchange (false, std::memory_order_acquire))
        return;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const float v = p.values[i].load (std::memory_order_relaxed);
        if (v != p.applied[i] && paramTable[i].kind != Kind::button)
            p.applied[i] = v, p.engine.set (paramTable[i].id, v);
    }
    if (p.loaded.exchange (false, std::memory_order_relaxed))
        p.engine.loaded();
}

// Parameters --------------------------------------------------------------------------------------------------

uint32_t paramsCount (const clap_plugin*) { return paramCount; }

bool paramsInfo (const clap_plugin*, uint32_t index, clap_param_info* info)
{
    if (index >= paramCount)
        return false;
    const auto& p = paramTable[index];
    *info = {};
    info->id = p.id;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p.kind != Kind::continuous ? (uint32_t) CLAP_PARAM_IS_STEPPED : 0u)
                | (p.kind == Kind::choice || p.kind == Kind::button ? (uint32_t) CLAP_PARAM_IS_ENUM : 0u);
    std::snprintf (info->name, sizeof (info->name), "%s", p.name);
    std::snprintf (info->module, sizeof (info->module), "%s", p.module);
    info->min_value = p.min;
    info->max_value = p.max;
    info->default_value = p.def;
    return true;
}

bool paramsValue (const clap_plugin* plugin, clap_id id, double* value)
{
    const int index = paramIndex (id);
    if (index < 0 || value == nullptr)
        return false;
    *value = of (plugin).values[index].load (std::memory_order_relaxed);
    return true;
}

bool paramsToText (const clap_plugin* plugin, clap_id id, double value, char* text, uint32_t size)
{
    const int index = paramIndex (id);
    if (index < 0 || size == 0 || text == nullptr)
        return false;
    formatParam (paramTable[index], (float) value, text, size, octavesNow (of (plugin)));
    return true;
}

bool paramsFromText (const clap_plugin* plugin, clap_id id, const char* text, double* value)
{
    const int index = paramIndex (id);
    if (index < 0 || text == nullptr || value == nullptr)
        return false;
    float v = 0.0f;
    if (! parseParam (paramTable[index], text, v, octavesNow (of (plugin))))
        return false;
    *value = v;
    return true;
}

// One event: parameter values go to the engine at once; notes move the pitch and gate the EGs, or play a step (notes
// 36-51 while Run is on: Engine::noteOn). A button's release is sent back stamped no later than `lastFrame` (an event
// stamped past the block is applied at its end).
void handle (Plugin& p, const clap_event_header* e, const clap_output_events* out, uint32_t lastFrame)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    switch (e->type)
    {
        case CLAP_EVENT_PARAM_VALUE:
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index < 0)
                break;
            const auto& info = paramTable[index];
            const float value = clampParam (info, (float) v->value);
            if (info.kind == Kind::button)
            {
                // A press acts once; the button then reports itself released.
                if (value >= 0.5f)
                {
                    p.engine.press (info.id);
                    reportRelease (p, index, std::min (e->time, lastFrame), out);
                }
                p.values[index].store (0.0f, std::memory_order_relaxed);
                p.applied[index] = 0.0f;
                break;
            }
            p.valuesMoved |= value != p.applied[index];
#ifdef NECRONOMICON_SP16
            if (value != p.applied[index]) p.movedBits |= uint64_t (1) << index;
#endif
            if (info.id == ParamId::seqOct && value != p.applied[index])
                textMoved (p);
            p.values[index].store (value, std::memory_order_relaxed);
            p.applied[index] = value;
            p.engine.set (info.id, value);
            break;
        }
        case CLAP_EVENT_NOTE_ON:
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE:
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
#ifdef NECRONOMICON_SP16
            if (n->port_index > 0 || n->channel > 15 || n->key >= 128) break;
            const bool all = n->key < 0 && n->note_id < 0 && n->channel < 0;
            if (e->type == CLAP_EVENT_NOTE_ON)
            {
                if (n->key >= 0 && n->channel >= 0) p.engine.noteOn (n->key, n->note_id, n->channel);
            }
            else if (e->type == CLAP_EVENT_NOTE_CHOKE)
            {
                if (all) p.engine.panic();
                else p.engine.choke (n->key, n->note_id, n->channel);
            }
            else if (all) p.engine.allNotesOff();
            else p.engine.noteOff (n->key, n->note_id, n->channel);
#else
            if (e->type == CLAP_EVENT_NOTE_CHOKE && n->key < 0) // a wildcard choke: every sound off
                p.engine.panic();
            else if (e->type == CLAP_EVENT_NOTE_OFF && n->key < 0) // key -1: every note off
                p.engine.allNotesOff();
            else if (n->key >= 0 && n->key < 128)
            {
                if (e->type == CLAP_EVENT_NOTE_ON)
                    p.engine.noteOn (n->key);
                else if (e->type == CLAP_EVENT_NOTE_CHOKE)
                    p.engine.choke (n->key);
                else
                    p.engine.noteOff (n->key);
            }
#endif
            break;
        }
        case CLAP_EVENT_MIDI:
        {
            const auto* m = reinterpret_cast<const clap_event_midi*> (e);
            const int status = m->data[0] & 0xf0, key = m->data[1] & 0x7f;
#ifdef NECRONOMICON_SP16
            if (m->port_index != 0) break;
            const int channel = m->data[0] & 15;
            if (status == 0x90 && (m->data[2] & 0x7f) > 0)
                p.engine.noteOn (key, -1, channel);
            else if (status == 0x80 || status == 0x90)
                p.engine.noteOff (key, -1, channel);
            // DriftOS sends a single wildcard on Stop, even if the input
            // keyboard used more than one MIDI channel (sp16plugins 4.5).
            else if (status == 0xb0 && m->data[2] == 0 && key == 120)
                p.engine.panic();
            else if (status == 0xb0 && m->data[2] == 0 && key == 123)
                p.engine.allNotesOff();
#else
            if (status == 0x90 && (m->data[2] & 0x7f) > 0)
                p.engine.noteOn (key);
            else if (status == 0x80 || status == 0x90)
                p.engine.noteOff (key);
            else if (status == 0xb0 && key == 120) // all sound off
                p.engine.panic();
            else if (status == 0xb0 && key == 123) // all notes off
                p.engine.allNotesOff();
#endif
            break;
        }
        default: break;
    }
}

void paramsFlush (const clap_plugin* plugin, const clap_input_events* in, const clap_output_events* out)
{
    auto& p = of (plugin);
#ifdef NECRONOMICON_SP16
    sendScreenEdits (p, in, out);
#endif
    tellHost (p, in, out);
    const uint32_t count = in ? in->size (in) : 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        // Active, a flush comes on the audio thread in place of a process call: the engine takes it as it would
        // there (buttons too).
        if (p.active)
        {
            if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_PARAM_VALUE)
                handle (p, e, out, 0);
            continue;
        }
        // Not active, the engine is not running: only values are kept. A button's press does nothing, but the button
        // still reports itself released, as it does when active.
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index >= 0 && paramTable[index].kind == Kind::button)
            {
                if (clampParam (paramTable[index], (float) v->value) >= 0.5f)
                    reportRelease (p, index, 0, out);
            }
            else if (index >= 0)
            {
                const float value = clampParam (paramTable[index], (float) v->value);
                if (paramTable[index].id == ParamId::seqOct && value != p.values[index].load (std::memory_order_relaxed))
                    textMoved (p);
                p.valuesMoved = true;
#ifdef NECRONOMICON_SP16
                p.movedBits |= uint64_t (1) << index;
#endif
                p.values[index].store (value, std::memory_order_relaxed);
                p.mainChanged.store (true, std::memory_order_release);
                // The engine takes it now, as it takes a state or preset loaded while inactive: the next activation
                // starts from it (smoothing, dividers and gate settled) instead of easing to it from the old value,
                // so values set before activation sound as the same values loaded from a state (both editions since
                // 0.3.2; hdslaveOS never calls this flush).
                p.applied[index] = value, p.engine.set (paramTable[index].id, value);
            }
        }
    }
    publishScreen (p);
}

const clap_plugin_params paramsExtension { paramsCount, paramsInfo, paramsValue, paramsToText, paramsFromText, paramsFlush };

// State: "NECR", a version, the number of values, then (id, value) pairs; unknown ids are skipped, missing ones keep
// their defaults, so a state saved by another version still loads.
constexpr char stateTag[4] = { 'N', 'E', 'C', 'R' };
constexpr uint32_t stateVersion = 1;
struct StatePair { uint32_t id; float value; };
static_assert (sizeof (StatePair) == 8, "a saved (id, value) pair is 8 bytes");

bool writeAll (const clap_ostream* s, const void* data, uint64_t size)
{
    const auto* at = static_cast<const uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->write (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

bool readAll (const clap_istream* s, void* data, uint64_t size)
{
    auto* at = static_cast<uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->read (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

// Every value at once, from the main thread (a state or a preset loaded).
void setAll (Plugin& p, const float* values)
{
#ifdef NECRONOMICON_SP16
    // The load takes the place of a drag: its values not yet sent are dropped, then its gesture ends (ending it asks
    // for a flush, which must not send them, and wakes the host only after publishing values/mainChanged).
    p.edits.generation.fetch_add (1, std::memory_order_release);
    const bool wake = p.edits.open;
    finishEdit (p, false, false);
    p.editor.recall();
#endif
    p.generation.fetch_add (1, std::memory_order_release);
    p.outgoing.fetch_and (buttonBits, std::memory_order_acq_rel); // the page's edits give way; a release still waits
    for (uint32_t i = 0; i < paramCount; ++i)
        p.values[i].store (values[i], std::memory_order_relaxed);
    p.loaded.store (true, std::memory_order_relaxed);
    p.mainChanged.store (true, std::memory_order_release);
    if (! p.active) // not processing: the engine takes them now; otherwise at the next block
        for (uint32_t i = 0; i < paramCount; ++i)
            p.applied[i] = values[i], p.engine.set (paramTable[i].id, values[i]);
#ifdef NECRONOMICON_SP16
    if (wake) wakeEditor (p);
#endif
    repaint (p);
}

bool stateSave (const clap_plugin* plugin, const clap_ostream* stream)
{
    auto& p = of (plugin);
    const uint32_t header[2] = { stateVersion, paramCount };
    if (! writeAll (stream, stateTag, 4) || ! writeAll (stream, header, sizeof (header)))
        return false;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const StatePair pair { paramTable[i].id, p.values[i].load (std::memory_order_relaxed) };
        if (! writeAll (stream, &pair, sizeof (pair)))
            return false;
    }
    return true;
}

bool stateLoad (const clap_plugin* plugin, const clap_istream* stream)
{
    auto& p = of (plugin);
    char tag[4] = {};
    uint32_t header[2] = {};
    if (! readAll (stream, tag, 4) || std::memcmp (tag, stateTag, 4) != 0 || ! readAll (stream, header, sizeof (header))
        || header[0] == 0 || header[0] > stateVersion || header[1] > 4096)
        return false;
    float loaded[paramCount];
    for (uint32_t i = 0; i < paramCount; ++i)
        loaded[i] = paramTable[i].def;
    for (uint32_t i = 0; i < header[1]; ++i)
    {
        StatePair pair {};
        if (! readAll (stream, &pair, sizeof (pair)))
            return false;
        const int index = paramIndex (pair.id);
        if (index >= 0 && paramTable[index].kind != Kind::button)
            loaded[index] = clampParam (paramTable[index], pair.value);
    }
    const int octIndex = paramIndex (ParamId::seqOct);
    if (loaded[octIndex] != p.values[octIndex].load (std::memory_order_relaxed))
        textMoved (p); // the steps' text reads otherwise now
    setAll (p, loaded);
    return true;
}

const clap_plugin_state stateExtension { stateSave, stateLoad };

// Presets (presets.h): inside the plug-in, listed by the preset-discovery factory below and loaded by their key.
// A preset sets every value, as a state does; then the host is told the values (and the steps' text) moved.
bool presetFromLocation (const clap_plugin* plugin, uint32_t kind, const char*, const char* key)
{
    auto& p = of (plugin);
    const Preset* preset = kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN ? findPreset (key) : nullptr;
    const auto* hostPresets = static_cast<const clap_host_preset_load*> (p.host->get_extension (p.host, CLAP_EXT_PRESET_LOAD));
    if (preset == nullptr)
    {
        if (hostPresets != nullptr && hostPresets->on_error != nullptr)
            hostPresets->on_error (p.host, kind, nullptr, key, 0, "no such preset");
        return false;
    }
    float values[paramCount];
    presetValuesOf (*preset, values);
    setAll (p, values);
    if (const auto* hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
        if (hostParams->rescan != nullptr)
            hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
    if (hostPresets != nullptr && hostPresets->loaded != nullptr)
        hostPresets->loaded (p.host, kind, nullptr, key);
    return true;
}

const clap_plugin_preset_load presetExtension { presetFromLocation };

// Ports: no audio in, one stereo out (the same signal both sides: Melodee plays a mono port on the left only), one
// note input for playing it from a keyboard or pads.
uint32_t audioCount (const clap_plugin*, bool input) { return input ? 0 : 1; }
bool audioGet (const clap_plugin*, uint32_t index, bool input, clap_audio_port_info* info)
{
    if (input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    std::snprintf (info->name, sizeof (info->name), "Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports audioExtension { audioCount, audioGet };

uint32_t noteCount (const clap_plugin*, bool input) { return input ? 1 : 0; }
bool noteGet (const clap_plugin*, uint32_t index, bool input, clap_note_port_info* info)
{
    if (! input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf (info->name, sizeof (info->name), "Notes");
    return true;
}
const clap_plugin_note_ports noteExtension { noteCount, noteGet };

// The plug-in -------------------------------------------------------------------------------------------------

bool pluginInit (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        p.values[i].store (paramTable[i].def, std::memory_order_relaxed);
        p.applied[i] = paramTable[i].def;
        p.engine.set (paramTable[i].id, paramTable[i].def);
    }
    (void) padsJson();
#ifdef NECRONOMICON_SP16
    initEditor (p);
#else
    p.hostScreen = static_cast<const melodee_screen_host_t*> (p.host->get_extension (p.host, MELODEE_SCREEN_CLAP_HOST));
#endif
    p.hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS));
    return true;
}

void pluginDestroy (const clap_plugin* plugin)
{
    auto* p = &of (plugin);
#ifdef NECRONOMICON_SP16
    if (p->timer != CLAP_INVALID_ID && p->timers && p->timers->unregister_timer) // a host that never closed the page
        p->timers->unregister_timer (p->host, p->timer);
#endif
    p->~Plugin();
    ::operator delete (p, std::align_val_t (64));
}

bool pluginActivate (const clap_plugin* plugin, double rate, uint32_t, uint32_t maxFrames)
{
    if (! (rate > 0.0) || ! std::isfinite (rate))
        return false;
    auto& p = of (plugin);
    p.generation.fetch_add (1, std::memory_order_release); // a press queued before deactivation stays there
#ifdef NECRONOMICON_SP16
    syncMainChanged (p);
#endif
    p.engine.prepare (rate, maxFrames);
    publishScreen (p);
    p.active = true;
    return true;
}

void pluginDeactivate (const clap_plugin* plugin)
{
    auto& p = of (plugin);
#ifdef NECRONOMICON_SP16
    // Screen values queued before deactivation must not land over a host value flushed while inactive:
    // void them like a load does (gesture brackets still send, so the host's gesture still closes).
    p.edits.generation.fetch_add (1, std::memory_order_release);
    // The audio thread might never have taken the final drag. Resync the
    // latest values on activation, including any subsequent inactive writes.
    p.mainChanged.store (true, std::memory_order_release);
    // No resend: tellHost is also the buttons' release path, and deactivate must not invent reports the
    // host never refused (testInactiveButtonRelease counts them exactly). The host already holds the
    // flushed value; dropping the stale page value is enough for the copies to agree.
#endif
    p.active = false;
}
bool pluginStart (const clap_plugin*) { return true; }
void pluginStop (const clap_plugin*) {}
void pluginReset (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    p.generation.fetch_add (1, std::memory_order_release); // a reset voids presses queued before it, as a load does
#ifdef NECRONOMICON_SP16
    syncMainChanged (p);
#endif
    p.engine.reset();
    publishScreen (p);
}

// Denormals: flush them to zero for the block (the filter and envelopes decay into them), as the FPU had it after.
struct FlushDenormals
{
#if defined(__arm__) && defined(NECRONOMICON_SP16)
    // The SP-16's VFP: flush to zero and round to nearest for the block, the caller's FPSCR back after it, so the
    // output does not depend on how the host left them (a test under qemu-arm included).
    uint32_t saved;
    FlushDenormals()
    {
        asm volatile ("vmrs %0, fpscr" : "=r"(saved) :: "memory");
        asm volatile ("vmsr fpscr, %0" ::"r"((saved | (1u << 24)) & ~(3u << 22)) : "memory");
    }
    ~FlushDenormals() { asm volatile ("vmsr fpscr, %0" ::"r"(saved) : "memory"); }
#elif defined(__aarch64__)
    uint64_t saved;
    FlushDenormals() { asm volatile ("mrs %0, fpcr" : "=r"(saved)); asm volatile ("msr fpcr, %0" ::"r"(saved | (1ull << 24))); }
    ~FlushDenormals() { asm volatile ("msr fpcr, %0" ::"r"(saved)); }
#elif defined(__SSE__)
    unsigned saved;
    FlushDenormals() { saved = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr (saved | 0x8040); }
    ~FlushDenormals() { __builtin_ia32_ldmxcsr (saved); }
#endif
};

int wheelColorStep (const clap_event_transport& t, double beat)
{
    if (! std::isfinite (beat))
        return 0;
    const bool metered = (t.flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) && t.tsig_num && t.tsig_denom;
    const double barLength = metered ? 4.0 * t.tsig_num / t.tsig_denom : 4.0;
    double bars = beat / barLength;
    if (metered && (t.flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE))
        bars = t.bar_number + (beat - double (t.bar_start) / CLAP_BEATTIME_FACTOR) / barLength;
    const double turns = bars / 4.0;
    return int (std::lround ((turns - std::floor (turns)) * colorCycleSteps)) % colorCycleSteps;
}

clap_process_status pluginProcess (const clap_plugin* plugin, const clap_process* process)
{
    auto& p = of (plugin);
#ifdef NECRONOMICON_SP16
    if (! process || process->audio_outputs_count < 1 || ! process->audio_outputs
        || process->audio_outputs[0].channel_count < 1 || ! process->audio_outputs[0].data32
        || ! process->audio_outputs[0].data32[0])
        return CLAP_PROCESS_ERROR;
    process->audio_outputs[0].constant_mask = 0;
    const uint32_t frames = process->frames_count;
    FlushDenormals flush;
    sendScreenEdits (p, process->in_events, process->out_events);
#else
    FlushDenormals flush;
    const uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || process->audio_outputs[0].channel_count < 1)
        return CLAP_PROCESS_ERROR;
#endif
    float* left = process->audio_outputs[0].data32[0];
    float* right = process->audio_outputs[0].channel_count > 1 ? process->audio_outputs[0].data32[1] : nullptr;

    syncMainChanged (p); // a state or preset loaded while playing, the page's edits

    tellHost (p, process->in_events, process->out_events);

    // Events at the block's first frame come first, the transport after them: a setting the host sends with Play is
    // in place for what Play does (the sequencers lined up by the song's place, the first clock).
    const auto* in = process->in_events;
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    uint32_t next = 0;
    const uint32_t lastFrame = frames > 0 ? frames - 1 : 0;
    for (; next < count && in->get (in, next)->time == 0; ++next)
        handle (p, in->get (in, next), process->out_events, lastFrame);
    // The page's presses count as the host's buttons at the first frame do: before the transport.
    takePresses (p);

    // The host's transport. Without a song position (Melodee always sends one), the sequencers count their own from
    // Play, so the first clock is the one Play lands on.
    if (const auto* t = process->transport)
    {
        const bool playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        const bool placed = (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0;
        const double bpm = (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && t->tempo > 0.0 ? std::clamp (t->tempo, 1.0, 1000.0) : 120.0;
        const double beats = placed ? (double) t->song_pos_beats / (double) CLAP_BEATTIME_FACTOR : p.engine.ownPosition();
        p.engine.transport (playing, beats, bpm, frames);
    }
    else
        p.engine.transport (false, 0.0, 120.0, frames);

    uint32_t done = 0;
    while (done < frames)
    {
        // Every event due by now, then sound up to the next one.
        while (next < count)
        {
            const auto* e = in->get (in, next);
            if (e->time > done)
                break;
            handle (p, e, process->out_events, lastFrame);
            ++next;
        }
        uint32_t until = frames;
        if (next < count)
            until = std::min<uint32_t> (frames, std::max<uint32_t> (in->get (in, next)->time, done + 1));
        p.engine.render (left + done, right ? right + done : nullptr, until - done);
        done = until;
    }
    for (; next < count; ++next) // events stamped past the block (a host's mistake): applied at its end
        handle (p, in->get (in, next), process->out_events, lastFrame);
    bool colorsMoved = false;
#ifdef NECRONOMICON_SP16
    if (p.visible.load (std::memory_order_acquire) && process->transport && (process->transport->flags & CLAP_TRANSPORT_IS_PLAYING))
    {
        bool anyUnrouted = false;
        for (int g = 0; g < 4 && ! anyUnrouted; ++g)
            anyUnrouted = p.applied[paramIndex (sp16::rhythmId (g, 1))] < 0.5f && p.applied[paramIndex (sp16::rhythmId (g, 2))] < 0.5f;
        if (anyUnrouted)
        {
            const int step = wheelColorStep (*process->transport, p.engine.ownPosition());
            colorsMoved = step != p.colorStep.load (std::memory_order_relaxed);
            if (colorsMoved) p.colorStep.store (step, std::memory_order_relaxed);
        }
    }
#else
    if (p.hostScreen && process->transport && (process->transport->flags & CLAP_TRANSPORT_IS_PLAYING))
    {
        const int step = wheelColorStep (*process->transport, p.engine.ownPosition());
        colorsMoved = step != p.colorStep.load (std::memory_order_relaxed);
        if (colorsMoved) p.colorStep.store (step, std::memory_order_relaxed);
    }
#endif
    publishScreen (p, colorsMoved);
    // Never "sleep": the sequencers must hear the next Play, which is no event. (Melodee puts an idle instrument to
    // sleep itself, and the engine skips its own work while the VCA is closed.)
    return CLAP_PROCESS_CONTINUE;
}

#ifndef NECRONOMICON_SP16
bool screenDraw (const void* plugin, const melodee_screen_frame_t* c)
{
    if (!plugin || !c || !c->pixels || c->area != MELODEE_SCREEN_PAGE || c->width != hdui::width || c->height != hdui::height || c->stride < c->width || c->stride > INT32_MAX)
        return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    const bool drew = p.screen.paint (*c, p.values, p.position.load (std::memory_order_acquire),
                                      p.colorStep.load (std::memory_order_relaxed));
    bool busy = p.screenTouched || c->redraw_all != 0 || c->playing != 0;
    for (int k = 0; k < 3; ++k)
        if (c->pots[k] != p.shownPots[k]) p.shownPots[k] = c->pots[k], busy = true;
    p.screenTouched = false;
    if (busy) p.screenBusyMs = c->time_ms;
    const bool recent = c->time_ms < p.screenBusyMs || c->time_ms - p.screenBusyMs < screenRestMs;
    if (c->playing || p.screen.flashing() || (p.screen.needsAnimation() && recent)) repaint (p);
    return drew;
}

bool screenInput (const void* plugin, const melodee_screen_input_t* e)
{
    if (!plugin || !e) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    p.screenTouched = true; // the page animates again from its next paint
    ScreenEdit edit;
    if (!p.screen.input (*e, p.values, edit)) return false;
    if (edit.id != hdui::noParam)
    {
        if (edit.press)
        {
            const uint32_t at = p.written.load (std::memory_order_relaxed);
            if (at - p.taken.load (std::memory_order_acquire) >= p.presses.size()) return false;
            p.presses[at % p.presses.size()] = { edit.id, p.generation.load (std::memory_order_relaxed) };
            p.written.store (at + 1, std::memory_order_release);
        }
        else
        {
            const int i = paramIndex (edit.id);
            p.values[i].store (edit.value, std::memory_order_relaxed);
            p.mainChanged.store (true, std::memory_order_release);
            p.outgoing.fetch_or (uint64_t (1) << i, std::memory_order_release);
            if (edit.id == ParamId::seqOct) textMoved (p);
            if (p.hostParams && p.hostParams->rescan) p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
            if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
        }
        if (p.host->request_process) p.host->request_process (p.host);
    }
    repaint (p, edit.id != hdui::noParam ? MELODEE_SCREEN_RUN : 0);
    return true;
}

void screenControls (const void* plugin, uint32_t ids[3])
{
    if (!plugin || !ids) return;
    of (static_cast<const clap_plugin*> (plugin)).screen.knobs (ids);
}
const melodee_screen_t screenExtension { screenDraw, screenInput, screenControls };
#endif

const void* pluginExtension (const clap_plugin*, const char* id)
{
#ifdef NECRONOMICON_SP16
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN) == 0) return &screen2;
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN_V1) == 0) return &screen1;
    if (std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS) == 0 || std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0) return &remoteControls;
    if (std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0) return &timerSupport;
#else
    if (std::strcmp (id, MELODEE_SCREEN_CLAP) == 0) return &screenExtension;
#endif
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &paramsExtension;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &stateExtension;
    if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioExtension;
    if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0) return &noteExtension;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &presetExtension;
    return nullptr;
}

// On the main thread, when asked: Seq Oct moved, so the steps' text (semitones at its range) reads otherwise.
void pluginMainThread (const clap_plugin* plugin)
{
    auto& p = of (plugin);
#ifdef NECRONOMICON_SP16
    // The page's edits the host refused wait for another flush or block.
    if (p.edits.read.load (std::memory_order_acquire) != p.edits.written.load (std::memory_order_relaxed)) wakeEditor (p);
#endif
    if (! p.textChanged.exchange (false, std::memory_order_acquire))
        return;
    if (const auto* hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
        if (hostParams->rescan != nullptr)
            hostParams->rescan (p.host, CLAP_PARAM_RESCAN_TEXT);
}

// Factory -----------------------------------------------------------------------------------------------------

uint32_t factoryCount (const clap_plugin_factory*) { return 1; }
const clap_plugin_descriptor* factoryDescriptor (const clap_plugin_factory*, uint32_t index) { return index == 0 ? &descriptor : nullptr; }

const clap_plugin* factoryCreate (const clap_plugin_factory*, const clap_host* host, const char* id)
{
    if (! clap_version_is_compatible (host->clap_version) || std::strcmp (id, descriptor.id) != 0)
        return nullptr;
    void* memory = ::operator new (sizeof (Plugin), std::align_val_t (64), std::nothrow);
    if (memory == nullptr)
        return nullptr;
    auto* p = new (memory) Plugin();
    p->host = host;
    p->clap = { &descriptor, p, pluginInit, pluginDestroy, pluginActivate, pluginDeactivate, pluginStart, pluginStop,
                pluginReset, pluginProcess, pluginExtension, pluginMainThread };
    return &p->clap;
}

const clap_plugin_factory factory { factoryCount, factoryDescriptor, factoryCreate };

// Preset discovery: one provider, one location inside the plug-in, the presets of presets.h. Nothing to allocate:
// the provider is a constant.
const clap_preset_discovery_provider_descriptor presetProviderDescriptor { CLAP_VERSION, "com.hdslave.necronomicon.presets",
                                                                           "hdslave Necronomicon presets", "hdslave" };

bool providerInit (const clap_preset_discovery_provider* provider)
{
    const auto* indexer = static_cast<const clap_preset_discovery_indexer*> (provider->provider_data);
    const clap_preset_discovery_location location { CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory",
                                                    CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr };
    return indexer->declare_location (indexer, &location);
}

void providerDestroy (const clap_preset_discovery_provider* provider) { delete provider; }

bool providerMetadata (const clap_preset_discovery_provider*, uint32_t kind, const char*, const clap_preset_discovery_metadata_receiver* r)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        return false;
    const clap_universal_plugin_id plugin { "clap", descriptor.id };
    for (const auto& preset : presetTable)
    {
        if (! r->begin_preset (r, preset.name, preset.key))
            break;
        r->add_plugin_id (r, &plugin);
        r->set_flags (r, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
        r->add_creator (r, "hdslave");
    }
    return true;
}

const void* providerExtension (const clap_preset_discovery_provider*, const char*) { return nullptr; }

uint32_t presetFactoryCount (const clap_preset_discovery_factory*) { return 1; }
const clap_preset_discovery_provider_descriptor* presetFactoryDescriptor (const clap_preset_discovery_factory*, uint32_t index)
{
    return index == 0 ? &presetProviderDescriptor : nullptr;
}
const clap_preset_discovery_provider* presetFactoryCreate (const clap_preset_discovery_factory*, const clap_preset_discovery_indexer* indexer,
                                                           const char* id)
{
    if (indexer == nullptr || id == nullptr || std::strcmp (id, presetProviderDescriptor.id) != 0)
        return nullptr;
    // provider_data holds the indexer, which init() declares the location to.
    return new (std::nothrow) clap_preset_discovery_provider { &presetProviderDescriptor, const_cast<clap_preset_discovery_indexer*> (indexer),
                                                               providerInit, providerDestroy, providerMetadata, providerExtension };
}

const clap_preset_discovery_factory presetFactory { presetFactoryCount, presetFactoryDescriptor, presetFactoryCreate };

bool entryInit (const char*) { return true; }
void entryDeinit() {}
const void* entryFactory (const char* id)
{
    if (std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0) return &factory;
    if (std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 || std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
        return &presetFactory;
    return nullptr;
}
} // namespace
} // namespace necronomicon

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry { CLAP_VERSION, necronomicon::entryInit, necronomicon::entryDeinit, necronomicon::entryFactory };
