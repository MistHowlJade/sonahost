#pragma once

#include <JuceHeader.h>
#include "BuiltinSynth.h"
#include "Arrangement.h"

// 声宿音频引擎：内置采样乐器（开箱即用）或 VST3 乐器槽 + 4 个效果槽串联，
// 主增益、电平、录音。选「无」时音频输入直通效果链，方便人声过效果录音。
class HostEngine final : public juce::AudioPlayHead
{
public:
    static constexpr int numEffectSlots = 4;
    static constexpr int instrumentSlot = 0;
    static constexpr int totalSlots = 1 + numEffectSlots;

    struct Slot
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        juce::PluginDescription description;
        bool hasPlugin = false;
        bool bypassed = false;
    };

    HostEngine();
    ~HostEngine() override;

    void prepare (double sampleRate, int blockSize);
    void releaseResources();

    // 音频线程调用。buffer 进入时可含输入音频，出来是主输出。
    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);

    // 消息线程调用。返回被替换掉的旧插件（调用方负责在锁外销毁，
    // 且必须先关掉它的编辑器窗口）。
    std::unique_ptr<juce::AudioPluginInstance> setPlugin (
        int slotIndex,
        std::unique_ptr<juce::AudioPluginInstance> plugin,
        const juce::PluginDescription& description);

    std::unique_ptr<juce::AudioPluginInstance> clearPlugin (int slotIndex);
    void setBypassed (int slotIndex, bool shouldBypass);
    bool isBypassed (int slotIndex) const;
    bool slotHasPlugin (int slotIndex) const;
    juce::String slotPluginName (int slotIndex) const;
    juce::AudioPluginInstance* getPlugin (int slotIndex) const;
    juce::PluginDescription getSlotDescription (int slotIndex) const;

    // 内置音色：index 0..6 选乐器，-1 表示无（音频输入直通）。
    // 加载 VST3 乐器后自动切到插件；再选内置乐器切回来。
    juce::String setBuiltinInstrument (int index);
    int getBuiltinInstrument() const { return builtinIndex; }
    bool isBuiltinActive() const { return builtinActive; }
    juce::String builtinInstrumentName() const;
    BuiltinSynth& getBuiltinSynth() { return builtinSynth; }

    // 多轨编曲（内置音色播放，过效果链与主增益，可录音）
    juce::String loadArrangement (const juce::File& midiFile);
    void playArrangement();
    void stopArrangement();
    juce::String exportArrangement (const juce::File& outputFile);
    Arrangement& getArrangement() { return arrangement; }

    void setMasterGain (float gain) { masterGain.store (gain); }
    float getMasterGain() const { return masterGain.load(); }
    float getPeakLevel() const { return peakLevel.load(); }
    void setBpm (double bpm) { currentBpm.store (bpm); }
    double getBpm() const { return currentBpm.load(); }

    double getSampleRate() const { return sampleRate; }
    int getBlockSize() const { return blockSize; }

    // 录音：把主输出写成 WAV。返回空字符串表示成功，否则是错误信息。
    juce::String startRecording (const juce::File& file);
    void stopRecording();
    bool isRecording() const { return activeWriter.load() != nullptr; }

    // AudioPlayHead
    juce::Optional<PositionInfo> getPosition() const override;

private:
    void preparePlugin (juce::AudioPluginInstance& plugin, bool isInstrument);

    std::array<Slot, totalSlots> slots;
    BuiltinSynth builtinSynth;
    Arrangement arrangement;
    int builtinIndex = 0;       // 默认内置钢琴，开箱出声
    bool builtinActive = true;
    juce::CriticalSection processLock;
    juce::MidiBuffer emptyMidiBuffer; // 预分配，音频线程零分配

    double sampleRate = 44100.0;
    int blockSize = 512;
    std::atomic<float> masterGain { 0.8f };
    std::atomic<float> peakLevel { 0.0f };
    std::atomic<double> currentBpm { 120.0 };
    std::atomic<juce::int64> positionInSamples { 0 };

    juce::TimeSliceThread recordThread { "Sonahost Recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threadedWriter;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> activeWriter { nullptr };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostEngine)
};
