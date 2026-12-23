#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <set>
#include "Parameters.h"
#include "dsp/SmashEngine.h"

class TriSmasherProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    TriSmasherProcessor();
    ~TriSmasherProcessor() override;

    // ---- AudioProcessor -------------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { resetRequest.store (true); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter (pid::bypass); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Tri-Smasher"; }
    bool acceptsMidi() const override  { return true; }      // MIDI Learn only
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    // Presets are chosen inside the plugin (as in Photon 333 v0.1.3): some hosts re-send the
    // program number when a project opens, which would overwrite the recalled sound.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Tri-Smasher"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- Shared with the editor (message thread) -----------------------------------
    juce::AudioProcessorValueTreeState apvts;
    Smash::dsp::SmashEngine engine;                        // meters and scope are lock-free to read

    int   getSkin() const noexcept { return skin; }
    void  setSkin (int s) noexcept;
    float getEditorScale() const noexcept { return editorScale; }
    void  setEditorScale (float s) noexcept { editorScale = juce::jlimit (0.5f, 1.5f, s); }

    void  loadFactoryPreset (int index);                   // locked controls stay put
    /** -1 when the current sound is a loaded user preset rather than a factory one. */
    int   getPresetIndex() const noexcept { return presetIndex; }
    void  markUserPreset() noexcept { presetIndex = -1; }

    // power switches of the two monitors (saved with the session)
    bool isScopeOn() const noexcept { return scopeOn; }
    void setScopeOn (bool b)        { scopeOn = b; nonParamChanged(); }
    bool isTapeMonitorOn() const noexcept { return tapeMonitorOn; }
    void setTapeMonitorOn (bool b)        { tapeMonitorOn = b; nonParamChanged(); }

    // locks: protect a control from presets, Init and Link
    bool isLocked (const juce::String& paramId) const { return locks.count (Smash::lockKey (paramId)) != 0; }
    void setLocked (const juce::String& paramId, bool);
    void clearLocks();
    int  numLocks() const noexcept { return (int) locks.size(); }

    // A/B comparator
    int  getABSlot() const noexcept { return abSlot; }
    void selectAB (int slot);
    void copyABToOther();

    // MIDI learn (mappings saved in plugin state)
    void beginMidiLearn (const juce::String& paramId);
    void cancelMidiLearn() noexcept { learnParam.store (-1); }
    bool isLearning() const noexcept { return learnParam.load() >= 0; }
    juce::String learningParamId() const;
    int  ccForParam (const juce::String& paramId) const;
    void clearMidiMapping (const juce::String& paramId);
    void clearAllMidiMappings();
    int  numMidiMappings() const;

    // live readouts
    std::atomic<float> liveBpm { 120.f };
    std::atomic<bool>  hostPlaying { false }, hostHasTransport { false };
    std::atomic<double> preparedRate { 0.0 };
    std::atomic<int> preparedBlock { 0 }, lastBlock { 0 };

    /** Reports the latency of the current settings if it differs from what the host was told. */
    void updateLatency();

private:
    struct RawParams;                                      // cached std::atomic<float>* pointers
    void timerCallback() override;                         // queued MIDI-CC values, latency
    int  paramIndex (const juce::String& id) const;
    void handleMidi (const juce::MidiMessage&) noexcept;
    void restoreParams (juce::ValueTree);
    void nonParamChanged();

    std::unique_ptr<RawParams> raw;
    std::atomic<bool> resetRequest { false };

    // MIDI learn: CC -> parameter index; values travel to the message thread via a FIFO
    juce::Array<juce::AudioProcessorParameter*> paramList;
    std::array<std::atomic<int>, 128> ccMap;
    std::atomic<int> learnParam { -1 };
    juce::AbstractFifo ccFifo { 512 };
    std::array<std::pair<int, float>, 512> ccQueue {};

    std::set<juce::String> locks;
    std::array<juce::ValueTree, 2> abState;
    int abSlot = 0, presetIndex = 0;
    int skin = 4;                                          // Hardware Edition
    float editorScale = 0.85f;
    bool scopeOn = true, tapeMonitorOn = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TriSmasherProcessor)
};
