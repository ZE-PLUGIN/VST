cmake_minimum_required(VERSION 3.22)
project(Repique VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    add_compile_options(/utf-8)   # os fontes têm acentos
endif()

option(REPIQUE_BUILD_PLUGIN "Compilar o plugin (baixa o JUCE)" ON)
option(REPIQUE_BUILD_TESTS  "Compilar os testes do motor DSP" ON)

# Motor DSP: C++ puro
add_library(repique_dsp STATIC Source/dsp/RepeatEngine.cpp)
target_include_directories(repique_dsp PUBLIC Source)

if(REPIQUE_BUILD_TESTS)
    enable_testing()
    add_executable(repique_tests Tests/EngineTests.cpp)
    target_link_libraries(repique_tests PRIVATE repique_dsp)
    add_test(NAME engine COMMAND repique_tests)
endif()

if(REPIQUE_BUILD_PLUGIN)
    include(FetchContent)

    # JUCE 8: versão suportada pelo clap-juce-extensions segundo o README dele
    set(REPIQUE_JUCE_TAG "8.0.17-security" CACHE STRING "Tag do JUCE")
    set(REPIQUE_CLAP_TAG "3837f4a6ed2ab0ba46aba69ae5b7041c7c64ce74" CACHE STRING "Branch/commit do clap-juce-extensions")

    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${REPIQUE_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)

    # Os submódulos (clap e clap-helpers) são baixados junto
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG ${REPIQUE_CLAP_TAG})
    FetchContent_MakeAvailable(clap_juce_extensions)

    set(REPIQUE_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND REPIQUE_FORMATS AU)
    endif()

    juce_add_plugin(Repique
        PRODUCT_NAME "Repique"
        COMPANY_NAME "Repique Audio"
        BUNDLE_ID "com.repiqueaudio.repique"
        PLUGIN_MANUFACTURER_CODE Rpqa
        PLUGIN_CODE Rpq1
        FORMATS ${REPIQUE_FORMATS}
        VST3_CATEGORIES Fx Delay
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        MICROPHONE_PERMISSION_ENABLED TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    clap_juce_extensions_plugin(TARGET Repique
        CLAP_ID "com.repiqueaudio.repique"
        CLAP_FEATURES audio-effect glitch stereo)

    target_sources(Repique PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

    target_compile_definitions(Repique PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(Repique
        PRIVATE
            repique_dsp
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
