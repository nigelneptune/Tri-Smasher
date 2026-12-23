// Engine tests without JUCE: crossover, oversampling latency, ceiling and true peak, delta, loudness match,
// aliasing, tape behaviour, bypass, brick timer, sync maths and stress.
#include "dsp/SmashEngine.h"
#include "dsp/Timing.h"
#include <cstdio>
#include <cstring>

using namespace Smash;
using namespace Smash::dsp;

static int failures = 0;
static void check (bool ok, const char* name, double value, double expected)
{
    std::printf ("%s %-58s got %10.4f  want %10.4f\n", ok ? "ok  " : "FAIL", name, value, expected);
    if (! ok) ++failures;
}
static constexpr double kPiD = 3.14159265358979323846;
static double dbA (double a) { return 20.0 * std::log10 (std::max (1.0e-10, a)); }

struct Stereo { std::vector<float> l, r; };

static double rms (const std::vector<float>& v, size_t from)
{
    double e = 0; for (size_t i = from; i < v.size(); ++i) e += (double) v[i] * v[i];
    return std::sqrt (e / (double) std::max<size_t> (1, v.size() - from));
}
static double peakOf (const std::vector<float>& v, size_t from = 0)
{
    double p = 0; for (size_t i = from; i < v.size(); ++i) p = std::max (p, (double) std::abs (v[i]));
    return p;
}
/** Level of one frequency (amplitude for a sine, |H| for an impulse response when scale = 1). */
static double tone (const std::vector<float>& v, size_t from, double hz, double sr, double scale)
{
    double c = 0, s = 0;
    for (size_t i = from; i < v.size(); ++i) { const double w = 2.0 * kPiD * hz * (double) i / sr; c += v[i] * std::cos (w); s += v[i] * std::sin (w); }
    return scale * std::sqrt (c * c + s * s);
}
static double sineLevel (const std::vector<float>& v, size_t from, double hz, double sr) { return tone (v, from, hz, sr, 2.0 / (double) (v.size() - from)); }

/** No clipping, no colour: only crossover, oversampling and gain staging are left. */
static EngineParams neutral()
{
    EngineParams p;
    for (auto& b : p.band) b.knee = 0.f;
    p.masterKnee = 0.f; p.tape.on = false; p.truePeak = false; p.ceilDb = 0.f;
    return p;
}

template <typename F> static Stereo render (SmashEngine& e, const EngineParams& p, double sr, double secs, F in)
{
    const int total = (int) (sr * secs);
    Stereo o; o.l.reserve ((size_t) total); o.r.reserve ((size_t) total);
    float l[kChunk], r[kChunk];
    for (int s = 0; s < total; s += kChunk)
    {
        const int n = std::min (kChunk, total - s);
        for (int i = 0; i < n; ++i) in (s + i, l[i], r[i]);
        e.setParams (p); e.process (l, r, n, -1.0);
        for (int i = 0; i < n; ++i) { o.l.push_back (l[i]); o.r.push_back (r[i]); }
    }
    return o;
}
static auto sine (double hz, double amp, double sr)
{
    return [=] (int i, float& l, float& r) { l = r = (float) (amp * std::sin (2.0 * kPiD * hz * i / sr)); };
}

static void testTiming()
{
    const auto ms = [] (int den, int feel) { return 1000.0 * timing::seconds (timing::gridForDenominator (den), feel, 4.0, 120.0); };
    check (std::abs (ms (28, 0) - 71.428571) < 1e-4, "1/28 at 120 BPM (ms)", ms (28, 0), 71.428571);
    check (std::abs (ms (16, 0) - 125.0) < 1e-6, "1/16 at 120 BPM (ms)", ms (16, 0), 125.0);
    check (std::abs (ms (8, 1) - 166.666667) < 1e-4, "1/8 T at 120 BPM (ms)", ms (8, 1), 166.6667);
    check (std::abs (ms (8, 2) - 375.0) < 1e-6, "1/8 D at 120 BPM (ms)", ms (8, 2), 375.0);
}

