#include "MainComponent.h"
#include "PluginPaths.h"
#include "VocalTune.h"

//==============================================================================
MainComponent::PluginEditorWindow::PluginEditorWindow (const juce::String& name,
                                                       juce::AudioProcessorEditor* editor,
                                                       std::function<void()> onClose)
    : DocumentWindow (name, juce::Colour (0xff1c1f26), DocumentWindow::closeButton),
      closeCallback (std::move (onClose))
{
    setUsingNativeTitleBar (true);
    setContentOwned (editor, true);
    setResizable (editor->isResizable(), false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void MainComponent::PluginEditorWindow::closeButtonPressed()
{
    if (closeCallback)
        closeCallback();
}

//==============================================================================
MainComponent::ScanThread::ScanThread (MainComponent& ownerToUse, juce::FileSearchPath pathsToScan)
    : Thread ("Sonahost Plugin Scanner"), owner (ownerToUse), paths (std::move (pathsToScan))
{
}

void MainComponent::ScanThread::run()
{
    const auto deadMansPedal = sonahost::getConfigDirectory().getChildFile ("scan-dead-mans-pedal.txt");

    for (int i = 0; i < owner.formatManager.getNumFormats() && ! threadShouldExit(); ++i)
    {
        auto* format = owner.formatManager.getFormat (i);
        juce::PluginDirectoryScanner scanner (owner.knownPlugins, *format, paths, true, deadMansPedal);

        juce::String name;
        while (! threadShouldExit() && scanner.scanNextFile (true, name))
        {
            currentPlugin = name;
            progress.store (scanner.getProgress());
        }

        failedFiles.addArray (scanner.getFailedFiles());
    }

    progress.store (1.0f);
    finished.store (true);
}

//==============================================================================
MainComponent::MainComponent()
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    juce::addDefaultFormatsToManager (formatManager);
    loadPluginListCache();

    titleLabel.setText (juce::String::fromUTF8 ("声宿 Sonahost"), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (titleLabel);

    for (auto* button : { &scanButton, &audioSettingsButton, &saveProjectButton,
                          &loadProjectButton, &recordButton, &playTransportButton,
                          &stopTransportButton })
        addAndMakeVisible (button);
    addAndMakeVisible (currentInstrumentLabel);
    currentInstrumentLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    currentInstrumentLabel.setColour (juce::Label::textColourId, sonahost::theme::accentBright);
    playTransportButton.onClick = [this]
    {
        if (centreTabs.getCurrentTabIndex() == 1)
            toggleRollPlayback();
        else
            playButton.onClick();
    };
    stopTransportButton.onClick = [this]
    {
        rollPlaying.store (false);
        rollPlayButton.setButtonText (juce::String::fromUTF8 ("▶ 循环播放"));
        pianoRoll.setPlayheadBeat (-1.0);
        engine.stopArrangement();
    };

    scanButton.onClick = [this] { startScan (sonahost::getStandardVst3Directories()); };
    scanFolderButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("选择要扫描的 VST3 文件夹"),
                                                           juce::File::getSpecialLocation (juce::File::userHomeDirectory));
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                      | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& chooser)
                                  {
                                      const auto dir = chooser.getResult();
                                      if (dir.isDirectory())
                                      {
                                          juce::FileSearchPath path;
                                          path.add (dir);
                                          startScan (path);
                                      }
                                  });
    };
    audioSettingsButton.onClick = [this] { showAudioSettings(); };
    recordButton.onClick = [this] { toggleRecording(); };
    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2027));
    recordButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff8a8a));

    saveProjectButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("保存工程"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                               .getChildFile (juce::String::fromUTF8 ("未命名工程.sonahost")),
                                                           "*.sonahost");
        fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                      | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const juce::FileChooser& chooser)
                                  {
                                      const auto file = chooser.getResult();
                                      if (file != juce::File {})
                                          saveProject (file.withFileExtension ("sonahost"));
                                  });
    };
    loadProjectButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("打开工程"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                           "*.sonahost");
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                      | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& chooser)
                                  {
                                      const auto file = chooser.getResult();
                                      if (file.existsAsFile())
                                          loadProject (file);
                                  });
    };

    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);
    bpmSlider.setRange (40.0, 240.0, 1.0);
    bpmSlider.setValue (120.0, juce::dontSendNotification);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 20);
    bpmSlider.onValueChange = [this] { engine.setBpm (bpmSlider.getValue()); };
    addAndMakeVisible (bpmSlider);

    masterLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (masterLabel);
    masterSlider.setRange (0.0, 1.5, 0.01);
    masterSlider.setValue (0.8, juce::dontSendNotification);
    masterSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 20);
    masterSlider.onValueChange = [this] { engine.setMasterGain ((float) masterSlider.getValue()); };
    addAndMakeVisible (masterSlider);

    midiLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (midiLabel);
    addAndMakeVisible (midiDeviceBox);
    addAndMakeVisible (shortcutLabel);
    shortcutLabel.setColour (juce::Label::textColourId, sonahost::theme::textMuted);
    shortcutLabel.setFont (juce::FontOptions (11.0f));
    midiDeviceBox.onChange = [this]
    {
        const int selected = midiDeviceBox.getSelectedItemIndex();
        if (currentMidiDeviceId.isNotEmpty())
            deviceManager.setMidiInputDeviceEnabled (currentMidiDeviceId, false);

        currentMidiDeviceId.clear();
        if (selected > 0)
        {
            const auto devices = juce::MidiInput::getAvailableDevices();
            if (selected - 1 < devices.size())
            {
                currentMidiDeviceId = devices[selected - 1].identifier;
                deviceManager.setMidiInputDeviceEnabled (currentMidiDeviceId, true);
                setStatus (juce::String::fromUTF8 ("MIDI 输入：") + devices[selected - 1].name);
            }
        }
    };

    pluginListTitle.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    pluginPanel.addAndMakeVisible (pluginListTitle);
    pluginListBox.setRowHeight (34);
    pluginPanel.addAndMakeVisible (pluginListBox);
    pluginPanel.addAndMakeVisible (scanFolderButton);

    chainTitle.setText (juce::String::fromUTF8 ("乐器与效果链"), juce::dontSendNotification);
    chainTitle.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (chainTitle);

    for (int i = 0; i < HostEngine::totalSlots; ++i)
    {
        auto& row = slotRows[(size_t) i];
        row.titleLabel.setText (i == HostEngine::instrumentSlot
                                    ? juce::String::fromUTF8 ("乐器")
                                    : juce::String::fromUTF8 ("效果 ") + juce::String (i),
                                juce::dontSendNotification);
        row.titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        row.nameLabel.setText (juce::String::fromUTF8 ("（空）"), juce::dontSendNotification);
        row.nameLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9aa3b2));

        addAndMakeVisible (row.titleLabel);
        addAndMakeVisible (row.nameLabel);
        addAndMakeVisible (row.loadButton);
        addAndMakeVisible (row.editorButton);
        addAndMakeVisible (row.bypassButton);
        addAndMakeVisible (row.removeButton);

        row.loadButton.onClick = [this, i] { showLoadMenu (i); };
        row.editorButton.onClick = [this, i] { openEditor (i); };
        row.removeButton.onClick = [this, i] { removePluginFromSlot (i); };
        row.bypassButton.onClick = [this, i]
        {
            engine.setBypassed (i, slotRows[(size_t) i].bypassButton.getToggleState());
        };
    }

    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9aa3b2));
    addAndMakeVisible (statusLabel);

    arrangementTitle.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    arrangementPanel.addAndMakeVisible (arrangementTitle);
    for (auto* button : { &importMidiButton, &playButton, &stopButton, &exportButton,
                          &loopStartButton, &loopEndButton })
        arrangementPanel.addAndMakeVisible (button);
    arrangementPanel.addAndMakeVisible (loopButton);
    arrangementPanel.addAndMakeVisible (progressSlider);
    arrangementPanel.addAndMakeVisible (timeLabel);
    loopStartButton.onClick = [this]
    {
        loopRegionStart = engine.getArrangement().getPositionSeconds();
        setStatus (juce::String::fromUTF8 ("循环起点已设，播放到终点会自动跳回。"));
    };
    loopEndButton.onClick = [this]
    {
        loopRegionEnd = engine.getArrangement().getPositionSeconds();
        setStatus (juce::String::fromUTF8 ("循环终点已设（A-B 循环生效）。"));
    };
    progressSlider.setRange (0.0, 1.0, 0.001);
    progressSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    progressSlider.onDragEnd = [this]
    {
        auto& arr = engine.getArrangement();
        if (arr.isLoaded())
            arr.setPositionSeconds (progressSlider.getValue() * arr.getDurationSeconds());
    };
    importMidiButton.onClick = [this] { importArrangement(); };
    playButton.onClick = [this]
    {
        if (! engine.getArrangement().isLoaded())
        {
            setStatus (juce::String::fromUTF8 ("先点「导入 MIDI…」选一个伴奏/编曲文件，或直接弹内置音色。"));
            return;
        }
        engine.playArrangement();
        setStatus (juce::String::fromUTF8 ("编曲播放中：") + engine.getArrangement().getFileName()
                   + juce::String::fromUTF8 ("（混音台可调每轨音量/声像/静音，可录音）"));
    };
    stopButton.onClick = [this]
    {
        engine.stopArrangement();
        setStatus (juce::String::fromUTF8 ("编曲已停止，回到内置音色演奏。"));
    };
    loopButton.onClick = [this] { engine.getArrangement().setLooping (loopButton.getToggleState()); };
    exportButton.onClick = [this]
    {
        if (! engine.getArrangement().isLoaded())
        {
            setStatus (juce::String::fromUTF8 ("还没有导入 MIDI 编曲，无法导出。"));
            return;
        }
        fileChooser = std::make_unique<juce::FileChooser> (
            juce::String::fromUTF8 ("导出伴奏 WAV"),
            juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                .getChildFile ("Sonahost")
                .getChildFile (juce::String::fromUTF8 ("伴奏导出.wav")),
            "*.wav");
        fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                      | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const juce::FileChooser& chooser)
                                  {
                                      const auto file = chooser.getResult();
                                      if (file == juce::File {})
                                          return;
                                      setStatus (juce::String::fromUTF8 ("正在导出伴奏…"));
                                      const auto error = engine.exportArrangement (file.withFileExtension ("wav"));
                                      setStatus (error.isNotEmpty() ? error
                                                                    : juce::String::fromUTF8 ("伴奏已导出：") + file.getFullPathName());
                                  });
    };
    mixerViewport.setViewedComponent (&mixerContent, false);
    mixerViewport.setScrollBarsShown (true, false);
    arrangementPanel.addAndMakeVisible (mixerViewport);
    arrangementPanel.addAndMakeVisible (arrangementEmptyLabel);
    arrangementEmptyLabel.setColour (juce::Label::textColourId, sonahost::theme::textMuted);
    arrangementEmptyLabel.setJustificationType (juce::Justification::centred);

    // 左侧浏览器：乐器库 / 插件（FL/Ableton 式左侧浏览器）
    instrumentSearch.setTextToShowWhenEmpty (juce::String::fromUTF8 ("搜索乐器（中文/英文/分类）…"),
                                              sonahost::theme::textMuted);
    instrumentSearch.onTextChange = [this] { refreshInstrumentFilter(); };
    instrumentPanel.addAndMakeVisible (instrumentSearch);
    instrumentPanel.addAndMakeVisible (categoryBox);
    instrumentPanel.addAndMakeVisible (favouritesOnlyButton);
    instrumentPanel.addAndMakeVisible (instrumentCountLabel);
    instrumentCountLabel.setColour (juce::Label::textColourId, sonahost::theme::textMuted);
    instrumentCountLabel.setFont (juce::FontOptions (11.0f));
    instrumentListBox.setRowHeight (36);
    instrumentPanel.addAndMakeVisible (instrumentListBox);
    categoryBox.onChange = [this] { refreshInstrumentFilter(); };
    favouritesOnlyButton.onClick = [this] { refreshInstrumentFilter(); };
    browserTabs.addTab (juce::String::fromUTF8 ("乐器库"), sonahost::theme::panel, &instrumentPanel, false);
    browserTabs.addTab (juce::String::fromUTF8 ("VST3 插件"), sonahost::theme::panel, &pluginPanel, false);
    browserTabs.setTabBarDepth (0);
    addAndMakeVisible (browserTabs);
    {
        const char* names[] = { "乐器库", "VST3 插件" };
        for (int i = 0; i < 2; ++i)
        {
            browserTabButtons[(size_t) i].setButtonText (juce::String::fromUTF8 (names[i]));
            browserTabButtons[(size_t) i].setClickingTogglesState (true);
            browserTabButtons[(size_t) i].setRadioGroupId (101);
            browserTabButtons[(size_t) i].onClick = [this, i] { setBrowserTab (i); };
            addAndMakeVisible (browserTabButtons[(size_t) i]);
        }
        browserTabButtons[0].setToggleState (true, juce::dontSendNotification);
    }

    // 中央编辑区页签（Logic 式底部编辑器升为中央工作区）
    pianoPanel.addAndMakeVisible (pianoRoll);
    for (auto* b : { &rollPlayButton, &rollUndoButton, &rollRedoButton, &rollDemoButton,
                     &rollClearButton, &rollExportMidiButton, &rollExportWavButton })
        pianoPanel.addAndMakeVisible (b);
    pianoPanel.addAndMakeVisible (rollHintLabel);
    rollHintLabel.setColour (juce::Label::textColourId, sonahost::theme::textMuted);
    rollHintLabel.setFont (juce::FontOptions (11.0f));
    pianoRoll.onAudition = [this] (int pitch, float velocity) { auditionNote (pitch, velocity); };
    rollPlayButton.onClick = [this] { toggleRollPlayback(); };
    rollUndoButton.onClick = [this] { pianoRoll.undo(); };
    rollRedoButton.onClick = [this] { pianoRoll.redo(); };
    rollDemoButton.onClick = [this] { loadRollDemo(); };
    rollClearButton.onClick = [this] { pianoRoll.clear(); };
    rollExportMidiButton.onClick = [this] { exportRollMidi(); };
    rollExportWavButton.onClick = [this] { exportRollWav(); };
    loadRollDemo();

    vocalTitle.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    vocalPanel.addAndMakeVisible (vocalTitle);
    vocalPanel.addAndMakeVisible (vocalChooseButton);
    vocalPanel.addAndMakeVisible (vocalFileLabel);
    vocalPanel.addAndMakeVisible (vocalKeyLabel);
    vocalPanel.addAndMakeVisible (vocalKeyBox);
    vocalPanel.addAndMakeVisible (vocalScaleBox);
    vocalPanel.addAndMakeVisible (vocalStrengthLabel);
    vocalPanel.addAndMakeVisible (vocalStrengthSlider);
    vocalPanel.addAndMakeVisible (vocalProcessButton);
    vocalPanel.addAndMakeVisible (vocalResultLabel);
    vocalResultLabel.setColour (juce::Label::textColourId, sonahost::theme::textSecondary);
    {
        const char* keys[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int i = 0; i < 12; ++i)
            vocalKeyBox.addItem (keys[i], i + 1);
        vocalKeyBox.setSelectedItemIndex (0, juce::dontSendNotification);
        vocalScaleBox.addItem (juce::String::fromUTF8 ("大调"), 1);
        vocalScaleBox.addItem (juce::String::fromUTF8 ("小调"), 2);
        vocalScaleBox.setSelectedItemIndex (1, juce::dontSendNotification);
        vocalStrengthSlider.setRange (0.0, 1.0, 0.01);
        vocalStrengthSlider.setValue (0.85, juce::dontSendNotification);
        vocalStrengthSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
    }
    vocalChooseButton.onClick = [this] { chooseVocalFile(); };
    vocalProcessButton.onClick = [this] { processVocalTune(); };

    centreTabs.addTab (juce::String::fromUTF8 ("编曲"), sonahost::theme::panel, &arrangementPanel, false);
    centreTabs.addTab (juce::String::fromUTF8 ("钢琴卷帘"), sonahost::theme::panel, &pianoPanel, false);
    centreTabs.addTab (juce::String::fromUTF8 ("人声修音"), sonahost::theme::panel, &vocalPanel, false);
    centreTabs.setTabBarDepth (0);
    addAndMakeVisible (centreTabs);
    {
        const char* names[] = { "编曲", "钢琴卷帘", "人声修音" };
        for (int i = 0; i < 3; ++i)
        {
            centreTabButtons[(size_t) i].setButtonText (juce::String::fromUTF8 (names[i]));
            centreTabButtons[(size_t) i].setClickingTogglesState (true);
            centreTabButtons[(size_t) i].setRadioGroupId (102);
            centreTabButtons[(size_t) i].onClick = [this, i] { setCentreTab (i); };
            addAndMakeVisible (centreTabButtons[(size_t) i]);
        }
        centreTabButtons[0].setToggleState (true, juce::dontSendNotification);
    }

    instrumentPanel.onResized = pluginPanel.onResized =
    arrangementPanel.onResized = pianoPanel.onResized =
    vocalPanel.onResized = [this] { layoutPanels(); };

    keyboard.setAvailableRange (36, 96);
    keyboard.setKeyWidth (22.0f);
    addAndMakeVisible (keyboard);

    // 音频设备：无设备时不崩溃，引擎以离线参数待命
    engine.prepare (48000.0, 512);
    const auto builtinError = engine.setBuiltinInstrument (0); // 默认内置钢琴，开箱出声
    const auto audioError = deviceManager.initialise (2, 2, nullptr, true);
    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ("", this);

    loadFavourites();
    rebuildInstrumentBrowser();
    refreshMidiDevices();
    refreshPluginList();
    refreshSlotRows();
    syncBuiltinBox();

    if (builtinError.isNotEmpty())
        setStatus (builtinError + juce::String::fromUTF8 ("。VST3 插件仍可正常使用。"));
    else if (audioError.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        setStatus (juce::String::fromUTF8 ("内置钢琴已就绪（未检测到音频设备，点「音频设置」选择后即可弹）。不用装任何插件就能演奏，VST3 是扩展。"));
    else
        setStatus (juce::String::fromUTF8 ("内置钢琴已就绪，直接弹键盘或电脑键盘（A-K）出声。顶部可换弦乐/Pad/超锯齿/贝斯/竖琴/鼓组，VST3 插件是扩展。"));

    setWantsKeyboardFocus (true);
    setSize (1440, 920);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    stopTimer();
    if (scanThread != nullptr)
    {
        scanThread->signalThreadShouldExit();
        scanThread->stopThread (3000);
    }
    for (int i = 0; i < HostEngine::totalSlots; ++i)
        closeEditor (i);
    engine.stopRecording();
    deviceManager.removeAudioCallback (this);
    deviceManager.removeMidiInputDeviceCallback ("", this);
    deviceManager.closeAudioDevice();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (sonahost::theme::background);

    // 顶部走带栏面板
    auto top = getLocalBounds().removeFromTop (56);
    sonahost::theme::drawPanel (g, top.toFloat(), 0.0f);
    g.setColour (sonahost::theme::accent);
    g.fillRect (top.removeFromBottom (2));

    // 主电平表（走带栏右侧，绿→黄→红）
    auto meterArea = getLocalBounds().removeFromTop (56).removeFromRight (170).reduced (12, 20);
    sonahost::theme::drawInsetPanel (g, meterArea.toFloat(), 4.0f);
    const float level = juce::jlimit (0.0f, 1.0f, displayedPeak);
    if (level > 0.001f)
    {
        auto filled = meterArea.reduced (2).withWidth (
            juce::jmax (2, (int) ((float) meterArea.reduced (2).getWidth() * level)));
        g.setColour (sonahost::theme::meterColour (level));
        g.fillRoundedRectangle (filled.toFloat(), 3.0f);
    }
    // 刻度线
    g.setColour (sonahost::theme::outlineSoft);
    for (float frac : { 0.5f, 0.75f, 0.9f })
    {
        const int x = meterArea.getX() + (int) ((float) meterArea.getWidth() * frac);
        g.drawVerticalLine (x, (float) meterArea.getY() + 2.0f, (float) meterArea.getBottom() - 2.0f);
    }
}

