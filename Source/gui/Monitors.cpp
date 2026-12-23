#include "Monitors.h"
#include "Slogans.h"
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace Neptune
{
static void drawScreen (juce::Graphics& g, const Skin& s, juce::Rectangle<float> r)
{
    g.setColour (s.oledFrame); g.fillRoundedRectangle (r, 5.f);
    g.setColour (s.oledBg);    g.fillRoundedRectangle (r.reduced (3.f), 3.f);
}

static void drawOff (juce::Graphics& g, const Skin& s, juce::Rectangle<float> r, const char* text)
{
    g.setColour (s.oledDim.brighter (0.3f));
    g.setFont (panelFont (12.f));
    g.drawText (text, r, juce::Justification::centred);
}

// ==================================================================== SausageScope
SausageScope::SausageScope (TriSmasherProcessor& p) : proc (p)
{
    setTooltip ("Input level behind, output level in front. The dashed lines are the ceiling.");
    power.setTooltip ("Scope power. Off stops its timer, drawing and audio capture.");
    power.setClickingTogglesState (true);
    power.onClick = [this] { proc.setScopeOn (power.getToggleState()); syncFromState(); };
    addAndMakeVisible (power);
    syncFromState();
}

SausageScope::~SausageScope()
{
    stopTimer();
    proc.engine.scope.active.store (false);
}

void SausageScope::syncFromState()
{
    const bool on = proc.isScopeOn();
    power.setToggleState (on, juce::dontSendNotification);
    proc.engine.scope.active.store (on);
    if (on) startTimerHz (30); else stopTimer();
    repaint();
}

void SausageScope::resized() { power.setBounds (getWidth() - 48, 6, 42, 28); }

void SausageScope::timerCallback()
{
    const int w = proc.engine.scope.write.load (std::memory_order_acquire);
    if (w != lastWrite) { lastWrite = w; repaint(); }                 // audio stopped: nothing to redraw
}

void SausageScope::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat();
    drawScreen (g, s, r);
    if (! proc.isScopeOn()) { drawOff (g, s, r, "SCOPE OFF"); return; }

    const auto area = r.reduced (6.f, 6.f);
    const auto& ring = proc.engine.scope;
    const int size = Smash::dsp::ScopeRing::kSize;
    const int bins = juce::jlimit (32, size - 8, (int) (area.getWidth() / 1.25f));
    const int end = ring.write.load (std::memory_order_acquire);
    const float mid = area.getCentreY(), half = area.getHeight() * 0.47f, step = area.getWidth() / (float) (bins - 1);
    const float ceiling = juce::Decibels::decibelsToGain (proc.apvts.getRawParameterValue (pid::outCeiling)->load());

    juce::Path in, out, hot;
    int busy = 0, bricked = 0;
    auto at = [&] (const auto& data, int i) { return juce::jmin (1.05f, data[(size_t) ((end - bins + i + size) % size)].load (std::memory_order_relaxed)); };
    in.startNewSubPath (area.getX(), mid); out.startNewSubPath (area.getX(), mid);
    for (int i = 0; i < bins; ++i)
    {
        const float x = area.getX() + (float) i * step, o = at (ring.out, i);
        in.lineTo (x, mid - half * at (ring.in, i));
        out.lineTo (x, mid - half * o);
        if (o > 0.003f) ++busy;
        if (o > ceiling * 0.891f)                                     // within 1 dB of the ceiling
        {
            ++bricked;
            hot.addRectangle (x - step * 0.5f, mid - half * o, step, 2.f);
            hot.addRectangle (x - step * 0.5f, mid + half * o - 2.f, step, 2.f);
        }
    }
    for (int i = bins - 1; i >= 0; --i)
    {
        const float x = area.getX() + (float) i * step;
        in.lineTo (x, mid + half * at (ring.in, i));
        out.lineTo (x, mid + half * at (ring.out, i));
    }
    in.closeSubPath(); out.closeSubPath();

    g.setColour (s.oledText.withAlpha (0.85f)); g.fillPath (out);
    g.setColour (s.gridAccent.withAlpha (0.45f)); g.strokePath (in, juce::PathStrokeType (1.f));
    g.setColour (juce::Colour (0xffff3b30)); g.fillPath (hot);

    g.setColour (s.legendDim.withAlpha (0.6f));
    const float dashes[] = { 5.f, 4.f };
    for (float side : { -1.f, 1.f })
        g.drawDashedLine ({ area.getX(), mid + side * half * ceiling, area.getRight(), mid + side * half * ceiling }, dashes, 2, 1.f);

    // How much of the last few seconds sits within 1 dB of the ceiling.
    const int pct = busy > 20 ? juce::roundToInt (100.f * (float) bricked / (float) busy) : 0;
    auto tag = juce::Rectangle<float> (112.f, 16.f).withPosition (area.getX() + 2.f, area.getY() + 1.f);
    g.setColour (s.oledBg.withAlpha (0.75f)); g.fillRoundedRectangle (tag, 3.f);
    g.setColour (pct > 80 ? juce::Colour (0xffff3b30) : s.oledText);
    g.setFont (monoFont (11.f, true));
    g.drawText ("SAUSAGE " + juce::String (pct) + "%", tag, juce::Justification::centred);
}

