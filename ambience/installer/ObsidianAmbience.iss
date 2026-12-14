; Obsidian Ambience installer (Inno Setup 6). Built by .github/workflows/ambience.yml:
;   iscc /DAppVersion=0.1.0 /DBuild=12 /DSourceDir=<folder with the .vst3> ObsidianAmbience.iss
; Installs the VST3 where every DAW looks for it (C:\Program Files\Common Files\VST3).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\ObsidianAmbience"
#endif
#ifndef Build
  #define Build "0"
#endif

[Setup]
AppId={{3C7B2A91-0D4E-4F6A-8B21-AE0B1A7B1E55}
AppName=Obsidian Ambience
AppVersion={#AppVersion}
AppVerName=Obsidian Ambience {#AppVersion} (build {#Build})
AppPublisher=Emil
AppPublisherURL=https://github.com/Extricl4/ObsidianSuite
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputBaseFilename=ObsidianAmbience-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=Obsidian Ambience
Uninstallable=yes
CreateUninstallRegKey=yes
; a DAW that has the plugin open holds the .vst3: list it on "Preparing to install" and offer to close it
CloseApplicationsFilter=*.exe,*.dll,*.vst3

[Files]
Source: "{#SourceDir}\Obsidian Ambience.vst3\*"; DestDir: "{commoncf64}\VST3\Obsidian Ambience.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Obsidian Ambience.vst3"

[Messages]
FinishedLabel=Obsidian Ambience is installed. Rescan plugins in your DAW (in Cubase: Studio > VST Plug-in Manager > Rescan) and add it as an instrument track.
