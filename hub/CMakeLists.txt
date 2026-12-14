# =============================================================================
#  Obsidian Hub: one VST3 instrument that loads all of Emil's Obsidian instruments
#  (Obsidian Synth, Obsidian Ambience, ORPHEUS, Thallstep ...), installs them and keeps
#  them up to date from the ObsidianSuite GitHub releases. Like Kontakt / SINE Player.
#
#  Build (Windows):   cmake -S hub -B build -A x64
#                     cmake --build build --config Release --target ObsidianHub_VST3 HubTest
#  Linux dev build:   cmake -S hub -B build -G Ninja -DFETCHCONTENT_SOURCE_DIR_JUCE=<JUCE folder>
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HUB_VERSION)
string(STRIP "${HUB_VERSION}" HUB_VERSION)
project(ObsidianHub VERSION ${HUB_VERSION} LANGUAGES C CXX)

set(HUB_BUILD "0" CACHE STRING "Build number (CI run number); the hub compares it with hub-build-<n> releases")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/MP /utf-8 /bigobj)
endif()

include(FetchContent)
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.10
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(juce)

juce_add_plugin(ObsidianHub
    VERSION                     ${HUB_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "Obsidian Hub"
    BUNDLE_ID                   "com.emil.obsidianhub"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 ObHb
    FORMATS                     VST3
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Synth
    NEEDS_CURL                  TRUE)

juce_add_binary_data(HubAssets
    NAMESPACE HubAssets
    HEADER_NAME HubAssets.h
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/catalog.json")

set(HUB_CORE
    Source/Catalog.cpp Source/Catalog.h
    Source/Library.cpp Source/Library.h
    Source/Updates.cpp Source/Updates.h
    Source/HubProcessor.cpp Source/HubProcessor.h)

target_sources(ObsidianHub PRIVATE ${HUB_CORE} Source/HubEditor.cpp Source/HubEditor.h Source/Look.h)
target_include_directories(ObsidianHub PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")

set(HUB_DEFS
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    OBS_HUB_VERSION="${HUB_VERSION}"
    OBS_HUB_BUILD=${HUB_BUILD})
if(WIN32)
    list(APPEND HUB_DEFS JUCE_USE_CURL=0)
else()
    list(APPEND HUB_DEFS JUCE_USE_CURL=1)
endif()
target_compile_definitions(ObsidianHub PUBLIC ${HUB_DEFS})

target_link_libraries(ObsidianHub
    PRIVATE
        HubAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_cryptography
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- HubTest: a console app that runs the hub without a DAW ----------------------------------
#  HubTest <instrument.vst3 or .zip> ...   loads each one in the hub, plays MIDI, checks sound,
#  saves/restores the hub's state, checks an update swap (same instrument, new version).
juce_add_console_app(HubTest PRODUCT_NAME "HubTest" NEEDS_CURL TRUE)
target_sources(HubTest PRIVATE Tests/HubTest.cpp ${HUB_CORE})
target_include_directories(HubTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(HubTest PRIVATE ${HUB_DEFS} JUCE_STANDALONE_APPLICATION=1 OBS_HUB_TEST=1)
target_link_libraries(HubTest
    PRIVATE
        HubAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_cryptography
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
