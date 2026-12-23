#pragma once
#include "BandSmasher.h"
#include "Crossover.h"

// ============================================================================
//  Tape / thrasher stage: an original Neptune behavioural model, inspired by
//  how the Empirical Labs EL7x Fatso is documented to behave. No circuit, code
//  or measurements were copied. What it takes from the published descriptions:
//    * a soft clipper that is always in the path: 3rd harmonic grows with level
//    * near-instant high-frequency limiting in seven steps, up to 15 dB
//    * a transformer that adds 2nd / 3rd harmonics to the lows only
//    * fixed compressor flavours, from a soft 2:1 to a flattening limiter
//  Tape speed, head bump, wow, pump and the thrash modes are Neptune additions.
//
//  drive -> compressor -> warmth -> iron -> head bump -> saturator -> speed loss
// ============================================================================
namespace Smash::dsp
{
struct TapeParams
{
    bool  on = true;
    int   mode = 0;             // Tape, Crunch, Thrash, Obliterate
    int   speed = 1;            // 7.5, 15, 30 ips
    int   comp = 0;             // Off, Glue, Twenty, Track, Slam
    float driveDb = 0.f;
    int   warmth = 2;           // 0..7
    float iron = 0.3f, bumpDb = 1.f, wow = 0.f, pump = 0.f, blend = 1.f;
    double cycleSec = 2.0;      // wow / pump period
};

class TapeStage
{
public:
    void prepare (double maxRate)
    {
        for (auto& l : lines) l.prepare ((int) (kMaxWowSec * maxRate) + 8);
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : lines) l.clear();
        for (auto& c : ch) c = {};
        env = hfEnv = 0.f; compDb = 0.f; compGain = warmGain = 1.f; compTo = warmTo = 1.f; phase = 0.0; count = 0; lfo = 0.f; vu = 0.f;
        applyTuning();
    }

    void setRate (double rate, int factor) noexcept
    {
        fs = rate; tick = 8 * factor;
        const float f = (float) fs;
        for (auto* s : { &drive, &makeup, &iron, &bump, &wowAmt }) s->setTime (25.f, f);
        fast   = 1.f - std::exp (-1.f / (0.0001f * f));
        envRel = std::exp (-1.f / (0.008f * f));
        hfRel  = std::exp (-1.f / (0.004f * f));
        lfoCoef = 1.f - std::exp (-1.f / (0.012f * f));
        vuCoef = 1.f - std::exp (-1.f / (0.12f * f));
        applyTuning();
    }

    /** Continuous settings. Mode, speed and compressor change only via setShape(), while the engine is muted. */
    void setParams (const TapeParams& p, bool snap) noexcept
    {
        driveDb = p.driveDb;
        makeup.target = std::pow (dbToGain (p.driveDb), -0.72f);
        iron.target = p.iron; bump.target = dbToGain (p.bumpDb) - 1.f;
        warmth = std::clamp (p.warmth, 0, 7); pump = p.pump;
        cycle = std::max (0.02, p.cycleSec);
        // Wow is set as pitch deviation (1 % at full), so its feel doesn't depend on the rate.
        wowAmt.target = p.wow <= 0.f ? 0.f : (float) (std::min (kMaxWowSec, 0.01 * p.wow / (3.14159265 * (1.0 / cycle))) * fs);
        if (snap) { drive.snap (dbToGain (driveDb)); for (auto* s : { &makeup, &iron, &bump, &wowAmt }) s->snap (s->target); }
    }

    void setShape (int newMode, int newSpeed, int newComp) noexcept
    {
        mode = std::clamp (newMode, 0, 3); speed = std::clamp (newSpeed, 0, 2); comp = std::clamp (newComp, 0, 4);
        applyTuning();
    }

    /** Position in the modulation cycle, in cycles; negative = run free. */
    void setPhase (double cycles) noexcept { if (cycles >= 0.0) phase = cycles - std::floor (cycles); }

    void process (float& l, float& r) noexcept
    {
        // ---- modulation --------------------------------------------------------------
        phase += 1.0 / (cycle * fs);
        if (phase >= 1.0) phase -= std::floor (phase);
        if (--count <= 0) { count = tick; update(); }
        lfo += lfoCoef * (lfoTo - lfo);

        const float g = drive.next(), mk = makeup.next(), fe = iron.next(), bm = bump.next(), wow = wowAmt.next();
        compGain += fast * (compTo - compGain);
        warmGain += fast * (warmTo - warmGain);
        float x[2] = { l * g, r * g };

        env = std::max (env * envRel, std::max (std::abs (x[0]), std::abs (x[1])));
        float hfPeak = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            auto& s = ch[(size_t) c];
            float v = x[c] * compGain;

            const float low6k = s.hfSplit.lp (v), top = v - low6k;                // warmth: only the top is limited
            hfPeak = std::max (hfPeak, std::abs (top));
            v = low6k + top * warmGain;

            const float low = s.ironLp.lp (v);                                    // iron: low-end harmonics
            const float h = (softSat (2.5f * low + 0.25f) - kIronBias) * (1.f / 2.366f);
            v += fe * (0.25f * low + 0.75f * (h - low));

            double lo, bp, hi;
            s.bump.run (v, lo, bp, hi);
            v += bm * (float) (s.bump.k * bp);

            v = saturate (v, s);
            if (useLoss) v = s.loss.lp (v);
            s.dc += dcCoef * ((double) v - s.dc);                                 // asymmetry leaves DC behind
            v = (float) ((double) v - s.dc) * mk;

            lines[(size_t) c].push (v);
            const float d = wow * lfo;
            x[c] = d < 1.f ? lines[(size_t) c].readLinear (d) : lines[(size_t) c].read (d);
        }
        hfEnv = std::max (hfEnv * hfRel, hfPeak);
        l = x[0]; r = x[1];
        vu += vuCoef * (std::max (std::abs (l), std::abs (r)) - vu);
    }

    float  getCompDb() const noexcept   { return compDb; }
    float  getWarmthDb() const noexcept { return 20.f * std::log10 (std::max (0.01f, warmGain)); }
    float  getVu() const noexcept       { return vu; }
    double getPhase() const noexcept    { return phase; }

