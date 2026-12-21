#include "SelfTest.h"
#include "HostEngine.h"
#include "PluginPaths.h"
#include "BuiltinSynth.h"
#include "PianoRoll.h"
#include "VocalTune.h"

#include <iostream>

namespace
{

void printJson (const juce::var& value)
{
    std::cout << juce::JSON::toString (value, false) << std::endl;
}

juce::var pluginToVar (const juce::PluginDescription& desc)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("name", desc.name);
    obj->setProperty ("manufacturer", desc.manufacturerName);
    obj->setProperty ("category", desc.category);
    obj->setProperty ("format", desc.pluginFormatName);
    obj->setProperty ("isInstrument", desc.isInstrument);
    obj->setProperty ("file", desc.fileOrIdentifier);
    return juce::var (obj);
}

// 在给定路径里找插件类型。path 可以是 .vst3 文件/包。
bool findPluginTypes (juce::AudioPluginFormatManager& formatManager,
                      const juce::String& path,
                      juce::OwnedArray<juce::PluginDescription>& results)
{
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat (i);
        if (format->fileMightContainThisPluginType (path))
            format->findAllTypesForFile (results, path);
    }
    return ! results.isEmpty();
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (dynamic_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return false;

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream,
                                       juce::AudioFormatWriterOptions {}
                                           .withSampleRate (sampleRate)
                                           .withNumChannels (buffer.getNumChannels())
                                           .withBitsPerSample (16));
    if (writer == nullptr)
        return false;

    return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
}

} // namespace

