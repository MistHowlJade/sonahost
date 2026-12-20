#include "HostEngine.h"

HostEngine::HostEngine()
{
    recordThread.startThread();
}

HostEngine::~HostEngine()
{
    stopRecording();
    recordThread.stopThread (2000);
}

void HostEngine::preparePlugin (juce::AudioPluginInstance& plugin, bool isInstrument)
{
    juce::AudioProcessor::BusesLayout layout;
    if (! isInstrument)
        layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());

    // 布局设置失败不致命：退回插件默认布局继续
    plugin.setBusesLayout (layout);
    plugin.setPlayHead (this);
    plugin.prepareToPlay (sampleRate, blockSize);
}

void HostEngine::prepare (double newSampleRate, int newBlockSize)
{
    const juce::ScopedLock lock (processLock);
    sampleRate = newSampleRate > 0 ? newSampleRate : 44100.0;
    blockSize = newBlockSize > 0 ? newBlockSize : 512;

    for (int i = 0; i < totalSlots; ++i)
        if (slots[(size_t) i].plugin != nullptr)
            preparePlugin (*slots[(size_t) i].plugin, i == instrumentSlot);
}

void HostEngine::releaseResources()
{
    const juce::ScopedLock lock (processLock);
    for (auto& slot : slots)
        if (slot.plugin != nullptr)
            slot.plugin->releaseResources();
}

void HostEngine::process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // 音频线程不阻塞等锁：插件正在替换/准备时这一块输出静音，下一个块恢复
    const juce::ScopedTryLock lock (processLock);
    if (! lock.isLocked())
    {
        buffer.clear();
        return;
    }
    const int numSamples = buffer.getNumSamples();
    emptyMidiBuffer.clear();

    auto& instrument = slots[(size_t) instrumentSlot];
    if (instrument.plugin != nullptr && ! instrument.bypassed)
    {
        // 乐器从静音开始生成声音，忽略音频输入
        buffer.clear();
        instrument.plugin->processBlock (buffer, midi);
    }
    else if (instrument.plugin != nullptr && instrument.bypassed)
    {
        buffer.clear();
    }
    // 没有乐器时 buffer 里是音频输入，直通效果链

    for (int i = 1; i < totalSlots; ++i)
    {
        auto& slot = slots[(size_t) i];
        if (slot.plugin != nullptr && ! slot.bypassed)
        {
            // 零分配：不复制 MIDI 缓冲。接受 MIDI 的效果直接用同一份，
            // 不接受的用预分配的空缓冲。
            if (slot.plugin->acceptsMidi())
                slot.plugin->processBlock (buffer, midi);
            else
                slot.plugin->processBlock (buffer, emptyMidiBuffer);
        }
    }

    const float gain = masterGain.load();
    buffer.applyGain (gain);

    // 电平（峰值，带衰减由界面做）
    float peak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, numSamples));
    peakLevel.store (peak);

    if (auto* writer = activeWriter.load())
    {
        // 录音固定立体声；单声道时复制一份
        if (buffer.getNumChannels() >= 2)
        {
            const float* channels[2] = { buffer.getReadPointer (0), buffer.getReadPointer (1) };
            writer->write (channels, numSamples);
        }
        else if (buffer.getNumChannels() == 1)
        {
            const float* channels[2] = { buffer.getReadPointer (0), buffer.getReadPointer (0) };
            writer->write (channels, numSamples);
        }
    }

    positionInSamples.fetch_add (numSamples);
}

std::unique_ptr<juce::AudioPluginInstance> HostEngine::setPlugin (
    int slotIndex,
    std::unique_ptr<juce::AudioPluginInstance> plugin,
    const juce::PluginDescription& description)
{
    if (plugin != nullptr)
        preparePlugin (*plugin, slotIndex == instrumentSlot);

    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock lock (processLock);
        auto& slot = slots[(size_t) slotIndex];
        old = std::move (slot.plugin);
        slot.plugin = std::move (plugin);
        slot.description = description;
        slot.hasPlugin = slot.plugin != nullptr;
        slot.bypassed = false;
    }
    return old;
}

std::unique_ptr<juce::AudioPluginInstance> HostEngine::clearPlugin (int slotIndex)
{
    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock lock (processLock);
        auto& slot = slots[(size_t) slotIndex];
        old = std::move (slot.plugin);
        slot.description = {};
        slot.hasPlugin = false;
        slot.bypassed = false;
    }
    return old;
}

void HostEngine::setBypassed (int slotIndex, bool shouldBypass)
{
    const juce::ScopedLock lock (processLock);
    slots[(size_t) slotIndex].bypassed = shouldBypass;
}

bool HostEngine::isBypassed (int slotIndex) const
{
    return slots[(size_t) slotIndex].bypassed;
}

bool HostEngine::slotHasPlugin (int slotIndex) const
{
    return slots[(size_t) slotIndex].hasPlugin;
}

juce::String HostEngine::slotPluginName (int slotIndex) const
{
    const auto& slot = slots[(size_t) slotIndex];
    return slot.hasPlugin ? slot.description.name : juce::String();
}

juce::AudioPluginInstance* HostEngine::getPlugin (int slotIndex) const
{
    return slots[(size_t) slotIndex].plugin.get();
}

juce::PluginDescription HostEngine::getSlotDescription (int slotIndex) const
{
    return slots[(size_t) slotIndex].description;
}

juce::String HostEngine::startRecording (const juce::File& file)
{
    stopRecording();

    file.getParentDirectory().createDirectory();
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (dynamic_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return juce::String::fromUTF8 ("无法创建录音文件：") + file.getFullPathName();

    juce::WavAudioFormat wavFormat;
    auto writer = wavFormat.createWriterFor (
        stream,
        juce::AudioFormatWriterOptions {}
            .withSampleRate (sampleRate)
            .withNumChannels (2)
            .withBitsPerSample (24));

    if (writer == nullptr)
        return juce::String::fromUTF8 ("无法创建 WAV 写入器");

    // FIFO 给足（约 5 秒立体声），磁盘偶尔卡顿也不丢录音数据
    threadedWriter = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (
        writer.release(), recordThread, 1 << 18);
    activeWriter.store (threadedWriter.get());
    return {};
}

void HostEngine::stopRecording()
{
    activeWriter.store (nullptr);
    // 给音频线程一点时间退出 write()，再销毁（销毁会刷盘）
    juce::Thread::sleep (30);
    threadedWriter.reset();
}

juce::Optional<juce::AudioPlayHead::PositionInfo> HostEngine::getPosition() const
{
    PositionInfo info;
    const auto posSamples = positionInSamples.load();
    const double bpm = currentBpm.load();

    info.setTimeInSamples (posSamples);
    info.setTimeInSeconds ((double) posSamples / sampleRate);
    info.setBpm (bpm);
    info.setIsPlaying (true);
    info.setIsRecording (isRecording());
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setPpqPosition ((double) posSamples / sampleRate * bpm / 60.0);
    info.setPpqPositionOfLastBarStart (0.0);
    return info;
}
