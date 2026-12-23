#pragma once
#include "PluginProcessor.h"
#include "gui/Skins.h"
#include "gui/Instruments.h"
#include "gui/Monitors.h"
#include "gui/About.h"

/** Front panel at a fixed design size, drawn with vectors so it scales crisply. */
class TriSmasherPanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1240, H = 880;

    TriSmasherPanel (TriSmasherProcessor&, Neptune::SkinLookAndFeel&);
    ~TriSmasherPanel() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void applySkin (int index, bool animate);
    void showAbout (bool);

    Neptune::PanelHooks hooks;
    Neptune::BrickLamp& getBrickLamp() noexcept { return brickLamp; }
    Neptune::SausageScope& getScope() noexcept { return scope; }
    Neptune::TapeMonitor& getTapeMonitor() noexcept { return tapeMonitor; }
    std::function<void (float)> onScale;

private:
    struct Section
    {
        juce::String title; juce::Rectangle<int> area; std::vector<juce::Component*> comps;
        const char *printLeft = nullptr, *printRight = nullptr;              // Loudness War skin
    };
    void timerCallback() override;
    void info (const juce::String& text) { oled.showMessage (text); }
    void showMainMenu();
    void showParamMenu (const juce::String& paramId);
    void saveUserPreset();
    void loadUserPreset();
    void linkBegin (const juce::String& paramId);
    void linkMove (const juce::String& paramId);

    TriSmasherProcessor& proc;
    Neptune::SkinLookAndFeel& lnf;
    juce::String lastTouched;

    // Link: where the edited control and its siblings stood when the edit began
    juce::String linkId;
    float linkStart = 0.f;
    std::vector<std::pair<juce::String, float>> linkSiblings;

    std::vector<std::unique_ptr<juce::Component>> owned;
    template <typename T, typename... Args> T* make (Args&&... args)
    {
        auto c = std::make_unique<T> (std::forward<Args> (args)...);
        auto* rawPtr = c.get();
        addAndMakeVisible (*rawPtr);
        owned.push_back (std::move (c));
        return rawPtr;
    }
    std::vector<Section> sections;

    juce::ComboBox presetBox, skinBox;
    Neptune::EmblemButton emblem;
    juce::TextButton abA { "A" }, abB { "B" }, abCopy { "A>B" }, menuButton { "MENU" };
    Neptune::OledDisplay oled;
    Neptune::MeterBridge meterBridge;
    Neptune::SausageScope scope;
    Neptune::TapeMonitor tapeMonitor;
    Neptune::BrickLamp brickLamp;
    Neptune::AboutOverlay about;
    std::unique_ptr<juce::FileChooser> chooser;
    bool shownScopeOn = true, shownTapeOn = true;

    juce::Image fadeSnapshot, plate;
    float fadeAlpha = 0.f;
};

class TriSmasherEditor final : public juce::AudioProcessorEditor
{
public:
    explicit TriSmasherEditor (TriSmasherProcessor&);
    ~TriSmasherEditor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    TriSmasherPanel& getPanel() noexcept { return panel; }

private:
    TriSmasherProcessor& proc;
    Neptune::SkinLookAndFeel lnf;
    TriSmasherPanel panel;
    juce::TooltipWindow tooltips { this, 700 };
};
