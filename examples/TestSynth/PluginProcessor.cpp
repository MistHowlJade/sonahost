#include "PluginProcessor.h"

SonahostTestSynthProcessor::SonahostTestSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter (gainParam = new juce::AudioParameterFloat (
        juce::ParameterID { "gain", 1 }, "Gain",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.7f));
    addParameter (brightnessParam = new juce::AudioParameterFloat (
        juce::ParameterID { "brightness", 1 }, "Brightness",
        juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f));
}

void SonahostTestSynthProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    for (auto& v : voices)
        v = Voice {};
}

bool SonahostTestSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void SonahostTestSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                               juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const float gain = gainParam->get();
    const float brightness = brightnessParam->get();
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    auto handleMidi = [this] (const juce::MidiMessage& msg)
    {
        if (msg.isNoteOn())
        {
            // 找空闲声部，没有就抢占第一个
            Voice* target = nullptr;
            for (auto& v : voices)
                if (v.note < 0) { target = &v; break; }
            if (target == nullptr)
                target = &voices.front();

            target->note = msg.getNoteNumber();
            target->frequency = juce::MidiMessage::getMidiNoteInHertz (msg.getNoteNumber());
            target->phase = 0.0;
            target->velocity = msg.getFloatVelocity();
            target->envelope = 0.0f;
            target->releasing = false;
        }
        else if (msg.isNoteOff())
        {
            for (auto& v : voices)
                if (v.note == msg.getNoteNumber())
                    v.releasing = true;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            for (auto& v : voices)
                v.releasing = true;
        }
    };

    int samplePos = 0;
    auto renderRange = [&] (int start, int count)
    {
        if (count <= 0)
            return;

        for (int i = 0; i < count; ++i)
        {
            float sample = 0.0f;

            for (auto& v : voices)
            {
                if (v.note < 0)
                    continue;

                // 包络：5ms 起音，松开后约 250ms 释放
                if (v.releasing)
                {
                    v.envelope -= 1.0f / (0.25f * (float) currentSampleRate);
                    if (v.envelope <= 0.0f)
                    {
                        v.envelope = 0.0f;
                        v.note = -1;
                        continue;
                    }
                }
                else
                {
                    v.envelope = juce::jmin (1.0f, v.envelope + 1.0f / (0.005f * (float) currentSampleRate));
                }

                const double phaseInc = v.frequency / currentSampleRate;
                v.phase += phaseInc;
                if (v.phase >= 1.0)
                    v.phase -= 1.0;

                const float sine = std::sin (juce::MathConstants<float>::twoPi * (float) v.phase);
                const float saw = 2.0f * (float) v.phase - 1.0f;
                const float wave = sine * (1.0f - brightness) + saw * brightness * 0.6f;

                sample += wave * v.envelope * v.velocity;
            }

            sample *= gain * 0.5f;

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addSample (ch, start + i, sample);
        }
    };

    for (const auto metadata : midi)
    {
        const int eventPos = juce::jlimit (0, numSamples, metadata.samplePosition);
        renderRange (samplePos, eventPos - samplePos);
        handleMidi (metadata.getMessage());
        samplePos = eventPos;
    }
    renderRange (samplePos, numSamples - samplePos);
}

juce::AudioProcessorEditor* SonahostTestSynthProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

void SonahostTestSynthProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, false);
    stream.writeFloat (gainParam->get());
    stream.writeFloat (brightnessParam->get());
}

void SonahostTestSynthProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false);
    if (sizeInBytes >= 8)
    {
        *gainParam = stream.readFloat();
        *brightnessParam = stream.readFloat();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SonahostTestSynthProcessor();
}
