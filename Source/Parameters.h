#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include "dsp/Timing.h"

// ============================================================================
//  Neptune Tri-Smasher - parameter IDs.
//  These strings are the contract between VST3, AU and saved sessions.
//  NEVER rename, reorder or re-range an ID once released; append new ones only,
//  with a higher version hint.
//
//  Suite conventions: out_mix, out_gain, out_boost, out_ceiling, bypass and
//  int_tempo mean the same as in DoppelVerb. Timed controls come in fours:
//  <id>, <id>_sync, <id>_grid (division) and <id>_feel (STR / T / D).
// ============================================================================
namespace pid
{
    // --- Engine -----------------------------------------------------------------
    inline constexpr const char* inGain      = "in_gain";        // dB
    inline constexpr const char* xLow        = "xover_low";      // Hz
    inline constexpr const char* xHigh       = "xover_high";     // Hz
    inline constexpr const char* character   = "character";
    inline constexpr const char* quality     = "quality";        // oversampling
    inline constexpr const char* link        = "band_link";
    inline constexpr const char* msOn        = "ms_on";
    inline constexpr const char* msSide      = "ms_side";        // dB, mid / high bands
    inline constexpr const char* msAnchor    = "ms_anchor";      // %, mono low band

    // --- Bands: <band>_<control> ----------------------------------------------------
    inline constexpr const char* bandNames[] = { "low", "mid", "high" };
    inline constexpr const char* push[]      = { "low_push",    "mid_push",    "high_push" };       // dB
    inline constexpr const char* density[]   = { "low_density", "mid_density", "high_density" };    // %
    inline constexpr const char* knee[]      = { "low_knee",    "mid_knee",    "high_knee" };       // %
    inline constexpr const char* ceil[]      = { "low_ceiling", "mid_ceiling", "high_ceiling" };    // dB
    inline constexpr const char* solo[]      = { "low_solo",    "mid_solo",    "high_solo" };
    inline constexpr const char* mute[]      = { "low_mute",    "mid_mute",    "high_mute" };
    inline constexpr const char* bandByp[]   = { "low_bypass",  "mid_bypass",  "high_bypass" };

    // --- Tape / thrasher --------------------------------------------------------------
    inline constexpr const char* tapeOn      = "tape_on";
    inline constexpr const char* tapeRoute   = "tape_route";
    inline constexpr const char* tapeMode    = "tape_mode";
    inline constexpr const char* tapeDrive   = "tape_drive";     // dB
    inline constexpr const char* tapeWarmth  = "tape_warmth";    // step 0..7
    inline constexpr const char* tapeComp    = "tape_comp";
    inline constexpr const char* tapeIron    = "tape_iron";      // %
    inline constexpr const char* tapeBump    = "tape_bump";      // dB
    inline constexpr const char* tapeSpeed   = "tape_speed";     // ips
    inline constexpr const char* tapeRate    = "tape_rate";      // Hz
    inline constexpr const char* tapeRateSync = "tape_rate_sync";
    inline constexpr const char* tapeRateGrid = "tape_rate_grid";
    inline constexpr const char* tapeRateFeel = "tape_rate_feel";
    inline constexpr const char* tapeWow     = "tape_wow";       // %
    inline constexpr const char* tapePump    = "tape_pump";      // %
    inline constexpr const char* tapeBlend   = "tape_blend";     // %

    // --- Output -----------------------------------------------------------------------
    inline constexpr const char* outKnee     = "out_knee";       // %, master clip
    inline constexpr const char* outMix      = "out_mix";        // %
    inline constexpr const char* outGain     = "out_gain";       // dB, before the ceiling
    inline constexpr const char* outBoost    = "out_boost";      // 0 / +6 / +12 dB
    inline constexpr const char* outMatch    = "out_match";      // loudness lock
    inline constexpr const char* outDelta    = "out_delta";
    inline constexpr const char* outTp       = "out_truepeak";
    inline constexpr const char* outCeiling  = "out_ceiling";    // dBFS
    inline constexpr const char* bypass      = "bypass";
    inline constexpr const char* intTempo    = "int_tempo";      // BPM, when the host gives none
}

namespace Smash
{
inline constexpr const char* kVersion = "0.1.0";
inline constexpr int kStateVersion = 1;

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

juce::StringArray gridNames();      // "8 bars" ... "1/128"
juce::StringArray feelNames();      // "STR", "T", "D"

struct Division { int grid; int feel; };

/** "1/28", "1/16T", "1/8 dotted", "2 bars", "3/16" (nearest entry). A bare "16" is
    only taken as 1/16 when allowBareNumber is set. Text without a feel means straight. */
std::optional<Division> parseDivision (const juce::String& text, bool allowBareNumber);
juce::String divisionText (int grid, int feel);     // "1/28", "1/16 T"

/** Lock key of a parameter: the four parts of a timed control share one lock. */
juce::String lockKey (const juce::String& paramId);

/** The same control on the other two bands, for Link. Empty for anything that doesn't gang. */
juce::StringArray linkedSiblings (const juce::String& paramId);

/** One complete, undo-friendly host gesture. */
void setReal (juce::AudioProcessorValueTreeState&, const juce::String& id, float realValue);
} // namespace Smash