void MainComponent::resized()
{
    auto area = getLocalBounds();

    auto topBar = area.removeFromTop (56).reduced (10, 8);
    titleLabel.setBounds (topBar.removeFromLeft (170));
    topBar.removeFromRight (170); // 电平表
    recordButton.setBounds (topBar.removeFromRight (88).reduced (2, 4));
    loadProjectButton.setBounds (topBar.removeFromRight (64).reduced (2, 4));
    saveProjectButton.setBounds (topBar.removeFromRight (64).reduced (2, 4));
    audioSettingsButton.setBounds (topBar.removeFromRight (88).reduced (2, 4));
    scanButton.setBounds (topBar.removeFromRight (96).reduced (2, 4));
    masterSlider.setBounds (topBar.removeFromRight (150).reduced (2, 6));
    masterLabel.setBounds (topBar.removeFromRight (52));
    bpmSlider.setBounds (topBar.removeFromRight (150).reduced (2, 6));
    bpmLabel.setBounds (topBar.removeFromRight (40));
    stopTransportButton.setBounds (topBar.removeFromRight (44).reduced (2, 4));
    playTransportButton.setBounds (topBar.removeFromRight (44).reduced (2, 4));
    currentInstrumentLabel.setBounds (topBar.reduced (6, 0));

    statusLabel.setBounds (area.removeFromBottom (28).reduced (10, 2));
    auto keyboardArea = area.removeFromBottom (122).reduced (10, 4);
    keyboard.setKeyWidth ((float) keyboardArea.getWidth() / 36.0f);
    keyboard.setBounds (keyboardArea);

    // 左浏览器 / 中央编辑 / 右检查器（标杆 DAW 三分区）
    auto left = area.removeFromLeft (330).reduced (6, 6);
    {
        auto tabRow = left.removeFromTop (38).reduced (0, 3);
        for (auto& b : browserTabButtons)
            b.setBounds (tabRow.removeFromLeft (tabRow.getWidth() / (2 - (&b - &browserTabButtons[0]))).reduced (2, 2));
    }
    browserTabs.setBounds (left);
    auto right = area.removeFromRight (300).reduced (6, 6);
    {
        auto centreArea = area.reduced (6, 6);
        auto tabRow = centreArea.removeFromTop (38).reduced (0, 3);
        for (int i = 0; i < 3; ++i)
            centreTabButtons[(size_t) i].setBounds (
                tabRow.removeFromLeft (juce::jmin (150, tabRow.getWidth() / (3 - i))).reduced (2, 2));
        centreTabs.setBounds (centreArea);
    }

    chainTitle.setBounds (right.removeFromTop (26));
    for (auto& row : slotRows)
    {
        auto rowArea = right.removeFromTop (64).reduced (0, 3);
        auto titleRow = rowArea.removeFromTop (24);
        row.titleLabel.setBounds (titleRow.removeFromLeft (56));
        row.nameLabel.setBounds (titleRow.reduced (4, 0));
        auto buttonRow = rowArea;
        row.loadButton.setBounds (buttonRow.removeFromLeft (62).reduced (2, 4));
        row.editorButton.setBounds (buttonRow.removeFromLeft (62).reduced (2, 4));
        row.bypassButton.setBounds (buttonRow.removeFromLeft (86).reduced (2, 4));
        row.removeButton.setBounds (buttonRow.removeFromLeft (62).reduced (2, 4));
    }
    right.removeFromTop (12);
    midiLabel.setBounds (right.removeFromTop (22));
    midiDeviceBox.setBounds (right.removeFromTop (32).reduced (0, 2));
    right.removeFromTop (10);
    shortcutLabel.setBounds (right.removeFromTop (44));

    layoutPanels();
}

