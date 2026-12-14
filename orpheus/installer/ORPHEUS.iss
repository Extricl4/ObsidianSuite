; ORPHEUS installer (Inno Setup 6). Built by GitHub Actions:
;   iscc /DAppVersion=0.1.0 /DBuild=12 /DSourceDir=<folder with the .vst3> ORPHEUS.iss
; Installs the VST3 where every DAW looks for it (C:\Program Files\Common Files\VST3).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\ORPHEUS"
#endif
#ifndef Build
  #define Build "0"
#endif

[Setup]
AppId={{C7D9E1F3-2B4C-4D5E-9F0A-1B2C3D4E5F60}
AppName=ORPHEUS
AppVersion={#AppVersion}
AppVerName=ORPHEUS {#AppVersion} (build {#Build})
AppPublisher=Emil
AppPublisherURL=https://github.com/Extricl4/ObsidianSuite
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputBaseFilename=ORPHEUS-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=ORPHEUS
Uninstallable=yes
CreateUninstallRegKey=yes
; a DAW that has the plugin open holds the .vst3: list it on "Preparing to install" and offer to close it
CloseApplicationsFilter=*.exe,*.dll,*.vst3

[Files]
Source: "{#SourceDir}\ORPHEUS.vst3\*"; DestDir: "{commoncf64}\VST3\ORPHEUS.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\ORPHEUS.vst3"

[Messages]
FinishedLabel=ORPHEUS is installed. Rescan plugins in your DAW (in Cubase: Studio > VST Plug-in Manager > Rescan) and add it as an instrument track.
