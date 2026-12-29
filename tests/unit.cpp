// The engine's own checks, below the CLAP API: the rhythm generators' counting against clock-by-clock counting,
// the quantizer's scales, the subharmonics locked to their VCO, and every oscillator output band-limited.
//   unit
#include "engine.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace
{
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace necronomicon;

void testRhythmCounting()
{
    // pulsesUpTo (by common multiples) against counting each clock, for random routings of up to four generators
    // (divisors 1-16, repeats allowed), both logics, and a range of song places.
    std::mt19937 random (11);
    for (int round = 0; round < 3000; ++round)
    {
        Routing r;
        r.count = (int) (random() % 5);
        for (int i = 0; i < r.count; ++i)
            r.divisor[i] = 1 + (int) (random() % 16);
        r.exclusive = (random() & 1) != 0;
        const int64_t last = round < 2500 ? (int64_t) (random() % 2000) - 3 : (int64_t) (random() % 100000);
        int64_t counted = 0;
        for (int64_t n = 0; n <= last; ++n)
            counted += pulseAt (r, n);
        CHECK (pulsesUpTo (r, last) == counted);
    }
    // XOR: two generators together cancel. 2 and 3 on one sequencer: 2, 3, 4, 8, 9, 10 in the first twelve clocks.
    Routing r;
    r.divisor[0] = 2, r.divisor[1] = 3, r.count = 2, r.exclusive = true;
    const bool want[12] = { false, false, true, true, true, false, false, false, true, true, true, false };
    for (int n = 0; n < 12; ++n)
        CHECK (pulseAt (r, n) == want[n]);
    r.exclusive = false; // OR: 0, 2, 3, 4, 6, 8, 9, 10
    for (int n = 0; n < 12; ++n)
        CHECK (pulseAt (r, n) == (n % 2 == 0 || n % 3 == 0));
}

void testQuantize()
{
    // Off leaves the pitch; 12-ET the nearest semitone; the scales their own notes, in any octave.
    CHECK (quantizePitch (0.3337f, 0) == 0.3337f);
    CHECK (std::fabs (quantizePitch (0.3337f, 1) - 4.0f / 12.0f) < 1e-6f);
    CHECK (std::fabs (quantizePitch (-0.04f, 1) - 0.0f) < 1e-6f);
    // 8-ET: C# rounds to C or D, F# to F or G; never a black key.
    for (float st = -24.0f; st <= 36.0f; st += 0.25f)
    {
        const float q = quantizePitch (st / 12.0f, 2) * 12.0f;
        const int note = ((int) std::lround (q) % 12 + 12) % 12;
        CHECK (std::fabs (q - std::round (q)) < 1e-4f && note != 1 && note != 3 && note != 6 && note != 8 && note != 10);
        CHECK (std::fabs (q - st) <= 1.0f + 1e-4f);
    }
    // 8-JI: the just major scale; a fifth is 3/2, a major third 5/4, the octave above 2/1 times them.
    CHECK (std::fabs (std::exp2 (quantizePitch (7.1f / 12.0f, 4)) - 1.5f) < 1e-5f);
    CHECK (std::fabs (std::exp2 (quantizePitch (1.0f + 3.9f / 12.0f, 4)) - 2.5f) < 1e-5f);
    CHECK (std::fabs (std::exp2 (quantizePitch (-1.0f + 9.2f / 12.0f, 4)) - 5.0f / 6.0f) < 1e-5f);
    // 12-JI: a minor third is 6/5, a tritone 45/32, a minor seventh 16/9.
    CHECK (std::fabs (std::exp2 (quantizePitch (3.0f / 12.0f, 3)) - 1.2f) < 1e-5f);
    CHECK (std::fabs (std::exp2 (quantizePitch (6.0f / 12.0f, 3)) - 45.0f / 32.0f) < 1e-5f);
    CHECK (std::fabs (std::exp2 (quantizePitch (10.0f / 12.0f, 3)) - 16.0f / 9.0f) < 1e-5f);
}

void testSubsLocked()
{
    // A sub at divisor d starts a cycle on every d-th of the VCO's, and only then, whatever the VCO's increment does;
    // a new divisor takes over at the VCO's next cycle and the count restarts if it is past it.
    std::mt19937 random (3);
    for (int wave = 0; wave < 3; ++wave)
        for (int d : { 1, 2, 3, 7, 16 })
        {
            Vco o;
            o.wanted[0] = d, o.wanted[1] = 16;
            o.takeDivisors();
            const float level[3] = { 1.0f, 1.0f, 1.0f };
            int vcoCycles = 0, subCycles = 0;
            Edges edges;
            bool locked = true, bounded = true;
            float lastSub = 0.0f;
            for (int i = 0; i < 200000; ++i)
            {
                const float dt = 0.001f + 0.04f * (float) (random() % 1000) / 1000.0f;
                const float p = o.phase;
                const float out = stepVco (o, wave, dt, level, edges);
                bounded &= std::isfinite (out) && std::fabs (out) <= 3.0f && std::fabs (edges.before) < 4.0f && std::fabs (edges.now) < 4.0f;
#ifdef NECRONOMICON_SP16
                bounded &= std::fabs (edges.past) < 4.0f && std::fabs (edges.future) < 4.0f;
#endif
                edges = {};
                const float sub = ((float) o.count[0] + o.phase) * o.inv[0];
                if (o.phase < p) // the VCO began a cycle
                {
                    ++vcoCycles;
                    if (sub < lastSub)
                        ++subCycles, locked &= vcoCycles % d == 0;
                }
                else
                    locked &= sub >= lastSub;
                lastSub = sub;
            }
            CHECK (locked && bounded && subCycles == vcoCycles / d);
        }
    // A divisor change: from 16 at count 10 to 4, the sub restarts at the VCO's next cycle.
    Vco o;
    o.wanted[0] = o.wanted[1] = 16;
    o.takeDivisors();
    o.count[0] = 10;
    o.phase = 0.99f;
    o.wanted[0] = 4;
    const float level[3] = { 0.0f, 1.0f, 0.0f };
    Edges edges;
    stepVco (o, 2, 0.02f, level, edges);
    CHECK (o.divisor[0] == 4 && o.count[0] == 0 && std::fabs (o.phase - 0.01f) < 1e-6f);
    // The saw's jump from 11/16 to 0 was corrected: -2 * 11/16 at half a sample ago.
#ifdef NECRONOMICON_SP16
    const float height = -2.0f * 11.0f / 16.0f;
    CHECK (std::fabs (edges.past - height / 384.0f) < 1e-5f);
    CHECK (std::fabs (edges.before - height * 77.0f / 384.0f) < 1e-5f);
    CHECK (std::fabs (edges.now + edges.before) < 1e-5f);
    CHECK (std::fabs (edges.future + edges.past) < 1e-5f);
#else
    CHECK (std::fabs (edges.before - 0.5f * (-2.0f * 11.0f / 16.0f) * 0.25f) < 1e-5f);
#endif
}
// The energy away from the harmonics of f0 in a held tone of one output (VCO 1 or one of its subs at divisor 3, each
// wave), in dB under the total: aliasing. A Blackman-Harris window over 65,536 frames at 48 kHz; a harmonic's bins
// are those within 6 of it.
double offHarmonic (int wave, int output, float knob, double rate = 48000.0, bool hot = false)
{
    static Engine e; // large: not on the stack
    e = Engine {};
    for (uint32_t i = 0; i < paramCount; ++i)
        e.set (paramTable[i].id, paramTable[i].def);
    e.prepare (rate, 128);
    using namespace ParamId;
    const uint32_t levels[6] = { vco1Level, vco1Sub1Level, vco1Sub2Level, vco2Level, vco2Sub1Level, vco2Sub2Level };
    for (int i = 0; i < 6; ++i)
        e.set (levels[i], i == output ? (hot ? 1.0f : 0.6f) : 0.0f);
    if (hot)
        e.set (volume, 1.0f);
    for (uint32_t id = rhythm1Seq1; id <= rhythm4Seq2; ++id)
        e.set (id, 0.0f);
    e.set (vco1Wave, (float) wave), e.set (vco1Sub1, 3.0f), e.set (vco1Sub2, 3.0f), e.set (quantize, 0.0f), e.set (vco1Freq, knob);
    e.set (cutoff, 1.0f), e.set (resonance, 0.0f), e.set (vcfEgAmt, 0.0f), e.set (egMode, 2.0f);
    constexpr size_t n = 65536, settle = 8192;
    std::vector<float> l (n + settle), r (n + settle);
    e.render (l.data(), r.data(), (uint32_t) l.size());
    using C = std::complex<double>;
    std::vector<C> a (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = 2.0 * M_PI * (double) i / (double) (n - 1);
        a[i] = l[settle + i] * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2.0 * t) - 0.01168 * std::cos (3.0 * t));
    }
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const C w (std::cos (-2.0 * M_PI / (double) len), std::sin (-2.0 * M_PI / (double) len));
        for (size_t i = 0; i < n; i += len)
        {
            C u (1.0);
            for (size_t k = 0; k < len / 2; ++k, u *= w)
            {
                const C x = a[i + k], y = a[i + k + len / 2] * u;
                a[i + k] = x + y, a[i + k + len / 2] = x - y;
            }
        }
    }
    // A sub repeats every 3 of the VCO's cycles, and so does the pulse (its width follows SUB 1).
    const double f0 = vcoHz (knob) / (output == 0 && wave != 1 ? 1.0 : 3.0), bin = rate / (double) n;
    double total = 0.0, off = 0.0;
    for (size_t k = 2; k < n / 2; ++k)
    {
        const double p = std::norm (a[k]), f = (double) k * bin, h = std::round (f / f0);
        total += p;
        if (h < 1.0 || std::fabs (f - h * f0) > 6.0 * bin)
            off += p;
    }
    return 10.0 * std::log10 (off / total);
}