void MainComponent::setBrowserTab (int index)
{
    browserTabs.setCurrentTabIndex (index);
    for (int i = 0; i < 2; ++i)
        browserTabButtons[(size_t) i].setToggleState (i == index, juce::dontSendNotification);
}

void MainComponent::setCentreTab (int index)
{
    centreTabs.setCurrentTabIndex (index);
    for (int i = 0; i < 3; ++i)
        centreTabButtons[(size_t) i].setToggleState (i == index, juce::dontSendNotification);
}

void MainComponent::layoutPanels()
{
    {
        auto a = instrumentPanel.getLocalBounds().reduced (8, 6);
        instrumentSearch.setBounds (a.removeFromTop (32).reduced (0, 2));
        auto filterRow = a.removeFromTop (34);
        categoryBox.setBounds (filterRow.removeFromLeft (150).reduced (0, 3));
        favouritesOnlyButton.setBounds (filterRow.removeFromLeft (118).reduced (4, 3));
        instrumentCountLabel.setBounds (a.removeFromTop (18));
        instrumentListBox.setBounds (a.reduced (0, 2));
    }
    {
        auto a = pluginPanel.getLocalBounds().reduced (8, 6);
        pluginListTitle.setBounds (a.removeFromTop (24));
        scanFolderButton.setBounds (a.removeFromBottom (36).reduced (0, 3));
        pluginListBox.setBounds (a.reduced (0, 2));
    }
    {
        auto a = arrangementPanel.getLocalBounds().reduced (8, 6);
        arrangementTitle.setBounds (a.removeFromTop (26));
        auto transport = a.removeFromTop (40).reduced (0, 4);
        importMidiButton.setBounds (transport.removeFromLeft (110).reduced (2, 2));
        playButton.setBounds (transport.removeFromLeft (84).reduced (2, 2));
        stopButton.setBounds (transport.removeFromLeft (84).reduced (2, 2));
        loopButton.setBounds (transport.removeFromLeft (84).reduced (2, 2));
        exportButton.setBounds (transport.removeFromLeft (130).reduced (2, 2));
        timeLabel.setBounds (transport.removeFromRight (110));
        progressSlider.setBounds (transport.reduced (6, 8));
        auto loopRow = a.removeFromTop (36).reduced (0, 3);
        loopStartButton.setBounds (loopRow.removeFromLeft (110).reduced (2, 2));
        loopEndButton.setBounds (loopRow.removeFromLeft (110).reduced (2, 2));
        mixerViewport.setBounds (a.reduced (0, 4));
        arrangementEmptyLabel.setBounds (a.reduced (60, 80));
        arrangementEmptyLabel.setVisible (mixerRows.empty());
        const int rowHeight = 40;
        mixerContent.setSize (juce::jmax (100, mixerViewport.getWidth() - 14),
                              juce::jmax (rowHeight, (int) mixerRows.size() * rowHeight));
        for (size_t i = 0; i < mixerRows.size(); ++i)
        {
            auto& row = *mixerRows[i];
            auto rowArea = juce::Rectangle<int> (0, (int) i * rowHeight,
                                                 mixerContent.getWidth(), rowHeight).reduced (4, 3);
            row.nameLabel.setBounds (rowArea.removeFromLeft (200));
            row.muteButton.setBounds (rowArea.removeFromLeft (86));
            row.panSlider.setBounds (rowArea.removeFromRight (150).reduced (4, 6));
            row.volumeSlider.setBounds (rowArea.reduced (4, 6));
        }
    }
    {
        auto a = pianoPanel.getLocalBounds().reduced (8, 6);
        auto toolbar = a.removeFromTop (40).reduced (0, 4);
        rollPlayButton.setBounds (toolbar.removeFromLeft (116).reduced (2, 2));
        rollUndoButton.setBounds (toolbar.removeFromLeft (70).reduced (2, 2));
        rollRedoButton.setBounds (toolbar.removeFromLeft (70).reduced (2, 2));
        rollDemoButton.setBounds (toolbar.removeFromLeft (96).reduced (2, 2));
        rollClearButton.setBounds (toolbar.removeFromLeft (70).reduced (2, 2));
        rollExportMidiButton.setBounds (toolbar.removeFromLeft (104).reduced (2, 2));
        rollExportWavButton.setBounds (toolbar.removeFromLeft (104).reduced (2, 2));
        rollHintLabel.setBounds (a.removeFromBottom (20));
        pianoRoll.setBounds (a.reduced (0, 2));
    }
    {
        auto a = vocalPanel.getLocalBounds().reduced (16, 12);
        vocalTitle.setBounds (a.removeFromTop (30));
        auto row1 = a.removeFromTop (44).reduced (0, 4);
        vocalChooseButton.setBounds (row1.removeFromLeft (170).reduced (2, 2));
        vocalFileLabel.setBounds (row1.reduced (8, 0));
        auto row2 = a.removeFromTop (44).reduced (0, 4);
        vocalKeyLabel.setBounds (row2.removeFromLeft (52));
        vocalKeyBox.setBounds (row2.removeFromLeft (90).reduced (2, 4));
        vocalScaleBox.setBounds (row2.removeFromLeft (100).reduced (2, 4));
        vocalStrengthLabel.setBounds (row2.removeFromLeft (84));
        vocalStrengthSlider.setBounds (row2.removeFromLeft (240).reduced (2, 6));
        vocalProcessButton.setBounds (a.removeFromTop (46).removeFromLeft (200).reduced (2, 4));
        vocalResultLabel.setBounds (a.removeFromTop (70));
    }
}

