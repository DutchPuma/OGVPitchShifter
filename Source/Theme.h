// OGV Pitch Shifter — kleuren en look. Zelfde OGV-familie als OGV Pitch:
// diep nachtblauw, mint en amber.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace kleur
{
    const juce::Colour achtergrond { 0xff0b0f14 };
    const juce::Colour paneel      { 0xff121821 };
    const juce::Colour paneelLicht { 0xff1a2230 };
    const juce::Colour rij         { 0xff0f141b };
    const juce::Colour lijn        { 0xff1e2733 };
    const juce::Colour lijnC       { 0xff2c3848 };
    const juce::Colour tekst       { 0xffe8eef5 };
    const juce::Colour tekstZacht  { 0xff8695a8 };
    const juce::Colour mint        { 0xff3df2c4 };
    const juce::Colour amber       { 0xffffb547 };
    const juce::Colour koraal      { 0xffff7a45 };
}

// Noot-namen zoals in FL Studio: MIDI 60 = C5.
inline juce::String nootNaam (int midi)
{
    static const char* namen[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (namen[((midi % 12) + 12) % 12]) + juce::String (midi / 12);
}

class OGVShifterLook : public juce::LookAndFeel_V4
{
public:
    OGVShifterLook()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, kleur::achtergrond);
        setColour (TextButton::buttonColourId, kleur::paneelLicht);
        setColour (TextButton::buttonOnColourId, kleur::mint);
        setColour (TextButton::textColourOffId, kleur::tekst);
        setColour (TextButton::textColourOnId, kleur::achtergrond);
        setColour (ComboBox::backgroundColourId, kleur::paneelLicht);
        setColour (ComboBox::textColourId, kleur::tekst);
        setColour (ComboBox::outlineColourId, kleur::lijn);
        setColour (ComboBox::arrowColourId, kleur::mint);
        setColour (PopupMenu::backgroundColourId, kleur::paneel);
        setColour (PopupMenu::textColourId, kleur::tekst);
        setColour (PopupMenu::highlightedBackgroundColourId, kleur::mint.withAlpha (0.25f));
        setColour (PopupMenu::highlightedTextColourId, kleur::tekst);
        setColour (Label::textColourId, kleur::tekst);
        setColour (Slider::thumbColourId, kleur::mint);
        setColour (Slider::trackColourId, kleur::mint.withAlpha (0.6f));
        setColour (Slider::backgroundColourId, kleur::paneelLicht);
        setColour (Slider::rotarySliderFillColourId, kleur::mint);
        setColour (Slider::rotarySliderOutlineColourId, kleur::lijnC);
        setColour (Slider::textBoxTextColourId, kleur::tekst);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, kleur::mint.withAlpha (0.3f));
        setColour (TextEditor::backgroundColourId, kleur::paneelLicht);
        setColour (TextEditor::textColourId, kleur::tekst);
        setColour (TextEditor::focusedOutlineColourId, kleur::mint);
        setColour (ToggleButton::textColourId, kleur::tekst);
        setColour (ToggleButton::tickColourId, kleur::mint);
        setColour (TooltipWindow::backgroundColourId, kleur::paneel);
        setColour (TooltipWindow::textColourId, kleur::tekst);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        using namespace juce;
        auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
        const float size = jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (size, size);
        const auto c = r.getCentre();
        const float radius = size * 0.5f;
        const float track = jmax (3.0f, radius * 0.16f);
        const float angle = startAngle + pos * (endAngle - startAngle);

        // bipolair (pitch/formant): vanaf het midden tekenen
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;

        Path bg;
        bg.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
        g.setColour (kleur::lijnC);
        g.strokePath (bg, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));

        Path val;
        val.addCentredArc (c.x, c.y, radius - track, radius - track, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (s.isEnabled() ? kleur::mint : kleur::tekstZacht);
        g.strokePath (val, PathStrokeType (track, PathStrokeType::curved, PathStrokeType::rounded));

        const float inner = radius - track * 2.2f;
        g.setColour (kleur::paneelLicht);
        g.fillEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c));
        g.setColour (kleur::lijn.brighter (0.3f));
        g.drawEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c), 1.0f);

        const Point<float> tip (c.x + std::sin (angle) * inner * 0.8f, c.y - std::cos (angle) * inner * 0.8f);
        g.setColour (kleur::tekst);
        g.drawLine (Line<float> (c.getPointOnCircumference (inner * 0.2f, angle), tip), 2.2f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                           float, float, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        using namespace juce;
        if (style != Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, sliderPos, 0, 0, style, s);
            return;
        }
        auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float cx = r.getCentreX();
        auto trackR = Rectangle<float> (cx - 3.0f, r.getY(), 6.0f, r.getHeight());
        g.setColour (kleur::lijnC);
        g.fillRoundedRectangle (trackR, 3.0f);

        // streepjes per halve toon, lange streep bij 0 en +-12
        const double range = s.getMaximum() - s.getMinimum();
        for (int st = (int) s.getMinimum(); st <= (int) s.getMaximum(); ++st)
        {
            const float yy = r.getBottom() - (float) ((st - s.getMinimum()) / range) * r.getHeight();
            const bool big = st % 12 == 0;
            g.setColour (big ? kleur::tekstZacht : kleur::lijnC);
            g.drawHorizontalLine ((int) yy, cx - (big ? 16.0f : 10.0f), cx - 6.0f);
            g.drawHorizontalLine ((int) yy, cx + 6.0f, cx + (big ? 16.0f : 10.0f));
        }

        const float zeroY = r.getBottom() - (float) ((0.0 - s.getMinimum()) / range) * r.getHeight();
        g.setColour (kleur::mint);
        g.fillRoundedRectangle (Rectangle<float> (cx - 3.0f, jmin (zeroY, sliderPos), 6.0f, std::abs (zeroY - sliderPos)), 3.0f);

        auto thumb = Rectangle<float> (26.0f, 12.0f).withCentre ({ cx, sliderPos });
        g.setColour (kleur::tekst);
        g.fillRoundedRectangle (thumb, 4.0f);
        g.setColour (kleur::mint);
        g.drawHorizontalLine ((int) sliderPos, thumb.getX() + 5, thumb.getRight() - 5);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                               bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.getToggleState() ? findColour (juce::TextButton::buttonOnColourId) : bg;
        if (down)      c = c.brighter (0.15f);
        else if (over) c = c.brighter (0.07f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (kleur::lijn.brighter (0.2f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    {
        return juce::Font (juce::FontOptions (juce::jmin (14.0f, h * 0.5f), juce::Font::bold));
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (juce::Font (juce::FontOptions (12.0f)));
        l->setColour (juce::Label::textColourId, kleur::tekstZacht);
        l->setColour (juce::Label::backgroundColourId, kleur::rij);
        l->setColour (juce::Label::outlineColourId, kleur::lijn);
        l->setColour (juce::Label::outlineWhenEditingColourId, kleur::mint);
        return l;
    }
};