int runSelfTest (const juce::StringArray& args)
{
    // args: <乐器.vst3> <效果.vst3> <输出.wav>
    if (args.size() < 3)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --self-test <乐器.vst3> <效果.vst3> <输出.wav>"));
        printJson (juce::var (obj));
        return 2;
    }

    const juce::String synthPath = args[0];
    const juce::String effectPath = args[1];
    const juce::File outputFile (args[2]);

    juce::AudioPluginFormatManager formatManager;
    juce::addDefaultFormatsToManager (formatManager);

    juce::OwnedArray<juce::PluginDescription> synthTypes, effectTypes;

    if (! findPluginTypes (formatManager, synthPath, synthTypes))
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("无法识别乐器插件: ") + synthPath);
        printJson (juce::var (obj));
        return 2;
    }

    if (! findPluginTypes (formatManager, effectPath, effectTypes))
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("无法识别效果插件: ") + effectPath);
        printJson (juce::var (obj));
        return 2;
    }

    const double sampleRate = 48000.0;
    const int blockSize = 512;

    juce::String error;
    auto synth = formatManager.createPluginInstance (*synthTypes.getFirst(), sampleRate, blockSize, error);
    if (synth == nullptr)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("乐器实例化失败: ") + error);
        printJson (juce::var (obj));
        return 2;
    }

    auto effect = formatManager.createPluginInstance (*effectTypes.getFirst(), sampleRate, blockSize, error);
    if (effect == nullptr)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("效果实例化失败: ") + error);
        printJson (juce::var (obj));
        return 2;
    }

    HostEngine engine;
    engine.prepare (sampleRate, blockSize);
    engine.setMasterGain (0.9f);
    engine.setPlugin (HostEngine::instrumentSlot, std::move (synth), *synthTypes.getFirst());
    engine.setPlugin (HostEngine::instrumentSlot + 1, std::move (effect), *effectTypes.getFirst());

    // 4 秒渲染：C4 E4 G4 C5 依次响起，最后一个和弦收尾（听延迟尾巴）
    const double durationSeconds = 4.0;
    const int totalSamples = (int) (sampleRate * durationSeconds);
    juce::AudioBuffer<float> rendered (2, totalSamples);
    rendered.clear();

    struct ScheduledNote { int sampleTime; juce::MidiMessage message; };
    std::vector<ScheduledNote> schedule;
    const int notes[] = { 60, 64, 67, 72 };
    for (int i = 0; i < 4; ++i)
    {
        const int start = (int) (sampleRate * 0.5 * i);
        const int end = start + (int) (sampleRate * 0.45);
        schedule.push_back ({ start, juce::MidiMessage::noteOn (1, notes[i], (juce::uint8) 100) });
        schedule.push_back ({ end, juce::MidiMessage::noteOff (1, notes[i]) });
    }
    for (int note : { 60, 64, 67 })
    {
        const int start = (int) (sampleRate * 2.0);
        schedule.push_back ({ start, juce::MidiMessage::noteOn (1, note, (juce::uint8) 90) });
        schedule.push_back ({ start + (int) (sampleRate * 0.9), juce::MidiMessage::noteOff (1, note) });
    }

    // 同时验证录音路径：渲染时把主输出录成另一个 WAV，事后读回验非静音
    const auto recordFile = outputFile.withFileExtension ("record.wav");
    const auto recordError = engine.startRecording (recordFile);

    juce::AudioBuffer<float> block (2, blockSize);
    for (int pos = 0; pos < totalSamples; pos += blockSize)
    {
        const int thisBlock = juce::jmin (blockSize, totalSamples - pos);
        block.clear();

        juce::MidiBuffer midi;
        for (const auto& event : schedule)
            if (event.sampleTime >= pos && event.sampleTime < pos + thisBlock)
                midi.addEvent (event.message, event.sampleTime - pos);

        juce::AudioBuffer<float> blockView (block.getArrayOfWritePointers(), 2, thisBlock);
        engine.process (blockView, midi);

        for (int ch = 0; ch < 2; ++ch)
            rendered.copyFrom (ch, pos, block, ch, 0, thisBlock);
    }

    double sumSquares = 0.0;
    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* data = rendered.getReadPointer (ch);
        for (int i = 0; i < totalSamples; ++i)
        {
            sumSquares += (double) data[i] * (double) data[i];
            peak = juce::jmax (peak, std::abs (data[i]));
        }
    }
    const double rms = std::sqrt (sumSquares / (2.0 * (double) totalSamples));
    const bool nonSilent = rms > 0.001 && peak > 0.01f;

    engine.stopRecording();

    // 读回录音文件验非静音 + 插件状态保存/恢复冒烟测试
    double recordedRms = 0.0;
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (
            wav.createReaderFor (new juce::FileInputStream (recordFile), true));
        if (reader != nullptr && reader->lengthInSamples > 0)
        {
            juce::AudioBuffer<float> recorded ((int) reader->numChannels,
                                               (int) reader->lengthInSamples);
            reader->read (&recorded, 0, (int) reader->lengthInSamples, 0, true, true);
            double sum = 0.0;
            for (int ch = 0; ch < recorded.getNumChannels(); ++ch)
            {
                const float* data = recorded.getReadPointer (ch);
                for (int i = 0; i < recorded.getNumSamples(); ++i)
                    sum += (double) data[i] * (double) data[i];
            }
            recordedRms = std::sqrt (sum / (double) (recorded.getNumChannels() * recorded.getNumSamples()));
        }
    }

    int pluginStateBytes = 0;
    if (auto* plugin = engine.getPlugin (HostEngine::instrumentSlot))
    {
        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        pluginStateBytes = (int) state.getSize();
        if (pluginStateBytes > 0)
            plugin->setStateInformation (state.getData(), pluginStateBytes);
    }

    const bool wavWritten = writeWav (outputFile, rendered, sampleRate);

    auto* report = new juce::DynamicObject();
    report->setProperty ("ok", nonSilent && wavWritten && recordedRms > 0.001 && pluginStateBytes > 0);
    report->setProperty ("instrument", pluginToVar (*synthTypes.getFirst()));
    report->setProperty ("effect", pluginToVar (*effectTypes.getFirst()));
    report->setProperty ("sampleRate", sampleRate);
    report->setProperty ("durationSeconds", durationSeconds);
    report->setProperty ("rms", rms);
    report->setProperty ("peak", (double) peak);
    report->setProperty ("nonSilent", nonSilent);
    report->setProperty ("wavWritten", wavWritten);
    report->setProperty ("wavFile", outputFile.getFullPathName());
    report->setProperty ("recordFile", recordFile.getFullPathName());
    report->setProperty ("recordError", recordError);
    report->setProperty ("recordedRms", recordedRms);
    report->setProperty ("pluginStateBytes", pluginStateBytes);
    printJson (juce::var (report));

    return (nonSilent && wavWritten && recordedRms > 0.001 && pluginStateBytes > 0) ? 0 : 3;
}

