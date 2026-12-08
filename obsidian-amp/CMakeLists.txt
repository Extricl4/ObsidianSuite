# =============================================================================
#  OBSIDIAN: one amp, the Omega Granophyre, from 9 NAM captures (5 packs),
#  as a VST3 and a standalone app. Its own plugin, separate from Obsidian Amp Suite.
#
#  Build (Windows, from this folder):  build_windows.bat
#     or: cmake -B build -A x64  &&  cmake --build build --config Release
#  GitHub builds it on every push to the "obsidian-amp" branch (.github/workflows/obsidian-amp.yml).
#  The window is WebUI/index.html, made from Face/ by tools/make_ui.py.
# =============================================================================
cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OBSIDIAN_VERSION)
string(STRIP "${OBSIDIAN_VERSION}" OBSIDIAN_VERSION)
project(ObsidianAmp VERSION ${OBSIDIAN_VERSION} LANGUAGES C CXX)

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

option(OBSIDIAN_ENABLE_ASIO "Build the standalone app with ASIO support (Windows)" ON)

# -----------------------------------------------------------------------------
#  Third-party code, pinned (the same versions as Obsidian Amp Suite)
# -----------------------------------------------------------------------------
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_Declare(nam_core GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git GIT_TAG v0.6.0 GIT_SHALLOW TRUE GIT_SUBMODULES "")
set(OBSIDIAN_EIGEN_URL "https://github.com/eigen-mirror/eigen.git" CACHE STRING "Eigen git URL")
FetchContent_Declare(eigen GIT_REPOSITORY ${OBSIDIAN_EIGEN_URL} GIT_TAG 3147391d946bb4b6c68edd901f2add6ac1f31f8c)   # 3.4.0
FetchContent_Declare(audiodsptools GIT_REPOSITORY https://github.com/sdatkinson/AudioDSPTools.git GIT_TAG 95cd88d5fbb31e5470298659b10e6948c46ff001
    GIT_SUBMODULES "")   # (its own Eigen copy lives on GitLab, which blocks CI machines; Eigen above is used instead)
