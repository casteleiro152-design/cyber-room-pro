#include "PluginEditor.h"

namespace
{
const juce::Colour purple (0xffc24dff), blue (0xff22b8ff), white (0xffe8e6f2), grey (0xff9a96ad),
                   panel (0xff15141f), edge (0xff3a3848), screen (0xff080a18);
// Angulos de las 4 posiciones de Translation Check (radianes desde arriba)
const float transStart = -0.87f, transEnd = 1.31f;

juce::Font bold (float h) { return juce::Font (juce::FontOptions (h, juce::Font::bold)); }

void text (juce::Graphics& g, const juce::String& s, float cx, float cy, float h,
           juce::Colour c = white, float width = 260.0f)
{
    g.setColour (c);
    g.setFont (bold (h));
    g.drawText (s, juce::Rectangle<float> (width, h + 6.0f).withCentre ({ cx, cy }),
                juce::Justification::centred, false);
}
}

CyberLook::CyberLook()
{
    setColour (juce::TextButton::textColourOffId, white);
    setColour (juce::TextButton::textColourOnId, white);
}

void CyberLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                  float start, float end, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const auto c = area.getCentre();
    const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 4.0f;
    const float angle = start + pos * (end - start);
    const bool isSelector = s.getName() == "translation";

    auto arc = [&] (float a, float b, juce::Colour col)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, a, b, true);
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (start, end, juce::Colour (0xff3b384a));
    if (! isSelector && angle > start)
    {
        arc (start, angle, purple.withAlpha (0.25f));
        arc (start, angle, purple);
    }
    else if (isSelector)
        arc (start, end, purple);

    const float body = r * 0.78f;
    g.setColour (juce::Colour (0xff0b0a10));
    g.fillEllipse (c.x - body - 3, c.y - body - 3, (body + 3) * 2, (body + 3) * 2);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a6876), c.x - body, c.y - body,
                                             juce::Colour (0xff1b1a22), c.x + body, c.y + body, false));
    g.fillEllipse (c.x - body, c.y - body, body * 2, body * 2);

    juce::Path pointer;
    pointer.addRoundedRectangle (-2.0f, -body + 3.0f, 4.0f, body * 0.4f, 2.0f);
    g.setColour (isSelector ? white : purple);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

void CyberLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    const auto a = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();

    if (b.getComponentID() == "headroom")
    {
        g.setColour (panel);
        g.fillRoundedRectangle (a, 4.0f);
        g.setColour (on ? blue.withAlpha (0.7f) : edge);
        g.drawRoundedRectangle (a, 4.0f, 1.5f);
        g.setColour (on ? blue : juce::Colour (0xff34323f));
        g.fillRoundedRectangle (a.getX() + 5, a.getCentreY() - 8, 16.0f, 16.0f, 3.0f);
        text (g, "SAFE HEADROOM", a.getCentreX() + 11, a.getCentreY(), 13.0f, white, a.getWidth() - 24);
        return;
    }
    g.setColour (juce::Colour (0xff0b0a10));
    g.fillRoundedRectangle (a, a.getHeight() * 0.5f);
    g.setColour (on ? blue : edge);
    g.drawRoundedRectangle (a, a.getHeight() * 0.5f, 1.5f);
    const float d = a.getHeight() - 6.0f;
    g.setColour (on ? blue : grey);
    g.fillEllipse (on ? a.getRight() - d - 3 : a.getX() + 3, a.getY() + 3, d, d);
}

void CyberLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool)
{
    const auto a = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (b.getToggleState() ? purple.withAlpha (0.55f) : (over ? edge : panel));
    g.fillRoundedRectangle (a, 5.0f);
    g.setColour (purple.withAlpha (0.8f));
    g.drawRoundedRectangle (a, 5.0f, 1.3f);
}

//==============================================================================
PhaseSwitch::PhaseSwitch (juce::RangedAudioParameter& p)
    : attachment (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
{
    attachment.sendInitialUpdate();
}

void PhaseSwitch::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff0b0a10));
    g.fillRoundedRectangle (1.0f, 1.0f, 22.0f, 78.0f, 11.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (1.0f, 1.0f, 22.0f, 78.0f, 11.0f, 1.5f);
    g.setColour (blue);
    g.fillEllipse (4.0f, 5.0f + (float) index * 26.5f, 16.0f, 16.0f);

    const char* names[] = { "Zero Latency", "Mixed Phase", "Linear Phase" };
    g.setFont (bold (15.0f));
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (i == index ? white : grey);
        g.drawText (names[i], 32, i * 26 + 1, getWidth() - 32, 24, juce::Justification::centredLeft);
    }
}

