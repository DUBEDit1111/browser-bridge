// End-to-end proof of the capture path on this machine.
// Spawns a child copy of itself that plays a quiet 997 Hz tone through the default
// Windows output (like a browser would), then:
//   1. include-tree capture of the child   -> must contain the tone
//   2. exclude-tree capture of our own tree -> must NOT contain the tone
//   3. include-tree capture of a silent pid -> must contain no tone
// The tone is audible at -30 dBFS for a few seconds while the test runs.

#include "ProcessLoopback.h"

#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace bridge;

static constexpr double kPi = 3.14159265358979323846;
static constexpr double toneHz = 997.0;

static int playTone (int seconds)
{
    const int fs = 48000;
    WAVEFORMATEX f {};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 2;
    f.nSamplesPerSec = fs;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 4;
    f.nAvgBytesPerSec = fs * 4;
    std::vector<int16_t> pcm ((size_t) fs * seconds * 2);
    const double amp = std::pow (10.0, -30.0 / 20.0) * 32767.0;
    for (size_t i = 0; i < pcm.size() / 2; ++i)
    {
        const auto s = (int16_t) (amp * std::sin (2.0 * kPi * toneHz * (double) i / fs));
        pcm[2 * i] = pcm[2 * i + 1] = s;
    }
    HWAVEOUT out = nullptr;
    if (waveOutOpen (&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
        return 1;
    WAVEHDR h {};
    h.lpData = reinterpret_cast<LPSTR> (pcm.data());
    h.dwBufferLength = (DWORD) (pcm.size() * sizeof (int16_t));
    waveOutPrepareHeader (out, &h, sizeof (h));
    waveOutWrite (out, &h, sizeof (h));
    while ((h.dwFlags & WHDR_DONE) == 0)
        Sleep (20);
    waveOutUnprepareHeader (out, &h, sizeof (h));
    waveOutClose (out);
    return 0;
}

struct Result
{
    double rmsDb = -200.0;
    double toneShare = 0.0; // fraction of energy at the tone frequency
    uint64_t frames = 0;
    int state = 0;
    long hr = 0;
};

static Result capture (uint32_t pid, ProcessLoopback::Mode mode, int ms)
{
    const uint32_t fs = 48000;
    StereoRing ring;
    ring.allocate (1 << 18);
    ProcessLoopback cap;
    cap.start (pid, mode, fs, ring);
    Sleep ((DWORD) ms);
    Result res;
    res.state = (int) cap.state();
    res.hr = cap.lastError();
    cap.stop();
    res.frames = cap.framesCaptured();

    const auto n = ring.available();
    if (n < 4800)
        return res;
    // Analyse the last 0.5 s (skip the start-up edge).
    const uint64_t len = 24000, start = ring.readPos() + n - len;
    double energy = 0.0, re = 0.0, im = 0.0;
    for (uint64_t i = 0; i < len; ++i)
    {
        const double x = 0.5 * (ring.l (start + i) + ring.r (start + i));
        energy += x * x;
        const double ph = 2.0 * kPi * toneHz * (double) i / fs;
        re += x * std::cos (ph);
        im += x * std::sin (ph);
    }
    const double rms = std::sqrt (energy / (double) len);
    res.rmsDb = 20.0 * std::log10 (rms + 1e-12);
    // Energy of a sinusoid from its DFT bin: 2|X|^2 / N.
    res.toneShare = energy > 0.0 ? (2.0 * (re * re + im * im) / (double) len) / energy : 0.0;
    return res;
}

int main (int argc, char** argv)
{
    if (argc > 1 && std::string (argv[1]) == "--play")
        return playTone (argc > 2 ? std::atoi (argv[2]) : 4);

    // Diagnostic: BridgeLoopbackTest --probe opera.exe  -> what does that app send right now?
    if (argc > 2 && std::string (argv[1]) == "--probe")
    {
        const std::string exe (argv[2]);
        const auto pid = ProcessLoopback::findRootProcess (std::wstring (exe.begin(), exe.end()));
        if (pid == 0)
        {
            std::printf ("%s is not running\n", exe.c_str());
            return 1;
        }
        const auto r = capture (pid, ProcessLoopback::Mode::includeTree, 1500);
        std::printf ("%s pid=%u state=%d hr=0x%08lx frames=%llu level=%.1f dBFS\n", exe.c_str(), pid, r.state,
                     (unsigned long) r.hr, (unsigned long long) r.frames, r.rmsDb);
        return 0;
    }

    char self[MAX_PATH];
    GetModuleFileNameA (nullptr, self, MAX_PATH);
    std::string cmd = std::string ("\"") + self + "\" --play 6";
    STARTUPINFOA si { sizeof (si) };
    PROCESS_INFORMATION pi {};
    if (! CreateProcessA (nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
    {
        std::printf ("FAIL could not spawn tone player\n");
        return 1;
    }
    Sleep (500);

    int failures = 0;
    auto report = [&] (const char* name, bool ok, const Result& r) {
        std::printf ("%s %-44s frames=%llu rms=%.1f dBFS tone=%.3f state=%d hr=0x%08lx\n",
                     ok ? "PASS" : "FAIL", name, (unsigned long long) r.frames, r.rmsDb, r.toneShare,
                     r.state, (unsigned long) r.hr);
        if (! ok)
            ++failures;
    };

    const auto inc = capture (pi.dwProcessId, ProcessLoopback::Mode::includeTree, 1500);
    report ("include child: tone captured", inc.frames > 48000 && inc.toneShare > 0.9 && inc.rmsDb > -50.0, inc);

    const auto exc = capture (GetCurrentProcessId(), ProcessLoopback::Mode::excludeTree, 1500);
    report ("exclude own tree: tone absent", exc.state == 2 && exc.toneShare < 0.5, exc);

    WaitForSingleObject (pi.hProcess, 10000);
    CloseHandle (pi.hProcess);
    CloseHandle (pi.hThread);

    const auto silent = capture (GetCurrentProcessId(), ProcessLoopback::Mode::includeTree, 800);
    report ("include silent self: no tone", silent.state == 2 && silent.toneShare < 0.5, silent);

    const auto root = ProcessLoopback::findRootProcess (L"explorer.exe");
    std::printf ("%s findRootProcess(explorer.exe) = %u\n", root != 0 ? "PASS" : "FAIL", root);
    if (root == 0)
        ++failures;

    std::printf (failures == 0 ? "\nALL LOOPBACK TESTS PASS\n" : "\n%d LOOPBACK TEST(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
