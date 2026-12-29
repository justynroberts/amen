cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(Amen VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(AMEN_INSTALL "Copy the built plugins into your plugin folders" ON)
option(AMEN_TOOLS "Build the headless smoke test and screenshot tool" OFF)
set(AMEN_JUCE_PATH "" CACHE PATH "Use a local JUCE checkout instead of downloading it")

if(AMEN_JUCE_PATH)
    add_subdirectory(${AMEN_JUCE_PATH} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(Amen
    COMPANY_NAME "Fintonlabs"
    BUNDLE_ID com.fintonlabs.amen
    PLUGIN_MANUFACTURER_CODE Fntn
    PLUGIN_CODE Amn1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Amen"
    PLUGIN_NAME "Amen!"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${AMEN_INSTALL}
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

# CLAP, through clap-juce-extensions: a local checkout with -DAMEN_CLAP_PATH, otherwise the pinned commit is fetched.
# CLAP_ID never changes: hosts find the plug-in by it.
set(AMEN_CLAP_PATH "" CACHE PATH "Path to a clap-juce-extensions checkout (optional)")
if(AMEN_CLAP_PATH)
    add_subdirectory("${AMEN_CLAP_PATH}" clap-juce-extensions EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(clap-juce-extensions GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git GIT_TAG 7adee3a1bd4684d4caa5601100e364abccff4b4d)
    FetchContent_MakeAvailable(clap-juce-extensions)
endif()
clap_juce_extensions_plugin(TARGET Amen CLAP_ID "com.fintonlabs.amen" CLAP_FEATURES instrument sampler drum)

juce_add_binary_data(AmenAssets SOURCES
    assets/FragmentMono-Regular.ttf
    assets/icons/dice_three.svg
    assets/icons/drag_hand_gesture.svg
    assets/icons/folder.svg
    assets/icons/half_moon.svg
    assets/icons/lock.svg
    assets/icons/play.svg
    assets/icons/sun_light.svg)

target_sources(Amen PRIVATE
    plugin/PluginProcessor.cpp
    plugin/PluginEditor.cpp)

target_include_directories(Amen PUBLIC core plugin)

target_compile_definitions(Amen PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Amen
    PRIVATE
        AmenAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(AMEN_TOOLS)
    # Links the plugin's own code and drives it without a host.
    add_executable(AmenShot tools/shot.cpp)
    target_include_directories(AmenShot PRIVATE $<TARGET_PROPERTY:Amen,INCLUDE_DIRECTORIES>)
    target_compile_definitions(AmenShot PRIVATE $<TARGET_PROPERTY:Amen,COMPILE_DEFINITIONS>)
    target_link_libraries(AmenShot PRIVATE Amen)
endif()