FetchContent_MakeAvailable(juce)
set(_deps nam_core eigen audiodsptools)
if(WIN32 AND OBSIDIAN_ENABLE_ASIO AND NOT OBSIDIAN_ASIO_SDK_DIR)
    # ASIO SDK (Steinberg, dual GPLv3 / proprietary since Oct 2025), Windows app only; without it the app uses WASAPI
    FetchContent_Declare(asiosdk GIT_REPOSITORY https://github.com/jcelerier/asio-2.git GIT_TAG 1bc070d1c7b8f0bf92f9d3b7c72e5880a7dcffdb)
    list(APPEND _deps asiosdk)
endif()
foreach(dep ${_deps})
    FetchContent_GetProperties(${dep})
    if(NOT ${dep}_POPULATED)
        if(POLICY CMP0169)
            cmake_policy(PUSH)
            cmake_policy(SET CMP0169 OLD)
        endif()
        FetchContent_Populate(${dep})
        if(POLICY CMP0169)
            cmake_policy(POP)
        endif()
    endif()
endforeach()
if(WIN32 AND OBSIDIAN_ENABLE_ASIO AND NOT OBSIDIAN_ASIO_SDK_DIR AND EXISTS "${asiosdk_SOURCE_DIR}/common/iasiodrv.h")
    set(OBSIDIAN_ASIO_SDK_DIR "${asiosdk_SOURCE_DIR}" CACHE PATH "ASIO SDK folder (contains common/iasiodrv.h)" FORCE)
endif()

# NAM core (Neural Amp Modeler, MIT) as a static library
file(GLOB NAM_SOURCES_TOP "${nam_core_SOURCE_DIR}/NAM/*.cpp")
file(GLOB NAM_SOURCES_SUB "${nam_core_SOURCE_DIR}/NAM/*/*.cpp")
add_library(obsidianamp_nam STATIC ${NAM_SOURCES_TOP} ${NAM_SOURCES_SUB})
target_include_directories(obsidianamp_nam SYSTEM PUBLIC
    "${nam_core_SOURCE_DIR}" "${nam_core_SOURCE_DIR}/Dependencies/nlohmann" "${eigen_SOURCE_DIR}" "${audiodsptools_SOURCE_DIR}")
target_compile_definitions(obsidianamp_nam PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST)
if(MSVC)
    target_compile_definitions(obsidianamp_nam PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
    target_compile_options(obsidianamp_nam PRIVATE /W0 "$<$<CONFIG:Release>:/O2>")
else()
    target_compile_options(obsidianamp_nam PRIVATE -w "$<$<CONFIG:Release>:-O3>")
endif()

# the 9 captures and the cab IR, compiled into the plugin (nothing to install next to it)
file(GLOB OBSIDIAN_CAPTURES "${CMAKE_CURRENT_SOURCE_DIR}/Captures/*.nam")
juce_add_binary_data(ObsidianData
    NAMESPACE ObsidianData
    HEADER_NAME ObsidianData.h
    SOURCES ${OBSIDIAN_CAPTURES} "${CMAKE_CURRENT_SOURCE_DIR}/IRs/cab_4x12.wav")

# the window (WebUI/index.html, one self-contained file with the amp face in it)
juce_add_binary_data(ObsidianPage
    NAMESPACE ObsidianPage
    HEADER_NAME ObsidianPage.h
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/WebUI/index.html")

# -----------------------------------------------------------------------------
#  The plugin
# -----------------------------------------------------------------------------
juce_add_plugin(ObsidianAmp
    VERSION                     ${OBSIDIAN_VERSION}
    COMPANY_NAME                "Emil"
    COMPANY_WEBSITE             "https://github.com/Extricl4/ObsidianSuite"
    PRODUCT_NAME                "OBSIDIAN"
    BUNDLE_ID                   "com.emil.obsidianamp"
    PLUGIN_MANUFACTURER_CODE    Emil
    PLUGIN_CODE                 ObAm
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

set(OBSIDIAN_DSP
    Source/Params.cpp Source/Params.h
    Source/DSP/DspCore.h Source/DSP/NamEngine.cpp Source/DSP/NamEngine.h
    Source/DSP/Engine.cpp Source/DSP/Engine.h
    Source/PluginProcessor.cpp Source/PluginProcessor.h)
target_sources(ObsidianAmp PRIVATE ${OBSIDIAN_DSP}
    Source/PluginEditor.cpp Source/PluginEditor.h
    Source/Standalone/StandaloneApp.cpp)
target_include_directories(ObsidianAmp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source" "${CMAKE_CURRENT_SOURCE_DIR}/Source/DSP")

target_compile_definitions(ObsidianAmp PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    OBSIDIAN_VERSION_STRING="${OBSIDIAN_VERSION}")
if(WIN32)
    target_compile_definitions(ObsidianAmp PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
    if(OBSIDIAN_ENABLE_ASIO AND OBSIDIAN_ASIO_SDK_DIR)
        message(STATUS "OBSIDIAN: ASIO enabled (${OBSIDIAN_ASIO_SDK_DIR})")
        target_include_directories(ObsidianAmp PRIVATE "${OBSIDIAN_ASIO_SDK_DIR}/common")
        target_compile_definitions(ObsidianAmp PUBLIC JUCE_ASIO=1)
    else()
        message(WARNING "OBSIDIAN: building WITHOUT ASIO (WASAPI/DirectSound still work).")
    endif()
elseif(UNIX AND NOT APPLE)
    target_compile_definitions(ObsidianAmp PUBLIC JUCE_ALSA=1 JUCE_JACK=0)   # (Linux: development only)
endif()
target_link_libraries(ObsidianAmp
    PRIVATE ObsidianData ObsidianPage obsidianamp_nam
            juce::juce_audio_utils juce::juce_audio_devices juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(ObsidianAmp PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()

# -----------------------------------------------------------------------------
#  The offline test: every switch setting, every knob, POWER, CAB, switching while
#  playing, other sample rates and block sizes, saved state.   ObsidianTest <out folder>
# -----------------------------------------------------------------------------
juce_add_console_app(ObsidianTest PRODUCT_NAME "ObsidianTest")
target_sources(ObsidianTest PRIVATE ${OBSIDIAN_DSP} Source/Tests/ObsidianTest.cpp)
target_include_directories(ObsidianTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source" "${CMAKE_CURRENT_SOURCE_DIR}/Source/DSP")
target_compile_definitions(ObsidianTest PRIVATE
    OBSIDIAN_NO_EDITOR=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
    OBSIDIAN_VERSION_STRING="${OBSIDIAN_VERSION}")
target_link_libraries(ObsidianTest
    PRIVATE ObsidianData obsidianamp_nam juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(ObsidianTest PRIVATE /wd4244 /wd4267 /wd4305 /wd4100)
endif()
