# =============================================================================
#  Obsidian Synth: the synth (SIREN) as a VST3 instrument and a standalone app.
#
#  Build (Windows, from this folder):  build_windows.bat
#     or: cmake -B build -A x64  &&  cmake --build build --config Release
#  GitHub builds it on every push to the "siren" branch (.github/workflows/obsidian-synth.yml).
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OBS_VERSION)
string(STRIP "${OBS_VERSION}" OBS_VERSION)
project(ObsidianSynth VERSION ${OBS_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # runs on any Windows 10/11 PC
    add_compile_options(/MP /utf-8 /bigobj)
endif()

# JUCE 8.0.10 (pinned). Point at a local copy with -DFETCHCONTENT_SOURCE_DIR_JUCE=C:/src/JUCE
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)

juce_add_plugin(ObsidianSynth
    VERSION                     ${OBS_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "Obsidian Synth"
    BUNDLE_ID                   "com.emil.obsidiansynth"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 OSyn
    FORMATS                     VST3 Standalone
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Synth
    NEEDS_WEBVIEW2              TRUE
    NEEDS_WEB_BROWSER           TRUE)

set(OBS_DSP
    Source/Params.cpp Source/Params.h
    Source/DSP/Prims.h Source/DSP/Prims.cpp Source/DSP/Wavetables.cpp Source/DSP/Wavetables.h
    Source/DSP/Engine.cpp Source/DSP/Engine.h Source/DSP/Dynamics.h Source/DSP/Output.h
    Source/PluginProcessor.cpp Source/PluginProcessor.h)
target_sources(ObsidianSynth PRIVATE ${OBS_DSP} Source/PluginEditor.cpp Source/PluginEditor.h)
target_include_directories(ObsidianSynth PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")

# the page (WebUI/, built from ui/ by tools/make_ui.py) is compiled in
file(GLOB OBS_FONTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/fonts/*.woff2")
juce_add_binary_data(ObsidianSynthAssets
    NAMESPACE ObsidianSynthAssets
    HEADER_NAME ObsidianSynthAssets.h
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/index.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/grain.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/fx-worklet.js"
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/obsidian-bridge.js"
        ${OBS_FONTS})

set(OBS_DEFS
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)
target_compile_definitions(ObsidianSynth PUBLIC ${OBS_DEFS})
if(WIN32)
    target_compile_definitions(ObsidianSynth PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
elseif(UNIX AND NOT APPLE)
    target_compile_definitions(ObsidianSynth PUBLIC JUCE_ALSA=1 JUCE_JACK=0)   # (Linux: development only)
endif()
target_link_libraries(ObsidianSynth
    PRIVATE ObsidianSynthAssets juce::juce_audio_utils juce::juce_audio_devices juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(ObsidianSynth PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()

# -----------------------------------------------------------------------------
#  The offline test: notes, chords, polyphony, stealing, every preset, fuzzed automation, sample rates and block sizes,
#  through the whole engine (no window). Fails on NaN, clipping, clicks, runaway levels or silence.
#      SynthTest [outFolder] [presets.json]
# -----------------------------------------------------------------------------
juce_add_console_app(SynthTest PRODUCT_NAME "SynthTest")
target_sources(SynthTest PRIVATE ${OBS_DSP} Source/Tests/SynthTest.cpp)
target_include_directories(SynthTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(SynthTest PRIVATE OBS_NO_EDITOR=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(SynthTest
    PRIVATE juce::juce_audio_processors juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(SynthTest PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()
