// OGV Pitch Shifter — X/Y-pad met spectrogram erachter.
//   verticaal   = Pitch
//   horizontaal = Formant (Voice) of Duration (Music)
//   linksklik   = punt glijdt soepel naar de muis
//   rechtsklik  = punt springt direct
//   dubbelklik  = terug naar het midden
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"
#include "Theme.h"

class XYPad : public juce::Component, private juce::Timer
{
public:
    explicit XYPad (OGVPitchShifterProcessor& p) : proc (p)
    {
        yParam = proc.apvts.getParameter (pid::pitch);
        xParam = proc.apvts.getParameter (pid::formant);
        specOn = proc.apvts.getRawParameterValue (pid::specOn);
        specSpeed = proc.apvts.getRawParameterValue (pid::specSpeed);
        specMono = proc.apvts.getRawParameterValue (pid::specMono);
        window.resize (FFT_N);
        for (int i = 0; i < FFT_N; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / FFT_N);
        history.assign (FFT_N, 0.0f);
        fftData.assign (FFT_N * 2, 0.0f);
        incoming.resize (1 << 15);
        image = juce::Image (juce::Image::RGB, IMG_W, IMG_H, true);
        image.clear (image.getBounds(), kleur::rij);
        setRepaintsOnMouseActivity (true);
        startTimerHz (60);
    }

    ~XYPad() override { endGestures(); }

    // Music-tab = Duration, Voice-tab = Formant
    void setXParameter (const juce::String& id, const juce::String& caption)
    {
        auto* p = proc.apvts.getParameter (id);
        if (p == xParam) return;
        endGestures();
        xParam = p;
        xCaption = caption;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto r = getLocalBounds().toFloat();
        g.setColour (kleur::rij);
        g.fillRoundedRectangle (r, 8.0f);

        {
            Graphics::ScopedSaveState s (g);
            Path clip; clip.addRoundedRectangle (r.reduced (1.0f), 8.0f);
            g.reduceClipRegion (clip);
            if (specOn->load() > 0.5f)
            {
                g.setOpacity (0.85f);
                g.drawImage (image, r, RectanglePlacement::stretchToFit);
                g.setOpacity (1.0f);
                g.setColour (kleur::rij.withAlpha (0.25f));
                g.fillRect (r);
            }

            // raster: elke halve toon een lijntje, dikker bij 0 en +-12
            for (int st = -12; st <= 12; ++st)
            {
                const float y = yFor ((float) st);
                g.setColour (st == 0 ? kleur::tekstZacht.withAlpha (0.55f)
                                     : (st % 12 == 0 ? kleur::lijnC.brighter (0.2f) : kleur::lijn.withAlpha (0.7f)));
                g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
            }
            for (int i = 1; i < 8; ++i)
            {
                const float x = r.getX() + r.getWidth() * (float) i / 8.0f;
                g.setColour (i == 4 ? kleur::lijnC.brighter (0.2f) : kleur::lijn.withAlpha (0.6f));
                g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
            }
        }

        g.setColour (kleur::tekstZacht);
        g.setFont (Font (FontOptions (11.0f)));
        g.drawText ("+12", Rectangle<float> (r.getX() + 6, r.getY() + 4, 40, 14), Justification::left);
        g.drawText ("0", Rectangle<float> (r.getX() + 6, yFor (0) - 15, 40, 14), Justification::left);
        g.drawText ("-12", Rectangle<float> (r.getX() + 6, r.getBottom() - 18, 40, 14), Justification::left);
        g.drawText ("PITCH", Rectangle<float> (r.getRight() - 70, r.getY() + 4, 64, 14), Justification::right);
        g.drawText (xCaption.toUpperCase() + "  ->", Rectangle<float> (r.getRight() - 160, r.getBottom() - 18, 154, 14), Justification::right);

        // doel (tijdens glijden)
        if (gliding)
        {
            const auto t = pointFor (target);
            g.setColour (kleur::amber.withAlpha (0.8f));
            g.drawEllipse (Rectangle<float> (16, 16).withCentre (t), 1.5f);
        }

        // het punt
        const auto pt = pointFor (current());
        g.setColour (kleur::mint.withAlpha (0.18f));
        g.fillEllipse (Rectangle<float> (38, 38).withCentre (pt));
        g.setColour (kleur::mint.withAlpha (0.35f));
        g.drawHorizontalLine ((int) pt.y, r.getX(), r.getRight());
        g.drawVerticalLine ((int) pt.x, r.getY(), r.getBottom());
        g.setColour (kleur::mint);
        g.fillEllipse (Rectangle<float> (14, 14).withCentre (pt));
        g.setColour (kleur::achtergrond);
        g.fillEllipse (Rectangle<float> (5, 5).withCentre (pt));

        g.setColour (kleur::tekst);
        g.setFont (Font (FontOptions (12.0f, Font::bold)));
        const auto txt = yParam->getCurrentValueAsText() + "   " + xParam->getCurrentValueAsText();
        auto box = Rectangle<float> (pt.x + 12, pt.y - 24, 150, 16);
        if (box.getRight() > r.getRight() - 4) box.setX (pt.x - 162);
        if (box.getY() < r.getY() + 2) box.setY (pt.y + 8);
        g.drawText (txt, box, box.getX() < pt.x ? Justification::right : Justification::left);

        g.setColour (kleur::lijnC);
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        beginGestures();
        target = normFor (e.position);
        if (e.mods.isPopupMenu()) { gliding = false; setNorm (target); }  // rechtsklik: springen
        else gliding = true;                                             // linksklik: glijden
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        target = normFor (e.position);
        if (! gliding) setNorm (target);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! gliding) endGestures();
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        beginGestures();
        gliding = true;
        target = { xParam->getDefaultValue(), yParam->getDefaultValue() };
    }