int runScanTest (const juce::String& path)
{
    juce::AudioPluginFormatManager formatManager;
    juce::addDefaultFormatsToManager (formatManager);

    juce::KnownPluginList knownPlugins;
    const auto deadMansPedal = sonahost::getConfigDirectory().getChildFile ("scan-dead-mans-pedal.txt");

    juce::StringArray failedFiles;
    int scannedFormats = 0;

    const juce::File target (path);

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto* format = formatManager.getFormat (i);
        ++scannedFormats;

        juce::FileSearchPath searchPath;
        if (target.isDirectory())
            searchPath.add (target);
        else
            searchPath.add (target.getParentDirectory());

        juce::PluginDirectoryScanner scanner (knownPlugins, *format, searchPath, true, deadMansPedal);

        if (! target.isDirectory())
            scanner.setFilesOrIdentifiersToScan ({ target.getFullPathName() });

        juce::String pluginBeingScanned;
        while (scanner.scanNextFile (false, pluginBeingScanned))
        {
        }

        failedFiles.addArray (scanner.getFailedFiles());
    }

    deadMansPedal.deleteFile();

    juce::Array<juce::var> found;
    for (const auto& desc : knownPlugins.getTypes())
        found.add (pluginToVar (desc));

    juce::Array<juce::var> failed;
    for (const auto& f : failedFiles)
        failed.add (f);

    juce::Array<juce::var> blacklisted;
    for (const auto& f : knownPlugins.getBlacklistedFiles())
        blacklisted.add (f);

    auto* report = new juce::DynamicObject();
    report->setProperty ("ok", true);
    report->setProperty ("survived", true);
    report->setProperty ("scannedPath", path);
    report->setProperty ("foundCount", (int) found.size());
    report->setProperty ("found", found);
    report->setProperty ("failedFiles", failed);
    report->setProperty ("blacklistedFiles", blacklisted);
    printJson (juce::var (report));

    return 0;
}

//==============================================================================
// 内置音色：MIDI 文件渲染 + 逐乐器自检
namespace
{

struct RenderStats { double rms = 0.0; double peak = 0.0; };

RenderStats measureBuffer (const juce::AudioBuffer<float>& buffer)
{
    double sum = 0.0;
    float peak = 0.0f;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const float* data = buffer.getReadPointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            sum += (double) data[i] * (double) data[i];
            peak = juce::jmax (peak, std::abs (data[i]));
        }
    }
    const auto count = (double) buffer.getNumChannels() * (double) buffer.getNumSamples();
    return { count > 0 ? std::sqrt (sum / count) : 0.0, (double) peak };
}

} // namespace

int runRenderMidi (const juce::StringArray& args)
{
    if (args.size() < 2)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --render-midi <输入.mid> <输出.wav> [音色库.sf2]"));
        printJson (juce::var (obj));
        return 2;
    }

    const juce::File midiFile (args[0]);
    const juce::File outputFile (args[1]);
    const juce::File soundbankFile = args.size() > 2 ? juce::File (args[2]) : juce::File();

    juce::MidiFile midi;
    {
        juce::FileInputStream stream (midiFile);
        if (! stream.openedOk() || ! midi.readFrom (stream))
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("ok", false);
            obj->setProperty ("error", juce::String::fromUTF8 ("无法读取 MIDI 文件: ") + midiFile.getFullPathName());
            printJson (juce::var (obj));
            return 2;
        }
    }
    midi.convertTimestampTicksToSeconds();

    struct Event { double time; juce::MidiMessage message; };
    std::vector<Event> events;
    double lastTime = 0.0;
    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const auto* track = midi.getTrack (t);
        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& e = track->getEventPointer (i)->message;
            if (e.isMetaEvent())
                continue;
            events.push_back ({ e.getTimeStamp(), e });
            lastTime = juce::jmax (lastTime, e.getTimeStamp());
        }
    }
    std::sort (events.begin(), events.end(),
               [] (const Event& a, const Event& b) { return a.time < b.time; });

    BuiltinSynth synth;
    const auto loadError = synth.loadSoundbank (soundbankFile);
    if (loadError.isNotEmpty())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", loadError);
        printJson (juce::var (obj));
        return 2;
    }

    const double sampleRate = 44100.0;
    const int blockSize = 512;
    synth.prepare (sampleRate, blockSize);
    synth.resetChannelsForMidiFile();

    const double duration = lastTime + 2.5; // 混响/延音尾巴
    const int totalSamples = (int) (duration * sampleRate);
    juce::AudioBuffer<float> rendered (2, totalSamples);
    rendered.clear();

    const auto startMs = juce::Time::getMillisecondCounterHiRes();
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
    const double renderMs = juce::Time::getMillisecondCounterHiRes() - startMs;

    rendered.applyGain (0.85f);
    auto stats = measureBuffer (rendered);
    const double peakBefore = stats.peak;
    if (stats.peak > 0.98)
    {
        rendered.applyGain ((float) (0.98 / stats.peak));
        stats = measureBuffer (rendered);
    }

    const bool wavWritten = writeWav (outputFile, rendered, sampleRate);
    const bool nonSilent = stats.rms > 0.001 && stats.peak > 0.01;

    auto* report = new juce::DynamicObject();
    report->setProperty ("ok", nonSilent && wavWritten);
    report->setProperty ("mode", "render-midi");
    report->setProperty ("midiFile", midiFile.getFullPathName());
    report->setProperty ("soundbank", synth.getSoundbankPath());
    report->setProperty ("presetCount", synth.getPresetCount());
    report->setProperty ("eventCount", (int) events.size());
    report->setProperty ("durationSeconds", duration);
    report->setProperty ("renderMs", renderMs);
    report->setProperty ("rms", stats.rms);
    report->setProperty ("peak", stats.peak);
    report->setProperty ("peakBeforeNormalize", peakBefore);
    report->setProperty ("nonSilent", nonSilent);
    report->setProperty ("wavWritten", wavWritten);
    report->setProperty ("wavFile", outputFile.getFullPathName());
    printJson (juce::var (report));
    return (nonSilent && wavWritten) ? 0 : 3;
}

