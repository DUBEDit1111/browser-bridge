// Processor regression test (audit 2026-12-06): once the host calls releaseResources, the
// once-a-second reconnect must not start capture again until the next prepareToPlay.
// Uses "All apps except Live" so a capture target always exists. Captured audio stays in
// memory: nothing is played or written to disk.
#include <JuceHeader.h>

#include <cstdio>

#include "PluginProcessor.h"

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok)
        ++failures;
}

static bool captureOn (BrowserBridgeProcessor& p)
{
    const auto st = p.getStatus().state;
    return st == bridge::ProcessLoopback::State::running || st == bridge::ProcessLoopback::State::connecting;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    {
        BrowserBridgeProcessor p;
        p.setSourceIndex ((int) BrowserBridgeProcessor::sources().size() - 1); // All apps except Live
        check (! captureOn (p), "no capture before prepareToPlay");

        p.prepareToPlay (48000.0, 512);
        check (captureOn (p), "capture starts on prepareToPlay");

        p.releaseResources();
        check (! captureOn (p), "capture stops on releaseResources");
        for (int i = 0; i < 3; ++i)
            p.serviceForTest(); // three timer reconnect ticks while released
        check (! captureOn (p), "timer does not restart capture while released");

        p.setSourceIndex (0);
        p.setSourceIndex ((int) BrowserBridgeProcessor::sources().size() - 1);
        check (! captureOn (p), "changing source while released does not start capture");

        p.prepareToPlay (48000.0, 512);
        check (captureOn (p), "capture resumes on the next prepareToPlay");
        p.releaseResources();
    }
    std::printf (failures == 0 ? "ALL PROCESSOR TESTS PASS\n" : "PROCESSOR TESTS FAILED: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
