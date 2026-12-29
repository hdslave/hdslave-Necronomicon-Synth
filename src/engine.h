// Necronomicon's sound and sequencers. One voice, run at twice the host's rate and filtered back down:
//
//   VCO 1 ──► its SUB 1 and SUB 2 (VCO 1's frequency divided by 1 to 16)      the same for VCO 2
//   VCO 1, its subs, VCO 2, its subs ──► mixer (six levels; overdrives when hot)
//     ──► 4-pole ladder low pass (VCF EG moves the cutoff) ──► VCA (VCA EG) ──► Volume ──► out
//
//   4 rhythm generators (the clock divided by 1 to 16) ──OR / XOR──► SEQ 1 and SEQ 2 (4 steps each)
//   SEQ 1 ──► VCO 1's pitch and/or its subs' divisors; SEQ 2 the same for VCO 2
//   every step of either sequencer ──► both EGs (EG On)
//   Run on: every note is a pad (36-51 bank A, the banks above and below an octave each) ──► a step of SEQ 1 or
//   SEQ 2 shown without moving it, an octave a bank, both EGs; Run off: every note ──► both VCOs' pitch from middle C
//   and a gate on both EGs
//
// The clock is the host's: one every Clock Div from the song's top while the host plays. Rhythm generator n fires
// on every Rhythm n-th clock from the top (or from Reset), so all four line up on the downbeat.
//
// Cost: no allocation, no locks; the knobs are worked out every 8 frames, the oscillators and filter only while the
// VCA is open.
#pragma once