//==============================================================================
void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr)
        engine.prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
}

void MainComponent::audioDeviceStopped()
{
    engine.releaseResources();
}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                      int numInputChannels,
                                                      float* const* outputChannelData,
                                                      int numOutputChannels,
                                                      int numSamples,
                                                      const juce::AudioIODeviceCallbackContext&)
{
    // 预分配缓冲：正常情况下音频线程零分配（仅设备缓冲异常变大时扩容一次）
    if (audioScratchBuffer.getNumSamples() < numSamples)
        audioScratchBuffer.setSize (2, numSamples, false, false, true);

    juce::AudioBuffer<float> buffer (audioScratchBuffer.getArrayOfWritePointers(), 2, numSamples);
    buffer.clear();

    // 输入直通（无乐器时过效果链，方便人声录音）
    for (int ch = 0; ch < juce::jmin (numInputChannels, 2); ++ch)
        if (inputChannelData[ch] != nullptr)
            buffer.copyFrom (ch, 0, inputChannelData[ch], numSamples);

    audioMidiBuffer.clear();
    keyboardState.processNextMidiBuffer (audioMidiBuffer, 0, numSamples, true);
    if (rollPlaying.load())
    {
        const double sr = engine.getSampleRate() > 0 ? engine.getSampleRate() : 48000.0;
        const double beatsPerSample = engine.getBpm() / 60.0 / sr;
        const double startBeat = rollBeat.load();
        auto rollMidi = pianoRoll.renderBlock (startBeat, beatsPerSample, numSamples);
        audioMidiBuffer.addEvents (rollMidi, 0, numSamples, 0);
        rollBeat.store (startBeat + beatsPerSample * numSamples);
    }

    engine.process (buffer, audioMidiBuffer);

    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        if (outputChannelData[ch] == nullptr)
            continue;
        const int sourceChannel = juce::jmin (ch, buffer.getNumChannels() - 1);
        juce::FloatVectorOperations::copy (outputChannelData[ch],
                                           buffer.getReadPointer (sourceChannel),
                                           numSamples);
    }
}

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    keyboardState.processNextMidiEvent (message);
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    const bool typing = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;

    if (! typing && key.getKeyCode() == juce::KeyPress::spaceKey)
    {
        playTransportButton.onClick();
        return true;
    }
    if (key.getModifiers().isCommandDown() && ch == 's')
    {
        saveProjectButton.onClick();
        return true;
    }
    if (key.getModifiers().isCommandDown() && ch == 'z')
    {
        if (key.getModifiers().isShiftDown()) pianoRoll.redo(); else pianoRoll.undo();
        return true;
    }
    if (key.getModifiers().isCommandDown() && ch == 'y')
    {
        pianoRoll.redo();
        return true;
    }
    if (! typing && key.getKeyCode() == juce::KeyPress::F7Key)
    {
        setCentreTab (1);
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::F8Key)
    {
        setBrowserTab (0);
        instrumentSearch.grabKeyboardFocus();
        return true;
    }
    if (! typing && key.getKeyCode() == juce::KeyPress::F9Key)
    {
        setCentreTab (0);
        return true;
    }
    if (! typing && ch == 'r')
    {
        toggleRecording();
        return true;
    }

    if (ch == 'z')
    {
        keyboardBaseNote = juce::jmax (24, keyboardBaseNote - 12);
        setStatus (juce::String::fromUTF8 ("电脑键盘八度：") + juce::String (keyboardBaseNote / 12 - 1));
        return true;
    }
    if (ch == 'x')
    {
        keyboardBaseNote = juce::jmin (96, keyboardBaseNote + 12);
        setStatus (juce::String::fromUTF8 ("电脑键盘八度：") + juce::String (keyboardBaseNote / 12 - 1));
        return true;
    }
    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    // A W S E D F T G Y H U J K = 一个八度（C 起）
    static const std::map<juce::juce_wchar, int> keyMap {
        { 'a', 0 }, { 'w', 1 }, { 's', 2 }, { 'e', 3 }, { 'd', 4 }, { 'f', 5 },
        { 't', 6 }, { 'g', 7 }, { 'y', 8 }, { 'h', 9 }, { 'u', 10 }, { 'j', 11 },
        { 'k', 12 }, { 'o', 13 }, { 'l', 14 }, { 'p', 15 }, { ';', 16 }
    };

    bool handled = false;
    for (const auto& [ch, offset] : keyMap)
    {
        const int note = keyboardBaseNote + offset;
        const bool down = juce::KeyPress::isKeyCurrentlyDown ((int) ch);
        const bool wasHeld = heldComputerKeys.count (note) > 0;

        if (down && ! wasHeld)
        {
            heldComputerKeys.insert (note);
            keyboardState.noteOn (1, note, 0.85f);
            handled = true;
        }
        else if (! down && wasHeld)
        {
            heldComputerKeys.erase (note);
            keyboardState.noteOff (1, note, 0.0f);
            handled = true;
        }
    }
    return handled;
}

//==============================================================================
int MainComponent::getNumRows()
{
    return visiblePlugins.size();
}

void MainComponent::paintListBoxItem (int rowNumber, juce::Graphics& g,
                                      int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= visiblePlugins.size())
        return;

    const auto& desc = visiblePlugins.getReference (rowNumber);

    if (rowIsSelected)
        g.fillAll (juce::Colour (0xff2b3446));

    g.setColour (desc.isInstrument ? juce::Colour (0xff4da3ff) : juce::Colour (0xff39d98a));
    g.fillRoundedRectangle (8.0f, (float) height * 0.5f - 4.0f, 8.0f, 8.0f, 2.0f);

    g.setColour (juce::Colour (0xffe6eaf2));
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (desc.name, 24, 2, width - 32, height / 2, juce::Justification::bottomLeft);

    g.setColour (juce::Colour (0xff9aa3b2));
    g.setFont (juce::FontOptions (11.0f));
    const auto sub = (desc.isInstrument ? juce::String (juce::String::fromUTF8 ("乐器")) : juce::String (juce::String::fromUTF8 ("效果")))
                     + juce::String::fromUTF8 (" · ") + desc.manufacturerName
                     + (desc.category.isNotEmpty() ? juce::String::fromUTF8 (" · ") + desc.category : juce::String());
    g.drawText (sub, 24, height / 2, width - 32, height / 2, juce::Justification::topLeft);
}

void MainComponent::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= visiblePlugins.size())
        return;

    const auto desc = visiblePlugins.getReference (row);
    if (desc.isInstrument)
    {
        loadPluginIntoSlot (HostEngine::instrumentSlot, desc);
    }
    else
    {
        // 放进第一个空效果槽，都满了就替换第一个
        int target = HostEngine::instrumentSlot + 1;
        for (int i = 1; i < HostEngine::totalSlots; ++i)
            if (! engine.slotHasPlugin (i)) { target = i; break; }
        loadPluginIntoSlot (target, desc);
    }
}

void MainComponent::timerCallback()
{
    auto& arr = engine.getArrangement();
    if (arr.isLoaded() && ! progressSlider.isMouseButtonDown())
    {
        const double duration = juce::jmax (0.001, arr.getDurationSeconds());
        progressSlider.setValue (arr.getPositionSeconds() / duration, juce::dontSendNotification);
        auto formatTime = [] (double seconds)
        {
            const int total = (int) seconds;
            return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
        };
        timeLabel.setText (formatTime (arr.getPositionSeconds()) + " / " + formatTime (duration),
                           juce::dontSendNotification);
    }

    if (rollPlaying.load())
        pianoRoll.setPlayheadBeat (std::fmod (rollBeat.load(), pianoRoll.getLoopBeats()));
    rollUndoButton.setEnabled (pianoRoll.canUndo());
    rollRedoButton.setEnabled (pianoRoll.canRedo());
    if (auditionPitch >= 0 && juce::Time::getMillisecondCounterHiRes() >= auditionOffTimeMs)
    {
        keyboardState.noteOff (1, auditionPitch, 0.0f);
        auditionPitch = -1;
    }
    if (loopRegionStart >= 0.0 && loopRegionEnd > loopRegionStart
        && arr.isLoaded() && arr.isPlaying()
        && arr.getPositionSeconds() >= loopRegionEnd)
        arr.setPositionSeconds (loopRegionStart);

    const float peak = engine.getPeakLevel();
    displayedPeak = juce::jmax (peak, displayedPeak * 0.82f);
    repaint (getLocalBounds().removeFromTop (56));

    if (scanThread != nullptr)
    {
        if (scanThread->finished.load())
        {
            scanFinished();
        }
        else
        {
            setStatus (juce::String::fromUTF8 ("正在扫描插件… ") + juce::String ((int) (scanThread->progress.load() * 100.0f))
                       + "%  " + scanThread->currentPlugin);
        }
    }
}

//==============================================================================
void MainComponent::setStatus (const juce::String& text)
{
    statusLabel.setText (text, juce::dontSendNotification);
}

void MainComponent::loadPluginListCache()
{
    const auto cacheFile = sonahost::getConfigDirectory().getChildFile ("plugin-list.xml");
    if (auto xml = juce::XmlDocument::parse (cacheFile))
        knownPlugins.recreateFromXml (*xml);
}

