#include "PluginEditor.h"
#include "Presets.h"
#include "gui/Slogans.h"

using namespace Neptune;
using Smash::setReal;

// =============================================================================== Panel
TriSmasherPanel::TriSmasherPanel (TriSmasherProcessor& p, SkinLookAndFeel& l)
    : proc (p), lnf (l), oled (p), meterBridge (p), scope (p), tapeMonitor (p), brickLamp (p), about (p)
{
    hooks.touch     = [this] (const juce::String& id) { lastTouched = id; oled.showParam (id); };
    hooks.menu      = [this] (const juce::String& id) { showParamMenu (id); };
    hooks.isLocked  = [this] (const juce::String& id) { return proc.isLocked (id); };
    hooks.linkBegin = [this] (const juce::String& id) { linkBegin (id); };
    hooks.linkMove  = [this] (const juce::String& id) { linkMove (id); };

    auto& s = proc.apvts;
    auto K = [&] (const char* id, const char* legend) -> juce::Component* { return make<Knob> (s, id, legend, hooks); };
    auto T = [&] (TimedIds ids, const char* legend) -> juce::Component* { return make<TimedKnob> (s, ids, legend, hooks); };
    auto C = [&] (const char* id, const char* legend) -> juce::Component* { return make<ChoiceSwitch> (s, id, legend, hooks); };
    auto L = [&] (const char* id, const char* text) -> juce::Component* { return make<LedButton> (s, id, text, hooks); };

    sections.push_back ({ "SAUSAGE SCOPE", { 20, 66, 610, 150 }, {}, Slogans::granny, Slogans::sausage });
    sections.push_back ({ "DISPLAY", { 640, 66, 300, 150 }, {} });
    sections.push_back ({ "METERS", { 950, 66, 270, 150 }, {} });

    static constexpr const char* bandTitle[] = { "LOW", "MID", "HIGH" };
    static constexpr const char* bandPrint[][2] = { { Slogans::subtlety, Slogans::moreBrick }, { Slogans::expensive, nullptr },
                                                    { Slogans::earplugs, Slogans::headroom } };
    for (int b = 0; b < 3; ++b)
        sections.push_back ({ bandTitle[b], { 20 + 405 * b, 226, 390, 160 },
            { K (pid::push[b], "Push"), K (pid::density[b], "Density"), K (pid::knee[b], "Knee"), K (pid::ceil[b], "Clip"),
              make<BandKeys> (proc, b, hooks) }, bandPrint[b][0], bandPrint[b][1] });

    sections.push_back ({ "ENGINE", { 20, 396, 690, 146 },
        { K (pid::inGain, "Input"), K (pid::xLow, "Low X"), K (pid::xHigh, "High X"), C (pid::character, "Character"), C (pid::quality, "Oversample"),
          L (pid::link, "LINK"), L (pid::msOn, "M/S"), K (pid::msSide, "Side Push"), K (pid::msAnchor, "Low Anchor") },
        Slogans::ruin, Slogans::hardcore });
    sections.push_back ({ "OUTPUT", { 720, 396, 500, 146 },
        { K (pid::outKnee, "M. Knee"), K (pid::outMix, "Dry/Wet"), K (pid::outGain, "Output"), K (pid::outCeiling, "Ceiling"),
          L (pid::outTp, "TP GUARD"), L (pid::outMatch, "MATCH"), L (pid::outDelta, "DELTA") },
        Slogans::squareMasters, Slogans::oneTrick });

    sections.push_back ({ "TAPE MONITOR", { 20, 552, 340, 292 }, {} });
    sections.push_back ({ "TAPE / THRASHER  (FATSO-INSPIRED)", { 370, 552, 850, 136 },
        { L (pid::tapeOn, "TAPE"), C (pid::tapeRoute, "Route"), K (pid::tapeMode, "Mode"), K (pid::tapeDrive, "Drive"),
          K (pid::tapeWarmth, "Warmth"), K (pid::tapeComp, "Comp"), K (pid::tapeBlend, "Blend") } });
    sections.push_back ({ "TRANSPORT + MODULATION", { 370, 698, 850, 146 },
        { C (pid::tapeSpeed, "Speed"), K (pid::tapeIron, "Iron"), K (pid::tapeBump, "Head Bump"),
          T ({ pid::tapeRate, pid::tapeRateSync, pid::tapeRateGrid, pid::tapeRateFeel }, "Mod Rate"),
          K (pid::tapeWow, "Wow"), K (pid::tapePump, "Pump"), K (pid::intTempo, "Int. Tempo") } });

    for (auto* c : std::initializer_list<juce::Component*> { &scope, &oled, &meterBridge, &tapeMonitor }) addAndMakeVisible (c);
    addChildComponent (brickLamp);
    oled.presetName = [this]
    {
        const int i = proc.getPresetIndex();
        auto& list = Smash::factoryPresets();
        return juce::isPositiveAndBelow (i, (int) list.size()) ? juce::String (list[(size_t) i].name) : juce::String ("User Preset");
    };

    // ---- header ----------------------------------------------------------------------
    emblem.onClick = [this] { showAbout (true); };
    addAndMakeVisible (emblem);
    abA.setTooltip ("A/B compare: slot A");
    abB.setTooltip ("A/B compare: slot B");
    abCopy.setTooltip ("Copy the current slot to the other one");
    abA.onClick = [this] { proc.selectAB (0); info ("A/B: slot A"); };
    abB.onClick = [this] { proc.selectAB (1); info ("A/B: slot B"); };
    abCopy.onClick = [this] { proc.copyABToOther(); info (proc.getABSlot() == 0 ? "Copied A > B" : "Copied B > A"); };
    menuButton.setTooltip ("Utilities: output, UI scale, skins, MIDI learn, locks, presets, about");
    menuButton.onClick = [this] { showMainMenu(); };
    for (auto* b : { &abA, &abB, &abCopy, &menuButton }) addAndMakeVisible (b);

    for (int i = 0; i < (int) Smash::factoryPresets().size(); ++i) presetBox.addItem (Smash::factoryPresets()[(size_t) i].name, i + 1);
    presetBox.setTextWhenNothingSelected ("USER PRESET");
    presetBox.setTooltip ("Factory presets (read-only). MENU > Presets saves your own. Locked controls stay put.");
    presetBox.onChange = [this] { if (presetBox.getSelectedId() > 0) proc.loadFactoryPreset (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);

    skinBox.addItemList (skinNames(), 1);
    skinBox.onChange = [this] { applySkin (skinBox.getSelectedId() - 1, true); };
    addAndMakeVisible (skinBox);

    addChildComponent (about);
    setSize (W, H);
    applySkin (proc.getSkin(), false);
    timerCallback();
    startTimerHz (30);
}

TriSmasherPanel::~TriSmasherPanel() { stopTimer(); }

void TriSmasherPanel::applySkin (int index, bool animate)
{
    index = juce::jlimit (0, kNumSkins - 1, index);
    if (animate && isShowing())
    {
        fadeSnapshot = createComponentSnapshot (getLocalBounds(), true, 1.f);
        fadeAlpha = 1.f;
    }
    proc.setSkin (index);
    lnf.setSkin (getSkin (index));
    plate = {};
    brickLamp.setVisible (getSkin (index).loudnessWar);
    skinBox.setSelectedId (index + 1, juce::dontSendNotification);
    sendLookAndFeelChange();
    repaint();
}

void TriSmasherPanel::showAbout (bool show)
{
    about.setVisible (show);
    if (show) about.toFront (true);
}

// ---- link --------------------------------------------------------------------------------------
void TriSmasherPanel::linkBegin (const juce::String& id)
{
    linkId = {}; linkSiblings.clear();
    if (proc.apvts.getRawParameterValue (pid::link)->load() < 0.5f) return;
    const auto others = Smash::linkedSiblings (id);
    if (others.isEmpty()) return;
    linkId = id;
    linkStart = proc.apvts.getRawParameterValue (id)->load();
    for (auto& o : others)
        if (! proc.isLocked (o)) linkSiblings.push_back ({ o, proc.apvts.getRawParameterValue (o)->load() });
}

void TriSmasherPanel::linkMove (const juce::String& id)
{
    if (id != linkId) return;
    const float delta = proc.apvts.getRawParameterValue (id)->load() - linkStart;
    for (auto& [other, start] : linkSiblings)                       // offsets between the bands are kept
    {
        const auto range = proc.apvts.getParameterRange (other);
        const float want = juce::jlimit (range.start, range.end, start + delta);
        if (std::abs (want - proc.apvts.getRawParameterValue (other)->load()) > 1.0e-3f) setReal (proc.apvts, other, want);
    }
}

// ---- menus ------------------------------------------------------------------------------------
void TriSmasherPanel::mouseDown (const juce::MouseEvent& e) { if (e.mods.isPopupMenu()) showMainMenu(); }

void TriSmasherPanel::showParamMenu (const juce::String& id)
{
    auto* p = proc.apvts.getParameter (id);
    if (p == nullptr) return;
    const int cc = proc.ccForParam (id);
    const bool locked = proc.isLocked (id);

    juce::PopupMenu m;
    m.addSectionHeader (p->getName (40) + "  =  " + valueText (*p));
    m.addItem ("MIDI Learn", [this, id] { proc.beginMidiLearn (id); info ("MIDI learn: move a controller"); });
    m.addItem (cc >= 0 ? "Clear MIDI mapping (CC " + juce::String (cc) + ")" : juce::String ("Clear MIDI mapping"),
               cc >= 0, false, [this, id] { proc.clearMidiMapping (id); info ("Mapping cleared"); });
    if (proc.isLearning()) m.addItem ("Cancel MIDI Learn", [this] { proc.cancelMidiLearn(); });
    m.addSeparator();
    m.addItem ("Lock (protect from presets and Link)", true, locked, [this, id, locked]
    {
        proc.setLocked (id, ! locked); info (locked ? "Unlocked" : "Locked"); repaint();
    });
    m.addItem ("Reset to default", [this, id, p]
    {
        linkBegin (id); setReal (proc.apvts, id, p->convertFrom0to1 (p->getDefaultValue())); linkMove (id);
    });
    m.addSeparator();
    m.addItem ("More utilities...", [this] { showMainMenu(); });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TriSmasherPanel::showMainMenu()
{
    auto val = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    auto put = [this] (const char* id, float v) { return [this, id, v] { setReal (proc.apvts, id, v); }; };
    auto toggle = [&] (juce::PopupMenu& menu, const char* text, const char* id)
    {
        const bool on = val (id) > 0.5f;
        menu.addItem (text, true, on, put (id, on ? 0.f : 1.f));
    };
    juce::PopupMenu m;

    juce::PopupMenu out;
    const int b = juce::roundToInt (val (pid::outBoost));
    out.addItem ("0 dB (Default)", true, b == 0, put (pid::outBoost, 0.f));
    out.addItem ("+6 dB",          true, b == 1, put (pid::outBoost, 1.f));
    out.addItem ("+12 dB",         true, b == 2, put (pid::outBoost, 2.f));
    out.addSeparator();
    toggle (out, "True Peak Guard", pid::outTp);
    toggle (out, "Loudness Match", pid::outMatch);
    toggle (out, "Delta Listen", pid::outDelta);
    toggle (out, "Bypass", pid::bypass);
    m.addSubMenu ("Output", out);

    juce::PopupMenu scale;
    for (int pct : { 75, 100, 125, 150 })
        scale.addItem (juce::String (pct) + "%", [this, pct] { if (onScale) onScale ((float) pct / 100.f); });
    scale.addItem ("Reset Size", [this] { if (onScale) onScale (0.85f); });
    m.addSubMenu ("UI Scale", scale);

    juce::PopupMenu skins;
    const auto names = skinNames();
    for (int i = 0; i < names.size(); ++i)
        skins.addItem (names[i], true, proc.getSkin() == i, [this, i] { applySkin (i, true); });
    m.addSubMenu ("Skin", skins);

    juce::PopupMenu power;
    power.addItem ("Sausage Scope", true, proc.isScopeOn(), [this] { proc.setScopeOn (! proc.isScopeOn()); });
    power.addItem ("Tape Monitor", true, proc.isTapeMonitorOn(), [this] { proc.setTapeMonitorOn (! proc.isTapeMonitorOn()); });
    m.addSubMenu ("Monitors (CPU)", power);

    m.addSeparator();
    juce::PopupMenu midiMenu;
    auto* last = proc.apvts.getParameter (lastTouched);
    midiMenu.addItem (last != nullptr ? "MIDI Learn Last Touched (" + last->getName (24) + ")" : juce::String ("MIDI Learn Last Touched"),
                      last != nullptr, false, [this] { proc.beginMidiLearn (lastTouched); info ("MIDI learn: move a controller"); });
    midiMenu.addItem ("Clear MIDI Mappings (" + juce::String (proc.numMidiMappings()) + ")", proc.numMidiMappings() > 0, false,
                      [this] { proc.clearAllMidiMappings(); info ("All MIDI mappings cleared"); });
    m.addSubMenu ("MIDI", midiMenu);

    juce::PopupMenu presets;
    presets.addItem ("Init Controls", [this] { proc.loadFactoryPreset (0); info ("Init"); });
    presets.addItem ("Save User Preset...", [this] { saveUserPreset(); });
    presets.addItem ("Load User Preset...", [this] { loadUserPreset(); });
    presets.addSeparator();
    presets.addItem ("Clear All Locks (" + juce::String (proc.numLocks()) + ")", proc.numLocks() > 0, false,
                     [this] { proc.clearLocks(); info ("All locks cleared"); repaint(); });
    m.addSubMenu ("Presets", presets);

    juce::PopupMenu ab;
    ab.addItem ("A", true, proc.getABSlot() == 0, [this] { proc.selectAB (0); });
    ab.addItem ("B", true, proc.getABSlot() == 1, [this] { proc.selectAB (1); });
    ab.addItem ("Copy Current to Other Slot", [this] { proc.copyABToOther(); });
    m.addSubMenu ("A/B Compare", ab);

    m.addSeparator();
    m.addItem ("About Tri-Smasher...", [this] { showAbout (true); });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

static juce::File userPresetDir()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Neptune Tri-Smasher").getChildFile ("User Presets");
}

void TriSmasherPanel::saveUserPreset()
{
    userPresetDir().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save User Preset", userPresetDir().getChildFile ("My Brick.trismasher"), "*.trismasher");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("trismasher");
                              juce::MemoryBlock mb;
                              proc.getStateInformation (mb);
                              info (f.replaceWithData (mb.getData(), mb.getSize()) ? "Saved " + f.getFileName() : juce::String ("Save failed"));
                          });
}

