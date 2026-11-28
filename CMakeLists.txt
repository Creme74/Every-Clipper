# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
#
# Every Clipper: one plugin, every known clipping mode (AU + VST3).
cmake_minimum_required(VERSION 3.22)

if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
endif()

project(EveryClipper VERSION 1.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: use a local checkout with -DJUCE_DIR=/path/to/JUCE, otherwise fetch it.
set(JUCE_DIR "" CACHE PATH "Local JUCE checkout (optional)")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.5
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(EC_FORMATS VST3 AU CACHE STRING "Plugin formats to build")

juce_add_plugin(EveryClipper
    COMPANY_NAME "Anotr Fuckn Plugn"
    COMPANY_WEBSITE "https://github.com/Creme74"
    BUNDLE_ID "com.anotrfucknplugn.everyclipper"
    PLUGIN_MANUFACTURER_CODE AnFp
    PLUGIN_CODE EvCl
    FORMATS ${EC_FORMATS}
    PRODUCT_NAME "Every Clipper"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Distortion
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(EveryClipper PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/UpdateChecker.h)

target_include_directories(EveryClipper PRIVATE Source Source/dsp)

# Interface images (Blender renders, design/gui) and fonts (design/fonts, with their licences)
juce_add_binary_data(EcAssets SOURCES
    design/gui/panel_3x.png
    design/gui/knob_strip.png
    design/gui/lamp_on.png
    design/gui/lamp_off.png
    design/fonts/FiraSans-SemiBold.ttf
    design/fonts/FiraSans-Bold.ttf
    design/fonts/DejaVuSansMono.ttf)

target_compile_definitions(EveryClipper PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(EveryClipper
    PRIVATE
        EcAssets
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The user manual travels inside each plugin bundle (Contents/Resources), so the menu's "User Manual" finds it
# whatever installed the plugin (package.sh or build_mac.sh). Source: docs/manual/manual.html.
if(APPLE)
    foreach(fmt AU VST3)
        if(TARGET EveryClipper_${fmt})
            add_custom_command(TARGET EveryClipper_${fmt} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:EveryClipper_${fmt}>/Resources"
                COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/docs/manual/Every Clipper Manual.pdf"
                        "$<TARGET_BUNDLE_CONTENT_DIR:EveryClipper_${fmt}>/Resources/"
                # readable by everyone: the installer copies it as root (a 600 file could not be opened)
                COMMAND chmod 644 "$<TARGET_BUNDLE_CONTENT_DIR:EveryClipper_${fmt}>/Resources/Every Clipper Manual.pdf"
                VERBATIM)
        endif()
    endforeach()
endif()

# Offline renderer (no JUCE) and host-less plugin test (state, parameters, UI snapshot)
option(EC_BUILD_TESTS "Build the offline renderer and the plugin test" OFF)
if(EC_BUILD_TESTS)
    add_executable(ec_cli tests/ec_cli.cpp)
    target_include_directories(ec_cli PRIVATE Source/dsp)

    juce_add_console_app(plugin_test PRODUCT_NAME "plugin_test")
    target_sources(plugin_test PRIVATE tests/plugin_test.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(plugin_test PRIVATE Source Source/dsp)
    target_compile_definitions(plugin_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
                               JucePlugin_Name="Every Clipper" JucePlugin_VersionString="${PROJECT_VERSION}"
                               JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(plugin_test PRIVATE EcAssets juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
