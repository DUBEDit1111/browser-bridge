// Oracle for the clock bridge. Simulates a capture clock (Windows engine) feeding
// 10 ms packets and a host clock (ASIO) pulling blocks, with drift, stalls and
// backlogs, and checks the listener-facing result: no dropouts, bounded latency,
// no clicks, correct level, finite output.

#include "DriftResampler.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace bridge;

static constexpr double kPi = 3.14159265358979323846;
static int failures = 0;

static void check (bool ok, const char* name, double a = 0.0, double b = 0.0)
{
    std::printf ("%s %-58s %10.4f %10.4f\n", ok ? "PASS" : "FAIL", name, a, b);
    if (! ok)
        ++failures;
}

struct SimResult
{
    uint64_t underruns = 0, resyncs = 0;
    double maxStep = 0.0;      // largest sample-to-sample jump (click detector)
    double fillMinMs = 1e9, fillMaxMs = 0.0; // after settling
    double rms = 0.0;          // after settling
    double finalPpm = 0.0;
    bool finite = true;
};

// ppm: capture clock error vs host. stallAtSec/stallMs: producer stops delivering.
static SimResult simulate (double ppm, int block, double seconds, double stallAtSec = -1.0,
                           double stallMs = 0.0, int prefill = 0, double latencyMs = 40.0)
{
    const double fs = 48000.0, fsProd = fs * (1.0 + ppm * 1e-6), f0 = 440.0, amp = 0.5;
    StereoRing ring;
    ring.allocate (1 << 17);
    DriftResampler rs;
    rs.prepare (fs, latencyMs / 1000.0);

    std::vector<float> pkt (480), outL ((size_t) block), outR ((size_t) block);
    uint64_t produced = 0;
    auto produce = [&] (int n) {
        for (int i = 0; i < n; ++i)
            pkt[(size_t) i] = (float) (amp * std::sin (2.0 * kPi * f0 * (double) (produced + (uint64_t) i) / fsProd));
        ring.write (pkt.data(), pkt.data(), n);
        produced += (uint64_t) n;
    };
    for (int i = 0; i < prefill; i += 480)
        produce (480);

    SimResult res;
    double owed = 0.0, energy = 0.0;
    uint64_t energyN = 0;
    float prev = 0.0f;
    const auto totalBlocks = (uint64_t) (seconds * fs / block);
    for (uint64_t b = 0; b < totalBlocks; ++b)
    {
        const double t = (double) (b * (uint64_t) block) / fs;
        const bool stalled = stallAtSec >= 0.0 && t >= stallAtSec && t < stallAtSec + stallMs / 1000.0;
        owed += block * (1.0 + ppm * 1e-6);
        while (owed >= 480.0)
        {
            if (! stalled)
                produce (480);
            owed -= 480.0;
        }

        rs.process (ring, outL.data(), outR.data(), block);

        const bool settled = t > seconds * 0.5 && (stallAtSec < 0.0);
        for (int i = 0; i < block; ++i)
        {
            const float y = outL[(size_t) i];
            if (! std::isfinite (y) || ! std::isfinite (outR[(size_t) i]))
                res.finite = false;
            res.maxStep = std::max (res.maxStep, (double) std::abs (y - prev));
            prev = y;
            if (settled)
            {
                energy += (double) y * y;
                ++energyN;
            }
        }
        if (settled)
        {
            const double fillMs = 1000.0 * (double) ring.available() / fs;
            res.fillMinMs = std::min (res.fillMinMs, fillMs);
            res.fillMaxMs = std::max (res.fillMaxMs, fillMs);
        }
    }
    res.underruns = rs.underruns;
    res.resyncs = rs.resyncs;
    res.rms = energyN > 0 ? std::sqrt (energy / (double) energyN) : 0.0;
    res.finalPpm = rs.correctionPpm();
    return res;
}