static void testCrossover (double sr)
{
    CrossoverTuning t; t.set (120.0, 3500.0, sr);
    Crossover3 x; PhaseMatch ph; x.tune (t); ph.tune (t);
    std::vector<float> sum; double diff = 0;
    for (int i = 0; i < (int) (sr * 0.5); ++i)
    {
        float a, b, c; const float in = i == 0 ? 1.f : 0.f;
        x.process (in, a, b, c);
        sum.push_back (a + b + c);
        diff = std::max (diff, (double) std::abs (a + b + c - ph.process (in)));
    }
    double worst = 0;
    for (double hz : { 40.0, 120.0, 300.0, 1000.0, 3500.0, 9000.0, 16000.0 }) worst = std::max (worst, std::abs (dbA (tone (sum, 0, hz, sr, 1.0))));
    check (worst < 0.01, "crossover: bands sum flat (worst dB)", worst, 0.0);
    check (diff < 1.0e-5, "crossover: dry path has the same phase (max error)", diff, 0.0);
}

static void testOversampler (double sr)
{
    char name[96];
    for (int f : { 1, 2, 4 })
    {
        Oversampler o; o.prepare();
        std::vector<float> ir;
        for (int i = 0; i < 512; ++i)
        {
            const float in = i == 0 ? 1.f : 0.f; float up[4], out;
            o.up (&in, 1, up, f); o.down (up, 1, &out, f);
            ir.push_back (out);
        }
        size_t top = 0; for (size_t i = 0; i < ir.size(); ++i) if (std::abs (ir[i]) > std::abs (ir[top])) top = i;
        std::snprintf (name, sizeof name, "%dx oversampling: latency (samples)", f);
        check ((int) top == Oversampler::latency (f), name, (double) top, Oversampler::latency (f));
        double worst = 0, skew = 0;
        for (double hz : { 100.0, 1000.0, 10000.0, 18000.0 }) worst = std::max (worst, std::abs (dbA (tone (ir, 0, hz, sr, 1.0))));
        for (size_t k = 1; k <= top && top + k < ir.size(); ++k) skew = std::max (skew, (double) std::abs (ir[top - k] - ir[top + k]));
        std::snprintf (name, sizeof name, "%dx oversampling: passband to 18 kHz (worst dB)", f);
        check (worst < 0.05, name, worst, 0.0);
        std::snprintf (name, sizeof name, "%dx oversampling: linear phase (asymmetry)", f);
        check (skew < 1.0e-5, name, skew, 0.0);
    }
}

static void testClean (double sr)
{
    char name[96];
    for (int q = 0; q < 3; ++q)
    {
        SmashEngine e; e.prepare (sr);
        auto p = neutral(); p.quality = q;
        auto o = render (e, p, sr, 1.0, sine (1000.0, 0.1, sr));
        const double lvl = dbA (sineLevel (o.l, o.l.size() / 2, 1000.0, sr) / 0.1);
        std::snprintf (name, sizeof name, "neutral settings, quality %d: gain at 1 kHz (dB)", q);
        check (std::abs (lvl) < 0.05, name, lvl, 0.0);

        SmashEngine d; d.prepare (sr);
        p.delta = true; for (auto& b : p.band) b.pushDb = 6.f;
        o = render (d, p, sr, 1.0, [sr] (int i, float& l, float& r) { l = 0.1f * (float) std::sin (i * 0.05); r = 0.1f * (float) std::sin (i * 0.31); });
        std::snprintf (name, sizeof name, "delta is silent while nothing clips, quality %d (peak)", q);
        check (peakOf (o.l) < 1.0e-4, name, peakOf (o.l), 0.0);

        for (auto& b : p.band) b.pushDb = 24.f;
        SmashEngine h; h.prepare (sr);
        o = render (h, p, sr, 0.5, sine (1000.0, 0.5, sr));
        std::snprintf (name, sizeof name, "delta is audible while clipping, quality %d (peak)", q);
        check (peakOf (o.l, o.l.size() / 2) > 0.3, name, peakOf (o.l, o.l.size() / 2), 1.0);
    }
}

