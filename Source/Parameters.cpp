#include "Parameters.h"

namespace Smash
{
using APF = juce::AudioParameterFloat;
using APC = juce::AudioParameterChoice;
using NR  = juce::NormalisableRange<float>;

/** A switch that always reports exactly 0 or 1. juce::AudioParameterBool keeps whatever raw number the host
    sent (0.795 = on), and a recall that doesn't flip the switch leaves it there, so hosts read back a stray value. */
struct SwitchParameter final : juce::AudioParameterBool
{
    using juce::AudioParameterBool::AudioParameterBool;
private:
    float getValue() const override { return get() ? 1.f : 0.f; }
};
using APB = SwitchParameter;

static juce::ParameterID id (const char* s) { return { s, 1 }; }

static NR skewed (float lo, float hi, float centre)
{
    NR r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}

static juce::AudioParameterFloatAttributes unit (const char* label, int decimals)
{
    return juce::AudioParameterFloatAttributes().withLabel (label)
        .withStringFromValueFunction ([decimals] (float v, int)
        {
            return decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
        });
}

juce::StringArray gridNames()
{
    juce::StringArray n;
    for (int b : timing::kBars) n.add (juce::String (b) + (b == 1 ? " bar" : " bars"));
    for (int d : timing::kDens) n.add ("1/" + juce::String (d));
    return n;
}

juce::StringArray feelNames() { return { "STR", "T", "D" }; }

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto add = [&p] (auto* param) { p.emplace_back (param); };
    auto timed = [&add] (const char* sync, const char* grid, const char* feel, const juce::String& name, bool syncOn, int gridDefault)
    {
        add (new APB (id (sync), name + " Sync", syncOn));
        add (new APC (id (grid), name + " Division", gridNames(), gridDefault));
        add (new APC (id (feel), name + " Feel", feelNames(), 0));
    };
    // ---- Engine --------------------------------------------------------------------
    add (new APF (id (pid::inGain),    "Input Gain",     NR (-24.f, 24.f), 0.f, unit ("dB", 1)));
    add (new APF (id (pid::xLow),      "Low Crossover",  skewed (40.f, 600.f, 150.f), 120.f, unit ("Hz", 0)));
    add (new APF (id (pid::xHigh),     "High Crossover", skewed (1000.f, 12000.f, 3500.f), 3500.f, unit ("Hz", 0)));
    add (new APC (id (pid::character), "Character",      juce::StringArray { "Smooth", "Push", "Crush" }, 1));
    add (new APC (id (pid::quality),   "Oversampling",   juce::StringArray { "Eco 1x", "2x", "4x" }, 1));
    add (new APB (id (pid::link),      "Link Bands", false));
    add (new APB (id (pid::msOn),      "Mid/Side", false));
    add (new APF (id (pid::msSide),    "Side Push",      NR (-12.f, 24.f), 0.f, unit ("dB", 1)));
    add (new APF (id (pid::msAnchor),  "Low Anchor",     NR (0.f, 100.f), 100.f, unit ("%", 0)));

    // ---- Bands: the lows start round and thick, the highs start hard ---------------------
    static constexpr const char* names[] = { "Low", "Mid", "High" };
    static constexpr float knees[] = { 70.f, 35.f, 15.f };
    for (int b = 0; b < 3; ++b)
    {
        const juce::String n (names[b]);
        add (new APF (id (pid::push[b]),    n + " Push",    NR (-12.f, 36.f), 0.f, unit ("dB", 1)));
        add (new APF (id (pid::density[b]), n + " Density", NR (0.f, 100.f), 0.f, unit ("%", 0)));
        add (new APF (id (pid::knee[b]),    n + " Knee",    NR (0.f, 100.f), knees[b], unit ("%", 0)));
        add (new APF (id (pid::ceil[b]),    n + " Clip",    NR (-24.f, 0.f), 0.f, unit ("dB", 1)));
        add (new APB (id (pid::solo[b]),    n + " Solo", false));
        add (new APB (id (pid::mute[b]),    n + " Mute", false));
        add (new APB (id (pid::bandByp[b]), n + " Bypass", false));
    }

    // ---- Tape / thrasher ------------------------------------------------------------------
    add (new APB (id (pid::tapeOn),     "Tape On", true));
    add (new APC (id (pid::tapeRoute),  "Tape Route",  juce::StringArray { "Pre-Clip", "Post-Clip", "Parallel" }, 1));
    add (new APC (id (pid::tapeMode),   "Tape Mode",   juce::StringArray { "Tape", "Crunch", "Thrash", "Obliterate" }, 0));
    add (new APF (id (pid::tapeDrive),  "Tape Drive",  NR (0.f, 30.f), 0.f, unit ("dB", 1)));
    add (new APF (id (pid::tapeWarmth), "Tape Warmth", NR (0.f, 7.f, 1.f), 2.f, unit ("", 0)));
    add (new APC (id (pid::tapeComp),   "Tape Comp",   juce::StringArray { "Off", "Glue", "Twenty", "Track", "Slam" }, 0));
    add (new APF (id (pid::tapeIron),   "Iron",        NR (0.f, 100.f), 30.f, unit ("%", 0)));
    add (new APF (id (pid::tapeBump),   "Head Bump",   NR (0.f, 9.f), 1.f, unit ("dB", 1)));
    add (new APC (id (pid::tapeSpeed),  "Tape Speed",  juce::StringArray { "7.5 ips", "15 ips", "30 ips" }, 1));
    add (new APF (id (pid::tapeRate),   "Tape Mod Rate", skewed (0.02f, 20.f, 1.f), 0.5f, unit ("Hz", 2)));
    timed (pid::tapeRateSync, pid::tapeRateGrid, pid::tapeRateFeel, "Tape Mod Rate", true, timing::gridForDenominator (4));
    add (new APF (id (pid::tapeWow),    "Wow",         NR (0.f, 100.f), 0.f, unit ("%", 0)));
    add (new APF (id (pid::tapePump),   "Tape Pump",   NR (0.f, 100.f), 0.f, unit ("%", 0)));
    add (new APF (id (pid::tapeBlend),  "Tape Blend",  NR (0.f, 100.f), 100.f, unit ("%", 0)));

