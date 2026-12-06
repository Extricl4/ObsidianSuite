@echo off
rem Builds CERBERUS.vst3 and CERBERUS.exe (needs Visual Studio 2022 with C++ and CMake 3.24+).
rem JUCE and the ASIO SDK are downloaded the first time. The WebView2 SDK comes from NuGet:
rem   nuget install Microsoft.Web.WebView2 -Version 1.0.1901.177 -OutputDirectory %TEMP%\nuget
cd /d "%~dp0"
cmake -B build -A x64 -DJUCE_WEBVIEW2_PACKAGE_LOCATION="%TEMP%\nuget" || goto :err
cmake --build build --config Release --parallel --target Cerberus_VST3 Cerberus_Standalone CerberusTest || goto :err
build\CerberusTest_artefacts\Release\CerberusTest.exe test-out Tests\presets.json
echo.
echo Done:  build\Cerberus_artefacts\Release\VST3\CERBERUS.vst3   and   build\Cerberus_artefacts\Release\Standalone\CERBERUS.exe
goto :eof
:err
echo Build failed.
exit /b 1