void MainComponent::savePluginListCache()
{
    const auto cacheFile = sonahost::getConfigDirectory().getChildFile ("plugin-list.xml");
    if (auto xml = knownPlugins.createXml())
        xml->writeTo (cacheFile);
}

void MainComponent::startScan (juce::FileSearchPath paths)
{
    if (scanThread != nullptr && scanThread->isThreadRunning())
    {
        setStatus (juce::String::fromUTF8 ("正在扫描中，请稍等…"));
        return;
    }

    // 只扫真实存在的目录，避免无意义报错
    juce::FileSearchPath existing;
    for (int i = 0; i < paths.getNumPaths(); ++i)
        if (paths[i].isDirectory())
            existing.add (paths[i]);

    if (existing.getNumPaths() == 0)
    {
        setStatus (juce::String::fromUTF8 ("没有找到可扫描的目录。标准 VST3 目录：") + sonahost::describeStandardDirectories()
                   + juce::String::fromUTF8 ("。也可以点「扫描文件夹…」手动选。"));
        return;
    }

    scanThread = std::make_unique<ScanThread> (*this, existing);
    scanThread->startThread();
    setStatus (juce::String::fromUTF8 ("开始扫描插件…"));
}

void MainComponent::scanFinished()
{
    const auto failed = scanThread->failedFiles;
    scanThread.reset();

    savePluginListCache();
    refreshPluginList();

    auto message = juce::String::fromUTF8 ("扫描完成：共 ") + juce::String (knownPlugins.getNumTypes()) + juce::String::fromUTF8 (" 个插件");
    if (! failed.isEmpty())
    {
        message += juce::String::fromUTF8 ("，") + juce::String (failed.size()) + juce::String::fromUTF8 (" 个文件无法加载已跳过（");
        for (int i = 0; i < juce::jmin (3, failed.size()); ++i)
            message += juce::File (failed[i]).getFileName() + (i < juce::jmin (3, failed.size()) - 1 ? juce::String::fromUTF8 ("、") : "");
        message += failed.size() > 3 ? juce::String::fromUTF8 (" 等）") : juce::String::fromUTF8 ("）");
    }
    setStatus (message);
}

void MainComponent::refreshPluginList()
{
    visiblePlugins = knownPlugins.getTypes();
    std::sort (visiblePlugins.begin(), visiblePlugins.end(),
               [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
               {
                   if (a.isInstrument != b.isInstrument)
                       return a.isInstrument > b.isInstrument;
                   return a.name.compareIgnoreCase (b.name) < 0;
               });
    pluginListBox.updateContent();
    pluginListBox.repaint();
    pluginListTitle.setText (juce::String::fromUTF8 ("已扫描插件（双击加载）· ") + juce::String (visiblePlugins.size()) + juce::String::fromUTF8 (" 个"),
                             juce::dontSendNotification);
}

void MainComponent::refreshSlotRows()
{
    for (int i = 0; i < HostEngine::totalSlots; ++i)
    {
        auto& row = slotRows[(size_t) i];
        const bool has = engine.slotHasPlugin (i);
        const bool builtinHere = i == HostEngine::instrumentSlot && engine.isBuiltinActive();
        row.nameLabel.setText (builtinHere ? engine.builtinInstrumentName()
                                           : (has ? engine.slotPluginName (i) : juce::String::fromUTF8 ("（空）")),
                               juce::dontSendNotification);
        row.nameLabel.setColour (juce::Label::textColourId,
                                 (has || builtinHere) ? juce::Colour (0xffe6eaf2) : juce::Colour (0xff9aa3b2));
        row.editorButton.setEnabled (has && ! builtinHere);
        row.removeButton.setEnabled (has || builtinHere);
        row.bypassButton.setEnabled (has || builtinHere);
        row.bypassButton.setToggleState (engine.isBypassed (i), juce::dontSendNotification);
    }
}

void MainComponent::refreshMidiDevices()
{
    midiDeviceBox.clear (juce::dontSendNotification);
    midiDeviceBox.addItem (juce::String::fromUTF8 ("无"), 1);
    const auto devices = juce::MidiInput::getAvailableDevices();
    for (int i = 0; i < devices.size(); ++i)
        midiDeviceBox.addItem (devices[i].name, i + 2);
    midiDeviceBox.setSelectedItemIndex (0, juce::dontSendNotification);
    if (devices.isEmpty())
        midiDeviceBox.setTextWhenNothingSelected (juce::String::fromUTF8 ("无 MIDI 设备"));
}

//==============================================================================
void MainComponent::showLoadMenu (int slotIndex)
{
    const bool wantInstrument = slotIndex == HostEngine::instrumentSlot;

    juce::PopupMenu menu;
    int itemId = 1;
    juce::Array<juce::PluginDescription> candidates;
    const int builtinCount = (int) BuiltinSynth::instruments().size();

    if (wantInstrument)
    {
        // 189 件按分类子菜单（全放开，不再精选）
        juce::StringArray cats;
        for (const auto& inst : BuiltinSynth::instruments())
            cats.addIfNotAlreadyThere (inst.category);
        for (const auto& cat : cats)
        {
            juce::PopupMenu sub;
            for (int i = 0; i < builtinCount; ++i)
            {
                const auto& inst = BuiltinSynth::instruments()[(size_t) i];
                if (inst.category == cat)
                    sub.addItem (1000 + i, inst.name + "  ·  " + inst.englishName,
                                 true, engine.isBuiltinActive() && engine.getBuiltinInstrument() == i);
            }
            menu.addSubMenu (cat, sub);
        }
        menu.addItem (1000 + builtinCount, juce::String::fromUTF8 ("无（音频输入直通）"));
        menu.addSeparator();
    }

    for (const auto& desc : visiblePlugins)
    {
        if (desc.isInstrument == wantInstrument)
        {
            candidates.add (desc);
            menu.addItem (itemId++, desc.name + juce::String::fromUTF8 ("  —  ") + desc.manufacturerName);
        }
    }

    if (candidates.isEmpty() && ! wantInstrument)
    {
        setStatus (juce::String::fromUTF8 ("还没有扫描到效果插件，先点「扫描标准目录」。"));
        return;
    }
    if (candidates.isEmpty() && wantInstrument)
        menu.addItem (-1, juce::String::fromUTF8 ("（未扫描到 VST3 乐器，内置音色照常可用）"), false);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&slotRows[(size_t) slotIndex].loadButton),
                        [this, slotIndex, candidates, builtinCount] (int result)
                        {
                            if (result >= 1000 && result < 1000 + builtinCount)
                                selectBuiltinInstrument (result - 1000);
                            else if (result == 1000 + builtinCount)
                                selectBuiltinInstrument (builtinCount);
                            else if (result > 0 && result <= candidates.size())
                                loadPluginIntoSlot (slotIndex, candidates.getReference (result - 1));
                        });
}

void MainComponent::loadPluginIntoSlot (int slotIndex, const juce::PluginDescription& description,
                                        const juce::MemoryBlock* stateToRestore)
{
    juce::String error;
    auto instance = formatManager.createPluginInstance (description,
                                                        engine.getSampleRate(),
                                                        engine.getBlockSize(),
                                                        error);
    if (instance == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("插件加载失败"),
            juce::String::fromUTF8 ("无法加载「") + description.name + juce::String::fromUTF8 ("」：\n") + error
                + juce::String::fromUTF8 ("\n\n文件：") + description.fileOrIdentifier);
        return;
    }

    closeEditor (slotIndex);
    auto old = engine.setPlugin (slotIndex, std::move (instance), description);
    old.reset();

    if (stateToRestore != nullptr && stateToRestore->getSize() > 0)
        if (auto* plugin = engine.getPlugin (slotIndex))
            plugin->setStateInformation (stateToRestore->getData(), (int) stateToRestore->getSize());

    refreshSlotRows();
    syncBuiltinBox();
    setStatus (juce::String::fromUTF8 ("已加载：") + description.name
               + (slotIndex == HostEngine::instrumentSlot
                      ? juce::String::fromUTF8 ("（乐器槽）")
                      : juce::String::fromUTF8 ("（效果 ") + juce::String (slotIndex) + juce::String::fromUTF8 ("）")));
}

void MainComponent::openEditor (int slotIndex)
{
    auto* plugin = engine.getPlugin (slotIndex);
    if (plugin == nullptr)
        return;

    if (editorWindows[(size_t) slotIndex] != nullptr)
    {
        editorWindows[(size_t) slotIndex]->toFront (true);
        return;
    }

    juce::AudioProcessorEditor* editor = nullptr;
    if (plugin->hasEditor())
        editor = plugin->createEditorIfNeeded();
    if (editor == nullptr)
        editor = new juce::GenericAudioProcessorEditor (*plugin);

    editorWindows[(size_t) slotIndex] = std::make_unique<PluginEditorWindow> (
        engine.slotPluginName (slotIndex), editor,
        [this, slotIndex] { closeEditor (slotIndex); });
}

void MainComponent::closeEditor (int slotIndex)
{
    editorWindows[(size_t) slotIndex].reset();
}

void MainComponent::removePluginFromSlot (int slotIndex)
{
    closeEditor (slotIndex);
    if (slotIndex == HostEngine::instrumentSlot && engine.isBuiltinActive())
    {
        selectBuiltinInstrument ((int) BuiltinSynth::instruments().size()); // 无（直通）
        return;
    }
    auto old = engine.clearPlugin (slotIndex);
    old.reset();
    if (slotIndex == HostEngine::instrumentSlot)
    {
        // 移除 VST3 乐器后回到内置钢琴，不让软件变空壳
        const auto error = engine.setBuiltinInstrument (0);
        if (error.isNotEmpty())
            setStatus (error);
    }
    refreshSlotRows();
    syncBuiltinBox();
    setStatus (juce::String::fromUTF8 ("已移除插件"));
}

