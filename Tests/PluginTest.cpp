// Whole-plugin tests on the real processor and editor.
// Usage: TriSmasherPluginTest [snapshot-folder]   (writes one PNG per skin plus About)
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include <cstdio>
#include <cstdlib>
#include <new>

// Counts C++ allocations made while the audio callback runs.
static thread_local bool watchAllocations = false;
static int allocations = 0;
void* operator new (std::size_t n)
{
    if (watchAllocations) ++allocations;
    if (void* p = std::malloc (n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using namespace Smash;

static int failures = 0;
static void check (bool ok, const juce::String& name)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", name.toRawUTF8());
    if (! ok) ++failures;
}
static float real (TriSmasherProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
static bool closeTo (float a, float b, float tol = 0.02f) { return std::abs (a - b) <= tol; }

static void testParsing (TriSmasherProcessor& p)
{
    auto num = [&p] (const char* id, const char* text, float want)
    {
        auto& param = *p.apvts.getParameter (id);
        const auto v = Neptune::parseValueText (param, text);
        const float got = v ? param.convertFrom0to1 (*v) : -9999.f;
        check (closeTo (got, want, juce::jmax (0.02f, std::abs (want) * 0.001f)), juce::String (id) + " <- \"" + text + "\" = " + juce::String (got, 3));
    };
    num (pid::push[0], "3", 3.f);         num (pid::push[1], "3 dB", 3.f);     num (pid::push[2], "99", 36.f);
    num (pid::outGain, "-4.5db", -4.5f);  num (pid::xHigh, "2.5k", 2500.f);    num (pid::xHigh, "8 kHz", 8000.f);
    num (pid::outMix, "45%", 45.f);       num (pid::character, "CRUSH", 2.f);  num (pid::quality, "4x", 2.f);
    num (pid::tapeMode, "thr", 2.f);      num (pid::tapeSpeed, "30 ips", 2.f); num (pid::outTp, "off", 0.f);
    num (pid::tapeRateGrid, "1/28", (float) timing::gridForDenominator (28));
    check (! Neptune::parseValueText (*p.apvts.getParameter (pid::outGain), "abc").has_value(), "nonsense is rejected");

    auto div = [] (const char* text, bool bare, int grid, int feel)
    {
        const auto d = parseDivision (text, bare);
        check (grid < 0 ? ! d.has_value() : d && d->grid == grid && d->feel == feel, juce::String ("division \"") + text + "\"");
    };
    const auto D = [] (int n) { return timing::gridForDenominator (n); };
    div ("1/16", false, D (16), 0);  div ("1/28", false, D (28), 0);   div ("1/16T", false, D (16), 1);  div ("1/8 dotted", false, D (8), 2);
    div ("1/28 t", false, D (28), 1); div ("2 bars", false, timing::gridForBars (2), 0); div ("16", true, D (16), 0); div ("16", false, -1, 0);
    div ("16 ms", true, -1, 0);      div ("2.5 Hz", true, -1, 0);      div ("1/0", true, -1, 0);
    bool round = true;
    for (int g = 0; g < timing::kNumGrid; ++g)
        for (int f = 0; f < 3; ++f)
        {
            const auto d = parseDivision (divisionText (g, f), false);
            round = round && d && d->grid == g && d->feel == f;
        }
    check (round, "every division round-trips through its own text");

    Neptune::PanelHooks hooks;
    Neptune::TimedKnob k (p.apvts, { pid::tapeRate, pid::tapeRateSync, pid::tapeRateGrid, pid::tapeRateFeel }, "Mod Rate", hooks);
    check (k.commitText ("500 ms") && real (p, pid::tapeRateSync) < 0.5f && closeTo (real (p, pid::tapeRate), 2.f), "typing 500 ms on a rate = 2 Hz, free running");
    check (k.commitText ("1/28T") && real (p, pid::tapeRateSync) > 0.5f && (int) real (p, pid::tapeRateGrid) == D (28) && (int) real (p, pid::tapeRateFeel) == 1,
           "typing 1/28T switches to sync");
    check (! k.commitText ("hello") && real (p, pid::tapeRateSync) > 0.5f, "nonsense leaves the control alone");
}

static void testState()
{
    juce::MemoryBlock saved;
    juce::Random rng (11);
    std::vector<float> values;
    // Compare settings, not raw host values.
    auto setting = [] (juce::AudioProcessorParameter* x)
    {
        auto& r = *dynamic_cast<juce::RangedAudioParameter*> (x);
        return r.convertTo0to1 (r.convertFrom0to1 (r.getValue()));
    };
    {
        TriSmasherProcessor a;
        for (auto* param : a.getParameters()) param->setValueNotifyingHost (rng.nextFloat());
        for (auto* param : a.getParameters()) values.push_back (setting (param));
        a.setLocked (pid::tapeRateGrid, true);
        a.setSkin (Neptune::LoudnessWar);
        a.setScopeOn (false); a.setTapeMonitorOn (false);
        a.copyABToOther();
        a.getStateInformation (saved);
    }
    TriSmasherProcessor b;
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    bool same = true;
    for (int i = 0; i < (int) values.size(); ++i)
        if (std::abs (setting (b.getParameters()[i]) - values[(size_t) i]) > 1.0e-4f)
        { same = false; std::printf ("     differs: %s\n", b.getParameters()[i]->getName (40).toRawUTF8()); }
    check (same, "every parameter survives save and recall");
    check (b.isLocked (pid::tapeRate) && b.isLocked (pid::tapeRateSync), "locks survive (one lock per timed control)");
    check (b.getSkin() == Neptune::LoudnessWar, "skin survives");
    check (! b.isScopeOn() && ! b.isTapeMonitorOn(), "monitor power switches survive");

    // A session from another version: one parameter missing, one unknown.
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        if (e->getStringAttribute ("id") == pid::xHigh) { e->setAttribute ("id", "from_the_future"); break; }
    xml->removeAttribute ("scopeOn");
    juce::MemoryBlock edited;
    juce::AudioProcessor::copyXmlToBinary (*xml, edited);
    b.setStateInformation (edited.getData(), (int) edited.getSize());
    check (closeTo (real (b, pid::xHigh), 3500.f, 1.f), "a missing parameter loads at its default, unknown ones are ignored");
    check (b.isScopeOn(), "a session without a scope switch opens with the scope on");
    b.setStateInformation ("garbage", 7);
    check (closeTo (real (b, pid::xHigh), 3500.f, 1.f), "corrupt data is ignored");

    // A/B and locks
    TriSmasherProcessor c;
    setReal (c.apvts, pid::push[0], 5.f);
    c.selectAB (1); setReal (c.apvts, pid::push[0], 9.f);
    c.selectAB (0); check (closeTo (real (c, pid::push[0]), 5.f), "A/B: slot A comes back");
    c.selectAB (1); check (closeTo (real (c, pid::push[0]), 9.f), "A/B: slot B comes back");
    c.setLocked (pid::push[0], true);
    c.loadFactoryPreset (2);
    check (closeTo (real (c, pid::push[0]), 9.f) && closeTo (real (c, pid::push[1]), 9.f) && closeTo (real (c, pid::outKnee), 0.f), "presets respect locks");
}

static void testLatencyAndLayouts()
{
    TriSmasherProcessor p;
    bool right = true;
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int q = 0; q < 3; ++q)
            for (float tp : { 0.f, 1.f })
            {
                setReal (p.apvts, pid::quality, (float) q); setReal (p.apvts, pid::outTp, tp);
                p.setPlayConfigDetails (2, 2, sr, 256); p.prepareToPlay (sr, 256);
                right = right && p.getLatencySamples() == dsp::SmashEngine::latencyFor (q, tp > 0.5f, sr);
            }
    check (right, "the host is told the exact latency at every quality");
    setReal (p.apvts, pid::quality, 0.f); p.updateLatency();
    const int eco = p.getLatencySamples();
    setReal (p.apvts, pid::quality, 2.f); p.updateLatency();
    check (p.getLatencySamples() == eco + 71, "changing quality while running reports the new latency");

    using S = juce::AudioChannelSet;
    auto ok = [&p] (S in, S out) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add (in); l.outputBuses.add (out); return p.checkBusesLayoutSupported (l); };
    check (ok (S::stereo(), S::stereo()) && ok (S::mono(), S::stereo()) && ok (S::mono(), S::mono()) && ! ok (S::stereo(), S::mono()), "bus layouts");
    p.setPlayConfigDetails (2, 2, 44100.0, 64);
    p.prepareToPlay (44100.0, 64);
    bool finite = true; juce::MidiBuffer midi;
    for (int n : { 1, 7, 64, 333, 4096, 0 })
    {
        juce::AudioBuffer<float> b (2, juce::jmax (1, n)); b.clear();
        if (n > 0) { b.setSample (0, 0, std::numeric_limits<float>::quiet_NaN()); b.setSample (1, 0, 0.5f); }
        juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, n);
        p.processBlock (view, midi);
        for (int i = 0; i < n; ++i) finite = finite && std::isfinite (b.getSample (0, i)) && std::isfinite (b.getSample (1, i));
    }
    check (finite, "odd block sizes and NaN input stay clean");

    juce::AudioBuffer<float> b (2, 512); juce::Random rng (3);
    allocations = 0;
    for (int k = 0; k < 400; ++k)
    {
        if (k % 25 == 0) for (auto* x : p.getParameters()) x->setValueNotifyingHost (rng.nextFloat());
        for (int i = 0; i < 512; ++i) { b.setSample (0, i, rng.nextFloat() - 0.5f); b.setSample (1, i, rng.nextFloat() - 0.5f); }
        watchAllocations = true; p.processBlock (b, midi); watchAllocations = false;
    }
    check (allocations == 0, "the audio callback allocates nothing (" + juce::String (allocations) + ")");
}

