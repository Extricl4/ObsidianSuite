# =============================================================================
#  CERBERUS: a three-band bass rig in the Parallax style (low compression,
#  mid and high distortion, EQ, two-IR cab), as a VST3 and a standalone app.
#
#  Build (Windows, from this folder):  build_windows.bat
#     or: cmake -B build -A x64  &&  cmake --build build --config Release
#  GitHub builds it on every push to the "cerberus" branch (.github/workflows/cerberus.yml).
#  The window is WebUI/index.html, made from ui/Main.dc.html by tools/make_ui.py.
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" CERBERUS_VERSION)
string(STRIP "${CERBERUS_VERSION}" CERBERUS_VERSION)
project(Cerberus VERSION ${CERBERUS_VERSION} LANGUAGES C CXX)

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

option(CERBERUS_ENABLE_ASIO "Build the standalone app with ASIO support (Windows)" ON)

# JUCE 8.0.10 (pinned). Point at a local copy with -DFETCHCONTENT_SOURCE_DIR_JUCE=C:/src/JUCE
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)

# ASIO SDK (Steinberg, dual GPLv3 / proprietary since Oct 2025), Windows app only.
# Same pinned copy as the Obsidian app; if the download fails the app still builds (WASAPI / DirectSound).
if(WIN32 AND CERBERUS_ENABLE_ASIO AND NOT CERBERUS_ASIO_SDK_DIR)
    FetchContent_Declare(asiosdk
        GIT_REPOSITORY https://github.com/jcelerier/asio-2.git
        GIT_TAG        1bc070d1c7b8f0bf92f9d3b7c72e5880a7dcffdb)
    FetchContent_GetProperties(asiosdk)
    if(NOT asiosdk_POPULATED)
        if(POLICY CMP0169)
            cmake_policy(PUSH)
            cmake_policy(SET CMP0169 OLD)
        endif()
        FetchContent_Populate(asiosdk)
        if(POLICY CMP0169)
            cmake_policy(POP)
        endif()
    endif()
    if(EXISTS "${asiosdk_SOURCE_DIR}/common/iasiodrv.h")
        set(CERBERUS_ASIO_SDK_DIR "${asiosdk_SOURCE_DIR}" CACHE PATH "ASIO SDK folder (contains common/iasiodrv.h)" FORCE)
    endif()
endif()

juce_add_plugin(Cerberus
    VERSION                     ${CERBERUS_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "CERBERUS"
    BUNDLE_ID                   "com.emil.cerberus"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 Crbs
    FORMATS                     VST3 Standalone
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Distortion
    NEEDS_WEBVIEW2              TRUE
    NEEDS_WEB_BROWSER           TRUE)

set(CERBERUS_DSP
    Source/Params.cpp Source/Params.h
    Source/DSP/Core.h Source/DSP/Gate.h Source/DSP/Analyzer.h Source/DSP/Drive.h Source/DSP/Transpose.h
    Source/DSP/CabModel.cpp Source/DSP/CabModel.h
    Source/DSP/Engine.cpp Source/DSP/Engine.h
    Source/PluginProcessor.cpp Source/PluginProcessor.h)
target_sources(Cerberus PRIVATE ${CERBERUS_DSP}
    Source/PluginEditor.cpp Source/PluginEditor.h
    Source/Standalone/StandaloneApp.cpp)
target_include_directories(Cerberus PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")

# the page (WebUI/index.html, one self-contained file) is compiled in
juce_add_binary_data(CerberusAssets
    NAMESPACE CerberusAssets
    HEADER_NAME CerberusAssets.h
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/index.html")

target_compile_definitions(Cerberus PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    CERBERUS_VERSION_STRING="${CERBERUS_VERSION}")
if(WIN32)
    target_compile_definitions(Cerberus PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
    if(CERBERUS_ENABLE_ASIO AND CERBERUS_ASIO_SDK_DIR)
        message(STATUS "CERBERUS: ASIO enabled (${CERBERUS_ASIO_SDK_DIR})")
        target_include_directories(Cerberus PRIVATE "${CERBERUS_ASIO_SDK_DIR}/common")
        target_compile_definitions(Cerberus PUBLIC JUCE_ASIO=1)
    else()
        message(WARNING "CERBERUS: building WITHOUT ASIO (WASAPI/DirectSound still work).")
    endif()
elseif(UNIX AND NOT APPLE)
    target_compile_definitions(Cerberus PUBLIC JUCE_ALSA=1 JUCE_JACK=0)   # (Linux: development only)
endif()
target_link_libraries(Cerberus
    PRIVATE CerberusAssets juce::juce_audio_utils juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(Cerberus PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()

# -----------------------------------------------------------------------------
#  The offline test: plays a bass through the engine with every factory preset,
#  extreme and random settings, other sample rates and block sizes, a user IR,
#  and a saved/loaded state. Fails on NaN, blow-ups, silence or runaway levels.
#      CerberusTest <out folder> [presets.json]
# -----------------------------------------------------------------------------
juce_add_console_app(CerberusTest PRODUCT_NAME "CerberusTest")
target_sources(CerberusTest PRIVATE ${CERBERUS_DSP} Source/Tests/CerberusTest.cpp)
target_include_directories(CerberusTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(CerberusTest PRIVATE
    CERBERUS_NO_EDITOR=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
    CERBERUS_VERSION_STRING="${CERBERUS_VERSION}")
target_link_libraries(CerberusTest
    PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(CerberusTest PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()
