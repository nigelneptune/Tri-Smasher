#pragma once
#include "Widgets.h"

class TriSmasherProcessor;

namespace Neptune
{
/** Solo / mute / bypass keys of one band, next to a bar showing how much its clipper shaves off. */
class BandKeys final : public juce::Component, private juce::Timer
{
public:
    BandKeys (TriSmasherProcessor&, int band, const PanelHooks&);
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    TriSmasherProcessor& proc;
    int band;
    std::array<MiniKey, 3> keys;
    std::array<std::unique_ptr<juce::ParameterAttachment>, 3> atts;
    std::array<bool, 3> state {};
    float clip = 0.f;
};

/** OLED: touched parameter, messages, MIDI Learn and loudness. */
class OledDisplay final : public juce::Component, private juce::Timer
{
public:
    explicit OledDisplay (TriSmasherProcessor&);
    void showParam (const juce::String& paramId);
    void showMessage (const juce::String& text);
    void paint (juce::Graphics&) override;
    std::function<juce::String()> presetName;
private:
    void timerCallback() override { repaint(); }
    TriSmasherProcessor& proc;
    juce::String touchedId, message;
    double touchedAt = -1.0e9, messageAt = -1.0e9;
};

/** IN / OUT L / OUT R bars with peak hold, True Peak Guard reduction and loudness. Click resets the hold. */
class MeterBridge final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit MeterBridge (TriSmasherProcessor&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    TriSmasherProcessor& proc;
    std::array<float, 3> level {}, hold {};
    float gr = 0.f;
};
} // namespace Neptune