/** Highest inter-sample peak, from an 8x 64-tap windowed-sinc interpolation. */
static double truePeak (const std::vector<float>& v, size_t from)
{
    double pk = peakOf (v, from);
    for (int ph = 1; ph < 8; ++ph)
    {
        double c[64], sum = 0;
        for (int k = 0; k < 64; ++k)
        {
            const double d = k - 31 - ph / 8.0, w = 0.42 + 0.5 * std::cos (kPiD * d / 33.0) + 0.08 * std::cos (2.0 * kPiD * d / 33.0);
            c[k] = std::sin (kPiD * d) / (kPiD * d) * w; sum += c[k];
        }
        for (size_t i = from; i + 64 < v.size(); ++i)
        {
            double s = 0; for (size_t k = 0; k < 64; ++k) s += c[k] * v[i + k];
            pk = std::max (pk, std::abs (s / sum));
        }
    }
    return pk;
}

static void testCeiling (double sr)
{
    char name[96];
    double worst = 0, worstTp = 0;
    for (int q = 0; q < 3; ++q)
        for (int route = 0; route < 3; ++route)
            for (int mode = 0; mode < 4; ++mode)
                for (bool tp : { false, true })
                {
                    EngineParams p; p.quality = q; p.route = route; p.tape.mode = mode; p.tape.driveDb = 20.f; p.tape.comp = mode + 1; p.truePeak = tp;
                    p.ceilDb = -1.f; p.outDb = 12.f; p.character = mode % 3; p.ms = mode % 2 == 1; p.sideDb = 6.f;
                    for (auto& b : p.band) { b.pushDb = 24.f; b.density = 1.f; b.knee = 0.2f * (float) mode; }
                    SmashEngine e; e.prepare (sr);
                    Rng rng (7); OnePole a, b; a.setCutoff (3000.f, (float) sr); b.setCutoff (3000.f, (float) sr);
                    const auto o = render (e, p, sr, 0.4, [&] (int, float& l, float& r) { l = a.lp (rng.nextBi()); r = b.lp (rng.nextBi()); });
                    worst = std::max ({ worst, peakOf (o.l), peakOf (o.r) });
                    if (tp && q > 0) worstTp = std::max (worstTp, truePeak (o.l, o.l.size() / 4));
                }
    check (worst <= dbToGain (-1.f) + 1.0e-6, "sample peak never passes a -1 dBFS ceiling", dbA (worst), -1.0);
    check (dbA (worstTp) <= -0.9, "smashed noise, guard on: true peak (dBTP)", dbA (worstTp), -1.0);

    for (bool tp : { false, true })        // the classic case: a quarter-rate sine whose samples all miss the peak
    {
        auto p = neutral(); p.truePeak = tp; p.ceilDb = -1.f;
        SmashEngine e; e.prepare (sr);
        const auto o = render (e, p, sr, 0.5, [] (int i, float& l, float& r) { l = r = 1.2f * (float) std::sin (kPiD * 0.5 * i + kPiD * 0.25); });
        const double pk = dbA (truePeak (o.l, o.l.size() / 2));
        std::snprintf (name, sizeof name, "quarter-rate sine, guard %s: true peak (dBTP)", tp ? "on" : "off");
        check (tp ? pk <= -0.95 : true, name, pk, tp ? -1.0 : 0.0);
    }
}

static void testMatch (double sr)
{
    EngineParams p; p.match = true;
    for (auto& b : p.band) { b.pushDb = 12.f; b.density = 0.5f; }
    SmashEngine e; e.prepare (sr);
    LoudnessMeter in, out; in.prepare (sr, 1.5); out.prepare (sr, 1.5);
    Rng rng (21); OnePole f; f.setCutoff (2000.f, (float) sr);
    const auto o = render (e, p, sr, 10.0, [&] (int, float& l, float& r) { l = r = 0.35f * f.lp (rng.nextBi()); in.process (l, r); });
    for (size_t i = 0; i < o.l.size(); ++i) out.process (o.l[i], o.r[i]);
    check (std::abs (out.lufs() - in.lufs()) < 0.7, "loudness match: output minus input (LU)", out.lufs() - in.lufs(), 0.0);
    check (e.meters.matchDb.load() < -6.f, "loudness match pulls a +12 dB push down (dB)", e.meters.matchDb.load(), -14.0);
}

