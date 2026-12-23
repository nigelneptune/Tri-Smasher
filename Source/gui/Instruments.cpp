#include "Instruments.h"
#include "Slogans.h"
#include "../PluginProcessor.h"

namespace Neptune
{
// ======================================================================== BandKeys
BandKeys::BandKeys (TriSmasherProcessor& p, int b, const PanelHooks& hooks) : proc (p), band (b)
{
    const char* ids[] = { pid::solo[b], pid::mute[b], pid::bandByp[b] };
    static constexpr const char* names[] = { "SOLO", "MUTE", "BYP" };
    for (size_t i = 0; i < 3; ++i)
    {
        auto& key = keys[i];
        auto* param = p.apvts.getParameter (ids[i]);
        const juce::String id (ids[i]);
        key.setButtonText (names[i]);
        key.setTooltip (param->getName (40) + "   (right-click: MIDI learn, lock, reset)");
        atts[i] = std::make_unique<juce::ParameterAttachment> (*param, [this, i] (float v)
        {
            state[i] = v > 0.5f;
            keys[i].setToggleState (state[i], juce::dontSendNotification);
        }, nullptr);
        key.onClick = [this, i, id, &hooks]
        {
            atts[i]->setValueAsCompleteGesture (state[i] ? 0.f : 1.f);
            if (hooks.touch) hooks.touch (id);
        };
        key.onRightClick = [id, &hooks] { if (hooks.menu) hooks.menu (id); };
        addAndMakeVisible (key);
        atts[i]->sendInitialUpdate();
    }
    startTimerHz (24);
}

void BandKeys::timerCallback()
{
    const float now = juce::jmax (proc.engine.meters.bandClip[(size_t) band].exchange (0.f), clip - 0.8f, 0.f);
    if (std::abs (now - clip) > 0.05f) { clip = now; repaint(); }
}

void BandKeys::resized()
{
    auto r = getLocalBounds().withTrimmedBottom (15);
    r.removeFromRight (16);
    const int h = r.getHeight() / 3;
    for (auto& k : keys) k.setBounds (r.removeFromTop (h).reduced (1, juce::jmax (2, (h - 24) / 2)));
}

void BandKeys::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat();
    g.setFont (panelFont (10.5f));
    drawLegend (g, s, "CLIP " + juce::String (clip, 1), r.removeFromBottom (15.f), juce::Justification::centredRight, s.legend);
    auto bar = r.removeFromRight (12.f).reduced (0.f, 3.f);
    g.setColour (s.oledFrame); g.fillRoundedRectangle (bar, 3.f);
    bar = bar.reduced (2.f);
    const int segs = 12;
    const float h = bar.getHeight() / (float) segs;
    for (int i = 0; i < segs; ++i)
    {
        const bool lit = clip > (float) i * 1.5f + 0.1f;               // 18 dB, falling from the top like gain reduction
        g.setColour (lit ? (i > 5 ? juce::Colour (0xffff3b30) : s.gridAccent) : s.oledDim.withAlpha (0.4f));
        g.fillRect (bar.getX(), bar.getY() + (float) i * h, bar.getWidth(), h - 1.2f);
    }
}

// ===================================================================== OledDisplay
OledDisplay::OledDisplay (TriSmasherProcessor& p) : proc (p) { startTimerHz (20); }

void OledDisplay::showParam (const juce::String& id)
{
    touchedId = id;
    touchedAt = juce::Time::getMillisecondCounterHiRes();
    messageAt = -1.0e9;
    repaint();
}

void OledDisplay::showMessage (const juce::String& text)
{
    message = text;
    messageAt = juce::Time::getMillisecondCounterHiRes();
    repaint();
}

static juce::String lufsText (float v) { return v < -70.f ? juce::String ("--.-") : juce::String (v, 1); }