int runBuiltinTest (const juce::StringArray& args)
{
    if (args.isEmpty())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --builtin-test <输出.wav> [音色库.sf2]"));
        printJson (juce::var (obj));
        return 2;
    }

    const juce::File outputFile (args[0]);
    const juce::File soundbankFile = args.size() > 1 ? juce::File (args[1]) : juce::File();

    BuiltinSynth synth;
    const auto loadError = synth.loadSoundbank (soundbankFile);
    if (loadError.isNotEmpty())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", loadError);
        printJson (juce::var (obj));
        return 2;
    }

    const double sampleRate = 44100.0;
    const int blockSize = 512;
    const double segmentSeconds = 1.6;
    const int segmentSamples = (int) (segmentSeconds * sampleRate);
    const int numInstruments = (int) BuiltinSynth::instruments().size();
    juce::AudioBuffer<float> rendered (2, segmentSamples * numInstruments);
    rendered.clear();

    juce::Array<juce::var> instrumentReports;
    bool allNonSilent = true;

    for (int idx = 0; idx < numInstruments; ++idx)
    {
        synth.prepare (sampleRate, blockSize);
        synth.setInstrument (idx);
        const auto& instInfo = BuiltinSynth::instruments()[(size_t) idx];
        const bool isDrums = instInfo.bank == 128;
        // 低音乐器（贝斯/低音提琴）采样音域低，用低八度测试音
        const int baseNote = (instInfo.bank == 0
                              && ((instInfo.preset >= 32 && instInfo.preset <= 39)
                                  || instInfo.preset == 43)) ? 36 : 60;
        const int notes[] = { baseNote, baseNote + 4, baseNote + 7, baseNote + 12 };
        const int drumNotes[] = { 36, 38, 42, 46 };

        juce::AudioBuffer<float> segment (2, segmentSamples);
        segment.clear();
        juce::AudioBuffer<float> block (2, blockSize);
        for (int pos = 0; pos < segmentSamples; pos += blockSize)
        {
            const int thisBlock = juce::jmin (blockSize, segmentSamples - pos);
            block.clear();
            juce::MidiBuffer midiBuffer;
            for (int i = 0; i < 4; ++i)
            {
                const int onTime = (int) (sampleRate * 0.3 * i);
                const int offTime = onTime + (int) (sampleRate * 0.28);
                const int note = isDrums ? drumNotes[i] : notes[i];
                if (onTime >= pos && onTime < pos + thisBlock)
                    midiBuffer.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 105), onTime - pos);
                if (offTime >= pos && offTime < pos + thisBlock)
                    midiBuffer.addEvent (juce::MidiMessage::noteOff (1, note), offTime - pos);
            }
            juce::AudioBuffer<float> view (block.getArrayOfWritePointers(), 2, thisBlock);
            synth.process (view, midiBuffer, false);
            for (int ch = 0; ch < 2; ++ch)
                segment.copyFrom (ch, pos, block, ch, 0, thisBlock);
        }

        const auto stats = measureBuffer (segment);
        const bool nonSilent = stats.rms > 0.0005 && stats.peak > 0.01;
        allNonSilent = allNonSilent && nonSilent;

        auto* item = new juce::DynamicObject();
        item->setProperty ("name", BuiltinSynth::instruments()[(size_t) idx].name);
        item->setProperty ("bank", BuiltinSynth::instruments()[(size_t) idx].bank);
        item->setProperty ("preset", BuiltinSynth::instruments()[(size_t) idx].preset);
        item->setProperty ("rms", stats.rms);
        item->setProperty ("peak", stats.peak);
        item->setProperty ("nonSilent", nonSilent);
        instrumentReports.add (juce::var (item));

        for (int ch = 0; ch < 2; ++ch)
            rendered.copyFrom (ch, idx * segmentSamples, segment, ch, 0, segmentSamples);
    }

    rendered.applyGain (0.85f);
    auto stats = measureBuffer (rendered);
    if (stats.peak > 0.98)
    {
        rendered.applyGain ((float) (0.98 / stats.peak));
        stats = measureBuffer (rendered);
    }
    const bool wavWritten = writeWav (outputFile, rendered, sampleRate);

    auto* report = new juce::DynamicObject();
    report->setProperty ("ok", allNonSilent && wavWritten);
    report->setProperty ("mode", "builtin-test");
    report->setProperty ("soundbank", synth.getSoundbankPath());
    report->setProperty ("presetCount", synth.getPresetCount());
    report->setProperty ("instruments", instrumentReports);
    report->setProperty ("rms", stats.rms);
    report->setProperty ("peak", stats.peak);
    report->setProperty ("wavWritten", wavWritten);
    report->setProperty ("wavFile", outputFile.getFullPathName());
    printJson (juce::var (report));
    return (allNonSilent && wavWritten) ? 0 : 3;
}

