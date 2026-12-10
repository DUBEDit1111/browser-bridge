#pragma once

#include <JuceHeader.h>

#include "DriftResampler.h"
#include "ProcessLoopback.h"
#include "TakeRecorder.h"

#include <mutex>

// One capturable source: a label for the menu and the executable to follow.
struct BridgeSource
{
    const char* label;
    const char* exe; // "" = auto (first running browser), "*" = everything except Live
};

class BrowserBridgeProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    static const std::vector<BridgeSource>& sources();

    BrowserBridgeProcessor();
    ~BrowserBridgeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return JucePlugin_WantsMidiInput; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // Instrument build: the audio leaves through the second ("Record") output, not the track.
    [[nodiscard]] static constexpr bool usesRecordOutput() noexcept { return JucePlugin_IsSynth != 0; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Source selection (message thread). Index into sources().
    void setSourceIndex (int index);
    [[nodiscard]] int getSourceIndex() const noexcept { return sourceIndex.load(); }

    // Status for the editor.
    struct Status
    {
        bridge::ProcessLoopback::State state;
        juce::String appName;
        uint32_t pid;
        double bufferMs, driftPpm;
        uint64_t dropouts;
        float peak;
        bool recordOutputOn; // instrument: host has the Record output switched on
        long error;
    };
    [[nodiscard]] Status getStatus();
    void serviceForTest() { reconnect (false); } // what the 1 s timer tick does

    juce::AudioProcessorValueTreeState apvts;
    TakeRecorder recorder;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void reconnect (bool force);
    [[nodiscard]] juce::String resolveExe (uint32_t& pidOut) const;

    std::atomic<float>* gainDb = nullptr;
    std::atomic<float>* latencyMs = nullptr;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gain;

    bridge::StereoRing ring;
    bridge::DriftResampler resampler;
    bridge::ProcessLoopback capture;
    juce::AudioBuffer<float> scratch;

    std::mutex connectLock;
    std::atomic<int> sourceIndex { 0 };
    std::atomic<double> hostRate { 0.0 };
    std::atomic<bool> drainRequested { false };
    std::atomic<bool> released { true }; // between releaseResources and prepareToPlay: no capture
    juce::String connectedExe;
    uint32_t connectedPid = 0;
    int connectedIndex = -1;

    std::atomic<double> statBufferMs { 0.0 }, statPpm { 0.0 };
    std::atomic<uint64_t> statDropouts { 0 };
    std::atomic<float> statPeak { 0.0f };
    std::atomic<bool> statRecordOutputOn { true };
    float lastLatencyMs = -1.0f;
    int timerTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BrowserBridgeProcessor)
};