private:
    static constexpr double kMaxWowSec = 0.006;
    static constexpr float  kIronBias = 0.24546485f;      // softSat (0.25)
    struct Channel { OnePole hfSplit, ironLp, loss, bite; Svf bump; double dc = 0.0; };

    float saturate (float u, Channel& s) const noexcept
    {
        switch (mode)
        {
            case 0:  return softSat (0.9f * u) * (1.f / 0.9f);                                     // Tape
            case 1:                                                                                // Crunch: lopsided
            {
                auto f = [] (float v) { return v >= 0.f ? softSat (1.3f * v) * (1.f / 1.3f) : softSat (0.7f * v) * (1.f / 0.7f); };
                return f (u + 0.12f) - 0.11914f;
            }
            case 2:                                                                                // Thrash: bite, then a wall
            {
                const float v = 1.5f * u + 0.8f * s.bite.hp (u);
                return 0.95f * clipShape (v, 0.25f);
            }
            default:                                                                               // Obliterate: wall + foldback
            {
                const float v = 1.8f * u + 0.8f * s.bite.hp (u);
                return 0.65f * std::clamp (v, -1.f, 1.f) + 0.35f * std::sin (1.9f * std::clamp (v, -8.f, 8.f));
            }
        }
    }

    void applyTuning() noexcept
    {
        static constexpr float bumpHz[] = { 45.f, 65.f, 100.f }, lossHz[] = { 10500.f, 17000.f, 28000.f };
        const float f = (float) fs;
        for (auto& c : ch)
        {
            c.hfSplit.setCutoff (6000.f, f); c.ironLp.setCutoff (120.f, f); c.bite.setCutoff (2500.f, f);
            c.loss.setCutoff (lossHz[speed], f);
            c.bump.set (bumpHz[speed], fs, 1.1);
        }
        useLoss = lossHz[speed] < 0.4f * f;
        dcCoef = 1.0 - std::exp (-2.0 * 3.14159265358979 * 6.0 / fs);
    }

    struct CompSpec { float ratio, thr, knee, attMs, relMs; };
    static float reduction (const CompSpec& c, float db) noexcept               // dB of gain reduction, <= 0
    {
        const float over = db - c.thr, slope = 1.f / c.ratio - 1.f;
        if (over <= -0.5f * c.knee) return 0.f;
        if (over < 0.5f * c.knee) { const float t = over + 0.5f * c.knee; return slope * t * t / (2.f * c.knee); }
        return slope * over;
    }

    void update() noexcept
    {
        static constexpr CompSpec specs[] = { { 1.f, 0.f, 1.f, 1.f, 1.f }, { 2.f, -16.f, 15.f, 25.f, 80.f }, { 20.f, -12.f, 4.f, 8.f, 50.f },
                                              { 6.f, -14.f, 8.f, 1.5f, 90.f }, { 60.f, -22.f, 1.f, 0.4f, 130.f } };
        const float dt = (float) (tick / fs);
        lfoTo = 0.5f - 0.5f * std::cos (6.2831853f * (float) phase);
        drive.target = dbToGain (driveDb + pump * 8.f * (2.f * lfoTo - 1.f));

        if (comp == 0) { compDb += 0.1f * (0.f - compDb); compTo = dbToGain (compDb); }
        else
        {
            const auto& c = specs[comp];
            const float want = reduction (c, 20.f * std::log10 (env + 1.0e-6f));
            compDb += (1.f - std::exp (-dt / (0.001f * (want < compDb ? c.attMs : c.relMs)))) * (want - compDb);
            compTo = dbToGain (compDb - 0.6f * reduction (c, -8.f));            // fixed make-up
        }

        // Warmth: each step lowers the threshold 4 dB.
        const float over = warmth == 0 ? 0.f : 20.f * std::log10 (hfEnv + 1.0e-6f) + 10.f + 4.f * (float) warmth;
        warmTo = dbToGain (-std::clamp (0.75f * over, 0.f, 15.f));
    }

    std::array<Channel, 2> ch;
    std::array<DelayLine, 2> lines;
    Smooth drive, makeup, iron, bump, wowAmt;
    double fs = 48000.0, cycle = 2.0, phase = 0.0, dcCoef = 0.001;
    float driveDb = 0.f, pump = 0.f, lfo = 0.f, lfoTo = 0.f, lfoCoef = 0.01f;
    float env = 0.f, envRel = 0.99f, hfEnv = 0.f, hfRel = 0.99f, fast = 0.1f, vu = 0.f, vuCoef = 0.01f;
    float compDb = 0.f, compGain = 1.f, compTo = 1.f, warmGain = 1.f, warmTo = 1.f;
    int warmth = 2, mode = 0, speed = 1, comp = 0, tick = 8, count = 0;
    bool useLoss = true;
};
} // namespace Smash::dsp
