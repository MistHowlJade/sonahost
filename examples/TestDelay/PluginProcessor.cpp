#include "PluginProcessor.h"

SonahostTestDelayProcessor::SonahostTestDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter (mixParam = new juce::AudioParameterFloat (
        juce::ParameterID { "mix", 1 }, "Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f));
    addParameter (feedbackParam = new juce::AudioParameterFloat (
        juce::ParameterID { "feedback", 1 }, "Feedback",
        juce::NormalisableRange<float> (0.0f, 0.9f), 0.35f));
    addParameter (gainParam = new juce::AudioParameterFloat (
        juce::ParameterID { "gain", 1 }, "Gain",
        juce::NormalisableRange<float> (0.0f, 2.0f), 1.0f));
}

void SonahostTestDelayProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    const int delaySamples = (int) (sampleRate * 2.0); // 最长 2 秒
    delayBuffer.setSize (2, juce::jmax (1, delaySamples));
    delayBuffer.clear();
    writePosition = 0;
}

bool SonahostTestDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();
    return (mainIn == juce::AudioChannelSet::stereo() && mainOut == juce::AudioChannelSet::stereo())
        || (mainIn == juce::AudioChannelSet::mono() && mainOut == juce::AudioChannelSet::mono());
}

void SonahostTestDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const float mix = mixParam->get();
    const float feedback = feedbackParam->get();
    const float gain = gainParam->get();

    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (buffer.getNumChannels(), delayBuffer.getNumChannels());
    const int delayLength = delayBuffer.getNumSamples();
    // 固定 375ms 延迟（120 BPM 的附点八分）
    const int delaySamples = juce::jlimit (1, delayLength - 1, (int) (currentSampleRate * 0.375));

    for (int i = 0; i < numSamples; ++i)
    {
        const int readPosition = (writePosition - delaySamples + delayLength) % delayLength;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float input = buffer.getSample (ch, i);
            const float delayed = delayBuffer.getSample (ch, readPosition);
            delayBuffer.setSample (ch, writePosition, input + delayed * feedback);
            buffer.setSample (ch, i, (input * (1.0f - mix) + delayed * mix) * gain);
        }

        writePosition = (writePosition + 1) % delayLength;
    }

    // 多余声道清零，避免残留
    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
}

juce::AudioProcessorEditor* SonahostTestDelayProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

void SonahostTestDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, false);
    stream.writeFloat (mixParam->get());
    stream.writeFloat (feedbackParam->get());
    stream.writeFloat (gainParam->get());
}

void SonahostTestDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false);
    if (sizeInBytes >= 12)
    {
        *mixParam = stream.readFloat();
        *feedbackParam = stream.readFloat();
        *gainParam = stream.readFloat();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SonahostTestDelayProcessor();
}
