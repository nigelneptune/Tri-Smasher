#pragma once
#include "DspCore.h"

namespace Smash::dsp
{
/** K-weighted loudness (ITU-R BS.1770 filters) with a sliding exponential window instead of gated blocks.
    Good for matching levels and for a live readout; not a certified programme meter. */
class LoudnessMeter
{
public:
    void prepare (double fs, double windowSec)
    {
        const double pi = 3.14159265358979323846;
        {
            const double K = std::tan (pi * 1681.974450955533 / fs), Q = 0.7071752369554196;
            const double Vh = std::pow (10.0, 3.999843853973347 / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelf = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                      2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        {
            const double K = std::tan (pi * 38.13547087602444 / fs), Q = 0.5003270373238773, a0 = 1.0 + K / Q + K * K;
            high = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        coef = 1.0 - std::exp (-1.0 / (windowSec * fs));
        reset();
    }
    void reset() noexcept { state = {}; ms = 0.0; }

    void process (float l, float r) noexcept
    {
        const double a = run (high, state[1], run (shelf, state[0], l)), b = run (high, state[3], run (shelf, state[2], r));
        ms += coef * (a * a + b * b - ms);
    }
    double meanSquare() const noexcept { return ms; }
    float  lufs() const noexcept { return (float) (-0.691 + 10.0 * std::log10 (std::max (1.0e-10, ms))); }

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct State  { double z1 = 0, z2 = 0; };
    static double run (const Biquad& f, State& s, double x) noexcept
    {
        const double y = f.b0 * x + s.z1;
        s.z1 = f.b1 * x - f.a1 * y + s.z2;
        s.z2 = f.b2 * x - f.a2 * y;
        return y;
    }
    Biquad shelf, high;
    std::array<State, 4> state {};
    double ms = 0.0, coef = 0.001;
};
} // namespace Smash::dsp