void TriSmasherPanel::loadUserPreset()
{
    chooser = std::make_unique<juce::FileChooser> ("Load User Preset", userPresetDir(), "*.trismasher");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              juce::MemoryBlock mb;
                              if (f == juce::File() || ! f.loadFileAsData (mb)) return;
                              const int keepSkin = proc.getSkin();              // a preset is a sound, not a look
                              const float keepScale = proc.getEditorScale();
                              const bool keepScope = proc.isScopeOn(), keepDeck = proc.isTapeMonitorOn();
                              proc.setStateInformation (mb.getData(), (int) mb.getSize());
                              proc.setEditorScale (keepScale);
                              proc.setScopeOn (keepScope); proc.setTapeMonitorOn (keepDeck);
                              applySkin (keepSkin, false);
                              proc.markUserPreset();
                              info ("Loaded " + f.getFileNameWithoutExtension());
                          });
}

// ---- timer / layout / paint ------------------------------------------------------------
void TriSmasherPanel::timerCallback()
{
    abA.setToggleState (proc.getABSlot() == 0, juce::dontSendNotification);
    abB.setToggleState (proc.getABSlot() == 1, juce::dontSendNotification);
    abCopy.setButtonText (proc.getABSlot() == 0 ? "A>B" : "B>A");

    if (proc.getSkin() != skinBox.getSelectedId() - 1) applySkin (proc.getSkin(), false);      // host recalled a state
    if (shownScopeOn != proc.isScopeOn())      { shownScopeOn = proc.isScopeOn(); scope.syncFromState(); }
    if (shownTapeOn != proc.isTapeMonitorOn()) { shownTapeOn = proc.isTapeMonitorOn(); tapeMonitor.syncFromState(); }
    const int preset = proc.getPresetIndex();
    if (presetBox.getSelectedId() != preset + 1) presetBox.setSelectedId (preset + 1, juce::dontSendNotification);

    if (fadeAlpha > 0.f)
    {
        fadeAlpha = juce::jmax (0.f, fadeAlpha - 0.12f);
        if (fadeAlpha <= 0.f) fadeSnapshot = {};
        repaint();
    }
}

