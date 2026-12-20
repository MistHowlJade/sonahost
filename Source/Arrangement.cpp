#include "Arrangement.h"

juce::String Arrangement::loadMidiFile (const juce::File& file)
{
    juce::MidiFile midi;
    juce::FileInputStream stream (file);
    if (! stream.openedOk() || ! midi.readFrom (stream))
        return juce::String::fromUTF8 ("无法读取 MIDI 文件：") + file.getFullPathName();

    midi.convertTimestampTicksToSeconds();

    std::vector<Event> newEvents;
    std::map<int, TrackInfo> byChannel;
    double lastTime = 0.0;

    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const auto* track = midi.getTrack (t);
        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& msg = track->getEventPointer (i)->message;
            if (msg.isMetaEvent())
                continue;
            newEvents.push_back ({ msg.getTimeStamp(), msg });
            lastTime = juce::jmax (lastTime, msg.getTimeStamp());

            const int ch = msg.getChannel() - 1;
            auto& info = byChannel[ch];
            info.channel = ch;
            info.isDrums = ch == 9;
            if (msg.isProgramChange())
                info.program = msg.getProgramChangeNumber();
            if (msg.isNoteOn())
                ++info.noteCount;
        }
    }

    if (newEvents.empty())
        return juce::String::fromUTF8 ("MIDI 文件里没有音符事件");

    std::sort (newEvents.begin(), newEvents.end(),
               [] (const Event& a, const Event& b) { return a.time < b.time; });

    tracks.clear();
    for (auto& [ch, info] : byChannel)
    {
        if (info.noteCount == 0 && ! info.isDrums)
            continue;
        // 轨道名：匹配内置乐器表，找不到用 GM 编号
        juce::String name;
        for (const auto& inst : BuiltinSynth::instruments())
            if (inst.preset == info.program && (inst.bank == 128) == info.isDrums)
            {
                name = juce::String::fromUTF8 (inst.nameUtf8);
                break;
            }
        if (name.isEmpty())
            name = info.isDrums ? juce::String::fromUTF8 ("鼓组")
                                : juce::String::fromUTF8 ("乐器 #") + juce::String (info.program);
        info.name = juce::String::fromUTF8 ("轨 ") + juce::String (ch + 1)
                    + juce::String::fromUTF8 (" · ") + name;
        tracks.push_back (info);
    }

    events = std::move (newEvents);
    durationSeconds = lastTime + 2.0;
    fileName = file.getFileName();
    loaded = true;
    playing.store (false);
    positionSeconds.store (0.0);
    nextEventIndex = 0;
    channelsInitialised = false;
    return {};
}

void Arrangement::stop()
{
    playing.store (false);
    positionSeconds.store (0.0);
    nextEventIndex = 0;
    channelsInitialised = false;
}

void Arrangement::setPositionSeconds (double seconds)
{
    const double clamped = juce::jlimit (0.0, durationSeconds, seconds);
    positionSeconds.store (clamped);
    nextEventIndex = 0;
    while (nextEventIndex < events.size() && events[nextEventIndex].time < clamped)
        ++nextEventIndex;
    channelsInitialised = false; // 下一块重新初始化通道音色（跳过已过事件的 program change 需补发）
}

void Arrangement::resetSynthChannels (BuiltinSynth& synth)
{
    synth.resetChannelsForMidiFile();
    // 补发当前位置之前每个通道最后的 program change / pitch bend，保证 seek 后音色正确
    const double pos = positionSeconds.load();
    std::map<int, juce::MidiMessage> lastProgram;
    for (const auto& e : events)
    {
        if (e.time > pos)
            break;
        if (e.message.isProgramChange())
            lastProgram[e.message.getChannel() - 1] = e.message;
    }
    juce::AudioBuffer<float> silent (2, 1);
    silent.clear();
    juce::MidiBuffer buffer;
    for (auto& [ch, msg] : lastProgram)
        buffer.addEvent (msg, 0);
    synth.process (silent, buffer, true);
    applyMixerToSynth (synth);
    channelsInitialised = true;
}

