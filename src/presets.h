// Necronomicon's factory presets: the patches the demo renders play (tests/host.cpp checks they are the same values and
// the same sound). A preset sets every parameter: the ones listed here, the rest to their defaults.
#pragma once

#include "params.h"

#include <cstring>

namespace necronomicon
{
struct PresetValue
{
    uint32_t id;
    float value;
};

struct Preset
{
    const char* name; // as a host lists it
    const char* key;  // its load key (CLAP preset-load), never changed once released
    const PresetValue* values;
    uint32_t count;
};

namespace presetValues
{
using namespace ParamId;
// Choice values by their place in the list: Wave 0 Square, 1 Pulse/Saw, 2 Saw; Quantize 0 Off, 1 12-ET, 2 8-ET,
// 3 12-JI, 4 8-JI; EG 0 Off, 1 On, 2 Hold; Seq Oct 0 +/-1, 1 +/-2, 2 +/-5; Clock Div 3 is 1/8, 5 is 1/16; Rhythm
// Logic 1 is XOR; the routings and assignments 1 On. Steps at +/-2 octaves are semitones / 24, at +/-1 / 12.

// Just-intonation chords: each VCO's subs a few subharmonics below it, both sequencers walking slow chord tones.
constexpr PresetValue subharmonicChords[] = {
    { quantize, 3.0f }, { vco1Sub1, 3.0f }, { vco1Sub2, 5.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 4.0f }, { vco2Sub2, 6.0f },
    { vco1Level, 0.5f }, { vco1Sub1Level, 0.6f }, { vco1Sub2Level, 0.5f }, { vco2Level, 0.45f }, { vco2Sub1Level, 0.5f }, { vco2Sub2Level, 0.4f },
    { cutoff, 0.5f }, { resonance, 0.25f }, { vcfEgAmt, 0.35f }, { vcfAttack, 0.35f }, { vcfDecay, 0.6f }, { vcaAttack, 0.3f }, { vcaDecay, 0.7f },
    { seq1Step2, 5.0f / 24.0f }, { seq1Step3, 3.0f / 24.0f }, { seq1Step4, 7.0f / 24.0f },
    { seq2Step2, -2.0f / 24.0f }, { seq2Step3, 3.0f / 24.0f }, { seq2Step4, -4.0f / 24.0f },
    { rhythm1, 8.0f }, { rhythm2, 6.0f },
};
// A low pattern in 3 against 4: VCO 1's subs an octave and two below, VCO 2's third sub moved by its sequencer.
constexpr PresetValue polyrhythmBass[] = {
    { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f }, { vco1Level, 0.35f }, { vco1Sub1Level, 0.8f }, { vco1Sub2Level, 0.6f },
    { vco2Freq, 0.0f }, { vco2Sub1, 3.0f }, { vco2Sub2, 4.0f }, { vco2Level, 0.0f }, { vco2Sub1Level, 0.5f }, { vco2Sub2Level, 0.0f },
    { seq2Osc, 0.0f }, { seq2Sub1, 1.0f },
    { cutoff, 0.38f }, { resonance, 0.45f }, { vcfEgAmt, 0.5f }, { vcfAttack, 0.0f }, { vcfDecay, 0.35f }, { vcaAttack, 0.0f }, { vcaDecay, 0.45f },
    { seqOct, 0.0f }, { seq1Step2, 3.0f / 12.0f }, { seq1Step3, 7.0f / 12.0f }, { seq1Step4, -5.0f / 12.0f },
    { seq2Step2, -0.34f }, { seq2Step3, 0.34f }, { seq2Step4, 0.0f },
    { rhythm1, 3.0f }, { rhythm2, 4.0f }, { rhythm3, 7.0f }, { rhythm3Seq1, 1.0f }, { rhythm3Seq2, 1.0f },
};
// The middle Wave position on both VCOs: each pulse's width swept by its SUB 1, under slow envelopes.
constexpr PresetValue pwmPad[] = {
    { vco1Wave, 1.0f }, { vco2Wave, 1.0f }, { vco1Sub1, 5.0f }, { vco1Sub2, 2.0f }, { vco2Freq, 4.0f / 48.0f }, { vco2Sub1, 3.0f },
    { vco1Level, 0.6f }, { vco1Sub1Level, 0.3f }, { vco1Sub2Level, 0.4f }, { vco2Level, 0.55f }, { vco2Sub1Level, 0.3f }, { vco2Sub2Level, 0.0f },
    { cutoff, 0.5f }, { resonance, 0.3f }, { vcfEgAmt, 0.3f }, { vcfAttack, 0.6f }, { vcfDecay, 0.8f }, { vcaAttack, 0.55f }, { vcaDecay, 0.85f },
    { seq1Step2, 5.0f / 24.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, 3.0f / 24.0f },
    { seq2Step2, 3.0f / 24.0f }, { seq2Step3, -5.0f / 24.0f }, { seq2Step4, 0.0f },
    { rhythm1, 16.0f }, { rhythm2, 12.0f },
};
// The sequencers move the subs' divisors, not the VCOs: a subharmonic arpeggio, three generators under XOR.
constexpr PresetValue subArp[] = {
    { vco1Wave, 0.0f }, { vco2Wave, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 6.0f }, { vco2Freq, 0.25f }, { vco2Sub1, 5.0f },
    { vco1Level, 0.2f }, { vco1Sub1Level, 0.7f }, { vco1Sub2Level, 0.5f }, { vco2Level, 0.0f }, { vco2Sub1Level, 0.6f }, { vco2Sub2Level, 0.0f },
    { seq1Osc, 0.0f }, { seq1Sub1, 1.0f }, { seq1Sub2, 1.0f }, { seq2Osc, 0.0f }, { seq2Sub1, 1.0f },
    { seq1Step2, 0.33f }, { seq1Step3, -0.33f }, { seq1Step4, 0.5f }, { seq2Step2, 0.5f }, { seq2Step3, -0.5f }, { seq2Step4, 0.17f },
    { cutoff, 0.45f }, { resonance, 0.35f }, { vcfEgAmt, 0.45f }, { vcfAttack, 0.0f }, { vcfDecay, 0.3f }, { vcaAttack, 0.0f }, { vcaDecay, 0.35f },
    { rhythm1, 2.0f }, { rhythm2, 3.0f }, { rhythm3, 5.0f }, { rhythm3Seq1, 1.0f }, { rhythmLogic, 1.0f },
};
// EG: Hold: a drone the sequencers retune on slow rhythms, a resonant filter, just intonation.
constexpr PresetValue holdDrone[] = {
    { egMode, 2.0f }, { quantize, 3.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 3.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 3.0f }, { vco2Sub2, 4.0f },
    { vco1Level, 0.45f }, { vco1Sub1Level, 0.5f }, { vco1Sub2Level, 0.4f }, { vco2Level, 0.4f }, { vco2Sub1Level, 0.4f }, { vco2Sub2Level, 0.35f },
    { cutoff, 0.42f }, { resonance, 0.6f }, { vcfEgAmt, 0.0f }, { volume, 0.6f },
    { seq1Step2, 5.0f / 24.0f }, { seq1Step3, -3.0f / 24.0f }, { seq1Step4, 2.0f / 24.0f },
    { seq2Step2, -5.0f / 24.0f }, { seq2Step3, 4.0f / 24.0f }, { seq2Step4, 0.0f },
    { rhythm1, 16.0f }, { rhythm2, 12.0f }, { clockDiv, 3.0f },
};

#ifdef NECRONOMICON_SP16
// Accent shapes in order are Roll, Push, Lift and Echo. Depth zero restores even hits.

// Bass, chords and moving divisions.
// XOR removes the quarter notes from the eighths. The inverted filter envelope opens back up as the bass decays.
constexpr PresetValue undertow[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.14f }, { vco1Sub1Level, 0.75f }, { vco1Sub2Level, 0.27f },
    { vco2Wave, 1.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.19f }, { vco2Sub1Level, 0.28f }, { vco2Sub2Level, 0.04f },
    { cutoff, 0.4820179f }, { resonance, 0.17f }, { vcfEgAmt, -0.112f }, { vcfAttack, 0.16f }, { vcfDecay, 0.46f },
    { vcaAttack, 0.252f }, { vcaDecay, 0.64f }, { volume, 0.9266f },
    { accentShape, 0.0f }, { accentDepth, 0.86f }, { swing, 0.53f }, { humanize, 2.0f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -7.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, -5.0f / 24.0f }, { seq2Step2, 2.0f / 24.0f }, { seq2Step3, -7.0f / 24.0f }, { seq2Step4, -2.0f / 24.0f },
    { rhythm1, 2.0f }, { rhythm2, 4.0f }, { rhythmLogic, 1.0f },
    { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
// Each VCO supplies a fourth from /3 and /4. Together the pairs voice Gm7, Ebmaj7, Cm7 and F6/9.
constexpr PresetValue dubChapel[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 2.0f / 48.0f }, { vco1Sub1, 3.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.105f }, { vco1Sub1Level, 0.57f }, { vco1Sub2Level, 0.25f },
    { vco2Wave, 2.0f }, { vco2Freq, 12.0f / 48.0f }, { vco2Sub1, 3.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.044f }, { vco2Sub1Level, 0.49f }, { vco2Sub2Level, 0.396f },
    { cutoff, 0.483289f }, { resonance, 0.215f }, { vcfEgAmt, 0.254f }, { vcfAttack, 0.223f }, { vcfDecay, 0.545f },
    { vcaAttack, 0.24f }, { vcaDecay, 0.713f }, { volume, 1.0f },
    { accentShape, 3.0f }, { accentDepth, 0.81f }, { swing, 0.53f }, { humanize, 2.3f },
    { seq1Step1, 0.0f }, { seq1Step2, -4.0f / 24.0f }, { seq1Step3, -7.0f / 24.0f }, { seq1Step4, -2.0f / 24.0f },
    { seq2Step1, 5.0f / 24.0f }, { seq2Step2, 2.0f / 24.0f }, { seq2Step3, -2.0f / 24.0f }, { seq2Step4, 2.0f / 24.0f },
    { rhythm1, 6.0f }, { rhythm2, 8.0f },
    { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
// Hold the high D fixed. Seq 2 picks /6, /5, /4 and /3 for a rising minor arpeggio.
constexpr PresetValue bellFoundry[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.08f }, { vco1Sub1Level, 0.575f }, { vco1Sub2Level, 0.26f },
    { vco2Wave, 0.0f }, { vco2Freq, 26.0f / 48.0f }, { vco2Sub1, 6.0f }, { vco2Sub2, 8.0f },
    { vco2Level, 0.01f }, { vco2Sub1Level, 0.405f }, { vco2Sub2Level, 0.08f },
    { cutoff, 0.397f }, { resonance, 0.273f }, { vcfEgAmt, 0.338f }, { vcfAttack, 0.155f }, { vcfDecay, 0.416f },
    { vcaAttack, 0.207f }, { vcaDecay, 0.645f }, { volume, 0.99f },
    { accentShape, 2.0f }, { accentDepth, 0.83f }, { swing, 0.54f }, { humanize, 2.1f },
    { seq2Osc, 0.0f }, { seq2Sub1, 1.0f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -9.0f / 24.0f }, { seq1Step4, -7.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 4.0f / 24.0f }, { seq2Step3, 8.0f / 24.0f }, { seq2Step4, 12.0f / 24.0f },
    { rhythm1, 8.0f }, { rhythm2, 3.0f },
};
// Four wheels in two XOR pairs. One row combines /3 and /8 while the other cuts the beats out of /2.
constexpr PresetValue crossCurrent[] = {
    { vco1Wave, 0.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.102f }, { vco1Sub1Level, 0.47f }, { vco1Sub2Level, 0.16f },
    { vco2Wave, 1.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.32f }, { vco2Sub1Level, 0.314f }, { vco2Sub2Level, 0.09f },
    { cutoff, 0.44462562f }, { resonance, 0.2f }, { vcfEgAmt, 0.248f }, { vcfAttack, 0.153f }, { vcfDecay, 0.417f },
    { vcaAttack, 0.229f }, { vcaDecay, 0.582f }, { volume, 0.9989f },
    { accentShape, 1.0f }, { accentDepth, 0.91f }, { swing, 0.54f }, { humanize, 2.5f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -2.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -7.0f / 24.0f },
    { seq2Step1, 2.0f / 24.0f }, { seq2Step2, -5.0f / 24.0f }, { seq2Step3, 5.0f / 24.0f }, { seq2Step4, 2.0f / 24.0f },
    { rhythm1, 3.0f }, { rhythm2, 2.0f }, { rhythm3, 8.0f }, { rhythm4, 4.0f }, { rhythmLogic, 1.0f },
    { rhythm3Seq1, 1.0f }, { rhythm4Seq2, 1.0f },
};

// Five ticks. XOR cancels the shared /1 and /5 pulse.
constexpr PresetValue warehouseUnderpass[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.13f }, { vco1Sub1Level, 0.72f }, { vco1Sub2Level, 0.35f },
    { vco2Wave, 0.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 4.0f }, { vco2Sub2, 2.0f },
    { vco2Level, 0.04f }, { vco2Sub1Level, 0.0f }, { vco2Sub2Level, 0.23f },
    { cutoff, 0.333f }, { resonance, 0.14f }, { vcfEgAmt, 0.19f }, { vcfAttack, 0.1f }, { vcfDecay, 0.38f },
    { vcaAttack, 0.22f }, { vcaDecay, 0.53f }, { volume, 0.884f },
    { accentShape, 0.0f }, { accentDepth, 0.94f },
    { swing, 0.54f }, { humanize, 1.9f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -3.0f / 24.0f },
    { seq2Step1, -5.0f / 24.0f }, { seq2Step2, -5.0f / 24.0f }, { seq2Step3, -5.0f / 24.0f }, { seq2Step4, -3.0f / 24.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f }, { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
// A G pedal against D divided by 6, 4, 5 and 6. Only Sub 1 moves on the upper row.
constexpr PresetValue switchback[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.161f }, { vco1Sub1Level, 0.645f }, { vco1Sub2Level, 0.185f },
    { vco2Wave, 2.0f }, { vco2Freq, 14.0f / 48.0f }, { vco2Sub1, 6.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.055f }, { vco2Sub1Level, 0.4f }, { vco2Sub2Level, 0.109f },
    { cutoff, 0.44262648f }, { resonance, 0.2f }, { vcfEgAmt, 0.279f }, { vcfAttack, 0.133f }, { vcfDecay, 0.399f },
    { vcaAttack, 0.217f }, { vcaDecay, 0.528f }, { volume, 1.0f },
    { accentShape, 3.0f }, { accentDepth, 0.88f }, { swing, 0.54f }, { humanize, 2.5f },
    { seq2Osc, 0.0f }, { seq2Sub1, 1.0f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 8.0f / 24.0f }, { seq2Step3, 4.0f / 24.0f }, { seq2Step4, 0.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f },
    { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
// The second pulse gets the weight. A short resonant sweep and a falling octave give a pitched drum part.
constexpr PresetValue lowToms[] = {
    { vco1Wave, 0.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.199f }, { vco1Sub1Level, 0.573f }, { vco1Sub2Level, 0.16f },
    { vco2Wave, 1.0f }, { vco2Freq, 2.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.353f }, { vco2Sub1Level, 0.212f }, { vco2Sub2Level, 0.04f },
    { cutoff, 0.43888783f }, { resonance, 0.34f }, { vcfEgAmt, 0.336f }, { vcfAttack, 0.101f }, { vcfDecay, 0.341f },
    { vcaAttack, 0.179f }, { vcaDecay, 0.52f }, { volume, 0.9986f },
    { accentShape, 1.0f }, { accentDepth, 0.84f }, { swing, 0.55f }, { humanize, 2.1f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -17.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 3.0f / 24.0f }, { seq2Step3, -12.0f / 24.0f }, { seq2Step4, 0.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f },
    { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
// Seq 1 skips each fifth tick. Seq 2 skips each tenth and moves on the even ticks between them.
constexpr PresetValue undertone[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.172f }, { vco1Sub1Level, 0.614f }, { vco1Sub2Level, 0.234f },
    { vco2Wave, 1.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.255f }, { vco2Sub1Level, 0.295f }, { vco2Sub2Level, 0.08f },
    { cutoff, 0.4354029f }, { resonance, 0.215f }, { vcfEgAmt, 0.27f }, { vcfAttack, 0.196f }, { vcfDecay, 0.429f },
    { vcaAttack, 0.249f }, { vcaDecay, 0.542f }, { volume, 0.9787f },
    { accentShape, 2.0f }, { accentDepth, 0.88f }, { swing, 0.54f }, { humanize, 2.4f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, -5.0f / 24.0f }, { seq2Step2, -2.0f / 24.0f }, { seq2Step3, -9.0f / 24.0f }, { seq2Step4, -7.0f / 24.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythm3, 2.0f }, { rhythm4, 10.0f }, { rhythmLogic, 1.0f },
    { rhythm2Seq1, 1.0f }, { rhythm2Seq2, 0.0f }, { rhythm3Seq2, 1.0f }, { rhythm4Seq2, 1.0f },
};

// Independent rows meet on their common multiples.
constexpr PresetValue warehouseKiln[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.11f }, { vco1Sub1Level, 0.72f }, { vco1Sub2Level, 0.32f },
    { vco2Wave, 0.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.16f }, { vco2Sub1Level, 0.3f }, { vco2Sub2Level, 0.0f },
    { cutoff, 0.33f }, { resonance, 0.19f }, { vcfEgAmt, 0.22f }, { vcfAttack, 0.13f }, { vcfDecay, 0.43f },
    { vcaAttack, 0.23f }, { vcaDecay, 0.61f }, { volume, 0.92f },
    { accentShape, 1.0f }, { accentDepth, 0.85f },
    { swing, 0.53f }, { humanize, 1.8f },
    { seq1Step1, -4.0f / 24.0f }, { seq1Step2, -4.0f / 24.0f }, { seq1Step3, -4.0f / 24.0f }, { seq1Step4, -2.0f / 24.0f },
    { seq2Step1, -4.0f / 24.0f }, { seq2Step2, 3.0f / 24.0f }, { seq2Step3, -4.0f / 24.0f }, { seq2Step4, -4.0f / 24.0f },
    { rhythm1, 3.0f }, { rhythm2, 4.0f },
};
constexpr PresetValue warehouseVault[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.232f }, { vco1Sub1Level, 0.59f }, { vco1Sub2Level, 0.252f },
    { vco2Wave, 1.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.285f }, { vco2Sub1Level, 0.242f }, { vco2Sub2Level, 0.175f },
    { cutoff, 0.47251958f }, { resonance, 0.27f }, { vcfEgAmt, 0.226f }, { vcfAttack, 0.14f }, { vcfDecay, 0.423f },
    { vcaAttack, 0.255f }, { vcaDecay, 0.595f }, { volume, 1.0f },
    { accentShape, 0.0f }, { accentDepth, 0.91f },
    { swing, 0.54f }, { humanize, 2.2f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, -5.0f / 24.0f }, { seq2Step2, -7.0f / 24.0f }, { seq2Step3, -5.0f / 24.0f }, { seq2Step4, -10.0f / 24.0f },
    { rhythm1, 3.0f }, { rhythm2, 5.0f },
};
// Just intonation. A long seven-tick bass under a two-tick pulse with the width swept by Sub 1.
constexpr PresetValue relay[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.151f }, { vco1Sub1Level, 0.593f }, { vco1Sub2Level, 0.192f },
    { vco2Wave, 1.0f }, { vco2Freq, 2.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.318f }, { vco2Sub1Level, 0.307f }, { vco2Sub2Level, 0.05f },
    { cutoff, 0.4587965f }, { resonance, 0.218f }, { vcfEgAmt, 0.23f }, { vcfAttack, 0.168f }, { vcfDecay, 0.459f },
    { vcaAttack, 0.236f }, { vcaDecay, 0.575f }, { volume, 0.9895f },
    { accentShape, 3.0f }, { accentDepth, 0.815f }, { swing, 0.53f }, { humanize, 1.9f },
    { quantize, 3.0f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -9.0f / 24.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, -7.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, -2.0f / 24.0f }, { seq2Step3, -4.0f / 24.0f }, { seq2Step4, -2.0f / 24.0f },
    { rhythm1, 7.0f }, { rhythm2, 2.0f },
};
// Both dividers shift together against an independent low row. The high D itself stays out of the mix.
constexpr PresetValue wake[] = {
    { vco1Wave, 2.0f }, { vco1Freq, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.177f }, { vco1Sub1Level, 0.577f }, { vco1Sub2Level, 0.206f },
    { vco2Wave, 2.0f }, { vco2Freq, 26.0f / 48.0f }, { vco2Sub1, 5.0f }, { vco2Sub2, 6.0f },
    { vco2Level, 0.0f }, { vco2Sub1Level, 0.396f }, { vco2Sub2Level, 0.333f },
    { cutoff, 0.47142455f }, { resonance, 0.215f }, { vcfEgAmt, 0.253f }, { vcfAttack, 0.447f }, { vcfDecay, 0.62f },
    { vcaAttack, 0.391f }, { vcaDecay, 0.754f }, { volume, 0.865f },
    { accentShape, 2.0f }, { accentDepth, 0.78f }, { swing, 0.53f }, { humanize, 2.7f },
    { seq2Osc, 0.0f }, { seq2Sub1, 1.0f }, { seq2Sub2, 1.0f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -9.0f / 24.0f }, { seq1Step4, -7.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 4.0f / 24.0f }, { seq2Step3, 8.0f / 24.0f }, { seq2Step4, 4.0f / 24.0f },
    { rhythm1, 4.0f }, { rhythm2, 9.0f },
};

// The nine earlier SP-16 patches remain loadable by key without filling the factory menu.
constexpr PresetValue feltKeys[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.28f }, { vco1Sub1Level, 0.64f }, { vco1Sub2Level, 0.31f },
    { vco2Wave, 2.0f }, { vco2Freq, 3.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.27f }, { vco2Sub1Level, 0.52f }, { vco2Sub2Level, 0.13f },
    { cutoff, 0.425f }, { resonance, 0.08f }, { vcfEgAmt, 0.09f }, { vcfAttack, 0.39f }, { vcfDecay, 0.69f },
    { vcaAttack, 0.32f }, { vcaDecay, 0.8f }, { volume, 0.82f },
    { accentShape, 3.0f }, { accentDepth, 0.68f },
    { swing, 0.52f }, { humanize, 2.5f },
    { seq1Step1, 0.0f }, { seq1Step2, 0.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 2.0f / 24.0f }, { seq2Step3, 0.0f }, { seq2Step4, -1.0f / 24.0f },
    { rhythm1, 8.0f }, { rhythm2, 8.0f },
};
constexpr PresetValue lowLantern[] = {
    { vco1Wave, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.04f }, { vco1Sub1Level, 0.61f }, { vco1Sub2Level, 0.28f },
    { vco2Wave, 2.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 4.0f }, { vco2Sub2, 2.0f },
    { vco2Level, 0.13f }, { vco2Sub1Level, 0.18f }, { vco2Sub2Level, 0.28f },
    { cutoff, 0.347f }, { resonance, 0.08f }, { vcfEgAmt, 0.095f }, { vcfAttack, 0.17f }, { vcfDecay, 0.49f },
    { vcaAttack, 0.23f }, { vcaDecay, 0.68f }, { volume, 0.77f },
    { accentShape, 0.0f }, { accentDepth, 0.83f },
    { swing, 0.53f }, { humanize, 1.7f },
    { seq1Step1, -3.0f / 24.0f }, { seq1Step2, -3.0f / 24.0f }, { seq1Step3, -1.0f / 24.0f }, { seq1Step4, -3.0f / 24.0f },
    { seq2Step1, -3.0f / 24.0f }, { seq2Step2, -3.0f / 24.0f }, { seq2Step3, -1.0f / 24.0f }, { seq2Step4, -3.0f / 24.0f },
    { rhythm1, 4.0f }, { rhythm2, 4.0f },
};
constexpr PresetValue duskChords[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.32f }, { vco1Sub1Level, 0.55f }, { vco1Sub2Level, 0.31f },
    { vco2Wave, 2.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.23f }, { vco2Sub1Level, 0.45f }, { vco2Sub2Level, 0.18f },
    { cutoff, 0.44f }, { resonance, 0.09f }, { vcfEgAmt, 0.045f }, { vcfAttack, 0.58f }, { vcfDecay, 0.88f },
    { vcaAttack, 0.56f }, { vcaDecay, 0.93f }, { volume, 0.73f },
    { accentShape, 2.0f }, { accentDepth, 0.62f },
    { swing, 0.52f }, { humanize, 3.0f },
    { seq1Step1, 0.0f }, { seq1Step2, -2.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -2.0f / 24.0f },
    { seq2Step1, 0.0f }, { seq2Step2, 0.0f }, { seq2Step3, -2.0f / 24.0f }, { seq2Step4, -2.0f / 24.0f },
    { rhythm1, 16.0f }, { rhythm2, 8.0f },
};
constexpr PresetValue stillAir[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.29f }, { vco1Sub1Level, 0.52f }, { vco1Sub2Level, 0.22f },
    { vco2Wave, 1.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.17f }, { vco2Sub1Level, 0.41f }, { vco2Sub2Level, 0.21f },
    { cutoff, 0.422f }, { resonance, 0.085f }, { vcfEgAmt, 0.065f }, { vcfAttack, 0.72f }, { vcfDecay, 0.92f },
    { vcaAttack, 0.68f }, { vcaDecay, 0.99f }, { volume, 0.74f },
    { accentShape, 1.0f }, { accentDepth, 0.54f },
    { swing, 0.52f }, { humanize, 3.2f },
    { seq1Step1, 0.0f }, { seq1Step2, 0.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, 0.0f },
    { seq2Step1, 0.0f }, { seq2Step2, -2.0f / 24.0f }, { seq2Step3, 0.0f }, { seq2Step4, 0.0f },
    { rhythm1, 16.0f }, { rhythm2, 12.0f },
};
constexpr PresetValue warehouseDub[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 2.0f }, { vco1Sub2, 4.0f },
    { vco1Level, 0.37f }, { vco1Sub1Level, 0.55f }, { vco1Sub2Level, 0.25f },
    { vco2Wave, 2.0f }, { vco2Freq, 3.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.32f }, { vco2Sub1Level, 0.49f }, { vco2Sub2Level, 0.0f },
    { cutoff, 0.392f }, { resonance, 0.21f }, { vcfEgAmt, 0.23f }, { vcfAttack, 0.19f }, { vcfDecay, 0.44f },
    { vcaAttack, 0.21f }, { vcaDecay, 0.56f }, { volume, 0.92f },
    { accentShape, 1.0f }, { accentDepth, 0.86f },
    { swing, 0.54f }, { humanize, 2.6f },
    { seq1Step1, -5.0f / 24.0f }, { seq1Step2, -5.0f / 24.0f }, { seq1Step3, -5.0f / 24.0f }, { seq1Step4, -7.0f / 24.0f },
    { seq2Step1, -5.0f / 24.0f }, { seq2Step2, -5.0f / 24.0f }, { seq2Step3, -3.0f / 24.0f }, { seq2Step4, -4.0f / 24.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f }, { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
constexpr PresetValue warehousePiston[] = {
    { vco1Wave, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.09f }, { vco1Sub1Level, 0.46f }, { vco1Sub2Level, 0.22f },
    { vco2Wave, 1.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 3.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.38f }, { vco2Sub1Level, 0.31f }, { vco2Sub2Level, 0.23f },
    { cutoff, 0.405f }, { resonance, 0.28f }, { vcfEgAmt, 0.26f }, { vcfAttack, 0.09f }, { vcfDecay, 0.28f },
    { vcaAttack, 0.19f }, { vcaDecay, 0.531f }, { volume, 1.0f },
    { accentShape, 3.0f }, { accentDepth, 0.91f },
    { swing, 0.53f }, { humanize, 1.7f },
    { seq1Step1, -2.0f / 24.0f }, { seq1Step2, -2.0f / 24.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, -2.0f / 24.0f },
    { seq2Step1, -2.0f / 24.0f }, { seq2Step2, -2.0f / 24.0f }, { seq2Step3, 5.0f / 24.0f }, { seq2Step4, -2.0f / 24.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f }, { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
constexpr PresetValue warehouseShift[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.16f }, { vco1Sub1Level, 0.55f }, { vco1Sub2Level, 0.37f },
    { vco2Wave, 2.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 4.0f }, { vco2Sub2, 2.0f },
    { vco2Level, 0.22f }, { vco2Sub1Level, 0.36f }, { vco2Sub2Level, 0.16f },
    { cutoff, 0.37f }, { resonance, 0.17f }, { vcfEgAmt, 0.17f }, { vcfAttack, 0.29f }, { vcfDecay, 0.52f },
    { vcaAttack, 0.31f }, { vcaDecay, 0.565f }, { volume, 0.875f },
    { accentShape, 2.0f }, { accentDepth, 0.94f },
    { swing, 0.54f }, { humanize, 2.3f },
    { seq1Step1, -3.0f / 24.0f }, { seq1Step2, -3.0f / 24.0f }, { seq1Step3, -3.0f / 24.0f }, { seq1Step4, -3.0f / 24.0f },
    { seq2Step1, -3.0f / 24.0f }, { seq2Step2, 0.0f }, { seq2Step3, -3.0f / 24.0f }, { seq2Step4, -5.0f / 24.0f },
    { rhythm1, 1.0f }, { rhythm2, 5.0f }, { rhythmLogic, 1.0f }, { rhythm1Seq2, 1.0f }, { rhythm2Seq1, 1.0f },
};
constexpr PresetValue warehouseTunnel[] = {
    { vco1Wave, 0.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.07f }, { vco1Sub1Level, 0.47f }, { vco1Sub2Level, 0.2f },
    { vco2Wave, 2.0f }, { vco2Freq, 0.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.32f }, { vco2Sub1Level, 0.37f }, { vco2Sub2Level, 0.09f },
    { cutoff, 0.368f }, { resonance, 0.14f }, { vcfEgAmt, 0.2f }, { vcfAttack, 0.28f }, { vcfDecay, 0.61f },
    { vcaAttack, 0.27f }, { vcaDecay, 0.69f }, { volume, 0.84f },
    { accentShape, 3.0f }, { accentDepth, 0.89f },
    { swing, 0.53f }, { humanize, 2.4f },
    { seq1Step1, -3.0f / 24.0f }, { seq1Step2, -3.0f / 24.0f }, { seq1Step3, -3.0f / 24.0f }, { seq1Step4, -3.0f / 24.0f },
    { seq2Step1, -3.0f / 24.0f }, { seq2Step2, 0.0f }, { seq2Step3, -3.0f / 24.0f }, { seq2Step4, 4.0f / 24.0f },
    { rhythm1, 4.0f }, { rhythm2, 7.0f },
};
constexpr PresetValue warehouseSilo[] = {
    { vco1Wave, 2.0f }, { vco1Sub1, 4.0f }, { vco1Sub2, 2.0f },
    { vco1Level, 0.18f }, { vco1Sub1Level, 0.63f }, { vco1Sub2Level, 0.25f },
    { vco2Wave, 2.0f }, { vco2Freq, 7.0f / 48.0f }, { vco2Sub1, 2.0f }, { vco2Sub2, 4.0f },
    { vco2Level, 0.35f }, { vco2Sub1Level, 0.43f }, { vco2Sub2Level, 0.16f },
    { cutoff, 0.421f }, { resonance, 0.23f }, { vcfEgAmt, 0.19f }, { vcfAttack, 0.38f }, { vcfDecay, 0.65f },
    { vcaAttack, 0.38f }, { vcaDecay, 0.74f }, { volume, 0.85f },
    { accentShape, 2.0f }, { accentDepth, 0.79f },
    { swing, 0.53f }, { humanize, 2.8f },
    { seq1Step1, -2.0f / 24.0f }, { seq1Step2, -2.0f / 24.0f }, { seq1Step3, -2.0f / 24.0f }, { seq1Step4, -5.0f / 24.0f },
    { seq2Step1, -2.0f / 24.0f }, { seq2Step2, -2.0f / 24.0f }, { seq2Step3, -4.0f / 24.0f }, { seq2Step4, -2.0f / 24.0f },
    { rhythm1, 5.0f }, { rhythm2, 8.0f },
};
#endif
} // namespace presetValues

#define NECRONOMICON_PRESET(name, key, list) Preset { name, key, list, (uint32_t) (sizeof (list) / sizeof (list[0])) }
inline const Preset presetTable[] = {
    Preset { "Default", "default", nullptr, 0 },
    NECRONOMICON_PRESET ("Subharmonic Chords", "subharmonic-chords", presetValues::subharmonicChords),
    NECRONOMICON_PRESET ("Polyrhythm Bass", "polyrhythm-bass", presetValues::polyrhythmBass),
    NECRONOMICON_PRESET ("PWM Pad", "pwm-pad", presetValues::pwmPad),
    NECRONOMICON_PRESET ("Sub Arp", "sub-arp", presetValues::subArp),
    NECRONOMICON_PRESET ("Hold Drone", "hold-drone", presetValues::holdDrone),
#ifdef NECRONOMICON_SP16
    NECRONOMICON_PRESET ("Undertow", "undertow", presetValues::undertow),
    NECRONOMICON_PRESET ("Dub Chapel", "dub-chapel", presetValues::dubChapel),
    NECRONOMICON_PRESET ("Bell Foundry", "bell-foundry", presetValues::bellFoundry),
    NECRONOMICON_PRESET ("Cross Current", "cross-current", presetValues::crossCurrent),
    NECRONOMICON_PRESET ("5 Underpass", "5-underpass", presetValues::warehouseUnderpass),
    NECRONOMICON_PRESET ("5 Switchback", "5-switchback", presetValues::switchback),
    NECRONOMICON_PRESET ("5 Low Toms", "5-low-toms", presetValues::lowToms),
    NECRONOMICON_PRESET ("5 Eclipse", "5-eclipse", presetValues::undertone),
    NECRONOMICON_PRESET ("3x4 Kiln", "3x4-kiln", presetValues::warehouseKiln),
    NECRONOMICON_PRESET ("3x5 Vault", "3x5-vault", presetValues::warehouseVault),
    NECRONOMICON_PRESET ("7x2 Relay", "7x2-relay", presetValues::relay),
    NECRONOMICON_PRESET ("4x9 Wake", "4x9-wake", presetValues::wake),
#endif
};
#ifdef NECRONOMICON_SP16
inline const Preset previousSp16Presets[] = {
    NECRONOMICON_PRESET ("Felt Keys", "felt-keys", presetValues::feltKeys),
    NECRONOMICON_PRESET ("Low Lantern", "low-lantern", presetValues::lowLantern),
    NECRONOMICON_PRESET ("Dusk Chords", "dusk-chords", presetValues::duskChords),
    NECRONOMICON_PRESET ("Still Air", "still-air", presetValues::stillAir),
    NECRONOMICON_PRESET ("5 Cold Dub", "5-cold-dub", presetValues::warehouseDub),
    NECRONOMICON_PRESET ("5 Piston", "5-piston", presetValues::warehousePiston),
    NECRONOMICON_PRESET ("5 Night Shift", "5-night-shift", presetValues::warehouseShift),
    NECRONOMICON_PRESET ("4x7 Tunnel", "4x7-tunnel", presetValues::warehouseTunnel),
    NECRONOMICON_PRESET ("5x8 Silo", "5x8-silo", presetValues::warehouseSilo),
};
#endif
#undef NECRONOMICON_PRESET
inline const Preset* findPreset (const char* key)
{
    if (key == nullptr)
        return nullptr;
    for (const auto& p : presetTable)
        if (std::strcmp (p.key, key) == 0)
            return &p;
#ifdef NECRONOMICON_SP16
    for (const auto& p : previousSp16Presets)
        if (std::strcmp (p.key, key) == 0)
            return &p;
#endif
    return nullptr;
}

// Every parameter's value under `preset`, in the table's order (buttons at 0).
inline void presetValuesOf (const Preset& preset, float* out)
{
    for (uint32_t i = 0; i < paramCount; ++i)
        out[i] = paramTable[i].def;
    for (uint32_t n = 0; n < preset.count; ++n)
    {
        const int index = paramIndex (preset.values[n].id);
        if (index >= 0 && paramTable[index].kind != Kind::button)
            out[index] = clampParam (paramTable[index], preset.values[n].value);
    }
}
} // namespace necronomicon