int runArrangementTest (const juce::StringArray& args)
{
    // args: <输入.mid> <输出.wav> [音色库.sf2]
    if (args.size() < 2)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --arrangement-test <输入.mid> <输出.wav> [音色库.sf2]"));
        printJson (juce::var (obj));
        return 2;
    }

    HostEngine engine;
    engine.prepare (44100.0, 512);
    if (args.size() > 2)
    {
        const auto error = engine.getBuiltinSynth().loadSoundbank (juce::File (args[2]));
        if (error.isNotEmpty())
        {
            auto* obj = new juce::DynamicObject();
            obj->setProperty ("ok", false);
            obj->setProperty ("error", error);
            printJson (juce::var (obj));
            return 2;
        }
    }

    const auto loadError = engine.loadArrangement (juce::File (args[0]));
    if (loadError.isNotEmpty())
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", loadError);
        printJson (juce::var (obj));
        return 2;
    }

    auto& arr = engine.getArrangement();
    juce::Array<juce::var> trackReports;
    for (const auto& track : arr.getTracks())
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("channel", track.channel);
        item->setProperty ("name", track.name);
        item->setProperty ("program", track.program);
        item->setProperty ("isDrums", track.isDrums);
        item->setProperty ("noteCount", track.noteCount);
        trackReports.add (juce::var (item));
    }

    const juce::File outputFile (args[1]);
    const auto exportError = engine.exportArrangement (outputFile);

    double rms = 0.0, peak = 0.0;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (
        wav.createReaderFor (new juce::FileInputStream (outputFile), true));
    if (reader != nullptr && reader->lengthInSamples > 0)
    {
        juce::AudioBuffer<float> buffer ((int) reader->numChannels,
                                         (int) reader->lengthInSamples);
        reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        const auto stats = measureBuffer (buffer);
        rms = stats.rms;
        peak = stats.peak;
    }

    auto* report = new juce::DynamicObject();
    report->setProperty ("ok", exportError.isEmpty() && rms > 0.001 && peak > 0.01);
    report->setProperty ("mode", "arrangement-test");
    report->setProperty ("fileName", arr.getFileName());
    report->setProperty ("trackCount", (int) arr.getTracks().size());
    report->setProperty ("tracks", trackReports);
    report->setProperty ("durationSeconds", arr.getDurationSeconds());
    report->setProperty ("exportError", exportError);
    report->setProperty ("rms", rms);
    report->setProperty ("peak", peak);
    report->setProperty ("wavFile", outputFile.getFullPathName());
    printJson (juce::var (report));
    return (exportError.isEmpty() && rms > 0.001 && peak > 0.01) ? 0 : 3;
}