void testBandLimited()
{
    // Each wave of VCO 1 and of its subs, at 1 kHz and 3.2 kHz: what is not a harmonic stays 45 dB down. (A pulse
    // edge found against the width at the sample's end, not its start, was counted twice: -26 dB.)
    for (float knob : { 0.5f, 0.9f })
        for (int wave = 0; wave < 3; ++wave)
            for (int output = 0; output < 3; ++output)
            {
                const double db = offHarmonic (wave, output, knob);
                if (std::getenv ("NECRONOMICON_DEBUG"))
                    std::printf ("debug alias: %.0f Hz wave %d output %d: %.1f dB\n", vcoHz (knob), wave, output, db);
                CHECK (db < -45.0);
            }
}

#ifdef NECRONOMICON_SP16
void testSp16Timing()
{
    using namespace ParamId;
    Engine e;
    for (const auto& p : paramTable) e.set (p.id, p.def);
    e.set (rhythm1, 1);
    e.set (rhythm2, 1);
    e.set (swing, .54f);
    e.set (humanize, 2.0f);
    e.prepare (44100, 64);
    float l[64], r[64];
    int at = 0;
    auto advance = [&] (int end) {
        while (at < end)
        {
            const int n = std::min (end - at, 64);
            e.transport (true, at / 19600.0, 135.0, n);
            e.render (l, r, n);
            at += n;
        }
    };
    // A pair spans exactly 9,800 frames before the signed offsets. The wheel
    // must cross with the sequencer, including a clock earlier than nominal.
    advance (2632);
    CHECK (e.clockFraction (0, true) == 2048);
    for (int k = 1; k <= 80; ++k)
    {
        const int nominal = k * 4900 + (k % 2) * 392;
        const int tolerance = k % 16 == 0 ? 0 : 89;
        advance (nominal - tolerance);
        CHECK ((e.screenPosition() >> 4) == uint64_t (k - 1));
        while ((e.screenPosition() >> 4) < uint64_t (k) && at <= nominal + tolerance)
            advance (at + 1);
        CHECK ((e.screenPosition() >> 4) == uint64_t (k));
        CHECK ((e.screenPosition() & 15u) == unsigned ((k % 4) * 5));
        CHECK (e.clockFraction (0, true) <= 1);
        if (k == 1 || k == 65) CHECK (at - 1 == nominal - 28);
        if (k == 2) CHECK (at - 1 == nominal + 42);
        if (k == 8) CHECK (at - 1 == nominal - 56);
    }
    // A seek between the nominal and delayed hit must leave it pending.
    e.reset();
    at = 4900;
    advance (5264);
    CHECK ((e.screenPosition() >> 4) == 0);
    advance (5265);
    CHECK ((e.screenPosition() >> 4) == 1);
    // After an early hit a seek to the straight grid does not fire it again.
    e.reset();
    at = 8 * 4900;
    advance (at + 1);
    CHECK ((e.screenPosition() >> 4) == 8 && e.clockFraction (0, true) > 0);

    // Changing division just before a delayed tick must not skip that tick.
    e.set (clockDiv, 3);
    e.reset();
    at = 4900;
    advance (5000);
    e.set (clockDiv, 5);
    advance (5264);
    CHECK ((e.screenPosition() >> 4) == 0);
    advance (5265);
    CHECK ((e.screenPosition() >> 4) == 1);
    e.press (reset);
    advance (9843);
    CHECK (e.screenPosition() == 0 && e.clockFraction (0, true) < 2);

    // The 1/64 clock at the maximum host tempo is only 180 samples long.
    // Even maximum swing and humanization must leave each tick distinct.
    e.set (clockDiv, 9);
    e.set (swing, .66f);
    e.set (humanize, 6.0f);
    e.prepare (48000, 64);
    uint64_t prev = 0;
    for (int frame = 0; frame <= 64 * 180; frame += 60)
    {
        e.transport (true, frame / 2880.0, 1000.0, 60);
        e.render (l, r, 60);
        const uint64_t k = e.screenPosition() >> 4;
        CHECK (k == prev || k == prev + 1);
        if (frame % (16 * 180) == 0) CHECK (k == unsigned (frame / 180));
        prev = k;
    }
}

