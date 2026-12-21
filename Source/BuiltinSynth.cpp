#include "BuiltinSynth.h"
#include "PluginPaths.h"

#define TSF_IMPLEMENTATION
#include "third_party/tsf.h"

namespace
{
// 中文字符串一律 UTF-8 字面量 + fromUTF8 构造，避免 Windows 中文乱码。
juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }

// GM 16 大类（每类 8 件，preset / 8 即类号）。
const char* const gmCategories[16] = {
    "钢琴", "打击键盘", "风琴", "吉他",
    "贝斯", "弦乐", "合奏", "铜管",
    "簧片", "吹管", "合成主音", "合成Pad",
    "合成效果", "民族", "打击乐", "音效",
};

// GM 128 件标准中文名，按 program 号排列。
const char* const gmNames[128] = {
    // 0-7 钢琴
    "大钢琴", "明亮大钢琴", "电大钢琴", "酒吧钢琴",
    "电钢琴1", "电钢琴2", "羽管键琴", "击弦古钢琴",
    // 8-15 打击键盘
    "钢片琴", "钟琴", "八音盒", "颤音琴",
    "马林巴", "木琴", "管钟", "扬琴",
    // 16-23 风琴
    "哈蒙德风琴", "打击风琴", "摇滚风琴", "教堂管风琴",
    "簧风琴", "手风琴", "口琴", "探戈手风琴",
    // 24-31 吉他
    "尼龙弦吉他", "钢弦吉他", "爵士电吉他", "清音电吉他",
    "闷音电吉他", "过载吉他", "失真吉他", "吉他泛音",
    // 32-39 贝斯
    "原声贝斯", "指弹电贝斯", "拨片电贝斯", "无品贝斯",
    "拍弦贝斯1", "拍弦贝斯2", "合成贝斯1", "合成贝斯2",
    // 40-47 弦乐
    "小提琴", "中提琴", "大提琴", "低音提琴",
    "弦乐震音", "弦乐拨奏", "竖琴", "定音鼓",
    // 48-55 合奏
    "弦乐合奏1", "弦乐合奏2", "合成弦乐1", "合成弦乐2",
    "人声合唱", "人声哼唱", "合成人声", "管弦打击乐",
    // 56-63 铜管
    "小号", "长号", "大号", "弱音小号",
    "法国号", "铜管合奏", "合成铜管1", "合成铜管2",
    // 64-71 簧片
    "高音萨克斯", "中音萨克斯", "次中音萨克斯", "上低音萨克斯",
    "双簧管", "英国管", "巴松管", "单簧管",
    // 72-79 吹管
    "短笛", "长笛", "竖笛", "排箫",
    "吹瓶声", "尺八", "哨声", "陶笛",
    // 80-87 合成主音
    "方波主音", "锯齿主音", "汽笛主音", "合成主音·恰朗戈",
    "合成主音·琶音", "人声主音", "五度主音", "贝斯加主音",
    // 88-95 合成Pad
    "Pad·新世纪", "Pad·温暖", "Pad·合成", "Pad·合唱",
    "Pad·弓弦", "Pad·金属", "Pad·光晕", "Pad·扫频",
    // 96-103 合成效果
    "雨声", "音轨", "水晶", "大气",
    "明亮", "鬼怪", "回声", "科幻",
    // 104-111 民族
    "西塔琴", "班卓琴", "三味线", "筝",
    "卡林巴", "风笛", "民族提琴", "唢呐",
    // 112-119 打击乐
    "铃铛", "阿戈戈铃", "钢鼓", "木鱼",
    "太鼓", "旋律通通鼓", "合成鼓", "逆转镲",
    // 120-127 音效
    "吉他品丝噪音", "呼吸声", "海浪", "鸟鸣",
    "电话铃", "直升机", "掌声", "枪声",
};

// bank128 鼓组中文名：按英文名前缀认，尾随编号保留（Standard 1 → 鼓组·标准1）。
// 认不出返回空串，调用方回退英文名。
juce::String drumChineseName (const juce::String& englishName)
{
    struct KitName { const char* prefix; const char* chineseUtf8; };
    static const KitName kits[] = {
        { "Standard",  "鼓组·标准" },
        { "Room",      "鼓组·房间" },
        { "Power",     "鼓组·强力" },
        { "Electronic","鼓组·电子" },
        { "TR-808",    "鼓组·808" },
        { "Jazz",      "鼓组·爵士" },
        { "Brush",     "鼓组·刷子" },
        { "Orchestra", "鼓组·管弦" },
    };
    for (const auto& kit : kits)
    {
        if (englishName.startsWith (kit.prefix))
        {
            // 后缀只保留编号部分（" 1" → "1"，" Kit" 丢弃）。
            const auto suffix = englishName.substring ((int) std::strlen (kit.prefix)).trim();
            return utf8 (kit.chineseUtf8)
                 + (suffix.containsOnly ("0123456789") ? suffix : juce::String());
        }
    }
    return {};
}

