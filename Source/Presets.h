#pragma once
#include "Parameters.h"
#include <functional>

namespace Smash
{
struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;     // real values; everything else = default
};

/** Read-only. Index 0 is Init. Append only: the index is saved in sessions. */
const std::vector<FactoryPreset>& factoryPresets();

/** Resets every parameter except Bypass, Internal Tempo and anything keep() claims, then applies the preset. */
void applyPreset (const FactoryPreset&, juce::AudioProcessorValueTreeState&,
                  const std::function<bool (const juce::String& paramId)>& keep = {});
} // namespace Smash
