#pragma once
#include "DspCore.h"

namespace Smash::dsp
{
/** Rational tanh: exact 1 with zero slope at |x| = 3, within 2.5 % elsewhere. */
inline float softSat (float x) noexcept
{
    x = std::clamp (x, -3.f, 3.f);
    const float s = x * x;
    return x * (27.f + s) / (27.f + 9.f * s);
}

/** Unity gain up to the knee, then a curve into a wall at +-1. knee 0 = hard clip, 1 = all curve.
    Soft knees also bring a touch of second harmonic, which vanishes at the wall. */
inline float clipShape (float u, float knee) noexcept
{
    const float a = std::abs (u), t = 1.f - 0.85f * knee, d = 1.f - t;
    float y = a <= t ? a : d < 1.0e-4f ? 1.f : t + d * softSat ((a - t) / d);
    y = std::min (y, 1.f);
    const float even = 0.06f * knee * y * y * (1.f - y);
    return u < 0.f ? -y + even : y + even;
}

struct BandParams
{
    float pushDb = 0.f, ceilDb = 0.f, knee = 0.3f, density = 0.f;     // knee, density 0..1
    bool  solo = false, mute = false, bypass = false;
};

enum Character { Smooth3 = 0, Push3 = 1, Crush3 = 2 };

/** Push -> density -> clip, for one band and two components (L/R linked, or M and S on their own).
    Density lifts whatever sits below the clip point, so the body of the sound rises to meet its peaks. */
class BandSmasher
{
public:
    void prepare() { reset(); }
    void reset() noexcept { env.fill (0.f); dens.fill (1.f); densTo.fill (1.f); count = 0; }

    void setRate (float fsOs, int factor) noexcept
    {
        fs = fsOs; tick = 8 * factor;
        for (auto* s : { &push, &side, &ceil, &knee }) s->setTime (15.f, fs);
        densCoef = 1.f - std::exp (-1.f / (0.002f * fs));
        setCharacter (character);
    }

    void setCharacter (int c) noexcept
    {
        static constexpr float att[] = { 12.f, 4.f, 0.6f }, rel[] = { 180.f, 80.f, 28.f }, top[] = { 9.f, 14.f, 20.f };
        character = std::clamp (c, 0, 2);
        attack   = 1.f - std::exp (-1.f / (att[character] * 0.001f * fs));
        release  = 1.f - std::exp (-1.f / (rel[character] * 0.001f * fs));
        maxBoost = top[character];
    }

    void setParams (const BandParams& p, float sideDb, bool snap) noexcept
    {
        push.target = dbToGain (p.pushDb); side.target = dbToGain (sideDb);
        ceil.target = dbToGain (p.ceilDb); knee.target = p.knee; density = p.density; ceilDb = p.ceilDb;
        if (snap) for (auto* s : { &push, &side, &ceil, &knee }) s->snap (s->target);
    }

    void process (float& x0, float& x1, bool linked) noexcept
    {
        const float g = push.next(), sd = side.next(), c = ceil.next(), k = knee.next();
        const float v0 = x0 * g, v1 = x1 * g * (linked ? 1.f : sd);

        const float a0 = std::abs (v0), a1 = std::abs (v1);
        follow (0, linked ? std::max (a0, a1) : a0);
        if (! linked) follow (1, a1);
        if (--count <= 0) { count = tick; update (0); if (linked) densTo[1] = densTo[0]; else update (1); }
        dens[0] += densCoef * (densTo[0] - dens[0]);
        dens[1] += densCoef * (densTo[1] - dens[1]);

        const float w0 = v0 * dens[0], w1 = v1 * dens[1], inv = 1.f / c;
        x0 = clipShape (w0 * inv, k) * c;
        x1 = clipShape (w1 * inv, k) * c;
        peakIn  = std::max ({ peakIn, std::abs (w0), std::abs (w1) });
        peakOut = std::max ({ peakOut, std::abs (x0), std::abs (x1) });
    }

    float sideGain() const noexcept { return side.cur; }

    /** Peak shaved off by the clipper since the last call (dB, >= 0), and the band's output peak. */
    float takeClipDb (float& outPeak) noexcept
    {
        const float r = peakOut > 1.0e-5f ? 20.f * std::log10 (std::max (1.f, peakIn / peakOut)) : 0.f;
        outPeak = peakOut; peakIn = peakOut = 0.f;
        return r;
    }

private:
    void follow (size_t i, float a) noexcept { env[i] += (a > env[i] ? attack : release) * (a - env[i]); }
    void update (size_t i) noexcept
    {
        if (density <= 0.f) { densTo[i] = 1.f; return; }
        const float lvl = 20.f * std::log10 (env[i] + 1.0e-7f);
        const float open = std::clamp ((lvl + 66.f) / 14.f, 0.f, 1.f);        // leave the noise floor alone
        const float lift = std::clamp ((ceilDb - 4.f - lvl) * 0.85f, 0.f, maxBoost);
        densTo[i] = dbToGain (lift * density * open);
    }

    Smooth push, side, ceil, knee;
    std::array<float, 2> env {}, dens {}, densTo {};
    float fs = 48000.f, attack = 0.1f, release = 0.01f, densCoef = 0.1f, density = 0.f, ceilDb = 0.f, maxBoost = 14.f;
    float peakIn = 0.f, peakOut = 0.f;
    int tick = 8, count = 0, character = Push3;
};
} // namespace Smash::dsp
