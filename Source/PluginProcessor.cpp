#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr int stateVersion = 1;
const char* const allExceptLive = "*";

const std::vector<BridgeSource> kSources = {
    { "Auto (first open browser)", "" },
    { "Opera / Opera GX", "opera.exe" },
    { "Chrome", "chrome.exe" },
    { "Edge", "msedge.exe" },
    { "Firefox", "firefox.exe" },
    { "Brave", "brave.exe" },
    { "Vivaldi", "vivaldi.exe" },
    { "Arc", "Arc.exe" },
    { "Zen", "zen.exe" },
    { "Spotify", "Spotify.exe" },
    { "Discord", "Discord.exe" },
    { "All apps except Live", allExceptLive },
};
} // namespace

const std::vector<BridgeSource>& BrowserBridgeProcessor::sources() { return kSources; }

juce::AudioProcessorValueTreeState::ParameterLayout BrowserBridgeProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gain", 1 }, "Gain", juce::NormalisableRange<float> (-60.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (
            [] (float v, int) { return v <= -59.95f ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; })));

    juce::NormalisableRange<float> latencyRange (10.0f, 250.0f, 1.0f);
    latencyRange.setSkewForCentre (50.0f);
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "latency", 1 }, "Buffer", latencyRange, 40.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
            [] (float v, int) { return juce::String (juce::roundToInt (v)) + " ms"; })));

    return layout;
}

// Effect: captured audio is added to the track's own signal.
// Instrument: no input; the main output stays silent and the audio leaves through the "Record"
// output, which another track selects in Audio From (the instrument track itself plays nothing).
juce::AudioProcessor::BusesProperties BrowserBridgeProcessor::makeBuses()
{
    if (usesRecordOutput())
        return BusesProperties()
            .withOutput ("Main", juce::AudioChannelSet::stereo(), true)
            .withOutput ("Record", juce::AudioChannelSet::stereo(), true);
    return BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
}

BrowserBridgeProcessor::BrowserBridgeProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "BrowserBridge", createLayout())
{
    gainDb = apvts.getRawParameterValue ("gain");
    latencyMs = apvts.getRawParameterValue ("latency");
    ring.allocate (1 << 17); // ~2.7 s at 48 kHz
    startTimer (100); // services takes; every 10th tick re-finds the app
}

BrowserBridgeProcessor::~BrowserBridgeProcessor()
{
    stopTimer();
    capture.stop();
}

bool BrowserBridgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.outputBuses.size() > 1)
    {
        const auto rec = layouts.outputBuses[1];
        if (! rec.isDisabled() && rec != juce::AudioChannelSet::mono() && rec != juce::AudioChannelSet::stereo())
            return false;
    }
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void BrowserBridgeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    scratch.setSize (2, juce::jmax (samplesPerBlock, 512));
    resampler.prepare (sampleRate, latencyMs->load() / 1000.0);
    lastLatencyMs = latencyMs->load();
    gain.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainDb->load(), -60.0f));
    ring.advance (ring.available()); // audio is stopped here: safe to drop stale frames

    recorder.setSampleRate (sampleRate);
    const bool rateChanged = hostRate.exchange (sampleRate) != sampleRate;
    released.store (false);
    reconnect (rateChanged);
}

void BrowserBridgeProcessor::releaseResources()
{
    const std::lock_guard<std::mutex> lock (connectLock);
    released.store (true); // the timer must not start capture again until prepareToPlay
    capture.stop();
    connectedPid = 0;
    connectedIndex = -1;
}

juce::String BrowserBridgeProcessor::resolveExe (uint32_t& pidOut) const
{
    const auto& src = kSources[(size_t) sourceIndex.load()];
    pidOut = 0;
    if (juce::String (src.exe) == allExceptLive)
    {
        pidOut = bridge::ProcessLoopback::currentProcessId();
        return "all apps";
    }
    if (juce::String (src.exe).isNotEmpty())
    {
        pidOut = bridge::ProcessLoopback::findRootProcess (juce::String (src.exe).toWideCharPointer());
        return src.exe;
    }
    // Auto: first browser in menu order that is running.
    for (size_t i = 1; i < kSources.size(); ++i)
    {
        const juce::String exe (kSources[i].exe);
        if (exe == allExceptLive || exe == "Spotify.exe" || exe == "Discord.exe")
            continue;
        if (const auto pid = bridge::ProcessLoopback::findRootProcess (exe.toWideCharPointer()); pid != 0)
        {
            pidOut = pid;
            return exe;
        }
    }
    return "a browser";
}

void BrowserBridgeProcessor::reconnect (bool force)
{
    const std::lock_guard<std::mutex> lock (connectLock);
    const auto rate = hostRate.load();
    if (rate <= 0.0 || released.load())
        return;

    uint32_t pid = 0;
    const auto exe = resolveExe (pid);
    const auto index = sourceIndex.load();
    connectedExe = exe;

    if (pid == 0)
    {
        capture.stop(); // app not running: wait for it
        connectedPid = 0;
        connectedIndex = index;
        return;
    }

    const auto st = capture.state();
    const bool healthy = st == bridge::ProcessLoopback::State::running || st == bridge::ProcessLoopback::State::connecting;
    if (! force && healthy && pid == connectedPid && index == connectedIndex)
        return;

    const auto mode = juce::String (kSources[(size_t) index].exe) == allExceptLive
                          ? bridge::ProcessLoopback::Mode::excludeTree
                          : bridge::ProcessLoopback::Mode::includeTree;
    capture.start (pid, mode, (uint32_t) juce::roundToInt (rate), ring);
    connectedPid = pid;
    connectedIndex = index;
    drainRequested.store (true);
}

