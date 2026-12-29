// The SP-16 edition's page plan (NECRONOMICON_SP16; tests/sp16.cpp reads it too): the encoder pages, which the
// touch page, CLAP remote controls and the six-knob bank of the older screen API all share, and where each control
// sits on the 780 x 285 canvas.
#pragma once

#include "params.h"
#include "ui/sp16_canvas.h"

#include <array>
#include <cstdint>

namespace necronomicon::sp16
{
namespace I = ParamId;
constexpr int width = 780, height = 285;
constexpr uint32_t none = 0xffffffffu; // CLAP_INVALID_ID

// Six controls a page: the encoders K1-K6 and the six cards under the bank strip. Every parameter is on at least
// one page; a few that belong to two places are on both.
struct Page
{
    const char* chip;    // on the bank strip
    const char* title;   // the host's name for the encoder page
    const char* section; // the host's group of pages
    int tab;
    std::array<uint32_t, 6> ids;
};
inline constexpr Page pages[] = {
    { "R1-R2", "Rhythm 1-2", "Rhythm", 0, { I::rhythm1, I::rhythm1Seq1, I::rhythm1Seq2, I::rhythm2, I::rhythm2Seq1, I::rhythm2Seq2 } },
    { "R3-R4", "Rhythm 3-4", "Rhythm", 0, { I::rhythm3, I::rhythm3Seq1, I::rhythm3Seq2, I::rhythm4, I::rhythm4Seq1, I::rhythm4Seq2 } },
    { "CLOCK", "Clock", "Rhythm", 0, { I::clockDiv, I::rhythmLogic, I::run, I::reset, I::next, I::trigger } },
    { "SEQ 1", "Seq 1", "Sequencer", 1, { I::seq1Step1, I::seq1Step2, I::seq1Step3, I::seq1Step4, I::swing, I::humanize } },
    { "SEQ 2", "Seq 2", "Sequencer", 1, { I::seq2Step1, I::seq2Step2, I::seq2Step3, I::seq2Step4, I::swing, I::humanize } },
    { "ROUTE", "Seq Route", "Sequencer", 1, { I::seq1Osc, I::seq1Sub1, I::seq1Sub2, I::seq2Osc, I::seq2Sub1, I::seq2Sub2 } },
    { "VCO 1", "VCO 1", "VCO", 2, { I::vco1Freq, I::vco1Sub1, I::vco1Sub2, I::vco1Level, I::vco1Sub1Level, I::vco1Sub2Level } },
    { "VCO 2", "VCO 2", "VCO", 2, { I::vco2Freq, I::vco2Sub1, I::vco2Sub2, I::vco2Level, I::vco2Sub1Level, I::vco2Sub2Level } },
    { "TUNE", "Tune", "VCO", 2, { I::vco1Wave, I::vco2Wave, I::fineTune, I::quantize, I::seqOct, I::volume } },
    { "MIX", "Mixer", "Mixer", 3, { I::vco1Level, I::vco1Sub1Level, I::vco1Sub2Level, I::vco2Level, I::vco2Sub1Level, I::vco2Sub2Level } },
    { "FILTER", "Filter", "Filter", 4, { I::cutoff, I::resonance, I::vcfEgAmt, I::vcfAttack, I::vcfDecay, I::egMode } },
    { "AMP", "Amp", "Amp", 5, { I::vcaAttack, I::vcaDecay, I::volume, I::egMode, I::accentShape, I::accentDepth } },
};
constexpr int pageCount = int (sizeof (pages) / sizeof (pages[0]));
inline constexpr const char* tabNames[] = { "RHYTHM", "SEQ", "VCO", "MIX", "FILTER", "AMP" };
constexpr int tabCount = int (sizeof (tabNames) / sizeof (tabNames[0]));
constexpr uint32_t pageId (int page) { return 0x100u + uint32_t (page); }
constexpr int firstPage (int tab)
{
    int page = 0;
    while (page < pageCount && pages[page].tab < tab) ++page;
    return page;
}
constexpr int bankCount (int tab) { return firstPage (tab + 1) - firstPage (tab); }

// Each encoder strip names the target above its value. Leave space for K1-K6.
inline constexpr const char* shortNames[] = {
    "VCO 1 pitch", "VCO 1 wave", "V1 sub1 ratio", "V1 sub2 ratio",
    "VCO 2 pitch", "VCO 2 wave", "V2 sub1 ratio", "V2 sub2 ratio",
    "VCO 1 level", "V1 sub 1 vol", "V1 sub 2 vol", "VCO 2 level", "V2 sub 1 vol", "V2 sub 2 vol",
    "Cutoff", "Resonance", "Filter depth", "Filter attack", "Filter decay",
    "Amp attack", "Amp decay", "Envelope", "Volume", "Pitch scale", "Octaves",
    "Seq 1 step 1", "Seq 1 step 2", "Seq 1 step 3", "Seq 1 step 4",
    "Seq 2 step 1", "Seq 2 step 2", "Seq 2 step 3", "Seq 2 step 4",
    "Seq1 to osc", "Seq1 to sub1", "Seq1 to sub2", "Seq2 to osc", "Seq2 to sub1", "Seq2 to sub2",
    "R1 divisor", "R2 divisor", "R3 divisor", "R4 divisor",
    "R1 to Seq 1", "R2 to Seq 1", "R3 to Seq 1", "R4 to Seq 1",
    "R1 to Seq 2", "R2 to Seq 2", "R3 to Seq 2", "R4 to Seq 2",
    "Pulse logic", "Clock rate", "Run", "Reset", "Next step", "Trigger", "Fine tune",
    "Accent map", "Accent amt", "Swing", "Humanize",
};
static_assert (std::size (shortNames) == I::count);

// Plain-language second line while holding a control or turning its encoder.
inline const char* purpose (uint32_t id, bool on)
{
    if (id >= I::rhythm1Seq1 && id <= I::rhythm4Seq2)
        return on ? "This wheel advances the row" : "This wheel has no effect here";
    if (id >= I::rhythm1 && id <= I::rhythm4) return "Clock ticks between pulses";
    if (id >= I::seq1Osc && id <= I::seq2Sub2)
        return on ? "Steps change this pitch" : "Steps leave this pitch alone";
    if (id >= I::seq1Step1 && id <= I::seq2Step4) return "Step pitch in semitones";
    if (id >= I::vco1Level && id <= I::vco2Sub2Level) return "Mix this voice into the output";
    switch (id)
    {
        case I::vco1Freq: case I::vco2Freq: return "Tune the oscillator and its subs";
        case I::vco1Wave: case I::vco2Wave: return "Choose the oscillator shape";
        case I::vco1Sub1: case I::vco1Sub2: case I::vco2Sub1: case I::vco2Sub2: return "Divide the oscillator frequency";
        case I::cutoff: return "Lower to soften the highs";
        case I::resonance: return "Emphasize the cutoff frequency";
        case I::vcfEgAmt: return "Envelope sweep of the cutoff";
        case I::vcfAttack: return "Time for the filter sweep to rise";
        case I::vcfDecay: return "Time for the filter sweep to fall";
        case I::vcaAttack: return "Time to reach peak volume";
        case I::vcaDecay: return "Time for the sound to fade";
        case I::egMode: return "How the envelopes trigger";
        case I::volume: return "Set overall output level";
        case I::quantize: return "Snap step pitches to a scale";
        case I::seqOct: return "Pitch range for both rows";
        case I::rhythmLogic: return on ? "One pulse only per clock tick" : "Any pulse advances the row";
        case I::clockDiv: return "Set the clock for all four wheels";
        case I::run: return "Start or stop the sequencers";
        case I::reset: return "Return both rows to step one";
        case I::next: return "Advance both rows by one step";
        case I::trigger: return "Fire both envelopes";
        case I::accentShape: return "Choose which steps stand out";
        case I::accentDepth: return "Soften the quieter steps";
        case I::swing: return "Delay every other tick";
        case I::humanize: return "Nudge hits early or late";
        case I::fineTune: return "Tune both oscillators in cents";
        default: return "";
    }
}

// The parameters each rhythm generator, VCO and sequencer panel shows (and edits).
constexpr uint32_t rhythmId (int g, int knob) // knob 0: the divisor, 1: to Seq 1, 2: to Seq 2
{
    return (knob == 0 ? I::rhythm1 : knob == 1 ? I::rhythm1Seq1 : I::rhythm1Seq2) + uint32_t (g);
}
constexpr uint32_t vcoId (int v, int column, bool level) // column 0: the VCO, 1 and 2: its subs
{
    return level ? I::vco1Level + uint32_t (3 * v + column)
                 : (column == 0 ? I::vco1Freq : column == 1 ? I::vco1Sub1 : I::vco1Sub2) + uint32_t (4 * v);
}
constexpr uint32_t waveId (int v) { return v ? I::vco2Wave : I::vco1Wave; }
constexpr uint32_t stepId (int s, int n) { return I::seq1Step1 + uint32_t (4 * s + n); }
constexpr uint32_t routeId (int s, int target) { return I::seq1Osc + uint32_t (3 * s + target); } // Osc, Sub 1, Sub 2

// The rhythm paths stay in place when changing banks. VCO and Mix show the voices
// in the same two rows, in place of the pitch traces. The host owns the knob readouts.
constexpr unsigned historyShift = 48;
constexpr uint64_t positionMask = (uint64_t (1) << historyShift) - 1;
constexpr bool voices (int page) { return page >= 6 && page <= 9; }
constexpr bool routes (int page) { return page >= 3 && page <= 5; }
enum Region { rTitle, rTabs, rWheel, rLink = rWheel + 4, rSeq, rBanks = rSeq + 2, rStatus, rCard, regionCount = rCard + 6 };
constexpr Rect regionRect (int r)
{
    if (r == rTitle) return { 0, 0, 258, 42 };
    if (r == rTabs) return { 258, 0, 522, 42 };
    if (r < rLink) return { 112 * (r - rWheel), 42, 112, 178 };
    if (r == rLink) return { 448, 42, 28, 178 };
    if (r < rBanks) return { 476, 42 + 89 * (r - rSeq), 304, 89 };
    if (r == rBanks) return { 0, 220, 336, 36 };
    if (r == rStatus) return { 336, 220, 444, 36 };
    return { 130 * (r - rCard), 256, 130, 29 };
}
constexpr Rect tabRect (int t) { return { 258 + 87 * t, 0, 87, 42 }; }
constexpr Rect bankRect (int i) { return { 112 * i, 220, 112, 36 }; }
constexpr int bankPage (int page, int i) { return firstPage (pages[page].tab) + i; }
constexpr Rect sendRect (int g, int k) { return { 112 * g, 160 + 30 * k, 112, 30 }; }
constexpr Rect routeRect (int s, int k) { return { 546 + 78 * k, 42 + 89 * s, 78, 32 }; }
constexpr Rect stepRect (int s, int k, bool withRoutes = false)
{
    const int inset = withRoutes ? 32 : 0;
    return { 544 + 59 * k, 42 + 89 * s + inset, 59, 89 - inset };
}
constexpr Rect vcoRect (int s, int k, bool level)
{
    return { 477 + 101 * k, 42 + 89 * s + (level ? 59 : 29), 101, 30 };
}
constexpr uint32_t transportIds[] = { I::run, I::trigger };
constexpr Rect transportRect (int k) { return { 558 + 111 * k, 220, 111, 36 }; }

// What a touch lands on. A param zone edits its parameter (drag; a tap steps a choice or presses a button); any
// zone with a page selects that page as the finger lands.
enum class ZoneKind : uint8_t { tab, bank, select, param };
struct Zone
{
    Rect r;
    ZoneKind kind;
    int index;   // tab: the tab; bank: the page it selects; param on a card: the slot
    uint32_t id; // param: its parameter
    int page;    // the page it selects as the finger lands, or -1
};

// Every zone while `page` is selected, in no overlapping order. Returns the count (at most maxZones).
constexpr int maxZones = 64;
inline int zones (int page, Zone* out)
{
    int n = 0;
    auto add = [&] (Rect r, ZoneKind kind, int index, uint32_t id, int selects) { out[n++] = { r, kind, index, id, selects }; };
    for (int t = 0; t < tabCount; ++t)
        add (tabRect (t), ZoneKind::tab, t, none, -1);
    for (int i = 0; i < (bankCount (pages[page].tab) == 1 ? 0 : 3); ++i)
        add (bankRect (i), ZoneKind::bank, bankPage (page, i), none, -1);
    for (int g = 0; g < 4; ++g)
    {
        const Rect r = regionRect (rWheel + g);
        add ({ r.x, r.y, r.w, sendRect (g, 0).y - r.y }, ZoneKind::param, -1, rhythmId (g, 0), g / 2);
        for (int k = 0; k < 2; ++k)
            add (sendRect (g, k), ZoneKind::param, -1, rhythmId (g, k + 1), g / 2);
    }
    for (int s = 0; s < 2; ++s)
    {
        const Rect r = regionRect (rSeq + s);
        add (transportRect (s), ZoneKind::param, -1, transportIds[s], -1);
        if (voices (page))
        {
            add ({ r.x, r.y, 80, 29 }, ZoneKind::select, -1, none, 6 + s);
            add ({ r.x + 80, r.y, 224, 29 }, ZoneKind::param, -1, waveId (s), 8);
            for (int k = 0; k < 3; ++k)
                for (bool level : { false, true })
                    add (vcoRect (s, k, level), ZoneKind::param, -1, vcoId (s, k, level), level && page == 9 ? 9 : 6 + s);
        }
        else
        {
            add ({ r.x, r.y, 68, 89 }, ZoneKind::select, -1, none, 3 + s);
            if (routes (page))
                for (int k = 0; k < 3; ++k)
                    add (routeRect (s, k), ZoneKind::param, -1, routeId (s, k), 5);
            for (int k = 0; k < 4; ++k)
                add (stepRect (s, k, routes (page)), ZoneKind::param, -1, stepId (s, k), 3 + s);
        }
    }
    for (int i = 0; i < 6; ++i)
        add (regionRect (rCard + i), ZoneKind::param, i, pages[page].ids[i], -1);
    return n;
}
} // namespace necronomicon::sp16
