#pragma once
// DUBHANSOUND house look (shared with PhiDuck): near-black field, framed panels, gold accents.

#include <JuceHeader.h>

namespace studio
{
inline const juce::Colour bg (0xff0e0d0b);
inline const juce::Colour panel (0xff17150f);
inline const juce::Colour line (0xff2c281d);
inline const juce::Colour gold (0xffd4af37);
inline const juce::Colour goldDim (0xff6e5c22);
inline const juce::Colour cream (0xffece3c8);
inline const juce::Colour muted (0xff8c846d);
inline const juce::Colour live (0xfff2e6b8);
inline const juce::Colour warn (0xffe08a4a);
inline const juce::Colour rec (0xffd0503c);

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, cream);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, goldDim);
        setColour (juce::PopupMenu::highlightedTextColourId, live);
        setColour (juce::ComboBox::textColourId, cream);
        setColour (juce::ComboBox::backgroundColourId, bg);
        setColour (juce::ComboBox::outlineColourId, goldDim);
        setColour (juce::TooltipWindow::backgroundColourId, panel);
        setColour (juce::TooltipWindow::textColourId, cream);
        setColour (juce::TooltipWindow::outlineColourId, goldDim);
    }

    // Bar slider: thin track with a gold fill, value readout on the right.
    static constexpr int readoutW = 92;

    juce::Slider::SliderLayout getSliderLayout (juce::Slider& s) override
    {
        juce::Slider::SliderLayout layout;
        layout.sliderBounds = s.getLocalBounds().withTrimmedRight (readoutW);
        return layout;
    }

    int getSliderThumbRadius (juce::Slider&) override { return 0; }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float, float,
                           juce::Slider::SliderStyle, juce::Slider& s) override
    {
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const auto track = r.withSizeKeepingCentre (r.getWidth(), 8.0f);
        g.setColour (bg);
        g.fillRoundedRectangle (track, 4.0f);
        g.setColour (line);
        g.drawRoundedRectangle (track, 4.0f, 1.0f);

        const auto filled = track.withRight (juce::jlimit (track.getX(), track.getRight(), sliderPos));
        g.setColour (s.isMouseOverOrDragging() ? live : gold);
        g.fillRoundedRectangle (filled, 4.0f);
        g.fillEllipse (filled.getRight() - 7.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f);

        g.setColour (cream);
        g.setFont (font (15.0f));
        g.drawText (s.getTextFromValue (s.getValue()), juce::Rectangle<float> (r.getRight() + 8.0f, r.getY(), readoutW - 8.0f, r.getHeight()),
                    juce::Justification::centredRight);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (bg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver (true) ? gold : goldDim);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path chevron;
        const float cx = r.getRight() - h * 0.6f, cy = r.getCentreY();
        chevron.startNewSubPath (cx - 6.0f, cy - 3.0f);
        chevron.lineTo (cx, cy + 3.0f);
        chevron.lineTo (cx + 6.0f, cy - 3.0f);
        g.setColour (gold);
        g.strokePath (chevron, juce::PathStrokeType (2.0f));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (15.0f); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 0, box.getWidth() - box.getHeight() - 8, box.getHeight());
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centredLeft);
    }

    juce::Font getPopupMenuFont() override { return font (15.0f); }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (panel);
        g.setColour (goldDim);
        g.drawRect (0, 0, w, h, 1);
    }
};

// A framed section with a small gold caption, as on the other DUBHANSOUND panels.
inline void section (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& caption)
{
    g.setColour (panel);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (line);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    if (caption.isNotEmpty())
    {
        g.setColour (gold);
        g.setFont (font (13.0f, true));
        g.drawText (caption, r.reduced (12.0f, 6.0f).withHeight (16.0f), juce::Justification::centredLeft);
    }
}
} // namespace studio
