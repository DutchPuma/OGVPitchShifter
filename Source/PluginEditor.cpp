#include "PluginEditor.h"

namespace
{
    constexpr int W = 900, H = 580;
}

OGVPitchShifterEditor::OGVPitchShifterEditor (OGVPitchShifterProcessor& p)
    : AudioProcessorEditor (p), proc (p), pad (p),
      formant     (p.apvts, pid::formant, "Formant"),
      formantCorr (p.apvts, pid::formantCorr, "Formant Corr."),
      pitchMode   (p.apvts, pid::pitchMode, "Pitch mode"),
      absOctave   (p.apvts, pid::absOctave, "Note"),
      detector    (p.apvts, pid::detector, "Pitch detector"),
      analysis    (p.apvts, pid::analysis, "Analysis channel"),
      duration    (p.apvts, pid::duration, "Duration"),
      density     (p.apvts, pid::density, "Density"),
      jitter      (p.apvts, pid::jitter, "Jitter"),
      rand        (p.apvts, pid::rand, "Rand"),
      delay       (p.apvts, pid::delay, "Delay"),
      feedback    (p.apvts, pid::feedback, "Feedback"),
      mix         (p.apvts, pid::mix, "Mix"),
      delayBeats  (p.apvts, pid::delayBeats, "Delay"),
      delayMode   (p.apvts, pid::delayMode, "Mode")
{
    setLookAndFeel (&look);

    // --- presets ---
    addAndMakeVisible (presetBox);
    addAndMakeVisible (prevBtn);
    addAndMakeVisible (nextBtn);
    refreshPresetBox();
    presetBox.onChange = [this] {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0 && idx != proc.getCurrentProgram()) proc.setCurrentProgram (idx);
        shownProgram = idx;
    };
    auto step = [this] (int d) {
        const int n = proc.getNumPrograms();
        proc.setCurrentProgram ((proc.getCurrentProgram() + d + n) % n);
    };
    prevBtn.onClick = [step] { step (-1); };
    nextBtn.onClick = [step] { step (1); };

    // --- tabs ---
    for (auto* b : { &voiceTab, &musicTab })
    {
        b->setClickingTogglesState (false);
        addAndMakeVisible (*b);
    }
    voiceTab.onClick = [this] { setEngine (0); };
    musicTab.onClick = [this] { setEngine (1); };
    voiceTab.setTooltip ("Voor stemmen en monofoon materiaal met een duidelijke toonhoogte");
    musicTab.setTooltip ("Granular engine voor akkoorden, beats en hele mixen");

    // --- pad ---
    addAndMakeVisible (pad);
    specBtn.setClickingTogglesState (true);
    monoBtn.setClickingTogglesState (true);
    addAndMakeVisible (specBtn);
    addAndMakeVisible (monoBtn);
    speedBox.addItemList ({ "Slow", "Medium", "Fast" }, 1);
    addAndMakeVisible (speedBox);
    specAtt  = std::make_unique<ButtonAtt> (proc.apvts, pid::specOn, specBtn);
    monoAtt  = std::make_unique<ButtonAtt> (proc.apvts, pid::specMono, monoBtn);
    speedAtt = std::make_unique<ComboAtt> (proc.apvts, pid::specSpeed, speedBox);

    // --- pitch ---
    pitchSlider.setSliderStyle (juce::Slider::LinearVertical);
    pitchSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
    styleTextBox (pitchSlider);
    addAndMakeVisible (pitchSlider);
    pitchAtt = std::make_unique<SliderAtt> (proc.apvts, pid::pitch, pitchSlider);
    pitchSlider.setDoubleClickReturnValue (true, 0.0);

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &formant, &formantCorr, &pitchMode, &absOctave, &detector, &analysis,
             &duration, &density, &jitter, &rand,
             &delay, &feedback, &mix, &delayBeats, &delayMode })
        addAndMakeVisible (c);

    formant.slider.setDoubleClickReturnValue (true, 0.0);
    formantCorr.slider.setTooltip ("0% = formanten blijven staan (natuurlijk), 100% = formanten schuiven mee met de pitch");
    detector.box.setTooltip ("Fast: 28 ms, goed voor live harmonieen. Accurate: 56 ms, beter onder ~100 Hz");
    pitchMode.box.setTooltip ("Relative: houdt de melodie. Absolute: zet alles op C (robotstem), Pitch schuift die noot");
    delayMode.box.setTooltip ("Post: eerst delay, dan shift. Pre: eerst shift, dan delay (elke echo verder geshift). No shift: gewone delay");
    density.slider.setTooltip ("1 = geen overlap (tremolo), 2 = 50%, 3 = 66% ...");

    syncBtn.setClickingTogglesState (true);
    syncBtn.setTooltip ("Tempo sync: delay in tellen");
    addAndMakeVisible (syncBtn);
    syncAtt = std::make_unique<ButtonAtt> (proc.apvts, pid::tempoSync, syncBtn);

    setSize (W, H);
    timerCallback();
    startTimerHz (20);
}

