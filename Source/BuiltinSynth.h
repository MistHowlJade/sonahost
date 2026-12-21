#pragma once

#include <JuceHeader.h>

#include <utility>
#include <vector>

struct tsf;

// 内置采样音源：TinySoundFont（MIT）+ 完整 FluidR3 GM 音色库（MIT）。
// 打开软件不装任何插件就能演奏；VST3 乐器是扩展，不是必需品。
// 乐器表在加载音色库后由库内全部真实 preset 动态枚举构建
// （bank0 GM 128 件 + bank8/9/16 变体 + bank128 鼓组，共 189 件）。
class BuiltinSynth
{
public:
    struct Instrument
    {
        juce::String name;        // 中文名（变体音色为英文名）
        juce::String englishName; // SF2 里的原始 preset 名
        int bank = 0;
        int preset = 0;
        juce::String category;    // 中文分类（钢琴/吉他/鼓组…）
        bool isDrums = false;     // bank 128 鼓组
    };

    // 全部乐器表。排序：bank0 按 preset 升序 → bank8/9/16（及其它旋律 bank）
    // 按 bank、preset 升序 → bank128 鼓组。下标 0 恒为 bank0 preset0 钢琴。
    // 加载音色库前返回仅含钢琴的占位表；加载后整表替换为枚举结果，
    // 因此不要跨 loadSoundbank() 长期持有表内元素的引用/指针。
    static const std::vector<Instrument>& instruments();

    // 旧版精选 28 件乐器的 (bank, preset) 映射，下标即旧工程存的精选下标，
    // 供工程兼容迁移：legacyCurated()[oldIndex] → findInstrumentIndex(bank, preset)。
    static const std::vector<std::pair<int, int>>& legacyCurated();

    static juce::File findSoundbankFile();

    BuiltinSynth();
    ~BuiltinSynth();

    // 消息线程调用。加载音色库（只加载一次），失败返回错误信息。
    // 成功后枚举全部 preset 重建乐器表，并尽量保留当前选中乐器（按 bank/preset）。
    juce::String loadSoundbank (const juce::File& file = {});
    bool isLoaded() const { return synth != nullptr; }
    juce::String getSoundbankPath() const { return soundbankPath; }
    int getPresetCount() const;

    void prepare (double sampleRate, int blockSize);
    void releaseResources();

    // 单乐器演奏模式：选内置乐器（键盘/MIDI 输入走通道 0，鼓组自动映射）。
    // index 为 instruments() 全部乐器表的下标。
    void setInstrument (int index);
    int getInstrumentIndex() const { return instrumentIndex; }

    // 按 bank/preset 在全部乐器表中查找下标，找不到返回 -1。
    int findInstrumentIndex (int bank, int preset) const;
    // 当前选中乐器；表为空或下标越界时返回 nullptr。
    const Instrument* currentInstrument() const;
    // 全部乐器表的分类清单（去重、保持首次出现顺序）。
    juce::StringArray categories() const;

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
