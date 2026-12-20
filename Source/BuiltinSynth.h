#pragma once

#include <JuceHeader.h>

struct tsf;

// 内置采样音源：TinySoundFont（MIT）+ 精简音色库（源自 FluidR3 GM，MIT）。
// 打开软件不装任何插件就能演奏；VST3 乐器是扩展，不是必需品。
class BuiltinSynth
{
public:
    struct Instrument
    {
        const char* nameUtf8;
        int bank;
        int preset;
    };

    static const std::vector<Instrument>& instruments();
    static juce::File findSoundbankFile();

    BuiltinSynth();
    ~BuiltinSynth();

    // 消息线程调用。加载音色库（只加载一次），失败返回错误信息。
    juce::String loadSoundbank (const juce::File& file = {});
    bool isLoaded() const { return synth != nullptr; }
    juce::String getSoundbankPath() const { return soundbankPath; }
    int getPresetCount() const;

    void prepare (double sampleRate, int blockSize);
    void releaseResources();

    // 单乐器演奏模式：选内置乐器（键盘/MIDI 输入走通道 0，鼓组自动映射）
    void setInstrument (int index);
    int getInstrumentIndex() const { return instrumentIndex; }

    // 多通道模式（MIDI 文件渲染）：按文件里的 program change 选音色
    void resetChannelsForMidiFile();

    // 音频线程调用（调用方持锁保证与 setInstrument/load 不并发）。
    // multiChannel=false 时所有 MIDI 强制走通道 0 当前乐器；
    // true 时尊重原始通道与 program change。
    void process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool multiChannel);

    void setReverbMix (float mix) { reverbMix = juce::jlimit (0.0f, 0.6f, mix); }

    // 编曲混音台：逐通道音量/声像（0..1 / -1..1）
    void setChannelVolume (int channel, float volume);
    void setChannelPan (int channel, float pan);

private:
    void applyInstrumentToChannel();
    void handleMessage (const juce::MidiMessage& msg, bool multiChannel);
    void renderSegment (juce::AudioBuffer<float>& buffer, int start, int numSamples);

    // 轻量 Schroeder 混响（4 comb + 2 allpass），给采样音色空间感
    struct Reverb
    {
        static constexpr int numCombs = 4;
        std::array<std::vector<float>, numCombs * 2> combBuffers;
        std::array<int, numCombs * 2> combPos {};
        std::array<float, numCombs * 2> combState {};
        std::array<std::vector<float>, 4> allpassBuffers;
        std::array<int, 4> allpassPos {};
        void prepare (double sampleRate);
        void process (float* left, float* right, int numSamples, float mix);
    };

    tsf* synth = nullptr;
    juce::String soundbankPath;
    double sampleRate = 48000.0;
    int instrumentIndex = 0;
    float reverbMix = 0.16f;
    std::vector<float> interleaved; // 预分配渲染缓冲，音频线程零分配
    Reverb reverb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BuiltinSynth)
};