#include "params.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#ifdef NECRONOMICON_SP16
#include <iterator>
#endif
#if defined(NECRONOMICON_SP16) && defined(__arm__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace necronomicon
{
// --- Fast math ------------------------------------------------------------------------------------------------

// Two branch-free instructions (fmaxnm, fminnm); a NaN comes out as `lo`.
inline float clampf (float x, float lo, float hi)
{
#if defined(__arm__) && defined(NECRONOMICON_SP16)
    return x > lo ? (x < hi ? x : hi) : lo;
#else
    return std::fmin (std::fmax (x, lo), hi);
#endif
}

// 2^x to about 3e-6 relative (0.005 cent): the integer part by rounding, so the polynomial only spans [-0.5, 0.5]
// and two octaves meet without a step. For pitch and cutoff, whose octaves the parameter ranges keep within
// [-30, 30] (no clamp here); envelope rates use exp (they sit so near 1 that this error would change a decay).
inline float exp2Fast (float x)
{
#if defined(__arm__) && defined(NECRONOMICON_SP16)
    int32_t n;
    float xi;
    asm ("vcvtr.s32.f32 %0, %2\n\tvcvt.f32.s32 %1, %0" : "=&t"(n), "=t"(xi) : "t"(x));
    const float f = x - xi;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    const int32_t bits = (n + 127) << 23;
    float scale;
    std::memcpy (&scale, &bits, sizeof (scale));
    return p * scale;
#else
    const float xi = std::rint (x), f = x - xi;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    const int32_t bits = ((int32_t) xi + 127) << 23;
    float scale;
    std::memcpy (&scale, &bits, sizeof (scale));
    return p * scale;
#endif
}

// tanh, rational, exact at 0 and +-3 where it reaches +-1 and holds: bounded, smooth, cheap.
inline float tanhFast (float x)
{
    x = clampf (x, -3.0f, 3.0f);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// The trapezoidal one-pole's gain G = g / (1 + g), g = tan(x), x in [0, 1.2] (the cutoff's angle a sample): tan as
// a Pade (3,2), under 0.5 % off at the top, folded in so it costs one division.
inline float onePoleGain (float x)
{
    const float x2 = x * x, top = x * (15.0f - x2);
    return top / (15.0f - 6.0f * x2 + top);
}

// --- Quantize -----------------------------------------------------------------------------------------------------
// The four scales, as octave fractions from C (both ends included). 8-ET and 8-JI are the eight steps of a major
// scale, C to C; 12-JI is the 5-limit chromatic scale (1/1 16/15 9/8 6/5 5/4 4/3 45/32 3/2 8/5 5/3 16/9 15/8 2/1).
inline constexpr float scale8Et[] = { 0.0f, 2.0f / 12.0f, 4.0f / 12.0f, 5.0f / 12.0f, 7.0f / 12.0f, 9.0f / 12.0f, 11.0f / 12.0f, 1.0f };
inline constexpr float scale12Ji[] = { 0.000000000f, 0.093109404f, 0.169925001f, 0.263034406f, 0.321928095f, 0.415037499f, 0.491853096f,
                                       0.584962501f, 0.678071905f, 0.736965594f, 0.830074999f, 0.906890596f, 1.000000000f };
inline constexpr float scale8Ji[] = { 0.000000000f, 0.169925001f, 0.321928095f, 0.415037499f, 0.584962501f, 0.736965594f, 0.906890596f, 1.000000000f };

// A pitch in octaves above middle C, moved to the nearest note of the scale (Quantize: 0 Off, 1 12-ET, 2 8-ET,
// 3 12-JI, 4 8-JI). The scales' root is C.
inline float quantizePitch (float octaves, int mode)
{
    if (mode <= 0)
        return octaves;
    if (mode == 1)
        return std::round (octaves * 12.0f) / 12.0f;
    const float* table = mode == 2 ? scale8Et : mode == 3 ? scale12Ji : scale8Ji;
    const int n = mode == 3 ? 13 : 8;
    const float whole = std::floor (octaves), part = octaves - whole;
    float best = table[0];
    for (int i = 1; i < n; ++i)
        if (std::fabs (table[i] - part) < std::fabs (best - part))
            best = table[i];
    return whole + best;
}

// --- Rhythm generators --------------------------------------------------------------------------------------------
// The generators routed to a sequencer, as their divisors (up to four). Clock n (n = 0 at the song's top or at Reset)
// is a pulse of generator d when d divides n. The sequencer advances on a clock when OR: any of its generators
// pulses; XOR: exactly one does (two together cancel).
struct Routing
{
    int divisor[4];
    int count = 0;
    bool exclusive = false; // XOR
};

inline bool pulseAt (const Routing& r, int64_t n)
{
    int hits = 0;
    for (int i = 0; i < r.count; ++i)
        hits += n % r.divisor[i] == 0;
    return r.exclusive ? hits == 1 : hits > 0;
}

// How many of the clocks 0 .. last advance the sequencer (0 for last < 0), counted by inclusion and exclusion over
// the generators' common multiples rather than clock by clock: a jump to anywhere in a song costs the same.
inline int64_t pulsesUpTo (const Routing& r, int64_t last)
{
    if (last < 0 || r.count == 0)
        return 0;
    int64_t total = 0;
    for (int mask = 1; mask < (1 << r.count); ++mask)
    {
        int64_t lcm = 1;
        int bits = 0;
        for (int i = 0; i < r.count; ++i)
            if (mask & (1 << i))
            {
                int64_t a = lcm, b = r.divisor[i];
                while (b != 0)
                {
                    const int64_t t = a % b;
                    a = b, b = t;
                }
                lcm = lcm / a * r.divisor[i];
                ++bits;
            }
        const int64_t multiples = last / lcm + 1; // 0 is one of them
        // OR: the union; XOR: those in exactly one set, sum over k of (-1)^(k+1) k S_k.
        total += ((bits & 1) ? 1 : -1) * (r.exclusive ? bits : 1) * multiples;
    }
    return total;
}

// --- Envelope -----------------------------------------------------------------------------------------------------
// The panel's AD envelopes. A trigger charges the envelope from wherever it is to the top, as a capacitor through a
// resistor would (aimed past the top and stopped at it), then it decays exponentially. A trigger during the attack
// is ignored (the panel's EGs restart only once the attack is done). While `gate` is held (a MIDI note, EG: Hold)
// the envelope stays at the top, and decays when the gate ends.
struct Envelope
{
    enum Stage : uint8_t { rest, rising, top, falling };
    float value = 0.0f;
    float attack = 1.0f; // charge a sample
    float decay = 0.0f;  // multiplier a sample
    Stage stage = rest;
    bool gate = false;

    void trigger()
    {
        if (stage != rising)
            stage = rising;
    }
    bool resting() const { return stage == rest; }
    float next()
    {
        switch (stage)
        {
            case rising:
                value += (1.25f - value) * attack;
                if (value >= 1.0f)
                    value = 1.0f, stage = gate ? top : falling;
                break;
            case top:
                if (! gate)
                    stage = falling;
                break;
            case falling:
                value *= decay;
                if (value < 1.6e-5f) // -96 dB, a 16-bit step: done, and exactly zero so the VCA can close
                    value = 0.0f, stage = rest;
                break;
            case rest: break;
        }
        return value;
    }
};

// --- Oscillators --------------------------------------------------------------------------------------------------
// A VCO and its two subharmonics. A sub counts the VCO's cycles: its phase is (cycles counted + the VCO's phase) /
// divisor, so it stays locked to the VCO whatever the VCO does, and every one of its jumps falls on a VCO cycle's
// start (or, for a square, on its own half). A new divisor is taken at the VCO's next cycle.
// Polynomial BLEP residuals smooth each step. Hold the mix until the last edge that can affect it is known.
struct Vco
{
    float phase = 0.0f;
    int count[2] {};       // the VCO's cycles into each sub's cycle
    int divisor[2] { 1, 1 };
    int wanted[2] { 1, 1 }; // a divisor to take at the next cycle
    float inv[2] { 1.0f, 1.0f };
    float width = 0.5f;     // the pulse's width as the last sample ended (it moves with SUB 1 in the middle position)

    void takeDivisors()
    {
        for (int k = 0; k < 2; ++k)
        {
            divisor[k] = wanted[k];
            inv[k] = 1.0f / (float) divisor[k];
            if (count[k] >= divisor[k])
                count[k] = 0;
        }
    }
};

// Accumulate the step of height h that happened d inner samples ago.
struct Edges
{
    float before = 0.0f, now = 0.0f;
#ifdef NECRONOMICON_SP16
    float past = 0.0f, future = 0.0f;
#endif

    [[gnu::always_inline]] void add (float h, float d)
    {
#ifdef NECRONOMICON_SP16
        // Integral of a cubic B-spline. Only an actual edge pays for the four
        // corrections, shared by both oscillators and all their subharmonics.
        auto fourth = [] (float v) { const float q = v * v; return q * q; };
        const float scale = h * (1.0f / 24.0f);
        const float a = fourth (d), b = fourth (1.0f - d);
        past += scale * a;
        before += scale * (fourth (1.0f + d) - 4.0f * a);
        now -= scale * (fourth (2.0f - d) - 4.0f * b);
        future -= scale * b;
#else
        before += 0.5f * h * d * d;
        now -= 0.5f * h * (1.0f - d) * (1.0f - d);
#endif
    }
};

// One sample of a VCO and its subs at increment dt (cycles a sample): returns the sum of the three outputs at their
// levels (level[0] the VCO, level[1] and [2] its subs) and adds the edge corrections.
// wave: 0 all square; 1 the VCO a pulse whose width SUB 1's sawtooth sweeps, the subs sawtooth; 2 all sawtooth.
[[gnu::always_inline]] inline float stepVco (Vco& o, int wave, float dt, const float* level, Edges& edges)
{
    const float p0 = o.phase;
    float p1 = p0 + dt;
    const bool wrapped = p1 >= 1.0f;
    float ago = 0.0f; // samples since the VCO's cycle began, when one began this sample
    if (wrapped)
        p1 -= 1.0f, ago = p1 / dt;
    o.phase = p1;
#ifdef NECRONOMICON_SP16
    // Between cycle boundaries both dividers stay fixed. Only square subs
    // need the previous phase, and only when they could have crossed halfway.
    if (! wrapped)
    {
        const float s1 = ((float) o.count[0] + p1) * o.inv[0];
        const float s2 = ((float) o.count[1] + p1) * o.inv[1];
        const float saw = 2.0f * s1 - 1.0f;
        const float w0 = o.width, w1 = wave == 1 ? 0.5f + pwmDepth * saw : 0.5f;
        o.width = w1;
        float subs;
        if (wave != 0)
        {
            subs = level[1] * saw + level[2] * (2.0f * s2 - 1.0f);
            if (wave == 2)
                return subs + level[0] * (2.0f * p1 - 1.0f);
        }
        else
        {
            if (s1 >= 0.5f && ((float) o.count[0] + p0) * o.inv[0] < 0.5f)
                edges.add (-2.0f * level[1], (s1 - 0.5f) / (dt * o.inv[0]));
            if (s2 >= 0.5f && ((float) o.count[1] + p0) * o.inv[1] < 0.5f)
                edges.add (-2.0f * level[2], (s2 - 0.5f) / (dt * o.inv[1]));
            subs = (s1 < 0.5f ? level[1] : -level[1]) + (s2 < 0.5f ? level[2] : -level[2]);
        }
        if (p0 < w0 && p1 >= w1)
            edges.add (-2.0f * level[0], (p1 - w1) / ((p1 - w1) - (p0 - w0)));
        return subs + (p1 < w1 ? level[0] : -level[0]);
    }
    const float oldInv = o.inv[0];
#endif
    const bool subSquare = wave == 0;
    float out = 0.0f, saw1 = 0.0f;
    for (int k = 0; k < 2; ++k)
    {
        const float L = level[k + 1];
        const float inv = o.inv[k];
        const float s0 = ((float) o.count[k] + p0) * inv;
        float s1;
        if (wrapped)
        {
            // Up to the VCO's new cycle, then on from it (a new divisor, or the sub's own new cycle, may jump).
            const float end = (float) (o.count[k] + 1) * inv; // the sub's phase as the VCO's cycle ends (1: its own ends)
            int c = o.count[k] + 1;
            if (o.wanted[k] != o.divisor[k])
                o.divisor[k] = o.wanted[k], o.inv[k] = 1.0f / (float) o.divisor[k];
            if (c >= o.divisor[k])
                c = 0;
            o.count[k] = c;
            const float inv2 = o.inv[k];
            const float start = (float) c * inv2;
            s1 = ((float) c + p1) * inv2;
            if (L != 0.0f)
            {
                if (subSquare)
                {
                    const float wasLevel = (end <= 0.5f) ? 1.0f : -1.0f, isLevel = start < 0.5f ? 1.0f : -1.0f;
                    if (s0 < 0.5f && end > 0.5f)
                        edges.add (-2.0f * L, (end - 0.5f) / (dt * inv) + ago);
                    if (isLevel != wasLevel)
                        edges.add ((isLevel - wasLevel) * L, ago);
                    if (start < 0.5f && s1 >= 0.5f)
                        edges.add (-2.0f * L, (s1 - 0.5f) / (dt * inv2));
                }
                else if (start != end)
                    edges.add (2.0f * (start - end) * L, ago);
            }
        }
        else
        {
            s1 = ((float) o.count[k] + p1) * inv;
            if (L != 0.0f && subSquare && s0 < 0.5f && s1 >= 0.5f)
                edges.add (-2.0f * L, (s1 - 0.5f) / (dt * inv));
        }
        if (k == 0)
            saw1 = 2.0f * s1 - 1.0f;
        if (L != 0.0f)
            out += L * (subSquare ? (s1 < 0.5f ? 1.0f : -1.0f) : 2.0f * s1 - 1.0f);
    }
    // Square, or the pulse: high from the cycle's start to the width, then low. The width moves (with SUB 1), so the
    // fall is where the phase passes it between the last sample's place and this one's, the two lines crossing.
    const float L = level[0];
    const float w0 = o.width, w1 = wave == 1 ? 0.5f + pwmDepth * saw1 : 0.5f;
    o.width = w1;
    if (L != 0.0f)
    {
        if (wave == 2)
        {
            if (wrapped)
                edges.add (-2.0f * L, ago);
            out += L * (2.0f * p1 - 1.0f);
        }
        else
        {
            if (wrapped)
            {
                // Low by the cycle's end (the width is at most 95 %), high again from its start: the fall before the
                // wrap if the last sample was still high, the rise at it, a fall after it if the new width is passed.
#ifdef NECRONOMICON_SP16
                // The PWM width rises with SUB 1 on each side of the wrap. Use
                // the old divisor before the wrap and the new one after it.
                if (p0 < w0)
                {
                    const float speed = wave == 1 ? 1.0f - 2.0f * pwmDepth * oldInv : 1.0f;
                    edges.add (-2.0f * L, clampf (1.0f - (w0 - p0) / (dt * speed), ago, 1.0f));
                }
                edges.add (2.0f * L, ago);
                if (p1 >= w1)
                {
                    const float speed = wave == 1 ? 1.0f - 2.0f * pwmDepth * o.inv[0] : 1.0f;
                    edges.add (-2.0f * L, clampf ((p1 - w1) / (dt * speed), 0.0f, ago));
                }
#else
                if (p0 < w0)
                    edges.add (-2.0f * L, (p0 + dt - w0) / dt);
                edges.add (2.0f * L, ago);
                if (p1 >= w1)
                    edges.add (-2.0f * L, (p1 - w1) / dt);
#endif
            }
            else if (p0 < w0 && p1 >= w1)
                edges.add (-2.0f * L, (p1 - w1) / ((p1 - w1) - (p0 - w0)));
            out += L * (p1 < w1 ? 1.0f : -1.0f);
        }
    }
    return out;
}

// --- Ladder filter -----------------------------------------------------------------------------------------------
// Four one-pole stages in trapezoidal form with the feedback solved without delay, and one tanh on the input, which
// keeps self-oscillation bounded and gives the ladder's overdrive. The low pass is the fourth stage.
struct Ladder
{
    float s[4] {};

    float process (float x, float G, float k)
    {
        const float B = 1.0f - G;
        // y4 = G^4 u + S: S from the stages' states, u the stage input after the feedback.
        const float S = B * (s[3] + G * (s[2] + G * (s[1] + G * s[0])));
        const float G2 = G * G;
        const float u = tanhFast ((x - k * S) / (1.0f + k * G2 * G2));
        float y = u;
        for (int i = 0; i < 4; ++i)
        {
            const float v = (y - s[i]) * G;
            y = v + s[i];
            s[i] = y + v;
        }
        return y;
    }
};

// --- Output decimator -------------------------------------------------------------------------------------------
#ifdef NECRONOMICON_SP16
// A 45-tap low pass at twice the host rate. The transition starts below Nyquist so the
// loudest upper partials of the saturated voice do not fold back into the top octave.
// The 22-sample delay plus two samples for the oscillator edges preserves the original
// 24 inner samples of delay. Three leading zeros align the window for four-wide reads.
struct Decimator
{
    static constexpr int length = 48;
    // k = -22..22. For s(k) = sin(0.45 pi k) / (pi k), s(0) = 0.45, window
    // s(k) + (2s(k) - s(k-1) - s(k+1))/12 with Kaiser beta 6, radius 23.
    // This offsets the extra sinc^2 roll-off of the cubic edges to second order.
    // Normalize the sum to one. The ratios are fixed at every host sample rate.
    alignas (16) static constexpr float coeff[length] = {
         0.000000000e+00f,  0.000000000e+00f,  0.000000000e+00f, -1.430129686e-04f,
        -8.031150608e-04f, -9.248364280e-06f,  1.871927455e-03f,  8.549770273e-04f,
        -3.299332831e-03f, -2.971295761e-03f,  4.596875462e-03f,  6.915484571e-03f,
        -4.801056882e-03f, -1.300766229e-02f,  2.439207322e-03f,  2.111329172e-02f,
         4.502332207e-03f, -3.049581602e-02f, -1.890853062e-02f,  3.974628662e-02f,
         4.634682996e-02f, -4.639258245e-02f, -1.054119609e-01f,  3.824251401e-02f,
         3.233971061e-01f,  4.724335634e-01f,  3.233971061e-01f,  3.824251401e-02f,
        -1.054119609e-01f, -4.639258245e-02f,  4.634682996e-02f,  3.974628662e-02f,
        -1.890853062e-02f, -3.049581602e-02f,  4.502332207e-03f,  2.111329172e-02f,
         2.439207322e-03f, -1.300766229e-02f, -4.801056882e-03f,  6.915484571e-03f,
         4.596875462e-03f, -2.971295761e-03f, -3.299332831e-03f,  8.549770273e-04f,
         1.871927455e-03f, -9.248364280e-06f, -8.031150608e-04f, -1.430129686e-04f
    };
    float history[2 * length] {};
    int at = 0, quiet = 0;

    void design() { clear(); }
    void clear()
    {
        std::memset (history, 0, sizeof (history));
        at = quiet = 0;
    }

    bool silent() const { return quiet >= length / 2; }

    float push (float a, float b)
    {
        history[at] = history[at + length] = a;
        history[at + 1] = history[at + length + 1] = b;
        const float* w = history + at + 2;
        at = at + 2 == length ? 0 : at + 2;
        quiet = (a == 0.0f && b == 0.0f) ? std::min (quiet + 1, length / 2) : 0;
#if defined(__arm__) && defined(__ARM_NEON)
        float32x4_t sum = vmulq_f32 (vld1q_f32 (w), vld1q_f32 (coeff));
        for (int i = 4; i < length; i += 4)
            sum = vmlaq_f32 (sum, vld1q_f32 (w + i), vld1q_f32 (coeff + i));
        const auto pair = vadd_f32 (vget_low_f32 (sum), vget_high_f32 (sum));
        return vget_lane_f32 (pair, 0) + vget_lane_f32 (pair, 1);
#else
        float sum[4] {};
        for (int i = 0; i < length; ++i)
            sum[i % 4] += w[i] * coeff[i];
        return (sum[0] + sum[2]) + (sum[1] + sum[3]);
#endif
    }
};
#else
// --- Half-band decimator ------------------------------------------------------------------------------------------
// From twice the host's rate to its rate: a 47-tap Kaiser-windowed half-band FIR. Its even taps are zero but the
// centre, so a frame costs 12 multiplies: flat to about 19 kHz at 48 kHz, about 80 dB down from 29 kHz.
//   y[m] = 0.5 a[m-11] + sum_i h(2i+1) (b[m-11+i] + b[m-12-i]),  a = x[2m], b = x[2m+1]
struct Decimator
{
    static constexpr int half = 12;
    float coeff[half] {};
    float odd[4 * half] {};  // the last 2*half b samples, written twice so a window reads straight
    float even[half] {};     // the last half a samples
    int at = 0, evenAt = 0, quiet = 0;

    void design()
    {
        const double beta = 8.0;
        auto bessel = [] (double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k)
                term *= (x / (2.0 * k)) * (x / (2.0 * k)), sum += term;
            return sum;
        };
        const int edge = 4 * half - 1; // the outermost tap's distance is 2*half-1; the window spans +-(2*half)
        double total = 0.0, h[half];
        for (int i = 0; i < half; ++i)
        {
            const int k = 2 * i + 1;
            const double t = (double) k / (double) (edge + 1) * 2.0;
            const double w = bessel (beta * std::sqrt (std::max (0.0, 1.0 - t * t))) / bessel (beta);
            h[i] = std::sin (M_PI * k / 2.0) / (M_PI * k) * w;
            total += 2.0 * h[i];
        }
        for (int i = 0; i < half; ++i) // the odd taps sum to exactly 0.5: unity at DC
            coeff[i] = (float) (h[i] * 0.5 / total);
        clear();
    }
    void clear()
    {
        std::memset (odd, 0, sizeof (odd));
        std::memset (even, 0, sizeof (even));
        at = evenAt = 0;
        quiet = 0;
    }
    bool silent() const { return quiet >= 2 * half + 1; }
    float push (float a, float b)
    {
        constexpr int len = 2 * half;
        odd[at] = odd[at + len] = b;
        even[evenAt] = a;
        quiet = (a == 0.0f && b == 0.0f) ? std::min (quiet + 1, 2 * half + 1) : 0; // held at silent(): never overflows
        const float* w = odd + at + 1; // w[0] .. w[len-1]: b[m-len+1] .. b[m]
        float sum = 0.0f;
        for (int i = 0; i < half; ++i)
            sum += coeff[i] * (w[half + i] + w[half - 1 - i]);
        evenAt = evenAt + 1 == half ? 0 : evenAt + 1;
        const float centre = even[evenAt]; // the oldest: a[m-11]
        at = at + 1 == len ? 0 : at + 1;
        return sum + 0.5f * centre;
    }
};
#endif

// --- Engine -------------------------------------------------------------------------------------------------------
// A clock less than this many frames away is due now. CLAP gives the song's place in steps of 2^-31 beats, which
// at 48 kHz is about 1e-5 frames: a clock that falls on a block's first frame could otherwise come a frame late, by
// how the host's rounding fell for that block, so the sound would depend on the block size.
constexpr double clockSlack = 1.0e-3;
// A place moved by less than a 64th note (in quarters: hdslaveOS's own jump tolerance) is not a jump. hdslaveOS works
// the place out from its ticks, so it is not quite a straight line from block to block (a swung tick, a tick on a
// block's edge, MTC's trim: up to 0.0021 of a quarter), and a plug-in two tracks play is run twice a block (its second
// call told a block on, the next block's first a block back).
constexpr double jumpBeats = 1.0 / 16.0;
// CLAP rounds the place to 2^-31 beats: a move told as exactly a 64th note can read a hair over it.
constexpr double jumpSlack = 1.0e-9;

class Engine
{
public:
    void prepare (double hostRate, uint32_t)
    {
        if (! (hostRate > 0.0) || ! std::isfinite (hostRate))
            hostRate = 48000.0;
        rate = hostRate;
        inner = (float) (2.0 * hostRate);
        invInner = 1.0f / inner;
        maxDt = std::min (0.45f, vcoHighestHz * invInner);
        decimator.design();
        reset();
    }

    void reset()
    {
        vcfEg = vcaEg = Envelope {};
        vco[0] = vco[1] = Vco {};
        vco[1].phase = 0.37f; // the two VCOs never start in step
        filter = Ladder {};
        decimator.clear();
        mixHeld = 0.0f;
#ifdef NECRONOMICON_SP16
        mixPast = mixFuture = 0.0f;
        softness = 0.0f;
#endif
        dtFrom[0] = dtFrom[1] = gainFrom = std::nanf (""); // nothing worked out yet (and the rate may have changed)
        egFrom[0] = egFrom[1] = egFrom[2] = egFrom[3] = std::nanf ("");
        tick = 0;
        playing = regridWanted = resetWanted = false;
        lastClock = -1;
        reached = -1.0e300;
        rhythmPosition = 0;
        origin = 0;
#ifdef NECRONOMICON_SP16
        screenHits = 0;
        screenHome = true;
        tail = {};
#endif
        countedGrid = clockBeats();
        now = 0;
        clockedAt = -(int64_t (1) << 40); // no clock played yet
        clockedLoud = false;
        for (int s = 0; s < 2; ++s)
            step[s] = 0, fresh[s] = true, shown[s] = -1;
        held = loadedOver = 0;
        outlived = false;
        transpose = 0.0f;
        gated = silenced = false;
        retarget();
        for (int i = 0; i < smoothed; ++i)
            smooth[i] = target[i];
        moving = false;
        vco[0].takeDivisors(), vco[1].takeDivisors();
        applyGate();
    }

    // A parameter's value, from the frame the next render starts.
    void set (uint32_t id, float v)
    {
        if (id >= ParamId::count || knob[id] == v)
            return;
        knob[id] = v;
#ifdef NECRONOMICON_SP16
        if (id == ParamId::run || id == ParamId::egMode) softness = 0.0f;
        if (id == ParamId::run || id == ParamId::clockDiv) screenHits = 0;
        if (id == ParamId::run)
        {
            if (v < .5f) shown[0] = shown[1] = -1;
            else if (playing) syncWheelClock();
        }
        if (id >= ParamId::rhythm1 && id <= ParamId::rhythm4)
            screenHits &= ~(15u << (4 * (id - ParamId::rhythm1)));
#endif
        dirty = true;
        if (id == ParamId::clockDiv)
            regridWanted = true;
        if (id == ParamId::egMode)
        {
            silenced = false;
            if (egMode() == 2)
                dropOutlived(); // the drone is no longer that note
            applyGate(); // Hold: both EGs to the top and there they stay; out of Hold, they decay
        }
    }

    // Reset: both sequencers to step 1 and the rhythm generators to their start, from the next clock. Next: both
    // sequencers on a step, without the EGs. Both end a step pad's step. Trigger: both EGs, without moving (in EG:
    // Hold, only sounds the drone again after a panic).
    void press (uint32_t id)
    {
        if (id == ParamId::reset)
        {
            for (int s = 0; s < 2; ++s)
                step[s] = 0, fresh[s] = true, shown[s] = -1;
            rhythmPosition = 0;
#ifdef NECRONOMICON_SP16
            screenHits = 0;
            screenHome = true;
#endif
            resetWanted = playing; // the generators count again from the next clock (on the grid it falls on)
            snapPitch();
        }
        else if (id == ParamId::next)
        {
            for (int s = 0; s < 2; ++s)
                step[s] = (step[s] + 1) & 3, shown[s] = -1;
            snapPitch();
        }
        else // Trigger: sounds again after a panic, in Hold by gating the drone back on
        {
#ifdef NECRONOMICON_SP16
            tail = {}; // Trigger now owns the envelope.
            clearAccent();
#endif
            silenced = false;
            if (outlived)
                snapPitch();
            if (egMode() == 2)
                applyGate();
            else
                vcfEg.trigger(), vcaEg.trigger();
        }
    }

    // A MIDI note. While Run is on every key is a step pad (padOf in params.h): pads A01-A16 are keys 36-51 (the
    // plug-in's drum map has hdslaveOS play them so whatever the octave, key or scale), and the banks above and below
    // play the same sixteen an octave a bank higher or lower (three up, two down at most). The steps: 36-39 Seq 1's
    // steps 1-4, 40-43 Seq 2's, 44-51 the same again. A step pad shows its step on that sequencer's outputs as the
    // sequencer stepping onto it would (the step's value, quantized, at the current transposition, plus its bank's
    // octaves), without moving the sequencer, until that sequencer's next step at a clock, Reset, Next, or a Play or jump lining the steps up with the song again; and it starts both EGs as Trigger does (in
    // EG: Hold, no new attack: the drone moves, and sounds again after a panic). One-shot: it holds no gate and never transposes,
    // and it never joins the keys held below, so its note off finds nothing to end (only the same key held as a note
    // before Run went on, which that off lets go of).
    // With Run off, every note: both VCOs move by its distance from middle C (the panel's 1 V/octave input, normalled
    // to both) and stay there after it ends; the EGs start and hold at the top while any note is down. The last note
    // held wins. The lasting selection and transpose are MPC behaviour.
#ifdef NECRONOMICON_SP16
    // A pad temporarily overrides one row. A keyboard note transposes both.
    // Neither role latches on the SP-16. Preserve the key as sent by the host
    // so a release can identify its target even after Run or the bank changes.
    struct Note
    {
        int key = -1;
        int32_t id = -1;
        int channel = -1;
        bool matches (int k, int32_t n, int ch) const
        {
            return key >= 0 && (k < 0 || key == k) && (n < 0 || id == n) && (ch < 0 || channel == ch);
        }
    };

    void noteOn (int key, int32_t noteId = -1, int channel = 0)
    {
        silenced = false;
        clearAccent();
        const Note note { key, noteId, channel };
        if (knob[ParamId::run] >= 0.5f)
        {
            const PadKey pad = padOf (key);
            const int s = (pad.slot >> 2) & 1;
            padNote[s] = tail = note;
            shown[s] = pad.slot & 3;
            shownAt[s] = (int64_t) now;
            shownShift[s] = (float) pad.shift;
            snapPitch();
            if (egMode() != 2)
                vcfEg.trigger(), vcaEg.trigger();
            else
                applyGate();
            return;
        }
        // A new note, even on the same key. A wildcard off releases every
        // matching copy, while an id-specific off removes just that note.
        if (held == maxHeld)
        {
            std::memmove (keys, keys + 1, sizeof (Note) * (maxHeld - 1));
            --held;
        }
        keys[held++] = tail = note;
        outlived = false;
        transpose = (float) (key - middleC);
        snapPitch();
        vcfEg.trigger(), vcaEg.trigger();
        applyGate();
    }

    void noteOff (int key, int32_t noteId = -1, int channel = -1)
    {
        bool returned = false;
        for (int s = 0; s < 2; ++s)
            if (shown[s] >= 0 && padNote[s].matches (key, noteId, channel))
                shown[s] = -1, returned = true;
        int kept = 0;
        for (int i = 0; i < held; ++i)
            if (! keys[i].matches (key, noteId, channel))
                keys[kept++] = keys[i];
        if (kept != held)
        {
            // The last key's own decay can ring at its pitch. As with a key
            // held across a load, the next attack uses the patch's pitch.
            letGo (kept, 0);
            if (held > 0)
            {
                if (tail.matches (key, noteId, channel)) tail = keys[held - 1];
                const float pitch = float (keys[held - 1].key - middleC);
                if (pitch != transpose) transpose = pitch, returned = true;
            }
            applyGate();
        }
        if (returned) snapPitch();
    }

    void allNotesOff() { noteOff (-1); }

    void choke (int key, int32_t noteId = -1, int channel = -1)
    {
        // A late choke for a superseded one-shot cannot own the new attack.
        const bool matched = tail.matches (key, noteId, channel);
        const bool unkeyed = tail.key < 0 && noteId < 0 && (key < 0 || egMode() == 2);
        const int was = held;
        noteOff (key, noteId, channel);
        if (held == 0 && (matched || unkeyed || (was > 0 && tail.key < 0)))
            panic (false);
    }
#else
    void noteOn (int key)
    {
        silenced = false; // a fresh note sounds again after a panic
        if (knob[ParamId::run] >= 0.5f)
        {
            const PadKey pad = padOf (key);
            const int s = (pad.slot >> 2) & 1;
            shown[s] = pad.slot & 3;
            shownAt[s] = (int64_t) now;
            shownShift[s] = (float) pad.shift;
            snapPitch();
            if (egMode() != 2)
                vcfEg.trigger(), vcaEg.trigger();
            else
                applyGate();
            return;
        }
        noteOff (key);
        if (held == maxHeld)
            std::memmove (keys, keys + 1, sizeof (int) * (maxHeld - 1)), --held, loadedOver = std::max (loadedOver - 1, 0);
        keys[held++] = key;
        outlived = false;
        transpose = (float) (key - middleC);
        snapPitch();
        vcfEg.trigger(), vcaEg.trigger();
        applyGate();
    }
    void noteOff (int key)
    {
        int kept = 0, before = 0;
        for (int i = 0; i < held; ++i)
            if (keys[i] != key)
                keys[kept++] = keys[i], before += i < loadedOver;
        if (kept == held)
            return;
        letGo (kept, before);
        if (held > 0 && transpose != (float) (keys[held - 1] - middleC))
        {
            transpose = (float) (keys[held - 1] - middleC);
            snapPitch();
        }
        applyGate();
    }
    void allNotesOff()
    {
        letGo (0, 0);
        applyGate();
    }

    // A choke of one key (a host's choke group, or hdslaveOS's silence key by key): the key ends as a note off does,
    // and once no key is held the voice stops at once, as All Sound Off stops it (the sound was that key's, or a step's,
    // a pad's or EG: Hold's own). A key under another one still held only leaves the held list. (hdslaveOS sends CC 120
    // itself straight after its chokes, so there the end is the same as it was.)
    void choke (int key)
    {
        noteOff (key);
        if (held == 0)
            panic();
    }
#endif

    // A state or preset was loaded: it starts from the patch as saved, so the transposition a released note left goes (a
    // note still held keeps its pitch until it is let go and has rung out: letGo). Over a sound still ringing the pitch
    // eases there, as every loaded value does.
    void loaded()
    {
#ifdef NECRONOMICON_SP16
        clearAccent();
        if (shown[0] >= 0 || shown[1] >= 0)
        {
            shown[0] = shown[1] = -1;
            dirty = true; // a patch never inherits a transient pad or its bank
        }
#endif
        loadedOver = held;
        outlived = held == 0;
        dropOutlived();
    }

    // All Sound Off (CC 120, a wildcard choke): silence at once, EG: Hold's drone included — both EGs to
    // rest and the filter and decimator emptied, and the gate stays off until a note, Trigger or an EG-mode
    // change sounds again. Sequencer clocks in EG: On are not gated on `silenced`: while playing, the next
    // step sounds again. (All Notes Off above only ends held notes, as it should.)
#ifdef NECRONOMICON_SP16
    void panic (bool all = true)
    {
        clearAccent();
        tail = {};
        if (all && (shown[0] >= 0 || shown[1] >= 0))
            shown[0] = shown[1] = -1, dirty = true;
        letGo (0, 0);
        dropOutlived();
#else
    void panic()
    {
        letGo (0, 0);
#endif
        silenced = true;
        gated = false;
        vcfEg.gate = vcaEg.gate = false;
        vcfEg.value = vcaEg.value = 0.0f;
        vcfEg.stage = vcaEg.stage = Envelope::rest;
        filter = Ladder {};
        decimator.clear();
        mixHeld = 0.0f;
#ifdef NECRONOMICON_SP16
        mixPast = mixFuture = 0.0f;
#endif
    }

    // A single snapshot for the screen. Both sequencers may advance on the same clock.
    uint64_t screenPosition() const
    {
#ifdef NECRONOMICON_SP16
        const int a = shown[0] >= 0 ? shown[0] : step[0];
        const int b = shown[1] >= 0 ? shown[1] : step[1];
        return (uint64_t (rhythmPosition) << 4) | uint64_t ((b << 2) | a);
#else
        return (uint64_t (rhythmPosition) << 4) | uint64_t ((step[1] << 2) | step[0]);
#endif
    }

#ifdef NECRONOMICON_SP16
    uint16_t wheelHits() const { return playing ? screenHits : 0; }

    // Read only. The dial uses the same grid and most recent clock as the sequencers, including a
    // mid-song Reset. Clamp a transport correction until the next clock catches up.
    unsigned clockFraction (unsigned previous, bool visible) const
    {
        if (screenHome) return 0;
        if (! visible || ! playing || knob[ParamId::run] < .5f) return previous;
        if (resetWanted || lastClock < origin) return 0;
        const double grid = clockBeats();
        double part;
        if (knob[ParamId::swing] <= 0.5f && knob[ParamId::humanize] == 0.0f)
            part = position / grid - double (lastClock);
        else
        {
            const double from = tickBeat (lastClock, grid);
            part = (position - from) / (tickBeat (lastClock + 1, grid) - from);
        }
        return part > 0 ? unsigned (std::min (part * 4096.0, 4095.0)) : 0;
    }
#endif

    // Where the sequence's own count is: for a host that gives no song position (0 when it last stopped).
    double ownPosition() const { return playing ? position : 0.0; }

    // The host's transport at the start of a process call of `frames`.
    void transport (bool isPlaying, double beats, double bpm, uint32_t frames)
    {
        perFrame = bpm / 60.0 / rate;
        if (! (perFrame > 0.0) || ! std::isfinite (perFrame)) // a hostile tempo must never hang render()
            perFrame = 120.0 / 60.0 / rate;
        const double window = (double) std::max (frames, lastBlock); // how late a wrap inside a block can be seen
        lastBlock = frames;
        if (! isPlaying)
        {
            playing = false;
            return;
        }
        // A Play, or a place other than where the last block ended by more than a block and a 64th note (a jump, a
        // loop going round): line up again. Less than that is drift (a tempo change inside the last block, the host's
        // place off its line), followed as it is: the clocks already played are not played again (a step back holds
        // them until the song is past them again), one passed is played at once.
        const double moved = std::fabs (beats - position);
        if (! playing)
            relocate (beats, 128.0, false); // Play: a fixed tolerance (the host's own block), never this call's size
        else if (moved > 0.5 * perFrame && moved >= window * perFrame && moved > jumpBeats + jumpSlack)
            relocate (beats, window, true);
        else if (beats < position)
            reached = std::max (reached, position); // held: where the clocks got to, for a Clock Div change meanwhile
        playing = true;
        position = beats;
    }

    void render (float* left, float* right, uint32_t frames)
    {
        while (frames > 0)
        {
            uint32_t run = frames;
            if (playing)
            {
                if (regridWanted)
                    regrid();
#ifdef NECRONOMICON_SP16
                const double next = tickBeat (lastClock + 1, clockBeats());
#else
                const double next = (double) (lastClock + 1) * clockBeats();
#endif
                const double ahead = (next - position) / perFrame;
                if (ahead <= clockSlack)
                {
                    ++lastClock;
                    clock (lastClock);
                    continue;
                }
#if defined(__arm__) && defined(NECRONOMICON_SP16)
                const double until = ahead - clockSlack;
                if (until < (double) run)
                {
                    const uint32_t c = until > 0.0 ? (uint32_t) until : 0u;
                    run = (double) c < until ? c + 1 : c;
                }
#else
                const double untilClock = std::ceil (ahead - clockSlack);
                if (untilClock < (double) run)
                    run = (uint32_t) untilClock;
#endif
            }
            sound (left, right, run);
            now += run;
            if (playing)
                position += run * perFrame;
            left += run;
            if (right)
                right += run;
            frames -= run;
        }
    }

private:
    // --- Sequencers ---
    double clockBeats() const { return clockDivBeats[(int) knob[ParamId::clockDiv]]; }
    int egMode() const { return (int) knob[ParamId::egMode]; }

    // The generators routed to sequencer s, and how they combine.
    Routing routing (int s) const
    {
        Routing r;
        const uint32_t to = s == 0 ? ParamId::rhythm1Seq1 : ParamId::rhythm1Seq2;
        for (int g = 0; g < 4; ++g)
            if (knob[to + g] >= 0.5f)
                r.divisor[r.count++] = std::max (1, (int) knob[ParamId::rhythm1 + g]);
        r.exclusive = knob[ParamId::rhythmLogic] >= 0.5f;
        return r;
    }

#ifdef NECRONOMICON_SP16
    // Swing divides each pair of ticks. Small signed offsets repeat every
    // 64 ticks, with each group of 16 anchored. Both rows and the wheel phase
    // use this same position, never a running sum of rounded frame counts.
    double tickBeat (int64_t k, double grid) const
    {
        const double straight = double (k) * grid;
        const double swing = knob[ParamId::swing];
        const double ms = knob[ParamId::humanize];
        if (swing <= 0.5 && ms == 0.0) return straight;
        const double delay = (k & 1) && swing > 0.5 ? (2.0 * swing - 1.0) * grid : 0.0;
        static constexpr int8_t pushPull[64] {
            0, -32,  47, -71,   8,  76, -53,  31, -64,  29,  94, -23, -38,  57, -86,  21,
            0,  64, -36,  17, -56, -88,  45, -14,  78, -65,  34,  93, -23, -47,  13, -77,
            0, -51,  32,  83, -27,  13, -92,  68,  29, -46, -15,  54,  71, -84,  41, -31,
            0,  22, -64, -43,  69, -18,  80, -37, -41,  97, -25,  58, -83,  46,  24, -72
        };
        // Limit the displacement on very fast clocks so adjacent ticks stay ordered.
        const double amount = std::min (0.08 * grid, ms * 0.001 * rate * perFrame);
        return straight + delay + amount * (0.01 * pushPull[unsigned (k) & 63u]);
    }

    // A shifted tick can straddle the nominal grid in either direction.
    // One neighbour on each side suffices, even at the maximum settings.
    int64_t tickAtOrBefore (double beats, double grid) const
    {
        const int64_t k = (int64_t) std::floor (beats / grid + 1.0e-9);
        const double limit = beats + grid * 1.0e-9;
        if (tickBeat (k, grid) > limit) return k - 1;
        if (tickBeat (k + 1, grid) <= limit) return k + 1;
        return k;
    }

    // Two consecutive top crossings per wheel, two route bits each. A cancelled
    // crossing advances the history too, but cannot start a wave or light a jewel.
    uint16_t screenHits = 0;
    bool screenHome = true;
    // After changing grids or resuming Run, use the same grid for the whole
    // and fractional parts even before the first clock on that grid.
    void syncWheelClock()
    {
        if (resetWanted || knob[ParamId::run] < .5f) return;
        rhythmPosition = std::max<int64_t> (0, lastClock - origin);
        screenHome = lastClock < origin;
    }
    void recordHits (int64_t n, unsigned rows)
    {
        for (int g = 0; g < 4; ++g)
        {
            const unsigned shift = 4 * g;
            if (! rows && ! (screenHits & (15u << shift))) continue;
            if (n % std::max (1, int (knob[ParamId::rhythm1 + g]))) continue;
            const unsigned sends = (knob[ParamId::rhythm1Seq1 + g] >= .5f ? 1u : 0u)
                                 | (knob[ParamId::rhythm1Seq2 + g] >= .5f ? 2u : 0u);
            const unsigned last = (screenHits >> shift) & 3;
            screenHits = uint16_t ((screenHits & ~(15u << shift)) | ((last * 4 + (rows & sends)) << shift));
        }
    }
#endif

#ifdef NECRONOMICON_SP16
    // The row gives each step a role. A second contour moves against that row,
    // so even a string of equal pitches has a different stress on later passes.
    // Derive both from the musical position. No random state or clock offset.
    float softness = 0.0f;
    void clearAccent()
    {
        if (softness != 0.0f)
            softness = 0.0f, dirty = true;
    }

    void accentHit (int64_t n, unsigned rows)
    {
        if (knob[ParamId::accentDepth] == 0.0f || egMode() != 1)
        {
            softness = 0.0f;
            return;
        }
        // 0 = full strength. Roll leads on one, Push on two, Lift on four,
        // and Echo pairs each strong note with a softer answer.
        static constexpr float shapes[][4] {
            { 0.00f, 0.94f, 0.42f, 0.22f },
            { 0.58f, 0.00f, 0.96f, 0.28f },
            { 0.74f, 0.46f, 0.32f, 0.00f },
            { 0.00f, 0.76f, 0.15f, 1.00f },
        };
        static_assert (std::size (shapes) == std::size (accentChoices));
        const auto& shape = shapes[(int) knob[ParamId::accentShape]];
        const float a = shape[step[0]], b = shape[step[1]];
        // Both rows share one pair of envelopes. Let the stronger hit lead.
        const float row = rows == 3 ? std::min (a, b) : (rows == 1 ? a : b);
        static constexpr float phrase[16] {
            0.00f, 0.48f, 0.95f, 0.23f, 0.72f, 0.32f, 0.08f, 0.82f,
            0.36f, 0.91f, 0.15f, 0.57f, 0.25f, 0.54f, 1.00f, 0.09f
        };
        const unsigned t = unsigned (n) & 63u;
        const unsigned phase = (t + 5 * (t >> 4)) & 15u;
        softness = 0.60f * row + 0.40f * phrase[phase];
    }
#endif

    // Clock k from the song's top: each sequencer one of whose generators fires (by the logic) moves on a step, the
    // first after a Play, a jump or Reset playing the step it is on; then the EGs start (EG: On).
    void clock (int64_t k)
    {
        if (resetWanted)
            origin = k, resetWanted = false;
        clockedAt = (int64_t) now, clockedLoud = false;
        const int64_t n = k - origin;
#ifdef NECRONOMICON_SP16
        unsigned firedRows = 0;
#endif
        if (knob[ParamId::run] < 0.5f || n < 0)
            return;
        rhythmPosition = n;
#ifdef NECRONOMICON_SP16
        screenHome = false;
#endif
        bool moved = false;
        for (int s = 0; s < 2; ++s)
            if (pulseAt (routing (s), n))
            {
#ifdef NECRONOMICON_SP16
                firedRows |= 1u << s;
#endif
                if (fresh[s])
                    fresh[s] = false;
                else
                    step[s] = (step[s] + 1) & 3;
                shown[s] = -1; // a step pad's step gives way to the sequencer's
                moved = true;
            }
#ifdef NECRONOMICON_SP16
        recordHits (n, firedRows);
#endif
        if (! moved)
            return;
#ifdef NECRONOMICON_SP16
        if (egMode() == 1) tail = {};
        accentHit (n, firedRows);
#endif
        snapPitch();
        if (egMode() == 1)
            vcfEg.trigger(), vcaEg.trigger(), clockedLoud = true;
    }

    void relocate (double beats, double window, bool jumped)
    {
        // A Play or a jump ends a step pad's step: the song's place decides now. A pad that arrived in this
        // very block (its events come before the transport) is the exception: it holds until the next clock.
        for (int s = 0; s < 2; ++s)
            if (shownAt[s] < (int64_t) now)
                shown[s] = -1;
        const double grid = clockBeats();
#ifdef NECRONOMICON_SP16
        const int64_t b = tickAtOrBefore (beats, grid);
        const double late = (beats - tickBeat (b, grid)) / perFrame;
#else
        const int64_t b = (int64_t) std::floor (beats / grid + 1.0e-9);
        const double late = (beats - (double) b * grid) / perFrame; // frames since the host's clock b
#endif
        origin = 0;
        regridWanted = resetWanted = false;
#ifdef NECRONOMICON_SP16
        screenHits = 0;
        if (knob[ParamId::run] >= .5f) screenHome = false;
#endif
        countedGrid = grid;
        reached = -1.0e300;
        // A jump whose clock b fell on the very frame a clock played here: a loop gone round inside a block (the host
        // tells only at the next one, so the clocks ran on past the loop's end; its end is its start). That clock
        // was b: the steps line up with b, and the EGs are not started again, unless the clock played then started
        // nothing and b does.
        if (jumped && std::fabs ((double) ((int64_t) now - clockedAt) - late) <= 2.0)
        {
            lastClock = b;
            if (knob[ParamId::run] < 0.5f)
                return;
            rhythmPosition = std::max<int64_t> (0, b);
            bool sounds = false;
#ifdef NECRONOMICON_SP16
            unsigned firedRows = 0;
#endif
            for (int s = 0; s < 2; ++s)
            {
                const Routing r = routing (s);
                const int64_t c = pulsesUpTo (r, b);
                fresh[s] = c == 0;
                step[s] = c == 0 ? 0 : (int) ((c - 1) & 3);
                const bool fired = b >= 0 && pulseAt (r, b);
                sounds |= fired;
#ifdef NECRONOMICON_SP16
                if (fired) firedRows |= 1u << s;
#endif
            }
#ifdef NECRONOMICON_SP16
            if (firedRows)
            {
                recordHits (b, firedRows);
                accentHit (b, firedRows);
            }
#endif
            snapPitch();
            if (sounds && ! clockedLoud && egMode() == 1)
            {
#ifdef NECRONOMICON_SP16
                tail = {};
#endif
                vcfEg.trigger(), vcaEg.trigger(), clockedLoud = true;
            }
            return;
        }
        // Just past a clock (less than a block: a Play landing a hair late, a wrap seen early enough): that clock
        // plays at once; further in, the next clock is the first.
        lastClock = b - (late < window ? 1 : 0);
        if (knob[ParamId::run] < 0.5f) // stopped by Run, the sequencers hold their steps through the host's moves
            return;
        rhythmPosition = std::max<int64_t> (0, lastClock);
        // The steps the song's place puts each sequencer on, as if it had played from the top.
        for (int s = 0; s < 2; ++s)
        {
            const int64_t c = pulsesUpTo (routing (s), lastClock);
            fresh[s] = c == 0;
            step[s] = c == 0 ? 0 : (int) ((c - 1) & 3);
        }
        snapPitch();
    }

    // Clock Div changed: count clocks on the new grid from here, without a burst of them. A clock of the new grid
    // due on this frame (in the last frame's time) still plays; a Reset keeps its moment: the generators count from
    // the first clock of the new grid at or after it.
    void regrid()
    {
        const double grid = clockBeats();
        // From where the clocks got to: while the place is held behind them, not the place.
#ifdef NECRONOMICON_SP16
        lastClock = tickAtOrBefore (std::max (position, reached) - perFrame * (1.0 - clockSlack), grid);
        if (origin != 0)
        {
            const double restart = tickBeat (origin, countedGrid);
            origin = tickAtOrBefore (restart, grid);
            if (tickBeat (origin, grid) + grid * 1.0e-9 < restart) ++origin;
        }
#else
        lastClock = (int64_t) std::floor ((std::max (position, reached) - perFrame * (1.0 - clockSlack)) / grid + 1.0e-9);
        if (origin != 0)
            origin = (int64_t) std::ceil ((double) origin * countedGrid / grid - 1.0e-9);
#endif
        countedGrid = grid;
        regridWanted = false;
#ifdef NECRONOMICON_SP16
        syncWheelClock();
#endif
    }

    // Keys let go: `kept` are left, the first `before` of them held since before the last load (loadedOver). When the
    // last goes and the pitch was such a key's, its transposition goes too (`outlived`): at once if the VCA is closed or
    // EG: Hold drones on, else with what sounds next (snapPitch), so the note rings out at its own pitch.
    void letGo (int kept, int before)
    {
#ifdef NECRONOMICON_SP16
        if (kept == 0 && held > 0) outlived = true;
#else
        if (kept == 0 && held > 0 && held <= loadedOver) outlived = true;
#endif
        held = kept;
        loadedOver = before;
        if (vcaEg.resting() || egMode() == 2)
            dropOutlived();
    }
    // The pitch eases there, as to a value loaded, unless something lands on it (snapPitch).
    void dropOutlived()
    {
        if (outlived && transpose != 0.0f)
            transpose = 0.0f, dirty = true;
        outlived = false;
    }

    void applyGate()
    {
        const bool g = ! silenced && (egMode() == 2 || held > 0);
        if (g && ! gated)
            vcfEg.trigger(), vcaEg.trigger();
        gated = g;
        vcfEg.gate = vcaEg.gate = g;
    }

    // The step's pitch and divisors from now: a step lands on its note (no glide into it).
    void snapPitch()
    {
        dropOutlived();
        retarget();
        smooth[pitch1] = target[pitch1];
        smooth[pitch2] = target[pitch2];
    }

    // A decay's multiplier a sample: -60 dB over its time. An attack's charge a sample: at the top in `seconds`
    // (charging toward 1.25 times it, the top is reached after ln 5 time constants).
    float decayOf (float seconds) const { return (float) std::exp (-6.907755 / ((double) seconds * inner)); }
    float attackOf (float seconds) const { return (float) (1.0 - std::exp (-1.609438 / ((double) seconds * inner))); }

    // --- Knobs ---
    // What the knobs and the sequencers' steps ask for; the sound eases toward it every 8 frames.
    enum Smoothed { pitch1, pitch2, level1, sub11, sub12, level2, sub21, sub22, cut, res, vcfAmt, gain, smoothed };

    void retarget()
    {
        using namespace ParamId;
#if defined(__arm__) && defined(NECRONOMICON_SP16)
        const int octIdx = (int) knob[seqOct];
        const float octaves = seqOctaves[octIdx < 0 ? 0 : (octIdx > 2 ? 2 : octIdx)];
#else
        const float octaves = stepOctaves (knob[seqOct]);
#endif
        const int mode = (int) knob[quantize];
        const float fine = knob[fineTune] * fineTuneCents / 1200.0f;
        for (int n = 0; n < 2; ++n)
        {
            const uint32_t at = n == 0 ? 0u : 1u; // sequencer n plays VCO n
            const int on = shown[n] >= 0 ? shown[n] : step[n]; // a step pad's step, else the sequencer's
            const float shift = shown[n] >= 0 ? shownShift[n] : 0.0f; // a step pad's bank, in semitones
            const float stepped = knob[(at ? seq2Step1 : seq1Step1) + on] * octaves;
            // The VCO: its knob, the step (when assigned) and the note, quantized together; then Fine Tune.
            const float pitch = knob[at ? vco2Freq : vco1Freq] * vcoOctaves + (knob[at ? seq2Osc : seq1Osc] >= 0.5f ? stepped : 0.0f)
                              + (transpose + shift) * (1.0f / 12.0f);
            target[pitch1 + n] = std::log2 (vcoLowHz) + quantizePitch (pitch, mode) + fine;
            // Its subs: the knob's divisor, moved by the step when assigned (up: a smaller divisor).
            for (int k = 0; k < 2; ++k)
            {
                int d = (int) knob[(at ? vco2Sub1 : vco1Sub1) + k];
                if (knob[(at ? seq2Sub1 : seq1Sub1) + k] >= 0.5f)
                    d -= (int) std::lround (divisorsPerOctave * stepped);
                vco[n].wanted[k] = std::clamp (d, 1, 16);
            }
            wave[n] = (int) knob[at ? vco2Wave : vco1Wave];
        }
        const uint32_t levels[6] = { vco1Level, vco1Sub1Level, vco1Sub2Level, vco2Level, vco2Sub1Level, vco2Sub2Level };
        for (int i = 0; i < 6; ++i)
            target[level1 + i] = knob[levels[i]] * knob[levels[i]];
        target[cut] = std::log2 (cutoffLowHz) + knob[cutoff] * cutoffOctaves;
        target[res] = knob[resonance] * maxFeedback;
        target[vcfAmt] = knob[vcfEgAmt] * vcfEgOctaves;
        target[gain] = knob[volume] * knob[volume];
        // The EG rates (a pow and an exp each) are worked out again only when their exact knob moves; the
        // expressions are the same, so the sound is unchanged to the bit.
        if (knob[vcfAttack] != egFrom[0]) egFrom[0] = knob[vcfAttack], egRate[0] = attackOf (attackSeconds (egFrom[0]));
        if (knob[vcfDecay] != egFrom[1]) egFrom[1] = knob[vcfDecay], egRate[1] = decayOf (decaySeconds (egFrom[1]));
        if (knob[vcaAttack] != egFrom[2]) egFrom[2] = knob[vcaAttack], egRate[2] = attackOf (attackSeconds (egFrom[2]));
        if (knob[vcaDecay] != egFrom[3]) egFrom[3] = knob[vcaDecay], egRate[3] = decayOf (decaySeconds (egFrom[3]));
        vcfEg.attack = egRate[0];
        vcfEg.decay = egRate[1];
        vcaEg.attack = egRate[2];
        vcaEg.decay = egRate[3];
#ifdef NECRONOMICON_SP16
        // Apply the same easing as knob changes to the level and filter sweep.
        // A softer hit also takes slightly longer to bloom. Leave the clock alone.
        const float shade = softness * knob[accentDepth];
        if (shade > 0.0f)
        {
            target[gain] *= 1.0f - 0.78f * shade;
            target[vcfAmt] *= 1.0f - 0.70f * shade;
            vcaEg.attack *= 1.0f - 0.48f * shade;
        }
#endif
        dirty = false;
        moving = true;
    }

    void sound (float* left, float* right, uint32_t frames)
    {
#if defined(__arm__) && defined(NECRONOMICON_SP16)
        if (! vcaEg.resting())
            updateDt();
#endif
        uint32_t i = 0;
        while (i < frames)
        {
            if (vcaEg.resting() && vcfEg.resting() && decimator.silent())
            {
                // Nothing sounds and nothing is running down: the rest of this run is silence. The knobs need no
                // easing while nothing plays (a step lands on them), so they are taken as they are.
                if (dirty)
                    retarget();
                for (int k = 0; k < smoothed; ++k)
                    smooth[k] = target[k];
                moving = false;
                const uint32_t n = frames - i;
                std::memset (left + i, 0, sizeof (float) * n);
                if (right)
                    std::memset (right + i, 0, sizeof (float) * n);
                tick += n;
                return;
            }
            if ((tick++ & 7) == 0)
            {
                if (dirty)
                    retarget();
                if (moving)
                {
                    // About 1 ms to arrive at 48 kHz: no zipper noise, no lag a hand would notice.
                    float far = 0.0f;
                    for (int k = 0; k < smoothed; ++k)
                    {
                        smooth[k] += (target[k] - smooth[k]) * 0.25f;
                        far = std::max (far, std::fabs (target[k] - smooth[k]));
                    }
                    if (far < 1.0e-5f)
                    {
                        for (int k = 0; k < smoothed; ++k)
                            smooth[k] = target[k];
                        moving = false;
                    }
#if defined(__arm__) && defined(NECRONOMICON_SP16)
                    if (! vcaEg.resting())
                        updateDt();
#endif
                }
            }
            float y;
            if (vcaEg.resting() && decimator.silent())
            {
                // The VCA is closed: the VCF EG runs down; the oscillators and filter wait.
                vcfEg.next(), vcfEg.next();
                y = 0.0f;
            }
            else
            {
#if defined(__arm__) && defined(NECRONOMICON_SP16)
                float ab[2];
                for (int s = 0; s < 2; ++s)
                {
                    ab[s] = voice();
                    asm ("" : "+r"(s));
                }
                const float a = ab[0], b = ab[1];
#else
                const float a = voice(), b = voice();
#endif
#ifdef NECRONOMICON_SP16
                // Round hot peaks at twice the host rate, then filter out the new
                // harmonics. Keep the same ceiling even if the FIR overshoots.
                y = clampf (decimator.push (tanhFast (a), tanhFast (b)), -1.0f, 1.0f) * 0.98f;
#else
                y = tanhFast (decimator.push (a, b)) * 0.98f;
#endif
            }
            left[i] = y;
            if (right)
                right[i] = y;
            ++i;
        }
    }

#if defined(__arm__) && defined(NECRONOMICON_SP16)
    [[gnu::always_inline]] void updateDt()
    {
        for (int n = 0; n < 2; ++n)
            if (smooth[pitch1 + n] != dtFrom[n])
                dtFrom[n] = smooth[pitch1 + n], dt[n] = clampf (exp2Fast (dtFrom[n]) * invInner, 1.0e-6f, maxDt);
    }
#endif

    [[gnu::always_inline]] float voice()
    {
        const float eVcf = vcfEg.next();
        if (vcaEg.resting())
            return 0.0f;
        const float eVca = vcaEg.next();
#if !(defined(__arm__) && defined(NECRONOMICON_SP16))
        // The two VCOs and their subs, summed at their levels; the sum is finished by the edges'
        // corrections. A VCO's increment, and the filter's gain below, are worked out again only when what they come
        // from moves (the pitch eases only every 8 frames; the cutoff stands still while the VCF EG rests or holds).
        for (int n = 0; n < 2; ++n)
            if (smooth[pitch1 + n] != dtFrom[n])
                dtFrom[n] = smooth[pitch1 + n], dt[n] = clampf (exp2Fast (dtFrom[n]) * invInner, 1.0e-6f, maxDt);
#endif
        Edges edges;
        const float sum = stepVco (vco[0], wave[0], dt[0], &smooth[level1], edges) + stepVco (vco[1], wave[1], dt[1], &smooth[level2], edges);
#ifdef NECRONOMICON_SP16
        const float out = mixPast + edges.past;
        mixPast = mixHeld + edges.before;
        mixHeld = sum + (edges.now + mixFuture);
        mixFuture = edges.future;
#else
        const float out = mixHeld + edges.before;
        mixHeld = sum + edges.now;
#endif
        // The mixer: six levels into one stage that overdrives when they are all up.
        const float mix = tanhFast (0.75f * out);
        // The ladder, its cutoff moved by the VCF EG.
        const float octaves = smooth[cut] + eVcf * smooth[vcfAmt];
        if (octaves != gainFrom)
            gainFrom = octaves, G = onePoleGain (clampf ((float) M_PI * exp2Fast (octaves) * invInner, 0.0005f, 1.2f));
        const float y = filter.process (mix, G, smooth[res]);
        // The VCA (its EG) and Volume.
        return y * eVca * smooth[gain] * 1.6f;
    }

    static constexpr int maxHeld = 16;
    double rate = 48000.0, perFrame = 0.0, position = 0.0;
    double reached = -1.0e300; // the furthest place the clocks got to while the place stepped back (a hold); none
    float inner = 96000.0f, invInner = 1.0f / 96000.0f, maxDt = 0.1f;
    float knob[ParamId::count] {};
    float target[smoothed] {}, smooth[smoothed] {};
    float mixHeld = 0.0f, transpose = 0.0f;
#ifdef NECRONOMICON_SP16
    float mixPast = 0.0f, mixFuture = 0.0f;
#endif
    float dt[2] {}, dtFrom[2] {}, G = 0.0f, gainFrom = 0.0f; // the VCOs' increments and the filter's gain, and what they came from
    float egRate[4] {}, egFrom[4] {}; // the EGs' rates (VCF attack/decay, VCA attack/decay), and their exact knobs
    int wave[2] {};
    bool playing = false, regridWanted = false, resetWanted = false, dirty = true, moving = false, gated = false;
    bool silenced = false; // panic() sounded off: the gate stays off until a note, Trigger or EG change
    bool clockedLoud = false; // the last clock played started the EGs
    bool fresh[2] { true, true };
    int step[2] {};
    int shown[2] { -1, -1 }; // the step a step pad put on each sequencer's outputs (-1: the sequencer's own)
    int64_t shownAt[2] {};   // the frame that pad arrived (a pad in Play's own block survives its relocate)
    float shownShift[2] {};  // that pad's bank: 12 semitones a bank above A (below: negative)
#ifdef NECRONOMICON_SP16
    Note keys[maxHeld] {}, padNote[2] {}, tail {};
#else
    int keys[maxHeld] {};
#endif
    int held = 0;
    int loadedOver = 0;    // how many of them (the first) were held when a state or preset was last loaded
    bool outlived = false; // the last of those is let go: what comes after it plays at the loaded pitch
    int64_t lastClock = -1, origin = 0, rhythmPosition = 0;
    double countedGrid = 0.25;          // the grid lastClock and origin count on
    uint64_t now = 0;                   // frames rendered since prepare()
    int64_t clockedAt = 0;              // the frame the last clock played on
    uint32_t tick = 0, lastBlock = 0;
    Envelope vcfEg, vcaEg;
    Vco vco[2];
    Ladder filter;
    Decimator decimator;
};
} // namespace necronomicon