// 全部乐器表（进程级共享，消息线程构建/读取）。
// 加载音色库前仅含钢琴占位，保证 [0] 恒为 bank0 preset0 钢琴。
std::vector<BuiltinSynth::Instrument>& instrumentTable()
{
    static std::vector<BuiltinSynth::Instrument> table = [] {
        std::vector<BuiltinSynth::Instrument> placeholder;
        placeholder.push_back ({ utf8 (gmNames[0]), "Yamaha Grand Piano",
                                 0, 0, utf8 (gmCategories[0]), false });
        return placeholder;
    }();
    return table;
}

// 枚举音色库全部真实 preset 重建乐器表。
// tsf 没有「按下标取 bank/preset」的 API，故按 bank×preset 探测
// tsf_get_presetindex；EOP 哑 preset 不会被探测到（且按名再排除一次）。
// 探测顺序即最终排序：bank0 → 其它旋律 bank（8/9/16…）升序 → bank128 鼓组，
// 同 bank 内 preset 升序。
void rebuildInstrumentTable (tsf* synth)
{
    std::vector<BuiltinSynth::Instrument> table;
    table.reserve ((size_t) juce::jmax (0, tsf_get_presetcount (synth)));

    std::vector<int> banks;
    for (int bank = 0; bank < 128; ++bank)
        banks.push_back (bank);
    banks.push_back (128);

    for (const int bank : banks)
    {
        for (int preset = 0; preset < 128; ++preset)
        {
            const int presetIndex = tsf_get_presetindex (synth, bank, preset);
            if (presetIndex < 0)
                continue;

            const char* rawName = tsf_get_presetname (synth, presetIndex);
            const juce::String englishName = rawName != nullptr
                ? juce::String::fromUTF8 (rawName).trim() : juce::String();
            if (englishName.isEmpty() || englishName == "EOP")
                continue;

            BuiltinSynth::Instrument inst;
            inst.englishName = englishName;
            inst.bank = bank;
            inst.preset = preset;
            inst.isDrums = (bank == 128);

            if (inst.isDrums)
            {
                inst.category = utf8 ("鼓组");
                const auto chinese = drumChineseName (englishName);
                inst.name = chinese.isNotEmpty() ? chinese : englishName;
            }
            else if (bank == 0)
            {
                inst.name = utf8 (gmNames[preset]);
                inst.category = utf8 (gmCategories[preset / 8]);
            }
            else
            {
                // bank8/9/16 变体音色：保留英文名，归入同 program 号的 GM 大类。
                inst.name = englishName;
                inst.category = utf8 (gmCategories[preset / 8]);
            }
            table.push_back (std::move (inst));
        }
    }

    if (! table.empty())
        instrumentTable() = std::move (table);
}
} // namespace

const std::vector<BuiltinSynth::Instrument>& BuiltinSynth::instruments()
{
    return instrumentTable();
}

const std::vector<std::pair<int, int>>& BuiltinSynth::legacyCurated()
{
    // 旧版精选 28 件（下标顺序与旧工程存的精选下标一致，勿改动顺序）。
    static const std::vector<std::pair<int, int>> list {
        { 0, 0 },   { 0, 4 },   { 0, 6 },   { 0, 12 },
        { 0, 19 },  { 0, 24 },  { 0, 27 },  { 0, 30 },
        { 0, 32 },  { 0, 33 },  { 0, 38 },  { 0, 40 },
        { 0, 45 },  { 0, 46 },  { 0, 48 },  { 0, 50 },
        { 0, 52 },  { 0, 61 },  { 0, 65 },  { 0, 73 },
        { 0, 80 },  { 0, 81 },  { 0, 89 },  { 0, 94 },
        { 128, 0 }, { 128, 16 }, { 128, 24 }, { 128, 25 },
    };
    return list;
}

int BuiltinSynth::findInstrumentIndex (int bank, int preset) const
{
    const auto& table = instruments();
    for (int i = 0; i < (int) table.size(); ++i)
        if (table[(size_t) i].bank == bank && table[(size_t) i].preset == preset)
            return i;
    return -1;
}

const BuiltinSynth::Instrument* BuiltinSynth::currentInstrument() const
{
    const auto& table = instruments();
    if (instrumentIndex < 0 || instrumentIndex >= (int) table.size())
        return nullptr;
    return &table[(size_t) instrumentIndex];
}

juce::StringArray BuiltinSynth::categories() const
{
    juce::StringArray result;
    for (const auto& inst : instruments())
        result.addIfNotAlreadyThere (inst.category);
    return result;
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

    // 枚举全部 preset 重建乐器表；重建后按 bank/preset 找回原选中乐器
    // （加载前占位表选中钢琴 → 重建后仍是下标 0 的钢琴）。
    const auto* previous = currentInstrument();
    const int previousBank = previous != nullptr ? previous->bank : 0;
    const int previousPreset = previous != nullptr ? previous->preset : 0;
    rebuildInstrumentTable (synth);
    const int restored = findInstrumentIndex (previousBank, previousPreset);
    instrumentIndex = restored >= 0 ? restored : 0;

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
    const auto* inst = currentInstrument();
    if (inst == nullptr)
        return;
    tsf_channel_set_bank_preset (synth, 0, inst->bank, inst->preset);
}

void BuiltinSynth::setInstrument (int index)
{
    instrumentIndex = juce::jlimit (0, juce::jmax (0, (int) instruments().size() - 1), index);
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
