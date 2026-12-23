#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"
#include "gui/Skins.h"

using namespace Smash;

// Cached raw parameter pointers: the audio thread reads atomics only.
struct TriSmasherProcessor::RawParams
{
    using P = std::atomic<float>*;

    explicit RawParams (juce::AudioProcessorValueTreeState& s)
    {
        auto g = [&s] (const char* id) { auto* p = s.getRawParameterValue (id); jassert (p != nullptr); return p; };
        in = g (pid::inGain); xLow = g (pid::xLow); xHigh = g (pid::xHigh); character = g (pid::character); quality = g (pid::quality);
        msOn = g (pid::msOn); msSide = g (pid::msSide); msAnchor = g (pid::msAnchor);
        for (size_t b = 0; b < 3; ++b)
            band[b] = { g (pid::push[b]), g (pid::density[b]), g (pid::knee[b]), g (pid::ceil[b]), g (pid::solo[b]), g (pid::mute[b]), g (pid::bandByp[b]) };
        tapeOn = g (pid::tapeOn); route = g (pid::tapeRoute); mode = g (pid::tapeMode); drive = g (pid::tapeDrive); warmth = g (pid::tapeWarmth);
        comp = g (pid::tapeComp); iron = g (pid::tapeIron); bump = g (pid::tapeBump); speed = g (pid::tapeSpeed); rate = g (pid::tapeRate);
        rateSync = g (pid::tapeRateSync); rateGrid = g (pid::tapeRateGrid); rateFeel = g (pid::tapeRateFeel);
        wow = g (pid::tapeWow); pump = g (pid::tapePump); blend = g (pid::tapeBlend);
        outKnee = g (pid::outKnee); mix = g (pid::outMix); gain = g (pid::outGain); boost = g (pid::outBoost); match = g (pid::outMatch);
        delta = g (pid::outDelta); truePeak = g (pid::outTp); ceiling = g (pid::outCeiling); bypass = g (pid::bypass); tempo = g (pid::intTempo);
    }
    struct Band { P push, density, knee, ceil, solo, mute, bypass; };
    std::array<Band, 3> band;
    P in, xLow, xHigh, character, quality, msOn, msSide, msAnchor,
      tapeOn, route, mode, drive, warmth, comp, iron, bump, speed, rate, rateSync, rateGrid, rateFeel, wow, pump, blend,
      outKnee, mix, gain, boost, match, delta, truePeak, ceiling, bypass, tempo;
};

static float val (const std::atomic<float>* a) noexcept { return a->load (std::memory_order_relaxed); }
static int   idx (const std::atomic<float>* a) noexcept { return (int) std::lround (val (a)); }
static bool  on  (const std::atomic<float>* a) noexcept { return val (a) > 0.5f; }

TriSmasherProcessor::TriSmasherProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "TRISMASHER", createParameterLayout())
{
    for (auto& c : ccMap) c.store (-1);
    paramList = getParameters();
    raw = std::make_unique<RawParams> (apvts);
    startTimerHz (60);
}

TriSmasherProcessor::~TriSmasherProcessor() { stopTimer(); }

bool TriSmasherProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (out == stereo && (in == stereo || in == mono)) || (out == mono && in == mono);
}

void TriSmasherProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    resetRequest.store (false);
    preparedRate.store (sampleRate);
    preparedBlock.store (samplesPerBlock);
    updateLatency();
}

void TriSmasherProcessor::updateLatency()
{
    const double fs = preparedRate.load();
    if (fs <= 0.0) return;
    const int want = dsp::SmashEngine::latencyFor (idx (raw->quality), on (raw->truePeak), fs);
    if (want != getLatencySamples()) setLatencySamples (want);
}

void TriSmasherProcessor::handleMidi (const juce::MidiMessage& m) noexcept
{
    if (! m.isController()) return;
    const int cc = m.getControllerNumber();
    if (cc < 0 || cc > 127) return;

    int learning = learnParam.load (std::memory_order_relaxed);
    if (learning >= 0 && learnParam.compare_exchange_strong (learning, -1))
    {
        for (auto& c : ccMap) { int expected = learning; c.compare_exchange_strong (expected, -1); }   // one CC per param
        ccMap[(size_t) cc].store (learning);
    }
    const int target = ccMap[(size_t) cc].load (std::memory_order_relaxed);
    if (target >= 0)
    {
        int s1, n1, s2, n2;
        ccFifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 > 0)      ccQueue[(size_t) s1] = { target, (float) m.getControllerValue() / 127.f };
        else if (n2 > 0) ccQueue[(size_t) s2] = { target, (float) m.getControllerValue() / 127.f };
        ccFifo.finishedWrite (n1 + n2);
    }
}

void TriSmasherProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), numOut = getTotalNumOutputChannels(), numIn = getTotalNumInputChannels();
    for (const auto meta : midi) handleMidi (meta.getMessage());
    midi.clear();
    if (total <= 0 || preparedRate.load() <= 0.0 || buffer.getNumChannels() < 1) return;
    lastBlock.store (total, std::memory_order_relaxed);
    if (resetRequest.exchange (false)) engine.reset();

    // ---- host timing --------------------------------------------------------------
    const auto& r = *raw;
    double bpm = val (r.tempo), ppq = 0.0, quartersPerBar = 4.0;
    bool locked = false, playing = false, transport = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            transport = true;
            playing = pos->getIsPlaying();
            if (auto b = pos->getBpm(); b.hasValue() && std::isfinite (*b) && *b > 1.0) bpm = juce::jlimit (20.0, 999.0, *b);
            if (auto ts = pos->getTimeSignature())
                quartersPerBar = juce::jmax (0.25, ts->numerator * 4.0 / juce::jmax (1, ts->denominator));
            if (auto q = pos->getPpqPosition(); q.hasValue() && std::isfinite (*q) && playing) { ppq = *q; locked = true; }
        }
    liveBpm.store ((float) bpm, std::memory_order_relaxed);
    hostPlaying.store (playing, std::memory_order_relaxed);
    hostHasTransport.store (transport, std::memory_order_relaxed);

    // ---- parameters -----------------------------------------------------------------
    static constexpr float boostDb[] = { 0.f, 6.f, 12.f };
    dsp::EngineParams e;
    e.inDb = val (r.in); e.xLow = val (r.xLow); e.xHigh = val (r.xHigh); e.character = idx (r.character); e.quality = idx (r.quality);
    e.ms = on (r.msOn); e.sideDb = val (r.msSide); e.anchor = val (r.msAnchor) * 0.01f;
    for (size_t b = 0; b < 3; ++b)
    {
        auto& d = e.band[b]; const auto& s = r.band[b];
        d.pushDb = val (s.push); d.density = val (s.density) * 0.01f; d.knee = val (s.knee) * 0.01f; d.ceilDb = val (s.ceil);
        d.solo = on (s.solo); d.mute = on (s.mute); d.bypass = on (s.bypass);
    }
    e.route = idx (r.route);
    e.tape.on = on (r.tapeOn); e.tape.mode = idx (r.mode); e.tape.speed = idx (r.speed); e.tape.comp = idx (r.comp);
    e.tape.driveDb = val (r.drive); e.tape.warmth = idx (r.warmth); e.tape.iron = val (r.iron) * 0.01f; e.tape.bumpDb = val (r.bump);
    e.tape.wow = val (r.wow) * 0.01f; e.tape.pump = val (r.pump) * 0.01f; e.tape.blend = val (r.blend) * 0.01f;
    const bool sync = on (r.rateSync);
    e.tape.cycleSec = sync ? timing::seconds (idx (r.rateGrid), idx (r.rateFeel), quartersPerBar, bpm)
                           : 1.0 / juce::jmax (0.01, (double) val (r.rate));
    const double cycleQn = timing::quarterNotes (idx (r.rateGrid), idx (r.rateFeel), quartersPerBar);
    const double ppqPerSample = bpm / 60.0 / getSampleRate();
    e.masterKnee = val (r.outKnee) * 0.01f; e.mix = val (r.mix) * 0.01f; e.match = on (r.match); e.delta = on (r.delta);
    e.truePeak = on (r.truePeak); e.outDb = val (r.gain) + boostDb[juce::jlimit (0, 2, idx (r.boost))]; e.ceilDb = val (r.ceiling);
    e.bypass = on (r.bypass);
    engine.setParams (e);

    // ---- audio, in fixed-size chunks (works for any host block size) ---------------------
    float* outL = buffer.getWritePointer (0);
    float* outR = numOut > 1 && buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    float l[dsp::kChunk], q[dsp::kChunk];
    for (int start = 0; start < total; start += dsp::kChunk)
    {
        const int n = juce::jmin (dsp::kChunk, total - start);
        for (int i = 0; i < n; ++i)
        {
            const float a = outL[start + i], b = numIn > 1 && outR != nullptr ? outR[start + i] : a;
            l[i] = dsp::isSane (a) ? a : 0.f;
            q[i] = dsp::isSane (b) ? b : 0.f;
        }
        engine.process (l, q, n, sync && locked ? juce::jmax (0.0, (ppq + start * ppqPerSample) / cycleQn) : -1.0);

        bool bad = false;
        for (int i = 0; i < n; ++i) bad = bad || ! dsp::isSane (l[i]) || ! dsp::isSane (q[i]);
        if (bad) { engine.reset(); std::fill (l, l + n, 0.f); std::fill (q, q + n, 0.f); }

        for (int i = 0; i < n; ++i)
        {
            if (outR != nullptr) { outL[start + i] = l[i]; outR[start + i] = q[i]; }
            else                 outL[start + i] = 0.5f * (l[i] + q[i]);
        }
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, total);
}

