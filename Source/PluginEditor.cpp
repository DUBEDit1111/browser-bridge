#include "PluginEditor.h"

using namespace studio;

namespace
{
constexpr int W = 640, H = 396, M = 12;
constexpr int headerH = 44;
constexpr int meterW = 40;
constexpr int rowH = 28, rowGap = 12, labelX = M + 16, labelW = 84;

// Panel areas.
const juce::Rectangle<int> captureArea { M, headerH + 6, W - 2 * M - meterW - 10, 192 };
const juce::Rectangle<int> statusArea { M, captureArea.getBottom() + 10, captureArea.getWidth(), H - M - captureArea.getBottom() - 10 };
const juce::Rectangle<int> meterArea { W - M - meterW, captureArea.getY(), meterW, statusArea.getBottom() - captureArea.getY() };

juce::String clock (double seconds)
{
    const int s = (int) seconds;
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
} // namespace

void RecButton::setState (bool isArmed, bool isRecording, double seconds, int blinkTick)
{
    if (isArmed == armed && isRecording == recording && (int) seconds == (int) secs && ! isRecording)
        return;
    armed = isArmed;
    recording = isRecording;
    secs = seconds;
    tick = blinkTick;
    repaint();
}

void RecButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool blinkOn = (tick / 10) % 2 == 0;
    juce::String text = "ARM REC";
    auto fill = bg, outline = isMouseOver() ? rec.brighter (0.3f) : rec.withAlpha (0.7f), dot = rec, textColour = cream;
    if (recording)
    {
        fill = blinkOn ? rec : rec.darker (0.5f);
        dot = live;
        textColour = live;
        text = "REC " + clock (secs);
    }
    else if (armed)
    {
        fill = rec.darker (0.6f);
        text = "ARMED";
    }
    g.setColour (fill);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setColour (dot);
    g.fillEllipse (r.getX() + 12.0f, r.getCentreY() - 5.0f, 10.0f, 10.0f);
    g.setColour (textColour);
    g.setFont (font (14.0f, true));
    g.drawText (text, r.withTrimmedLeft (26.0f), juce::Justification::centred);
}

void TakeTile::setTake (const TakeRecorder::Take& t, bool isArmed)
{
    if (t.file == take.file && isArmed == armed)
        return;
    take = t;
    armed = isArmed;
    setMouseCursor (take.file.existsAsFile() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void TakeTile::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setFont (font (14.0f));
    if (! take.file.existsAsFile())
    {
        g.setColour (line);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        g.setColour (muted);
        g.drawText (armed ? "Press play in Live to record" : "Arm, then play Live", r, juce::Justification::centred);
        return;
    }
    g.setColour (isMouseOver() ? goldDim.brighter (0.2f) : goldDim);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (gold);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    auto text = "Take " + juce::String (take.number).paddedLeft ('0', 3);
    if (take.bar > 0)
        text << "  /  bar " << take.bar;
    text << "  /  " << clock (take.seconds) << "   drag to track";
    g.setColour (live);
    g.drawText (text, r.reduced (10.0f, 0.0f), juce::Justification::centred);
}

void TakeTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! take.file.existsAsFile() || e.getDistanceFromDragStart() < 5)
        return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ take.file.getFullPathName() }, false, this);
}

void TakeTile::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging && e.mouseWasClicked() && take.file.existsAsFile())
        take.file.revealToUser();
    dragging = false;
}

BrowserBridgeEditor::BrowserBridgeEditor (BrowserBridgeProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&laf);

    int id = 1;
    for (const auto& s : BrowserBridgeProcessor::sources())
        source.addItem (s.label, id++);
    source.setSelectedId (proc.getSourceIndex() + 1, juce::dontSendNotification);
    source.onChange = [this] { proc.setSourceIndex (source.getSelectedId() - 1); };
    source.setTooltip ("Which app to pull audio from.");
    addAndMakeVisible (source);

    for (auto* s : { &gain, &latency })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setVelocityBasedMode (false);
        addAndMakeVisible (*s);
    }
    gain.setTooltip ("Level of the captured app audio.");
    latency.setTooltip ("Safety buffer between the app and Live. Raise it if you hear dropouts.");
    gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "gain", gain);
    latencyAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "latency", latency);

    recButton.onClick = [this] { proc.recorder.setArmed (! proc.recorder.isArmed()); refresh(); };
    recButton.setTooltip ("Arm, then press play or record in Live. The take starts on the bar line where playback began.");
    recButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    takeTile.setTooltip ("Drag onto a track at the bar shown (grid snap on). Click to open the takes folder.");
    addAndMakeVisible (recButton);
    addAndMakeVisible (takeTile);

    setSize (W, H);
    refresh();
    startTimerHz (20);
}

BrowserBridgeEditor::~BrowserBridgeEditor() { setLookAndFeel (nullptr); }

void BrowserBridgeEditor::refresh()
{
    status = proc.getStatus();
    meterDb = juce::jmax (juce::Decibels::gainToDecibels (status.peak, -60.0f), meterDb - 1.5f);
    ++tick;
    const auto& recorder = proc.recorder;
    recButton.setState (recorder.isArmed(), recorder.isRecording(), recorder.recordedSeconds(), tick);
    takeTile.setTake (recorder.lastTake(), recorder.isArmed());
    repaint();
}

