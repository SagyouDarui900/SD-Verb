cmake_minimum_required(VERSION 3.22)

project(SDVerb VERSION 1.6.3)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

add_subdirectory(JUCE)

juce_add_plugin(SDVerb
    COMPANY_NAME "SD-Audio"
    # Audit fix 2026-12-22: manufacturer code unified to SgDr
    # (SD-EQ is SDsr, the other SD-Audio plugins are SgDr; SD-Verb
    # was the odd one out with Sdau). The plugin code Sdvb is
    # unchanged and COMPANY_NAME / Vendor "SD-Audio" is unchanged.
    # This changes the VST3 UID: existing projects will not
    # recognise the new build as the old plugin and need the plugin
    # re-inserted (the user approved this: they are the only user).
    PLUGIN_MANUFACTURER_CODE SgDr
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
    Source/StrictParse.h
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

# Audit fixes 2026-12-22 (P0-P2): missing user IR alert, external
# sidechain trigger, bypass tail fade-out, Wet Mid frequency,
# A/B slot persistence, scope FIFO clear on bypass.
juce_add_console_app(V160AuditFixesTest PRODUCT_NAME "SDVerb_V160AuditFixesTest")

target_sources(V160AuditFixesTest PRIVATE
    Tests/V160AuditFixesTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
)

target_include_directories(V160AuditFixesTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(V160AuditFixesTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JucePlugin_Name="SD-Verb"
)

target_link_libraries(V160AuditFixesTest
    PRIVATE
        SDVerb_Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

add_test(NAME V160AuditFixesTest COMMAND V160AuditFixesTest)

# v1.6.2 features (F1-F3, F12): Tail Mode rename + Nonlin Hold,
# SHIMMER cap normalization + skip flag, ER source select,
# Lo-Fi quantization steps + anti-alias filter.
juce_add_console_app(V162FeaturesTest PRODUCT_NAME "SDVerb_V162FeaturesTest")

target_sources(V162FeaturesTest PRIVATE
    Tests/V162FeaturesTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
)

target_include_directories(V162FeaturesTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(V162FeaturesTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JucePlugin_Name="SD-Verb"
)

target_link_libraries(V162FeaturesTest
    PRIVATE
        SDVerb_Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

add_test(NAME V162FeaturesTest COMMAND V162FeaturesTest)

# Timing-sensitive tests (audit fix 2026-12-22): these assert on
# wall-clock timing / CPU and flake under load or under a sanitizer,
# so the ASan/UBSan CI job excludes them with -LE perf. They still
# run in the normal Linux and Windows CI jobs.
set_tests_properties(V131PerfTest ProcessorTest PROPERTIES LABELS perf)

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
