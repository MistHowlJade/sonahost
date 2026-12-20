#pragma once

#include <JuceHeader.h>
#include "HostEngine.h"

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

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // MidiInputCallback
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;

    // ListBoxModel（插件列表）
    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void timerCallback() override;

private:
    struct SlotRow
    {
        juce::Label titleLabel;
        juce::Label nameLabel;
        juce::TextButton loadButton { juce::String::fromUTF8 ("加载") };
        juce::TextButton editorButton { juce::String::fromUTF8 ("打开界面") };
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

    void setupLookAndFeel();
    void loadPluginListCache();
    void savePluginListCache();
    void startScan (juce::FileSearchPath paths);
    void scanFinished();
    void refreshPluginList();
    void refreshSlotRows();
    void refreshMidiDevices();

    void importArrangement();
    void rebuildMixerRows();
    void selectBuiltinInstrument (int comboIndex);
    void syncBuiltinBox();
    void showLoadMenu (int slotIndex);
    void loadPluginIntoSlot (int slotIndex, const juce::PluginDescription& description,
                             const juce::MemoryBlock* stateToRestore = nullptr);
    void openEditor (int slotIndex);
    void closeEditor (int slotIndex);
    void removePluginFromSlot (int slotIndex);

    void saveProject (const juce::File& file);
    void loadProject (const juce::File& file);
    void toggleRecording();
    void showAudioSettings();
    void setStatus (const juce::String& text);

    HostEngine engine;
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::AudioDeviceManager deviceManager;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard { keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard };

    juce::Array<juce::PluginDescription> visiblePlugins;

    // 顶部
    juce::Label titleLabel;
    juce::TextButton scanButton { juce::String::fromUTF8 ("扫描标准目录") };
    juce::TextButton scanFolderButton { juce::String::fromUTF8 ("扫描文件夹…") };
    juce::TextButton audioSettingsButton { juce::String::fromUTF8 ("音频设置") };
    juce::TextButton saveProjectButton { juce::String::fromUTF8 ("保存工程") };
    juce::TextButton loadProjectButton { juce::String::fromUTF8 ("打开工程") };
    juce::TextButton recordButton { juce::String::fromUTF8 ("● 录音") };
    juce::Label bpmLabel { {}, "BPM" };
    juce::Slider bpmSlider;
    juce::Label masterLabel { {}, juce::String::fromUTF8 ("主增益") };
    juce::Slider masterSlider;
    juce::Label builtinLabel { {}, juce::String::fromUTF8 ("内置音色") };
    juce::ComboBox builtinBox;
    juce::Label midiLabel { {}, juce::String::fromUTF8 ("MIDI 输入") };
    juce::ComboBox midiDeviceBox;
    juce::Label statusLabel;

    // 编曲区：多轨 MIDI + 混音台 + 走带
    juce::Label arrangementTitle { {}, juce::String::fromUTF8 ("编曲（多轨 MIDI · 内置音色）") };
    juce::TextButton importMidiButton { juce::String::fromUTF8 ("导入 MIDI…") };
    juce::TextButton playButton { juce::String::fromUTF8 ("▶ 播放") };
    juce::TextButton stopButton { juce::String::fromUTF8 ("■ 停止") };
    juce::ToggleButton loopButton { juce::String::fromUTF8 ("循环") };
    juce::TextButton exportButton { juce::String::fromUTF8 ("导出伴奏 WAV") };
    juce::Slider progressSlider;
    juce::Label timeLabel { {}, "0:00 / 0:00" };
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

    juce::Label pluginListTitle { {}, juce::String::fromUTF8 ("已扫描插件（双击加载）") };
    juce::ListBox pluginListBox { "plugins", this };
    juce::Label chainTitle { {}, juce::String::fromUTF8 ("插件链") };
    std::array<SlotRow, HostEngine::totalSlots> slotRows;

    std::array<std::unique_ptr<PluginEditorWindow>, HostEngine::totalSlots> editorWindows;
    std::unique_ptr<ScanThread> scanThread;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::String currentMidiDeviceId;
    // 音频回调预分配缓冲，避免音频线程分配内存
    juce::AudioBuffer<float> audioScratchBuffer { 2, 4096 };
    juce::MidiBuffer audioMidiBuffer;
    float displayedPeak = 0.0f;
    int keyboardBaseNote = 60;
    std::set<int> heldComputerKeys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
