@echo off
rem Obsidian Synth: builds the VST3 and the app with the newest Visual Studio (2022, "Desktop development with C++").
rem The WebView2 SDK is fetched with nuget (https://www.nuget.org/downloads: put nuget.exe next to this file or on PATH).
cd /d "%~dp0"
if not exist build\webview2 nuget install Microsoft.Web.WebView2 -Version 1.0.1901.177 -OutputDirectory build\webview2 -NonInteractive
cmake -B build -A x64 -DJUCE_WEBVIEW2_PACKAGE_LOCATION="%~dp0build\webview2" || goto :err
cmake --build build --config Release --parallel --target ObsidianSynth_VST3 ObsidianSynth_Standalone SynthTest || goto :err
build\SynthTest_artefacts\Release\SynthTest.exe build\test-out Tests\presets.json || goto :err
echo.
echo Done:
echo   VST3: "build\ObsidianSynth_artefacts\Release\VST3\Obsidian Synth.vst3"   (copy to C:\Program Files\Common Files\VST3)
echo   App:  "build\ObsidianSynth_artefacts\Release\Standalone\Obsidian Synth.exe"
exit /b 0
:err
echo Build failed.
exit /b 1