void MainComponent::importArrangement()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        juce::String::fromUTF8 ("导入 MIDI 编曲"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.mid;*.midi");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (! file.existsAsFile())
                                      return;
                                  const auto error = engine.loadArrangement (file);
                                  if (error.isNotEmpty())
                                  {
                                      juce::AlertWindow::showMessageBoxAsync (
                                          juce::MessageBoxIconType::WarningIcon,
                                          juce::String::fromUTF8 ("导入失败"), error);
                                      return;
                                  }
                                  rebuildMixerRows();
                                  const auto& arr = engine.getArrangement();
                                  setStatus (juce::String::fromUTF8 ("编曲已导入：") + arr.getFileName()
                                             + juce::String::fromUTF8 (" · ") + juce::String ((int) arr.getTracks().size())
                                             + juce::String::fromUTF8 (" 轨 · 点「▶ 播放」用内置音色播放"));
                              });
}

void MainComponent::rebuildMixerRows()
{
    mixerRows.clear();
    for (const auto& track : engine.getArrangement().getTracks())
    {
        auto row = std::make_unique<MixerRow>();
        row->channel = track.channel;
        row->nameLabel.setText (track.name, juce::dontSendNotification);
        row->nameLabel.setColour (juce::Label::textColourId,
                                  sonahost::theme::trackColour (track.channel));
        row->volumeSlider.setRange (0.0, 1.5, 0.01);
        row->volumeSlider.setValue (1.0, juce::dontSendNotification);
        row->volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        row->volumeSlider.setTooltip (juce::String::fromUTF8 ("音量"));
        row->panSlider.setRange (-1.0, 1.0, 0.01);
        row->panSlider.setValue (0.0, juce::dontSendNotification);
        row->panSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        row->panSlider.setTooltip (juce::String::fromUTF8 ("声像"));
        const int channel = track.channel;
        row->muteButton.onClick = [this, channel, &rowRef = *row]
        {
            engine.getArrangement().setTrackMuted (channel, rowRef.muteButton.getToggleState());
        };
        row->volumeSlider.onValueChange = [this, channel, &rowRef = *row]
        {
            engine.getArrangement().setTrackVolume (channel, (float) rowRef.volumeSlider.getValue());
        };
        row->panSlider.onValueChange = [this, channel, &rowRef = *row]
        {
            engine.getArrangement().setTrackPan (channel, (float) rowRef.panSlider.getValue());
        };
        mixerContent.addAndMakeVisible (row->nameLabel);
        mixerContent.addAndMakeVisible (row->muteButton);
        mixerContent.addAndMakeVisible (row->volumeSlider);
        mixerContent.addAndMakeVisible (row->panSlider);
        mixerRows.push_back (std::move (row));
    }
    layoutPanels();
}

void MainComponent::selectBuiltinInstrument (int comboIndex)
{
    const int builtinCount = (int) BuiltinSynth::instruments().size();
    if (comboIndex >= builtinCount + 1)
    {
        if (! engine.slotHasPlugin (HostEngine::instrumentSlot))
            setStatus (juce::String::fromUTF8 ("在左侧「VST3 插件」页双击一个乐器插件即可加载；内置 189 件乐器照常可用。"));
        syncBuiltinBox();
        return;
    }

    closeEditor (HostEngine::instrumentSlot);
    const int index = comboIndex >= builtinCount ? -1 : comboIndex;
    const auto error = engine.setBuiltinInstrument (index);
    if (error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                juce::String::fromUTF8 ("内置音色不可用"), error);
    }
    else if (index >= 0)
    {
        const auto& inst = BuiltinSynth::instruments()[(size_t) index];
        setStatus (juce::String::fromUTF8 ("内置乐器：") + inst.name
                   + juce::String::fromUTF8 ("（") + inst.category
                   + juce::String::fromUTF8 (" · ") + inst.englishName
                   + juce::String::fromUTF8 ("），直接弹键盘出声。"));
    }
    else
    {
        setStatus (juce::String::fromUTF8 ("已切换为音频输入直通（人声过效果链录音）。"));
    }
    refreshSlotRows();
    syncBuiltinBox();
    instrumentListBox.repaint();
}

void MainComponent::syncBuiltinBox()
{
    if (engine.isBuiltinActive() && engine.getBuiltinInstrument() >= 0
        && engine.getBuiltinInstrument() < (int) BuiltinSynth::instruments().size())
    {
        const auto& inst = BuiltinSynth::instruments()[(size_t) engine.getBuiltinInstrument()];
        currentInstrumentLabel.setText (juce::String::fromUTF8 ("♪ ") + inst.name
                                        + juce::String::fromUTF8 (" · ") + inst.category,
                                        juce::dontSendNotification);
    }
    else if (engine.slotHasPlugin (HostEngine::instrumentSlot))
        currentInstrumentLabel.setText (juce::String::fromUTF8 ("♪ VST3 乐器"), juce::dontSendNotification);
    else
        currentInstrumentLabel.setText (juce::String::fromUTF8 ("♪ 音频输入直通"), juce::dontSendNotification);
}

//==============================================================================
// 乐器浏览器（189 件全放开：分类 + 搜索 + 收藏 + 单击试听）
int MainComponent::InstrumentListModel::getNumRows()
{
    return (int) owner.filteredInstruments.size();
}

void MainComponent::InstrumentListModel::paintListBoxItem (int row, juce::Graphics& g,
                                                           int width, int height, bool selected)
{
    if (row < 0 || row >= (int) owner.filteredInstruments.size())
        return;
    const int index = owner.filteredInstruments[(size_t) row];
    const auto& inst = BuiltinSynth::instruments()[(size_t) index];
    const bool current = owner.engine.isBuiltinActive()
                         && owner.engine.getBuiltinInstrument() == index;

    sonahost::theme::drawListBoxRowBackground (g, { 0, 0, width, height }, selected, row % 2 == 0);
    g.setColour (sonahost::theme::trackColour (index));
    g.fillRoundedRectangle (8.0f, (float) height * 0.5f - 5.0f, 10.0f, 10.0f, 3.0f);

    g.setColour (current ? sonahost::theme::accentBright : sonahost::theme::textPrimary);
    g.setFont (juce::FontOptions (14.0f, current ? juce::Font::bold : juce::Font::plain));
    g.drawText (inst.name, 26, 1, width - 70, height / 2, juce::Justification::bottomLeft);
    g.setColour (sonahost::theme::textMuted);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (inst.category + juce::String::fromUTF8 (" · ") + inst.englishName,
                26, height / 2, width - 70, height / 2, juce::Justification::topLeft);

    const bool fav = owner.isFavourite (index);
    g.setColour (fav ? sonahost::theme::warning : sonahost::theme::textDisabled);
    g.setFont (juce::FontOptions (16.0f));
    g.drawText (juce::String::fromUTF8 (fav ? "★" : "☆"),
                width - 38, 0, 32, height, juce::Justification::centred);
}

void MainComponent::InstrumentListModel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= (int) owner.filteredInstruments.size())
        return;
    const int index = owner.filteredInstruments[(size_t) row];
    if (e.x > owner.instrumentListBox.getWidth() - 44)
    {
        owner.toggleFavourite (index);
        return;
    }
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem (1, owner.isFavourite (index)
                             ? juce::String::fromUTF8 ("取消收藏")
                             : juce::String::fromUTF8 ("收藏"));
        menu.addItem (2, juce::String::fromUTF8 ("试听"));
        menu.addItem (3, juce::String::fromUTF8 ("设为当前乐器"));
        menu.showMenuAsync (juce::PopupMenu::Options(),
                            [this, index] (int result)
                            {
                                if (result == 1) owner.toggleFavourite (index);
                                else if (result == 2)
                                {
                                    owner.selectBuiltinInstrument (index);
                                    owner.auditionNote (60, 0.85f);
                                }
                                else if (result == 3)
                                    owner.selectBuiltinInstrument (index);
                            });
        return;
    }
    owner.selectInstrumentRow (row, true);
}

void MainComponent::InstrumentListModel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    owner.selectInstrumentRow (row, true);
}

void MainComponent::InstrumentListModel::returnKeyPressed (int row)
{
    owner.selectInstrumentRow (row, true);
}

void MainComponent::InstrumentListModel::backgroundClicked (const juce::MouseEvent&) {}

void MainComponent::rebuildInstrumentBrowser()
{
    categoryBox.clear (juce::dontSendNotification);
    categoryBox.addItem (juce::String::fromUTF8 ("全部分类"), 1);
    juce::StringArray cats;
    for (const auto& inst : BuiltinSynth::instruments())
        cats.addIfNotAlreadyThere (inst.category);
    for (int i = 0; i < cats.size(); ++i)
        categoryBox.addItem (cats[i], i + 2);
    categoryBox.setSelectedItemIndex (0, juce::dontSendNotification);
    refreshInstrumentFilter();
}

void MainComponent::refreshInstrumentFilter()
{
    const auto query = instrumentSearch.getText().trim().toLowerCase();
    const int catIndex = categoryBox.getSelectedItemIndex();
    const auto cat = catIndex > 0 ? categoryBox.getItemText (catIndex) : juce::String();
    const bool favOnly = favouritesOnlyButton.getToggleState();

    filteredInstruments.clear();
    const auto& all = BuiltinSynth::instruments();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& inst = all[(size_t) i];
        if (cat.isNotEmpty() && inst.category != cat)
            continue;
        if (favOnly && ! isFavourite (i))
            continue;
        if (query.isNotEmpty()
            && ! inst.name.toLowerCase().contains (query)
            && ! inst.englishName.toLowerCase().contains (query)
            && ! inst.category.toLowerCase().contains (query))
            continue;
        filteredInstruments.push_back (i);
    }
    instrumentCountLabel.setText (juce::String ((int) filteredInstruments.size())
                                      + juce::String::fromUTF8 (" / ")
                                      + juce::String ((int) all.size())
                                      + juce::String::fromUTF8 (" 件乐器 · 单击试听选用 · 点星收藏"),
                                  juce::dontSendNotification);
    instrumentListBox.updateContent();
    instrumentListBox.repaint();
}