void PhaseSwitch::mouseDown (const juce::MouseEvent& e)
{
    attachment.setValueAsCompleteGesture ((float) juce::jlimit (0, 2, e.y / 27));
}

//==============================================================================
CyberCanvas::CyberCanvas (CyberRoomProcessor& p) : processor (p)
{
    auto knob = [this] (juce::Slider& s, const char* id, int cx, int cy)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (s);
        sliderLinks.push_back (std::make_unique<SA> (processor.apvts, id, s));
        s.setBounds (cx - 52, cy - 52, 104, 104);
    };
    knob (bass, "bass", 186, 598);
    knob (mid, "mid", 332, 598);
    knob (air, "air", 475, 598);
    knob (mix, "mix", 633, 598);
    translation.setName ("translation");
    knob (translation, "translation", 996, 602);
    const float two = juce::MathConstants<float>::twoPi;
    translation.setRotaryParameters (two + transStart, two + transEnd, true);

    phase = std::make_unique<PhaseSwitch> (*processor.apvts.getParameter ("phase"));
    addAndMakeVisible (*phase);
    phase->setBounds (733, 515, 175, 80);

    auto toggle = [this] (juce::ToggleButton& b, const char* id, juce::Rectangle<int> r)
    {
        addAndMakeVisible (b);
        b.setBounds (r);
        buttonLinks.push_back (std::make_unique<BA> (processor.apvts, id, b));
    };
    safe.setComponentID ("headroom");
    toggle (safe, "safe", { 732, 605, 154, 28 });
    toggle (mono, "mono", { 737, 642, 54, 24 });
    toggle (swap, "swap", { 825, 642, 54, 24 });

    addAndMakeVisible (load);
    load.setBounds (108, 84, 150, 28);
    load.onClick = [this] { chooseProfile(); };

    bypass.setClickingTogglesState (true);
    addAndMakeVisible (bypass);
    bypass.setBounds (986, 84, 100, 28);
    buttonLinks.push_back (std::make_unique<BA> (processor.apvts, "bypass", bypass));

    startTimerHz (30);
}

void CyberCanvas::chooseProfile()
{
    chooser = std::make_unique<juce::FileChooser> ("Cargar perfil de medicion", juce::File(), "*.cybercal;*.txt;*.csv");
    juce::Component::SafePointer<CyberCanvas> safeThis (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safeThis == nullptr || ! f.existsAsFile()) return;
            safeThis->message = safeThis->processor.loadProfile (f) ? juce::String()
                                                                    : "Archivo no reconocido: " + f.getFileName();
        });
}

