# CERBERUS

A three-band bass rig in the style of Neural DSP's Parallax X, as a **VST3** and a **standalone app** (Windows).
The bass is split into three bands that are processed separately and mixed back together:

| Band | What happens | Controls |
|---|---|---|
| **Low** (below LOW PASS) | stays clean, evened out by an opto-style compressor (with look-ahead, so it catches the pick attack) | COMPRESSION, LOW PASS, LOW LEVEL |
| **Mid** | a drive, TYPE of your choice (TUBE by default) | MID DRIVE, MID LEVEL |
| **High** (above HIGH PASS) | a drive, TYPE of your choice (GRIND by default) | HIGH DRIVE, HIGH PASS, HIGH LEVEL |

Each drive module has a **TYPE** (the button next to MID / HIGH):
- **TUBE**: two-stage tube preamp with sag, warm.
- **OVERDRIVE**: a grindy bass overdrive pedal (Tube Screamer family, voiced for bass like a Darkglass): the clipped
  copy is added on top of the clean signal and only above ~350 Hz, so the lows stay solid and the grind sits in the mids.
- **GRIND**: diode + hard clipping with an anti-fizz dip: clank and growl.
- **FUZZ**: two-stage silicon fuzz with the classic scooped tone: a woolly wall.

**TRANSPOSE** (the wheel next to GATE): −12 to +12 semitones, a pitch shifter made for bass. It reads the bass back at the
new speed and splices on matching waveform cycles, and it lines up every pick attack, so notes stay exactly in tune and
on time and attacks stay punchy (no phasey smear like spectral shifters). Latency while it's on: ~11.5 ms going down,
14–44 ms going up (more the further up); 0 when it's off. It isn't part of presets: switching presets keeps your tuning.

Then an **EQUALIZER** (high pass, 250 / 500 / 1000 / 1500 Hz, low pass) and the **CAB** page:
two IR slots (six built-in cabs, or load your own .wav), A/B blend, six mics, mic position on the speaker and distance.
The drives run oversampled to ~384 kHz (8x at 44.1/48 kHz, 4x at 88.2/96, 2x at 176.4/192) with anti-aliased
clipping (ADAA), so even full drive stays clean of digital fizz. DRIVE adds grit, not volume: each circuit is measured when the plugin starts and its level put back
(a touch louder at the very top, like a real drive), so the band levels set the mix.
INPUT, a bass-tuned noise GATE (it hears each note ~1.4 ms early, so it never clips the pick attack,
and it learns your hum so it shuts cleanly after a note) and OUTPUT sit at the top, with factory presets
(Djent, Prog, Grit, Metal, Rock, Fuzz, Motown, Slow clean, Slap) and your own presets.

## Download
GitHub builds it on every push to the `cerberus` branch:
**Actions → "CERBERUS (Windows)" → newest green run → Artifacts → `CERBERUS-<version>-Windows`**.
It contains:
- `CERBERUS.vst3`: copy it to `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW (Cubase: Studio > VST Plug-in Manager).
- `CERBERUS.exe`: the standalone app. The gear at the top right opens the audio settings (pick your interface,
  e.g. *Focusrite USB ASIO*, and the input your bass is on). On first launch it picks ASIO by itself if a driver is installed.
- `sounds\`: a test bass played through every factory preset (made by the engine test), and
  `sounds\cab-irs\`: the six built-in cabs as .wav impulse responses.
- `test.log`: the engine test's report.

## Using it
- Knobs: drag up/down (Shift = fine), double-click = default, arrow keys work too.
- The L / M / H handles on the TONE page: drag sideways to move the crossovers, up/down for each band's level.
- A section's switch bypasses that band's processing (it then plays clean). All off = your bass as it came in.
- −12 dB on a band level is unity (it sits on the display's top line).
- Presets: the arrows step through them; SAVE AS names a new one; SAVE / DELETE work on your own presets.
  Your presets are kept on this PC (they are shared by the app and the VST3).
- The whole state (settings, your loaded IRs, the preset name) is saved with the DAW project.
- Latency: 65 samples at 48 kHz (~1.4 ms, from the oversampling), plus TRANSPOSE's while it's on; always reported to the DAW.
- Your own IRs are also copied to `%APPDATA%\CERBERUS\IRs`, so a user preset that uses one finds it again
  (a preset whose IR is gone plays the built-in cab and says so).
- Every knob can move while you play without clicks; a bounce/export starts on the exact settled sound.

## How it's built
- `ui/Main.dc.html` is the design (the canvas artboard "CERBERUS · UI v1"). `python3 tools/make_ui.py` turns it into
  `WebUI/index.html` (one self-contained page: Preact + htm, the Inter font) and `Tests/presets.json`.
  The same page runs on the canvas (by itself) and in the plugin (talking to the engine through `window.__JUCE__`).
- `Source/DSP/Engine.*` is the sound (bands, compressor, oversampling, EQ, cab); `Source/DSP/Drive.h` the four drive
  types; `Source/DSP/Transpose.h` the bass pitch shifter; `Source/DSP/CabModel.*` makes the cab IRs (built-in cabs: a tone curve plus the box's port, standing waves,
  cone break-up and reflections, turned into a minimum-phase IR; user IRs get a gentle mic/position correction);
  `Source/DSP/Gate.h` is the Obsidian gate tuned for bass.
- `Source/PluginEditor.*` is the window (WebView2) and the bridge: native function `cerberusCall`, event `cerb`.
- `Source/Standalone/StandaloneApp.cpp` is the app (no JUCE options bar, input never muted, ASIO first).
- `Source/Tests/CerberusTest.cpp` is the offline engine test CI runs: `CerberusTest <out folder> [presets.json]`.
  Besides levels and safety it checks the sound: aliasing at full drive, drive adds distortion but not loudness,
  the compressor evens out the notes without attack spikes, presets within a few dB of each other, and stress
  cases: every control moved while a note rings (no clicks), a bounce's first 150 ms, 44.1–192 kHz, NaN/Inf
  input, DC, the gate over hum, long silences (CPU), IR resampling, the IR library, host reset; every drive TYPE on both
  bands (loudness, distortion, aliasing, DC, click-free switching); TRANSPOSE −12..+12 (every note in tune, every attack
  exactly on the reported latency, nothing left by the splices, switching on/off while playing, bounces).
- Set `CERBERUS_UITEST=<report file>` and start the app to check the page ↔ engine link (it writes a report and quits).

Build locally (Windows): `build_windows.bat`, or `cmake -B build -A x64` then `cmake --build build --config Release`.
