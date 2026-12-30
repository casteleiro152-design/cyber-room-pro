// Cyber Room Measure: asistente de medicion de monitores con ASIO, rastreador acustico,
// cuenta regresiva de 5 s, medicion de retardo L/R y vista previa de curvas.
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Common/Dsp.h"

namespace
{
const juce::Colour purple (0xffc24dff), blue (0xff22b8ff), cyan (0xff00ffb3),
                   white (0xffe8e6f2), grey (0xff9a96ad), panel (0xff191824), edge (0xff3a3848);
constexpr int numPoints = 9, minPoints = 3;
constexpr double sweepSeconds = 5.0;
constexpr int countdownSecs = 5;

struct Spot { const char* name; float x, y; bool heightOnly; };
const Spot spots[numPoints] = {
    { "Centro: tu posicion de mezcla, a la altura de los oidos", 0.0f,  0.0f,  false },
    { "30 cm a la izquierda del centro",                        -1.0f,  0.0f,  false },
    { "30 cm a la derecha del centro",                           1.0f,  0.0f,  false },
    { "30 cm hacia adelante (hacia los monitores)",              0.0f, -1.0f,  false },
    { "30 cm hacia atras",                                       0.0f,  1.0f,  false },
    { "Centro, 20 cm mas arriba (ajusta altura)",               -0.55f,-0.55f, true  },
    { "Centro, 20 cm mas abajo (ajusta altura)",                 0.55f, 0.55f, true  },
    { "30 cm a la izquierda y 20 cm adelante",                  -1.0f, -0.7f,  false },
    { "30 cm a la derecha y 20 cm adelante",                     1.0f, -0.7f,  false } };

void drawMicIcon (juce::Graphics& g, float cx, float cy, bool inZone, bool active)
{
    const juce::Colour haloCol = inZone ? cyan : (active ? purple : grey);
    // Halo pulsante / objetivo
    g.setColour (haloCol.withAlpha (inZone ? 0.30f : 0.20f));
    g.fillEllipse (cx - 19.0f, cy - 19.0f, 38.0f, 38.0f);
    g.setColour (haloCol);
    g.drawEllipse (cx - 15.0f, cy - 15.0f, 30.0f, 30.0f, inZone ? 2.2f : 1.5f);

    // Capsula del microfono
    const juce::Rectangle<float> cap (cx - 4.5f, cy - 11.0f, 9.0f, 14.0f);
    g.setColour (inZone ? cyan : white);
    g.fillRoundedRectangle (cap, 4.5f);

    // Rejilla de la capsula
    g.setColour (juce::Colour (0xff121119));
    g.drawHorizontalLine ((int) (cy - 7.0f), cx - 3.0f, cx + 3.0f);
    g.drawHorizontalLine ((int) (cy - 4.0f), cx - 3.0f, cx + 3.0f);

    // Horquilla / soporte en U
    juce::Path cradle;
    cradle.addCentredArc (cx, cy - 1.5f, 7.5f, 7.5f, 0.0f,
                          juce::MathConstants<float>::halfPi,
                          juce::MathConstants<float>::pi * 1.5f, true);
    g.setColour (inZone ? cyan : blue);
    g.strokePath (cradle, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Pie del microfono
    g.drawLine (cx, cy + 6.0f, cx, cy + 11.0f, 1.8f);
    g.drawLine (cx - 5.0f, cy + 11.0f, cx + 5.0f, cy + 11.0f, 1.8f);
}
}

class MeasureComponent : public juce::Component,
                         private juce::AudioIODeviceCallback,
                         private juce::Timer
{
public:
    MeasureComponent()
    {
        devices.initialise (2, 2, nullptr, true);
        selector = std::make_unique<juce::AudioDeviceSelectorComponent> (devices, 1, 8, 2, 2, false, false, false, false);
        addAndMakeVisible (*selector);

        micChannel.addItem ("Microfono en la 1a entrada activa", 1);
        micChannel.addItem ("Microfono en la 2a entrada activa", 2);
        micChannel.setSelectedId (1);
        addAndMakeVisible (micChannel);

        // Controles del rastreador acustico
        trackButton.setClickingTogglesState (true);
        trackButton.onClick = [this] { toggleTracking(); };
        setCenterButton.onClick = [this] { captureCenterReference(); };
        autoMeasureButton.setClickingTogglesState (true);
        for (auto* b : { &trackButton, &setCenterButton, &autoMeasureButton })
            addAndMakeVisible (*b);

        for (auto* b : { &noiseButton, &calButton, &measureButton, &undoButton, &saveButton, &resetButton })
            addAndMakeVisible (*b);

        noiseButton.setClickingTogglesState (true);
        noiseButton.onClick = [this]
        {
            const int m = mode.load();
            if (m == sweeping || m == countdown) { noiseButton.setToggleState (false, juce::dontSendNotification); return; }
            if (noiseButton.getToggleState())
            {
                trackButton.setToggleState (false, juce::dontSendNotification);
                mode = noise;
                say ("Ruido rosa activo. Ajusta el volumen hasta ver -30 a -15 dBFS y deten el ruido.");
            }
            else
            {
                mode = idle;
            }
        };
        calButton.onClick = [this] { loadMicCalibration(); };
        measureButton.onClick = [this]
        {
            if (mode.load() == countdown)
            {
                mode = idle;
                say ("Cuenta regresiva cancelada.");
                return;
            }
            startMeasurement();
        };
        undoButton.onClick = [this]
        {
            const int m = mode.load();
            if (m == sweeping || m == countdown || left.empty()) return;
            left.pop_back();
            right.pop_back();
            if (! pointDelaysMs.empty()) pointDelaysMs.pop_back();
            updatePreviewProfile();
            say ("Punto borrado. Vuelve a medirlo.");
        };
        saveButton.onClick = [this] { saveProfile(); };
        resetButton.onClick = [this]
        {
            const int m = mode.load();
            if (m == sweeping || m == countdown) return;
            left.clear();
            right.clear();
            pointDelaysMs.clear();
            hasCenterRef = false;
            previewProfile = {};
            say ("Medicion reiniciada.");
        };

        say ("1) Elige ASIO (recomendado) o Windows Audio. 2) Activa +48V. 3) Usa PROBAR NIVEL o RASTREAR MICRO y pulsa MEDIR PUNTO.");
        devices.addAudioCallback (this);
        setSize (980, 700);
        startTimerHz (20);
    }

    ~MeasureComponent() override { devices.removeAudioCallback (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff121119));
        g.setColour (purple);
        g.setFont (juce::Font (juce::FontOptions (28.0f, juce::Font::bold)));
        g.drawText ("CYBER ROOM PRO MEASURE", 0, 8, getWidth(), 34, juce::Justification::centred);

        const int done = (int) left.size(), current = juce::jmin (done, numPoints - 1);
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.setColour (white);
        g.drawFittedText (done < numPoints ? "Punto " + juce::String (current + 1) + " de " + juce::String (numPoints)
                                                 + ": " + spots[current].name
                                           : juce::String ("Los 9 puntos estan medidos. Revisa la curva y guarda el perfil."),
                          425, 50, 535, 42, juce::Justification::centred, 2);

        // Mapa superior de la sala
        const float cx = 692.0f, cy = 228.0f, s = 88.0f;
        g.setColour (panel);
        g.fillRoundedRectangle (435.0f, 96.0f, 515.0f, 260.0f, 10.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (435.0f, 96.0f, 515.0f, 260.0f, 10.0f, 1.2f);

        g.setColour (blue);
        g.fillRoundedRectangle (cx - 190, cy - 122, 46, 30, 5.0f);
        g.fillRoundedRectangle (cx + 144, cy - 122, 46, 30, 5.0f);
        g.setColour (juce::Colour (0xff121119));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("L", (int) cx - 190, (int) cy - 122, 46, 30, juce::Justification::centred);
        g.drawText ("R", (int) cx + 144, (int) cy - 122, 46, 30, juce::Justification::centred);
        g.setColour (grey);
        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("Vista desde arriba  (1 cuadro = 30 cm)", (int) cx - 135, (int) cy - 118, 270, 20, juce::Justification::centred);

        for (int i = 0; i < numPoints; ++i)
        {
            const float r = (i == current && done < numPoints) ? 16.0f : 12.0f;
            const float x = cx + spots[i].x * s, y = cy + spots[i].y * s;
            if (i == current && done < numPoints)
            {
                g.setColour ((micInTargetZone ? cyan : blue).withAlpha (0.22f));
                g.fillEllipse (x - 24.0f, y - 24.0f, 48.0f, 48.0f);
            }
            g.setColour (i < done ? purple : (i == done ? blue : juce::Colour (0xff34323f)));
            g.fillEllipse (x - r, y - r, r * 2, r * 2);
            g.setColour (white);
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.drawText (juce::String (i + 1), (int) (x - r), (int) (y - r), (int) (r * 2), (int) (r * 2),
                        juce::Justification::centred);
        }

        // Icono del microfono en tiempo real cuando el rastreador esta activo
        if (mode.load() == tracking)
        {
            const float mx = cx + juce::jlimit (-1.8f, 1.8f, micNormX) * s;
            const float my = cy + juce::jlimit (-1.3f, 1.3f, micNormY) * s;
            drawMicIcon (g, mx, my, micInTargetZone, micSignalOk);

            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.setColour (micInTargetZone ? cyan : (micSignalOk ? white : grey));
            juce::String trackInfo;
            if (! micSignalOk)
                trackInfo = "Rastreador: esperando senal de clics...";
            else if (! hasCenterRef)
                trackInfo = "Coloca el micro en Punto 1 y pulsa FIJAR CENTRO  |  Desfase L/R: "
                            + juce::String (liveDelayLRMs, 2) + " ms";
            else if (micInTargetZone)
                trackInfo = autoMeasureButton.getToggleState()
                            ? "EN POSICION - manten quieto para auto-medir..."
                            : "EN POSICION - listo para MEDIR PUNTO";
            else
                trackInfo = "Micro X: " + juce::String (micNormX * 30.0f, 0) + " cm  |  Y: "
                            + juce::String (micNormY * 30.0f, 0) + " cm";

            g.drawText (trackInfo, 442, 336, 500, 18, juce::Justification::centred);
        }

        // Cuenta regresiva grande superpuesta al mapa
        if (mode.load() == countdown)
        {
            const int secLeft = juce::jlimit (1, countdownSecs, countdownDisplaySec.load());
            g.setColour (juce::Colour (0xcc0c0b14));
            g.fillRoundedRectangle (435.0f, 96.0f, 515.0f, 260.0f, 10.0f);
            g.setColour (cyan);
            g.setFont (juce::Font (juce::FontOptions (96.0f, juce::Font::bold)));
            g.drawText (juce::String (secLeft), 435, 130, 515, 120, juce::Justification::centred);
            g.setColour (white);
            g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
            g.drawText ("Suelta el mouse y quedate quieto...", 435, 265, 515, 28, juce::Justification::centred);
        }

        // Medidor de entrada (-60 a 0 dBFS)
        const float db = juce::Decibels::gainToDecibels (level.load(), -60.0f);
        g.setColour (juce::Colour (0xff23212f));
        g.fillRoundedRectangle (435, 366, 515, 16, 4.0f);
        g.setColour (db > -3.0f ? juce::Colours::red : blue);
        g.fillRoundedRectangle (435, 366, 515 * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f), 16, 4.0f);
        g.setColour (white);
        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("Entrada del microfono: " + juce::String (db, 1) + " dBFS (ideal con ruido: -30 a -15)",
                    435, 384, 515, 18, juce::Justification::centred);

        // Vista previa de curva antes de guardar
        drawPreviewGraph (g, { 435.0f, 408.0f, 515.0f, 132.0f });

        // Estado inferior
        g.setColour (white);
        g.setFont (juce::Font (juce::FontOptions (14.5f)));
        g.drawFittedText (status, 30, 608, getWidth() - 60, 74, juce::Justification::centred, 3);
    }