void CyberCanvas::drawGraph (juce::Graphics& g)
{
    const juce::Rectangle<float> frame (96, 140, 992, 332), plot (187, 184, 866, 248);
    g.setColour (screen);
    g.fillRoundedRectangle (frame, 12.0f);
    g.setColour (purple.withAlpha (0.22f));
    g.drawRoundedRectangle (frame, 12.0f, 9.0f);
    g.setColour (purple);
    g.drawRoundedRectangle (frame, 12.0f, 2.0f);

    g.setColour (purple);
    g.fillRect (188, 168, 14, 3);
    g.setColour (blue);
    g.fillRect (527, 168, 14, 3);
    text (g, "ROOM MEASUREMENT", 292, 170, 14.0f, purple);
    text (g, "CORRECTION CURVE", 624, 170, 14.0f, blue);
    text (g, "REAL-TIME CURVE (20Hz - 20kHz)", 930, 170, 14.0f, grey);

    auto xFor = [&plot] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
    auto yFor = [&plot] (double db) { return plot.getCentreY() - (float) juce::jlimit (-12.0, 12.0, db) / 12.0f * plot.getHeight() * 0.5f; };

    const double freqs[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    const char* names[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
    for (int i = 0; i < 10; ++i)
    {
        g.setColour (edge);
        g.drawVerticalLine ((int) xFor (freqs[i]), plot.getY(), plot.getBottom());
        text (g, names[i], xFor (freqs[i]), 448, 13.0f, grey, 44);
    }
    for (int db = -12; db <= 12; db += 3)
    {
        g.setColour (edge.withAlpha (db % 6 == 0 ? 1.0f : 0.5f));
        g.drawHorizontalLine ((int) yFor (db), plot.getX(), plot.getRight());
        if (db % 6 == 0)
            text (g, (db > 0 ? "+" : "") + juce::String (db) + "dB", 152, yFor (db), 13.0f, grey, 60);
    }
    g.setColour (white.withAlpha (0.7f));
    const float dashes[] = { 7.0f, 6.0f };
    g.drawDashedLine ({ plot.getX(), yFor (0), plot.getRight(), yFor (0) }, dashes, 2, 1.2f);

    const auto c = processor.getCurves();
    if (c.freq.empty())
    {
        text (g, "SIN PERFIL - mide con Cyber Room Pro Measure y pulsa CARGAR PERFIL",
              plot.getCentreX(), plot.getCentreY() - 24, 16.0f, white, 700);
        return;
    }
    auto draw = [&] (const std::vector<double>& data, juce::Colour col)
    {
        juce::Path line;
        for (size_t i = 0; i < c.freq.size(); ++i)
        {
            const juce::Point<float> pt (xFor (c.freq[i]), yFor (data[i]));
            if (i == 0) line.startNewSubPath (pt); else line.lineTo (pt);
        }
        auto fill = line;
        fill.lineTo (xFor (c.freq.back()), yFor (0));
        fill.lineTo (xFor (c.freq.front()), yFor (0));
        fill.closeSubPath();
        g.setColour (col.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (col.withAlpha (0.25f));
        g.strokePath (line, juce::PathStrokeType (7.0f));
        g.setColour (col);
        g.strokePath (line, juce::PathStrokeType (2.2f));
    };
    draw (c.measured, purple);
    draw (c.correction, blue);
}

void CyberCanvas::drawMeters (juce::Graphics& g)
{
    const juce::Rectangle<float> box (1117, 190, 134, 478);
    g.setColour (screen);
    g.fillRoundedRectangle (box, 8.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (box, 8.0f, 1.5f);

    const float levels[] = { 6, 3, 0, -3, -6, -12, -20, -32, -60 };
    const char* names[] = { "+6dB", "+3", "0", "-3", "-6", "-12", "-20", "-32", "-INF" };
    const float top = 202.0f, step = 54.0f;
    for (int i = 0; i < 9; ++i)
        text (g, names[i], 1184, top + step * (float) i, 12.0f, grey, 36);

    // posicion 0 (abajo) .. 1 (arriba) siguiendo la escala dibujada
    auto position = [&levels] (float db)
    {
        if (db <= levels[8]) return 0.0f;
        for (int i = 1; i < 9; ++i)
            if (db >= levels[i])
                return juce::jmin (1.0f, ((float) (8 - i) + (db - levels[i]) / (levels[i - 1] - levels[i])) / 8.0f);
        return 0.0f;
    };

    const float xs[] = { 1126, 1146, 1209, 1229 };
    for (int m = 0; m < 4; ++m)
    {
        const float level = position (juce::Decibels::gainToDecibels (processor.meters[m].load()));
        for (int s = 0; s < 72; ++s)
        {
            const float frac = (float) s / 72.0f;
            g.setColour (frac < level ? purple.interpolatedWith (blue, juce::jmin (1.0f, frac * 3.0f))
                                      : juce::Colour (0xff1d1b2c));
            g.fillRect (xs[m], 642.0f - (float) s * 6.1f, 13.0f, 4.0f);
        }
    }
    text (g, "INPUT", 1142, 156, 14.0f, white, 70);
    text (g, "OUTPUT", 1225, 156, 14.0f, white, 80);
    for (float y : { 178.0f, 654.0f })
    {
        const char* lr[] = { "L", "R", "L", "R" };
        for (int m = 0; m < 4; ++m) text (g, lr[m], xs[m] + 6, y, 13.0f, grey, 16);
    }
    text (g, "INPUT", 1142, 685, 14.0f, white, 70);
    text (g, "OUTPUT", 1225, 685, 14.0f, white, 80);
}

void CyberCanvas::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0c0b11));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2935), 0, 0, juce::Colour (0xff121119), 0, 756, false));
    g.fillRoundedRectangle (40, 10, 1264, 730, 34.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (40, 10, 1264, 730, 34.0f, 2.0f);

    juce::Path plate;
    plate.startNewSubPath (375, 10);
    plate.lineTo (970, 10);
    plate.lineTo (918, 76);
    plate.lineTo (428, 76);
    plate.closeSubPath();
    g.setColour (juce::Colour (0xff111018));
    g.fillPath (plate);
    g.setColour (edge);
    g.strokePath (plate, juce::PathStrokeType (2.0f));

    for (float o : { 3.0f, -3.0f })
        text (g, "CYBER ROOM PRO", 672 + o, 44, 48.0f, purple.withAlpha (0.25f), 600);
    text (g, "CYBER ROOM PRO", 672, 44, 48.0f, purple, 600);
    text (g, "VST3  |  MONITOR CALIBRATION & ROOM CORRECTION", 672, 98, 18.0f, grey.brighter(), 620);

    const auto name = processor.getCurves().name;
    text (g, message.isNotEmpty() ? message : (name.isEmpty() ? juce::String() : "Perfil: " + name),
          672, 122, 13.0f, blue, 620);

    drawGraph (g);
    drawMeters (g);

    g.setColour (edge);
    g.drawRoundedRectangle (108, 499, 478, 173, 6.0f, 1.5f);
    g.setColour (juce::Colour (0xff201f2a));
    g.fillRect (255, 492, 156, 14);
    text (g, "CUSTOM TARGET", 333, 499, 15.0f);
    text (g, "BASS TILT", 186, 523, 14.0f);
    text (g, "MID DIP", 332, 523, 14.0f);
    text (g, "AIR", 475, 523, 14.0f);
    text (g, "DRY/WET", 633, 499, 15.0f);
    text (g, "PHASE MODE", 808, 499, 15.0f);
    text (g, "TRANSLATION CHECK", 996, 499, 15.0f);
    text (g, "TRANSLATION CHECK", 996, 685, 15.0f);
    text (g, "MONO", 764, 685, 14.0f, white, 70);
    text (g, "L/R SWAP", 852, 685, 14.0f, white, 80);

    auto readout = [&g] (const juce::Slider& s, float cx, const char* lo, const char* hi, int decimals)
    {
        const bool percent = decimals == 0;
        const auto v = juce::String (s.getValue(), decimals) + (percent ? "%" : "dB");
        text (g, lo, cx - 47, 650, 12.0f, grey, 40);
        text (g, hi, cx + 47, 650, 12.0f, grey, 40);
        text (g, (! percent && s.getValue() > 0 ? "+" : "") + v, cx, 663, 14.0f, white, 70);
    };
    readout (bass, 186, "-6dB", "+6dB", 1);
    readout (mid, 332, "-4dB", "0dB", 1);
    readout (air, 475, "0dB", "+6dB", 1);
    readout (mix, 633, "0%", "100%", 0);

    const char* modes[] = { "Flat", "Car", "Laptop", "Phone" };
    for (int i = 0; i < 4; ++i)
    {
        const float a = transStart + (transEnd - transStart) * (float) i / 3.0f;
        text (g, modes[i], 996 + std::sin (a) * 68.0f + (i == 3 ? 12.0f : 0.0f),
              602 - std::cos (a) * 68.0f, 14.0f,
              juce::roundToInt (translation.getValue()) == i ? white : grey, 66);
    }
}

//==============================================================================
CyberRoomEditor::CyberRoomEditor (CyberRoomProcessor& p) : AudioProcessorEditor (&p), canvas (p)
{
    setLookAndFeel (&look);
    addAndMakeVisible (canvas);
    setResizable (true, true);
    setResizeLimits (896, 504, 1680, 945);
    getConstrainer()->setFixedAspectRatio (1344.0 / 756.0);
    setSize (1120, 630);
}

CyberRoomEditor::~CyberRoomEditor() { setLookAndFeel (nullptr); }

void CyberRoomEditor::resized()
{
    canvas.setTransform (juce::AffineTransform::scale ((float) getWidth() / 1344.0f));
    canvas.setBounds (0, 0, 1344, 756);
}