void OledDisplay::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat();
    g.setColour (s.oledFrame); g.fillRoundedRectangle (r, 6.f);
    auto screen = r.reduced (5.f);
    g.setColour (s.oledBg); g.fillRoundedRectangle (screen, 3.f);
    auto area = screen.reduced (10.f, 5.f);
    auto& st = proc.apvts;
    auto isOn = [&st] (const char* id) { return st.getRawParameterValue (id)->load() > 0.5f; };

    g.setColour (s.oledText);
    g.setFont (monoFont (12.f, true));
    auto line = area.removeFromTop (16.f);
    g.drawText (juce::String (proc.liveBpm.load(), 1) + " BPM  [" + (proc.getABSlot() == 0 ? "A" : "B") + "]", line, juce::Justification::centredLeft);
    juce::String flags;
    if (isOn (pid::bypass)) flags = "BYPASS"; else if (isOn (pid::outDelta)) flags = "DELTA"; else if (isOn (pid::link)) flags = "LINK";
    g.drawText (flags, line, juce::Justification::centredRight);

    const double now = juce::Time::getMillisecondCounterHiRes();
    auto foot = area.removeFromBottom (32.f);
    if (proc.isLearning())
    {
        g.setFont (monoFont (12.f)); g.setColour (s.oledText.withAlpha (0.7f));
        g.drawText ("MIDI LEARN - MOVE A CONTROLLER", area.removeFromTop (16.f), juce::Justification::centredLeft);
        g.setColour (s.oledText); g.setFont (monoFont (20.f, true));
        if (auto* p = st.getParameter (proc.learningParamId())) g.drawText (p->getName (32).toUpperCase(), area, juce::Justification::centredLeft);
    }
    else if (now - messageAt < 3000.0)
    {
        g.setFont (monoFont (13.f, true));
        g.drawFittedText (message.toUpperCase(), area.toNearestInt(), juce::Justification::centredLeft, 3, 0.8f);
    }
    else if (auto* p = now - touchedAt < 2500.0 ? st.getParameter (touchedId) : nullptr)
    {
        g.setFont (monoFont (12.f)); g.setColour (s.oledText.withAlpha (0.7f));
        auto name = p->getName (32).toUpperCase();
        const int cc = proc.ccForParam (touchedId);
        if (cc >= 0) name << "   CC " << cc;
        if (proc.isLocked (touchedId)) name << "   LOCKED";
        g.drawText (name, area.removeFromTop (16.f), juce::Justification::centredLeft);
        g.setColour (s.oledText); g.setFont (monoFont (juce::jmin (28.f, area.getHeight() * 0.8f), true));
        g.drawText (valueText (*p), area, juce::Justification::centredLeft);
    }
    else
    {
        g.setFont (monoFont (juce::jmin (24.f, area.getHeight() * 0.5f), true));
        g.drawText ("TRI-SMASHER", area.removeFromTop (area.getHeight() * 0.6f), juce::Justification::centredLeft);
        g.setFont (monoFont (12.f)); g.setColour (s.oledText.withAlpha (0.7f));
        g.drawText (presetName ? presetName().toUpperCase() : juce::String(), area, juce::Justification::topLeft);
    }

    const auto& m = proc.engine.meters;
    g.setFont (monoFont (11.5f)); g.setColour (s.oledText.withAlpha (0.85f));
    g.drawText ("LUFS  IN " + lufsText (m.lufsIn.load()) + "  OUT " + lufsText (m.lufsOut.load()), foot.removeFromTop (16.f), juce::Justification::centredLeft);
    juce::String info;
    if (isOn (pid::outMatch)) info << "MATCH " << juce::String (m.matchDb.load(), 1) << " dB";
    else                      info << "MATCH OFF";
    if (proc.numLocks() > 0) info << "  LOCKS " << proc.numLocks();
    g.drawText (info, foot, juce::Justification::centredLeft);
}

// ===================================================================== MeterBridge
static float toDb (float v) { return juce::Decibels::gainToDecibels (v, -60.f); }
static float meterPos (float db) { return juce::jlimit (0.f, 1.f, (db + 60.f) / 66.f); }      // -60 .. +6 dBFS