static void testAliasing()
{
    const double sr = 48000.0;
    double residual[3] = {};
    for (int q = 0; q < 3; ++q)
    {
        auto p = neutral(); p.quality = q; for (auto& b : p.band) b.pushDb = 24.f;
        SmashEngine e; e.prepare (sr);
        auto o = render (e, p, sr, 1.0, sine (5000.0, 0.5, sr));
        std::vector<float> v (o.l.end() - 24000, o.l.end());
        double total = 2.0 * rms (v, 0) * rms (v, 0);
        for (double hz : { 5000.0, 15000.0 }) { const double a = sineLevel (v, 0, hz, sr); total -= a * a; }
        residual[q] = 10.0 * std::log10 (std::max (1.0e-12, total));
    }
    check (residual[1] < residual[0] - 4.0, "2x oversampling lowers aliasing (dB vs 1x)", residual[1] - residual[0], -8.0);
    check (residual[2] < residual[0] - 9.0, "4x oversampling lowers aliasing (dB vs 1x)", residual[2] - residual[0], -13.0);
}

static void testBands (double sr)
{
    auto level = [sr] (const EngineParams& p, double hz, double amp, bool antiPhase)
    {
        SmashEngine e; e.prepare (sr);
        const auto o = render (e, p, sr, 0.6, [=] (int i, float& l, float& r) { l = (float) (amp * std::sin (2.0 * kPiD * hz * i / sr)); r = antiPhase ? -l : l; });
        return dbA (sineLevel (o.l, o.l.size() / 2, hz, sr) / amp);
    };
    auto p = neutral(); p.band[1].mute = true;
    check (level (p, 1000.0, 0.1, false) < -38.0, "mute Mid removes 1 kHz (dB)", level (p, 1000.0, 0.1, false), -43.0);
    p = neutral(); p.band[0].solo = true;
    check (level (p, 1000.0, 0.1, false) < -38.0, "solo Low removes 1 kHz (dB)", level (p, 1000.0, 0.1, false), -70.0);
    check (std::abs (level (p, 40.0, 0.1, false)) < 0.5, "solo Low keeps 40 Hz (dB)", level (p, 40.0, 0.1, false), 0.0);
    p = neutral(); p.band[1].pushDb = 12.f; p.band[1].bypass = true;
    check (std::abs (level (p, 1000.0, 0.1, false)) < 0.1, "band bypass removes its push (dB)", level (p, 1000.0, 0.1, false), 0.0);
    p = neutral(); p.ms = true; p.anchor = 1.f;
    check (level (p, 50.0, 0.1, true) < -25.0, "Low Anchor cancels anti-phase bass (dB)", level (p, 50.0, 0.1, true), -30.0);
    check (std::abs (level (p, 1000.0, 0.1, true)) < 0.1, "M/S leaves the mid band's sides alone (dB)", level (p, 1000.0, 0.1, true), 0.0);
    p.sideDb = 6.f;
    check (std::abs (level (p, 1000.0, 0.1, true) - 6.0) < 0.1, "Side Push lifts the sides (dB)", level (p, 1000.0, 0.1, true), 6.0);
    p = neutral(); p.band[1].density = 1.f; p.character = Crush3;
    check (level (p, 1000.0, 0.02, false) > 6.0, "Density lifts quiet material (dB)", level (p, 1000.0, 0.02, false), 12.0);
}

