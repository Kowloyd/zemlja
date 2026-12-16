cmake_minimum_required(VERSION 3.22)

# ---- macOS: universal binary, must be set before project() -----------------
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
endif()

project(Zemlja VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(ZEMLJA_BUILD_TESTS  "Build the headless DSP test runner" ON)
option(ZEMLJA_BUILD_PLUGIN "Build the VST3/AU/Standalone plugin" ON)
set(ZEMLJA_JUCE_PATH "" CACHE PATH "Path to a local JUCE checkout (empty = download JUCE 8)")

# ---- JUCE -------------------------------------------------------------------
if(ZEMLJA_JUCE_PATH)
    add_subdirectory(${ZEMLJA_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---- DSP engine sources (no GUI dependencies -> testable headless) ----------
set(ZEMLJA_ENGINE_SOURCES
    Source/Engine/EngineConfig.h
    Source/Engine/Params.h
    Source/Engine/DSP/DspUtils.h
    Source/Engine/DSP/Oscillator.h
    Source/Engine/DSP/Filters.h
    Source/Engine/DSP/Envelope.h
    Source/Engine/DSP/Lfo.h
    Source/Engine/DSP/Oversampler.h
    Source/Engine/FX/Effects.h
    Source/Engine/FX/Effects.cpp
    Source/Engine/Voice.h
    Source/Engine/Voice.cpp
    Source/Engine/SynthEngine.h
    Source/Engine/SynthEngine.cpp
    Source/Presets/FactoryPresets.h
    Source/Presets/FactoryPresets.cpp)

set(ZEMLJA_COMMON_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

# ---- Plugin -----------------------------------------------------------------
if(ZEMLJA_BUILD_PLUGIN)
    juce_add_plugin(Zemlja
        COMPANY_NAME                "fiftONE3"
        BUNDLE_ID                   "com.fiftone3.zemlja"
        PLUGIN_MANUFACTURER_CODE    Ff13
        PLUGIN_CODE                 Zmlj
        FORMATS                     VST3 AU Standalone
        PRODUCT_NAME                "ZEMLJA"
        DESCRIPTION                 "Polyphonic MPE Synthesizer"
        IS_SYNTH                    TRUE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           TRUE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     FALSE
        VST3_CATEGORIES             Instrument Synth
        AU_MAIN_TYPE                kAudioUnitType_MusicDevice)

    # Logo + optional brand font (drop Syne-Bold.ttf into Resources/Fonts)
    file(GLOB ZEMLJA_FONT_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts/*.ttf ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts/*.otf)
    juce_add_binary_data(ZemljaAssets SOURCES Resources/zemlja_logo.png ${ZEMLJA_FONT_FILES})

    target_sources(Zemlja PRIVATE
        ${ZEMLJA_ENGINE_SOURCES}
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
        Source/Plugin/ParameterLayout.h
        Source/Plugin/ParameterLayout.cpp
        Source/Plugin/PresetManager.h
        Source/Plugin/PresetManager.cpp
        Source/UI/Theme.h
        Source/UI/LookAndFeel.h
        Source/UI/LookAndFeel.cpp
        Source/UI/Controls.h
        Source/UI/Controls.cpp)

    target_include_directories(Zemlja PRIVATE Source)

    target_compile_definitions(Zemlja PUBLIC
        ${ZEMLJA_COMMON_DEFINITIONS}
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(Zemlja
        PRIVATE
            ZemljaAssets
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# ---- Headless DSP tests -----------------------------------------------------
if(ZEMLJA_BUILD_TESTS)
    juce_add_console_app(ZemljaEngineTests PRODUCT_NAME "ZemljaEngineTests")

    target_sources(ZemljaEngineTests PRIVATE
        ${ZEMLJA_ENGINE_SOURCES}
        Tests/EngineTests.cpp)

    target_include_directories(ZemljaEngineTests PRIVATE Source)
    target_compile_definitions(ZemljaEngineTests PRIVATE ${ZEMLJA_COMMON_DEFINITIONS})

    target_link_libraries(ZemljaEngineTests
        PRIVATE
            juce::juce_audio_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    enable_testing()
    add_test(NAME ZemljaEngineTests COMMAND ZemljaEngineTests)
endif()

# ---- Offline demo renderer -------------------------------------------------
if(ZEMLJA_BUILD_TESTS)
    juce_add_console_app(ZemljaDemoRender PRODUCT_NAME "ZemljaDemoRender")
    target_sources(ZemljaDemoRender PRIVATE ${ZEMLJA_ENGINE_SOURCES} Tools/DemoRender.cpp)
    target_include_directories(ZemljaDemoRender PRIVATE Source)
    target_compile_definitions(ZemljaDemoRender PRIVATE ${ZEMLJA_COMMON_DEFINITIONS})
    target_link_libraries(ZemljaDemoRender PRIVATE juce::juce_audio_basics
        PUBLIC juce::juce_recommended_config_flags)
endif()

# ---- Plugin-level tests (processor/state/presets/editor) ------------------
if(ZEMLJA_BUILD_PLUGIN AND ZEMLJA_BUILD_TESTS)
    juce_add_console_app(ZemljaPluginTests PRODUCT_NAME "ZemljaPluginTests")
    target_sources(ZemljaPluginTests PRIVATE Tests/PluginTests.cpp)
    target_include_directories(ZemljaPluginTests PRIVATE Source)
    target_compile_definitions(ZemljaPluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ZemljaPluginTests PRIVATE Zemlja ZemljaAssets juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags)
    add_test(NAME ZemljaPluginTests COMMAND ZemljaPluginTests)
endif()

# ---- DSP validation report (Step 7) ------------------------------------------
if(ZEMLJA_BUILD_TESTS)
    juce_add_console_app(ZemljaDspReport PRODUCT_NAME "ZemljaDspReport")
    target_sources(ZemljaDspReport PRIVATE ${ZEMLJA_ENGINE_SOURCES} Tools/DspReport.cpp)
    target_include_directories(ZemljaDspReport PRIVATE Source)
    target_compile_definitions(ZemljaDspReport PRIVATE ${ZEMLJA_COMMON_DEFINITIONS})
    target_link_libraries(ZemljaDspReport PRIVATE juce::juce_audio_basics PUBLIC juce::juce_recommended_config_flags)
endif()