// ===================================================================== TapeMonitor
TapeMonitor::TapeMonitor (TriSmasherProcessor& p) : proc (p)
{
    setTooltip ("Tape deck. Lamps: how hard Warmth is holding back the highs. Needle: tape output level.");
    power.setTooltip ("Deck display power. Off stops its timer and drawing; the TAPE button switches the sound.");
    power.setClickingTogglesState (true);
    power.onClick = [this] { proc.setTapeMonitorOn (power.getToggleState()); syncFromState(); };
    addAndMakeVisible (power);
    syncFromState();
}

TapeMonitor::~TapeMonitor() { stopTimer(); }

void TapeMonitor::syncFromState()
{
    const bool on = proc.isTapeMonitorOn();
    power.setToggleState (on, juce::dontSendNotification);
    still = false;
    if (on) startTimerHz (30); else stopTimer();
    repaint();
}

void TapeMonitor::resized() { power.setBounds (getWidth() - 48, 6, 42, 28); }

void TapeMonitor::timerCallback()
{
    const auto& m = proc.engine.meters;
    auto value = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float vu = m.tapeVu.load();
    const bool turning = value (pid::tapeOn) > 0.5f && (proc.hostPlaying.load() || vu > 0.003f);
    static constexpr float rev[] = { 0.45f, 0.9f, 1.8f };                      // turns per second at 7.5 / 15 / 30 ips
    const float speed = turning ? rev[juce::jlimit (0, 2, juce::roundToInt (value (pid::tapeSpeed)))] : 0.f;
    spin += (speed - spin) * 0.12f;                                            // reels have weight

    const float swing = std::sin (juce::MathConstants<float>::twoPi * m.tapePhase.load());
    const float wobble = 1.f + swing * (0.35f * value (pid::tapeWow) + 0.25f * value (pid::tapePump)) * 0.01f;
    angle = std::fmod (angle + spin * wobble * juce::MathConstants<float>::twoPi / 30.f, juce::MathConstants<float>::twoPi);

    const float level = juce::jlimit (0.f, 1.f, (juce::Decibels::gainToDecibels (vu, -60.f) + 30.f) / 33.f);
    needle += (level - needle) * 0.3f;
    warm = m.tapeWarmth.load(); comp = m.tapeComp.load();

    const bool nowStill = spin < 0.002f && std::abs (level - needle) < 0.002f && ! turning;
    if (! (nowStill && still)) repaint();                                      // a parked deck is drawn once
    still = nowStill;
}