void BrowserBridgeProcessor::timerCallback()
{
    recorder.service();
    if (++timerTicks % 10 == 0)
        reconnect (false); // follow the app: reconnect when it restarts
}

void BrowserBridgeProcessor::setSourceIndex (int index)
{
    index = juce::jlimit (0, (int) kSources.size() - 1, index);
    if (sourceIndex.exchange (index) != index)
        reconnect (true);
}

void BrowserBridgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numOut = getTotalNumOutputChannels();
    const int numIn = getTotalNumInputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);
    if (numSamples == 0 || numOut == 0)
        return;

    if (drainRequested.exchange (false))
    {
        ring.advance (ring.available());
        resampler.reset();
    }
    if (const auto lat = latencyMs->load(); lat != lastLatencyMs)
    {
        lastLatencyMs = lat;
        resampler.setTargetLatency (lat / 1000.0);
    }
    gain.setTargetValue (juce::Decibels::decibelsToGain (gainDb->load(), -60.0f));

    // Transport for take recording: playing state and distance back to the bar line.
    bool playing = false;
    int64_t padFrames = 0;
    int bar = 0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            playing = pos->getIsPlaying();
            const auto ppq = pos->getPpqPosition();
            const auto barStart = pos->getPpqPositionOfLastBarStart();
            const auto bpm = pos->getBpm();
            if (ppq && barStart && bpm && *bpm > 0.0)
            {
                padFrames = (int64_t) std::llround (juce::jmax (0.0, *ppq - *barStart) * 60.0 / *bpm * getSampleRate());
                const auto sig = pos->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
                const double quartersPerBar = 4.0 * sig.numerator / juce::jmax (1, sig.denominator);
                bar = (int) std::llround (*barStart / quartersPerBar) + 1;
            }
        }

    // Where the captured audio goes. Effect: its main output. Instrument: only the Record output;
    // its main output always stays silent. A host may switch Record off (Live does until a track
    // listens to it): then nothing is written, but capture, meter and takes keep running.
    // Channels past the inputs were cleared above.
    auto dest = getBusBuffer (buffer, false, usesRecordOutput() ? 1 : 0);
    const int numDest = dest.getNumChannels();
    statRecordOutputOn.store (numDest > 0, std::memory_order_relaxed);

    float peak = 0.0f;
    for (int start = 0; start < numSamples;)
    {
        const int n = juce::jmin (numSamples - start, scratch.getNumSamples());
        auto* l = scratch.getWritePointer (0);
        auto* r = scratch.getWritePointer (1);
        resampler.process (ring, l, r, n);

        auto* outL = numDest > 0 ? dest.getWritePointer (0, start) : nullptr;
        auto* outR = numDest > 1 ? dest.getWritePointer (1, start) : nullptr;
        for (int i = 0; i < n; ++i)
        {
            const float g = gain.getNextValue();
            const float yl = l[i] * g, yr = r[i] * g;
            l[i] = yl;
            r[i] = yr;
            if (outR != nullptr)
            {
                outL[i] += yl;
                outR[i] += yr;
            }
            else if (outL != nullptr)
                outL[i] += 0.5f * (yl + yr);
            peak = juce::jmax (peak, std::abs (yl), std::abs (yr));
        }
        recorder.process (l, r, n, playing, start == 0 ? padFrames : 0, bar);
        start += n;
    }

    statPeak.store (juce::jmax (peak, statPeak.load (std::memory_order_relaxed)), std::memory_order_relaxed);
    statBufferMs.store (resampler.fillSeconds() * 1000.0, std::memory_order_relaxed);
    statPpm.store (resampler.correctionPpm(), std::memory_order_relaxed);
    statDropouts.store (resampler.underruns, std::memory_order_relaxed);
}

BrowserBridgeProcessor::Status BrowserBridgeProcessor::getStatus()
{
    Status s {};
    {
        const std::lock_guard<std::mutex> lock (connectLock);
        s.appName = connectedExe;
        s.pid = connectedPid;
    }
    s.state = capture.state();
    s.error = capture.lastError();
    s.bufferMs = statBufferMs.load();
    s.driftPpm = statPpm.load();
    s.dropouts = statDropouts.load();
    s.peak = statPeak.exchange (0.0f);
    s.recordOutputOn = statRecordOutputOn.load();
    return s;
}

void BrowserBridgeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", stateVersion, nullptr);
    state.setProperty ("source", juce::String (kSources[(size_t) sourceIndex.load()].exe), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void BrowserBridgeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    const auto exe = tree.getProperty ("source", "").toString();
    tree.removeProperty ("source", nullptr);
    tree.removeProperty ("stateVersion", nullptr);
    apvts.replaceState (tree);

    int index = 0;
    for (size_t i = 0; i < kSources.size(); ++i)
        if (exe == kSources[i].exe)
            index = (int) i;
    setSourceIndex (index);
}

juce::AudioProcessorEditor* BrowserBridgeProcessor::createEditor() { return new BrowserBridgeEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BrowserBridgeProcessor(); }
