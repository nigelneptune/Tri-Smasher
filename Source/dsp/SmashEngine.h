#pragma once
#include <atomic>
#include "BandSmasher.h"
#include "Crossover.h"
#include "Loudness.h"
#include "Oversampler.h"
#include "PeakGuard.h"
#include "TapeStage.h"

// ============================================================================
//  The whole signal path. No JUCE, no allocation outside prepare().
//
//  in - input gain - [oversampled: (tape) - crossover - 3 x smash - sum - (tape)
//     - master clip - mix / delta] - match - output - ceiling or true-peak guard - bypass
// ============================================================================
namespace Smash::dsp
{
enum TapeRoute { PreClip = 0, PostClip = 1, Parallel = 2 };

struct EngineParams
{
    float inDb = 0.f;
    float xLow = 120.f, xHigh = 3500.f;
    std::array<BandParams, 3> band;
    int   character = Push3;
    int   quality = 1;                        // 0 = 1x, 1 = 2x, 2 = 4x
    bool  ms = false; float sideDb = 0.f, anchor = 1.f;
    int   route = PostClip;
    TapeParams tape;
    float masterKnee = 0.2f, mix = 1.f;       // 0..1
    bool  match = false, delta = false, truePeak = true;
    float outDb = 0.f, ceilDb = -1.f;
    bool  bypass = false;
};

/** Level history for the sausage scope. Written only while the scope is powered. */
struct ScopeRing
{
    static constexpr int kSize = 1024;        // bins, about 4.5 ms each
    std::array<std::atomic<float>, kSize> in {}, out {};
    std::atomic<int>  write { 0 };
    std::atomic<bool> active { false };
};

struct EngineMeters
{
    std::atomic<float> in { 0.f }, outL { 0.f }, outR { 0.f };              // peaks since the UI last looked
    std::array<std::atomic<float>, 3> bandOut {}, bandClip {};              // peak, dB clipped
    std::atomic<float> guardDb { 0.f }, matchDb { 0.f }, lufsIn { -100.f }, lufsOut { -100.f };
    std::atomic<float> tapeComp { 0.f }, tapeWarmth { 0.f }, tapeVu { 0.f }, tapePhase { 0.f };
    std::atomic<float> brickSec { 0.f };                                    // how long the output has been pinned
};

class SmashEngine
{
public:
    static constexpr int kMaxOs = Oversampler::kMaxFactor;
    static constexpr int factorFor (int quality) noexcept { return quality <= 0 ? 1 : quality == 1 ? 2 : 4; }
    static int latencyFor (int quality, bool truePeak, double fs) noexcept
    {
        return Oversampler::latency (factorFor (quality)) + (truePeak ? PeakGuard::latency (fs) : 0);
    }

