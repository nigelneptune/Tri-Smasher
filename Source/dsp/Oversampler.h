#pragma once
#include "DspCore.h"

// ============================================================================
//  1x / 2x / 4x linear-phase oversampling with half-band FIRs.
//  The round trip is always a whole number of samples at the base rate, so the
//  latency reported to the host is exact, never rounded:
//      1x: 0     2x: 63     4x: 71 samples
// ============================================================================
namespace Smash::dsp
{
/** Circular history mirrored into a second half, so the FIR reads one contiguous run (newest first). */
class History
{
public:
    void prepare (int length) { len = length; buf.assign ((size_t) (2 * len), 0.f); pos = 0; }
    void clear() noexcept     { std::fill (buf.begin(), buf.end(), 0.f); }
    void push (float x) noexcept
    {
        pos = pos == 0 ? len - 1 : pos - 1;
        buf[(size_t) pos] = x; buf[(size_t) (pos + len)] = x;
    }
    const float* data() const noexcept { return buf.data() + pos; }
private:
    std::vector<float> buf;
    int len = 1, pos = 0;
};

/** One factor-of-two stage. 4M - 1 taps; round trip = 2M - 1 samples at the lower rate. */
class HalfbandStage
{
public:
    void prepare (int order)
    {
        M = order;
        const int c = 2 * M - 1;
        g.assign ((size_t) (2 * M), 0.f);
        const double beta = 7.857, norm = bessel (beta);              // 80 dB Kaiser window
        double sum = 0.0;
        std::vector<double> t ((size_t) (2 * M));
        for (int j = 0; j < 2 * M; ++j)
        {
            const double d = 2.0 * j - c, r = d / (2.0 * M);
            t[(size_t) j] = std::sin (kPiD * d * 0.5) / (kPiD * d) * bessel (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / norm;
            sum += t[(size_t) j];
        }
        for (int j = 0; j < 2 * M; ++j) g[(size_t) j] = (float) (t[(size_t) j] * 0.5 / sum);
        upHist.prepare (2 * M); evenHist.prepare (2 * M); oddHist.prepare (M + 1);
    }
    void clear() noexcept { upHist.clear(); evenHist.clear(); oddHist.clear(); }

    void up (float x, float& y0, float& y1) noexcept
    {
        upHist.push (x);
        const float* h = upHist.data();
        y0 = 2.f * dot (h);
        y1 = h[M - 1];
    }

    float down (float u0, float u1) noexcept
    {
        evenHist.push (u0); oddHist.push (u1);
        return dot (evenHist.data()) + 0.5f * oddHist.data()[M];
    }

private:
    static constexpr double kPiD = 3.14159265358979323846;
    static double bessel (double x)
    {
        double s = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) { term *= (x * 0.5 / k) * (x * 0.5 / k); s += term; }
        return s;
    }
    float dot (const float* h) const noexcept                         // symmetric taps
    {
        float s = 0.f;
        for (int j = 0, k = 2 * M - 1; j < M; ++j, --k) s += g[(size_t) j] * (h[j] + h[k]);
        return s;
    }
    int M = 1;
    std::vector<float> g;
    History upHist, evenHist, oddHist;
};

/** One channel. */
class Oversampler
{
public:
    static constexpr int kM1 = 32, kM2 = 8, kMaxFactor = 4;
    static constexpr int latency (int factor) noexcept
    {
        return factor >= 4 ? (2 * kM1 - 1) + kM2 : factor == 2 ? 2 * kM1 - 1 : 0;
    }
    void prepare()        { a.prepare (kM1); b.prepare (kM2); z = 0.f; }
    void clear() noexcept { a.clear(); b.clear(); z = 0.f; }

    void up (const float* in, int n, float* out, int factor) noexcept
    {
        if (factor == 1) { std::copy (in, in + n, out); return; }
        for (int i = 0; i < n; ++i)
        {
            float p, q; a.up (in[i], p, q);
            if (factor == 2) { out[2 * i] = p; out[2 * i + 1] = q; }
            else             { b.up (p, out[4 * i], out[4 * i + 1]); b.up (q, out[4 * i + 2], out[4 * i + 3]); }
        }
    }

    void down (const float* in, int n, float* out, int factor) noexcept
    {
        if (factor == 1) { std::copy (in, in + n, out); return; }
        for (int i = 0; i < n; ++i)
        {
            if (factor == 2) { out[i] = a.down (in[2 * i], in[2 * i + 1]); continue; }
            // The inner stage takes 15 samples at 2x; one more makes it 16 = 8 whole base samples.
            const float p = b.down (in[4 * i], in[4 * i + 1]), q = b.down (in[4 * i + 2], in[4 * i + 3]);
            out[i] = a.down (z, p);
            z = q;
        }
    }

private:
    HalfbandStage a, b;
    float z = 0.f;
};
} // namespace Smash::dsp
