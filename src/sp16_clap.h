// The SP-16 edition's screen, encoder pages and timer (NECRONOMICON_SP16 only). Included in necronomicon.cpp after
// Plugin. Every call here is on the host's main thread, except askPaint (any thread).
#pragma once

void askPaint (Plugin& p)
{
    if (p.display && p.visible.load (std::memory_order_acquire) && ! p.paintPending.exchange (true, std::memory_order_acq_rel))
        p.display->request_redraw (p.host);
}

void initEditor (Plugin& p)
{
    auto ext = [&] (const char* id) { return p.host->get_extension (p.host, id); };
    const auto* d = static_cast<const sixteen_host_screen_t*> (ext (SIXTEEN_EXT_SCREEN_HOST));
    if (d && d->struct_size >= sizeof (*d) && d->version >= SIXTEEN_SCREEN_VERSION && d->request_redraw)
        p.display = d;
    p.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS));
    if (! p.remote) p.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    p.timers = static_cast<const clap_host_timer_support*> (ext (CLAP_EXT_TIMER_SUPPORT));
    p.hostState = static_cast<const clap_host_state*> (ext (CLAP_EXT_STATE));
}

// The page's edits wait in p.edits: the host takes them at its next flush or block.
void wakeEditor (Plugin& p)
{
    if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
    if (p.active && p.host->request_process) p.host->request_process (p.host);
}

// A value inside the open gesture: when active, the engine takes it on the audio thread as p.edits.send() sends it
// (avoiding races with mainChanged); when inactive, the engine takes it now. A drag keeps two places free for its last
// value and its end.
void editValue (Plugin& p, float value, bool final)
{
    auto& q = p.edits;
    const int i = paramIndex (q.id);
    value = clampParam (paramTable[i], value);
    if (q.last == value || (! final && q.room() <= 2)) return;
    q.last = value;
    if (q.id == ParamId::seqOct) textMoved (p);
    p.values[i].store (value, std::memory_order_relaxed);
    if (! p.active)
    {
        p.applied[i] = value;
        p.engine.set (q.id, value);
    }
    q.push (q.id, CLAP_EVENT_PARAM_VALUE, value);
    q.changed = true;
}

// The finger is off (or the page closed, or a load took over): the gesture ends, and a change marks the state dirty
// (a host saves only a state marked so).
void finishEdit (Plugin& p, bool mark = true, bool wake = true)
{
    auto& ed = p.editor;
    ed.down = false;
    ed.held = sp16::none;
    ed.direction = 0;
    auto& q = p.edits;
    if (! q.open) return;
    q.push (q.id, CLAP_EVENT_PARAM_GESTURE_END);
    q.open = false;
    if (mark && q.changed && p.hostState && p.hostState->mark_dirty) p.hostState->mark_dirty (p.host);
    q.changed = false;
    if (wake) wakeEditor (p);
}

void suggest (Plugin& p)
{
    p.visibleBits.store (p.editor.visibleMask(), std::memory_order_relaxed);
    if (p.remote && p.remote->suggest_page) p.remote->suggest_page (p.host, sp16::pageId (p.editor.page));
}

void selectPage (Plugin& p, int page)
{
    if (page == p.editor.page) return;
    p.editor.select (page);
    suggest (p);
}

// A button acts as the MPC page's press does: in the next block, before the transport, with nothing sent to the host.
bool queuePress (Plugin& p, uint32_t id)
{
    const uint32_t at = p.written.load (std::memory_order_relaxed);
    if (at - p.taken.load (std::memory_order_acquire) >= p.presses.size()) return false;
    p.presses[at % p.presses.size()] = { id, p.generation.load (std::memory_order_relaxed) };
    p.written.store (at + 1, std::memory_order_release);
    if (p.host->request_process) p.host->request_process (p.host);
    return true;
}

Plugin& instance (const void* raw) { return of (static_cast<const clap_plugin*> (raw)); }

