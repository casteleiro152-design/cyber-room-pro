cmake_minimum_required(VERSION 3.22)
project(CyberRoomPro VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Plugin VST3
juce_add_plugin(CyberRoomPro
    COMPANY_NAME "CyberAudio"
    PLUGIN_MANUFACTURER_CODE Cybr
    PLUGIN_CODE CrPr
    FORMATS VST3
    VST3_CATEGORIES Fx EQ
    PRODUCT_NAME "Cyber Room Pro")

target_sources(CyberRoomPro PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp)

target_compile_definitions(CyberRoomPro PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CyberRoomPro
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)

# App de medicion
juce_add_gui_app(CyberRoomProMeasure PRODUCT_NAME "Cyber Room Pro Measure")
target_sources(CyberRoomProMeasure PRIVATE Source/Measure/Main.cpp)
target_compile_definitions(CyberRoomProMeasure PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(CyberRoomProMeasure
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)

# Soporte ASIO para Cyber Room Measure (se activa automaticamente si existe el ASIO SDK)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/asiosdk/common/iasiodrv.h")
    message(STATUS "CyberRoomProMeasure: ASIO SDK encontrado, habilitando JUCE_ASIO=1")
    target_include_directories(CyberRoomProMeasure PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/asiosdk/common")
    target_compile_definitions(CyberRoomProMeasure PRIVATE JUCE_ASIO=1)
endif()
