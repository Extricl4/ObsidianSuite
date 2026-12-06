# CERBERUS

A three-band bass rig in the style of Neural DSP's Parallax X, as a **VST3** and a **standalone app** (Windows).
The bass is split into three bands that are processed separately and mixed back together:

| Band | What happens | Controls |
|---|---|---|
| **Low** (below LOW PASS) | stays clean, held steady by a bus compressor | COMPRESSION, LOW PASS, LOW LEVEL |
| **Mid** | tube-style drive (4x oversampled) | MID DRIVE, MID LEVEL |
| **High** (above HIGH PASS) | hard clipper for grind and clank (4x oversampled) | HIGH DRIVE, HIGH PASS, HIGH LEVEL |

Then an **EQUALIZER** (high pass, 250 / 500 / 1000 / 1500 Hz, low pass) and the **CAB** page:
two IR slots (six built-in cabs, or load your own .wav), A/B blend, six mics, mic position on the speaker and distance.
INPUT, a bass-tuned noise GATE and OUTPUT sit at the top, with factory presets
(Djent, Prog, Metal, Rock, Fuzz, Motown, Slow clean, Slap) and your own presets.

## Download
GitHub builds it on every push to the `cerberus` branch:
**Actions → "CERBERUS (Windows)" → newest green run → Artifacts → `CERBERUS-<version>-Windows`**.
It contains:
- `CERBERUS.vst3`: copy it to `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW (Cubase: Studio > VST Plug-in Manager).
- `CERBERUS.exe`: the standalone app. The gear at the top right opens the audio settings (pick your interface,
  e.g. *Focusrite USB ASIO*, and the input your bass is on). On first launch it picks ASIO by itself if a driver is installed.
- `sounds\`: a test bass played through every factory preset (made by the engine test).
- `test.log`: the engine test's report.

## Using it
- Knobs: drag up/down (Shift = fine), double-click = default, arrow keys work too.
- The L / M / H handles on the TONE page: drag sideways to move the crossovers, up/down for each band's level.
- A section's switch bypasses that band's processing (it then plays clean). All off = your bass as it came in.
- −12 dB on a band level is unity (it sits on the display's top line).
- Presets: the arrows step through them; SAVE AS names a new one; SAVE / DELETE work on your own presets.
  Your presets are kept on this PC (they are shared by the app and the VST3).
- The whole state (settings, your loaded IRs, the preset name) is saved with the DAW project.
- Latency: 61 samples at 48 kHz (~1.3 ms, from the oversampling), reported to the DAW.

## How it's built
- `ui/Main.dc.html` is the design (the canvas artboard "CERBERUS · UI v1"). `python3 tools/make_ui.py` turns it into
  `WebUI/index.html` (one self-contained page: Preact + htm, the Inter font) and `Tests/presets.json`.
  The same page runs on the canvas (by itself) and in the plugin (talking to the engine through `window.__JUCE__`).
- `Source/DSP/Engine.*` is the sound; `Source/DSP/CabModel.*` makes the cab IRs (built-in cabs are tone curves turned
  into minimum-phase IRs; user IRs get a gentle mic/position correction); `Source/DSP/Gate.h` is the Obsidian gate tuned for bass.
- `Source/PluginEditor.*` is the window (WebView2) and the bridge: native function `cerberusCall`, event `cerb`.
- `Source/Standalone/StandaloneApp.cpp` is the app (no JUCE options bar, input never muted, ASIO first).
- `Source/Tests/CerberusTest.cpp` is the offline engine test CI runs: `CerberusTest <out folder> [presets.json]`.
- Set `CERBERUS_UITEST=<report file>` and start the app to check the page ↔ engine link (it writes a report and quits).

Build locally (Windows): `build_windows.bat`, or `cmake -B build -A x64` then `cmake --build build --config Release`.
