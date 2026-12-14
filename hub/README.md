# Obsidian Hub

One VST3 instrument that holds all of Emil's Obsidian instruments, like Kontakt or SINE Player:
add **Obsidian Hub** as an instrument track, pick an instrument from the **LIBRARY**, and play it from
the piano roll. The hub installs the instruments and keeps them up to date by itself.

| Instrument | What it is | Releases |
|---|---|---|
| Obsidian Synth | SIREN on its own | `synth-build-<n>` (branch `siren`) |
| Obsidian Ambience | AETHER's atmospheres | `ambience-build-<n>` (branch `ambience`) |
| ORPHEUS | SIREN + gliding chord lines | `orpheus-build-<n>` (branch `orpheus`) |
| Thallstep | hardstyle / dubstep / thall sounds | `thallstep-build-<n>` (branch `thallstep`) |

## Using it
- **INSTALL** downloads the newest build from GitHub into `%APPDATA%\Obsidian Hub\Instruments` (no admin needed) and opens it.
- **OPEN** loads it. The top bar shows what's loaded; click it or **LIBRARY** to go back to the list.
- When a newer build is out the card says **UPDATE**. Updating while the instrument is loaded swaps it in place and keeps your sound.
- **INSTALL IN DAW TOO / UPDATE DAW COPY** runs the instrument's own installer, for the separate copy a DAW loads without the hub.
- **UPDATE HUB** (top bar) appears when a newer hub is out and runs its installer.
- **ADD FROM FILE** installs a `.zip` or `.vst3` you downloaded yourself.
- Projects save the instrument and its sound. A project whose instrument isn't installed keeps the sound and tells you to install it.

Every version lives in its own folder, so an update never overwrites a plugin a DAW has open; the two newest are kept.

## How updates work
The hub reads `hub/catalog.json` from the `hub` branch (new instruments show up without a new hub) and
GitHub's release list. For each instrument, the release `<tag><n>` with the highest `n` that has a
`*-Windows-VST3.zip` is the newest. Only files from this repo's releases are downloaded, and their SHA-256
(from the `<!-- hub ... -->` block in the release notes) must match. Instrument releases are pre-releases,
so Obsidian Amp Suite's own UPDATE never picks them up.

**Adding an instrument:** give its workflow a publish step like `.github/workflows/thallstep.yml` (zip with
the `.vst3` at the top, Setup.exe, the checksum block, `--prerelease`), then add it to `catalog.json` on the `hub` branch.

## Building
`cmake -S hub -B build -A x64 && cmake --build build --config Release --target ObsidianHub_VST3 HubTest`.
`HubTest <id>=<zip or .vst3> ... [--network]` installs, loads, plays, saves/reopens and updates each instrument without a DAW.
CI (`.github/workflows/hub.yml`) runs it on the newest release of every instrument.
