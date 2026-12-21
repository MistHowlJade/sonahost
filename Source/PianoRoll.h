#pragma once

#include <JuceHeader.h>

// 钢琴卷帘编辑器：4 小节循环（默认 16 拍，可改 loopBeats）、
// 音高范围 MIDI 36–96（C2–C7），左侧钢琴键列、顶部小节/拍标尺。
//
// 交互：
//   左键空白处添加音符（吸附 0.25 拍，默认长 1 拍，按住拖动可拉长）
//   拖动音符移动（吸附 0.25 拍，纵向改音高并试听）
//   拖音符右边缘改长度；右键删除音符；单击选中（高亮）
//   Delete / Backspace 删除选中；Ctrl+Z 撤销、Ctrl+Y / Ctrl+Shift+Z 重做
//   双击音符试听（onAudition）；滚轮纵向滚动，Ctrl+滚轮缩放行高
//
// 线程约定：编辑与绘制在消息线程；renderBlock 可在音频线程调用，
// 内部用 try-lock 读音符快照，拿不到锁时返回空 buffer（该块无音，
// 不阻塞音频线程）。onChanged / onAudition 均在消息线程回调。
class PianoRoll final : public juce::Component,
                        public juce::TooltipClient
{
public:
    struct Note
    {
        int pitch = 60;            // MIDI 音高 36–96
        double startBeat = 0.0;    // 起始拍（相对循环起点）
        double lengthBeats = 1.0;  // 长度（拍）
        float velocity = 0.8f;     // 力度 0–1
    };

    // 播放用音符，字段与 Note 相同（renderBlock 内部使用同一数据）。
    struct PlaybackNote
    {
        int pitch = 60;
        double startBeat = 0.0;
        double lengthBeats = 1.0;
        float velocity = 0.8f;
    };

    static constexpr int minPitch = 36;
    static constexpr int maxPitch = 96;
    static constexpr double snapBeats = 0.25;

    PianoRoll();
    ~PianoRoll() override = default;

    // 双击/添加/移动改音高时试听（pitch, velocity）
    std::function<void (int pitch, float velocity)> onAudition;
    // 音符集合被用户编辑改变后回调（setNotes 等程序化设置不触发）
    std::function<void()> onChanged;

    // 程序化设置音符（会做范围钳制、清空选中与撤销历史，不触发 onChanged）
    void setNotes (const std::vector<Note>& newNotes);
    std::vector<Note> getNotes() const;
    void clear(); // 用户操作语义：可撤销，触发 onChanged

    // 循环长度（拍），默认 16（4 小节）。钳制到 [1, 256]。
    void setLoopBeats (double beats);
    double getLoopBeats() const { return loopBeats; }

    // 播放头位置（拍，相对循环起点）；-1 或负数隐藏。
    void setPlayheadBeat (double beat);

    void undo();
    void redo();
    bool canUndo() const;
    bool canRedo() const;

    // 写标准 MIDI 文件：480 ticks/拍，轨道 0 含 tempo 与 4/4 拍号，
    // 轨道 1 含 program change（isDrums 时走通道 10 且不写 program）
    // 与全部音符。成功返回 true。
    bool exportToMidiFile (const juce::File& file, int program, bool isDrums, double bpm) const;

    // 播放渲染：把落在 [startBeat, startBeat + beatsPerSample*numSamples)
    // 区间内的 note on/off 生成 MidiBuffer（通道 1）。
    //
    // 跨循环边界由本函数内部处理：startBeat 可以是任意 >= 0 的绝对拍数，
    // 区间可以跨越一个或多个循环边界，音符按 loopBeats 周期重复触发；
    // 在区间开始前已发声、区间内结束的音符也会补出 note off。
    // 音符长度超过循环剩余部分时，note off 落在下一轮的对应位置。
    juce::MidiBuffer renderBlock (double startBeat, double beatsPerSample, int numSamples) const;

    // Component
    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed (const juce::KeyPress& key) override;
    juce::String getTooltip() override;

private:
    enum class DragMode { none, move, resize, create };

    juce::Rectangle<int> gridBounds() const;
    double xToBeat (int x) const;
    float beatToX (double beat) const;
    int yToPitch (int y) const;
    float pitchToY (int pitch) const; // 该音高行的顶部 y
    juce::Rectangle<float> noteRect (const Note& note) const;
    int noteIndexAt (juce::Point<int> pos, bool* onRightEdge = nullptr) const;

    static Note sanitise (Note note, double loop);
    static double snap (double beat);
    void pushUndoSnapshot (const std::vector<Note>& before);
    void notifyChanged();
    void clampScroll();

    mutable juce::CriticalSection notesLock;
    std::vector<Note> notes;
    std::vector<std::vector<Note>> undoStack;
    std::vector<std::vector<Note>> redoStack;
    int selectedIndex = -1;

    double loopBeats = 16.0;
    double playheadBeat = -1.0;

    float rowHeight = 14.0f;
    float scrollY = 0.0f;      // 纵向滚动像素
    bool scrollInitialised = false;

    DragMode dragMode = DragMode::none;
    int dragIndex = -1;
    double dragGrabOffsetBeats = 0.0; // 抓取点距音符起点的拍数
    int dragGrabPitchOffset = 0;
    std::vector<Note> dragStartNotes; // 拖动开始时的快照（松手时入撤销栈）
    int lastAuditionPitch = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};