void Arrangement::applyMixerToSynth (BuiltinSynth& synth)
{
    for (int ch = 0; ch < 16; ++ch)
    {
        synth.setChannelVolume (ch, trackMuted[(size_t) ch].load()
                                        ? 0.0f
                                        : trackVolume[(size_t) ch].load());
        synth.setChannelPan (ch, trackPan[(size_t) ch].load());
    }
}

void Arrangement::process (juce::AudioBuffer<float>& buffer, BuiltinSynth& synth, double sampleRate)
{
    if (! loaded || ! playing.load())
        return;

    if (! channelsInitialised)
        resetSynthChannels (synth);
    applyMixerToSynth (synth); // 混音台实时生效

    const int total = buffer.getNumSamples();
    const double startPos = positionSeconds.load();
    const double endPos = startPos + (double) total / sampleRate;

    juce::MidiBuffer midiBuffer;
    while (nextEventIndex < events.size() && events[nextEventIndex].time < endPos)
    {
        const auto& e = events[nextEventIndex];
        const int offset = juce::jlimit (0, total - 1,
                                         (int) ((e.time - startPos) * sampleRate));
        midiBuffer.addEvent (e.message, offset);
        ++nextEventIndex;
    }

    synth.process (buffer, midiBuffer, true);

    if (endPos >= durationSeconds)
    {
        if (looping.load())
        {
            positionSeconds.store (0.0);
            nextEventIndex = 0;
            channelsInitialised = false;
        }
        else
        {
            playing.store (false);
            positionSeconds.store (0.0);
            nextEventIndex = 0;
            channelsInitialised = false;
        }
    }
    else
    {
        positionSeconds.store (endPos);
    }
}

juce::String Arrangement::renderToWav (BuiltinSynth& synth, const juce::File& outputFile)
{
    if (! loaded)
        return juce::String::fromUTF8 ("还没有导入 MIDI 编曲");

    const double sampleRate = 44100.0;
    const int blockSize = 512;
    synth.prepare (sampleRate, blockSize);
    synth.resetChannelsForMidiFile();
    applyMixerToSynth (synth);

    const int totalSamples = (int) (durationSeconds * sampleRate);
    juce::AudioBuffer<float> rendered (2, totalSamples);
    rendered.clear();

    size_t eventIndex = 0;
    juce::AudioBuffer<float> block (2, blockSize);
    for (int pos = 0; pos < totalSamples; pos += blockSize)
    {
        const int thisBlock = juce::jmin (blockSize, totalSamples - pos);
        block.clear();
        juce::MidiBuffer midiBuffer;
        while (eventIndex < events.size()
               && (int) (events[eventIndex].time * sampleRate) < pos + thisBlock)
        {
            const int offset = juce::jlimit (0, thisBlock - 1,
                                             (int) (events[eventIndex].time * sampleRate) - pos);
            midiBuffer.addEvent (events[eventIndex].message, offset);
            ++eventIndex;
        }
        juce::AudioBuffer<float> view (block.getArrayOfWritePointers(), 2, thisBlock);
        synth.process (view, midiBuffer, true);
        for (int ch = 0; ch < 2; ++ch)
            rendered.copyFrom (ch, pos, block, ch, 0, thisBlock);
    }

    rendered.applyGain (0.85f);
    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        peak = juce::jmax (peak, rendered.getMagnitude (ch, 0, totalSamples));
    if (peak > 0.98f)
        rendered.applyGain (0.98f / peak);

    outputFile.getParentDirectory().createDirectory();
    outputFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outputFile);
    if (dynamic_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return juce::String::fromUTF8 ("无法创建导出文件：") + outputFile.getFullPathName();

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream,
                                       juce::AudioFormatWriterOptions {}
                                           .withSampleRate (sampleRate)
                                           .withNumChannels (2)
                                           .withBitsPerSample (16));
    if (writer == nullptr
        || ! writer->writeFromAudioSampleBuffer (rendered, 0, totalSamples))
        return juce::String::fromUTF8 ("导出 WAV 失败");

    channelsInitialised = false; // 导出后播放需重新初始化通道
    return {};
}
