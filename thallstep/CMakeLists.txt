# =============================================================================
#  Thallstep: the "Hardtekk and Dubstep Beat Maker" sounds as a VST3 instrument.
#  Kicks, claps, hats, basses, leads and FX, played from the piano roll (PLAY: one sound on
#  every key, in tune; KIT: every sound on its own key). Loads on its own or in Obsidian Hub.
#
#  Build (Windows):  cmake -S thallstep -B build -A x64 && cmake --build build --config Release --target Thallstep_VST3 ThallTest
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" THALL_VERSION)
string(STRIP "${THALL_VERSION}" THALL_VERSION)
project(Thallstep VERSION ${THALL_VERSION} LANGUAGES C CXX)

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

juce_add_plugin(Thallstep
    VERSION                     ${THALL_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "Thallstep"
    BUNDLE_ID                   "com.emil.thallstep"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 ThSt
    FORMATS                     VST3
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Drum Synth)

set(THALL_CORE Source/Sounds.cpp Source/Sounds.h Source/Bank.cpp Source/Bank.h Source/ThallProcessor.cpp Source/ThallProcessor.h)
target_sources(Thallstep PRIVATE ${THALL_CORE} Source/ThallEditor.cpp Source/ThallEditor.h Source/Look.h)
target_include_directories(Thallstep PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")

set(THALL_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    THALL_VERSION="${THALL_VERSION}")
target_compile_definitions(Thallstep PUBLIC ${THALL_DEFS})
target_link_libraries(Thallstep
    PRIVATE juce::juce_audio_utils juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# offline test: renders every sound, plays MIDI through the processor, writes listening clips
juce_add_console_app(ThallTest PRODUCT_NAME "ThallTest")
target_sources(ThallTest PRIVATE Tests/ThallTest.cpp ${THALL_CORE})
target_include_directories(ThallTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(ThallTest PRIVATE ${THALL_DEFS} JUCE_STANDALONE_APPLICATION=1 THALL_TEST=1)
target_link_libraries(ThallTest
    PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
