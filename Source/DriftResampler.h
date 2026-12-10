#pragma once
// Clock bridge between two free-running audio clocks.
//
// The browser's audio is clocked by the Windows audio engine; Live is clocked by the
// ASIO interface. Even at the same nominal rate the two drift by tens to hundreds of
// ppm, so a plain FIFO slowly empties (dropouts) or fills (growing latency). This file
// holds a lock-free stereo ring (capture thread -> audio thread) and a consumer that
// reads it at a slightly variable rate, steering the fill level toward a target with a
// slow PI loop. Correction is capped at +/-0.3 % (about 5 cents), far below
// audibility for real-world drift.
//
// Dependency-free so the engine tests can drive it without JUCE or Windows.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bridge
{

// Single-producer / single-consumer stereo ring. Indices are monotonic 64-bit frame
// counters, so wraparound never needs special handling.
class StereoRing
{
public:
    void allocate (int capacityPow2)
    {
        capacity = (uint64_t) capacityPow2;
        mask = capacity - 1;
        left.assign ((size_t) capacity, 0.0f);
        right.assign ((size_t) capacity, 0.0f);
        writeIndex.store (0);
        readIndex.store (0);
    }

    // Producer side. Writes what fits; the rest is dropped and counted.
    int write (const float* l, const float* r, int n) noexcept
    {
        const auto w = writeIndex.load (std::memory_order_relaxed);
        const auto rd = readIndex.load (std::memory_order_acquire);
        const auto space = (int) (capacity - (w - rd));
        const auto count = std::min (n, space);
        for (int i = 0; i < count; ++i)
        {
            const auto k = (size_t) ((w + (uint64_t) i) & mask);
            left[k] = l[i];
            right[k] = r != nullptr ? r[i] : l[i];
        }
        writeIndex.store (w + (uint64_t) count, std::memory_order_release);
        if (count < n)
            droppedFrames.fetch_add ((uint64_t) (n - count), std::memory_order_relaxed);
        return count;
    }

    // Consumer side.
    [[nodiscard]] uint64_t available() const noexcept
    {
        return writeIndex.load (std::memory_order_acquire) - readIndex.load (std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t readPos() const noexcept { return readIndex.load (std::memory_order_relaxed); }
    [[nodiscard]] float l (uint64_t abs) const noexcept { return left[(size_t) (abs & mask)]; }
    [[nodiscard]] float r (uint64_t abs) const noexcept { return right[(size_t) (abs & mask)]; }
    void advance (uint64_t frames) noexcept { readIndex.fetch_add (frames, std::memory_order_release); }
    [[nodiscard]] uint64_t capacityFrames() const noexcept { return capacity; }

    std::atomic<uint64_t> droppedFrames { 0 };

private:
    std::vector<float> left, right;
    uint64_t capacity = 0, mask = 0;
    std::atomic<uint64_t> writeIndex { 0 }, readIndex { 0 };
};

class DriftResampler
{
public:
    static constexpr double maxCorrection = 0.003; // +/-0.3 %

    void prepare (double sampleRate, double targetLatencySeconds) noexcept
    {
        fs = sampleRate;
        setTargetLatency (targetLatencySeconds);
        reset();
    }

    void setTargetLatency (double seconds) noexcept
    {
        target = std::max (64.0, seconds * fs);
        // A much bigger buffer (Buffer knob turned up, usually to stop crackles) would take over a
        // minute to build at the 0.3 % slew limit. Re-prime instead: a short fade-out, a gap while
        // the new buffer fills, then the 5 ms fade-in. Small increases still slew silently.
        if (primed && target > fillSmoothed + rebuildThreshold * fs)
            primed = false;
    }

    void reset() noexcept
    {
        primed = false;
        frac = 0.0;
        integrator = 0.0;
        ratio = 1.0;
        fillSmoothed = target;
        fadeGain = 0.0f;
        tailL = tailR = 0.0f;
    }

    // Audio thread. Fills outL/outR with n frames read from the ring.
    void process (StereoRing& ring, float* outL, float* outR, int n) noexcept
    {
        int i = 0;
        while (i < n)
        {
            if (! primed)
            {
                const auto avail = (double) ring.available();
                if (avail > std::min (target * 3.0, resyncCeiling (ring)))
                    ring.advance ((uint64_t) (avail - target)); // stale backlog: jump to target

                if ((double) ring.available() >= target + guard)
                {
                    primed = true;
                    frac = 0.0;
                    integrator = 0.0;
                    ratio = 1.0;
                    fillSmoothed = (double) ring.available();
                    fadeGain = 0.0f;
                    continue;
                }
                // Waiting for audio: decay whatever was playing instead of cutting it.
                for (; i < n; ++i)
                {
                    tailL *= tailDecay;
                    tailR *= tailDecay;
                    outL[i] = tailL;
                    outR[i] = tailR;
                }
                return;
            }

            updateRatio (ring, n - i);

            for (; i < n; ++i)
            {
                if (ring.available() < (uint64_t) guard)
                {
                    primed = false;
                    ++underruns;
                    break;
                }
                const auto base = ring.readPos();
                const auto t = (float) frac;
                float yl = hermite (ring.l (base), ring.l (base + 1), ring.l (base + 2), ring.l (base + 3), t);
                float yr = hermite (ring.r (base), ring.r (base + 1), ring.r (base + 2), ring.r (base + 3), t);
                if (fadeGain < 1.0f)
                {
                    fadeGain = std::min (1.0f, fadeGain + fadeStep());
                    yl *= fadeGain;
                    yr *= fadeGain;
                }
                outL[i] = tailL = yl;
                outR[i] = tailR = yr;

                frac += ratio;
                const auto whole = (uint64_t) frac;
                frac -= (double) whole;
                ring.advance (whole);
            }
        }
    }

    // Diagnostics (read by the GUI via the processor's atomics).
    [[nodiscard]] double fillSeconds() const noexcept { return fillSmoothed / fs; }
    [[nodiscard]] double correctionPpm() const noexcept { return (ratio - 1.0) * 1.0e6; }
    [[nodiscard]] bool isPrimed() const noexcept { return primed; }
    uint64_t underruns = 0;
    uint64_t resyncs = 0;

private:
    static float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
    {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    void updateRatio (StereoRing& ring, int blockFrames) noexcept
    {
        const auto fill = (double) ring.available() - frac;

        // Far off target (capture hiccup, host stall): resync instead of slewing for minutes.
        if (fill > std::min (target * 3.0 + 4096.0, resyncCeiling (ring)))
        {
            ring.advance ((uint64_t) (fill - target));
            fillSmoothed = target;
            integrator = 0.0;
            ++resyncs;
            return;
        }

        // Capture arrives in ~10 ms packets, so fill is a sawtooth; smooth over 0.5 s.
        const double dt = (double) blockFrames / fs;
        fillSmoothed += (1.0 - std::exp (-dt / 0.5)) * (fill - fillSmoothed);

        // Fill error in seconds drives a PI loop. The plant is a pure integrator
        // (d fill / dt = drift - correction), so kp sets a 5 s time constant and ki
        // places both closed-loop poles at 0.1 rad/s: critically damped, no wobble.
        const double err = (fillSmoothed - target) / fs;
        integrator = std::clamp (integrator + ki * err * dt, -maxCorrection, maxCorrection);
        ratio = 1.0 + std::clamp (kp * err + integrator, -maxCorrection, maxCorrection);
    }

    // A full ring cannot hold more than its capacity, so a resync level above it never fires
    // (at 192 kHz with a 250 ms buffer 3 x target is bigger than the ring). Keep it inside,
    // and always above the target itself.
    double resyncCeiling (const StereoRing& ring) const noexcept
    {
        return std::max (target + 2048.0, (double) ring.capacityFrames() - 4096.0);
    }

    float fadeStep() const noexcept { return (float) (1.0 / (0.005 * fs)); } // 5 ms fade-in

    static constexpr double kp = 0.2;   // 1 /s
    static constexpr double ki = 0.01;  // 1 /s^2
    static constexpr double guard = 4.0;  // frames the interpolator needs
    static constexpr double rebuildThreshold = 0.020; // s: bigger target jumps re-prime instead of slewing
    static constexpr float tailDecay = 0.995f;

    double fs = 48000.0, target = 2048.0;
    double frac = 0.0, ratio = 1.0, integrator = 0.0, fillSmoothed = 2048.0;
    bool primed = false;
    float fadeGain = 0.0f, tailL = 0.0f, tailR = 0.0f;
};

} // namespace bridge