void BrowserBridgeEditor::resized()
{
    const int x = labelX + labelW;
    const int right = captureArea.getRight() - 16;
    int y = captureArea.getY() + 32;
    source.setBounds (x, y, right - x, rowH);
    y += rowH + rowGap;
    gain.setBounds (x, y, right - x, rowH);
    y += rowH + rowGap;
    latency.setBounds (x, y, right - x, rowH);
    y += rowH + rowGap;
    recButton.setBounds (x, y, 130, rowH);
    takeTile.setBounds (recButton.getRight() + 10, y, right - recButton.getRight() - 10, rowH);
}

void BrowserBridgeEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    // header: product name left, what this build does right
    g.setColour (gold);
    g.setFont (font (24.0f, true));
    g.drawText ("BROWSER BRIDGE", M + 4, 8, 260, 30, juce::Justification::centredLeft);
    g.setColour (muted);
    g.setFont (font (13.0f));
    g.drawText (BrowserBridgeProcessor::usesRecordOutput() ? "instrument  /  audio on the Record output, this track stays silent"
                                                           : "app audio into this track",
                W / 2 - 40, 8, W / 2 + 40 - M - 4, 30, juce::Justification::centredRight);

    section (g, captureArea.toFloat(), "CAPTURE");
    g.setFont (font (14.0f, true));
    g.setColour (cream);
    const juce::Component* rows[] = { &source, &gain, &latency, &recButton };
    const char* names[] = { "Source", "Gain", "Buffer", "Record" };
    for (int i = 0; i < 4; ++i)
        g.drawText (names[i], labelX, rows[i]->getY(), labelW - 8, rowH, juce::Justification::centredLeft);

    paintStatus (g);
    paintMeter (g);
}

void BrowserBridgeEditor::paintStatus (juce::Graphics& g)
{
    using State = bridge::ProcessLoopback::State;
    section (g, statusArea.toFloat(), "LINK");

    const auto app = status.appName;
    juce::String headline, detail;
    juce::Colour c;
    switch (status.state)
    {
        case State::running:
            headline = "Connected to " + app;
            c = live;
            break;
        case State::connecting:
            headline = "Connecting to " + app;
            c = gold;
            break;
        case State::failed:
            headline = "Connection failed: " + app;
            detail = "Windows error 0x" + juce::String::toHexString ((int) status.error).toUpperCase() + ". Retrying every second.";
            c = warn;
            break;
        case State::idle:
        default:
            headline = "Waiting for " + app;
            detail = "Start playback in the app. It connects by itself.";
            c = muted;
            break;
    }

    // Instrument: connected, but the host has not switched the Record output on, so no track hears it.
    const bool recordOff = BrowserBridgeProcessor::usesRecordOutput() && ! status.recordOutputOn;
    if (status.state == State::running && recordOff)
    {
        c = warn;
        detail = "Record output is off. On an audio track pick Record-Browser Bridge Instrument.";
    }

    const auto inner = statusArea.reduced (16, 0);
    const int y = statusArea.getY() + 32;
    g.setColour (c);
    g.fillEllipse ((float) inner.getX(), y + 9.0f, 10.0f, 10.0f);
    g.setFont (font (18.0f, true));
    g.drawText (headline, inner.getX() + 18, y, inner.getWidth() - 18, 28, juce::Justification::centredLeft);

    const int py = y + 42;
    if (status.state != State::running || recordOff)
    {
        g.setColour (muted);
        g.setFont (font (14.0f));
        g.drawText (detail, inner.getX(), py, inner.getWidth(), 26, juce::Justification::centredLeft);
        return;
    }

    const juce::String names[] = { "BUFFER", "DRIFT", "DROPOUTS" };
    const juce::String values[] = { juce::String (juce::roundToInt (status.bufferMs)) + " ms",
                                    juce::String (status.driftPpm >= 0 ? "+" : "") + juce::String (juce::roundToInt (status.driftPpm)) + " ppm",
                                    juce::String ((juce::int64) status.dropouts) };
    const float pw = (inner.getWidth() - 16.0f) / 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        const juce::Rectangle<float> r (inner.getX() + i * (pw + 8.0f), (float) py, pw, 40.0f);
        g.setColour (bg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        g.setColour (muted);
        g.setFont (font (11.0f, true));
        g.drawText (names[i], r.withHeight (18.0f).translated (0.0f, 3.0f), juce::Justification::centred);
        g.setColour (i == 2 && status.dropouts > 0 ? warn : cream);
        g.setFont (font (15.0f));
        g.drawText (values[i], r.withTrimmedTop (18.0f), juce::Justification::centred);
    }
}

void BrowserBridgeEditor::paintMeter (juce::Graphics& g)
{
    section (g, meterArea.toFloat(), {});
    const auto bar = meterArea.toFloat().reduced (12.0f, 14.0f).withTrimmedBottom (18.0f);
    g.setColour (bg);
    g.fillRect (bar);
    const float level = juce::jlimit (0.0f, 1.0f, (meterDb + 60.0f) / 60.0f);
    const auto lit = bar.withTop (bar.getBottom() - bar.getHeight() * level);
    g.setColour (meterDb > -3.0f ? warn : gold);
    g.fillRect (lit);
    g.setColour (muted);
    g.setFont (font (11.0f, true));
    g.drawText ("IN", meterArea.toFloat().removeFromBottom (24.0f), juce::Justification::centred);
}
