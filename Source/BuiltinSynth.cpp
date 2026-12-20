#include "BuiltinSynth.h"
#include "PluginPaths.h"

#define TSF_IMPLEMENTATION
#include "third_party/tsf.h"

const std::vector<BuiltinSynth::Instrument>& BuiltinSynth::instruments()
{
    // 完整 FluidR3 GM 音色库（128 件乐器 + 多套鼓组）中精选的常用乐器，
    // MIDI 文件渲染时则按 program change 用到库里全部音色。
    static const std::vector<Instrument> list {
        { "钢琴",         0,   0  },
        { "电钢琴",       0,   4  },
        { "羽管键琴",     0,   6  },
        { "马林巴",       0,   12 },
        { "管风琴",       0,   19 },
        { "木吉他",       0,   24 },
        { "电吉他",       0,   27 },
        { "失真吉他",     0,   30 },
        { "原声贝斯",     0,   32 },
        { "电贝斯",       0,   33 },
        { "合成贝斯",     0,   38 },
        { "小提琴",       0,   40 },
        { "弦乐拨奏",     0,   45 },
        { "竖琴拨弦",     0,   46 },
        { "弦乐",         0,   48 },
        { "合成弦乐",     0,   50 },
        { "合唱",         0,   52 },
        { "铜管",         0,   61 },
        { "萨克斯",       0,   65 },
        { "长笛",         0,   73 },
        { "方波主音",     0,   80 },
        { "超锯齿",       0,   81 },
        { "Pad 铺底",     0,   89 },
        { "Pad 光晕",     0,   94 },
        { "鼓组·标准",    128, 0  },
        { "鼓组·强力",    128, 16 },
        { "鼓组·电子",    128, 24 },
        { "鼓组·808",     128, 25 },
    };
    return list;
}

juce::File BuiltinSynth::findSoundbankFile()
{
    if (const char* env = std::getenv ("SONAHOST_SOUNDBANK"))
    {
        const juce::File f (juce::String::fromUTF8 (env));
        if (f.existsAsFile())
            return f;
    }

    const auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                            .getParentDirectory();
    const juce::File candidates[] = {
        exeDir.getChildFile ("soundbank/sonahost.sf2"),
        exeDir.getChildFile ("sonahost.sf2"),
        exeDir.getParentDirectory().getChildFile ("soundbank/sonahost.sf2"), // macOS .app/Contents/MacOS
        exeDir.getParentDirectory().getChildFile ("Resources/soundbank/sonahost.sf2"),
        juce::File::getCurrentWorkingDirectory().getChildFile ("soundbank/sonahost.sf2"),
        sonahost::getConfigDirectory().getChildFile ("soundbank/sonahost.sf2"),
    };
    for (const auto& f : candidates)
        if (f.existsAsFile())
            return f;
    return {};
}

BuiltinSynth::BuiltinSynth() = default;

BuiltinSynth::~BuiltinSynth()
{
    if (synth != nullptr)
        tsf_close (synth);
}

juce::String BuiltinSynth::loadSoundbank (const juce::File& file)
{
    if (synth != nullptr)
        return {};

    const auto target = file.existsAsFile() ? file : findSoundbankFile();
    if (! target.existsAsFile())
        return juce::String::fromUTF8 ("找不到内置音色库 soundbank/sonahost.sf2（应与程序放在同一目录）");

    synth = tsf_load_filename (target.getFullPathName().toRawUTF8());
    if (synth == nullptr)
        return juce::String::fromUTF8 ("内置音色库加载失败：") + target.getFullPathName();

    soundbankPath = target.getFullPathName();
    tsf_set_output (synth, TSF_STEREO_INTERLEAVED, (int) sampleRate, -10.0f);
    applyInstrumentToChannel();
    return {};
}

int BuiltinSynth::getPresetCount() const
{
    return synth != nullptr ? tsf_get_presetcount (synth) : 0;
}

void BuiltinSynth::prepare (double newSampleRate, int blockSize)
{
    sampleRate = newSampleRate > 0 ? newSampleRate : 48000.0;
    interleaved.assign ((size_t) juce::jmax (blockSize, 8192) * 2, 0.0f);
    reverb.prepare (sampleRate);
    if (synth != nullptr)
    {
        tsf_set_output (synth, TSF_STEREO_INTERLEAVED, (int) sampleRate, -10.0f);
        applyInstrumentToChannel();
    }
}

void BuiltinSynth::releaseResources()
{
    if (synth != nullptr)
        tsf_reset (synth);
}

void BuiltinSynth::applyInstrumentToChannel()
{
    if (synth == nullptr)
        return;
    const auto& inst = instruments()[(size_t) instrumentIndex];
    tsf_channel_set_bank_preset (synth, 0, inst.bank, inst.preset);
}

void BuiltinSynth::setInstrument (int index)
{
    instrumentIndex = juce::jlimit (0, (int) instruments().size() - 1, index);
    if (synth != nullptr)
    {
        tsf_reset (synth); // 换音色先停掉旧音，避免挂音
        applyInstrumentToChannel();
    }
}

void BuiltinSynth::setChannelVolume (int channel, float volume)
{
    if (synth != nullptr)
        tsf_channel_set_volume (synth, channel, juce::jlimit (0.0f, 1.5f, volume));
}

void BuiltinSynth::setChannelPan (int channel, float pan)
{
    if (synth != nullptr)
        tsf_channel_set_pan (synth, channel, juce::jlimit (0.0f, 1.0f, pan * 0.5f + 0.5f));
}

