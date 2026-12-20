#pragma once

#include <JuceHeader.h>

// 声宿音频引擎：1 个乐器槽 + 4 个效果槽串联，主增益、电平、录音。
// 没有乐器时，音频输入（麦克风/线路）直通效果链，方便人声过效果录音。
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