// ---- message-thread services ------------------------------------------------------------
void TriSmasherProcessor::timerCallback()
{
    int s1, n1, s2, n2;
    ccFifo.prepareToRead (ccFifo.getNumReady(), s1, n1, s2, n2);
    auto apply = [this] (int start, int num)
    {
        for (int k = 0; k < num; ++k)
        {
            const auto [index, value] = ccQueue[(size_t) (start + k)];
            if (auto* p = paramList[index]) p->setValueNotifyingHost (value);
        }
    };
    apply (s1, n1); apply (s2, n2);
    ccFifo.finishedRead (n1 + n2);
    updateLatency();
}

void TriSmasherProcessor::nonParamChanged()
{
    updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
}

void TriSmasherProcessor::setSkin (int s) noexcept { skin = juce::jlimit (0, Neptune::kNumSkins - 1, s); }

void TriSmasherProcessor::setLocked (const juce::String& paramId, bool shouldLock)
{
    if (shouldLock) locks.insert (lockKey (paramId)); else locks.erase (lockKey (paramId));
    nonParamChanged();
}

void TriSmasherProcessor::clearLocks() { locks.clear(); nonParamChanged(); }

void TriSmasherProcessor::loadFactoryPreset (int index)
{
    auto& p = factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) p.size())) return;
    presetIndex = index;
    applyPreset (p[(size_t) index], apvts, [this] (const juce::String& id) { return isLocked (id); });
}

// ---- MIDI learn --------------------------------------------------------------------------
int TriSmasherProcessor::paramIndex (const juce::String& id) const
{
    for (int i = 0; i < paramList.size(); ++i)
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*> (paramList[i]))
            if (p->getParameterID() == id) return i;
    return -1;
}

void TriSmasherProcessor::beginMidiLearn (const juce::String& id) { learnParam.store (paramIndex (id)); }

juce::String TriSmasherProcessor::learningParamId() const
{
    if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*> (paramList[learnParam.load()])) return p->getParameterID();
    return {};
}

int TriSmasherProcessor::ccForParam (const juce::String& id) const
{
    const int index = paramIndex (id);
    if (index >= 0)
        for (int cc = 0; cc < 128; ++cc)
            if (ccMap[(size_t) cc].load() == index) return cc;
    return -1;
}

void TriSmasherProcessor::clearMidiMapping (const juce::String& id)
{
    const int index = paramIndex (id);
    for (auto& c : ccMap) { int expected = index; c.compare_exchange_strong (expected, -1); }
    nonParamChanged();
}

void TriSmasherProcessor::clearAllMidiMappings()
{
    for (auto& c : ccMap) c.store (-1);
    learnParam.store (-1);
    nonParamChanged();
}

int TriSmasherProcessor::numMidiMappings() const
{
    int n = 0;
    for (auto& c : ccMap) if (c.load() >= 0) ++n;
    return n;
}

// ---- A/B ------------------------------------------------------------------------------------
void TriSmasherProcessor::selectAB (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == abSlot) return;
    abState[(size_t) abSlot] = apvts.copyState();
    if (abState[(size_t) slot].isValid())
    {
        const float byp = raw->bypass->load();                 // bypass is not part of a snapshot
        restoreParams (abState[(size_t) slot].createCopy());
        setReal (apvts, pid::bypass, byp);
    }
    else abState[(size_t) slot] = apvts.copyState();           // first visit: start as a copy
    abSlot = slot;
}

void TriSmasherProcessor::copyABToOther() { abState[(size_t) (1 - abSlot)] = apvts.copyState(); nonParamChanged(); }