    // ---- Output ------------------------------------------------------------------------------
    add (new APF (id (pid::outKnee),    "Master Knee", NR (0.f, 100.f), 20.f, unit ("%", 0)));
    add (new APF (id (pid::outMix),     "Dry/Wet",     NR (0.f, 100.f), 100.f, unit ("%", 0)));
    add (new APF (id (pid::outGain),    "Output Gain", NR (-24.f, 6.f), 0.f, unit ("dB", 1)));
    add (new APC (id (pid::outBoost),   "Output Boost", juce::StringArray { "0 dB", "+6 dB", "+12 dB" }, 0));
    add (new APB (id (pid::outMatch),   "Loudness Match", false));
    add (new APB (id (pid::outDelta),   "Delta Listen", false));
    add (new APB (id (pid::outTp),      "True Peak Guard", true));
    add (new APF (id (pid::outCeiling), "Ceiling",     NR (-12.f, 0.f), -1.f, unit ("dB", 1)));
    add (new APB (id (pid::bypass),     "Bypass", false));
    add (new APF (id (pid::intTempo),   "Internal Tempo", NR (20.f, 300.f), 120.f, unit ("BPM", 1)));
    return { p.begin(), p.end() };
}

std::optional<Division> parseDivision (const juce::String& raw, bool allowBareNumber)
{
    auto s = raw.trim().toLowerCase().removeCharacters (" \t_-");
    if (s.isEmpty() || ! juce::CharacterFunctions::isDigit (s[0])) return std::nullopt;

    // Bars, e.g. "2 bars", "1bar"
    if (s.contains ("bar"))
    {
        const double want = juce::jmax (0.01, s.getDoubleValue());
        const auto rest = s.fromFirstOccurrenceOf ("bar", false, false).trimCharactersAtStart ("s");
        int best = 0;
        for (int i = 1; i < timing::kNumBars; ++i)
            if (std::abs (std::log (timing::kBars[i] / want)) < std::abs (std::log (timing::kBars[best] / want))) best = i;
        return Division { best, rest.startsWithChar ('t') ? timing::Triplet : rest.startsWithChar ('d') ? timing::Dotted : timing::Straight };
    }

    // Leading "a/b" or bare "b", then an optional feel suffix
    int split = 0;
    while (split < s.length() && (juce::CharacterFunctions::isDigit (s[split]) || s[split] == '/')) ++split;
    const auto number = s.substring (0, split), suffix = s.substring (split);

    int feel = timing::Straight;
    if      (suffix == "t" || suffix.startsWith ("trip"))                   feel = timing::Triplet;
    else if (suffix == "d" || suffix == "." || suffix.startsWith ("dot"))   feel = timing::Dotted;
    else if (suffix.isNotEmpty() && ! suffix.startsWith ("str"))            return std::nullopt;    // "16ms", "2.5hz"...

    double wholeNotes = 0.0;
    if (number.containsChar ('/'))
    {
        const double a = number.upToFirstOccurrenceOf ("/", false, false).getDoubleValue();
        const double b = number.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
        if (a <= 0.0 || b <= 0.0) return std::nullopt;
        wholeNotes = a / b;
    }
    else
    {
        if (! allowBareNumber || number.getDoubleValue() < 2.0) return std::nullopt;
        wholeNotes = 1.0 / number.getDoubleValue();
    }

    // Nearest entry (exact for everything in the list). Whole notes and longer map to bars.
    int best = 0; double bestErr = 1.0e9;
    for (int i = 0; i < timing::kNumGrid; ++i)
    {
        const double len = i < timing::kNumBars ? (double) timing::kBars[i] : 1.0 / timing::kDens[i - timing::kNumBars];
        const double err = std::abs (std::log (len / wholeNotes));
        if (err < bestErr) { bestErr = err; best = i; }
    }
    return Division { best, feel };
}

juce::String divisionText (int grid, int feel)
{
    static const auto names = gridNames();
    auto t = names[juce::jlimit (0, timing::kNumGrid - 1, grid)];
    if (feel == timing::Triplet) t << " T";
    if (feel == timing::Dotted)  t << " D";
    return t;
}

juce::String lockKey (const juce::String& paramId)
{
    for (auto* suffix : { "_sync", "_grid", "_feel" })
        if (paramId.endsWith (suffix)) return paramId.dropLastCharacters (5);
    return paramId;
}

juce::StringArray linkedSiblings (const juce::String& paramId)
{
    for (auto* family : { &pid::push, &pid::density, &pid::knee, &pid::ceil })
        for (auto* one : *family)
            if (paramId == one)
            {
                juce::StringArray others;
                for (auto* other : *family) if (paramId != other) others.add (other);
                return others;
            }
    return {};
}

void setReal (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, float v)
{
    if (auto* p = s.getParameter (paramId))
    {
        const auto r = p->getNormalisableRange();
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (r.snapToLegalValue (v)));
        p->endChangeGesture();
    }
}
} // namespace Smash
