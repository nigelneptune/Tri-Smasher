#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Skins.h"
#include "InlineValueEditor.h"
#include "../Parameters.h"

namespace Neptune
{
using APVTS = juce::AudioProcessorValueTreeState;

/** What every control needs from the panel (suite conventions: touch -> OLED, right-click -> menu). */
struct PanelHooks
{
    std::function<void (const juce::String& paramId)> touch, menu;
    std::function<bool (const juce::String& paramId)> isLocked;
    std::function<void (const juce::String& paramId)> linkBegin, linkMove;     // around every edit by hand
};

const Skin& skinOf (juce::Component&);
juce::Font monoFont (float height, bool bold = false);
float textWidth (const juce::Font&, const juce::String&);
juce::String tooltipFor (const juce::RangedAudioParameter&);
void styleReadout (InlineValueEditor&, const Skin&);

/** Rotary slider that hands right-clicks to the panel instead of dragging. */
class PanelSlider final : public juce::Slider
{
public:
    explicit PanelSlider (juce::RangedAudioParameter& p) : param (p) {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override { return tooltipFor (param); }
    std::function<void()> onRightClick;
    void setup (const PanelHooks&, const juce::String& id);
private:
    void linked (const std::function<void()>& edit);
    juce::RangedAudioParameter& param;
    const PanelHooks* hooks = nullptr;
    juce::String id;
    bool rightClicked = false;
};

/** Knob + typed readout + legend. */
class Knob final : public juce::Component
{
public:
    Knob (APVTS&, const juce::String& paramId, const juce::String& legend, const PanelHooks&);
    void resized() override;
    void paint (juce::Graphics&) override;
    PanelSlider slider;
    InlineValueEditor readout;
private:
    juce::String id, legend;
    const PanelHooks& hooks;
    std::unique_ptr<APVTS::SliderAttachment> att;
};

/** Small tactile key used under the timed knobs. */
class MiniKey final : public juce::Button
{
public:
    MiniKey() : juce::Button ({}) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onRightClick;
private:
    bool rightClicked = false;
};

struct TimedIds { const char *time, *sync, *grid, *feel; };

/** A control that is either an absolute time / rate or a tempo division.
    Typing decides the mode: "1/28" or "1/8T" switches to sync, "250 ms" or "0.5 Hz" to free. */
class TimedKnob final : public juce::Component
{
public:
    TimedKnob (APVTS&, TimedIds, const juce::String& legend, const PanelHooks&);
    void resized() override;
    void paint (juce::Graphics&) override;
    /** Exactly what Enter in the readout does. Returns false if the text isn't understood. */
    bool commitText (const juce::String&);
    bool isSynced() const noexcept { return synced; }
private:
    void refresh();
    APVTS& state;
    TimedIds ids;
    juce::String legend;
    const PanelHooks& hooks;
    PanelSlider timeSlider, gridSlider;
    InlineValueEditor timeReadout, gridReadout;
    MiniKey syncKey, feelKey;
    std::unique_ptr<APVTS::SliderAttachment> timeAtt, gridAtt;
    std::unique_ptr<juce::ParameterAttachment> syncAtt, feelAtt;
    bool synced = false; int feel = 0;
};

/** Hardware-style bat-handle switch for 2/3-way choices, with a typed readout. */
class ChoiceSwitch final : public juce::Component, public juce::TooltipClient
{
public:
    ChoiceSwitch (APVTS&, const juce::String& paramId, const juce::String& legend, const PanelHooks&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override { return tooltipFor (param); }
private:
    juce::RangedAudioParameter& param;
    juce::ParameterAttachment att;
    InlineValueEditor readout;
    juce::String legend; int index = 0, count = 2;
    const PanelHooks& hooks;
};

/** Square push button with LED window, bound to a bool parameter. */
class LedButton final : public juce::TextButton
{
public:
    LedButton (APVTS&, const juce::String& paramId, const juce::String& text, const PanelHooks&);
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::String getTooltip() override { return tooltipFor (param); }
private:
    juce::RangedAudioParameter& param;
    std::unique_ptr<APVTS::ButtonAttachment> att;
    const PanelHooks& hooks; bool rightClicked = false;
};

} // namespace Neptune
