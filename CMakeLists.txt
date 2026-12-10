cmake_minimum_required(VERSION 3.25)
project(BrowserBridge VERSION 1.1.0 LANGUAGES C CXX)

# Static C++ runtime: a bought plugin must not need the VC++ redistributable
# (must be set before any target, JUCE included).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use the local JUCE checkout when present (no network, same version every build);
# otherwise fetch the pinned release.
set(LOCAL_JUCE "$ENV{USERPROFILE}/JUCE")
if(EXISTS "${LOCAL_JUCE}/CMakeLists.txt")
    add_subdirectory("${LOCAL_JUCE}" "${CMAKE_BINARY_DIR}/juce")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.2 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Two plugins from one source:
# - "Browser Bridge" (audio effect): captured audio comes out of its own track.
# - "Browser Bridge Instrument": its own track stays silent; the audio comes out of a second
#   output ("Record", 3/4) that another track picks in Audio From to record it.
function(browser_bridge_plugin target name code is_synth categories)
    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        COMPANY_NAME "DUBHANSOUND"
        PLUGIN_MANUFACTURER_CODE Jess
        PLUGIN_CODE ${code}
        FORMATS VST3
        IS_SYNTH ${is_synth}
        NEEDS_MIDI_INPUT ${is_synth}
        VST3_CATEGORIES ${categories}
        VST3_AUTO_MANIFEST TRUE)

    juce_generate_juce_header(${target})

    target_sources(${target} PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/ProcessLoopback.cpp
        Source/TakeRecorder.cpp)

    target_include_directories(${target} PUBLIC Source)

    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
        JUCE_MODAL_LOOPS_PERMITTED=0)

    target_link_libraries(${target}
        PRIVATE juce::juce_audio_utils
        PUBLIC mmdevapi ole32
               juce::juce_recommended_config_flags
               juce::juce_recommended_lto_flags
               juce::juce_recommended_warning_flags)

    if(MSVC)
        target_compile_options(${target} PRIVATE /permissive- /utf-8 /MP)
    endif()
endfunction()

browser_bridge_plugin(BrowserBridge "Browser Bridge" Brbg FALSE "Fx;Tools")
browser_bridge_plugin(BrowserBridgeInstrument "Browser Bridge Instrument" Brbi TRUE "Instrument;Tools")

# Drift-resampler oracle: dependency-free, proves clock-drift tracking and recovery.
add_executable(BridgeEngineTests Tests/EngineTests.cpp)
target_include_directories(BridgeEngineTests PRIVATE Source)
if(MSVC)
    target_compile_options(BridgeEngineTests PRIVATE /W4 /WX /permissive- /utf-8)
endif()

# Renders the editor to PNG for visual checks without a host.
juce_add_console_app(BridgeUiSnapshot PRODUCT_NAME "BridgeUiSnapshot")
juce_generate_juce_header(BridgeUiSnapshot)
target_sources(BridgeUiSnapshot PRIVATE Tests/UiSnapshot.cpp)
target_compile_definitions(BridgeUiSnapshot PRIVATE JUCE_STANDALONE_APPLICATION=0)
target_link_libraries(BridgeUiSnapshot PRIVATE BrowserBridge juce::juce_audio_utils juce::juce_recommended_config_flags)
if(MSVC)
    target_compile_options(BridgeUiSnapshot PRIVATE /permissive- /utf-8 /MP)
endif()

# Take recorder oracle: fake transport in, WAV file out.
juce_add_console_app(BridgeRecorderTest PRODUCT_NAME "BridgeRecorderTest")
juce_generate_juce_header(BridgeRecorderTest)
target_sources(BridgeRecorderTest PRIVATE Tests/RecorderTest.cpp)
target_compile_definitions(BridgeRecorderTest PRIVATE JUCE_STANDALONE_APPLICATION=0)
target_link_libraries(BridgeRecorderTest PRIVATE BrowserBridge juce::juce_audio_utils juce::juce_recommended_config_flags)
if(MSVC)
    target_compile_options(BridgeRecorderTest PRIVATE /permissive- /utf-8 /MP)
endif()

# Processor oracle: capture lifecycle follows prepareToPlay / releaseResources.
juce_add_console_app(BridgeProcessorTest PRODUCT_NAME "BridgeProcessorTest")
juce_generate_juce_header(BridgeProcessorTest)
target_sources(BridgeProcessorTest PRIVATE Tests/ProcessorTest.cpp)
target_compile_definitions(BridgeProcessorTest PRIVATE JUCE_STANDALONE_APPLICATION=0)
target_link_libraries(BridgeProcessorTest PRIVATE BrowserBridge juce::juce_audio_utils juce::juce_recommended_config_flags)
if(MSVC)
    target_compile_options(BridgeProcessorTest PRIVATE /permissive- /utf-8 /MP)
endif()

# End-to-end proof: capture a real process's audio through Windows process loopback.
add_executable(BridgeLoopbackTest Tests/LoopbackTest.cpp Source/ProcessLoopback.cpp)
target_include_directories(BridgeLoopbackTest PRIVATE Source)
target_link_libraries(BridgeLoopbackTest PRIVATE mmdevapi ole32 winmm)
if(MSVC)
    target_compile_options(BridgeLoopbackTest PRIVATE /W4 /permissive- /utf-8)
endif()
