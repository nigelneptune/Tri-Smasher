#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Skins.h"

class TriSmasherProcessor;

namespace Neptune
{
/** Scrolling level history: the input behind, the output in front, so you can watch transients turn into a brick.
    POWER really switches it off: the timer stops, the audio thread stops recording and nothing is redrawn. */
class SausageScope final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit SausageScope (TriSmasherProcessor&);
    ~SausageScope() override;
    void syncFromState();                          // after a session recall
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isRunning() const noexcept { return isTimerRunning(); }
private:
    void timerCallback() override;
    TriSmasherProcessor& proc;
    juce::TextButton power { "PWR" };
    int lastWrite = -1;
};

/** The deck: reels, capstan, tape path, warmth lamps and level needle. Turns while the host plays or signal passes,
    at the chosen tape speed, and wobbles with Wow. POWER stops its timer and all repaints. The sound is unaffected. */
class TapeMonitor final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit TapeMonitor (TriSmasherProcessor&);
    ~TapeMonitor() override;
    void syncFromState();
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isRunning() const noexcept { return isTimerRunning(); }
private:
    void timerCallback() override;
    TriSmasherProcessor& proc;
    juce::TextButton power { "PWR" };
    float angle = 0.f, spin = 0.f, needle = 0.f, warm = 0.f, comp = 0.f;
    bool still = false;
};

/** Lights up after the output has been pinned to the ceiling for three seconds. */
class BrickLamp final : public juce::Component, private juce::Timer
{
public:
    explicit BrickLamp (TriSmasherProcessor&);
    void paint (juce::Graphics&) override;
    void visibilityChanged() override { if (isVisible()) startTimerHz (6); else stopTimer(); }
    void setLit (bool);
private:
    void timerCallback() override;
    TriSmasherProcessor& proc;
    bool lit = false;
    int linger = 0;
};
} // namespace Neptune
