cmake_minimum_required(VERSION 3.22)

project(Sonahost VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------------------
# 声宿 Sonahost —— 内置音色 + VST3 插件宿主
# ---------------------------------------------------------------------------
juce_add_gui_app(Sonahost
    PRODUCT_NAME "Sonahost"
    COMPANY_NAME "Sonahost"
    BUNDLE_ID "com.sonahost.host"
    VERSION ${PROJECT_VERSION})

juce_generate_juce_header(Sonahost)

target_sources(Sonahost PRIVATE
    Source/Main.cpp
    Source/BuiltinSynth.cpp
    Source/Arrangement.cpp
    Source/HostEngine.cpp
    Source/MainComponent.cpp
    Source/PianoRoll.cpp
    Source/VocalTune.cpp
    Source/SonahostLookAndFeel.cpp
    Source/SelfTest.cpp)

target_compile_definitions(Sonahost PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_PLUGINHOST_LV2=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Sonahost,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Sonahost,JUCE_VERSION>")

target_link_libraries(Sonahost PRIVATE
    juce::juce_gui_basics
    juce::juce_events
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 高效轻量：Release 构建后 strip 符号，减小主程序体积（Windows 靠 /OPT 链接优化）
if(NOT WIN32 AND NOT APPLE)
    add_custom_command(TARGET Sonahost POST_BUILD
        COMMAND ${CMAKE_STRIP} "$<TARGET_FILE:Sonahost>"
        COMMENT "Stripping Sonahost symbols")
endif()

# ---------------------------------------------------------------------------
# 自制测试 VST3 插件（乐器 + 效果），用于验证宿主能真实加载/渲染
# ---------------------------------------------------------------------------
juce_add_plugin(SonahostTestSynth
    COMPANY_NAME "Sonahost"
    BUNDLE_ID "com.sonahost.testsynth"
    PLUGIN_MANUFACTURER_CODE Snhs
    PLUGIN_CODE Stsy
    FORMATS VST3
    PRODUCT_NAME "SonahostTestSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES "Instrument" "Synth")

juce_generate_juce_header(SonahostTestSynth)

target_sources(SonahostTestSynth PRIVATE
    examples/TestSynth/PluginProcessor.cpp)

target_compile_definitions(SonahostTestSynth PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SonahostTestSynth PRIVATE
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

juce_add_plugin(SonahostTestDelay
    COMPANY_NAME "Sonahost"
    BUNDLE_ID "com.sonahost.testdelay"
    PLUGIN_MANUFACTURER_CODE Snhs
    PLUGIN_CODE Stdl
    FORMATS VST3
    PRODUCT_NAME "SonahostTestDelay"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES "Fx" "Delay")

juce_generate_juce_header(SonahostTestDelay)

target_sources(SonahostTestDelay PRIVATE
    examples/TestDelay/PluginProcessor.cpp)

target_compile_definitions(SonahostTestDelay PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SonahostTestDelay PRIVATE
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 测试插件同样 strip，减小体积
if(NOT WIN32 AND NOT APPLE)
    foreach(plugin_target SonahostTestSynth_VST3 SonahostTestDelay_VST3)
        if(TARGET ${plugin_target})
            add_custom_command(TARGET ${plugin_target} POST_BUILD
                COMMAND ${CMAKE_STRIP} "$<TARGET_FILE:${plugin_target}>"
                COMMENT "Stripping ${plugin_target} symbols")
        endif()
    endforeach()
endif()