// ---- state --------------------------------------------------------------------------------------
//  <TRISMASHER stateVersion="1" version="0.1.0" skin= preset= editorScale= scopeOn= tapeMonitorOn=>
//    <PARAM id= value=/> ...   real (unnormalised) values, keyed by parameter ID
//    <MIDIMAP><MAP cc= param=/></MIDIMAP>  <LOCKS><LOCK param=/></LOCKS>  <AB slot=><A/><B/></AB>
//  Reading rules: unknown parameters are ignored, missing ones load at their default.
static constexpr const char* kExtraNodes[] = { "MIDIMAP", "LOCKS", "AB" };

void TriSmasherProcessor::restoreParams (juce::ValueTree tree)
{
    for (auto* param : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (! tree.getChildWithProperty ("id", p->getParameterID()).isValid())
            {
                juce::ValueTree v ("PARAM");
                v.setProperty ("id", p->getParameterID(), nullptr);
                v.setProperty ("value", p->convertFrom0to1 (p->getDefaultValue()), nullptr);
                tree.appendChild (v, nullptr);
            }
    apvts.replaceState (tree);
}

void TriSmasherProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    for (auto* name : kExtraNodes)
        if (auto old = state.getChildWithName (name); old.isValid()) state.removeChild (old, nullptr);

    juce::ValueTree map ("MIDIMAP");
    for (int cc = 0; cc < 128; ++cc)
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*> (paramList[ccMap[(size_t) cc].load()]))
        {
            juce::ValueTree e ("MAP");
            e.setProperty ("cc", cc, nullptr);
            e.setProperty ("param", p->getParameterID(), nullptr);
            map.appendChild (e, nullptr);
        }
    state.appendChild (map, nullptr);

    juce::ValueTree lockTree ("LOCKS");
    for (auto& id : locks)
    {
        juce::ValueTree e ("LOCK");
        e.setProperty ("param", id, nullptr);
        lockTree.appendChild (e, nullptr);
    }
    state.appendChild (lockTree, nullptr);

    juce::ValueTree ab ("AB");
    ab.setProperty ("slot", abSlot, nullptr);
    for (int i = 0; i < 2; ++i)
        if (abState[(size_t) i].isValid())
        {
            juce::ValueTree s (i == 0 ? "A" : "B");
            s.appendChild (abState[(size_t) i].createCopy(), nullptr);
            ab.appendChild (s, nullptr);
        }
    state.appendChild (ab, nullptr);

    state.setProperty ("stateVersion", kStateVersion, nullptr);
    state.setProperty ("version", kVersion, nullptr);
    state.setProperty ("skin", skin, nullptr);
    state.setProperty ("preset", presetIndex, nullptr);
    state.setProperty ("editorScale", editorScale, nullptr);
    state.setProperty ("scopeOn", scopeOn, nullptr);
    state.setProperty ("tapeMonitorOn", tapeMonitorOn, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void TriSmasherProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    // const int stateVersion = tree.getProperty ("stateVersion", 1);  <- migrations for v2+ branch here

    setSkin ((int) tree.getProperty ("skin", (int) Neptune::HardwareEdition));
    presetIndex = juce::jlimit (-1, (int) factoryPresets().size() - 1, (int) tree.getProperty ("preset", 0));
    setEditorScale ((float) tree.getProperty ("editorScale", 0.85f));
    scopeOn = (bool) tree.getProperty ("scopeOn", true);
    tapeMonitorOn = (bool) tree.getProperty ("tapeMonitorOn", true);

    learnParam.store (-1);
    for (auto& c : ccMap) c.store (-1);
    for (auto e : tree.getChildWithName ("MIDIMAP"))
    {
        const int cc = (int) e.getProperty ("cc", -1), index = paramIndex (e.getProperty ("param").toString());
        if (cc >= 0 && cc < 128 && index >= 0) ccMap[(size_t) cc].store (index);
    }

    locks.clear();
    for (auto e : tree.getChildWithName ("LOCKS"))
        if (paramIndex (e.getProperty ("param").toString()) >= 0) locks.insert (e.getProperty ("param").toString());

    auto ab = tree.getChildWithName ("AB");
    abSlot = juce::jlimit (0, 1, (int) ab.getProperty ("slot", 0));
    abState[0] = ab.getChildWithName ("A").getChild (0).createCopy();
    abState[1] = ab.getChildWithName ("B").getChild (0).createCopy();

    for (auto* name : kExtraNodes)
        if (auto c = tree.getChildWithName (name); c.isValid()) tree.removeChild (c, nullptr);
    restoreParams (tree);
    updateLatency();
}

juce::AudioProcessorEditor* TriSmasherProcessor::createEditor() { return new TriSmasherEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TriSmasherProcessor(); }
