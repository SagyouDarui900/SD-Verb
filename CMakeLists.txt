cmake_minimum_required(VERSION 3.22)

project(SDVerb VERSION 1.5.8)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

add_subdirectory(JUCE)

juce_add_plugin(SDVerb
    COMPANY_NAME "SD-Audio"
    PLUGIN_MANUFACTURER_CODE Sdau
    PLUGIN_CODE Sdvb
    FORMATS VST3
    PRODUCT_NAME "SD-Verb"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES "Fx" "Reverb"
)

juce_add_binary_data(SDVerb_Assets
    SOURCES
        Resources/Fonts/Audiowide-Regular.ttf
        Resources/Fonts/ShareTechMono-Regular.ttf
)

target_sources(SDVerb PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/dsp/FdnReverb.h
    Source/dsp/GateDucker.h
    Source/dsp/Sanitize.h
    Source/dsp/FactoryPresets.h
    Source/dsp/RateTables.h
    Source/ui/RetroLookAndFeel.h
    Source/ui/VerbVisualizer.h
)

target_include_directories(SDVerb PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(SDVerb
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(SDVerb
    PRIVATE
        SDVerb_Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ------------------------------------------------------------------------------
# Unit Tests (same pattern as SD-Tune: plain CHECK-macro executables + CTest)
# ------------------------------------------------------------------------------
function(sdverb_add_dsp_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_include_directories(${target_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_features(${target_name} PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

sdverb_add_dsp_test(FdnReverbTest  Tests/FdnReverbTest.cpp)
sdverb_add_dsp_test(GateDuckerTest Tests/GateDuckerTest.cpp)
sdverb_add_dsp_test(V130FeaturesTest Tests/V130FeaturesTest.cpp)
sdverb_add_dsp_test(V131PerfTest Tests/V131PerfTest.cpp)
sdverb_add_dsp_test(V132FixesTest Tests/V132FixesTest.cpp)
sdverb_add_dsp_test(V140Light4Test Tests/V140Light4Test.cpp)
sdverb_add_dsp_test(V150FeaturesTest Tests/V150FeaturesTest.cpp)

# ------------------------------------------------------------------------------
# Processor Test (full SDVerbAudioProcessor end-to-end verification)
# ------------------------------------------------------------------------------
juce_add_console_app(ProcessorTest PRODUCT_NAME "SDVerb_ProcessorTest")

target_sources(ProcessorTest PRIVATE
    Tests/ProcessorTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
)

target_include_directories(ProcessorTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(ProcessorTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JucePlugin_Name="SD-Verb"
)

target_link_libraries(ProcessorTest
    PRIVATE
        SDVerb_Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)


add_test(NAME ProcessorTest COMMAND ProcessorTest)

# ER BAL 5.0% reproduction investigation (user report 2026-12-08)
juce_add_console_app(ErBalReproTest PRODUCT_NAME "SDVerb_ErBalReproTest")

target_sources(ErBalReproTest PRIVATE
    Tests/ErBalReproTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
)

target_include_directories(ErBalReproTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(ErBalReproTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JucePlugin_Name="SD-Verb"
)

target_link_libraries(ErBalReproTest
    PRIVATE
        SDVerb_Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

add_test(NAME ErBalReproTest COMMAND ErBalReproTest)