    void resized() override
    {
        selector->setBounds (20, 54, 395, 396);
        micChannel.setBounds (20, 458, 395, 26);

        // Fila del rastreador acustico bajo el selector de audio
        trackButton.setBounds (20, 496, 134, 36);
        setCenterButton.setBounds (160, 496, 125, 36);
        autoMeasureButton.setBounds (291, 496, 124, 36);

        // Fila principal de botones (mismos 6 botones originales)
        juce::TextButton* row[] = { &noiseButton, &calButton, &measureButton, &undoButton, &saveButton, &resetButton };
        for (int i = 0; i < 6; ++i)
            row[i]->setBounds (24 + i * 156, 554, 148, 38);
    }

private:
    enum Mode { idle, noise, tracking, countdown, sweeping, finished, aborted };

    void say (const juce::String& s) { status = s; repaint(); }

    void drawPreviewGraph (juce::Graphics& g, juce::Rectangle<float> box)
    {
        g.setColour (juce::Colour (0xff080a18));
        g.fillRoundedRectangle (box, 8.0f);
        g.setColour (purple.withAlpha (0.7f));
        g.drawRoundedRectangle (box, 8.0f, 1.3f);

        const auto plot = box.reduced (38.0f, 22.0f).translated (8.0f, 2.0f);
        auto xFor = [&plot] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
        auto yFor = [&plot] (double db) { return plot.getCentreY() - (float) juce::jlimit (-12.0, 12.0, db) / 12.0f * plot.getHeight() * 0.5f; };

        const double freqs[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        const char* fnames[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        for (int i = 0; i < 10; ++i)
        {
            g.setColour (edge.withAlpha (0.5f));
            g.drawVerticalLine ((int) xFor (freqs[i]), plot.getY(), plot.getBottom());
            g.setColour (grey);
            g.drawText (fnames[i], (int) (xFor (freqs[i]) - 16), (int) plot.getBottom() + 2, 32, 14, juce::Justification::centred);
        }
        for (int db : { -12, 0, 12 })
        {
            g.setColour (db == 0 ? white.withAlpha (0.45f) : edge.withAlpha (0.5f));
            g.drawHorizontalLine ((int) yFor (db), plot.getX(), plot.getRight());
            g.setColour (grey);
            g.drawText ((db > 0 ? "+" : "") + juce::String (db), (int) box.getX() + 4, (int) yFor (db) - 7, 34, 14, juce::Justification::centredRight);
        }

        // Titulo y retardo L/R medido
        g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        g.setColour (purple);
        g.drawText ("L", (int) box.getX() + 12, (int) box.getY() + 3, 18, 16, juce::Justification::centredLeft);
        g.setColour (blue);
        g.drawText ("R", (int) box.getX() + 28, (int) box.getY() + 3, 18, 16, juce::Justification::centredLeft);
        g.setColour (grey);
        juce::String header = "VISTA PREVIA (" + juce::String ((int) left.size()) + "/" + juce::String (numPoints) + " pts)";
        if (! pointDelaysMs.empty())
            header += "  |  Retardo L/R: " + juce::String (previewProfile.delayLRMs, 2) + " ms";
        g.drawText (header, (int) box.getX() + 48, (int) box.getY() + 3, (int) box.getWidth() - 56, 16, juce::Justification::centredRight);

        if (! previewProfile.valid())
        {
            g.setColour (grey);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText ("Mide al menos 1 punto para ver la vista previa de L y R",
                        plot.toNearestInt(), juce::Justification::centred);
            return;
        }

        auto drawCurve = [&] (const std::vector<double>& vals, juce::Colour col)
        {
            juce::Path p;
            for (size_t i = 0; i < previewProfile.freq.size(); ++i)
            {
                const juce::Point<float> pt (xFor (previewProfile.freq[i]), yFor (vals[i]));
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (1.8f));
        };
        drawCurve (previewProfile.left, purple);
        drawCurve (previewProfile.right, blue);
    }

    void toggleTracking()
    {
        const int m = mode.load();
        if (m == sweeping || m == countdown)
        {
            trackButton.setToggleState (false, juce::dontSendNotification);
            return;
        }
        if (! trackButton.getToggleState())
        {
            mode = idle;
            micInTargetZone = false;
            inZoneTicks = 0;
            say ("Rastreador detenido.");
            return;
        }
        auto* device = devices.getCurrentAudioDevice();
        if (device == nullptr || device->getActiveInputChannels().isZero()
            || device->getActiveOutputChannels().countNumberOfSetBits() < 2)
        {
            trackButton.setToggleState (false, juce::dontSendNotification);
            say ("Activa una entrada y dos salidas en la configuracion de audio.");
            return;
        }

        noiseButton.setToggleState (false, juce::dontSendNotification);
        mode = idle;
        {
            const juce::ScopedLock sl (devices.getAudioCallbackLock());
            sampleRate = device->getCurrentSampleRate();
            trackChirp = cyber::makeTrackerChirp (sampleRate);
            trackWindow = (size_t) (sampleRate * 0.16); // 160 ms por canal (~3 clics/seg por canal)
            trackWorkL.assign (trackWindow, 0.0f);
            trackWorkR.assign (trackWindow, 0.0f);
            trackReadyL.assign (trackWindow, 0.0f);
            trackReadyR.assign (trackWindow, 0.0f);
            trackPos = 0;
            trackReady = false;
            micIndex = micChannel.getSelectedId() - 1;
            mode = tracking;
        }
        micSignalOk = false;
        micInTargetZone = false;
        inZoneTicks = 0;
        say (hasCenterRef
             ? "Rastreador activo: mueve el microfono hacia el punto azul iluminado."
             : "Rastreador activo: pon el microfono en el Punto 1 (Centro) y pulsa FIJAR CENTRO.");
    }

    void captureCenterReference()
    {
        if (mode.load() != tracking || ! micSignalOk)
        {
            say ("Activa RASTREAR MICRO y asegurate de que el microfono escuche los clics antes de fijar el centro.");
            return;
        }
        refDelayL = lastDelayL;
        refDelayR = lastDelayR;
        hasCenterRef = true;
        micNormX = 0.0f;
        micNormY = 0.0f;
        say ("Centro fijado. Mueve el microfono y el icono te guiara en tiempo real.");
    }

    void processTrackingFrame()
    {
        std::vector<float> bufL, bufR;
        {
            const juce::ScopedLock sl (trackBufLock);
            bufL = trackReadyL;
            bufR = trackReadyR;
        }
        double snrL = 0.0, snrR = 0.0;
        const double dL = cyber::findChirpDelaySamples (bufL, trackChirp, snrL);
        const double dR = cyber::findChirpDelaySamples (bufR, trackChirp, snrR);

        if (dL < 0.0 || dR < 0.0 || snrL < 4.5 || snrR < 4.5)
        {
            micSignalOk = false;
            micInTargetZone = false;
            inZoneTicks = 0;
            return;
        }

        micSignalOk = true;
        lastDelayL = dL;
        lastDelayR = dR;
        liveDelayLRMs = (dR - dL) * 1000.0 / sampleRate;

        float rawX = 0.0f, rawY = 0.0f;
        if (hasCenterRef)
        {
            const double dLcm = (dL - refDelayL) / sampleRate * 34300.0;
            const double dRcm = (dR - refDelayR) / sampleRate * 34300.0;
            // Triangulo equilatero (~60 grados): X = dL - dR, Y = (dL + dR) / sqrt(3)
            rawX = (float) ((dLcm - dRcm) / 30.0);
            rawY = (float) ((dLcm + dRcm) / (1.73205 * 30.0));
        }
        else
        {
            // Sin referencia aun: mostrar balance L/R aproximado
            const double diffCm = (dL - dR) / sampleRate * 34300.0;
            rawX = (float) (diffCm / 30.0);
            rawY = 0.0f;
        }

        // Suavizado EMA para movimiento fluido del icono
        const float alpha = 0.35f;
        micNormX = micNormX * (1.0f - alpha) + rawX * alpha;
        micNormY = micNormY * (1.0f - alpha) + rawY * alpha;

        // Comprobar si esta dentro de la zona objetivo del punto actual
        const int done = (int) left.size();
        if (hasCenterRef && done < numPoints)
        {
            const float tx = spots[done].heightOnly ? 0.0f : spots[done].x;
            const float ty = spots[done].heightOnly ? 0.0f : spots[done].y;
            const float dist = std::hypot (micNormX - tx, micNormY - ty);
            // Tolerancia ~5 cm (0.18 de 30 cm)
            micInTargetZone = dist <= 0.18f;
            if (micInTargetZone && autoMeasureButton.getToggleState())
            {
                if (++inZoneTicks >= 24) // ~1.2 s quieto dentro del objetivo
                {
                    inZoneTicks = 0;
                    startMeasurement();
                }
            }
            else
            {
                inZoneTicks = 0;
            }
        }
        else
        {
            micInTargetZone = false;
            inZoneTicks = 0;
        }
    }

    void startMeasurement()
    {
        const int m = mode.load();
        if (m == sweeping || m == countdown) return;
        auto* device = devices.getCurrentAudioDevice();
        if (device == nullptr || device->getActiveInputChannels().isZero()
            || device->getActiveOutputChannels().countNumberOfSetBits() < 2)
        {
            say ("Activa una entrada y dos salidas en la configuracion de audio.");
            return;
        }
        if ((int) left.size() >= numPoints) { say ("Ya estan los 9 puntos. Guarda el perfil."); return; }

        resumeTrackingAfterMeasure = trackButton.getToggleState();
        noiseButton.setToggleState (false, juce::dontSendNotification);
        mode = idle;
        {
            const juce::ScopedLock sl (devices.getAudioCallbackLock());
            sampleRate = device->getCurrentSampleRate();
            sweep = cyber::makeSweep (sampleRate, sweepSeconds, 0.25);
            lead = (size_t) (sampleRate * 0.5);
            segment = lead + sweep.size() + (size_t) (sampleRate * 1.5);
            record.assign (segment * 2, 0.0f);
            position = 0;
            clipped = false;
            micIndex = micChannel.getSelectedId() - 1;

            countdownTotalSamples = (size_t) (sampleRate * countdownSecs);
            countdownPos = 0;
            countdownDisplaySec = countdownSecs;
            mode = countdown;
        }
        say ("Cuenta regresiva de 5 segundos... suelta el mouse y quedate quieto (pulsa MEDIR PUNTO de nuevo para cancelar).");
    }

    void finishMeasurement()
    {
        mode = idle;
        const auto mid = record.begin() + (long) segment;
        const std::vector<float> recL (record.begin(), mid), recR (mid, record.end());
        float peakL = 0.0f, peakR = 0.0f;
        for (float v : recL) peakL = juce::jmax (peakL, std::abs (v));
        for (float v : recR) peakR = juce::jmax (peakR, std::abs (v));

        if (clipped) { say ("El microfono saturo. Baja la ganancia y repite este punto."); return; }
        if (juce::jmin (peakL, peakR) < 0.01f)
        {
            say ("Casi no llega senal. Revisa +48V, la entrada elegida y el volumen, y repite.");
            return;
        }
        const auto a = cyber::analyseSweep (recL, sweep, sampleRate);
        const auto b = cyber::analyseSweep (recR, sweep, sampleRate);
        if (juce::jmin (a.snrDb, b.snrDb) < 30.0)
        {
            say ("Ruido detectado (o senal muy baja). Repite este punto.");
            return;
        }
        left.push_back (a.power);
        right.push_back (b.power);

        const double delayMs = (double) ((long long) b.peakSample - (long long) a.peakSample) * 1000.0 / sampleRate;
        pointDelaysMs.push_back (delayMs);

        // Si acabamos de medir el Punto 1 con rastreador y no habia centro fijado, podemos usar el retardo medido
        updatePreviewProfile();

        if ((int) left.size() < numPoints)
        {
            say ("Punto " + juce::String ((int) left.size()) + " correcto (retardo L/R: "
                 + juce::String (delayMs, 2) + " ms). Mueve el microfono al siguiente punto.");
            if (resumeTrackingAfterMeasure)
            {
                trackButton.setToggleState (true, juce::dontSendNotification);
                toggleTracking();
            }
        }
        else
        {
            trackButton.setToggleState (false, juce::dontSendNotification);
            say ("Medicion completa (9/9). Revisa la vista previa y pulsa GUARDAR PERFIL.");
        }
    }

    cyber::Profile buildProfile() const
    {
        cyber::Profile p;
        if (left.empty()) return p;
        p.freq = cyber::makeGrid();
        for (size_t i = 0; i < p.freq.size(); ++i)
        {
            double l = 0.0, r = 0.0;
            for (size_t n = 0; n < left.size(); ++n) { l += left[n][i]; r += right[n][i]; }
            const double cal = cyber::interp (micFreq, micDb, p.freq[i]);
            p.left.push_back (10.0 * std::log10 (l / (double) left.size() + 1.0e-20) - cal);
            p.right.push_back (10.0 * std::log10 (r / (double) right.size() + 1.0e-20) - cal);
        }
        // Retardo L/R tomado del Punto 1 (posicion central de escucha)
        if (! pointDelaysMs.empty())
            p.delayLRMs = pointDelaysMs.front();
        cyber::normalise (p);
        return p;
    }

    void updatePreviewProfile()
    {
        previewProfile = buildProfile();
        repaint();
    }

    void saveProfile()
    {
        const int m = mode.load();
        if (m == sweeping || m == countdown) return;
        if ((int) left.size() < minPoints) { say ("Mide al menos 3 puntos (recomendado: 9)."); return; }
        const auto content = juce::String (cyber::writeProfile (buildProfile()));
        chooser = std::make_unique<juce::FileChooser> ("Guardar perfil",
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Mis monitores.cybercal"),
            "*.cybercal");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, content] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                f = f.withFileExtension ("cybercal");
                say (f.replaceWithText (content) ? "Guardado: " + f.getFullPathName() + ". Cargalo en el plugin."
                                                 : juce::String ("No se pudo guardar el archivo."));
            });
    }

    void loadMicCalibration()
    {
        chooser = std::make_unique<juce::FileChooser> ("Calibracion del microfono", juce::File(), "*.txt;*.cal;*.csv");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                juce::StringArray lines;
                f.readLines (lines);
                std::vector<double> freqs, dbs;
                for (const auto& line : lines)
                {
                    if (! juce::CharacterFunctions::isDigit (line.trimStart()[0])) continue;
                    const auto v = cyber::numbersIn (line.toStdString());
                    if (v.size() >= 2 && (freqs.empty() || v[0] > freqs.back()))
                    {
                        freqs.push_back (v[0]);
                        dbs.push_back (v[1]);
                    }
                }
                if (freqs.size() < 8) { say ("Ese archivo no parece una calibracion de microfono."); return; }
                const double ref = cyber::interp (freqs, dbs, 1000.0);
                for (auto& d : dbs) d -= ref;
                micFreq = freqs;
                micDb = dbs;
                updatePreviewProfile();
                say ("Calibracion cargada: " + f.getFileName());
            });
    }

    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c)
            juce::FloatVectorOperations::clear (out[c], numSamples);

        const float* mic = numIn > 0 ? in[juce::jmin (micIndex.load(), numIn - 1)] : nullptr;
        float peak = 0.0f;
        const int m = mode.load();

        for (int i = 0; i < numSamples; ++i)
        {
            const float x = mic != nullptr ? mic[i] : 0.0f;
            peak = juce::jmax (peak, std::abs (x));

            if (m == noise && numOut >= 2)
            {
                const float white1 = random.nextFloat() * 2.0f - 1.0f;
                b0 = 0.99765f * b0 + white1 * 0.0990460f;
                b1 = 0.96300f * b1 + white1 * 0.2965164f;
                b2 = 0.57000f * b2 + white1 * 1.0526913f;
                out[0][i] = out[1][i] = (b0 + b1 + b2 + white1 * 0.1848f) * 0.04f;
            }
            else if (m == tracking && numOut >= 2 && trackWindow > 0)
            {
                const size_t totalWin = trackWindow * 2;
                const size_t ch = trackPos < trackWindow ? 0 : 1;
                const size_t t = trackPos % trackWindow;
                if (t < trackChirp.size())
                    out[ch][i] = trackChirp[t];
                if (ch == 0) trackWorkL[t] = x;
                else         trackWorkR[t] = x;

                if (++trackPos >= totalWin)
                {
                    trackPos = 0;
                    const juce::ScopedTryLock tl (trackBufLock);
                    if (tl.isLocked())
                    {
                        std::copy (trackWorkL.begin(), trackWorkL.end(), trackReadyL.begin());
                        std::copy (trackWorkR.begin(), trackWorkR.end(), trackReadyR.begin());
                        trackReady = true;
                    }
                }
            }
            else if (m == countdown && numOut >= 2)
            {
                const size_t srInt = (size_t) juce::jmax (1.0, sampleRate);
                const size_t secIdx = countdownPos / srInt;
                const size_t inSec = countdownPos % srInt;
                const int secLeft = juce::jmax (1, countdownSecs - (int) secIdx);
                countdownDisplaySec = secLeft;

                // Pitido suave de 75 ms al inicio de cada segundo
                const size_t beepLen = (size_t) (sampleRate * 0.075);
                if (inSec < beepLen)
                {
                    const double freq = (secLeft == 1) ? 1320.0 : 880.0;
                    const double env = std::sin (cyber::pi * (double) inSec / (double) beepLen);
                    const float s = (float) (std::sin (2.0 * cyber::pi * freq * (double) inSec / sampleRate) * env * 0.08);
                    out[0][i] = out[1][i] = s;
                }

                if (++countdownPos >= countdownTotalSamples)
                {
                    position = 0;
                    mode = sweeping;
                }
            }
            else if (m == sweeping && position < record.size() && numOut >= 2)
            {
                const size_t channel = position / segment, t = position % segment;
                if (t >= lead && t - lead < sweep.size())
                    out[channel][i] = sweep[t - lead];
                record[position++] = x;
                if (std::abs (x) > 0.98f) clipped = true;
                if (position == record.size()) mode = finished;
            }
        }
        level = juce::jmax (peak, level.load() * 0.92f);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override
    {
        int expected = sweeping;
        mode.compare_exchange_strong (expected, aborted);
        expected = countdown;
        mode.compare_exchange_strong (expected, idle);
    }

    void timerCallback() override
    {
        const int m = mode.load();
        if (m == tracking && trackReady.exchange (false))
            processTrackingFrame();
        if (m == sweeping && ! sweepingNoticeShown)
        {
            sweepingNoticeShown = true;
            say ("Midiendo... no te muevas ni hagas ruido. Suena primero el izquierdo y luego el derecho.");
        }
        else if (m != sweeping)
        {
            sweepingNoticeShown = false;
        }
        if (m == finished) finishMeasurement();
        if (m == aborted) { mode = idle; say ("Cambio el dispositivo de audio. Repite el punto."); }
        repaint();
    }

    juce::AudioDeviceManager devices;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> selector;
    juce::ComboBox micChannel;
    juce::TextButton trackButton { "RASTREAR MICRO" }, setCenterButton { "FIJAR CENTRO" }, autoMeasureButton { "AUTO-MEDIR" };
    juce::TextButton noiseButton { "PROBAR NIVEL" }, calButton { "CAL. MICROFONO" }, measureButton { "MEDIR PUNTO" },
                     undoButton { "BORRAR ULTIMO" }, saveButton { "GUARDAR PERFIL" }, resetButton { "REINICIAR" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String status;

    std::atomic<int> mode { idle }, micIndex { 0 }, countdownDisplaySec { countdownSecs };
    std::atomic<float> level { 0.0f };
    std::atomic<bool> clipped { false }, trackReady { false };
    std::vector<float> sweep, record;
    size_t position = 0, segment = 1, lead = 0;
    size_t countdownTotalSamples = 0, countdownPos = 0;
    double sampleRate = 48000.0;
    juce::Random random;
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;
    bool sweepingNoticeShown = false;
    bool resumeTrackingAfterMeasure = false;

    // Estado del rastreador acustico
    std::vector<float> trackChirp, trackWorkL, trackWorkR, trackReadyL, trackReadyR;
    juce::CriticalSection trackBufLock;
    size_t trackWindow = 0, trackPos = 0;
    bool micSignalOk = false, hasCenterRef = false, micInTargetZone = false;
    double lastDelayL = 0.0, lastDelayR = 0.0, refDelayL = 0.0, refDelayR = 0.0, liveDelayLRMs = 0.0;
    float micNormX = 0.0f, micNormY = 0.0f;
    int inZoneTicks = 0;

    std::vector<std::vector<double>> left, right;
    std::vector<double> pointDelaysMs;
    std::vector<double> micFreq, micDb;
    cyber::Profile previewProfile;
};

class MeasureApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Cyber Room Pro Measure"; }
    const juce::String getApplicationVersion() override { return "2.0.0"; }
    void initialise (const juce::String&) override { window = std::make_unique<Window>(); }
    void shutdown() override { window = nullptr; }

private:
    struct Window : public juce::DocumentWindow
    {
        Window() : DocumentWindow ("Cyber Room Pro Measure", juce::Colour (0xff121119), DocumentWindow::closeButton
                                                                                    | DocumentWindow::minimiseButton)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MeasureComponent(), true);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (MeasureApplication)