void MainComponent::selectInstrumentRow (int row, bool audition)
{
    if (row < 0 || row >= (int) filteredInstruments.size())
        return;
    const int index = filteredInstruments[(size_t) row];
    selectBuiltinInstrument (index);
    if (audition)
    {
        const auto& inst = BuiltinSynth::instruments()[(size_t) index];
        auditionNote (inst.isDrums ? 38 : 60, 0.85f);
        if (! inst.isDrums)
            juce::Timer::callAfterDelay (180, [this] { auditionNote (64, 0.7f); });
    }
}

bool MainComponent::isFavourite (int instrumentIndex) const
{
    if (instrumentIndex < 0 || instrumentIndex >= (int) BuiltinSynth::instruments().size())
        return false;
    const auto& inst = BuiltinSynth::instruments()[(size_t) instrumentIndex];
    return favourites.count ({ inst.bank, inst.preset }) > 0;
}

void MainComponent::toggleFavourite (int instrumentIndex)
{
    if (instrumentIndex < 0 || instrumentIndex >= (int) BuiltinSynth::instruments().size())
        return;
    const auto& inst = BuiltinSynth::instruments()[(size_t) instrumentIndex];
    const auto key = std::make_pair (inst.bank, inst.preset);
    if (favourites.count (key))
        favourites.erase (key);
    else
        favourites.insert (key);
    saveFavourites();
    if (favouritesOnlyButton.getToggleState())
        refreshInstrumentFilter();
    else
        instrumentListBox.repaint();
}

void MainComponent::loadFavourites()
{
    favourites.clear();
    const auto file = sonahost::getConfigDirectory().getChildFile ("favourite-instruments.txt");
    for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
    {
        const auto parts = juce::StringArray::fromTokens (line.trim(), ":", "");
        if (parts.size() == 2)
            favourites.insert ({ parts[0].getIntValue(), parts[1].getIntValue() });
    }
}

void MainComponent::saveFavourites()
{
    juce::String text;
    for (const auto& [bank, preset] : favourites)
        text += juce::String (bank) + ":" + juce::String (preset) + "\n";
    sonahost::getConfigDirectory().getChildFile ("favourite-instruments.txt")
        .replaceWithText (text);
}

void MainComponent::auditionNote (int pitch, float velocity)
{
    if (auditionPitch >= 0)
        keyboardState.noteOff (1, auditionPitch, 0.0f);
    auditionPitch = pitch;
    auditionOffTimeMs = juce::Time::getMillisecondCounterHiRes() + 650.0;
    keyboardState.noteOn (1, pitch, velocity);
}

//==============================================================================
// 钢琴卷帘播放与导出
void MainComponent::toggleRollPlayback()
{
    if (rollPlaying.load())
    {
        rollPlaying.store (false);
        rollPlayButton.setButtonText (juce::String::fromUTF8 ("▶ 循环播放"));
        pianoRoll.setPlayheadBeat (-1.0);
        // 停掉可能挂着的音
        for (int n = 0; n < 128; ++n)
            keyboardState.noteOff (1, n, 0.0f);
        return;
    }
    if (pianoRoll.getNotes().empty())
    {
        setStatus (juce::String::fromUTF8 ("卷帘里还没有音符，点空白处添加，或点「示例旋律」。"));
        return;
    }
    engine.stopArrangement();
    if (! engine.isBuiltinActive())
        selectBuiltinInstrument (0);
    rollBeat.store (0.0);
    rollPlaying.store (true);
    rollPlayButton.setButtonText (juce::String::fromUTF8 ("■ 停止"));
    setCentreTab (1);
}

void MainComponent::loadRollDemo()
{
    // 原创示例：Am–F–C–G 琶音 + 主音（非任何现有歌曲旋律）
    std::vector<PianoRoll::Note> notes;
    const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
    const int melody[8] = { 76, 72, 74, 76, 77, 76, 74, 72 };
    for (int bar = 0; bar < 4; ++bar)
    {
        for (int i = 0; i < 8; ++i)
            notes.push_back ({ chords[bar][i % 3] + (i >= 6 ? 12 : 0),
                               bar * 4.0 + i * 0.5, 0.45, 0.55f });
        notes.push_back ({ chords[bar][0] - 12, bar * 4.0, 3.8, 0.7f });
        notes.push_back ({ melody[bar * 2], bar * 4.0, 1.8, 0.85f });
        notes.push_back ({ melody[bar * 2 + 1], bar * 4.0 + 2.0, 1.8, 0.8f });
    }
    pianoRoll.setNotes (notes);
}

void MainComponent::exportRollMidi()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        juce::String::fromUTF8 ("导出卷帘 MIDI"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory)
            .getChildFile ("Sonahost").getChildFile (juce::String::fromUTF8 ("卷帘旋律.mid")),
        "*.mid");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (file == juce::File {})
                                      return;
                                  int program = 0;
                                  bool drums = false;
                                  if (engine.isBuiltinActive() && engine.getBuiltinInstrument() >= 0)
                                  {
                                      const auto& inst = BuiltinSynth::instruments()
                                          [(size_t) engine.getBuiltinInstrument()];
                                      program = inst.preset;
                                      drums = inst.isDrums;
                                  }
                                  const bool ok = pianoRoll.exportToMidiFile (
                                      file.withFileExtension ("mid"), program, drums, engine.getBpm());
                                  setStatus (ok ? juce::String::fromUTF8 ("MIDI 已导出：") + file.getFullPathName()
                                                : juce::String::fromUTF8 ("MIDI 导出失败"));
                              });
}

void MainComponent::exportRollWav()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        juce::String::fromUTF8 ("导出卷帘 WAV"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory)
            .getChildFile ("Sonahost").getChildFile (juce::String::fromUTF8 ("卷帘旋律.wav")),
        "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (file == juce::File {})
                                      return;
                                  const auto target = file.withFileExtension ("wav");
                                  // 离线渲染一轮循环 + 尾音（独立合成器实例，不打扰实时播放）
                                  BuiltinSynth synth;
                                  const auto error = synth.loadSoundbank();
                                  if (error.isNotEmpty())
                                  {
                                      setStatus (error);
                                      return;
                                  }
                                  const double sr = 48000.0;
                                  synth.prepare (sr, 512);
                                  synth.setInstrument (engine.isBuiltinActive()
                                                           ? juce::jmax (0, engine.getBuiltinInstrument()) : 0);
                                  const double bpm = engine.getBpm();
                                  const double totalBeats = pianoRoll.getLoopBeats();
                                  const int totalSamples = (int) ((totalBeats * 60.0 / bpm + 2.0) * sr);
                                  juce::AudioBuffer<float> buffer (2, totalSamples);
                                  buffer.clear();
                                  const double beatsPerSample = bpm / 60.0 / sr;
                                  for (int pos = 0; pos < totalSamples; pos += 512)
                                  {
                                      const int chunk = juce::jmin (512, totalSamples - pos);
                                      juce::AudioBuffer<float> block (buffer.getArrayOfWritePointers(), 2, pos, chunk);
                                      auto midi = pianoRoll.renderBlock (pos * beatsPerSample,
                                                                         beatsPerSample, chunk);
                                      // 只渲染第一轮：超过循环长度后不再触发新音
                                      if (pos * beatsPerSample >= totalBeats)
                                          midi.clear();
                                      synth.process (block, midi, false);
                                  }
                                  target.getParentDirectory().createDirectory();
                                  target.deleteFile();
                                  std::unique_ptr<juce::OutputStream> stream =
                                      std::make_unique<juce::FileOutputStream> (target);
                                  juce::WavAudioFormat wav;
                                  auto writer = wav.createWriterFor (
                                      stream, juce::AudioFormatWriterOptions {}
                                                  .withSampleRate (sr)
                                                  .withNumChannels (2)
                                                  .withBitsPerSample (24));
                                  if (writer == nullptr)
                                  {
                                      setStatus (juce::String::fromUTF8 ("WAV 导出失败"));
                                      return;
                                  }
                                  writer->writeFromAudioSampleBuffer (buffer, 0, totalSamples);
                                  writer.reset();
                                  setStatus (juce::String::fromUTF8 ("WAV 已导出：") + target.getFullPathName());
                              });
}

//==============================================================================
// 人声修音
void MainComponent::chooseVocalFile()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        juce::String::fromUTF8 ("选择人声音频"),
        juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.wav;*.flac;*.mp3;*.aiff");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (! file.existsAsFile())
                                      return;
                                  vocalInputFile = file;
                                  vocalFileLabel.setText (file.getFileName(), juce::dontSendNotification);
                              });
}

