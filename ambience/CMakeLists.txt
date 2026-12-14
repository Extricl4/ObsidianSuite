# =============================================================================
#  Obsidian Ambience: AETHER from Obsidian Amp Suite as its own VST3 instrument.
#
#  Build (Windows, from this folder):
#     cmake -B build -A x64
#     cmake --build build --config Release --target ObsidianAmbience_VST3
#  The sound engine is shared with the Suite: ../plugin/Source/DSP (Atmos.h and friends).
#  The window is ../ui (shared page) built into WebUI/obsidian-ambience.html by tools/build_ui.py.
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" AMBIENCE_VERSION)
string(STRIP "${AMBIENCE_VERSION}" AMBIENCE_VERSION)
project(ObsidianAmbience VERSION ${AMBIENCE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(MSVC)
    # Static runtime: the VST3 runs on any Windows 10/11 PC without extra installs.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/MP /utf-8 /bigobj)
endif()

# JUCE 8, the same version as Obsidian Amp Suite (-DFETCHCONTENT_SOURCE_DIR_JUCE=<folder> to use a local copy)
include(FetchContent)
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.10
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(juce)

juce_add_plugin(ObsidianAmbience
    VERSION                     ${AMBIENCE_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "Obsidian Ambience"
    BUNDLE_ID                   "com.emil.obsidianambience"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 ObAm
    FORMATS                     VST3
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Synth
    NEEDS_WEBVIEW2              TRUE
    NEEDS_WEB_BROWSER           TRUE)

juce_add_binary_data(AmbienceAssets
    NAMESPACE AmbienceAssets
    HEADER_NAME AmbienceAssets.h
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/obsidian-ambience.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/ambience-bridge.js")

file(GLOB AMBIENCE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h")
target_sources(ObsidianAmbience PRIVATE ${AMBIENCE_SOURCES})
target_include_directories(ObsidianAmbience PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    "${CMAKE_CURRENT_SOURCE_DIR}/../plugin/Source")          # DSP/Atmos.h, LushTank.h, DspCore.h ... (shared with the Suite)

target_compile_definitions(ObsidianAmbience
    PUBLIC
        JUCE_WEB_BROWSER=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        OBS_AMBIENCE_VERSION="${AMBIENCE_VERSION}")
if(WIN32)
    target_compile_definitions(ObsidianAmbience PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
endif()

target_link_libraries(ObsidianAmbience
    PRIVATE
        AmbienceAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(ObsidianAmbience PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()

# Offline test (no host): plays MIDI through the plugin, checks it, writes listening clips.
#   AmbienceTest <out folder>
# It links the plugin's shared code (JUCE's modules are compiled in there once) and borrows its headers and settings.
add_executable(AmbienceTest "${CMAKE_CURRENT_SOURCE_DIR}/Tests/AmbienceTest.cpp")
target_link_libraries(AmbienceTest PRIVATE ObsidianAmbience)
target_include_directories(AmbienceTest PRIVATE $<TARGET_PROPERTY:ObsidianAmbience,INCLUDE_DIRECTORIES>)
target_compile_definitions(AmbienceTest PRIVATE $<TARGET_PROPERTY:ObsidianAmbience,COMPILE_DEFINITIONS>)
if(MSVC)
    target_compile_options(AmbienceTest PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()

# The window on its own, for checking the page and its bridge (OBS_WINDOW_CHECK=ON; development only).
option(OBS_WINDOW_CHECK "Build WindowCheck" OFF)
if(OBS_WINDOW_CHECK)
    add_executable(WindowCheck "${CMAKE_CURRENT_SOURCE_DIR}/Tests/WindowCheck.cpp")
    target_link_libraries(WindowCheck PRIVATE ObsidianAmbience)
    target_include_directories(WindowCheck PRIVATE $<TARGET_PROPERTY:ObsidianAmbience,INCLUDE_DIRECTORIES>)
    target_compile_definitions(WindowCheck PRIVATE $<TARGET_PROPERTY:ObsidianAmbience,COMPILE_DEFINITIONS>
        JUCE_APPLICATION_NAME_STRING="WindowCheck" JUCE_APPLICATION_VERSION_STRING="1")
endif()
