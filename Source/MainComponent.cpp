#include "MainComponent.h"
#include "PluginPaths.h"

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
    setupLookAndFeel();
    juce::addDefaultFormatsToManager (formatManager);
    loadPluginListCache();

    titleLabel.setText (juce::String::fromUTF8 ("声宿 Sonahost"), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (titleLabel);

    for (auto* button : { &scanButton, &scanFolderButton, &audioSettingsButton,
                          &saveProjectButton, &loadProjectButton, &recordButton })
        addAndMakeVisible (button);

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

    builtinLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (builtinLabel);
    addAndMakeVisible (builtinBox);
    for (int i = 0; i < (int) BuiltinSynth::instruments().size(); ++i)
        builtinBox.addItem (juce::String::fromUTF8 (BuiltinSynth::instruments()[(size_t) i].nameUtf8), i + 1);
    builtinBox.addItem (juce::String::fromUTF8 ("无（音频输入直通）"), 100);
    builtinBox.addItem (juce::String::fromUTF8 ("VST3 乐器（双击列表加载）"), 101);
    builtinBox.setSelectedItemIndex (0, juce::dontSendNotification);
    builtinBox.onChange = [this] { selectBuiltinInstrument (builtinBox.getSelectedItemIndex()); };

    midiLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (midiLabel);
    addAndMakeVisible (midiDeviceBox);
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
    addAndMakeVisible (pluginListTitle);
    pluginListBox.setRowHeight (34);
    addAndMakeVisible (pluginListBox);

    chainTitle.setText (juce::String::fromUTF8 ("乐器与效果链（内置音色开箱即用，VST3 为扩展）"), juce::dontSendNotification);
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
    addAndMakeVisible (arrangementTitle);
    for (auto* button : { &importMidiButton, &playButton, &stopButton, &exportButton })
        addAndMakeVisible (button);
    addAndMakeVisible (loopButton);
    addAndMakeVisible (progressSlider);
    addAndMakeVisible (timeLabel);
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
    addAndMakeVisible (mixerViewport);

    keyboard.setAvailableRange (36, 96);
    keyboard.setKeyWidth (22.0f);
    addAndMakeVisible (keyboard);

    // 音频设备：无设备时不崩溃，引擎以离线参数待命
    engine.prepare (48000.0, 512);
    const auto builtinError = engine.setBuiltinInstrument (0); // 默认内置钢琴，开箱出声
    const auto audioError = deviceManager.initialise (2, 2, nullptr, true);
    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ("", this);

    refreshMidiDevices();
    refreshPluginList();
    refreshSlotRows();

    if (builtinError.isNotEmpty())
        setStatus (builtinError + juce::String::fromUTF8 ("。VST3 插件仍可正常使用。"));
    else if (audioError.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        setStatus (juce::String::fromUTF8 ("内置钢琴已就绪（未检测到音频设备，点「音频设置」选择后即可弹）。不用装任何插件就能演奏，VST3 是扩展。"));
    else
        setStatus (juce::String::fromUTF8 ("内置钢琴已就绪，直接弹键盘或电脑键盘（A-K）出声。顶部可换弦乐/Pad/超锯齿/贝斯/竖琴/鼓组，VST3 插件是扩展。"));

    setWantsKeyboardFocus (true);
    setSize (1280, 900);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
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

void MainComponent::setupLookAndFeel()
{
    auto& lf = getLookAndFeel();
    lf.setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff14171d));
    lf.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff262b36));
    lf.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe6eaf2));
    lf.setColour (juce::Label::textColourId, juce::Colour (0xffe6eaf2));
    lf.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff1a1e27));
    lf.setColour (juce::ListBox::outlineColourId, juce::Colour (0xff2c323f));
    lf.setColour (juce::Slider::thumbColourId, juce::Colour (0xff4da3ff));
    lf.setColour (juce::Slider::trackColourId, juce::Colour (0xff33506e));
    lf.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff262b36));
    lf.setColour (juce::ComboBox::textColourId, juce::Colour (0xffe6eaf2));
    lf.setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff20242e));
    lf.setColour (juce::PopupMenu::textColourId, juce::Colour (0xffe6eaf2));
    lf.setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff33506e));
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff14171d));

    // 主电平表（顶部右侧）
    auto meterArea = getLocalBounds().removeFromTop (54).removeFromRight (180).reduced (12, 18);
    g.setColour (juce::Colour (0xff262b36));
    g.fillRoundedRectangle (meterArea.toFloat(), 3.0f);
    const float level = juce::jlimit (0.0f, 1.0f, displayedPeak);
    auto filled = meterArea.withWidth ((int) ((float) meterArea.getWidth() * level));
    g.setColour (level > 0.9f ? juce::Colour (0xffff5a5a) : juce::Colour (0xff39d98a));
    g.fillRoundedRectangle (filled.toFloat(), 3.0f);
}