void TapeMonitor::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat();
    drawScreen (g, s, r);
    if (! proc.isTapeMonitorOn()) { drawOff (g, s, r, "TAPE MONITOR OFF"); return; }

    auto area = r.reduced (10.f, 8.f);
    auto foot = area.removeFromBottom (54.f);
    const bool on = proc.apvts.getRawParameterValue (pid::tapeOn)->load() > 0.5f;
    const float d = juce::jmin (area.getHeight() * 0.68f, area.getWidth() * 0.38f);
    const juce::Point<float> left (area.getX() + area.getWidth() * 0.25f, area.getY() + d * 0.56f + 4.f),
                             right (area.getX() + area.getWidth() * 0.71f, left.y);
    const float headY = area.getBottom() - 12.f, cx = 0.5f * (left.x + right.x);
    const float packL = d * 0.44f, packR = d * 0.34f;
    const auto tapeCol = s.loudnessWar ? juce::Colour (0xff7a2d18) : juce::Colour (0xff6b4a33);

    // ---- tape path: off one reel, past the heads, onto the other -------------------------
    juce::Path path;
    path.startNewSubPath (left.x - packL, left.y);
    path.lineTo (left.x - packL + 6.f, headY - 6.f);
    path.quadraticTo (left.x - packL + 9.f, headY, left.x - packL + 18.f, headY);
    path.lineTo (right.x + packR - 14.f, headY);
    path.quadraticTo (right.x + packR - 4.f, headY, right.x + packR - 2.f, headY - 8.f);
    path.lineTo (right.x + packR, right.y);
    g.setColour (tapeCol.brighter (0.4f));
    g.strokePath (path, juce::PathStrokeType (2.2f));

    auto reel = [&] (juce::Point<float> c, float pack, float a)
    {
        auto disc = juce::Rectangle<float> (d, d).withCentre (c);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3f46), disc.getX(), disc.getY(), juce::Colour (0xff14171b), disc.getRight(), disc.getBottom(), false));
        g.fillEllipse (disc);
        g.setColour (tapeCol);
        g.fillEllipse (juce::Rectangle<float> (pack * 2.f, pack * 2.f).withCentre (c));
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        for (float k = 0.5f; k < 1.f; k += 0.12f) g.drawEllipse (juce::Rectangle<float> (pack * 2.f * k, pack * 2.f * k).withCentre (c), 0.7f);

        // aluminium spokes
        g.setColour (juce::Colour (0xffc9ced4).withAlpha (0.92f));
        for (int i = 0; i < 3; ++i)
        {
            const float t = a + juce::MathConstants<float>::twoPi * (float) i / 3.f;
            juce::Path spoke;
            spoke.startNewSubPath (c.getPointOnCircumference (d * 0.12f, t - 0.5f));
            spoke.lineTo (c.getPointOnCircumference (d * 0.47f, t - 0.13f));
            spoke.lineTo (c.getPointOnCircumference (d * 0.47f, t + 0.13f));
            spoke.lineTo (c.getPointOnCircumference (d * 0.12f, t + 0.5f));
            spoke.closeSubPath();
            g.fillPath (spoke);
        }
        g.setColour (juce::Colour (0xffe6e9ec)); g.drawEllipse (disc.reduced (1.f), 1.6f);
        auto hub = juce::Rectangle<float> (d * 0.26f, d * 0.26f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f4f6), hub.getX(), hub.getY(), juce::Colour (0xff7b828b), hub.getRight(), hub.getBottom(), false));
        g.fillEllipse (hub);
        g.setColour (juce::Colour (0xff15191f));
        for (int i = 0; i < 3; ++i)
            g.fillEllipse (juce::Rectangle<float> (d * 0.045f, d * 0.045f).withCentre (c.getPointOnCircumference (d * 0.07f, a + juce::MathConstants<float>::twoPi * (float) i / 3.f)));
    };
    reel (left, packL, angle);
    reel (right, packR, angle * 1.0f + 0.6f);

    // ---- heads, capstan and pinch roller ------------------------------------------------------
    for (int i = -1; i <= 1; ++i)
    {
        auto head = juce::Rectangle<float> (13.f, 13.f).withCentre ({ cx + (float) i * 20.f - 8.f, headY - 6.f });
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffdfe3e7), head.getX(), head.getY(), juce::Colour (0xff6e757e), head.getRight(), head.getBottom(), false));
        g.fillRoundedRectangle (head, 3.f);
        g.setColour (juce::Colour (0xff15191f)); g.drawVerticalLine ((int) head.getCentreX(), head.getY() + 2.f, head.getBottom() - 1.f);
    }
    const juce::Point<float> capstan (cx + 40.f, headY - 5.f);
    g.setColour (juce::Colour (0xffe6e9ec)); g.fillEllipse (juce::Rectangle<float> (8.f, 8.f).withCentre (capstan));
    g.setColour (juce::Colour (0xff15191f)); g.drawLine ({ capstan, capstan.getPointOnCircumference (4.f, angle * 7.f) }, 1.4f);
    g.setColour (juce::Colour (0xff23272d)); g.fillEllipse (juce::Rectangle<float> (13.f, 13.f).withCentre (capstan.translated (0.f, 12.f)));

    // ---- needle meter -------------------------------------------------------------------------------
    auto vuBox = foot.removeFromLeft (foot.getWidth() * 0.36f).reduced (0.f, 3.f);
    g.setColour (juce::Colour (0xfff3e6c4).withMultipliedBrightness (on ? 1.f : 0.55f)); g.fillRoundedRectangle (vuBox, 4.f);
    const juce::Point<float> pivot (vuBox.getCentreX(), vuBox.getBottom() + 8.f);
    const float len = vuBox.getHeight() + 1.f;
    juce::Path red; red.addCentredArc (pivot.x, pivot.y, len - 7.f, len - 7.f, 0.f, 0.32f, 0.8f, true);
    g.setColour (juce::Colour (0xffc62818)); g.strokePath (red, juce::PathStrokeType (2.5f));
    juce::Path black; black.addCentredArc (pivot.x, pivot.y, len - 7.f, len - 7.f, 0.f, -0.8f, 0.32f, true);
    g.setColour (juce::Colour (0xff2a2116)); g.strokePath (black, juce::PathStrokeType (1.2f));
    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (vuBox.toNearestInt());
        g.drawLine ({ pivot, pivot.getPointOnCircumference (len - 4.f, -0.8f + 1.6f * needle) }, 1.5f);
        g.setFont (panelFont (9.f)); g.drawText ("VU", vuBox.removeFromBottom (14.f), juce::Justification::centred);
    }

    // ---- warmth lamps and compressor readout -------------------------------------------------------------
    foot.removeFromLeft (12.f);
    auto lamps = foot.removeFromTop (24.f);
    g.setColour (s.oledText.withAlpha (0.8f)); g.setFont (monoFont (10.5f, true));
    g.drawText ("WARMTH", lamps.removeFromLeft (50.f), juce::Justification::centredLeft);
    const float cell = juce::jmin (16.f, lamps.getWidth() / 7.f);
    for (int i = 0; i < 7; ++i)
    {
        const bool lit = -warm > 0.3f + 1.6f * (float) i;
        auto led = juce::Rectangle<float> (8.f, 8.f).withCentre ({ lamps.getX() + cell * ((float) i + 0.5f), lamps.getCentreY() });
        if (lit) { g.setColour (s.ledOn.withAlpha (0.3f)); g.fillEllipse (led.expanded (3.f)); }
        g.setColour (lit ? s.ledOn : s.ledOff); g.fillEllipse (led);
    }
    g.setColour (s.oledText.withAlpha (0.8f)); g.setFont (monoFont (10.5f, true));
    if (s.loudnessWar) { g.setFont (panelFont (11.f)); g.setColour (s.gridAccent); g.drawFittedText (Slogans::redLights, foot.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f); }
    else g.drawText (on ? "COMP " + juce::String (juce::jmin (0.f, comp), 1) + " dB" : juce::String ("TAPE OUT OF CIRCUIT"), foot, juce::Justification::centredLeft);
}

