#pragma once

#include <JuceHeader.h>
#include "HostEngine.h"
#include "PianoRoll.h"
#include "SonahostLookAndFeel.h"

// 声宿主界面（v0.3.0）：借鉴标杆 DAW 分区——
// 顶部走带栏（Logic/Studio One）、左侧浏览器（FL/Ableton：搜索+分类+收藏）、
// 中央编辑区页签（编曲/钢琴卷帘/人声修音）、右侧检查器插件链（Cubase/Studio One）、
// 底部键盘。乐器库 189 件全放开，单击试听、双击/回车选用、星标收藏。
class MainComponent final : public juce::Component,
                            public juce::AudioIODeviceCallback,
                            public juce::MidiInputCallback,
                            public juce::ListBoxModel,
                            public juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;

    // 插件列表 ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void timerCallback() override;

private:
    struct Panel final : public juce::Component
    {
        std::function<void()> onResized;
        void resized() override { if (onResized) onResized(); }
    };

    struct InstrumentListModel final : public juce::ListBoxModel
    {
        MainComponent& owner;
        explicit InstrumentListModel (MainComponent& o) : owner (o) {}
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
        void returnKeyPressed (int row) override;
        void backgroundClicked (const juce::MouseEvent&) override;
    };

    struct SlotRow
    {
        juce::Label titleLabel;
        juce::Label nameLabel;
        juce::TextButton loadButton { juce::String::fromUTF8 ("加载") };
        juce::TextButton editorButton { juce::String::fromUTF8 ("界面") };
        juce::ToggleButton bypassButton { juce::String::fromUTF8 ("旁通") };
        juce::TextButton removeButton { juce::String::fromUTF8 ("移除") };
    };

    class PluginEditorWindow final : public juce::DocumentWindow
    {
    public:
        PluginEditorWindow (const juce::String& name, juce::AudioProcessorEditor* editor,
                            std::function<void()> onClose);
        void closeButtonPressed() override;
    private:
        std::function<void()> closeCallback;
    };

    class ScanThread final : public juce::Thread
    {
    public:
        ScanThread (MainComponent& owner, juce::FileSearchPath pathsToScan);
        void run() override;
        std::atomic<float> progress { 0.0f };
        std::atomic<bool> finished { false };
        juce::String currentPlugin;
        juce::StringArray failedFiles;
    private:
        MainComponent& owner;
        juce::FileSearchPath paths;
    };

    void loadPluginListCache();
    void savePluginListCache();
    void startScan (juce::FileSearchPath paths);
    void scanFinished();
    void refreshPluginList();
    void refreshSlotRows();
    void refreshMidiDevices();

    // 乐器浏览器
    void rebuildInstrumentBrowser();
    void refreshInstrumentFilter();
    void selectInstrumentRow (int row, bool audition);
    void toggleFavourite (int instrumentIndex);
    bool isFavourite (int instrumentIndex) const;
    void loadFavourites();
    void saveFavourites();
    void auditionNote (int pitch, float velocity);

    void importArrangement();
    void rebuildMixerRows();
    void selectBuiltinInstrument (int index); // 0..N-1 乐器，N=无，N+1=VST3 指示
    void syncBuiltinBox();
    void showLoadMenu (int slotIndex);
    void loadPluginIntoSlot (int slotIndex, const juce::PluginDescription& description,
                             const juce::MemoryBlock* stateToRestore = nullptr);
    void openEditor (int slotIndex);
    void closeEditor (int slotIndex);
    void removePluginFromSlot (int slotIndex);

    void toggleRollPlayback();
    void exportRollMidi();
    void exportRollWav();
    void loadRollDemo();
    void chooseVocalFile();
    void processVocalTune();

    void saveProject (const juce::File& file);
    void loadProject (const juce::File& file);
    void toggleRecording();
    void showAudioSettings();
    void setStatus (const juce::String& text);
    void layoutPanels();

    sonahost::SonahostLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltipWindow { this, 600 };

    HostEngine engine;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::AudioDeviceManager deviceManager;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard { keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard };

    juce::Array<juce::PluginDescription> visiblePlugins;
    std::vector<int> filteredInstruments;
    std::set<std::pair<int, int>> favourites; // (bank, preset)

    // 顶部走带栏
    juce::Label titleLabel;
    juce::TextButton playTransportButton { juce::String::fromUTF8 ("▶") };
    juce::TextButton stopTransportButton { juce::String::fromUTF8 ("■") };
    juce::TextButton recordButton { juce::String::fromUTF8 ("● 录音") };
    juce::Label bpmLabel { {}, "BPM" };
    juce::Slider bpmSlider;
    juce::Label masterLabel { {}, juce::String::fromUTF8 ("主增益") };
    juce::Slider masterSlider;
    juce::Label currentInstrumentLabel;
    juce::TextButton scanButton { juce::String::fromUTF8 ("扫描插件") };
    juce::TextButton audioSettingsButton { juce::String::fromUTF8 ("音频设置") };
    juce::TextButton saveProjectButton { juce::String::fromUTF8 ("保存") };
    juce::TextButton loadProjectButton { juce::String::fromUTF8 ("打开") };
    juce::Label statusLabel;

    // 左侧浏览器
    juce::TabbedComponent browserTabs { juce::TabbedButtonBar::TabsAtTop };
    std::array<juce::TextButton, 2> browserTabButtons;
    std::array<juce::TextButton, 3> centreTabButtons;
    void setBrowserTab (int index);
    void setCentreTab (int index);
    Panel instrumentPanel;
    Panel pluginPanel;
    juce::TextEditor instrumentSearch;
    juce::ComboBox categoryBox;
    juce::ToggleButton favouritesOnlyButton { juce::String::fromUTF8 ("只看收藏") };
    juce::Label instrumentCountLabel;
    InstrumentListModel instrumentModel { *this };
    juce::ListBox instrumentListBox { "instruments", &instrumentModel };
    juce::Label pluginListTitle { {}, juce::String::fromUTF8 ("已扫描插件（双击加载）") };
    juce::ListBox pluginListBox { "plugins", this };
    juce::TextButton scanFolderButton { juce::String::fromUTF8 ("扫描文件夹…") };

    // 中央编辑区
    juce::TabbedComponent centreTabs { juce::TabbedButtonBar::TabsAtTop };
    Panel arrangementPanel;
    Panel pianoPanel;
    Panel vocalPanel;

    juce::Label arrangementTitle { {}, juce::String::fromUTF8 ("编曲（多轨 MIDI · 内置音色）") };
    juce::TextButton importMidiButton { juce::String::fromUTF8 ("导入 MIDI…") };
    juce::TextButton playButton { juce::String::fromUTF8 ("▶ 播放") };
    juce::TextButton stopButton { juce::String::fromUTF8 ("■ 停止") };
    juce::ToggleButton loopButton { juce::String::fromUTF8 ("循环") };
    juce::TextButton loopStartButton { juce::String::fromUTF8 ("设循环起点") };
    juce::TextButton loopEndButton { juce::String::fromUTF8 ("设循环终点") };
    juce::TextButton exportButton { juce::String::fromUTF8 ("导出伴奏 WAV") };
    juce::Slider progressSlider;
    juce::Label timeLabel { {}, "0:00 / 0:00" };
    juce::Label arrangementEmptyLabel { {}, juce::String::fromUTF8 ("还没有编曲。点「导入 MIDI…」把一首曲子的 MIDI 分轨进来，用内置 189 件音色直接播放、混音、导出伴奏；或切到「钢琴卷帘」自己写旋律。") };
    juce::Viewport mixerViewport;
    juce::Component mixerContent;
    struct MixerRow
    {
        juce::Label nameLabel;
        juce::ToggleButton muteButton { juce::String::fromUTF8 ("静音") };
        juce::Slider volumeSlider;
        juce::Slider panSlider;
        int channel = 0;
    };
    std::vector<std::unique_ptr<MixerRow>> mixerRows;
    double loopRegionStart = -1.0;
    double loopRegionEnd = -1.0;

    // 钢琴卷帘
    PianoRoll pianoRoll;
    juce::TextButton rollPlayButton { juce::String::fromUTF8 ("▶ 循环播放") };
    juce::TextButton rollUndoButton { juce::String::fromUTF8 ("撤销") };
    juce::TextButton rollRedoButton { juce::String::fromUTF8 ("重做") };
    juce::TextButton rollDemoButton { juce::String::fromUTF8 ("示例旋律") };
    juce::TextButton rollClearButton { juce::String::fromUTF8 ("清空") };
    juce::TextButton rollExportMidiButton { juce::String::fromUTF8 ("导出 MIDI") };
    juce::TextButton rollExportWavButton { juce::String::fromUTF8 ("导出 WAV") };
    juce::Label rollHintLabel { {}, juce::String::fromUTF8 ("左键添加/拖动 · 右键删除 · Ctrl+Z 撤销 · 用当前内置乐器发声") };
    std::atomic<bool> rollPlaying { false };
    std::atomic<double> rollBeat { 0.0 };

    // 人声修音
    juce::Label vocalTitle { {}, juce::String::fromUTF8 ("人声修音（离线 · 单人声干声）") };
    juce::TextButton vocalChooseButton { juce::String::fromUTF8 ("选择人声 WAV…") };
    juce::Label vocalFileLabel { {}, juce::String::fromUTF8 ("未选择文件") };
    juce::Label vocalKeyLabel { {}, juce::String::fromUTF8 ("调性") };
    juce::ComboBox vocalKeyBox;
    juce::ComboBox vocalScaleBox;
    juce::Label vocalStrengthLabel { {}, juce::String::fromUTF8 ("修正强度") };
    juce::Slider vocalStrengthSlider;
    juce::TextButton vocalProcessButton { juce::String::fromUTF8 ("修音并导出…") };
    juce::Label vocalResultLabel { {}, juce::String::fromUTF8 ("把跑调的人声吸附到调内。伴奏与人声混在一起的音频不适合修。") };
    juce::File vocalInputFile;

    // 右侧检查器
    juce::Label chainTitle { {}, juce::String::fromUTF8 ("乐器与效果链") };
    std::array<SlotRow, HostEngine::totalSlots> slotRows;
    juce::Label midiLabel { {}, juce::String::fromUTF8 ("MIDI 输入") };
    juce::ComboBox midiDeviceBox;
    juce::Label shortcutLabel { {}, juce::String::fromUTF8 ("空格 播放/停 · F7 卷帘 · F8 搜乐器 · F9 编曲 · R 录音 · Ctrl+S 保存") };

    std::array<std::unique_ptr<PluginEditorWindow>, HostEngine::totalSlots> editorWindows;
    std::unique_ptr<ScanThread> scanThread;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::String currentMidiDeviceId;
    juce::AudioBuffer<float> audioScratchBuffer { 2, 4096 };
    juce::MidiBuffer audioMidiBuffer;
    float displayedPeak = 0.0f;
    int keyboardBaseNote = 60;
    std::set<int> heldComputerKeys;
    int auditionPitch = -1;
    double auditionOffTimeMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