private:
    static constexpr int FFT_ORDER = 11, FFT_N = 1 << FFT_ORDER;
    static constexpr int IMG_W = 360, IMG_H = 220;

    OGVPitchShifterProcessor& proc;
    juce::RangedAudioParameter* yParam = nullptr;
    juce::RangedAudioParameter* xParam = nullptr;
    juce::String xCaption { "Formant" };
    std::atomic<float> *specOn, *specSpeed, *specMono;

    bool gliding = false, inGesture = false;
    juce::Point<float> target;        // genormaliseerd (x, y) 0..1

    juce::dsp::FFT fft { FFT_ORDER };
    std::vector<float> window, history, fftData, incoming;
    int sinceColumn = 0, histPos = 0;
    juce::Image image;

    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (2.0f); }

    juce::Point<float> current() const { return { xParam->getValue(), yParam->getValue() }; }

    float yFor (float semis) const
    {
        const float n = yParam->convertTo0to1 (semis);
        return area().getBottom() - n * area().getHeight();
    }

    juce::Point<float> pointFor (juce::Point<float> n) const
    {
        const auto a = area();
        return { a.getX() + n.x * a.getWidth(), a.getBottom() - n.y * a.getHeight() };
    }

    juce::Point<float> normFor (juce::Point<float> pos) const
    {
        const auto a = area();
        return { juce::jlimit (0.0f, 1.0f, (pos.x - a.getX()) / a.getWidth()),
                 juce::jlimit (0.0f, 1.0f, (a.getBottom() - pos.y) / a.getHeight()) };
    }

    void beginGestures()
    {
        if (inGesture) return;
        inGesture = true;
        xParam->beginChangeGesture();
        yParam->beginChangeGesture();
    }

    void endGestures()
    {
        if (! inGesture) return;
        inGesture = false;
        xParam->endChangeGesture();
        yParam->endChangeGesture();
    }

    void setNorm (juce::Point<float> n)
    {
        xParam->setValueNotifyingHost (n.x);
        yParam->setValueNotifyingHost (n.y);
    }

    void timerCallback() override
    {
        if (gliding)
        {
            auto cur = current();
            auto next = cur + (target - cur) * 0.16f;
            if (next.getDistanceFrom (target) < 0.002f)
            {
                next = target;
                if (! isMouseButtonDown()) { gliding = false; setNorm (next); endGestures(); }
            }
            setNorm (next);
        }
        updateSpectrogram();
        repaint();
    }

    // ---- spectrogram ----
    void updateSpectrogram()
    {
        const int got = proc.readSpectrum (incoming.data(), (int) incoming.size());
        if (specOn->load() < 0.5f || got == 0) return;

        static const int hops[] = { 2048, 1024, 512 };
        const int hop = hops[juce::jlimit (0, 2, juce::roundToInt (specSpeed->load()))];
        const double sr = proc.getCurrentSampleRate();

        for (int i = 0; i < got; ++i)
        {
            history[(size_t) histPos] = incoming[(size_t) i];
            histPos = (histPos + 1) & (FFT_N - 1);
            if (++sinceColumn >= hop)
            {
                sinceColumn = 0;
                addColumn (sr);
            }
        }
    }

    void addColumn (double sr)
    {
        using namespace juce;
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < FFT_N; ++i)
            fftData[(size_t) i] = history[(size_t) ((histPos + i) & (FFT_N - 1))] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        image.moveImageSection (0, 0, 1, 0, IMG_W - 1, IMG_H);
        const bool mono = specMono->load() > 0.5f;
        const float norm = 2.0f / (float) FFT_N;
        for (int y = 0; y < IMG_H; ++y)
        {
            // 20 Hz onder, 20 kHz boven (logaritmisch)
            const double f = 20.0 * std::pow (1000.0, (double) (IMG_H - 1 - y) / (IMG_H - 1));
            const double bin = f / sr * FFT_N;
            const int b0 = jlimit (0, FFT_N / 2 - 1, (int) bin);
            const float frac = (float) (bin - b0);
            const float m = (fftData[(size_t) b0] + frac * (fftData[(size_t) b0 + 1] - fftData[(size_t) b0])) * norm;
            const float db = Decibels::gainToDecibels (m, -120.0f);
            const float v = jlimit (0.0f, 1.0f, (db + 96.0f) / 84.0f);
            image.setPixelAt (IMG_W - 1, y, colourFor (v, mono));
        }
    }

    static juce::Colour colourFor (float v, bool mono)
    {
        if (mono) return kleur::rij.interpolatedWith (juce::Colours::white, v * v);
        if (v < 0.35f) return kleur::rij.interpolatedWith (juce::Colour (0xff1b2a4a), v / 0.35f);
        if (v < 0.65f) return juce::Colour (0xff1b2a4a).interpolatedWith (kleur::mint.darker (0.3f), (v - 0.35f) / 0.3f);
        if (v < 0.85f) return kleur::mint.darker (0.3f).interpolatedWith (kleur::amber, (v - 0.65f) / 0.2f);
        return kleur::amber.interpolatedWith (juce::Colours::white, (v - 0.85f) / 0.15f);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (XYPad)
};