// ======================================================================= BrickLamp
BrickLamp::BrickLamp (TriSmasherProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }

void BrickLamp::setLit (bool b) { if (lit != b) { lit = b; repaint(); } }

void BrickLamp::timerCallback()
{
    if (proc.engine.meters.brickSec.load() >= 3.f) linger = 12;       // stays on for two seconds after you let go
    else if (linger > 0) --linger;
    setLit (linger > 0);
}

void BrickLamp::paint (juce::Graphics& g)
{
    const auto& s = skinOf (*this);
    auto r = getLocalBounds().toFloat().reduced (1.f);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r, 4.f);
    auto led = r.removeFromLeft (r.getHeight()).withSizeKeepingCentre (12.f, 12.f);
    if (lit) { g.setColour (s.ledOn.withAlpha (0.35f)); g.fillEllipse (led.expanded (4.f)); }
    g.setColour (lit ? s.ledOn : s.ledOff); g.fillEllipse (led);
    g.setColour (juce::Colours::white.withAlpha (lit ? 0.6f : 0.15f));
    g.fillEllipse (led.withSizeKeepingCentre (4.f, 3.f).translated (-2.f, -3.f));
    g.setColour (lit ? s.sectionBar : s.legendDim.withAlpha (0.25f));
    g.setFont (panelFont (12.f));
    g.drawFittedText (Slogans::brickLamp, r.withTrimmedRight (4.f).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
}
} // namespace Neptune
