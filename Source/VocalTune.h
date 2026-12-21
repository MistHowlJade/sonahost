#pragma once

#include <JuceHeader.h>

// 离线人声修音（纯算法，不依赖 UI）。
//
// 算法：
//   1. 读入音频（AudioFormatManager basic formats，WAV/FLAC/MP3 等），
//      单声道化做分析；输出保持输入声道数与采样率、时长不变，WAV 16bit。
//   2. 基频检测：帧 2048、hop 512，YIN 式差分函数 + 累积均值归一化
//      （CMNDF），差分函数经 FFT 自相关加速；检测范围 65–1000 Hz。
//      中值滤波去野点，RMS 门限 + CMNDF 置信度判有声/无声。
//   3. 目标音高：每帧基频吸附到调内最近音（大调 / 自然小调音阶），
//      按 strength 在原音高与目标音高之间插值（对数域），
//      单帧修正量钳制在 ±2 半音内，防基频倍频误检造成大跳。
//   4. 移调保时长：WSOLA 式粒度拼接——Hann 窗粒度 2048、合成 hop 512，
//      粒度按目标比例重采样（线性插值），拼接前在 ±256 采样内搜索
//      与已合成波形相关性最高的偏移以减小相消；多声道共用同一偏移
//      保持声像。无基频帧比例为 1、偏移为 0，原样通过。
//
// 边界（重要）：只适合单人声干声。伴奏与人声混在一起时基频检测会
// 抓错对象、移调会连伴奏一起动，结果不可用；和声/合唱、多人声、
// 强混响与明显气声段落效果也会打折。这是离线处理，整文件读入内存，
// 超过约 15 分钟的文件会直接报错而不是硬撑。
namespace VocalTune
{
struct Result
{
    bool ok = false;
    juce::String error;                    // ok=false 时的中文错误说明
    double medianDeviationCentsBefore = 0.0; // 有声帧距调内最近音的中位偏差（音分，绝对值）
    double medianDeviationCentsAfter = 0.0;  // 修正后（按实际施加的修正量折算）
    int voicedFrames = 0;                  // 检出基频的帧数
};

// keyRootPitchClass: 0=C, 1=C#, ..., 11=B
// minorScale: false=大调，true=自然小调
// strength: 0=不修，1=完全吸附到调内最近音
// 全程无有声帧（静音/纯噪声）时原样写出并返回 ok=true、voicedFrames=0。
Result processFile (const juce::File& input, const juce::File& output,
                    int keyRootPitchClass, bool minorScale, float strength);
} // namespace VocalTune