void TriSmasherPanel::resized()
{
    for (auto& sec : sections)
    {
        auto area = sec.area.withTrimmedTop (22).reduced (6, 2);
        const int n = (int) sec.comps.size();
        for (int i = 0; i < n; ++i)
        {
            const int x0 = area.getX() + area.getWidth() * i / n, x1 = area.getX() + area.getWidth() * (i + 1) / n;
            const juce::Rectangle<int> cell (x0, area.getY(), x1 - x0, area.getHeight());
            auto* c = sec.comps[(size_t) i];
            if (dynamic_cast<juce::TextButton*> (c) != nullptr)          c->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth() - 6, 84), 50));
            else if (dynamic_cast<TimedKnob*> (c) != nullptr)            c->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth() - 4, 120), cell.getHeight()));
            else                                                         c->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth() - 2, 102), juce::jmin (cell.getHeight(), 132)));
        }
    }
    auto inner = [this] (const juce::String& title)
    {
        for (auto& sec : sections) if (sec.title == title) return sec.area.withTrimmedTop (22).reduced (4, 2);
        jassertfalse; return juce::Rectangle<int>();
    };
    scope.setBounds (inner ("SAUSAGE SCOPE"));
    oled.setBounds (inner ("DISPLAY"));
    meterBridge.setBounds (inner ("METERS"));
    tapeMonitor.setBounds (inner ("TAPE MONITOR"));

    emblem.setBounds (20, 8, 44, 44);
    abA.setBounds (W - 640, 13, 42, 32);
    abB.setBounds (W - 595, 13, 42, 32);
    abCopy.setBounds (W - 550, 13, 50, 32);
    presetBox.setBounds (W - 490, 15, 230, 28);
    skinBox.setBounds (W - 250, 15, 160, 28);
    menuButton.setBounds (W - 80, 11, 60, 36);
    brickLamp.setBounds (W / 2 - 125, H - 31, 250, 25);
    about.setBounds (getLocalBounds());
}