void testSp16Signal()
{
    // A narrow pulse straddles the wrap at high pitch. Its width is 0.05 + 0.9 * sub phase.
    // Both falls fit in one inner sample, with the divider changing from 16 to 8 in between.
    Vco o;
    o.wanted[0] = 16;
    o.takeDivisors();
    o.count[0] = 15;
    o.phase = 0.94f;
    o.width = 0.05f + 0.9f * (15.0f + o.phase) / 16.0f;
    o.wanted[0] = 8;
    const float level[] = { 1.0f, 0.0f, 0.0f };
    Edges got, expected;
    stepVco (o, 1, 0.12f, level, got);
    expected.add (-2.0f, 0.5f + 0.05f / ((1.0f - 0.9f / 16) * 0.12f));
    expected.add (2.0f, 0.5f);
    expected.add (-2.0f, 0.5f - 0.05f / ((1.0f - 0.9f / 8) * 0.12f));
    CHECK (std::fabs (got.past - expected.past) < 1e-5f && std::fabs (got.before - expected.before) < 1e-5f);
    CHECK (std::fabs (got.now - expected.now) < 1e-5f && std::fabs (got.future - expected.future) < 1e-5f);

    // Exercise both phases and all ring positions. Compare the impulse response with
    // its scalar convolution, including a full silent tail and a reset mid-impulse.
    Decimator f;
    f.design();
    double dc = 0.0;
    for (int phase = 0; phase < 2; ++phase)
    {
        for (int delay = 0; delay < 24; ++delay)
        {
            f.clear();
            for (int n = 0; n < delay; ++n)
                CHECK (f.push (0, 0) == 0.0f);
            for (int i = 0; i < 24; ++i)
            {
                const float y = f.push (i == 0 && phase == 0, i == 0 && phase == 1);
                CHECK (y == f.coeff[46 + phase - 2 * i]);
                if (delay == 0)
                    dc += y;
            }
            CHECK (f.push (0, 0) == 0.0f && f.silent());
        }
    }
    CHECK (std::fabs (dc - 1.0) < 1e-6);
    f.push (1, 1);
    f.clear();
    for (int n = 0; n < 24; ++n)
        CHECK (f.push (0, 0) == 0.0f);

    // On the SP-16 at 44.1 kHz, the seventh harmonic of this pitch lies just
    // above Nyquist. Test both the normal and fully driven output stages.
    for (int wave = 0; wave < 3; ++wave)
    {
        CHECK (offHarmonic (wave, 0, 0.9f, 44100.0) < -55.0);
        CHECK (offHarmonic (wave, 0, 0.9f, 44100.0, true) < -45.0);
    }
}
#endif
} // namespace