    EngineMeters meters;
    ScopeRing scope;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& o : os) o.prepare();
        tape.prepare (fs * kMaxOs);
        guard.prepare (fs);
        loudIn.prepare (fs, 1.5); loudOut.prepare (fs, 1.5);
        for (auto& d : dryLine) d.prepare (latencyFor (2, true, fs) + 2);
        const float f = (float) fs;
        for (auto* s : { &inGain, &outGain, &ceil, &byp }) s->setTime (20.f, f);
        matchGain.setTime (250.f, f);
        duckStep = 1.f / (0.004f * f);
        scopeLen = std::max (1, (int) (fs / 220.0));
        brickLen = std::max (1, (int) (fs * 0.1));
        started = false;
        reset();
    }

    void reset() noexcept
    {
        for (auto& o : os) o.clear();
        for (auto& c : xover) c.reset();
        for (auto& c : refXover) c.reset();
        for (auto& a : phase) a.reset();
        for (auto& b : band) b.reset();
        for (auto& d : dryLine) d.clear();
        tape.reset(); guard.reset(); loudIn.reset(); loudOut.reset();
        dc.fill (0.0);
        brickCount = 0; wetPeak = 0.f; brick = 0.f; scopeCount = 0; scopeIn = scopeOut = 0.f;
        duck = 1.f; hold = 0;
    }

    void setParams (const EngineParams& q) noexcept
    {
        p = q;
        want = { factorFor (p.quality), p.route, p.tape.mode, p.tape.speed, p.tape.comp, p.ms, p.truePeak };
        const bool first = ! started;
        if (first) { cfg = want; configure(); }

        inGain.target = dbToGain (p.inDb);
        outGain.target = dbToGain (p.outDb);
        ceil.target = dbToGain (std::min (0.f, p.ceilDb));
        byp.target = p.bypass ? 1.f : 0.f;
        applyOversampledTargets (first);
        if (first)
        {
            for (auto* s : { &inGain, &outGain, &ceil, &byp }) s->snap (s->target);
            matchGain.snap (1.f);
            xLow = p.xLow; xHigh = p.xHigh; tuneCrossover();
            started = true;
        }
    }

    /** cycles: host position in modulation cycles, or negative when the host isn't playing. n <= kChunk. */
    void process (float* l, float* r, int n, double cycles) noexcept
    {
        glideCrossover (n);
        updateMatch();
        tape.setPhase (cycles);

        float inL[kChunk], inR[kChunk];
        const int lat = Oversampler::latency (cfg.factor) + (cfg.truePeak ? PeakGuard::latency (fs) : 0);
        float dryL[kChunk], dryR[kChunk], pkIn = 0.f;
        for (int i = 0; i < n; ++i)
        {
            pkIn = std::max ({ pkIn, std::abs (l[i]), std::abs (r[i]) });
            loudIn.process (l[i], r[i]);
            dryLine[0].push (l[i]); dryLine[1].push (r[i]);
            dryL[i] = dryLine[0].readInt (lat); dryR[i] = dryLine[1].readInt (lat);
            const float g = inGain.next();
            inL[i] = l[i] * g; inR[i] = r[i] * g;
        }

        float upL[kChunk * kMaxOs], upR[kChunk * kMaxOs];
        os[0].up (inL, n, upL, cfg.factor); os[1].up (inR, n, upR, cfg.factor);
        smash (upL, upR, n * cfg.factor);
        os[0].down (upL, n, l, cfg.factor); os[1].down (upR, n, r, cfg.factor);

        const bool changing = want != cfg;
        float pkL = 0.f, pkR = 0.f;
        for (int i = 0; i < n; ++i)
        {
            if (! p.delta) loudOut.process (l[i], r[i]);
            const float g = matchGain.next() * outGain.next(), c = ceil.next(), b = byp.next();
            float a = l[i] * g, d = r[i] * g;
            if (cfg.truePeak) guard.process (a, d, c);
            a = std::clamp (a, -c, c); d = std::clamp (d, -c, c);
            wetPeak = std::max ({ wetPeak, std::abs (a) / c, std::abs (d) / c });
            if (b > 1.0e-5f) { if (b > 0.9999f) { a = dryL[i]; d = dryR[i]; } else { a += b * (dryL[i] - a); d += b * (dryR[i] - d); } }

            // Quality, routing and mode changes happen behind a few milliseconds of silence.
            if (hold > 0) { --hold; duck = 0.f; }
            else duck = std::clamp (duck + (changing ? -duckStep : duckStep), 0.f, 1.f);
            if (duck < 1.f) { a *= duck; d *= duck; }

            l[i] = a; r[i] = d;
            pkL = std::max (pkL, std::abs (a)); pkR = std::max (pkR, std::abs (d));
            trackBrick();
            if (scope.active.load (std::memory_order_relaxed)) trackScope (std::max (std::abs (dryL[i]), std::abs (dryR[i])), std::max (std::abs (a), std::abs (d)));
        }

        if (changing && duck <= 0.f)
        {
            cfg = want;
            configure();
            applyOversampledTargets (true);
            hold = Oversampler::latency (cfg.factor) + (cfg.truePeak ? PeakGuard::latency (fs) : 0) + 64;
        }
        publish (pkIn, pkL, pkR);
    }

    int getLatency() const noexcept { return latencyFor (cfg.factor == 1 ? 0 : cfg.factor == 2 ? 1 : 2, cfg.truePeak, fs); }

