#pragma once
#include "Oversampler.h"

namespace Smash::dsp
{
/** Look-ahead limiter driven by the 8x interpolated (inter-sample) peak.
    Sliding minimum + moving average: the gain has always arrived before the peak does. */
class PeakGuard
{
public:
    static constexpr int kTaps = 48, kPhases = 8;                       // detector looks 23..24 samples back.
    // Clipped material is loud right up to Nyquist: 4x detection can miss 0.6 dB there, 8x at most 0.15 dB.
    static int lookahead (double fs) noexcept { return (int) std::lround (0.0015 * fs); }
    static int latency (double fs) noexcept   { return lookahead (fs) + kTaps / 2 - 1; }

    void prepare (double fs)
    {
        W = std::max (4, lookahead (fs));
        release = (float) (1.0 - std::exp (-1.0 / (0.070 * fs)));
        for (int p = 1; p < kPhases; ++p)
        {
            double sum = 0.0;
            for (int k = 0; k < kTaps; ++k)
            {
                // Taps run newest to oldest; the target sits p/8 of the way from sample n-24 to n-23.
                const double d = (double) k - (kTaps / 2 - (double) p / kPhases);
                const double w = 0.5 + 0.5 * std::cos (3.14159265358979 * d / (kTaps / 2 + 0.5));
                fir[(size_t) p][(size_t) k] = (float) (std::sin (3.14159265358979 * d) / (3.14159265358979 * d) * w);
                sum += fir[(size_t) p][(size_t) k];
            }
            for (auto& c : fir[(size_t) p]) c = (float) (c / sum);
        }
        for (auto& l : lines) l.prepare (latency (fs) + kTaps + 4);
        for (auto& h : hist) h.prepare (kTaps);
        minValue.assign ((size_t) (W + 2), 1.f); minTime.assign ((size_t) (W + 2), 0);
        box.assign ((size_t) W, 1.f);
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : lines) l.clear();
        for (auto& h : hist) h.clear();
        head = tail = size = 0; time = 0; held = 1.f; gain = 1.f;
        std::fill (box.begin(), box.end(), 1.f);
        boxPos = 0; boxSum = (double) W;
    }

    void process (float& l, float& r, float ceiling) noexcept
    {
        lines[0].push (l); lines[1].push (r); hist[0].push (l); hist[1].push (r);
        const float target = ceiling * 0.972f;                          // 0.25 dB for what the detector can miss
        float pk = 0.f;
        for (size_t c = 0; c < 2; ++c)
        {
            pk = std::max ({ pk, std::abs (hist[c].data()[kTaps / 2 - 1]), std::abs (hist[c].data()[kTaps / 2]) });
            for (size_t p = 1; p < (size_t) kPhases; ++p)
            {
                alignas (16) float s[4] = {};                       // four lanes, so the compiler can vectorise it
                const float* h = hist[c].data();
                const float* f = fir[p].data();
                for (int k = 0; k < kTaps; k += 4)
                    for (int j = 0; j < 4; ++j) s[j] += f[k + j] * h[k + j];
                pk = std::max (pk, std::abs (s[0] + s[1] + s[2] + s[3]));
            }
        }
        const float want = pk > target ? target / pk : 1.f;
        held = want < held ? want : held + release * (want - held);

        // sliding minimum over W + 1 values (monotonic queue in a ring)
        const int cap = W + 2;
        while (size > 0 && minValue[(size_t) ((tail + cap - 1) % cap)] >= held) { tail = (tail + cap - 1) % cap; --size; }
        minValue[(size_t) tail] = held; minTime[(size_t) tail] = time; tail = (tail + 1) % cap; ++size;
        while (time - minTime[(size_t) head] > (int64_t) W) { head = (head + 1) % cap; --size; }
        ++time;

        const float m = minValue[(size_t) head];
        boxSum += (double) m - (double) box[(size_t) boxPos];
        box[(size_t) boxPos] = m;
        boxPos = boxPos + 1 == W ? 0 : boxPos + 1;
        gain = (float) std::min (1.0, boxSum / (double) W);

        const int d = W + kTaps / 2 - 1;
        l = lines[0].readInt (d) * gain;
        r = lines[1].readInt (d) * gain;
    }
    float getGainDb() const noexcept { return 20.f * std::log10 (std::max (1.0e-4f, gain)); }

private:
    std::array<std::array<float, kTaps>, kPhases> fir {};
    std::array<DelayLine, 2> lines;
    std::array<History, 2> hist;
    std::vector<float> minValue, box;
    std::vector<int64_t> minTime;
    int W = 64, head = 0, tail = 0, size = 0, boxPos = 0;
    int64_t time = 0;
    double boxSum = 64.0;
    float held = 1.f, gain = 1.f, release = 0.001f;
};
} // namespace Smash::dsp
