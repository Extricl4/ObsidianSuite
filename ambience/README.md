# Obsidian Ambience

AETHER from Obsidian Amp Suite as its own **VST3 instrument**: noise beds, drones you play from your
piano roll or a MIDI keyboard, events (glass, chimes, heartbeats, whispers...), and a huge space with
shimmer and freeze. VST3 only (no standalone app, no audio settings: your DAW does that).

## Install (Windows)
Run `ObsidianAmbience-<version>-Setup.exe` from the newest **ambience-build-<n>** release, or unzip the
VST3 zip into `C:\Program Files\Common Files\VST3`. Rescan plugins in your DAW (Cubase: Studio > VST
Plug-in Manager > Rescan) and add **Obsidian Ambience** as an instrument track.

## Playing it
* **DRONE · MIDI** (on by default): the drone plays the keys you hold and fades out when you let go
  (about 4 s, while the space rings on). Off: it hangs on **KEY** by itself, like in the Suite.
* **VOICE**: **POLY** - one key plays the **CHORD** you picked on it, two or more keys are your own chord
  (the newest four); **MONO** - the newest key, with the CHORD; **LEGATO** - like mono, but it glides from
  key to key without bowing / breathing again.
* **Velocity** sets how loud the drone comes in, the **mod wheel** adds motion (vibrato, swell), **pitch
  bend** is +-2 semitones, the **sustain pedal** holds what you let go.
* **KEY / SCALE** (top bar): the drone's key when MIDI is off, and the key the melodic events (chimes, harp,
  shimmer, music box, kalimba...) play in. While you play, they follow the chord you hold.
* **CHARACTER**: CLEAN, ANALOG (warm drive, drift), 8-BIT (chiptune grit), VHS (wow, flutter, hiss, a narrow band).
* The bed and the events play on their own. **SCENES**, **SUMMON** and **MUTATE** work as in the Suite
  (a scene never switches MIDI off).
* The output sits at mixing level for a pad (about -18 LUFS) with a limiter at about -1 dBFS.

## How it's built
* Engine: `../plugin/Source/DSP/Atmos.h` (shared with the Suite) with `midiPlay` set; `Source/Character.h`
  and `Source/OutputStage.h` after it. Parameters: AETHER's table (`atm.*`, same ids as the Suite, so scenes
  carry over), `syn.key`, `syn.scale`, `syn.tune`, `amb.voice`, `amb.char` (`Source/AmbienceParams.h`).
* Window: the shared page (`../ui/src`, AETHER's page with `window.OBS_AMBIENCE` set) built into
  `WebUI/obsidian-ambience.html` by `python ambience/tools/build_ui.py`, joined to the engine by
  `WebUI/ambience-bridge.js` (one native function, real values; see the top of that file).
* Build: `cmake -S ambience -B build-amb -A x64 -DJUCE_WEBVIEW2_PACKAGE_LOCATION=<nuget folder>` then
  `cmake --build build-amb --config Release --target ObsidianAmbience_VST3`. CI: `.github/workflows/ambience.yml`.
* Test: `AmbienceTest <folder> [--clips]` plays MIDI through the plugin without a host: the drone waits for
  keys and fades, POLY / MONO / LEGATO pick the right notes, the pedal holds, every voice and CHARACTER plays
  clean and level, random settings stay under 0 dBFS, state survives save / load, CPU. `--clips` writes WAVs.
* Linux builds are for development: the window's WebKit page does not show inside a plugin host there.
