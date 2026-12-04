// Take recorder oracle: drives TakeRecorder with a fake transport and checks the WAV
// it leaves behind. Cleans up its own takes from Music\Browser Bridge Takes.

#include <JuceHeader.h>

#include "TakeRecorder.h"

static int failures = 0;

static void check (bool ok, const juce::String& name, double a = 0.0, double b = 0.0)
{
    std::printf ("%s %-60s %12.4f %12.4f\n", ok ? "PASS" : "FAIL", name.toRawUTF8(), a, b);
    if (! ok)
        ++failures;
}

static void pump (TakeRecorder& rec, int ms)
{
    for (int t = 0; t < ms; t += 10)
    {
        rec.service();
        juce::Thread::sleep (10);
    }
}

// Feeds blocks of a 440 Hz sine. Returns frames fed.
static int feed (TakeRecorder& rec, double fs, int blocks, int block, bool playing, int64_t pad, int bar, int& phase)
{
    std::vector<float> l ((size_t) block), r ((size_t) block);
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < block; ++i, ++phase)
            l[(size_t) i] = r[(size_t) i] = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * phase / fs);
        rec.process (l.data(), r.data(), block, playing, b == 0 ? pad : 0, bar);
    }
    return blocks * block;
}

static int leftoverTempFiles()
{
    return TakeRecorder::takesFolder().findChildFiles (juce::File::findFiles, false, ".recording*").size();
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double fs = 48000.0;
    const int block = 256;
    int phase = 0;

    {
        TakeRecorder rec;
        rec.setSampleRate (fs);

        feed (rec, fs, 50, block, true, 0, 1, phase);
        pump (rec, 100);
        check (! rec.isRecording() && rec.lastTake().number == 0, "disarmed: playing records nothing");

        rec.setArmed (true);
        pump (rec, 100);
        feed (rec, fs, 50, block, false, 0, 1, phase);
        check (! rec.isRecording(), "armed + stopped transport: waits");

        const int64_t pad = 12000; // playback started 0.25 s after the bar line
        const int startPhase = phase;
        const int fed = feed (rec, fs, 375, block, true, pad, 17, phase); // 2 s
        check (rec.isRecording(), "armed + play: recording");
        feed (rec, fs, 1, block, false, 0, 17, phase); // transport stops
        pump (rec, 300);

        const auto take = rec.lastTake();
        check (take.file.existsAsFile(), "take file written: " + take.file.getFileName());
        check (take.bar == 17 && take.file.getFileName().contains ("bar 17"), "take remembers the start bar", take.bar, 17);

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> reader { fm.createReaderFor (take.file) })
        {
            check ((int64_t) reader->lengthInSamples == pad + fed, "length = bar-line pad + recorded audio",
                   (double) reader->lengthInSamples, (double) (pad + fed));
            check (reader->numChannels == 2 && reader->sampleRate == fs && reader->bitsPerSample == 24,
                   "stereo, host rate, 24-bit", reader->numChannels, reader->sampleRate);
            juce::AudioBuffer<float> buf (2, (int) reader->lengthInSamples);
            reader->read (&buf, 0, buf.getNumSamples(), 0, true, true);
            check (buf.getMagnitude (0, (int) pad) == 0.0f, "pad before the bar line is silent", buf.getMagnitude (0, (int) pad));
            const float rms = buf.getRMSLevel (0, (int) pad, fed);
            check (std::abs (rms - 0.5f / std::sqrt (2.0f)) < 0.005f, "audio level preserved (rms)", rms, 0.3536);
            const float expected = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * startPhase / fs);
            check (std::abs (buf.getSample (0, (int) pad) - expected) < 1.0e-4f, "first recorded sample lands exactly after the pad",
                   buf.getSample (0, (int) pad), expected);
        }
        else
            check (false, "take readable as WAV");
        check (rec.droppedFrames() == 0, "no frames dropped", (double) rec.droppedFrames());

        // Second take, then disarm mid-take: keeps what was recorded.
        pump (rec, 100);
        feed (rec, fs, 100, block, true, 0, 33, phase);
        rec.setArmed (false);
        feed (rec, fs, 1, block, true, 0, 33, phase);
        pump (rec, 300);
        const auto take2 = rec.lastTake();
        check (take2.number == take.number + 1 && take2.file.existsAsFile(), "disarm mid-take keeps the take", take2.number);
        check (! rec.isRecording(), "disarm stops recording");

        take.file.deleteFile();
        take2.file.deleteFile();
    }

    {
        TakeRecorder rec; // armed, never played, destroyed: must leave nothing behind
        rec.setSampleRate (fs);
        rec.setArmed (true);
        pump (rec, 100);
    }
    check (leftoverTempFiles() == 0, "no temp files left behind", leftoverTempFiles());

    std::printf (failures == 0 ? "\nALL RECORDER TESTS PASS\n" : "\n%d RECORDER TEST(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
