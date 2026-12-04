cmake_minimum_required(VERSION 3.22)

# Werkt op macOS 11 (Big Sur) en nieuwer, Intel en Apple Silicon
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimale macOS-versie")

project(OGVPitchShifter VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE zoeken: standaard je eigen map ~/JUCE (net als Vocal Rack en OGV Pitch).
# Andere plek? Bouw dan met: ./build.sh /pad/naar/JUCE
# Niet gevonden? Dan wordt JUCE 8 automatisch van GitHub gehaald.
# ---------------------------------------------------------------------------
set(JUCE_DIR "$ENV{HOME}/JUCE" CACHE PATH "Pad naar je JUCE-map")

if(EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(STATUS "JUCE gevonden in ${JUCE_DIR}")
    add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    message(STATUS "Geen JUCE in ${JUCE_DIR} - JUCE 8 wordt gedownload")
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(OGVPitchShifter
    COMPANY_NAME "OGV"
    BUNDLE_ID "com.ogv.ogvpitchshifter"
    PLUGIN_MANUFACTURER_CODE Vrka           # zelfde merkcode als je andere plugins
    PLUGIN_CODE Ogps                        # uniek voor deze plugin
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "OGV Pitch Shifter"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "OGV Pitch Shifter gebruikt je microfoon om je stem te pitchen."
    VST3_CATEGORIES Fx Pitch Shift
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD TRUE)

target_sources(OGVPitchShifter
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

target_include_directories(OGVPitchShifter PRIVATE Source)

target_compile_definitions(OGVPitchShifter
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(OGVPitchShifter
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

option(OGVPS_LTO "Link Time Optimization (trager bouwen)" OFF)
if(OGVPS_LTO)
    target_link_libraries(OGVPitchShifter PUBLIC juce::juce_recommended_lto_flags)
endif()

# Losse DSP-test (geen JUCE nodig): ./build/render_test
add_executable(render_test tests/render_test.cpp)
target_include_directories(render_test PRIVATE Source)
