#pragma once

#include <JuceHeader.h>

// 无头自检：真实扫描/加载两个 VST3（乐器+效果），喂 MIDI 离线渲染 WAV，
// 输出 JSON 报告。返回进程退出码（0 = 通过且非静音）。
int runSelfTest (const juce::StringArray& args);

// 无头扫描：扫描一个目录或单个 .vst3，输出 JSON。
// 损坏的插件应被报错跳过、宿主不崩溃，退出码 0。
int runScanTest (const juce::String& path);

// 无头渲染 MIDI 文件：用内置音色库多通道渲染成 WAV，输出 JSON（RMS/峰值）。
// args: <输入.mid> <输出.wav> [音色库.sf2]
int runRenderMidi (const juce::StringArray& args);

// 内置音色自检：逐个乐器弹音阶/鼓点渲染，验证每个音色都非静音。
// args: <输出.wav> [音色库.sf2]
int runBuiltinTest (const juce::StringArray& args);

// 编曲自检：导入 MIDI 分轨 + 导出 WAV，输出 JSON（轨道列表/RMS/峰值）。
// args: <输入.mid> <输出.wav> [音色库.sf2]
int runArrangementTest (const juce::StringArray& args);

// 修音自检：合成跑调人声（A4 偏高 40 音分）→ 修音 → 验证偏差下降。
// args: <输出.wav>
int runVocalTest (const juce::StringArray& args);

// 卷帘自检：音符导出 MIDI + renderBlock 渲染事件计数。
// args: <输出.mid>
int runPianoRollTest (const juce::StringArray& args);
