#pragma once

#include <JuceHeader.h>

// 各平台 VST3 标准目录与声宿配置目录
namespace sonahost
{

inline juce::File getConfigDirectory()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Sonahost");
    dir.createDirectory();
    return dir;
}

inline juce::FileSearchPath getStandardVst3Directories()
{
    juce::FileSearchPath path;

   #if JUCE_WINDOWS
    path.add (juce::File ("C:\\Program Files\\Common Files\\VST3"));
    path.add (juce::File ("C:\\Program Files (x86)\\Common Files\\VST3"));
   #elif JUCE_MAC
    path.add (juce::File ("/Library/Audio/Plug-Ins/VST3"));
    path.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                  .getChildFile ("Library/Audio/Plug-Ins/VST3"));
   #elif JUCE_LINUX
    path.add (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".vst3"));
    path.add (juce::File ("/usr/lib/vst3"));
    path.add (juce::File ("/usr/local/lib/vst3"));
   #endif

    return path;
}

inline juce::String describeStandardDirectories()
{
   #if JUCE_WINDOWS
    return "C:\\Program Files\\Common Files\\VST3";
   #elif JUCE_MAC
    return juce::String::fromUTF8 ("/Library/Audio/Plug-Ins/VST3 和 ~/Library/Audio/Plug-Ins/VST3");
   #else
    return juce::String::fromUTF8 ("~/.vst3、/usr/lib/vst3、/usr/local/lib/vst3");
   #endif
}

} // namespace sonahost
