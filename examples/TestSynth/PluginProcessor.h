#pragma once

#include <JuceHeader.h>

// 声宿自制测试乐器：正弦 + 锯齿混合合成器，响应 MIDI 音符。
// 用途：验证宿主能真实扫描、加载、喂 MIDI 并渲染出声音。
class SonahostTestSynthProcessor final : public juce::AudioProcessor
{
public:
    SonahostTestSynthProcessor();
    ~SonahostTestSynthProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    struct Voice
    {
        int note = -1;
        double phase = 0.0;
        double frequency = 440.0;
        float velocity = 0.0f;
        float envelope = 0.0f;
        bool releasing = false;
    };

    static constexpr int maxVoices = 16;
    std::array<Voice, maxVoices> voices;
    double currentSampleRate = 44100.0;

    juce::AudioParameterFloat* gainParam = nullptr;
    juce::AudioParameterFloat* brightnessParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SonahostTestSynthProcessor)
};
