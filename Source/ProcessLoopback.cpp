#include "ProcessLoopback.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <tlhelp32.h>

#include <map>
#include <cwctype>

namespace bridge
{

namespace
{

template <typename T>
void safeRelease (T*& p)
{
    if (p != nullptr)
    {
        p->Release();
        p = nullptr;
    }
}

// ActivateAudioInterfaceAsync calls back on an arbitrary thread; the handler must be
// agile (free-threaded), hence IAgileObject.
class ActivationHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
{
public:
    ActivationHandler() : done (CreateEventW (nullptr, TRUE, FALSE, nullptr)) {}
    ~ActivationHandler() { CloseHandle (done); }

    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG) InterlockedIncrement (&refs); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto n = InterlockedDecrement (&refs);
        if (n == 0)
            delete this;
        return (ULONG) n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** out) override
    {
        if (out == nullptr)
            return E_POINTER;
        if (riid == __uuidof (IUnknown) || riid == __uuidof (IActivateAudioInterfaceCompletionHandler))
            *out = static_cast<IActivateAudioInterfaceCompletionHandler*> (this);
        else if (riid == __uuidof (IAgileObject))
            *out = static_cast<IAgileObject*> (this);
        else
        {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation*) override
    {
        SetEvent (done);
        return S_OK;
    }

    HANDLE done;

private:
    LONG refs = 1;
};

HRESULT activateLoopbackClient (uint32_t pid, ProcessLoopback::Mode mode, IAudioClient** client)
{
    AUDIOCLIENT_ACTIVATION_PARAMS params {};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode = mode == ProcessLoopback::Mode::includeTree
                                                           ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
                                                           : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT pv {};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof (params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*> (&params);

    auto* handler = new ActivationHandler();
    IActivateAudioInterfaceAsyncOperation* op = nullptr;
    HRESULT hr = ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                              __uuidof (IAudioClient), &pv, handler, &op);
    if (SUCCEEDED (hr))
    {
        if (WaitForSingleObject (handler->done, 5000) != WAIT_OBJECT_0)
            hr = HRESULT_FROM_WIN32 (ERROR_TIMEOUT);
        else
        {
            HRESULT activateHr = E_FAIL;
            IUnknown* unk = nullptr;
            hr = op->GetActivateResult (&activateHr, &unk);
            if (SUCCEEDED (hr))
                hr = activateHr;
            if (SUCCEEDED (hr) && unk != nullptr)
                hr = unk->QueryInterface (__uuidof (IAudioClient), reinterpret_cast<void**> (client));
            safeRelease (unk);
        }
    }
    safeRelease (op);
    handler->Release();
    return hr;
}

WAVEFORMATEX makeFormat (bool useFloat, uint32_t sampleRate)
{
    WAVEFORMATEX f {};
    f.wFormatTag = useFloat ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
    f.nChannels = 2;
    f.nSamplesPerSec = sampleRate;
    f.wBitsPerSample = useFloat ? 32 : 16;
    f.nBlockAlign = (WORD) (f.nChannels * f.wBitsPerSample / 8);
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    f.cbSize = 0;
    return f;
}

std::wstring lower (std::wstring s)
{
    for (auto& c : s)
        c = (wchar_t) std::towlower (c);
    return s;
}

} // namespace

uint32_t ProcessLoopback::currentProcessId() { return (uint32_t) GetCurrentProcessId(); }

uint32_t ProcessLoopback::findRootProcess (const std::wstring& exeName)
{
    const auto want = lower (exeName);
    std::map<uint32_t, std::pair<std::wstring, uint32_t>> procs; // pid -> (exe, parent)

    HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    PROCESSENTRY32W pe {};
    pe.dwSize = sizeof (pe);
    for (BOOL ok = Process32FirstW (snap, &pe); ok; ok = Process32NextW (snap, &pe))
        procs[pe.th32ProcessID] = { lower (pe.szExeFile), pe.th32ParentProcessID };
    CloseHandle (snap);

    uint32_t best = 0;
    int bestChildren = -1;
    for (const auto& [pid, info] : procs)
    {
        if (info.first != want)
            continue;
        const auto parent = procs.find (info.second);
        if (parent != procs.end() && parent->second.first == want)
            continue; // a child of the same app, not the root
        int children = 0;
        for (const auto& [cpid, cinfo] : procs)
            if (cinfo.second == pid && cinfo.first == want)
                ++children;
        if (children > bestChildren)
        {
            bestChildren = children;
            best = pid;
        }
    }
    return best;
}

