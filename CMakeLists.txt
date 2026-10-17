cmake_minimum_required(VERSION 3.22)

# Both of these have to be set before project(), or the first compiler check bakes in
# the host architecture and the universal build silently becomes single-architecture.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build a universal binary")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(SimpleRatchet VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#==============================================================================
# JUCE, pinned and patched.
#
# The patch adds one hook to JUCE's VST3 wrapper so the plugin sees the host's raw
# event list: JUCE's MIDI conversion throws away note expression events and the
# note-on length, which are the two things this plugin is built on. See
# patches/README.md. The local checkout must be the same tag as the fetched one, or
# the patch will not apply.
set(RATCHET_JUCE_TAG "9.0.1" CACHE STRING "JUCE version to fetch when none is present")
set(RATCHET_JUCE_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/juce-vst3-raw-input-events.patch")

find_package(Git REQUIRED)

# Idempotent: a reverse-check that succeeds means the patch is already in.
function(ratchet_patch_juce juce_dir)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --check --reverse --ignore-whitespace "${RATCHET_JUCE_PATCH}"
        WORKING_DIRECTORY "${juce_dir}"
        RESULT_VARIABLE already_applied
        OUTPUT_QUIET ERROR_QUIET)

    if(already_applied EQUAL 0)
        message(STATUS "JUCE raw-event patch already applied")
        return()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${RATCHET_JUCE_PATCH}"
        WORKING_DIRECTORY "${juce_dir}"
        RESULT_VARIABLE apply_result
        ERROR_VARIABLE apply_error)

    if(NOT apply_result EQUAL 0)
        message(FATAL_ERROR
            "Could not apply ${RATCHET_JUCE_PATCH} to ${juce_dir}. Is it JUCE ${RATCHET_JUCE_TAG}?\n${apply_error}")
    endif()

    message(STATUS "Applied JUCE raw-event patch")
endfunction()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    message(STATUS "Using the JUCE checkout in ${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
    ratchet_patch_juce("${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
    add_subdirectory(JUCE)
else()
    message(STATUS "No local JUCE; fetching ${RATCHET_JUCE_TAG}")
    include(FetchContent)
    # SOURCE_SUBDIR points nowhere so MakeAvailable only downloads; the patch has to
    # go in before JUCE's CMakeLists is read.
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${RATCHET_JUCE_TAG}
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  do-not-add)
    FetchContent_MakeAvailable(JUCE)
    ratchet_patch_juce("${juce_SOURCE_DIR}")
    add_subdirectory("${juce_SOURCE_DIR}" "${juce_BINARY_DIR}")
endif()

#==============================================================================
juce_add_plugin(SimpleRatchet
    COMPANY_NAME            "Willard Jansen"
    BUNDLE_ID               "com.willardjansen.simpleratchet"
    PLUGIN_MANUFACTURER_CODE Wljn
    PLUGIN_CODE              Srat
    FORMATS                  VST3 Standalone
    IS_SYNTH                 TRUE
    IS_MIDI_EFFECT           FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    VST3_CATEGORIES          "Instrument"
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    PRODUCT_NAME             "Simple Ratchet")

set(RATCHET_SOURCES
    Source/RatchetEngine.cpp
    Source/NoteExpressions.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_sources(SimpleRatchet PRIVATE ${RATCHET_SOURCES})

target_compile_definitions(SimpleRatchet PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SimpleRatchet
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

#==============================================================================
# Headless test harness.
juce_add_console_app(RatchetTest PRODUCT_NAME "RatchetTest")

target_sources(RatchetTest PRIVATE
    Tests/RatchetTest.cpp
    ${RATCHET_SOURCES})

target_compile_definitions(RatchetTest PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Simple Ratchet")

target_link_libraries(RatchetTest
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