const clap_plugin_remote_controls remoteControls {
    [] (const clap_plugin*) -> uint32_t { return uint32_t (sp16::pageCount); },
    [] (const clap_plugin*, uint32_t index, clap_remote_controls_page* page) {
        if (! page || index >= uint32_t (sp16::pageCount)) return false;
        const auto& layout = sp16::pages[index];
        *page = {};
        page->page_id = sp16::pageId (int (index));
        std::snprintf (page->page_name, sizeof page->page_name, "%s", layout.title);
        std::snprintf (page->section_name, sizeof page->section_name, "%s", layout.section);
        for (int k = 0; k < 6; ++k) page->param_ids[k] = layout.ids[size_t (k)];
        page->param_ids[6] = page->param_ids[7] = CLAP_INVALID_ID;
        return true;
    }
};

// A clock's flare shrinks one step a tick, each a new picture; the timer asks for nothing once it is out. Without
// timers there is no flare, and a render changes nothing by itself.
const clap_plugin_timer_support timerSupport {
    [] (const clap_plugin* plugin, clap_id id) {
        auto& p = of (plugin);
        if (id != p.timer || ! p.editor.moving()) return;
        --p.editor.flash;
        askPaint (p);
    }
};

void closeScreen (const void* raw)
{
    if (raw == nullptr) return;
    auto& p = instance (raw);
    p.visible.store (false, std::memory_order_release);
    finishEdit (p);
    if (p.timer != CLAP_INVALID_ID && p.timers && p.timers->unregister_timer) p.timers->unregister_timer (p.host, p.timer);
    p.timer = CLAP_INVALID_ID;
    p.editor.close();
}

void openScreen (const void* raw, uint16_t w, uint16_t h)
{
    if (raw == nullptr) return;
    auto& p = instance (raw);
    if (p.visible.load (std::memory_order_acquire)) closeScreen (raw);
    p.editor.open (w, h, p.position.load (std::memory_order_acquire));
    if (p.display && p.timers && p.timers->register_timer && p.timers->unregister_timer
        && ! p.timers->register_timer (p.host, 40, &p.timer))
        p.timer = CLAP_INVALID_ID;
    p.editor.animate = p.timer != CLAP_INVALID_ID;
    p.paintPending.store (false, std::memory_order_release);
    p.visibleBits.store (p.editor.visibleMask(), std::memory_order_relaxed);
    p.visible.store (true, std::memory_order_release);
    suggest (p);
}

uint32_t renderScreen (const void* raw, const sixteen_screen_surface_t* s, bool force, sixteen_screen_rect_t* rects, uint32_t maxRects)
{
    if (raw == nullptr || ! s || s->struct_size < sizeof (*s) || s->version < SIXTEEN_SCREEN_VERSION || ! s->pixels || ! rects || ! maxRects
        || s->stride < s->width || s->width < 1 || s->height < 1)
        return 0;
    auto& p = instance (raw);
    auto& ed = p.editor;
    if (s->width != ed.w || s->height != ed.h) ed.open (s->width, s->height, p.position.load (std::memory_order_acquire)), force = true;
    p.paintPending.exchange (false, std::memory_order_acq_rel);
    return ed.render (*s, force, rects, maxRects, p.values, p.position.load (std::memory_order_acquire),
                      p.colorStep.load (std::memory_order_relaxed));
}

bool turn (const void* raw, int32_t delta)
{
    if (raw == nullptr || ! delta) return false;
    auto& p = instance (raw);
    finishEdit (p);
    selectPage (p, int (((p.editor.page + (delta % sp16::pageCount)) % sp16::pageCount + sp16::pageCount) % sp16::pageCount));
    return true;
}

// The selector's push is the panel's Trigger: both EGs, to hear the patch.
bool pushSelector (const void* raw) { return raw != nullptr && queuePress (instance (raw), ParamId::trigger); }

