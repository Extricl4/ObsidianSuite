# OBSIDIAN

One amp: the Omega Ampworks Granophyre, played by 9 NAM captures from 5 capture packs, built into the plugin.
VST3 for your DAW, plus OBSIDIAN.exe to play without a DAW. Separate from Obsidian Amp Suite.

## Install
- **VST3:** copy `OBSIDIAN.vst3` (the whole folder) to `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW.
- **App:** run `OBSIDIAN.exe`. The first time, it picks your ASIO driver if you have one (e.g. Focusrite USB ASIO).
  The gear button (top right of the window) opens the audio settings. Your guitar goes into input 1.
- The window needs the Microsoft Edge WebView2 Runtime, which is part of Windows 11.

## The window
The amp head in a plain grey frame. The round button top left turns OBSIDIAN on and off (the same as the amp's
POWER switch: off passes your dry guitar through). Hover the CAPTURE selector to see which capture and boost play.

## The controls
| Control | What it does |
|---|---|
| **CAPTURE** I–V | Picks the amp. I tonecast's head, II devyriffs' EL34, III matty's 6L6/EL34 combo (amp only, played through the built-in 4x12), IV tonecast's KT66 head with its 4x12, V hiagogtr's rig (full rigs, cab included). Click for the next one, right-click for the one before. |
| **HIGH / LOW** | LOW is the plain amp. HIGH puts a boost in front: on I and IV it's the real boosted captures (Blower Box / Plumes M2, Nephilim Tight / Beefy). II, III and V came without boosted captures, so they get a boost modelled on those (fitted to the real captures). |
| **VOICE** UPPER / LOWER | With HIGH: the upper-mid boost (tight) or the low-mid one (beefy). With LOW: as captured, or fuller low mids. |
| **GAIN** | How hard the amp is driven (−12 to +12 dB into the capture). |
| **BASS, MID, TREBLE** | Tone stack (120 Hz, 650 Hz, 3 kHz). 5 = as captured. |
| **DEPTH** | Low resonance (90 Hz). |
| **DETAIL** | Presence (5.5 kHz). |
| **LEVEL**, **MASTER** | Output volume (±12 dB and ±15 dB). 5 = as captured. |
| **ACTIVE / POWER** | Amp on or off. Off passes your dry guitar through. |
| **Cab** (DAW parameter, on by default) | The built-in Mesa 4x12 for the amp-only captures. Turn it off in your DAW's parameter list to use your own IR loader after OBSIDIAN. Full rigs (IV, V) keep their own cab. |

Every setting is level matched, so switching doesn't jump in volume. Switching while you play crossfades, so it never clicks.
Everything can be automated from your DAW and is saved with your project.

## The captures
| | File | By |
|---|---|---|
| I | Head / Head with Blower Box / Head with Plumes M2 | tonecast |
| II | EL34 | devyriffs |
| III | 6L6-EL34 combo | matty |
| IV | KT66 412 rig / with Nephilim Tight / with Nephilim Beefy | tonecast |
| V | Rig | hiagogtr |

Cab IR: Mesa 4x12, SM57 (from Obsidian Amp Suite's cab collection).
NAM: NeuralAmpModelerCore (MIT). Framework: JUCE 8.

## Build
`build_windows.bat` (Visual Studio 2022, CMake 3.24+), or push to the `obsidian-amp` branch and GitHub builds it
(.github/workflows/obsidian-amp.yml). `ObsidianTest` checks every switch setting, every knob, POWER, CAB,
switching while playing, other sample rates and saved state. `tools/make_ui.py` rebuilds the window from `Face/`.