static void testTape (double sr)
{
    const double fs = sr * 2.0;
    auto run = [fs] (TapeParams p, double hz, double amp, double secs)
    {
        TapeStage t; t.prepare (fs * 2.0); t.setRate (fs, 2); t.setShape (p.mode, p.speed, p.comp); t.setParams (p, true); t.reset();
        std::vector<float> o;
        for (int i = 0; i < (int) (fs * secs); ++i) { float l = (float) (amp * std::sin (2.0 * kPiD * hz * i / fs)), r = l; t.process (l, r); o.push_back (l); }
        return o;
    };
    TapeParams p; p.warmth = 7; p.iron = 0.f; p.bumpDb = 0.f; p.speed = 2;
    const auto gainAt = [&] (double hz, double amp) { const auto o = run (p, hz, amp, 0.3); return dbA (sineLevel (o, o.size() / 2, hz, fs) / amp); };
    const double squash = gainAt (16000.0, 0.7) - gainAt (16000.0, 0.005);
    check (squash < -6.0, "Warmth 7 holds back loud highs (dB vs quiet)", squash, -9.0);
    const double lows = gainAt (300.0, 0.3) - gainAt (300.0, 0.005);
    check (lows > -1.5, "Warmth leaves the lows alone (dB vs quiet)", lows, 0.0);

    p = {}; p.warmth = 0; p.iron = 0.f; p.bumpDb = 0.f;
    auto o = run (p, 1000.0, 0.7, 0.3);
    const double h3 = dbA (sineLevel (o, o.size() / 2, 3000.0, fs) / sineLevel (o, o.size() / 2, 1000.0, fs));
    check (h3 > -50.0 && h3 < -20.0, "Tape: 3rd harmonic at -3 dBFS (dBc)", h3, -30.0);
    p.iron = 1.f; o = run (p, 60.0, 0.3, 0.5);
    const double low2 = dbA (sineLevel (o, o.size() / 2, 120.0, fs) / 0.3);
    o = run (p, 3000.0, 0.3, 0.3);
    const double high2 = dbA (sineLevel (o, o.size() / 2, 6000.0, fs) / 0.3);
    check (low2 > high2 + 15.0, "Iron: 2nd harmonic at 60 Hz above that at 3 kHz (dB)", low2 - high2, 30.0);

    double worst = 0;
    for (int m = 0; m < 4; ++m) for (int c = 0; c < 5; ++c)
    {
        TapeParams z; z.mode = m; z.comp = c; z.driveDb = 30.f; z.wow = 1.f; z.pump = 1.f; z.cycleSec = 0.07; z.iron = 1.f; z.bumpDb = 9.f;
        const auto w = run (z, 110.0, 1.0, 0.3);
        for (float v : w) worst = std::max (worst, std::isfinite (v) ? (double) std::abs (v) : 1.0e9);
    }
    check (worst < 4.0, "every mode and compressor stays bounded (peak)", worst, 1.0);
}

static void testBypassAndSwitching (double sr)
{
    char name[96];
    for (int q = 0; q < 3; ++q)
        for (bool tp : { false, true })
        {
            EngineParams p; p.quality = q; p.truePeak = tp; p.bypass = true; for (auto& b : p.band) b.pushDb = 30.f;
            SmashEngine e; e.prepare (sr);
            std::vector<float> in; Rng rng (4);
            const auto o = render (e, p, sr, 0.2, [&] (int, float& l, float& r) { l = r = rng.nextBi(); in.push_back (l); });
            const size_t lat = (size_t) e.getLatency();
            double err = e.getLatency() == SmashEngine::latencyFor (q, tp, sr) ? 0.0 : 9.0;
            for (size_t i = lat; i < in.size(); ++i) err = std::max (err, (double) std::abs (o.l[i] - in[i - lat]));
            std::snprintf (name, sizeof name, "bypass is a bit-exact %d-sample delay (max error)", (int) lat);
            check (err == 0.0, name, err, 0.0);
        }

    // Quality, route and mode changes on a playing sine: no clicks.
    SmashEngine e; e.prepare (sr);
    double step = 0; float prev = 0.f;
    const int blocks = (int) (sr * 3.0 / kChunk);
    for (int k = 0; k < blocks; ++k)
    {
        EngineParams p; const int phase = k * 12 / blocks;
        p.quality = phase % 3; p.route = (phase / 2) % 3; p.tape.mode = phase % 4; p.truePeak = phase % 5 != 0; p.ms = phase % 2 == 1;
        float l[kChunk], r[kChunk];
        for (int i = 0; i < kChunk; ++i) l[i] = r[i] = 0.25f * (float) std::sin (2.0 * kPiD * 200.0 * (k * kChunk + i) / sr);
        e.setParams (p); e.process (l, r, kChunk, -1.0);
        for (int i = 0; i < kChunk; ++i) { if (k > 100) step = std::max (step, (double) std::abs (l[i] - prev)); prev = l[i]; }
    }
    check (step < 0.05, "switching quality, route and mode doesn't click (step)", step, 0.02);
}

