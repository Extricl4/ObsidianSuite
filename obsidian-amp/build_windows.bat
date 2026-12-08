@echo off
rem Builds OBSIDIAN.vst3 and OBSIDIAN.exe (needs Visual Studio 2022 with C++ and CMake 3.24+).
rem JUCE, NAM and the ASIO SDK are downloaded the first time. The WebView2 SDK comes from NuGet:
rem   nuget install Microsoft.Web.WebView2 -Version 1.0.1901.177 -OutputDirectory %TEMP%\nuget
cd /d "%~dp0"
cmake -B build -A x64 -DJUCE_WEBVIEW2_PACKAGE_LOCATION="%TEMP%\nuget" || goto :err
cmake --build build --config Release --parallel --target ObsidianAmp_VST3 ObsidianAmp_Standalone ObsidianTest || goto :err
build\ObsidianTest_artefacts\Release\ObsidianTest.exe test-out
echo.
echo Done:  build\ObsidianAmp_artefacts\Release\VST3\OBSIDIAN.vst3   and   build\ObsidianAmp_artefacts\Release\Standalone\OBSIDIAN.exe
goto :eof
:err
echo Build failed.
exit /b 1
