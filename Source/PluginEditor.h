#pragma once

#include "StudioLookAndFeel.h"
#include "PluginProcessor.h"

// Arms take recording. Blinks with elapsed time while a take is running.
class RecButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;
    void setState (bool isArmed, bool isRecording, double seconds, int blinkTick);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }

private:
    bool armed = false, recording = false;
    double secs = 0.0;
    int tick = 0;
};

// Shows the newest take. Drag it onto a Live track; click to show it in Explorer.
class TakeTile final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setTake (const TakeRecorder::Take& t, bool isArmed);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    TakeRecorder::Take take;
    bool armed = false, dragging = false;
};

class BrowserBridgeEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BrowserBridgeEditor (BrowserBridgeProcessor&);
    ~BrowserBridgeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Pulls fresh status from the processor (also driven by the 20 Hz timer).
    void refresh();

private:
    void timerCallback() override { refresh(); }
    void paintStatus (juce::Graphics&);
    void paintMeter (juce::Graphics&);

    BrowserBridgeProcessor& proc;
    studio::LookAndFeel laf;
    juce::TooltipWindow tooltips { this, 700 };
    juce::ComboBox source;
    juce::Slider gain, latency;
    RecButton recButton;
    TakeTile takeTile;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAtt, latencyAtt;

    BrowserBridgeProcessor::Status status {};
    float meterDb = -60.0f;
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserBridgeEditor)
};