/** Hits + noise at -10 dBFS peak through every preset. */
static void testPresets()
{
    TriSmasherProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    for (int k = 0; k < (int) factoryPresets().size(); ++k)
    {
        p.loadFactoryPreset (k);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi; juce::Random rng (1);
        float peak = 0.f; double in = 0.0, out = 0.0; bool finite = true;
        for (int b = 0; b < 48000 * 3 / 512; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const int t = (b * 512 + i) % 24000;
                const float x = 0.316f * std::exp (-(float) t / 4000.f) * (0.6f * std::sin ((float) t * 0.012f) + 0.4f * (rng.nextFloat() * 2.f - 1.f));
                buf.setSample (0, i, x); buf.setSample (1, i, x); in += x * x;
            }
            p.processBlock (buf, midi);
            const float m = buf.getMagnitude (0, 512);
            finite = finite && std::isfinite (m);
            peak = juce::jmax (peak, m);
            for (int i = 0; i < 512; ++i) out += buf.getSample (0, i) * buf.getSample (0, i);
        }
        const double gain = 10.0 * std::log10 (juce::jmax (1.0e-9, out / in));
        const bool level = k == 0 ? std::abs (gain) < 1.5 : gain > -3.0;          // Init stays close to unity, the rest never go quiet
        check (finite && level && peak <= juce::Decibels::decibelsToGain (real (p, pid::outCeiling)) + 1.0e-4f,
               juce::String (factoryPresets()[(size_t) k].name).paddedRight (' ', 24) + " peak " + juce::String (juce::Decibels::gainToDecibels (peak), 1)
               + " dBFS, level change " + juce::String (gain, 1) + " dB");
    }
}

