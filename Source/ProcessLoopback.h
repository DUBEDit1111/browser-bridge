#pragma once
// Captures one application's audio (its whole process tree) through Windows
// process-loopback (Windows 10 2004+ / Windows 11). No virtual cable, no driver:
// the app keeps playing to whatever output it likes, and we receive a copy of its mix.
//
// Runs its own capture thread; delivers stereo float frames into a StereoRing.
// Plain C++ (no JUCE) so the loopback test can use it standalone.

#include "DriftResampler.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace bridge
{

class ProcessLoopback
{
public:
    enum class Mode
    {
        includeTree, // capture this process and its children (a browser and its audio service)
        excludeTree  // capture everything on the system except this process tree
    };

    enum class State : int
    {
        idle,
        connecting,
        running,
        failed
    };

    ProcessLoopback() = default;
    ~ProcessLoopback() { stop(); }
    ProcessLoopback (const ProcessLoopback&) = delete;
    ProcessLoopback& operator= (const ProcessLoopback&) = delete;

    // Starts capturing at sampleRate (Windows converts the app's mix to it).
    // Not real-time safe: call from the message thread or prepareToPlay.
    void start (uint32_t pid, Mode mode, uint32_t sampleRate, StereoRing& ring);
    void stop();

    [[nodiscard]] State state() const noexcept { return (State) stateValue.load(); }
    [[nodiscard]] long lastError() const noexcept { return lastHr.load(); }
    [[nodiscard]] uint64_t framesCaptured() const noexcept { return frames.load(); }
    [[nodiscard]] uint32_t targetPid() const noexcept { return pidValue.load(); }

    // Process helpers.
    // Root process of an app by executable name (e.g. L"opera.exe"): the instance
    // whose parent is not the same exe, choosing the one with the most children.
    [[nodiscard]] static uint32_t findRootProcess (const std::wstring& exeName);
    [[nodiscard]] static uint32_t currentProcessId();

private:
    void run (uint32_t pid, Mode mode, uint32_t sampleRate, StereoRing* ring);

    std::thread worker;
    std::atomic<bool> stopRequested { false };
    std::atomic<int> stateValue { (int) State::idle };
    std::atomic<long> lastHr { 0 };
    std::atomic<uint64_t> frames { 0 };
    std::atomic<uint32_t> pidValue { 0 };
    void* stopEvent = nullptr;
};

} // namespace bridge
