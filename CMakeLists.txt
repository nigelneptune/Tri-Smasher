cmake_minimum_required(VERSION 3.22)

project(NeptuneTriSmasher VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

# ---------------------------------------------------------------------------
# JUCE 8.0.4, the version the rest of the suite ships with. Fetched as a release
# tarball (no git needed). Offline: -DFETCHCONTENT_SOURCE_DIR_JUCE=<path>
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.4.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(JUCE)

set(SMASH_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND SMASH_FORMATS AU)
endif()

# Codes, bundle ID and name are part of the plugin's identity in saved projects:
# NEVER change them after release.
juce_add_plugin(NeptuneTriSmasher
    COMPANY_NAME                "Neptune Precision AudioWare"
    COMPANY_WEBSITE             "https://www.splitstems.com"
    BUNDLE_ID                   "com.neptuneprecision.trismasher"
    PLUGIN_MANUFACTURER_CODE    Nptn
    PLUGIN_CODE                 TrSm
    PRODUCT_NAME                "Tri-Smasher"
    VERSION                     ${PROJECT_VERSION}
    FORMATS                     ${SMASH_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE       # MIDI Learn
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE      # typing in a readout takes focus, then gives it back
    COPY_PLUGIN_AFTER_BUILD     FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect    # 'aumf': effect + MIDI in
    VST3_CATEGORIES             Fx Dynamics Distortion
    DESCRIPTION                 "3-band maximizer, clipper and tape thrasher")

set(SMASH_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/Presets.cpp
    Source/gui/Skins.cpp
    Source/gui/Widgets.cpp
    Source/gui/Instruments.cpp
    Source/gui/Monitors.cpp
    Source/gui/About.cpp
    Source/gui/InlineValueEditor.cpp)

set(SMASH_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)

target_sources(NeptuneTriSmasher PRIVATE ${SMASH_SOURCES})
target_include_directories(NeptuneTriSmasher PRIVATE Source)
target_compile_definitions(NeptuneTriSmasher PUBLIC ${SMASH_DEFS})
target_link_libraries(NeptuneTriSmasher
    PRIVATE juce::juce_audio_utils
    PUBLIC  juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

# Engine test: plain C++, no JUCE.
add_executable(TriSmasherDspTest Tests/DspTest.cpp)
target_include_directories(TriSmasherDspTest PRIVATE Source)

# Whole-plugin test: state recall, typed values, latency, presets, UI snapshots.
juce_add_console_app(TriSmasherPluginTest PRODUCT_NAME "TriSmasherPluginTest")
target_sources(TriSmasherPluginTest PRIVATE Tests/PluginTest.cpp ${SMASH_SOURCES})
target_include_directories(TriSmasherPluginTest PRIVATE Source)
target_compile_definitions(TriSmasherPluginTest PRIVATE ${SMASH_DEFS})
target_link_libraries(TriSmasherPluginTest PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