private:
    struct Config
    {
        int factor = 2, route = PostClip, mode = 0, speed = 1, comp = 0;
        bool ms = false, truePeak = true;
        bool operator== (const Config&) const = default;
    };

    /** Applies cfg: the parts that can't glide. */
    void configure() noexcept
    {
        const double fsOs = fs * cfg.factor;
        for (auto& o : os) o.clear();
        for (auto& c : xover) c.reset();
        for (auto& c : refXover) c.reset();
        for (auto& a : phase) a.reset();
        for (auto& b : band) { b.reset(); b.setRate ((float) fsOs, cfg.factor); }
        tape.setRate (fsOs, cfg.factor);
        tape.setShape (cfg.mode, cfg.speed, cfg.comp);
        tape.reset();
        guard.reset();
        dc.fill (0.0); refDc.fill (0.0);
        dcCoef = 1.0 - std::exp (-2.0 * 3.14159265358979 * 4.0 / fsOs);
        for (auto* s : { &knee, &mix, &delta, &anchor, &tapeAmt, &wetCeil }) s->setTime (15.f, (float) fsOs);
        for (auto& b : bandOn)  b.setTime (8.f, (float) fsOs);
        for (auto& b : bandByp) b.setTime (8.f, (float) fsOs);
        tuneCrossover();
    }

    void applyOversampledTargets (bool snap) noexcept
    {
        const bool anySolo = p.band[0].solo || p.band[1].solo || p.band[2].solo;
        for (size_t b = 0; b < 3; ++b)
        {
            band[b].setCharacter (p.character);
            band[b].setParams (p.band[b], b == 0 ? 0.f : p.sideDb, snap);
            bandOn[b].target  = p.band[b].mute || (anySolo && ! p.band[b].solo) ? 0.f : 1.f;
            bandByp[b].target = p.band[b].bypass ? 1.f : 0.f;
        }
        tape.setParams (p.tape, snap);
        knee.target = p.masterKnee; mix.target = p.mix; delta.target = p.delta ? 1.f : 0.f;
        anchor.target = p.ms ? p.anchor : 0.f;
        tapeAmt.target = p.tape.on ? p.tape.blend : 0.f;
        wetCeil.target = dbToGain (std::min (0.f, p.ceilDb));
        if (snap)
        {
            for (auto* s : { &knee, &mix, &delta, &anchor, &tapeAmt, &wetCeil }) s->snap (s->target);
            for (size_t b = 0; b < 3; ++b) { bandOn[b].snap (bandOn[b].target); bandByp[b].snap (bandByp[b].target); }
        }
    }

    void tuneCrossover() noexcept
    {
        CrossoverTuning t; t.set (xLow, xHigh, fs * cfg.factor);
        for (auto& c : xover) c.tune (t);
        for (auto& c : refXover) c.tune (t);
        for (auto& a : phase) a.tune (t);
    }

    void glideCrossover (int n) noexcept
    {
        if (std::abs (xLow - p.xLow) < 0.01f && std::abs (xHigh - p.xHigh) < 0.1f) return;
        const float k = 1.f - std::exp (-(float) n / (0.03f * (float) fs));
        xLow *= std::pow (p.xLow / xLow, k); xHigh *= std::pow (p.xHigh / xHigh, k);
        tuneCrossover();
    }

    void updateMatch() noexcept
    {
        // Compares the plugin's input with its output before the match itself, so it can't chase its own tail.
        if (! p.match) { matchGain.target = 1.f; return; }
        const double a = loudIn.meanSquare(), b = loudOut.meanSquare();
        if (p.delta || a < 1.0e-6 || b < 1.0e-7) return;                        // hold through silence
        matchGain.target = (float) std::clamp (std::sqrt (a / b), 0.03, 4.0);
    }

    void smash (float* l, float* r, int m) noexcept
    {
        const bool tapeRuns = tapeAmt.target > 0.f || tapeAmt.cur > 1.0e-4f;
        const bool deltaRuns = delta.target > 0.f || delta.cur > 1.0e-4f;

        for (int i = 0; i < m; ++i)
        {
            const float ta = tapeAmt.next(), an = anchor.next(), de = delta.next(), mx = mix.next(), kn = knee.next(), c = wetCeil.next();
            const float x[2] = { l[i], r[i] };
            float in[2] = { x[0], x[1] };
            const float dry[2] = { phase[0].process (x[0]), phase[1].process (x[1]) };

            if (tapeRuns && cfg.route == PreClip)
            {
                float t[2] = { x[0], x[1] };
                tape.process (t[0], t[1]);
                in[0] += ta * (t[0] - in[0]); in[1] += ta * (t[1] - in[1]);
            }

            float b[3][2];
            xover[0].process (in[0], b[0][0], b[1][0], b[2][0]);
            xover[1].process (in[1], b[0][1], b[1][1], b[2][1]);

            float sum[2] = {}, refSum[2] = {};
            for (size_t k = 0; k < 3; ++k)
            {
                float u = b[k][0], v = b[k][1];
                const float cleanL = u, cleanR = v;
                const bool split = cfg.ms && k > 0;
                if (k == 0 && an > 0.f) { const float mid = 0.5f * (u + v); u += an * (mid - u); v += an * (mid - v); }
                if (split) { const float mid = 0.5f * (u + v), side = 0.5f * (u - v); u = mid; v = side; }
                band[k].process (u, v, ! split);
                if (split) { const float mid = u, side = v; u = mid + side; v = mid - side; }
                const float on = bandOn[k].next(), by = bandByp[k].next();
                sum[0] += on * (u + by * (cleanL - u));
                sum[1] += on * (v + by * (cleanR - v));
                gainNow[k] = on; bypNow[k] = by;
            }

            if (deltaRuns)      // the same bands, pushed but never clipped, coloured or thrashed
            {
                float q[3][2];
                refXover[0].process (x[0], q[0][0], q[1][0], q[2][0]);
                refXover[1].process (x[1], q[0][1], q[1][1], q[2][1]);
                for (size_t k = 0; k < 3; ++k)
                {
                    const float push = dbToGainCached (k), wide = cfg.ms && k > 0 ? band[k].sideGain() : 1.f;
                    const float mid = 0.5f * (q[k][0] + q[k][1]) * push, side = 0.5f * (q[k][0] - q[k][1]) * push * wide, by = bypNow[k];
                    refSum[0] += gainNow[k] * (mid + side + by * (q[k][0] - mid - side));
                    refSum[1] += gainNow[k] * (mid - side + by * (q[k][1] - mid + side));
                }
            }

            if (tapeRuns && cfg.route == PostClip)
            {
                float t[2] = { sum[0], sum[1] };
                tape.process (t[0], t[1]);
                sum[0] += ta * (t[0] - sum[0]); sum[1] += ta * (t[1] - sum[1]);
            }
            else if (tapeRuns && cfg.route == Parallel)
            {
                float t[2] = { dry[0], dry[1] };
                tape.process (t[0], t[1]);
                sum[0] += ta * t[0]; sum[1] += ta * t[1];
            }

            const float inv = 1.f / c;
            for (size_t k = 0; k < 2; ++k)
            {
                dc[k] += dcCoef * ((double) sum[k] - dc[k]);
                float y = clipShape ((float) ((double) sum[k] - dc[k]) * inv, kn) * c;
                if (deltaRuns) refDc[k] += dcCoef * ((double) refSum[k] - refDc[k]);
                const float removed = (float) ((double) refSum[k] - refDc[k]) - y;
                y = dry[k] + mx * (y - dry[k]);
                if (de > 0.f) y += de * (removed - y);
                (k == 0 ? l : r)[i] = y;
            }
        }
    }

    float dbToGainCached (size_t k) noexcept
    {
        if (p.band[k].pushDb != refDb[k]) { refDb[k] = p.band[k].pushDb; refGain[k] = dbToGain (refDb[k]); }
        return refGain[k];
    }

    void trackBrick() noexcept
    {
        if (++brickCount < brickLen) return;
        brick = ! p.bypass && ! p.delta && wetPeak > 0.944f ? brick + 0.1f : 0.f;      // within 0.5 dB of the ceiling
        brickCount = 0; wetPeak = 0.f;
    }

    void trackScope (float in, float out) noexcept
    {
        scopeIn = std::max (scopeIn, in); scopeOut = std::max (scopeOut, out);
        if (++scopeCount < scopeLen) return;
        const int w = scope.write.load (std::memory_order_relaxed);
        scope.in[(size_t) w].store (scopeIn, std::memory_order_relaxed);
        scope.out[(size_t) w].store (scopeOut, std::memory_order_relaxed);
        scope.write.store ((w + 1) % ScopeRing::kSize, std::memory_order_release);
        scopeCount = 0; scopeIn = scopeOut = 0.f;
    }

    void publish (float pkIn, float pkL, float pkR) noexcept
    {
        constexpr auto rx = std::memory_order_relaxed;
        auto peak = [] (std::atomic<float>& m, float v) { if (v > m.load (rx)) m.store (v, rx); };
        peak (meters.in, pkIn); peak (meters.outL, pkL); peak (meters.outR, pkR);
        for (size_t b = 0; b < 3; ++b)
        {
            float out = 0.f;
            const float clip = band[b].takeClipDb (out);
            peak (meters.bandOut[b], out); peak (meters.bandClip[b], clip);
        }
        meters.guardDb.store (cfg.truePeak ? guard.getGainDb() : 0.f, rx);
        meters.matchDb.store (20.f * std::log10 (std::max (1.0e-3f, matchGain.cur)), rx);
        meters.lufsIn.store (loudIn.lufs(), rx);
        meters.lufsOut.store (loudOut.lufs() + 20.f * std::log10 (std::max (1.0e-3f, matchGain.cur * outGain.cur)), rx);
        meters.tapeComp.store (tape.getCompDb(), rx); meters.tapeWarmth.store (tape.getWarmthDb(), rx);
        meters.tapeVu.store (tapeAmt.target > 0.f ? tape.getVu() : 0.f, rx); meters.tapePhase.store ((float) tape.getPhase(), rx);
        meters.brickSec.store (brick, rx);
    }

    EngineParams p;
    Config cfg, want;
    double fs = 48000.0, dcCoef = 0.001;
    bool started = false;

    std::array<Oversampler, 2> os;
    std::array<Crossover3, 2> xover, refXover;
    std::array<PhaseMatch, 2> phase;
    std::array<BandSmasher, 3> band;
    TapeStage tape;
    PeakGuard guard;
    LoudnessMeter loudIn, loudOut;
    std::array<DelayLine, 2> dryLine;
    std::array<double, 2> dc {}, refDc {};

    Smooth inGain, outGain, ceil, byp, matchGain;                          // base rate
    Smooth knee, mix, delta, anchor, tapeAmt, wetCeil;                     // oversampled
    std::array<Smooth, 3> bandOn, bandByp;
    std::array<float, 3> gainNow {}, bypNow {}, refDb {}, refGain { 1.f, 1.f, 1.f };
    float xLow = 120.f, xHigh = 3500.f;

    float duck = 1.f, duckStep = 0.005f; int hold = 0;
    int   scopeLen = 200, scopeCount = 0, brickLen = 4800, brickCount = 0;
    float scopeIn = 0.f, scopeOut = 0.f, wetPeak = 0.f, brick = 0.f;
};
} // namespace Smash::dsp
