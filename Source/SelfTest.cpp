#include "SelfTest.h"
#include "HostEngine.h"
#include "PluginPaths.h"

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
