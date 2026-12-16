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
    { "SEQ 1", "Seq 1", "Sequencer", 1, { I::seq1Step1, I::seq1Step2, I::seq1Step3, I::seq1Step4, I::seqOct, I::quantize } },
    { "SEQ 2", "Seq 2", "Sequencer", 1, { I::seq2Step1, I::seq2Step2, I::seq2Step3, I::seq2Step4, I::seqOct, I::quantize } },
    { "ROUTE", "Seq Route", "Sequencer", 1, { I::seq1Osc, I::seq1Sub1, I::seq1Sub2, I::seq2Osc, I::seq2Sub1, I::seq2Sub2 } },
    { "VCO 1", "VCO 1", "VCO", 2, { I::vco1Freq, I::vco1Sub1, I::vco1Sub2, I::vco1Level, I::vco1Sub1Level, I::vco1Sub2Level } },
    { "VCO 2", "VCO 2", "VCO", 2, { I::vco2Freq, I::vco2Sub1, I::vco2Sub2, I::vco2Level, I::vco2Sub1Level, I::vco2Sub2Level } },
    { "TUNE", "Tune", "VCO", 2, { I::vco1Wave, I::vco2Wave, I::fineTune, I::quantize, I::seqOct, I::volume } },
    { "MIX", "Mixer", "Mixer", 3, { I::vco1Level, I::vco1Sub1Level, I::vco1Sub2Level, I::vco2Level, I::vco2Sub1Level, I::vco2Sub2Level } },
    { "FILTER", "Filter", "Filter", 4, { I::cutoff, I::resonance, I::vcfEgAmt, I::vcfAttack, I::vcfDecay, I::egMode } },
    { "AMP", "Amp", "Amp", 5, { I::vcaAttack, I::vcaDecay, I::volume, I::egMode, I::cutoff, I::resonance } },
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

// A card's caption: short enough for 13 px Barlow in 112 pixels.
inline constexpr const char* shortNames[I::count] = {
    "VCO 1 FREQ", "VCO 1 WAVE", "VCO 1 SUB 1", "VCO 1 SUB 2", "VCO 2 FREQ", "VCO 2 WAVE", "VCO 2 SUB 1", "VCO 2 SUB 2",
    "VCO 1 LEVEL", "V1 SUB 1 LEVEL", "V1 SUB 2 LEVEL", "VCO 2 LEVEL", "V2 SUB 1 LEVEL", "V2 SUB 2 LEVEL",
    "CUTOFF", "RESONANCE", "VCF EG AMT", "VCF ATTACK", "VCF DECAY", "VCA ATTACK", "VCA DECAY", "EG MODE", "VOLUME",
    "QUANTIZE", "SEQ OCT",
    "SEQ 1 STEP 1", "SEQ 1 STEP 2", "SEQ 1 STEP 3", "SEQ 1 STEP 4", "SEQ 2 STEP 1", "SEQ 2 STEP 2", "SEQ 2 STEP 3", "SEQ 2 STEP 4",
    "SEQ 1 > OSC 1", "SEQ 1 > SUB 1", "SEQ 1 > SUB 2", "SEQ 2 > OSC 2", "SEQ 2 > SUB 1", "SEQ 2 > SUB 2",
    "RHYTHM 1", "RHYTHM 2", "RHYTHM 3", "RHYTHM 4",
    "R1 > SEQ 1", "R2 > SEQ 1", "R3 > SEQ 1", "R4 > SEQ 1",
    "R1 > SEQ 2", "R2 > SEQ 2", "R3 > SEQ 2", "R4 > SEQ 2",
    "LOGIC", "CLOCK DIV", "RUN", "RESET", "NEXT", "TRIGGER", "FINE TUNE",
};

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

// Regions: each is repainted whole when anything it shows changes, and reported as one dirty rectangle.
enum Region { rTitle, rStatus, rTabs, rWheel, rVco = rWheel + 4, rSeq = rVco + 2, rBanks = rSeq + 2, rCard, regionCount = rCard + 6 };
constexpr Rect regionRect (int r)
{
    if (r == rTitle) return { 0, 0, 256, 43 };
    if (r == rStatus) return { 258, 0, 118, 43 };
    if (r == rTabs) return { 380, 0, 400, 43 };
    if (r < rVco) return { 4 + 80 * (r - rWheel), 44, 80, 114 };
    if (r < rSeq) return { 332 + 224 * (r - rVco), 44, 220, 114 };
    if (r < rBanks) return { 4, 160 + 62 * (r - rSeq), 320, 60 };
    if (r == rBanks) return { 332, 160, 444, 22 };
    return { 332 + 148 * ((r - rCard) % 3), 184 + 50 * ((r - rCard) / 3), 146, 48 };
}
constexpr Rect tabRect (int t) { return { 382 + 66 * t, 5, 62, 32 }; }
constexpr Rect bankRect (int i, int n) { return { 332 + i * 444 / n, 161, 444 / n - 4, 20 }; }
constexpr Rect stepRect (int s, int n) { return { 72 + 62 * n, 163 + 62 * s, 60, 54 }; }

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
    const int tab = pages[page].tab, banks = bankCount (tab);
    for (int i = 0; i < banks; ++i)
        add (bankRect (i, banks), ZoneKind::bank, firstPage (tab) + i, none, -1);
    for (int g = 0; g < 4; ++g)
    {
        const int x = 4 + 80 * g;
        add ({ x, 44, 80, 92 }, ZoneKind::param, -1, rhythmId (g, 0), g / 2);
        add ({ x, 136, 40, 22 }, ZoneKind::param, -1, rhythmId (g, 1), g / 2);
        add ({ x + 40, 136, 40, 22 }, ZoneKind::param, -1, rhythmId (g, 2), g / 2);
    }
    for (int v = 0; v < 2; ++v)
    {
        const int x = 332 + 224 * v;
        add ({ x, 44, 120, 24 }, ZoneKind::select, -1, none, 6 + v);
        add ({ x + 120, 44, 100, 24 }, ZoneKind::param, -1, waveId (v), 6 + v);
        for (int c = 0; c < 3; ++c)
        {
            add ({ x + 3 + 71 * c, 68, 71, 68 }, ZoneKind::param, -1, vcoId (v, c, false), 6 + v);
            add ({ x + 3 + 71 * c, 136, 71, 22 }, ZoneKind::param, -1, vcoId (v, c, true), 6 + v);
        }
    }
    for (int s = 0; s < 2; ++s)
    {
        add ({ 4, 160 + 62 * s, 66, 60 }, ZoneKind::select, -1, none, 3 + s);
        for (int k = 0; k < 4; ++k)
            add ({ 70 + 62 * k, 160 + 62 * s, k < 3 ? 62 : 64, 60 }, ZoneKind::param, -1, stepId (s, k), 3 + s);
    }
    for (int i = 0; i < 6; ++i)
        add (regionRect (rCard + i), ZoneKind::param, i, pages[page].ids[i], -1);
    return n;
}
} // namespace necronomicon::sp16
