#pragma once

#include <JuceHeader.h>

// 无头自检：真实扫描/加载两个 VST3（乐器+效果），喂 MIDI 离线渲染 WAV，
// 输出 JSON 报告。返回进程退出码（0 = 通过且非静音）。
int runSelfTest (const juce::StringArray& args);

// 无头扫描：扫描一个目录或单个 .vst3，输出 JSON。
// 损坏的插件应被报错跳过、宿主不崩溃，退出码 0。
int runScanTest (const juce::String& path);
