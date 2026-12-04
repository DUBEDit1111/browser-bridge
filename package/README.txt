Browser Bridge v1.0
===================

WHAT IT IS
Browser Bridge puts the sound of another app, your web browser by default,
straight into Ableton Live or any other VST3 host. No virtual cable and no
extra driver: it uses the per-app audio capture built into Windows, so it
works while your DAW runs on ASIO.

Two plugins come in this download:

- Browser Bridge (audio effect). Put it on an empty audio track. The app's
  audio plays on that track, and its own record button writes takes that
  start exactly on the bar line.

- Browser Bridge Instrument. Put it on a MIDI track. That track stays
  silent; the app's audio comes out of a second output named "Record",
  which any audio track can pick as its input and record with the host's
  normal record button.

Both plugins follow the app: close and reopen the browser and they reconnect
by themselves within a few seconds. A drift-corrected buffer keeps the app's
audio in step with your audio interface, so long recordings do not slip or
click.

NEEDS
- 64-bit Windows 10 (version 2004 or newer) or Windows 11
- A VST3 host. Tested in Ableton Live 12.
- No Visual C++ Redistributable install. The runtime is built in.

INSTALL
1. Close your DAW.
2. Copy both bundles, "Browser Bridge.vst3" and "Browser Bridge Instrument.vst3",
   into C:\Program Files\Common Files\VST3 (create the VST3 folder if it is
   missing).
3. Open your DAW and rescan plug-ins. In Live: Options > Preferences >
   Plug-Ins > Rescan.

HEAR IT ONCE, NOT TWICE
The app keeps playing through its own output while Browser Bridge copies it
into your DAW. If both reach your speakers you hear it twice, slightly
apart. Send the browser to an output you are not listening to:
Windows Settings > System > Sound > Volume mixer > your browser >
Output device > any device you do not monitor (for example your monitor's
HDMI speakers turned down). Capture keeps working; only your DAW plays it.

USE THE EFFECT (record on the same track)
1. Put Browser Bridge on an empty audio track.
2. Pick the Source. "Auto" finds the first open browser.
3. Play something in the browser. LINK shows "Connected" and the meter moves.
4. To record: click ARM REC, then press play or record in Live, and stop when
   done. The take is saved to Music\Browser Bridge Takes and starts on the
   bar line where playback began. Drag the take tile from the panel onto the
   track at the bar it shows (grid snap on). Click the tile to open the
   folder.
   Why its own recorder: Live records a track's input before its plugins, so
   Live's record button on this track would not catch the plugin's audio.

USE THE INSTRUMENT (record on another track)
1. Put Browser Bridge Instrument on a MIDI track. It needs no clips or notes.
2. On an audio track, set Audio From to that MIDI track, then in the second
   menu pick "Record-Browser Bridge Instrument".
3. Set that audio track's Monitor to In to hear it, arm it, and record as
   normal.

CONTROLS
- Source: which app to capture. Auto (first open browser), Opera / Opera GX,
  Chrome, Edge, Firefox, Brave, Vivaldi, Arc, Zen, Spotify, Discord, or
  All apps except your DAW. Browsers play sound from a helper
  process; Browser Bridge follows the whole process family, so every tab is
  included.
- Gain: -60 to +12 dB, the level of the captured audio. Smoothed, no zipper.
- Buffer: 10 to 250 ms, the safety margin between the app and your DAW.
  40 ms suits most systems. Raise it if DROPOUTS counts up. The captured
  audio arrives this much later than the app plays it.
- ARM REC and the take tile: the built-in take recorder (see above).
- LINK: connection state, the current buffer, the clock drift being
  corrected (in parts per million) and a dropout counter.

GOOD TO KNOW
- Only the chosen app is captured. Your DAW's own output is never fed back.
- Some streaming services protect their audio, and some apps go silent when
  muted. If LINK says Connected but the meter stays still, that is the app,
  not the plugin.
- Only record audio you have the right to record. Copyright in what you
  capture stays with its owner.

SUPPORT
artist@dubhansound.com

FREE AND OPEN SOURCE
Browser Bridge is free. The source code is public under the GNU AGPL v3:
https://github.com/DUBEDit1111/browser-bridge
Copy it, share it, change it. If you share a changed version, share its
source too. The plugins are signed by DUBHANSOUND's code-signing certificate.

Licence: see LICENSE.txt. Open-source notices: see THIRD-PARTY-NOTICES.txt.
VST is a trademark of Steinberg Media Technologies GmbH. Ableton and Live
are trademarks of Ableton AG. Windows is a trademark of Microsoft
Corporation. Browser and app names are trademarks of their owners.
DUBHANSOUND is not affiliated with any of them.