void MainComponent::resized()
{
    auto area = getLocalBounds();

    auto topBar = area.removeFromTop (54).reduced (10, 8);
    titleLabel.setBounds (topBar.removeFromLeft (190));
    topBar.removeFromRight (180); // 电平表
    recordButton.setBounds (topBar.removeFromRight (92).reduced (2, 4));
    loadProjectButton.setBounds (topBar.removeFromRight (92).reduced (2, 4));
    saveProjectButton.setBounds (topBar.removeFromRight (92).reduced (2, 4));
    audioSettingsButton.setBounds (topBar.removeFromRight (92).reduced (2, 4));
    scanFolderButton.setBounds (topBar.removeFromRight (112).reduced (2, 4));
    scanButton.setBounds (topBar.removeFromRight (122).reduced (2, 4));

    auto secondBar = area.removeFromTop (40).reduced (10, 6);
    bpmLabel.setBounds (secondBar.removeFromLeft (42));
    bpmSlider.setBounds (secondBar.removeFromLeft (190));
    masterLabel.setBounds (secondBar.removeFromLeft (56));
    masterSlider.setBounds (secondBar.removeFromLeft (200));
    builtinLabel.setBounds (secondBar.removeFromLeft (76));
    builtinBox.setBounds (secondBar.removeFromLeft (196).reduced (0, 2));
    midiLabel.setBounds (secondBar.removeFromLeft (80));
    midiDeviceBox.setBounds (secondBar.removeFromLeft (200).reduced (0, 2));

    statusLabel.setBounds (area.removeFromBottom (30).reduced (10, 2));
    auto keyboardArea = area.removeFromBottom (130).reduced (10, 4);
    keyboard.setKeyWidth ((float) keyboardArea.getWidth() / 36.0f); // 36 个白键铺满宽度
    keyboard.setBounds (keyboardArea);

    auto left = area.removeFromLeft (350).reduced (10, 6);
    pluginListTitle.setBounds (left.removeFromTop (24));
    pluginListBox.setBounds (left);

    auto right = area.reduced (10, 6);
    chainTitle.setBounds (right.removeFromTop (24));
    for (auto& row : slotRows)
    {
        auto rowArea = right.removeFromTop (50).reduced (0, 3);
        row.titleLabel.setBounds (rowArea.removeFromLeft (64));
        row.removeButton.setBounds (rowArea.removeFromRight (64).reduced (2, 8));
        row.bypassButton.setBounds (rowArea.removeFromRight (72).reduced (2, 8));
        row.editorButton.setBounds (rowArea.removeFromRight (92).reduced (2, 8));
        row.loadButton.setBounds (rowArea.removeFromRight (72).reduced (2, 8));
        row.nameLabel.setBounds (rowArea.reduced (6, 0));
    }

    // 编曲区
    arrangementTitle.setBounds (right.removeFromTop (26));
    auto transport = right.removeFromTop (38).reduced (0, 4);
    importMidiButton.setBounds (transport.removeFromLeft (110).reduced (2, 2));
    playButton.setBounds (transport.removeFromLeft (84).reduced (2, 2));
    stopButton.setBounds (transport.removeFromLeft (84).reduced (2, 2));
    loopButton.setBounds (transport.removeFromLeft (70).reduced (2, 2));
    exportButton.setBounds (transport.removeFromLeft (130).reduced (2, 2));
    timeLabel.setBounds (transport.removeFromRight (110));
    progressSlider.setBounds (transport.reduced (6, 8));
    mixerViewport.setBounds (right.reduced (0, 4));
    const int rowHeight = 36;
    mixerContent.setSize (juce::jmax (100, mixerViewport.getWidth() - 14),
                          juce::jmax (rowHeight, (int) mixerRows.size() * rowHeight));
    for (size_t i = 0; i < mixerRows.size(); ++i)
    {
        auto& row = *mixerRows[i];
        auto rowArea = juce::Rectangle<int> (0, (int) i * rowHeight, mixerContent.getWidth(), rowHeight).reduced (4, 3);
        row.nameLabel.setBounds (rowArea.removeFromLeft (190));
        row.muteButton.setBounds (rowArea.removeFromLeft (76));
        row.panSlider.setBounds (rowArea.removeFromRight (150).reduced (4, 6));
        row.volumeSlider.setBounds (rowArea.reduced (4, 6));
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

    const float peak = engine.getPeakLevel();
    displayedPeak = juce::jmax (peak, displayedPeak * 0.82f);
    repaint (getLocalBounds().removeFromTop (54));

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
        juce::PopupMenu builtinMenu;
        for (int i = 0; i < builtinCount; ++i)
            builtinMenu.addItem (1000 + i,
                                 juce::String::fromUTF8 (BuiltinSynth::instruments()[(size_t) i].nameUtf8),
                                 true, engine.isBuiltinActive() && engine.getBuiltinInstrument() == i);
        menu.addSubMenu (juce::String::fromUTF8 ("内置音色（开箱即用）"), builtinMenu);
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
    resized();
}

void MainComponent::selectBuiltinInstrument (int comboIndex)
{
    const int builtinCount = (int) BuiltinSynth::instruments().size();
    if (comboIndex >= builtinCount + 1)
    {
        // 「VST3 乐器」只是指示项：没有已加载插件时提示从列表双击
        if (! engine.slotHasPlugin (HostEngine::instrumentSlot))
            setStatus (juce::String::fromUTF8 ("在左侧插件列表双击一个 VST3 乐器即可加载；没扫描到也没关系，内置音色照常可用。"));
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
    else
    {
        setStatus (index < 0
                       ? juce::String::fromUTF8 ("已切换为音频输入直通（人声过效果链录音）。")
                       : juce::String::fromUTF8 ("内置音色：")
                             + juce::String::fromUTF8 (BuiltinSynth::instruments()[(size_t) index].nameUtf8)
                             + juce::String::fromUTF8 ("，直接弹键盘出声。"));
    }
    refreshSlotRows();
    syncBuiltinBox();
}

void MainComponent::syncBuiltinBox()
{
    const int builtinCount = (int) BuiltinSynth::instruments().size();
    int index = builtinCount; // 无
    if (engine.isBuiltinActive() && engine.getBuiltinInstrument() >= 0)
        index = engine.getBuiltinInstrument();
    else if (engine.slotHasPlugin (HostEngine::instrumentSlot))
        index = builtinCount + 1; // VST3
    builtinBox.setSelectedItemIndex (index, juce::dontSendNotification);
}

//==============================================================================
void MainComponent::saveProject (const juce::File& file)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "Sonahost");
    root->setProperty ("version", 1);
    root->setProperty ("bpm", engine.getBpm());
    root->setProperty ("masterGain", (double) engine.getMasterGain());
    root->setProperty ("builtinInstrument",
                       engine.isBuiltinActive() ? engine.getBuiltinInstrument() : -1);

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

    // 恢复内置音色（工程里乐器槽有 VST3 时以插件为准）
    if (! engine.slotHasPlugin (HostEngine::instrumentSlot)
        && root->hasProperty ("builtinInstrument"))
    {
        const int builtinIndex = (int) root->getProperty ("builtinInstrument");
        if (builtinIndex >= 0)
            engine.setBuiltinInstrument (builtinIndex);
        else
            engine.setBuiltinInstrument (-1);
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
