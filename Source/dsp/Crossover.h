#pragma once
#include "DspCore.h"

// ============================================================================
//  Three-band Linkwitz-Riley crossover, 24 dB/oct.
//  low + mid + high = the input through two all-passes, i.e. perfectly flat in
//  level. PhaseMatch gives any other path (dry, parallel, delta) the very same
//  phase, so blending never hollows out the crossover regions.
//  Double precision: 40 Hz at 768 kHz is too fine for float.
// ============================================================================
namespace Smash::dsp
{
/** Trapezoidal state-variable filter; safe to retune while running. */
struct Svf
{
    double a1 = 1, a2 = 0, a3 = 0, k = 1.41421356237309505, s1 = 0, s2 = 0;

    void set (double hz, double fs, double q = 0.70710678118654752) noexcept
    {
        const double g = std::tan (3.14159265358979323846 * std::clamp (hz, 5.0, fs * 0.45) / fs);
        k = 1.0 / q; a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void copyTuning (const Svf& o) noexcept { a1 = o.a1; a2 = o.a2; a3 = o.a3; k = o.k; }
    void reset() noexcept { s1 = s2 = 0; }
    void run (double x, double& lp, double& bp, double& hp) noexcept
    {
        const double v3 = x - s2;
        bp = a1 * s1 + a2 * v3;
        lp = s2 + a2 * s1 + a3 * v3;
        hp = x - k * bp - lp;
        s1 = 2.0 * bp - s1; s2 = 2.0 * lp - s2;
    }
    double lowpass (double x) noexcept  { double l, b, h; run (x, l, b, h); return l; }
    double highpass (double x) noexcept { double l, b, h; run (x, l, b, h); return h; }
    double allpass (double x) noexcept  { double l, b, h; run (x, l, b, h); return x - 2.0 * k * b; }
};

struct CrossoverTuning
{
    Svf low, high;
    void set (double f1, double f2, double fs) noexcept { low.set (f1, fs); high.set (std::max (f2, f1 * 1.5), fs); }
};

/** One channel. */
class Crossover3
{
public:
    void tune (const CrossoverTuning& t) noexcept
    {
        for (auto* f : { &split1, &lo2, &hi2 })  f->copyTuning (t.low);
        for (auto* f : { &split2, &mid2, &top2, &lowAp }) f->copyTuning (t.high);
    }
    void reset() noexcept { for (auto* f : { &split1, &lo2, &hi2, &split2, &mid2, &top2, &lowAp }) f->reset(); }

    void process (float x, float& low, float& mid, float& high) noexcept
    {
        double l, b, h, l2, b2, h2;
        split1.run (x, l, b, h);
        low = (float) lowAp.allpass (lo2.lowpass (l));
        const double rest = hi2.highpass (h);
        split2.run (rest, l2, b2, h2);
        mid  = (float) mid2.lowpass (l2);
        high = (float) top2.highpass (h2);
    }
private:
    Svf split1, lo2, hi2, split2, mid2, top2, lowAp;
};

/** The crossover's phase without its split. One channel. */
class PhaseMatch
{
public:
    void tune (const CrossoverTuning& t) noexcept { a.copyTuning (t.low); b.copyTuning (t.high); }
    void reset() noexcept { a.reset(); b.reset(); }
    float process (float x) noexcept { return (float) b.allpass (a.allpass (x)); }
private:
    Svf a, b;
};
} // namespace Smash::dsp
