; Thallstep installer (Inno Setup 6). Built by GitHub Actions:
;   iscc /DAppVersion=0.1.0 /DBuild=12 /DSourceDir=<folder with the .vst3> Thallstep.iss
; Installs the VST3 where every DAW looks for it (C:\Program Files\Common Files\VST3).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\Thallstep"
#endif
#ifndef Build
  #define Build "0"
#endif

[Setup]
AppId={{5A9D7E21-3C4B-4F8A-A6E2-91B0C3D4E5F6}
AppName=Thallstep
AppVersion={#AppVersion}
AppVerName=Thallstep {#AppVersion} (build {#Build})
AppPublisher=Emil
AppPublisherURL=https://github.com/Extricl4/ObsidianSuite
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputBaseFilename=Thallstep-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=Thallstep
Uninstallable=yes
CreateUninstallRegKey=yes
; a DAW that has the plugin open holds the .vst3: list it on "Preparing to install" and offer to close it
CloseApplicationsFilter=*.exe,*.dll,*.vst3

[Files]
Source: "{#SourceDir}\Thallstep.vst3\*"; DestDir: "{commoncf64}\VST3\Thallstep.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Thallstep.vst3"

[Messages]
FinishedLabel=Thallstep is installed. Rescan plugins in your DAW (in Cubase: Studio > VST Plug-in Manager > Rescan) and add it as an instrument track.