void BuiltinSynth::resetChannelsForMidiFile()
{
    if (synth == nullptr)
        return;
    tsf_reset (synth);
    // GM 默认：通道 10（索引 9）鼓组，其余钢琴，等 program change 覆盖
    for (int ch = 0; ch < 16; ++ch)
        tsf_channel_set_bank_preset (synth, ch, ch == 9 ? 128 : 0, 0);
}

void BuiltinSynth::handleMessage (const juce::MidiMessage& msg, bool multiChannel)
{
    if (synth == nullptr)
        return;
    const int ch = multiChannel ? msg.getChannel() - 1 : 0;

    if (msg.isNoteOn())
        tsf_channel_note_on (synth, ch, msg.getNoteNumber(), msg.getFloatVelocity());
    else if (msg.isNoteOff())
        tsf_channel_note_off (synth, ch, msg.getNoteNumber());
    else if (msg.isProgramChange() && multiChannel)
    {
        // bank 由之前的 CC0/CC32 决定（tsf 内部处理），这里只切 preset；
        // 鼓通道保持鼓组
        if (ch == 9)
            tsf_channel_set_bank_preset (synth, ch, 128, msg.getProgramChangeNumber());
        else
            tsf_channel_set_presetnumber (synth, ch, msg.getProgramChangeNumber(), 0);
    }
    else if (msg.isPitchWheel())
        tsf_channel_set_pitchwheel (synth, ch, msg.getPitchWheelValue());
    else if (msg.isController())
        tsf_channel_midi_control (synth, ch, msg.getControllerNumber(), msg.getControllerValue());
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        tsf_channel_midi_control (synth, ch, 123, 0);
}

void BuiltinSynth::renderSegment (juce::AudioBuffer<float>& buffer, int start, int numSamples)
{
    if (numSamples <= 0)
        return;
    if ((int) interleaved.size() < numSamples * 2)
        interleaved.assign ((size_t) numSamples * 2, 0.0f); // 仅异常大块时扩容一次

    tsf_render_float (synth, interleaved.data(), numSamples, 0);

    float* left = buffer.getWritePointer (0) + start;
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) + start : nullptr;
    for (int i = 0; i < numSamples; ++i)
    {
        left[i] += interleaved[(size_t) i * 2];
        if (right != nullptr)
            right[i] += interleaved[(size_t) i * 2 + 1];
    }
}

void BuiltinSynth::process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool multiChannel)
{
    if (synth == nullptr)
        return;

    const int total = buffer.getNumSamples();
    int pos = 0;
    for (const auto metadata : midi)
    {
        const int t = juce::jlimit (0, total, metadata.samplePosition);
        if (t > pos)
        {
            renderSegment (buffer, pos, t - pos);
            pos = t;
        }
        handleMessage (metadata.getMessage(), multiChannel);
    }
    if (pos < total)
        renderSegment (buffer, pos, total - pos);

    if (reverbMix > 0.001f && buffer.getNumChannels() >= 2)
        reverb.process (buffer.getWritePointer (0), buffer.getWritePointer (1), total, reverbMix);
}

//==============================================================================
void BuiltinSynth::Reverb::prepare (double sr)
{
    const int combMs[numCombs] = { 29, 31, 37, 41 };
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < numCombs; ++i)
        {
            const int len = juce::jmax (16, (int) (sr * combMs[i] / 1000.0) + (ch * 23));
            combBuffers[(size_t) (ch * numCombs + i)].assign ((size_t) len, 0.0f);
            combPos[(size_t) (ch * numCombs + i)] = 0;
            combState[(size_t) (ch * numCombs + i)] = 0.0f;
        }
    const int apMs[2] = { 5, 2 };
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 2; ++i)
        {
            const int len = juce::jmax (8, (int) (sr * apMs[i] / 1000.0) + (ch * 7));
            allpassBuffers[(size_t) (ch * 2 + i)].assign ((size_t) len, 0.0f);
            allpassPos[(size_t) (ch * 2 + i)] = 0;
        }
}

void BuiltinSynth::Reverb::process (float* left, float* right, int numSamples, float mix)
{
    float* channels[2] = { left, right };
    for (int ch = 0; ch < 2; ++ch)
    {
        float* data = channels[ch];
        for (int n = 0; n < numSamples; ++n)
        {
            const float input = data[n];
            float wet = 0.0f;
            for (int i = 0; i < numCombs; ++i)
            {
                const size_t idx = (size_t) (ch * numCombs + i);
                auto& buf = combBuffers[idx];
                if (buf.empty())
                    continue;
                int& pos = combPos[idx];
                float& state = combState[idx];
                const float out = buf[(size_t) pos];
                state = out * 0.28f + state * 0.72f;      // 低通阻尼
                buf[(size_t) pos] = input + state * 0.78f; // 反馈
                pos = (pos + 1) % (int) buf.size();
                wet += out;
            }
            wet *= 0.25f;
            for (int i = 0; i < 2; ++i)
            {
                const size_t idx = (size_t) (ch * 2 + i);
                auto& buf = allpassBuffers[idx];
                if (buf.empty())
                    continue;
                int& pos = allpassPos[idx];
                const float buffered = buf[(size_t) pos];
                const float out = buffered - wet * 0.5f;
                buf[(size_t) pos] = wet + buffered * 0.5f;
                pos = (pos + 1) % (int) buf.size();
                wet = out;
            }
            data[n] = input + wet * mix;
        }
    }
}
