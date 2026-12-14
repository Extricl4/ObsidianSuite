# Obsidian Synth

The SIREN synth from Obsidian Suite as its own instrument: two wavetable oscillators with unison, sub and noise, seven
filters, amp and filter envelopes, an LFO and four characters. Play it from a DAW's piano roll, a MIDI keyboard or the
on-screen KEYS. A **VST3 instrument** and a **standalone app** for Windows. No effects on purpose: put your own reverb
and delay after it.

## Install

1. Open the repo's **Actions** tab, then **Obsidian Synth (Windows)**, then the newest green run.
2. Download **Obsidian-Synth-x.y.z-Windows** from the run's *Artifacts* box and unzip it.
3. App: run `Obsidian Synth.exe`. In the bar at the top, *Options → Audio/MIDI Settings* picks the sound card and a MIDI keyboard.
4. VST3: copy the `Obsidian Synth.vst3` folder to `C:\Program Files\Common Files\VST3`, then rescan in your DAW.
   It is an instrument: put it on an instrument / MIDI track.

The window needs the Microsoft Edge WebView2 Runtime, which is part of Windows 10 and 11.

If something in the window doesn't respond, the plugin keeps a short log of what it did and any errors in
`%APPDATA%\Obsidian Synth\log.txt` (paste `%APPDATA%\Obsidian Synth` into Explorer's address bar).

## Playing it

- **VOICE**: POLY (every note on its own, up to 16; set how many under the note display), MONO (one note at a time;
  let go of a key and it goes back to the one still held), LEGATO (MONO, and overlapping notes glide without a new attack).
- **GLIDE** slides between notes in MONO and LEGATO.
- **Pitch wheel** bends by the PITCH BEND range (±2, 7, 12 or 24); the **mod wheel** adds vibrato; the **sustain pedal**
  (CC 64) holds notes; CC 120 / 123 stop everything.
- Every setting is a DAW parameter (automation works, and every knob moves smoothly while notes play).

## The engine

`Source/DSP/Engine.*` plays the same sound as the browser preview (`ui/src/synth.js`), done properly for a real instrument:

| | |
|---|---|
| Polyphony | a voice per note, own envelopes, filter and LFO; voices are made once up front (nothing allocated while playing) |
| Oscillators | band-limited wavetables with up to 1024 harmonics (the preview stops at 63), mip-mapped and blended, SHAPE morphs smoothly |
| Filter | a zero-delay-feedback state-variable filter with exactly the preview's responses; stable however fast it moves |
| Drive | 2x oversampled with a polyphase halfband (~90 dB image rejection) |
| No clicks | stolen voices fade in 5 ms, retriggers start from where the envelope is, switches crossfade the playing voices over 20 ms |
| Safety | NaN / runaway guards in every voice and at the output, then the preview's glue compressor, limiter and soft clip |
| Timing | MIDI is played at the exact sample it arrives on |

`Tests/presets.json` holds the factory presets for the offline test (`Source/Tests/SynthTest.cpp`): a note and chords,
polyphony and stealing, click checks on a pure sine, MONO / LEGATO / pedal, every preset, a fuzz of random settings at
five sample rates, extreme settings, the saved state, speed and aliasing. GitHub runs it before every build.

After changing the UI: `python3 tools/make_ui.py`. After adding a setting: `python3 tools/gen_params.py`.

## Building

- Windows: `build_windows.bat` (Visual Studio 2022 with C++, CMake, nuget). JUCE 8.0.10 is downloaded by CMake.
- GitHub builds it on every push to the `siren` branch (`.github/workflows/obsidian-synth.yml`).