static void testBrick (double sr)
{
    EngineParams p; for (auto& b : p.band) { b.pushDb = 30.f; b.density = 1.f; }
    SmashEngine e; e.prepare (sr);
    Rng rng (2);
    render (e, p, sr, 2.5, [&] (int, float& l, float& r) { l = r = rng.nextBi() * 0.5f; });
    check (e.meters.brickSec.load() < 3.f, "brick timer after 2.5 s (s)", e.meters.brickSec.load(), 2.4);
    render (e, p, sr, 1.0, [&] (int, float& l, float& r) { l = r = rng.nextBi() * 0.5f; });
    check (e.meters.brickSec.load() >= 3.f, "brick timer after 3.5 s (s)", e.meters.brickSec.load(), 3.4);
    render (e, p, sr, 0.5, [&] (int, float& l, float& r) { l = r = 0.f; });
    check (e.meters.brickSec.load() == 0.f, "brick timer clears on silence (s)", e.meters.brickSec.load(), 0.0);
}

static void testStress (double sr)
{
    SmashEngine e; e.prepare (sr);
    e.scope.active.store (true);
    Rng rng (5); EngineParams p; double peak = 0; bool finite = true;
    const int blocks = (int) (sr * 6.0 / kChunk);
    for (int k = 0; k < blocks; ++k)
    {
        if (k % 90 == 0)
        {
            auto pick = [&] (int n) { return (int) (rng.nextInt() % (uint32_t) n); };
            p.quality = pick (3); p.route = pick (3); p.character = pick (3); p.ms = pick (2) != 0; p.truePeak = pick (2) != 0; p.delta = pick (4) == 0; p.match = pick (2) != 0;
            p.xLow = 40.f + 560.f * rng.next01(); p.xHigh = 1000.f + 11000.f * rng.next01(); p.inDb = 24.f * rng.nextBi(); p.sideDb = 24.f * rng.next01();
            p.outDb = 18.f; p.ceilDb = 0.f; p.mix = rng.next01(); p.masterKnee = rng.next01();
            for (auto& b : p.band) { b.pushDb = -12.f + 48.f * rng.next01(); b.ceilDb = -24.f * rng.next01(); b.knee = rng.next01(); b.density = rng.next01(); b.bypass = pick (4) == 0; }
            p.tape.mode = pick (4); p.tape.speed = pick (3); p.tape.comp = pick (5); p.tape.warmth = pick (8); p.tape.driveDb = 30.f * rng.next01();
            p.tape.wow = rng.next01(); p.tape.pump = rng.next01(); p.tape.bumpDb = 9.f * rng.next01(); p.tape.cycleSec = 0.02 + rng.next01();
        }
        float l[kChunk], r[kChunk];
        for (int i = 0; i < kChunk; ++i) { l[i] = 4.f * rng.nextBi(); r[i] = 4.f * rng.nextBi(); }
        e.setParams (p); e.process (l, r, kChunk, k % 700 < 350 ? k * 0.013 : -1.0);
        for (int i = 0; i < kChunk; ++i) { finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]); peak = std::max ({ peak, (double) std::abs (l[i]), (double) std::abs (r[i]) }); }
    }
    check (finite && peak <= 1.0, "stress: finite and under 0 dBFS (peak)", peak, 1.0);
}

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    testTiming();
    testAliasing();
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("---- %.0f Hz\n", sr);
        testCrossover (sr);
        testOversampler (sr);
        testClean (sr);
        testCeiling (sr);
        testMatch (sr);
        testBands (sr);
        testTape (sr);
        testBypassAndSwitching (sr);
        testBrick (sr);
        testStress (sr);
    }
    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL DSP TESTS PASSED" : "DSP TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