void ProcessLoopback::start (uint32_t pid, Mode mode, uint32_t sampleRate, StereoRing& ring)
{
    stop();
    stopRequested.store (false);
    frames.store (0);
    lastHr.store (0);
    pidValue.store (pid);
    stateValue.store ((int) State::connecting);
    stopEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    worker = std::thread ([this, pid, mode, sampleRate, r = &ring] { run (pid, mode, sampleRate, r); });
}

void ProcessLoopback::stop()
{
    if (worker.joinable())
    {
        stopRequested.store (true);
        SetEvent ((HANDLE) stopEvent);
        worker.join();
    }
    if (stopEvent != nullptr)
    {
        CloseHandle ((HANDLE) stopEvent);
        stopEvent = nullptr;
    }
    if (state() != State::failed)
        stateValue.store ((int) State::idle);
}

void ProcessLoopback::run (uint32_t pid, Mode mode, uint32_t sampleRate, StereoRing* ring)
{
    const auto comHr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);

    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    HANDLE packetEvent = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    bool isFloat = true;

    auto fail = [&] (HRESULT hr) {
        lastHr.store ((long) hr);
        stateValue.store ((int) State::failed);
    };

    // Try 32-bit float first, fall back to 16-bit PCM (a fresh client each try:
    // a client whose Initialize failed cannot be reused).
    HRESULT hr = E_FAIL;
    for (int attempt = 0; attempt < 2 && FAILED (hr); ++attempt)
    {
        safeRelease (client);
        isFloat = attempt == 0;
        hr = activateLoopbackClient (pid, mode, &client);
        if (FAILED (hr))
            break;
        auto fmt = makeFormat (isFloat, sampleRate);
        hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                                     | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 200 * 10000, // 200 ms engine buffer
                                 0, &fmt, nullptr);
    }

    if (SUCCEEDED (hr))
        hr = client->SetEventHandle (packetEvent);
    if (SUCCEEDED (hr))
        hr = client->GetService (__uuidof (IAudioCaptureClient), reinterpret_cast<void**> (&capture));
    if (SUCCEEDED (hr))
        hr = client->Start();

    if (FAILED (hr))
        fail (hr);
    else
    {
        stateValue.store ((int) State::running);
        std::vector<float> l (4096), r (4096);
        HANDLE waits[] = { (HANDLE) stopEvent, packetEvent };

        while (! stopRequested.load())
        {
            const auto w = WaitForMultipleObjects (2, waits, FALSE, 200);
            if (w == WAIT_OBJECT_0)
                break;

            UINT32 packet = 0;
            while (SUCCEEDED (hr = capture->GetNextPacketSize (&packet)) && packet > 0)
            {
                BYTE* data = nullptr;
                UINT32 n = 0;
                DWORD flags = 0;
                hr = capture->GetBuffer (&data, &n, &flags, nullptr, nullptr);
                if (FAILED (hr))
                    break;
                if (n > l.size())
                {
                    l.resize (n);
                    r.resize (n);
                }
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr)
                {
                    std::fill (l.begin(), l.begin() + n, 0.0f);
                    std::fill (r.begin(), r.begin() + n, 0.0f);
                }
                else if (isFloat)
                {
                    const auto* s = reinterpret_cast<const float*> (data);
                    for (UINT32 i = 0; i < n; ++i)
                    {
                        l[i] = s[2 * i];
                        r[i] = s[2 * i + 1];
                    }
                }
                else
                {
                    const auto* s = reinterpret_cast<const int16_t*> (data);
                    for (UINT32 i = 0; i < n; ++i)
                    {
                        l[i] = (float) s[2 * i] / 32768.0f;
                        r[i] = (float) s[2 * i + 1] / 32768.0f;
                    }
                }
                capture->ReleaseBuffer (n);
                ring->write (l.data(), r.data(), (int) n);
                frames.fetch_add (n);
            }
            if (FAILED (hr))
            {
                fail (hr); // e.g. the target app exited
                break;
            }
        }
        client->Stop();
    }

    safeRelease (capture);
    safeRelease (client);
    CloseHandle (packetEvent);
    if (SUCCEEDED (comHr))
        CoUninitialize();
}

} // namespace bridge
