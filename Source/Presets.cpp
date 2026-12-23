#include "Presets.h"

namespace Smash
{
const std::vector<FactoryPreset>& factoryPresets()
{
    using namespace pid;
    static const auto D = [] (int den) { return (float) timing::gridForDenominator (den); };

    static const std::vector<FactoryPreset> presets {
        { "Init", {} },
        { "01 Polite Loud", { { push[0], 3 }, { push[1], 3 }, { push[2], 2 }, { density[0], 15 }, { density[1], 20 }, { density[2], 15 },
                              { character, 0 }, { tapeComp, 1 }, { quality, 2 } } },
        { "02 Square Master", { { push[0], 8 }, { push[1], 9 }, { push[2], 8 }, { density[0], 35 }, { density[1], 45 }, { density[2], 40 },
                                { knee[1], 15 }, { knee[2], 0 }, { outKnee, 0 }, { quality, 2 } } },
        { "03 Drum Bus Brick", { { push[0], 7 }, { push[1], 10 }, { push[2], 6 }, { density[0], 25 }, { density[1], 55 }, { density[2], 35 },
                                 { tapeDrive, 6 }, { tapeComp, 3 }, { tapeWarmth, 4 }, { tapeBump, 2.5f } } },
        { "04 Hardcore Kick", { { push[0], 16 }, { push[1], 18 }, { push[2], 10 }, { density[0], 40 }, { knee[0], 40 }, { character, 2 },
                                { xLow, 90 }, { tapeRoute, 0 }, { tapeMode, 2 }, { tapeDrive, 12 }, { tapeIron, 60 }, { outKnee, 5 } } },
        { "05 Fat Bass Iron", { { push[0], 6 }, { push[1], 4 }, { density[0], 45 }, { knee[0], 100 }, { xLow, 180 }, { tapeIron, 90 },
                                { tapeBump, 4 }, { tapeSpeed, 0 }, { tapeDrive, 5 }, { tapeWarmth, 3 } } },
        { "06 Wide Smash", { { push[0], 4 }, { push[1], 6 }, { push[2], 7 }, { density[1], 35 }, { density[2], 45 }, { msOn, 1 }, { msSide, 7 } } },
        { "07 Parallel Thrash", { { push[1], 3 }, { tapeRoute, 2 }, { tapeMode, 2 }, { tapeDrive, 18 }, { tapeComp, 4 }, { tapeBlend, 35 } } },
        { "08 Quarter-Note Pump", { { push[0], 5 }, { push[1], 6 }, { push[2], 5 }, { density[1], 30 }, { density[2], 30 }, { tapeRateGrid, D (4) },
                                    { tapePump, 70 }, { tapeDrive, 10 }, { tapeComp, 1 } } },
        { "09 Septuplet Shredder", { { push[1], 9 }, { push[2], 9 }, { character, 2 }, { tapeMode, 1 }, { tapeDrive, 14 }, { tapeRateGrid, D (28) },
                                     { tapePump, 100 }, { tapeWow, 20 } } },
        { "10 Worn Cassette", { { push[1], 3 }, { density[1], 30 }, { tapeSpeed, 0 }, { tapeWarmth, 6 }, { tapeDrive, 8 }, { tapeRateSync, 0 },
                                { tapeRate, 0.7f }, { tapeWow, 45 }, { tapeIron, 60 }, { tapeBump, 3 } } },
        { "11 Obliterated Synth", { { push[0], 6 }, { push[1], 14 }, { push[2], 12 }, { density[1], 60 }, { density[2], 60 }, { character, 2 },
                                    { tapeRoute, 0 }, { tapeMode, 3 }, { tapeDrive, 15 }, { quality, 2 }, { outMix, 80 } } },
        { "12 Certified Sausage", { { inGain, 6 }, { push[0], 18 }, { push[1], 20 }, { push[2], 18 }, { density[0], 100 }, { density[1], 100 },
                                    { density[2], 100 }, { character, 2 }, { knee[0], 20 }, { knee[1], 0 }, { knee[2], 0 }, { outKnee, 0 },
                                    { tapeDrive, 10 }, { tapeMode, 2 }, { tapeComp, 4 } } },
    };
    return presets;
}

void applyPreset (const FactoryPreset& preset, juce::AudioProcessorValueTreeState& s,
                  const std::function<bool (const juce::String&)>& keep)
{
    for (auto* param : s.processor.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            const auto id = p->getParameterID();
            if (id == pid::bypass || id == pid::intTempo || (keep && keep (id))) continue;
            float v = p->getDefaultValue();
            for (auto& [key, real] : preset.values)
                if (id == key) v = p->convertTo0to1 (real);
            if (! juce::approximatelyEqual (p->getValue(), v)) p->setValueNotifyingHost (v);
        }
}
} // namespace Smash
