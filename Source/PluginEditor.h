// OGV Pitch Shifter — scherm. Indeling zoals FL Studio's Pitch Shifter:
// links de tabs Voice / Music, in het midden de X/Y-pad, rechts de knoppen
// van de gekozen engine, onderin Delay + Mix.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "XYPad.h"

// Pitch-schuif die per halve toon "pauzeert" tijdens slepen (zoals in FL);
// de X/Y-pad kan wel vloeiende waarden zetten.
class SnapSlider : public juce::Slider
{
public:
    double snapValue (double v, DragMode mode) override
    {
        return mode == notDragging ? v : std::round (v);
    }
};

inline void styleTextBox (juce::Slider& s)
{
    s.setColour (juce::Slider::textBoxOutlineColourId, kleur::lijn);
    s.setColour (juce::Slider::textBoxBackgroundColourId, kleur::rij);
    s.setColour (juce::Slider::textBoxTextColourId, kleur::tekstZacht);
}

class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& name)
        : title (name)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        styleTextBox (slider);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (kleur::tekstZacht);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (title.toUpperCase(), getLocalBounds().removeFromTop (14), juce::Justification::centred);
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (14)); }

    juce::Slider slider;

private:
    juce::String title;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class Choice : public juce::Component
{
public:
    Choice (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& name)
        : title (name)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (s.getParameter (id)))
            box.addItemList (p->choices, 1);
        addAndMakeVisible (box);
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, box);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (kleur::tekstZacht);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (title.toUpperCase(), getLocalBounds().removeFromTop (14), juce::Justification::left);
    }

    void resized() override { box.setBounds (getLocalBounds().withTrimmedTop (15).withHeight (24)); }

    juce::ComboBox box;

private:
    juce::String title;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class OGVPitchShifterEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit OGVPitchShifterEditor (OGVPitchShifterProcessor&);
    ~OGVPitchShifterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setEngine (int index);
    void refreshPresetBox();

    OGVPitchShifterProcessor& proc;
    OGVShifterLook look;
    juce::TooltipWindow tips { this, 600 };

    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;

    // kop
    juce::ComboBox presetBox;
    juce::TextButton prevBtn { "<" }, nextBtn { ">" };
    juce::String noteText { "--" };

    // tabs
    juce::TextButton voiceTab { "VOICE" }, musicTab { "MUSIC" };

    // X/Y-pad + spectrogram-opties
    XYPad pad;
    juce::TextButton specBtn { "SPECTRUM" }, monoBtn { "MONO" };
    juce::ComboBox speedBox;
    std::unique_ptr<ButtonAtt> specAtt, monoAtt;
    std::unique_ptr<ComboAtt> speedAtt;

    // pitch (gedeeld door beide engines)
    SnapSlider pitchSlider;
    std::unique_ptr<SliderAtt> pitchAtt;

    // Voice
    Knob formant, formantCorr;
    Choice pitchMode, absOctave, detector, analysis;

    // Music
    Knob duration, density, jitter, rand;

    // Delay + Mix
    Knob delay, feedback, mix;
    Choice delayBeats, delayMode;
    juce::TextButton syncBtn { "T" };
    std::unique_ptr<ButtonAtt> syncAtt;

    int shownEngine = -1;
    int shownProgram = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OGVPitchShifterEditor)
};