MeterBridge::MeterBridge (TriSmasherProcessor& p) : proc (p)
{
    level.fill (-60.f); hold.fill (-60.f);
    setTooltip ("Input and output peak levels (dBFS), with True Peak Guard gain reduction. Click to reset the peak hold.");
    startTimerHz (30);
}

void MeterBridge::mouseDown (const juce::MouseEvent&) { hold.fill (-60.f); repaint(); }

void MeterBridge::timerCallback()
{
    auto& m = proc.engine.meters;
    std::atomic<float>* src[] = { &m.in, &m.outL, &m.outR };
    for (size_t i = 0; i < 3; ++i)
    {
        const float db = toDb (src[i]->exchange (0.f));
        level[i] = juce::jmax (db, level[i] - 1.1f);                    // ~33 dB/s fall
        hold[i] = juce::jmax (hold[i], db);
    }
    gr = m.guardDb.load();
    repaint();
}

void MeterBridge::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat();
    g.setColour (s.oledFrame); g.fillRoundedRectangle (r, 5.f);
    r = r.reduced (3.f);
    g.setColour (s.oledBg); g.fillRoundedRectangle (r, 3.f);
    r = r.reduced (6.f, 5.f);

    static const char* names[] = { "IN", "L", "R" };
    const float rowH = r.getHeight() / 5.f;
    for (size_t i = 0; i < 3; ++i)
    {
        auto row = r.removeFromTop (rowH).reduced (0.f, 1.5f);
        g.setColour (s.oledText.withAlpha (0.8f)); g.setFont (monoFont (10.5f, true));
        g.drawText (names[i], row.removeFromLeft (28.f), juce::Justification::centredLeft);
        auto num = row.removeFromRight (36.f);
        g.setColour (hold[i] > 0.f ? s.ledOn : s.oledText.withAlpha (0.8f));
        g.drawText (hold[i] <= -59.9f ? juce::String ("-inf") : juce::String (hold[i], 1), num, juce::Justification::centredRight);
        row = row.withTrimmedRight (4.f);
        const int segs = juce::jmax (8, (int) (row.getWidth() / 5.f));
        const float sw = row.getWidth() / (float) segs;
        for (int k = 0; k < segs; ++k)
        {
            const float at = ((float) k + 0.5f) / (float) segs;
            const bool lit = at <= meterPos (level[i]), peak = std::abs (at - meterPos (hold[i])) < 0.5f / (float) segs && hold[i] > -59.f;
            const auto col = at > meterPos (-1.5f) ? juce::Colour (0xffff3b30) : at > meterPos (-9.f) ? s.gridAccent : s.oledText;
            g.setColour (lit || peak ? col : s.oledDim.withAlpha (0.45f));
            g.fillRect (row.getX() + (float) k * sw, row.getY(), sw - 1.2f, row.getHeight());
        }
    }
    auto row = r.removeFromTop (rowH).reduced (0.f, 1.5f);
    g.setColour (s.oledText.withAlpha (0.8f)); g.setFont (monoFont (10.5f, true));
    g.drawText ("TPG", row.removeFromLeft (28.f), juce::Justification::centredLeft);
    auto num = row.removeFromRight (36.f);
    g.drawText (juce::String (juce::jmin (0.f, gr), 1), num, juce::Justification::centredRight);
    row = row.withTrimmedRight (4.f);
    g.setColour (s.oledDim.withAlpha (0.45f)); g.fillRect (row);
    g.setColour (s.gridAccent); g.fillRect (row.removeFromRight (row.getWidth() * juce::jlimit (0.f, 1.f, -gr / 12.f)));

    g.setColour (s.oledText.withAlpha (0.85f));
    if (s.loudnessWar)
    {
        g.setFont (panelFont (11.f));
        g.drawFittedText (Slogans::lufs, r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
    else g.drawText ("OUT " + lufsText (proc.engine.meters.lufsOut.load()) + " LUFS", r, juce::Justification::centred);
}
} // namespace Neptune