OGVPitchShifterEditor::~OGVPitchShifterEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void OGVPitchShifterEditor::refreshPresetBox()
{
    presetBox.clear (juce::dontSendNotification);
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
}

void OGVPitchShifterEditor::setEngine (int index)
{
    if (auto* p = proc.apvts.getParameter (pid::engine))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
        p->endChangeGesture();
    }
}

void OGVPitchShifterEditor::timerCallback()
{
    const int eng = proc.isVoiceEngine() ? 0 : 1;
    if (eng != shownEngine)
    {
        shownEngine = eng;
        const bool v = eng == 0;
        voiceTab.setToggleState (v, juce::dontSendNotification);
        musicTab.setToggleState (! v, juce::dontSendNotification);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &formant, &formantCorr, &pitchMode, &absOctave, &detector, &analysis })
            c->setVisible (v);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &duration, &density, &jitter, &rand })
            c->setVisible (! v);
        if (v) pad.setXParameter (pid::formant, "Formant");
        else   pad.setXParameter (pid::duration, "Duration");
        repaint();
    }

    const bool absolute = proc.apvts.getRawParameterValue (pid::pitchMode)->load() > 0.5f;
    absOctave.setEnabled (absolute);
    absOctave.setAlpha (absolute ? 1.0f : 0.4f);

    const bool sync = proc.apvts.getRawParameterValue (pid::tempoSync)->load() > 0.5f;
    delay.setVisible (! sync);
    delayBeats.setVisible (sync);

    if (proc.getCurrentProgram() != shownProgram)
    {
        shownProgram = proc.getCurrentProgram();
        presetBox.setSelectedId (shownProgram + 1, juce::dontSendNotification);
    }

    // gemeten toon (alleen Voice)
    juce::String txt = "--";
    if (eng == 0)
    {
        const float hz = proc.getDetectedHz();
        if (hz > 20.0f)
        {
            const float midi = 69.0f + 12.0f * std::log2 (hz / 440.0f);
            const int m = juce::roundToInt (midi);
            const int cents = juce::roundToInt ((midi - (float) m) * 100.0f);
            txt = nootNaam (m) + "  " + (cents >= 0 ? "+" : "") + juce::String (cents) + "c";
        }
    }
    if (txt != noteText)
    {
        noteText = txt;
        repaint (juce::Rectangle<int> (W - 200, 0, 200, 60));
    }
}

