# Browser Bridge

VST3 that pulls one app's audio (a browser by default) straight into an Ableton Live track.
No virtual cable, no driver: it uses Windows process loopback (Windows 10 2004+ / 11), so it
works while Live runs on ASIO.

## How it works
- `Source/ProcessLoopback.*` captures the chosen app's whole process tree (browsers play audio
  from a child "audio service" process, so the tree matters) at Live's sample rate.
- `Source/DriftResampler.h` bridges the Windows audio clock and the ASIO clock. A lock-free ring
  plus a critically damped PI loop steers the buffer to the target (default 40 ms) by resampling
  at most +/-0.3 %; real drift is usually under 0.02 %.
- The plugin adds the captured audio to the track's input, so it works on an empty audio track.
- Every second it re-finds the app, so closing and reopening the browser reconnects on its own.

## Use in Live
1. Put Browser Bridge on an empty audio track, pick the source (Auto finds the first open browser).
2. So you don't hear the browser twice (once direct, once through Live), send the browser's own
   output somewhere silent: Windows Settings > System > Sound > Volume mixer > the browser >
   Output device > "Line 1 (Virtual Audio Cable)". Capture still works; only Live plays it.
3. To record it on the same track: click ARM REC, press play or record in Live, stop when done.
   The take (Music\Browser Bridge Takes\BB Take NNN - bar N.wav) starts exactly on the bar line
   where playback began. Drag the take tile from the panel onto the track at that bar (grid snap on).
   Click the tile to open the folder. Live always records a track's input, before its plugins,
   which is why the plugin records its own takes.
4. To record it with Live's own record button on another track instead (source track stays silent):
   - Source track (Browser Bridge on it): Audio From "No Input", Audio To "Sends Only".
     It no longer reaches Main; the plugin still runs and feeds the tap below.
   - Record track: Audio From = the source track, tap "Post FX" (after the plugin, before the
     source track's fader, so its volume doesn't matter). Monitor "In" to hear it through this track.
   - Arm the record track and record as normal. Main then carries the audio once, only via this track.
   Checked in Live on 2026-09-26: Main meter matched the record track exactly with the source on Sends Only.

## Browser Bridge Instrument (record from another track, no routing tricks)
Not in the free download from v1.1 on (the effect's own take recorder covers recording); the source
stays here and builds with the rest, for anyone who wants it.

Same capture engine, built as an instrument with two outputs:
- Main: silent, so the instrument's own track never plays the browser.
- Record: the captured audio. Live switches this output on only while a track listens to it; while it
  is off the panel's LINK line says so (capture, meter and takes keep running). There is no fallback
  to Main: an earlier fallback put the audio on the instrument's own track in Live (2026-10-13).
- Checked in Live 12.4 on 2026-10-13 with real browser audio: instrument track 0.00, record track
  0.71, Main equal to the record track; route away and back also works.

In Live:
1. Drop Browser Bridge Instrument on a MIDI track. Leave its settings alone; it needs no clips.
2. On an audio track: Audio From = that MIDI track, then in the second chooser pick
   "Record-Browser Bridge Instrument" (checked in Live 12.4 on 2026-10-13: that is the exact name).
3. Monitor "In" to hear it, arm, record as normal.
The plugin's own ARM REC / take tile still work too.

## Build and verify
`rebuild.bat` builds both plugins, runs the tests and installs both.
- `BridgeEngineTests`: drift +/-1000 ppm, odd block sizes, stalls, backlogs, overflow.
- `BridgeRecorderTest`: take length, bar-line pad, level, disarm mid-take, no temp files left.
- `BridgeLoopbackTest`: real capture on this machine (include, exclude and silent cases).
- pluginval strictness 10 passed on 2026-10-13 for both plugins, GUI tests included, seeds 0x1, 0x2a, 0x5eed, 0x7.
- Static MSVC runtime: `dumpbin /dependents` lists only Windows system DLLs (checked 2026-10-13).

## Release
`python package/build_release.py` builds the sale folder in
`Desktop\DUBHANSOUND RELEASES\Browser Bridge v<version>` from the Release artefacts and the texts in
`package/` (README, LICENSE, THIRD-PARTY-NOTICES, Store listing). It refuses a plugin that needs the
VC++ runtime (check proven red on python314.dll), backs up an older package to `_superseded ...`,
then re-opens the zip and checks CRCs, every inner hash and that the shipped binaries equal the build.
Panel look: DUBHANSOUND house style (`Source/StudioLookAndFeel.h`, shared palette with PhiDuck).
The earlier Star Trek LCARS look was removed on 2026-10-13 before sale (CBS has had LCARS-style apps
taken down; it must not come back). Backup of the old source: `_backup-2026-10-13-before-restyle`.

## Licence
Free and open source. Copyright (C) 2026 DUBHANSOUND.
The VST3 plugin code is under the GNU Affero General Public License v3 or later (see `LICENSE`),
because it is built on JUCE under the AGPLv3. Signed release builds are free on
[dubhan.gumroad.com](https://dubhan.gumroad.com/).
