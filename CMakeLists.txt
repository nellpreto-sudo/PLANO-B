cmake_minimum_required(VERSION 3.22)

# Runtime estático no Windows: o plugin não precisa do "Visual C++ Redistributable"
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

project(PlanoB VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.8
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(PlanoB
    COMPANY_NAME "Nizzorhouxxy Beatz"
    PLUGIN_MANUFACTURER_CODE Nizz
    PLUGIN_CODE PlnB
    FORMATS VST3
    PRODUCT_NAME "Plano B"
    VST3_CATEGORIES Fx Analyzer
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(PlanoB PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(PlanoB PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(PlanoB
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Teste do analisador com áudio sintético:  cmake -DPLANOB_TESTS=ON ...
option(PLANOB_TESTS "Build analyzer test" OFF)
if(PLANOB_TESTS)
    juce_add_console_app(AnalyzerTest PRODUCT_NAME "AnalyzerTest")
    target_sources(AnalyzerTest PRIVATE Tests/AnalyzerTest.cpp)
    target_compile_definitions(AnalyzerTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(AnalyzerTest PRIVATE juce::juce_dsp juce::juce_recommended_config_flags)
endif()
