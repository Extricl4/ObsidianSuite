; Obsidian Hub installer (Inno Setup 6). Built by GitHub Actions:
;   iscc /DAppVersion=0.1.0 /DBuild=12 /DSourceDir=<folder with the .vst3> ObsidianHub.iss
; Installs the VST3 where every DAW looks for it (C:\Program Files\Common Files\VST3).
; The instruments themselves are installed by the hub into %APPDATA%\Obsidian Hub\Instruments.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\ObsidianHub"
#endif
#ifndef Build
  #define Build "0"
#endif

[Setup]
AppId={{8E1F2C55-6B3A-4D7E-9C10-4A2B7D9E0F31}
AppName=Obsidian Hub
AppVersion={#AppVersion}
AppVerName=Obsidian Hub {#AppVersion} (build {#Build})
AppPublisher=Emil
AppPublisherURL=https://github.com/Extricl4/ObsidianSuite
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputBaseFilename=ObsidianHub-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=Obsidian Hub
Uninstallable=yes
CreateUninstallRegKey=yes
; a DAW that has the plugin open holds the .vst3: list it on "Preparing to install" and offer to close it
CloseApplicationsFilter=*.exe,*.dll,*.vst3

[Files]
Source: "{#SourceDir}\Obsidian Hub.vst3\*"; DestDir: "{commoncf64}\VST3\Obsidian Hub.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Obsidian Hub.vst3"

[Messages]
FinishedLabel=Obsidian Hub is installed. Rescan plugins in your DAW (in Cubase: Studio > VST Plug-in Manager > Rescan) and add it as an instrument track.
