cmake_minimum_required(VERSION 3.22)
project(VozTono VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(VozTono PRODUCT_NAME "VozTono" COMPANY_NAME "VozTono"
  PLUGIN_MANUFACTURER_CODE Vztn PLUGIN_CODE Vzt1 FORMATS VST3 Standalone
  MICROPHONE_PERMISSION_ENABLED TRUE)
target_sources(VozTono PRIVATE Source/Plugin.cpp)
target_compile_definitions(VozTono PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(VozTono PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