int main()
{
    // Largest legitimate step of a 0.5-amp 440 Hz sine at 48 kHz is 0.0288.
    const double clickLimit = 0.035;

    for (double ppm : { 0.0, 300.0, -300.0, 1000.0, -1000.0 })
    {
        const auto r = simulate (ppm, 256, 120.0);
        std::printf ("\n-- drift %+.0f ppm, 256-frame blocks, 120 s --\n", ppm);
        check (r.underruns == 0 && r.resyncs == 0, "no dropouts or resyncs", (double) r.underruns, (double) r.resyncs);
        check (r.fillMinMs > 15.0 && r.fillMaxMs < 70.0, "latency held near 40 ms target (min/max ms)", r.fillMinMs, r.fillMaxMs);
        check (std::abs (r.finalPpm - ppm) < 50.0,
               "loop tracks the drift (correction ppm, drift ppm)", r.finalPpm, ppm);
        check (std::abs (r.rms - 0.5 / std::sqrt (2.0)) < 0.01, "level preserved (rms, expected 0.3536)", r.rms, 0.3536);
        check (r.maxStep < clickLimit && r.finite, "click-free and finite (max step)", r.maxStep, clickLimit);
    }

    std::printf ("\n-- odd host block sizes --\n");
    for (int block : { 1, 3, 17, 64, 4096 })
    {
        const auto r = simulate (250.0, block, 30.0, -1.0, 0.0, 0, block == 4096 ? 150.0 : 40.0);
        char name[96];
        std::snprintf (name, sizeof (name), "block %d: no dropouts, click-free, finite", block);
        check (r.underruns == 0 && r.maxStep < clickLimit && r.finite, name, (double) r.underruns, r.maxStep);
    }

    std::printf ("\n-- capture stall (browser hiccup / tab paused 300 ms) --\n");
    {
        const auto r = simulate (0.0, 256, 20.0, 5.0, 300.0);
        check (r.underruns >= 1, "stall is detected as an underrun", (double) r.underruns);
        check (r.maxStep < clickLimit && r.finite, "tail fades instead of clicking (max step)", r.maxStep, clickLimit);
    }

    std::printf ("\n-- stale backlog (2 s queued before host starts) --\n");
    {
        const auto r = simulate (0.0, 256, 20.0, -1.0, 0.0, 96000);
        check (r.fillMaxMs < 70.0, "latency collapses to target, not 2 s (max ms)", r.fillMaxMs);
        check (r.maxStep < clickLimit && r.finite, "no click on the jump (max step)", r.maxStep, clickLimit);
    }

    std::printf ("\n-- ring overflow is bounded --\n");
    {
        StereoRing ring;
        ring.allocate (1024);
        std::vector<float> x (1500, 0.25f);
        const int wrote = ring.write (x.data(), x.data(), 1500);
        check (wrote == 1024 && ring.droppedFrames.load() == 476, "writes what fits, counts the rest", wrote,
               (double) ring.droppedFrames.load());
    }

    // Audit 2026-12-06 regressions. Producer and consumer at the same rate, 256-frame blocks.
    struct Loop
    {
        double fs;
        StereoRing ring;
        DriftResampler rs;
        std::vector<float> in, ol, orr;
        Loop (double rate, double latencySec) : fs (rate)
        {
            ring.allocate (1 << 17);
            rs.prepare (fs, latencySec);
            in.assign (4096, 0.1f);
            ol.resize (256);
            orr.resize (256);
        }
        void produce (int n)
        {
            for (; n > 0; n -= 4096)
                ring.write (in.data(), in.data(), n < 4096 ? n : 4096);
        }
        void run (double seconds)
        {
            for (int b = 0, blocks = (int) (seconds * fs / 256); b < blocks; ++b)
            {
                produce (256);
                rs.process (ring, ol.data(), orr.data(), 256);
            }
        }
        double latencyMs() const { return (double) ring.available() / fs * 1000.0; }
    };

    std::printf ("\n-- 192 kHz, 250 ms buffer, 1 s host stall (ring overflows) --\n");
    {
        Loop s (192000.0, 0.250);
        s.run (2.0);
        s.produce (192000);
        s.run (1.0);
        check (s.latencyMs() < 300.0, "latency back near 250 ms within 1 s (ms)", s.latencyMs(), 300.0);
        check (s.rs.resyncs >= 1, "the overflow is resynced", (double) s.rs.resyncs);
    }

    std::printf ("\n-- 192 kHz, 250 ms buffer, stale backlog before the host starts --\n");
    {
        Loop s (192000.0, 0.250);
        s.produce (192000); // ring fills to capacity before the first block
        s.run (0.5);
        check (s.latencyMs() < 300.0, "starts near 250 ms, not at a full ring (ms)", s.latencyMs(), 300.0);
    }

    std::printf ("\n-- Buffer knob raised 10 -> 250 ms while playing --\n");
    {
        Loop s (48000.0, 0.010);
        s.run (3.0);
        s.rs.setTargetLatency (0.250);
        s.run (1.0);
        check (s.rs.fillSeconds() > 0.240, "250 ms buffer in place within 1 s (s)", s.rs.fillSeconds(), 0.240);
        s.run (2.0);
        check (s.rs.isPrimed() && s.latencyMs() > 240.0 && s.latencyMs() < 260.0, "then plays steadily at 250 ms (ms)",
               s.latencyMs());
    }

    std::printf ("\n-- Small Buffer change still slews, no gap --\n");
    {
        Loop s (48000.0, 0.040);
        s.run (3.0);
        const auto before = s.rs.underruns;
        s.rs.setTargetLatency (0.050);
        s.run (0.5);
        check (s.rs.isPrimed() && s.rs.underruns == before, "40 -> 50 ms does not re-prime", (double) (s.rs.underruns - before));
    }

    std::printf (failures == 0 ? "\nALL ENGINE TESTS PASS\n" : "\n%d ENGINE TEST(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