static void drawHazardTape (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (r.toNearestInt());
    g.setColour (juce::Colour (0xff0c0908)); g.fillRect (r);
    g.setColour (colour);
    const float h = r.getHeight();
    for (float x = r.getX() - h; x < r.getRight(); x += 26.f)
    {
        juce::Path stripe;
        stripe.addQuadrilateral (x, r.getBottom(), x + 13.f, r.getBottom(), x + 13.f + h, r.getY(), x + h, r.getY());
        g.fillPath (stripe);
    }
}

void TriSmasherPanel::paint (juce::Graphics& g)
{
    const auto& s = lnf.skin();
    const float scale = juce::jmax (1.f, g.getInternalContext().getPhysicalPixelScaleFactor());

    // The brushed faceplate is expensive, so it is rendered once per skin / scale.
    if (plate.isNull() || plate.getWidth() != juce::roundToInt ((float) W * scale))
    {
        plate = juce::Image (juce::Image::RGB, juce::roundToInt ((float) W * scale), juce::roundToInt ((float) H * scale), true);
        juce::Graphics pg (plate);
        pg.addTransform (juce::AffineTransform::scale (scale));
        const juce::Rectangle<float> r (0.f, 0.f, (float) W, (float) H);
        pg.setGradientFill (juce::ColourGradient (s.panelTop, 0.f, 0.f, s.panelBottom, 0.f, r.getBottom(), false));
        pg.fillRect (r);
        if (s.brushed)
        {
            juce::Random rng (333);
            for (int i = 0; i < s.grainLines; ++i)
            {
                const float y = rng.nextFloat() * r.getHeight();
                pg.setColour (s.brushStreak.withMultipliedAlpha (0.4f + rng.nextFloat()));
                const float x0 = rng.nextFloat() * r.getWidth() * 0.5f;
                pg.drawHorizontalLine ((int) y, x0, r.getWidth() * (0.5f + rng.nextFloat() * 0.5f));
            }
            if (s.machined)
                for (int i = 0; i < s.grainLines / 2; ++i)
                {
                    const float y = rng.nextFloat() * r.getHeight();
                    pg.setColour (juce::Colours::black.withAlpha (0.035f + 0.04f * rng.nextFloat()));
                    const float x0 = rng.nextFloat() * r.getWidth() * 0.3f;
                    pg.drawHorizontalLine ((int) y, x0, r.getWidth() * (0.4f + rng.nextFloat() * 0.6f));
                }
        }
        if (s.loudnessWar)
        {
            drawHazardTape (pg, { 20.f, (float) H - 26.f, (float) W * 0.5f - 160.f, 15.f }, s.sectionBar);
            drawHazardTape (pg, { (float) W * 0.5f + 140.f, (float) H - 26.f, (float) W * 0.5f - 230.f, 15.f }, s.sectionBar);
        }
        if (s.screws)
        {
            pg.setColour (juce::Colours::white.withAlpha (0.12f)); pg.drawRect (r.reduced (1.f), 1.f);
            pg.setColour (juce::Colours::black.withAlpha (0.5f));  pg.drawRect (r, 1.f);
            for (auto pt : { juce::Point<float> (10.f, 10.f), juce::Point<float> ((float) W - 10.f, 10.f),
                             juce::Point<float> (10.f, (float) H - 10.f), juce::Point<float> ((float) W - 10.f, (float) H - 10.f) })
            {
                auto head = juce::Rectangle<float> (11.f, 11.f).withCentre (pt);
                pg.setGradientFill (juce::ColourGradient (juce::Colour (0xffe8ecf0), head.getX(), head.getY(),
                                                          juce::Colour (0xff5c646e), head.getRight(), head.getBottom(), false));
                pg.fillEllipse (head);
                pg.setColour (juce::Colours::black.withAlpha (0.6f));
                pg.drawEllipse (head, 0.8f);
                pg.drawLine (pt.x - 3.5f, pt.y + 1.f, pt.x + 3.5f, pt.y - 1.f, 1.4f);
            }
        }
    }
    g.drawImage (plate, getLocalBounds().toFloat());

    // ---- brand -----------------------------------------------------------------------
    g.setFont (panelFont (25.f));
    drawLegend (g, s, "TRI-SMASHER", { 74.f, 6.f, 240.f, 30.f }, juce::Justification::centredLeft, s.legend);
    g.setFont (panelFont (10.5f, false));
    drawLegend (g, s, "NEPTUNE PRECISION AUDIOWARE  /  3-BAND MAXIMIZER + TAPE THRASHER", { 75.f, 34.f, 510.f, 16.f }, juce::Justification::centredLeft, s.legendDim);
    g.setFont (panelFont (10.f, false));
    drawLegend (g, s, juce::String ("v") + Smash::kVersion, { (float) W - 90.f, (float) H - 26.f, 62.f, 14.f }, juce::Justification::centredRight, s.legendDim);
    if (s.loudnessWar)
    {
        g.setFont (panelFont (11.5f)); g.setColour (s.sectionBar);
        g.drawFittedText (Slogans::winTheWar, { 300, 8, 285, 24 }, juce::Justification::centredRight, 1, 0.7f);
    }

    for (auto& sec : sections)
    {
        auto bar = sec.area.withHeight (18).toFloat();
        if (s.engraved)                                                  // recessed module well
        {
            g.setColour (juce::Colours::black.withAlpha (0.10f)); g.fillRoundedRectangle (sec.area.toFloat(), 4.f);
            g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (sec.area.toFloat().translated (0.f, 1.f), 4.f, 1.f);
        }
        g.setColour (s.sectionBar);
        g.fillRect (bar.withHeight (2.f));
        const auto font = panelFont (11.f);
        auto label = bar.withSizeKeepingCentre (juce::jmin (bar.getWidth() - 4.f, textWidth (font, sec.title) + 22.f), 16.f);
        g.fillRect (label);
        g.setColour (s.sectionText);
        g.setFont (font);
        g.drawText (sec.title, label, juce::Justification::centred, false);

        if (s.loudnessWar)
        {
            g.setColour (s.legendDim); g.setFont (panelFont (10.f, false));
            const auto line = bar.withTrimmedTop (3.f);
            if (sec.printLeft != nullptr)
                g.drawFittedText (sec.printLeft, line.withRight (label.getX() - 5.f).withTrimmedLeft (4.f).toNearestInt(), juce::Justification::centredLeft, 1, 0.65f);
            if (sec.printRight != nullptr)
                g.drawFittedText (sec.printRight, line.withLeft (label.getRight() + 5.f).withTrimmedRight (4.f).toNearestInt(), juce::Justification::centredRight, 1, 0.65f);
        }
    }
}