int runVocalTest (const juce::StringArray& args)
{
    if (args.size() < 1)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --vocal-test <输出.wav>"));
        printJson (juce::var (obj));
        return 2;
    }
    // 合成跑调“人声”：基频+谐波，A4(440) 偏高 40 音分，带颤音
    const double sr = 44100.0;
    const int numSamples = (int) (sr * 3.0);
    juce::AudioBuffer<float> buffer (1, numSamples);
    const double detuned = 440.0 * std::pow (2.0, 40.0 / 1200.0);
    double phase = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = i / sr;
        const double f = detuned * (1.0 + 0.004 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * t));
        phase += 2.0 * juce::MathConstants<double>::pi * f / sr;
        const float env = (float) juce::jmin (1.0, juce::jmin (t, 3.0 - t) * 8.0);
        buffer.setSample (0, i, env * 0.5f * (float) (std::sin (phase)
                             + 0.4 * std::sin (phase * 2.0)
                             + 0.15 * std::sin (phase * 3.0)));
    }
    const juce::File outputFile (args[0]);
    const auto inputFile = outputFile.getSiblingFile ("vocal-test-input.wav");
    if (! writeWav (inputFile, buffer, sr))
        return 3;
    const auto result = VocalTune::processFile (inputFile, outputFile, 9, true, 1.0f); // A 小调
    auto* report = new juce::DynamicObject();
    const bool vocalOk = result.ok
                         && result.medianDeviationCentsAfter < result.medianDeviationCentsBefore
                         && result.voicedFrames > 20;
    report->setProperty ("ok", vocalOk);
    report->setProperty ("mode", "vocal-test");
    report->setProperty ("error", result.error);
    report->setProperty ("deviationBeforeCents", result.medianDeviationCentsBefore);
    report->setProperty ("deviationAfterCents", result.medianDeviationCentsAfter);
    report->setProperty ("voicedFrames", result.voicedFrames);
    report->setProperty ("wavFile", outputFile.getFullPathName());
    printJson (juce::var (report));
    return vocalOk ? 0 : 3;
}

int runPianoRollTest (const juce::StringArray& args)
{
    if (args.size() < 1)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("ok", false);
        obj->setProperty ("error", juce::String::fromUTF8 ("用法: Sonahost --pianoroll-test <输出.mid>"));
        printJson (juce::var (obj));
        return 2;
    }
    PianoRoll roll;
    roll.setNotes ({ { 60, 0.0, 1.0, 0.8f }, { 64, 1.0, 1.0, 0.8f },
                     { 67, 2.0, 2.0, 0.9f }, { 72, 4.0, 4.0, 0.85f } });
    const juce::File outputFile (args[0]);
    const bool midiOk = roll.exportToMidiFile (outputFile, 0, false, 120.0);
    int noteOns = 0, noteOffs = 0;
    const double beatsPerSample = 120.0 / 60.0 / 48000.0;
    for (int pos = 0; pos < 48000 * 8; pos += 512)
    {
        auto midi = roll.renderBlock (pos * beatsPerSample, beatsPerSample, 512);
        for (const auto meta : midi)
        {
            if (meta.getMessage().isNoteOn()) ++noteOns;
            if (meta.getMessage().isNoteOff()) ++noteOffs;
        }
    }
    roll.undo(); // setNotes 清历史，undo 应无副作用
    auto* report = new juce::DynamicObject();
    const bool rollOk = midiOk && noteOns == 4 && noteOffs == 4
                        && outputFile.existsAsFile() && outputFile.getSize() > 50;
    report->setProperty ("ok", rollOk);
    report->setProperty ("mode", "pianoroll-test");
    report->setProperty ("noteOns", noteOns);
    report->setProperty ("noteOffs", noteOffs);
    report->setProperty ("midiBytes", (int) outputFile.getSize());
    printJson (juce::var (report));
    return rollOk ? 0 : 3;
}