void OGVPitchShifterEditor::paint (juce::Graphics& g)
{
    using namespace juce;
    g.fillAll (kleur::achtergrond);

    // kop
    auto head = getLocalBounds().removeFromTop (56).toFloat();
    g.setColour (kleur::paneel);
    g.fillRect (head);
    g.setColour (kleur::lijn);
    g.drawHorizontalLine (56, 0.0f, (float) W);

    g.setFont (Font (FontOptions (24.0f, Font::bold)));
    g.setColour (kleur::mint);
    g.drawText ("OGV", 20, 12, 64, 32, Justification::left);
    g.setColour (kleur::tekst);
    g.setFont (Font (FontOptions (17.0f, Font::bold)));
    g.drawText ("PITCH SHIFTER", 78, 12, 200, 32, Justification::left);

    // gemeten toon
    auto noteBox = Rectangle<float> ((float) W - 180, 12, 160, 32);
    g.setColour (kleur::rij);
    g.fillRoundedRectangle (noteBox, 6.0f);
    g.setColour (kleur::lijnC);
    g.drawRoundedRectangle (noteBox, 6.0f, 1.0f);
    g.setColour (kleur::tekstZacht);
    g.setFont (Font (FontOptions (10.0f, Font::bold)));
    g.drawText ("INPUT", noteBox.withTrimmedLeft (10), Justification::centredLeft);
    g.setColour (shownEngine == 0 ? kleur::amber : kleur::tekstZacht);
    g.setFont (Font (FontOptions (16.0f, Font::bold)));
    g.drawText (noteText, noteBox.withTrimmedRight (12), Justification::centredRight);

    // panelen
    auto panel = [&] (Rectangle<int> r, const String& title) {
        g.setColour (kleur::paneel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (kleur::lijn);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f);
        if (title.isNotEmpty())
        {
            g.setColour (kleur::mint);
            g.setFont (Font (FontOptions (11.0f, Font::bold)));
            g.drawText (title, r.getX() + 14, r.getY() + 8, 200, 14, Justification::left);
        }
    };
    panel ({ 16, 72, 104, 372 }, {});
    panel ({ 616, 72, 268, 372 }, shownEngine == 0 ? "VOICE" : "MUSIC");
    panel ({ 16, 456, 656, 108 }, "DELAY");
    panel ({ 684, 456, 200, 108 }, "OUTPUT");

    g.setColour (kleur::tekstZacht);
    g.setFont (Font (FontOptions (11.0f, Font::bold)));
    g.drawText ("PITCH", 628, 96, 60, 14, Justification::centred);

    // kleine uitleg onder de tabs
    g.setFont (Font (FontOptions (11.0f)));
    g.drawFittedText (shownEngine == 0 ? "Stem /\nmonofoon" : "Akkoorden /\npolyfoon",
                      24, 220, 88, 40, Justification::centred, 3);
    g.setColour (kleur::tekstZacht.withAlpha (0.6f));
    g.drawFittedText ("Links klik:\nglijden\n\nRechts klik:\nspringen\n\nDubbelklik:\nreset",
                      24, 300, 88, 130, Justification::centred, 10);
}

void OGVPitchShifterEditor::resized()
{
    using R = juce::Rectangle<int>;

    // kop
    prevBtn.setBounds (300, 14, 28, 28);
    presetBox.setBounds (332, 14, 230, 28);
    nextBtn.setBounds (566, 14, 28, 28);

    // tabs
    voiceTab.setBounds (26, 84, 84, 56);
    musicTab.setBounds (26, 148, 84, 56);

    // pad
    pad.setBounds (132, 72, 472, 334);
    specBtn.setBounds (132, 414, 96, 26);
    speedBox.setBounds (234, 414, 100, 26);
    monoBtn.setBounds (340, 414, 70, 26);

    // rechterpaneel: pitch-schuif + engine-knoppen
    pitchSlider.setBounds (628, 112, 60, 320);

    const R right (700, 92, 176, 344);
    // Voice
    formant.setBounds     (right.getX(),       right.getY(),       86, 100);
    formantCorr.setBounds (right.getX() + 90,  right.getY(),       86, 100);
    pitchMode.setBounds   (right.getX(),       right.getY() + 112, 84, 42);
    absOctave.setBounds   (right.getX() + 92,  right.getY() + 112, 84, 42);
    detector.setBounds    (right.getX(),       right.getY() + 170, 176, 42);
    analysis.setBounds    (right.getX(),       right.getY() + 228, 176, 42);
    // Music
    duration.setBounds (right.getX(),      right.getY(),       86, 100);
    density.setBounds  (right.getX() + 90, right.getY(),       86, 100);
    jitter.setBounds   (right.getX(),      right.getY() + 120, 86, 100);
    rand.setBounds     (right.getX() + 90, right.getY() + 120, 86, 100);

    // delay
    delay.setBounds      (40, 472, 100, 88);
    delayBeats.setBounds (36, 500, 120, 42);
    syncBtn.setBounds    (164, 512, 30, 26);
    delayMode.setBounds  (214, 498, 140, 42);
    feedback.setBounds   (380, 472, 100, 88);

    // output
    mix.setBounds (734, 472, 100, 88);
}
