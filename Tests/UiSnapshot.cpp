// Renders the editor to PNGs so the look can be checked without opening a host.
// Usage: BridgeUiSnapshot <outDir>
// Writes ui-live.png (capturing the running browser, if any) and ui-waiting.png.

#include <JuceHeader.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

static void runAudio (BrowserBridgeProcessor& p, int ms)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        buf.clear();
        p.processBlock (buf, midi);
        juce::Thread::sleep (10);
    }
}

static bool snap (BrowserBridgeProcessor& p, const juce::File& file)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    if (auto* e = dynamic_cast<BrowserBridgeEditor*> (ed.get()))
        e->refresh();
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && juce::PNGImageFormat().writeImageToStream (img, out);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());

    BrowserBridgeProcessor p;
    p.prepareToPlay (48000.0, 512);
    runAudio (p, 2500);
    bool ok = snap (p, dir.getChildFile ("ui-live.png"));

    p.setSourceIndex (6); // Vivaldi: not installed here, shows the waiting state
    runAudio (p, 300);
    ok = snap (p, dir.getChildFile ("ui-waiting.png")) && ok;

    p.releaseResources();
    std::printf (ok ? "snapshots written to %s\n" : "snapshot FAILED (%s)\n", dir.getFullPathName().toRawUTF8());
    return ok ? 0 : 1;
}