int main()
{
    testRhythmCounting();
    testQuantize();
    testSubsLocked();
    testBandLimited();
#ifdef NECRONOMICON_SP16
    testSp16Signal();
    testSp16Timing();
#endif
#if defined(__arm__) && defined(NECRONOMICON_SP16)
    {
        auto refExp2 = [] (float x) {
            const float xi = std::rint (x), f = x - xi;
            const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
            const int32_t bits = ((int32_t) xi + 127) << 23;
            float scale;
            std::memcpy (&scale, &bits, sizeof (scale));
            return p * scale;
        };
        uint32_t saved;
        asm volatile ("vmrs %0, fpscr" : "=r"(saved) :: "memory");
        std::vector<float> vals {
            -0.0f, +0.0f, -0.5f, 0.5f, -1.5f, 1.5f, -2.5f, 2.5f,
            -0.25f, 0.25f, -0.75f, 0.75f, -1e-6f, 1e-6f,
            std::nextafter (0.5f, 0.0f), std::nextafter (0.5f, 1.0f),
            std::nextafter (-0.5f, 0.0f), std::nextafter (-0.5f, -1.0f),
        };
        for (int k = -30; k <= 30; ++k)
        {
            vals.push_back (float (k));
            if (k < 30) vals.push_back (float (k) + 0.37f), vals.push_back (float (k) + 0.5f), vals.push_back (float (k) + 0.83f);
        }
        for (uint32_t fz = 0; fz <= 1; ++fz)
            for (uint32_t rm = 0; rm < 4; ++rm)
            {
                const uint32_t mode = (saved & ~((3u << 22) | (1u << 24))) | (rm << 22) | (fz << 24);
                asm volatile ("vmsr fpscr, %0" ::"r"(mode) : "memory");
                for (float x : vals)
                {
                    const float got = exp2Fast (x), want = refExp2 (x);
                    const float exact = std::exp2 (x);
                    CHECK (std::isfinite (got) && got > 0.0f);
                    CHECK (std::fabs (got - exact) / exact < (rm == 0 ? 5.0e-6f : 3.5e-4f));
                    if (rm == 0 || x == std::rint (x))
                    {
                        uint32_t gb, wb;
                        std::memcpy (&gb, &got, sizeof gb);
                        std::memcpy (&wb, &want, sizeof wb);
                        CHECK (gb == wb);
                    }
                }
            }
        asm volatile ("vmsr fpscr, %0" ::"r"(saved) : "memory");
    }
#endif
    std::printf ("unit: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
