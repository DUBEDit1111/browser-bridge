#include "TakeRecorder.h"

TakeRecorder::TakeRecorder()
{
    zeros.assign (4096, 0.0f);
    writerThread.startThread();
}

TakeRecorder::~TakeRecorder()
{
    armed.store (false);
    // The audio thread is gone by now: keep a take in progress, drop an empty one.
    const auto s = state.load();
    if (s == recording || s == stopping)
        finalise();
    else
        discardWriter();
    writerThread.stopThread (2000);
}

juce::File TakeRecorder::takesFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Browser Bridge Takes");
}

double TakeRecorder::recordedSeconds() const noexcept
{
    const auto sr = sampleRate.load();
    return sr > 0.0 ? (double) frames.load() / sr : 0.0;
}

int TakeRecorder::nextTakeNumber() const
{
    int highest = 0;
    for (const auto& f : takesFolder().findChildFiles (juce::File::findFiles, false, "BB Take *.wav"))
        highest = juce::jmax (highest, f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("BB Take ", false, false).getIntValue());
    return juce::jmax (highest, last.number) + 1;
}

void TakeRecorder::openWriter()
{
    const auto sr = sampleRate.load();
    if (sr <= 0.0)
        return;
    const auto folder = takesFolder();
    if (! folder.createDirectory())
        return;

    tempFile = folder.getNonexistentChildFile (".recording", ".wav", false);
    auto file = std::make_unique<juce::FileOutputStream> (tempFile);
    if (! file->openedOk())
        return;

    std::unique_ptr<juce::OutputStream> stream = std::move (file);
    auto wavWriter = juce::WavAudioFormat().createWriterFor (
        stream, juce::AudioFormatWriterOptions {}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    if (wavWriter == nullptr)
    {
        stream.reset();
        tempFile.deleteFile();
        return;
    }
    writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (wavWriter.release(), writerThread, (int) (sr * 10.0));
    writerRate = sr;
    frames.store (0);
    dropped.store (0);
    state.store (ready);
}

void TakeRecorder::discardWriter()
{
    writer.reset();
    if (tempFile != juce::File())
        tempFile.deleteFile();
    tempFile = juce::File();
}

void TakeRecorder::finalise()
{
    writer.reset(); // flushes the FIFO and closes the file
    const auto n = frames.load();
    if (n == 0)
    {
        tempFile.deleteFile();
    }
    else
    {
        Take t;
        t.number = nextTakeNumber();
        t.bar = startBar.load();
        t.seconds = (double) n / writerRate;
        auto name = "BB Take " + juce::String (t.number).paddedLeft ('0', 3);
        if (t.bar > 0)
            name << " - bar " << t.bar;
        t.file = takesFolder().getNonexistentChildFile (name, ".wav", false);
        if (! tempFile.moveFileTo (t.file))
            t.file = tempFile;
        last = t;
    }
    tempFile = juce::File();
    state.store (idle);
}

void TakeRecorder::service()
{
    if (state.load() == stopping)
        finalise();

    // Disarmed, or Live changed sample rate before the take began: take the writer back.
    // The compare-exchange claims it atomically, so the audio thread cannot start a take
    // with a writer we are about to delete.
    if (! armed.load() || sampleRate.load() != writerRate)
    {
        int expected = ready;
        if (state.compare_exchange_strong (expected, idle))
            discardWriter();
    }

    if (state.load() == idle && armed.load())
        openWriter();
}

void TakeRecorder::process (const float* l, const float* r, int n, bool playing, int64_t padFrames, int bar) noexcept
{
    auto s = state.load (std::memory_order_acquire);

    if (s == ready && playing && armed.load (std::memory_order_relaxed))
    {
        int expected = ready;
        if (! state.compare_exchange_strong (expected, recording))
            return;
        s = recording;
        startBar.store (bar);
        // Silence back to the bar line, so the take starts on the grid.
        for (auto left = juce::jmax<int64_t> (0, padFrames); left > 0;)
        {
            const int chunk = (int) juce::jmin<int64_t> (left, (int64_t) zeros.size());
            const float* ch[] = { zeros.data(), zeros.data() };
            if (! writer->write (ch, chunk))
                dropped.fetch_add ((uint64_t) chunk, std::memory_order_relaxed);
            frames.fetch_add ((uint64_t) chunk, std::memory_order_relaxed);
            left -= chunk;
        }
    }

    if (s != recording)
        return;

    if (! playing || ! armed.load (std::memory_order_relaxed))
    {
        state.store (stopping, std::memory_order_release);
        return;
    }

    const float* ch[] = { l, r };
    if (! writer->write (ch, n))
        dropped.fetch_add ((uint64_t) n, std::memory_order_relaxed);
    frames.fetch_add ((uint64_t) n, std::memory_order_relaxed);
}