void TriSmasherPanel::paintOverChildren (juce::Graphics& g)
{
    if (fadeAlpha > 0.f && fadeSnapshot.isValid())
    {
        g.setOpacity (fadeAlpha);
        g.drawImage (fadeSnapshot, getLocalBounds().toFloat());
    }
}

// ============================================================================== Editor
TriSmasherEditor::TriSmasherEditor (TriSmasherProcessor& p)
    : AudioProcessorEditor (p), proc (p), panel (p, lnf)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (panel);
    panel.onScale = [this] (float s)
    {
        setSize (juce::roundToInt ((float) TriSmasherPanel::W * s), juce::roundToInt ((float) TriSmasherPanel::H * s));
    };
    const float s = proc.getEditorScale();                 // read before setSize() -> resized() stores a new one
    setResizable (true, true);
    setResizeLimits (TriSmasherPanel::W / 2, TriSmasherPanel::H / 2, TriSmasherPanel::W * 3 / 2, TriSmasherPanel::H * 3 / 2);
    getConstrainer()->setFixedAspectRatio ((double) TriSmasherPanel::W / (double) TriSmasherPanel::H);
    setSize (juce::roundToInt ((float) TriSmasherPanel::W * s), juce::roundToInt ((float) TriSmasherPanel::H * s));
}

TriSmasherEditor::~TriSmasherEditor() { setLookAndFeel (nullptr); }

void TriSmasherEditor::resized()
{
    const float scale = (float) getWidth() / (float) TriSmasherPanel::W;
    proc.setEditorScale (scale);
    panel.setBounds (0, 0, TriSmasherPanel::W, TriSmasherPanel::H);
    panel.setTransform (juce::AffineTransform::scale (scale));
}
