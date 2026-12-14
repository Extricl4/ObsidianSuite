; Obsidian Synth installer (Inno Setup 6). Built by GitHub Actions:
;   iscc /DAppVersion=0.1.0 /DBuild=12 /DSourceDir=<folder with the .vst3> ObsidianSynth.iss
; Installs the VST3 where every DAW looks for it (C:\Program Files\Common Files\VST3).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\ObsidianSynth"
#endif
#ifndef Build
  #define Build "0"
#endif

[Setup]
AppId={{B4C6D8E0-1A2B-4C3D-8E9F-0A1B2C3D4E5F}
AppName=Obsidian Synth
AppVersion={#AppVersion}
AppVerName=Obsidian Synth {#AppVersion} (build {#Build})
AppPublisher=Emil
AppPublisherURL=https://github.com/Extricl4/ObsidianSuite
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputBaseFilename=ObsidianSynth-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=Obsidian Synth
Uninstallable=yes
CreateUninstallRegKey=yes
; a DAW that has the plugin open holds the .vst3: list it on "Preparing to install" and offer to close it
CloseApplicationsFilter=*.exe,*.dll,*.vst3

[Files]
Source: "{#SourceDir}\Obsidian Synth.vst3\*"; DestDir: "{commoncf64}\VST3\Obsidian Synth.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Obsidian Synth.vst3"

[Messages]
FinishedLabel=Obsidian Synth is installed. Rescan plugins in your DAW (in Cubase: Studio > VST Plug-in Manager > Rescan) and add it as an instrument track.
