#pragma once
// Records the bridged audio to WAV takes that follow Live's transport.
//
// Arm on the message thread; the audio thread starts a take when the transport starts
// playing and ends it when the transport stops (or on disarm). Each take is padded with
// silence back to the bar line where playback started, so it drops onto the timeline
// on a bar with grid snap and lines up exactly.
//
// Threads: the audio thread only writes into a juce::AudioFormatWriter::ThreadedWriter
// (lock-free FIFO, drained on a background thread). File creation, closing and renaming
// happen in service(), on the message thread. A small atomic state machine hands the
// writer back and forth, so neither side ever waits on the other.

#include <JuceHeader.h>

#include <atomic>

class TakeRecorder
{
public:
    struct Take
    {
        juce::File file;
        int number = 0;
        int bar = 0;         // 0 = unknown (no host position)
        double seconds = 0.0;
    };

    TakeRecorder();
    ~TakeRecorder();

    // Message thread.
    void setArmed (bool shouldBeArmed) noexcept { armed.store (shouldBeArmed); }
    [[nodiscard]] bool isArmed() const noexcept { return armed.load(); }
    void setSampleRate (double sr) noexcept { sampleRate.store (sr); }
    void service();                                 // call ~10x per second
    [[nodiscard]] const Take& lastTake() const noexcept { return last; }
    [[nodiscard]] static juce::File takesFolder();

    // Any thread.
    [[nodiscard]] bool isRecording() const noexcept { return state.load() == recording; }
    [[nodiscard]] double recordedSeconds() const noexcept;
    [[nodiscard]] uint64_t droppedFrames() const noexcept { return dropped.load(); }

    // Audio thread. playing = host transport running. padFrames = frames since the
    // bar line (silence to prepend when a take starts). bar = 1-based bar number or 0.
    void process (const float* l, const float* r, int n, bool playing, int64_t padFrames, int bar) noexcept;

private:
    enum : int
    {
        idle,      // no writer
        ready,     // writer open, waiting for the transport (audio thread may start it)
        recording, // audio thread is writing
        stopping   // audio thread is done with the writer; message thread finalises
    };

    void finalise();
    void openWriter();
    void discardWriter();
    [[nodiscard]] int nextTakeNumber() const;

    std::atomic<int> state { idle };
    std::atomic<bool> armed { false };
    std::atomic<double> sampleRate { 0.0 };
    std::atomic<uint64_t> frames { 0 }, dropped { 0 };
    std::atomic<int> startBar { 0 };

    juce::TimeSliceThread writerThread { "Browser Bridge take writer" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File tempFile;
    double writerRate = 0.0;
    std::vector<float> zeros;
    Take last;
};