bool touch (const void* raw, int32_t phase, int32_t sx, int32_t sy)
{
    if (raw == nullptr) return false;
    auto& p = instance (raw);
    auto& ed = p.editor;
    if (! ed.w || ! ed.h || phase < SIXTEEN_TOUCH_DOWN || phase > SIXTEEN_TOUCH_UP) return false;
    const int x = std::clamp<int> (sx, 0, ed.w - 1) * sp16::width / ed.w;
    const int y = std::clamp<int> (sy, 0, ed.h - 1) * sp16::height / ed.h;
    const bool up = phase == SIXTEEN_TOUCH_UP;
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        const uint32_t wasHeld = ed.held;
        finishEdit (p);
        sp16::Zone zones[sp16::maxZones];
        const int count = sp16::zones (ed.page, zones);
        const sp16::Zone* at = nullptr;
        for (int i = 0; i < count && ! at; ++i)
            if (zones[i].r.contains (x, y)) at = &zones[i];
        if (! at)
        {
            if (wasHeld != sp16::none) askPaint (p);
            return false;
        }
        const sp16::Zone zone = *at;
        if (zone.page >= 0) selectPage (p, zone.page);
        if (zone.kind == sp16::ZoneKind::tab) selectPage (p, ed.remembered[zone.index]);
        if (zone.kind == sp16::ZoneKind::bank) selectPage (p, zone.index);
        if (zone.kind != sp16::ZoneKind::param) return true;
        // The control keeps the finger until it lifts, wherever it goes.
        ed.down = true;
        ed.held = zone.id;
        ed.originX = x;
        ed.originY = y;
        ed.direction = 0;
        return true;
    }
    if (! ed.down) return false;
    const auto& info = paramTable[paramIndex (ed.held)];
    if (info.kind == Kind::button)
    {
        if (up)
        {
            queuePress (p, ed.held);
            finishEdit (p);
        }
        return true;
    }
    // A drag past the dead zone picks its axis and opens the gesture: up or right raises the value, 128 pixels a
    // whole turn, a step of a choice or a whole number each 12 pixels. A tap steps a choice round.
    const int dx = x - ed.originX, dy = ed.originY - y;
    if (! ed.direction && std::max (std::abs (dx), std::abs (dy)) > 6 && p.edits.begin (p.values, ed.held))
    {
        ed.direction = std::abs (dy) >= std::abs (dx) ? 2 : 1;
        ed.from = p.edits.last;
    }
    if (ed.direction)
    {
        const int distance = ed.direction == 2 ? dy : dx;
        editValue (p, info.kind == Kind::continuous ? ed.from + float (distance) * (info.max - info.min) / 128.0f
                                                    : ed.from + float (distance / 12), up);
    }
    else if (up && info.kind == Kind::choice && p.edits.begin (p.values, ed.held))
        editValue (p, p.edits.last >= info.max ? info.min : p.edits.last + 1.0f, true);
    if (up) finishEdit (p);
    else if (p.edits.open) wakeEditor (p);
    return true;
}

const sixteen_plugin_screen_t screen2 {
    sizeof (sixteen_plugin_screen_t), SIXTEEN_SCREEN_VERSION,
    [] (const void*, uint16_t* w, uint16_t* h) {
        if (! w || ! h) return false;
        *w = sp16::width;
        *h = sp16::height;
        return true;
    },
    openScreen, closeScreen, renderScreen, touch, turn, pushSelector
};

const sixteen_plugin_screen_v1_t screen1 {
    [] (const void* raw) { openScreen (raw, sp16::width, sp16::height); },
    closeScreen,
    [] (const void* raw, const sixteen_screen_surface_v1_t* s, bool force) {
        if (! s) return false;
        sixteen_screen_surface_t v2 { sizeof v2, SIXTEEN_SCREEN_VERSION, s->pixels, s->width, s->height, s->stride, 0, s->now_ms };
        sixteen_screen_rect_t rect {};
        return renderScreen (raw, &v2, force, &rect, 1) > 0;
    },
    touch, turn, pushSelector,
    [] (const void* raw, uint32_t* knobs, char* title) {
        if (raw == nullptr || ! knobs || ! title) return false;
        const auto& page = sp16::pages[instance (raw).editor.page];
        for (int k = 0; k < 6; ++k) knobs[k] = page.ids[size_t (k)];
        std::snprintf (title, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE, "%s", page.title);
        return true;
    }
};