static void testEditor (const juce::String& snapshotFolder)
{
    TriSmasherProcessor p;
    p.setEditorScale (1.f);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto& panel = dynamic_cast<TriSmasherEditor*> (ed.get())->getPanel();

    // Link moves the other bands by the same amount and leaves locked ones alone.
    setReal (p.apvts, pid::push[1], 3.f); setReal (p.apvts, pid::link, 1.f); setReal (p.apvts, pid::push[2], 6.f);
    p.setLocked (pid::push[2], true);
    panel.hooks.linkBegin (pid::push[0]); setReal (p.apvts, pid::push[0], 5.f); panel.hooks.linkMove (pid::push[0]);
    check (closeTo (real (p, pid::push[1]), 8.f) && closeTo (real (p, pid::push[2]), 6.f), "Link keeps band offsets and respects locks");

    // Power switches really stop the monitors.
    check (panel.getScope().isRunning() && panel.getTapeMonitor().isRunning() && p.engine.scope.active.load(), "both monitors run when powered");
    p.setScopeOn (false); panel.getScope().syncFromState();
    p.setTapeMonitorOn (false); panel.getTapeMonitor().syncFromState();
    check (! panel.getScope().isRunning() && ! panel.getTapeMonitor().isRunning() && ! p.engine.scope.active.load(), "power off stops timers and audio capture");
    p.setScopeOn (true); panel.getScope().syncFromState();
    p.setTapeMonitorOn (true); panel.getTapeMonitor().syncFromState();

    // Layout: everything on the panel, nothing on top of anything else.
    panel.applySkin (Neptune::LoudnessWar, false);
    std::vector<juce::Component*> shown;
    for (auto* c : panel.getChildren()) if (c->isVisible()) shown.push_back (c);
    juce::String clash;
    for (size_t i = 0; i < shown.size(); ++i)
    {
        const auto r = shown[i]->getBounds();
        if (r.isEmpty() || ! panel.getLocalBounds().contains (r)) clash << " outside " << r.toString();
        for (size_t k = i + 1; k < shown.size(); ++k)
            if (r.intersects (shown[k]->getBounds())) clash << " [" << r.toString() << " x " << shown[k]->getBounds().toString() << "]";
    }
    check (clash.isEmpty() && shown.size() > 40, "no overlapping controls (" + juce::String ((int) shown.size()) + ")" + clash);

    if (snapshotFolder.isEmpty()) return;
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (snapshotFolder);
    dir.createDirectory();
    p.loadFactoryPreset (12);
    p.setPlayConfigDetails (2, 2, 48000.0, 512); p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi; juce::Random rng (1);
    for (int b = 0; b < 48000 * 4 / 512; ++b)            // fills the scope and the meters
    {
        for (int i = 0; i < 512; ++i)
        {
            const int t = (b * 512 + i) % 24000;
            const float x = 0.5f * std::exp (-(float) t / 5000.f) * (0.7f * std::sin ((float) t * 0.012f) + 0.3f * (rng.nextFloat() * 2.f - 1.f));
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
    }
    auto save = [&] (const juce::String& name)
    {
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        auto f = dir.getChildFile (name + ".png"); f.deleteFile();
        juce::FileOutputStream os (f);
        check (img.isValid() && os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os), "snapshot " + name);
    };
    const auto names = Neptune::skinNames();
    for (int i = 0; i < names.size(); ++i) { panel.applySkin (i, false); save ("skin-" + juce::String (i) + "-" + names[i].replaceCharacter (' ', '-')); }
    panel.applySkin (Neptune::LoudnessWar, false);
    panel.getBrickLamp().setLit (true);
    save ("brick-lamp");
    panel.applySkin (Neptune::HardwareEdition, false);
    panel.showAbout (true);
    save ("about");
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    {
        TriSmasherProcessor p;
        testParsing (p);
    }
    testState();
    testLatencyAndLayouts();
    testPresets();
    testEditor (argc > 1 ? juce::String (argv[1]) : juce::String());
    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL PLUGIN TESTS PASSED" : "PLUGIN TESTS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