void MainComponent::processVocalTune()
{
    if (! vocalInputFile.existsAsFile())
    {
        setStatus (juce::String::fromUTF8 ("先点「选择人声 WAV…」选一段单人声干声。"));
        return;
    }
    fileChooser = std::make_unique<juce::FileChooser> (
        juce::String::fromUTF8 ("修音结果另存为"),
        vocalInputFile.getParentDirectory()
            .getChildFile (vocalInputFile.getFileNameWithoutExtension()
                           + juce::String::fromUTF8 ("-修音.wav")),
        "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto output = chooser.getResult();
                                  if (output == juce::File {})
                                      return;
                                  const auto input = vocalInputFile;
                                  const auto target = output.withFileExtension ("wav");
                                  const int key = vocalKeyBox.getSelectedItemIndex();
                                  const bool minor = vocalScaleBox.getSelectedItemIndex() == 1;
                                  const float strength = (float) vocalStrengthSlider.getValue();
                                  vocalResultLabel.setText (juce::String::fromUTF8 ("修音处理中…"),
                                                            juce::dontSendNotification);
                                  std::thread ([this, input, target, key, minor, strength]
                                  {
                                      const auto result = VocalTune::processFile (
                                          input, target, key, minor, strength);
                                      juce::MessageManager::callAsync ([this, result, target]
                                      {
                                          if (! result.ok)
                                          {
                                              vocalResultLabel.setText (
                                                  juce::String::fromUTF8 ("修音失败：") + result.error,
                                                  juce::dontSendNotification);
                                              return;
                                          }
                                          vocalResultLabel.setText (
                                              juce::String::fromUTF8 ("修音完成：中位偏差 ")
                                              + juce::String (result.medianDeviationCentsBefore, 0)
                                              + juce::String::fromUTF8 (" → ")
                                              + juce::String (result.medianDeviationCentsAfter, 0)
                                              + juce::String::fromUTF8 (" 音分 · 有声帧 ")
                                              + juce::String (result.voicedFrames)
                                              + juce::String::fromUTF8 (" · 已保存 ")
                                              + target.getFullPathName(),
                                              juce::dontSendNotification);
                                      });
                                  }).detach();
                              });
}

//==============================================================================
void MainComponent::saveProject (const juce::File& file)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "Sonahost");
    root->setProperty ("version", 2);
    root->setProperty ("bpm", engine.getBpm());
    root->setProperty ("masterGain", (double) engine.getMasterGain());
    root->setProperty ("builtinInstrument",
                       engine.isBuiltinActive() ? engine.getBuiltinInstrument() : -1);
    if (engine.isBuiltinActive() && engine.getBuiltinInstrument() >= 0
        && engine.getBuiltinInstrument() < (int) BuiltinSynth::instruments().size())
    {
        const auto& inst = BuiltinSynth::instruments()[(size_t) engine.getBuiltinInstrument()];
        root->setProperty ("builtinBank", inst.bank);
        root->setProperty ("builtinPreset", inst.preset);
    }
    {
        juce::Array<juce::var> notesArray;
        for (const auto& note : pianoRoll.getNotes())
        {
            auto* noteObj = new juce::DynamicObject();
            noteObj->setProperty ("pitch", note.pitch);
            noteObj->setProperty ("start", note.startBeat);
            noteObj->setProperty ("length", note.lengthBeats);
            noteObj->setProperty ("velocity", (double) note.velocity);
            notesArray.add (juce::var (noteObj));
        }
        root->setProperty ("pianoNotes", notesArray);
        root->setProperty ("pianoLoopBeats", pianoRoll.getLoopBeats());
    }

    juce::Array<juce::var> slotsArray;
    for (int i = 0; i < HostEngine::totalSlots; ++i)
    {
        if (! engine.slotHasPlugin (i))
        {
            slotsArray.add (juce::var());
            continue;
        }

        auto* slotObj = new juce::DynamicObject();
        const auto desc = engine.getSlotDescription (i);
        if (auto xml = desc.createXml())
            slotObj->setProperty ("descriptionXml", xml->toString());

        juce::MemoryBlock state;
        if (auto* plugin = engine.getPlugin (i))
            plugin->getStateInformation (state);
        slotObj->setProperty ("stateBase64", state.toBase64Encoding());
        slotObj->setProperty ("bypassed", engine.isBypassed (i));
        slotsArray.add (juce::var (slotObj));
    }
    root->setProperty ("slots", slotsArray);

    if (file.replaceWithText (juce::JSON::toString (juce::var (root), true)))
        setStatus (juce::String::fromUTF8 ("工程已保存：") + file.getFullPathName());
    else
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                juce::String::fromUTF8 ("保存失败"), juce::String::fromUTF8 ("无法写入文件：") + file.getFullPathName());
}

void MainComponent::loadProject (const juce::File& file)
{
    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    auto* root = parsed.getDynamicObject();
    if (root == nullptr || root->getProperty ("app").toString() != "Sonahost")
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                juce::String::fromUTF8 ("打开失败"), juce::String::fromUTF8 ("这不是声宿工程文件。"));
        return;
    }

    engine.setBpm ((double) root->getProperty ("bpm"));
    bpmSlider.setValue (engine.getBpm(), juce::dontSendNotification);
    engine.setMasterGain ((float) (double) root->getProperty ("masterGain"));
    masterSlider.setValue (engine.getMasterGain(), juce::dontSendNotification);

    juce::StringArray missing;
    const auto slotsArray = root->getProperty ("slots").getArray();

    for (int i = 0; i < HostEngine::totalSlots; ++i)
    {
        closeEditor (i);
        auto old = engine.clearPlugin (i);
        old.reset();

        if (slotsArray == nullptr || i >= slotsArray->size())
            continue;

        auto* slotObj = (*slotsArray)[i].getDynamicObject();
        if (slotObj == nullptr)
            continue;

        juce::PluginDescription desc;
        const auto xmlText = slotObj->getProperty ("descriptionXml").toString();
        bool descOk = false;
        if (auto xml = juce::XmlDocument::parse (xmlText))
            descOk = desc.loadFromXml (*xml);

        if (! descOk)
        {
            missing.add (juce::String::fromUTF8 ("槽位 ") + juce::String (i) + juce::String::fromUTF8 ("（工程数据损坏）"));
            continue;
        }

        const juce::File pluginFile (desc.fileOrIdentifier);
        if (! pluginFile.exists() && ! pluginFile.isDirectory())
        {
            missing.add (desc.name + juce::String::fromUTF8 ("（文件不存在：") + desc.fileOrIdentifier + juce::String::fromUTF8 ("）"));
            continue;
        }

        juce::MemoryBlock state;
        state.fromBase64Encoding (slotObj->getProperty ("stateBase64").toString());
        loadPluginIntoSlot (i, desc, &state);
        engine.setBypassed (i, (bool) slotObj->getProperty ("bypassed"));
    }

    // 恢复内置音色：v2 用 bank/preset 精确找回；v1 旧工程下标是精选 28 件映射
    if (! engine.slotHasPlugin (HostEngine::instrumentSlot))
    {
        if (root->hasProperty ("builtinBank") && root->hasProperty ("builtinPreset"))
        {
            const int idx = engine.getBuiltinSynth().findInstrumentIndex (
                (int) root->getProperty ("builtinBank"),
                (int) root->getProperty ("builtinPreset"));
            engine.setBuiltinInstrument (idx >= 0 ? idx : 0);
        }
        else if (root->hasProperty ("builtinInstrument"))
        {
            const int oldIndex = (int) root->getProperty ("builtinInstrument");
            const auto& legacy = BuiltinSynth::legacyCurated();
            if (oldIndex >= 0 && oldIndex < (int) legacy.size())
            {
                const int idx = engine.getBuiltinSynth().findInstrumentIndex (
                    legacy[(size_t) oldIndex].first, legacy[(size_t) oldIndex].second);
                engine.setBuiltinInstrument (idx >= 0 ? idx : 0);
            }
            else
                engine.setBuiltinInstrument (-1);
        }
    }
    if (auto* notesArray = root->getProperty ("pianoNotes").getArray())
    {
        std::vector<PianoRoll::Note> notes;
        for (const auto& item : *notesArray)
            if (auto* noteObj = item.getDynamicObject())
                notes.push_back ({ (int) noteObj->getProperty ("pitch"),
                                   (double) noteObj->getProperty ("start"),
                                   (double) noteObj->getProperty ("length"),
                                   (float) (double) noteObj->getProperty ("velocity") });
        if (root->hasProperty ("pianoLoopBeats"))
            pianoRoll.setLoopBeats ((double) root->getProperty ("pianoLoopBeats"));
        pianoRoll.setNotes (notes);
    }

    refreshSlotRows();
    syncBuiltinBox();

    if (missing.isEmpty())
    {
        setStatus (juce::String::fromUTF8 ("工程已打开：") + file.getFileName());
    }
    else
    {
        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("有插件缺失"),
            juce::String::fromUTF8 ("以下插件没能恢复，其余部分已打开：\n\n") + missing.joinIntoString ("\n"));
        setStatus (juce::String::fromUTF8 ("工程已打开，但有 ") + juce::String (missing.size()) + juce::String::fromUTF8 (" 个插件缺失"));
    }
}

//==============================================================================
void MainComponent::toggleRecording()
{
    if (engine.isRecording())
    {
        engine.stopRecording();
        recordButton.setButtonText (juce::String::fromUTF8 ("● 录音"));
        setStatus (juce::String::fromUTF8 ("录音已停止并保存"));
        return;
    }

    const auto musicDir = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                              .getChildFile ("Sonahost");
    const auto fileName = juce::String::fromUTF8 ("录音-") + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav";
    const auto file = musicDir.getChildFile (fileName);

    const auto error = engine.startRecording (file);
    if (error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("录音失败"), error);
        return;
    }

    recordButton.setButtonText (juce::String::fromUTF8 ("■ 停止"));
    setStatus (juce::String::fromUTF8 ("正在录音 → ") + file.getFullPathName());
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (
        deviceManager, 0, 2, 0, 2, true, false, true, false);
    selector->setSize (520, 420);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector);
    options.dialogTitle = juce::String::fromUTF8 ("音频设置");
    options.dialogBackgroundColour = juce::Colour (0xff1c1f26);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}
