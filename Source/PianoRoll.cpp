#include "PianoRoll.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr int keysWidth = 54;
constexpr int rulerHeight = 26;
constexpr int numRows = PianoRoll::maxPitch - PianoRoll::minPitch + 1;

const juce::Colour bgColour          { 0xff14171d };
const juce::Colour panelColour       { 0xff1b1f27 };
const juce::Colour rowWhiteColour    { 0xff171b23 };
const juce::Colour rowBlackColour    { 0xff10131a };
const juce::Colour gridLineColour    { 0xff262c38 };
const juce::Colour barLineColour     { 0xff3d465c };
const juce::Colour textColour        { 0xffaab3c5 };
const juce::Colour noteColour        { 0xff2f9fd8 };
const juce::Colour noteSelectedColour{ 0xffffb340 };
const juce::Colour playheadColour    { 0xffff5470 };

bool isBlackKey (int pitch)
{
    const int pc = ((pitch % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

juce::String pitchName (int pitch)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F",
                                   "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((pitch % 12) + 12) % 12])
         + juce::String (pitch / 12 - 1);
}

bool notesEqual (const std::vector<PianoRoll::Note>& a,
                 const std::vector<PianoRoll::Note>& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].pitch != b[i].pitch
            || std::abs (a[i].startBeat - b[i].startBeat) > 1.0e-9
            || std::abs (a[i].lengthBeats - b[i].lengthBeats) > 1.0e-9
            || std::abs (a[i].velocity - b[i].velocity) > 1.0e-6f)
            return false;
    return true;
}
} // namespace

PianoRoll::PianoRoll()
{
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (true);
}

juce::String PianoRoll::getTooltip()
{
    return juce::String::fromUTF8 (
        "左键添加/拖动音符，拖右边缘改长度，右键删除，双击试听；"
        "Delete 删除选中，Ctrl+Z 撤销，Ctrl+Y 重做；滚轮滚动，Ctrl+滚轮缩放");
}

//==============================================================================
// 数据

PianoRoll::Note PianoRoll::sanitise (Note note, double loop)
{
    note.pitch = juce::jlimit (minPitch, maxPitch, note.pitch);
    note.startBeat = juce::jlimit (0.0, juce::jmax (0.0, loop - snapBeats), note.startBeat);
    note.lengthBeats = juce::jlimit (snapBeats, juce::jmax (snapBeats, loop - note.startBeat),
                                     note.lengthBeats);
    note.velocity = juce::jlimit (0.05f, 1.0f, note.velocity);
    return note;
}

double PianoRoll::snap (double beat)
{
    return std::round (beat / snapBeats) * snapBeats;
}

void PianoRoll::setNotes (const std::vector<Note>& newNotes)
{
    {
        const juce::ScopedLock lock (notesLock);
        notes.clear();
        notes.reserve (newNotes.size());
        for (auto n : newNotes)
            notes.push_back (sanitise (n, loopBeats));
        selectedIndex = -1;
        undoStack.clear();
        redoStack.clear();
    }
    repaint();
}

std::vector<PianoRoll::Note> PianoRoll::getNotes() const
{
    const juce::ScopedLock lock (notesLock);
    return notes;
}

void PianoRoll::clear()
{
    bool changed = false;
    {
        const juce::ScopedLock lock (notesLock);
        if (! notes.empty())
        {
            undoStack.push_back (notes);
            redoStack.clear();
            notes.clear();
            selectedIndex = -1;
            changed = true;
        }
    }
    if (changed)
        notifyChanged();
}

void PianoRoll::setLoopBeats (double beats)
{
    {
        const juce::ScopedLock lock (notesLock);
        loopBeats = juce::jlimit (1.0, 256.0, beats);
        for (auto& n : notes)
            n = sanitise (n, loopBeats);
    }
    repaint();
}

void PianoRoll::setPlayheadBeat (double beat)
{
    if (std::abs (beat - playheadBeat) < 1.0e-4)
        return;
    playheadBeat = beat;
    repaint();
}

void PianoRoll::pushUndoSnapshot (const std::vector<Note>& before)
{
    // 调用方须已持有 notesLock
    undoStack.push_back (before);
    if (undoStack.size() > 200)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void PianoRoll::notifyChanged()
{
    repaint();
    if (onChanged)
        onChanged();
}

void PianoRoll::undo()
{
    bool changed = false;
    {
        const juce::ScopedLock lock (notesLock);
        if (! undoStack.empty())
        {
            redoStack.push_back (notes);
            notes = undoStack.back();
            undoStack.pop_back();
            selectedIndex = -1;
            changed = true;
        }
    }
    if (changed)
        notifyChanged();
}

void PianoRoll::redo()
{
    bool changed = false;
    {
        const juce::ScopedLock lock (notesLock);
        if (! redoStack.empty())
        {
            undoStack.push_back (notes);
            notes = redoStack.back();
            redoStack.pop_back();
            selectedIndex = -1;
            changed = true;
        }
    }
    if (changed)
        notifyChanged();
}

bool PianoRoll::canUndo() const
{
    const juce::ScopedLock lock (notesLock);
    return ! undoStack.empty();
}

bool PianoRoll::canRedo() const
{
    const juce::ScopedLock lock (notesLock);
    return ! redoStack.empty();
}

//==============================================================================
// 坐标

juce::Rectangle<int> PianoRoll::gridBounds() const
{
    return getLocalBounds().withTrimmedLeft (keysWidth).withTrimmedTop (rulerHeight);
}

double PianoRoll::xToBeat (int x) const
{
    const auto grid = gridBounds();
    if (grid.getWidth() <= 0)
        return 0.0;
    return (double) (x - grid.getX()) / (double) grid.getWidth() * loopBeats;
}

float PianoRoll::beatToX (double beat) const
{
    const auto grid = gridBounds();
    return (float) grid.getX()
         + (float) (beat / loopBeats * (double) grid.getWidth());
}

int PianoRoll::yToPitch (int y) const
{
    const auto grid = gridBounds();
    const int row = (int) std::floor (((float) (y - grid.getY()) + scrollY) / rowHeight);
    return juce::jlimit (minPitch, maxPitch, maxPitch - row);
}

float PianoRoll::pitchToY (int pitch) const
{
    const auto grid = gridBounds();
    return (float) grid.getY() + (float) (maxPitch - pitch) * rowHeight - scrollY;
}

juce::Rectangle<float> PianoRoll::noteRect (const Note& note) const
{
    const float x = beatToX (note.startBeat);
    const float w = juce::jmax (4.0f, beatToX (note.startBeat + note.lengthBeats) - x);
    return { x, pitchToY (note.pitch), w, rowHeight };
}

int PianoRoll::noteIndexAt (juce::Point<int> pos, bool* onRightEdge) const
{
    // 调用方须已持有 notesLock；后添加的音符在上层，逆序命中
    if (onRightEdge != nullptr)
        *onRightEdge = false;
    for (int i = (int) notes.size() - 1; i >= 0; --i)
    {
        const auto r = noteRect (notes[(size_t) i]);
        if (r.contains (pos.toFloat()))
        {
            if (onRightEdge != nullptr)
                *onRightEdge = pos.x >= r.getRight() - 7.0f;
            return i;
        }
    }
    return -1;
}

void PianoRoll::clampScroll()
{
    const float maxScroll = juce::jmax (0.0f,
        (float) numRows * rowHeight - (float) gridBounds().getHeight());
    scrollY = juce::jlimit (0.0f, maxScroll, scrollY);
}

void PianoRoll::resized()
{
    if (! scrollInitialised && getHeight() > rulerHeight)
    {
        // 初始把中央 C（60）上方区域居中，常用音域一打开就能看到
        scrollY = (float) (maxPitch - 72) * rowHeight
                - (float) gridBounds().getHeight() * 0.5f + rowHeight * 0.5f;
        scrollInitialised = true;
    }
    clampScroll();
}

//==============================================================================
// 绘制

void PianoRoll::paint (juce::Graphics& g)
{
    std::vector<Note> snapshot;
    int selected = -1;
    double loop = 16.0;
    {
        const juce::ScopedLock lock (notesLock);
        snapshot = notes;
        selected = selectedIndex;
        loop = loopBeats;
    }

    const auto bounds = getLocalBounds();
    const auto grid = gridBounds();
    g.fillAll (bgColour);

    // ---- 网格底（黑键行深色） ----
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (grid);
        for (int pitch = minPitch; pitch <= maxPitch; ++pitch)
        {
            const float y = pitchToY (pitch);
            if (y + rowHeight < (float) grid.getY() || y > (float) grid.getBottom())
                continue;
            g.setColour (isBlackKey (pitch) ? rowBlackColour : rowWhiteColour);
            g.fillRect ((float) grid.getX(), y, (float) grid.getWidth(), rowHeight);
            g.setColour (pitch % 12 == 0 ? barLineColour.withAlpha (0.55f)
                                         : gridLineColour.withAlpha (0.45f));
            g.fillRect ((float) grid.getX(), y + rowHeight - 1.0f,
                        (float) grid.getWidth(), 1.0f);
        }

        // ---- 竖线：0.25 拍细分 / 拍 / 小节 ----
        const int subdivisions = (int) std::round (loop / snapBeats);
        for (int i = 0; i <= subdivisions; ++i)
        {
            const double beat = (double) i * snapBeats;
            const float x = beatToX (beat);
            const bool isBar = std::abs (std::fmod (beat, 4.0)) < 1.0e-6;
            const bool isBeat = std::abs (std::fmod (beat, 1.0)) < 1.0e-6;
            if (isBar)
            {
                g.setColour (barLineColour);
                g.fillRect (x - 1.0f, (float) grid.getY(), 2.0f, (float) grid.getHeight());
            }
            else if (isBeat)
            {
                g.setColour (gridLineColour);
                g.fillRect (x, (float) grid.getY(), 1.0f, (float) grid.getHeight());
            }
            else
            {
                g.setColour (gridLineColour.withAlpha (0.35f));
                g.fillRect (x, (float) grid.getY(), 1.0f, (float) grid.getHeight());
            }
        }

        // ---- 音符 ----
        for (int i = 0; i < (int) snapshot.size(); ++i)
        {
            const auto& note = snapshot[(size_t) i];
            auto r = noteRect (note).reduced (0.5f, 1.0f);
            if (! r.intersects (grid.toFloat()))
                continue;
            const bool isSelected = (i == selected);
            const auto base = isSelected ? noteSelectedColour : noteColour;
            const float alpha = 0.55f + 0.45f * note.velocity;
            juce::ColourGradient gradient (base.brighter (0.35f).withAlpha (alpha),
                                           r.getX(), r.getY(),
                                           base.darker (0.25f).withAlpha (alpha),
                                           r.getX(), r.getBottom(), false);
            g.setGradientFill (gradient);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (isSelected ? juce::Colours::white
                                    : base.darker (0.6f).withAlpha (0.9f));
            g.drawRoundedRectangle (r, 3.0f, isSelected ? 1.6f : 1.0f);
            // 右边缘拖拽提示
            g.setColour (juce::Colours::white.withAlpha (isSelected ? 0.85f : 0.35f));
            g.fillRect (r.getRight() - 3.0f, r.getY() + 2.0f, 1.5f,
                        juce::jmax (0.0f, r.getHeight() - 4.0f));
            if (r.getWidth() > 34.0f && r.getHeight() > 10.0f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
                g.drawText (pitchName (note.pitch),
                            r.reduced (4.0f, 0.0f).toNearestInt(),
                            juce::Justification::centredLeft, false);
            }
        }

        // ---- 播放头 ----
        if (playheadBeat >= 0.0 && loop > 0.0)
        {
            const float x = beatToX (std::fmod (playheadBeat, loop));
            g.setColour (playheadColour);
            g.fillRect (x - 1.0f, (float) grid.getY(), 2.0f, (float) grid.getHeight());
        }
    }

    // ---- 顶部标尺 ----
    g.setColour (panelColour);
    g.fillRect (bounds.withHeight (rulerHeight));
    g.setColour (textColour);
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText (juce::String::fromUTF8 ("小节"),
                juce::Rectangle<int> (0, 0, keysWidth, rulerHeight),
                juce::Justification::centred, false);
    const int numBeats = (int) std::ceil (loop);
    for (int beat = 0; beat <= numBeats; ++beat)
    {
        const float x = beatToX ((double) beat);
        if (x > (float) bounds.getRight())
            break;
        const bool isBar = (beat % 4 == 0);
        g.setColour (isBar ? barLineColour : gridLineColour);
        g.fillRect (x, isBar ? 6.0f : (float) rulerHeight - 7.0f,
                    1.0f, isBar ? (float) rulerHeight - 6.0f : 7.0f);
        if (isBar && beat < numBeats)
        {
            g.setColour (textColour);
            g.drawText (juce::String (beat / 4 + 1),
                        juce::Rectangle<int> ((int) x + 4, 0, 40, rulerHeight),
                        juce::Justification::centredLeft, false);
        }
    }
    if (playheadBeat >= 0.0 && loop > 0.0)
    {
        const float x = beatToX (std::fmod (playheadBeat, loop));
        juce::Path triangle;
        triangle.addTriangle (x - 5.0f, 0.0f, x + 5.0f, 0.0f, x, 8.0f);
        g.setColour (playheadColour);
        g.fillPath (triangle);
    }

    // ---- 左侧钢琴键 ----
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (juce::Rectangle<int> (0, rulerHeight, keysWidth,
                                                  bounds.getHeight() - rulerHeight));
        g.setColour (panelColour);
        g.fillRect (0, rulerHeight, keysWidth, bounds.getHeight() - rulerHeight);
        for (int pitch = minPitch; pitch <= maxPitch; ++pitch)
        {
            const float y = pitchToY (pitch);
            if (y + rowHeight < (float) rulerHeight || y > (float) bounds.getBottom())
                continue;
            const bool black = isBlackKey (pitch);
            const bool isSelectedRow = selected >= 0
                && selected < (int) snapshot.size()
                && snapshot[(size_t) selected].pitch == pitch;
            if (black)
            {
                g.setColour (isSelectedRow ? noteSelectedColour.darker (0.2f)
                                           : juce::Colour (0xff23262d));
                g.fillRect (0.0f, y + 0.5f, (float) keysWidth * 0.62f, rowHeight - 1.0f);
            }
            else
            {
                g.setColour (isSelectedRow ? noteSelectedColour.brighter (0.15f)
                                           : juce::Colour (0xffd8dce3));
                g.fillRect (0.0f, y + 0.5f, (float) keysWidth - 1.0f, rowHeight - 1.0f);
            }
            if (pitch % 12 == 0 && rowHeight >= 10.0f)
            {
                g.setColour (juce::Colour (0xff555c6b));
                g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
                g.drawText (pitchName (pitch),
                            juce::Rectangle<int> (0, (int) y, keysWidth - 4, (int) rowHeight),
                            juce::Justification::centredRight, false);
            }
        }
    }

    g.setColour (barLineColour.withAlpha (0.7f));
    g.drawRect (bounds, 1);
}

//==============================================================================
// 交互

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto grid = gridBounds();

    // 点钢琴键列试听
    if (e.x < keysWidth && e.y >= rulerHeight)
    {
        if (onAudition)
            onAudition (yToPitch (e.y), 0.8f);
        return;
    }
    if (! grid.contains (e.getPosition()))
        return;

    int auditionPitch = -1;
    float auditionVelocity = 0.8f;
    bool changed = false;
    {
        const juce::ScopedLock lock (notesLock);

        if (e.mods.isRightButtonDown() || e.mods.isPopupMenu())
        {
            const int index = noteIndexAt (e.getPosition());
            if (index >= 0)
            {
                pushUndoSnapshot (notes);
                notes.erase (notes.begin() + index);
                selectedIndex = -1;
                changed = true;
            }
            dragMode = DragMode::none;
            dragIndex = -1;
        }
        else if (e.mods.isLeftButtonDown())
        {
            bool onRightEdge = false;
            const int index = noteIndexAt (e.getPosition(), &onRightEdge);
            dragStartNotes = notes;
            if (index >= 0)
            {
                selectedIndex = index;
                dragIndex = index;
                dragMode = onRightEdge ? DragMode::resize : DragMode::move;
                dragGrabOffsetBeats = xToBeat (e.x) - notes[(size_t) index].startBeat;
                dragGrabPitchOffset = notes[(size_t) index].pitch - yToPitch (e.y);
                lastAuditionPitch = notes[(size_t) index].pitch;
            }
            else
            {
                Note note;
                note.pitch = yToPitch (e.y);
                note.startBeat = juce::jlimit (0.0, loopBeats - snapBeats,
                                               snap (xToBeat (e.x)));
                note.lengthBeats = juce::jmin (1.0, loopBeats - note.startBeat);
                note.velocity = 0.8f;
                notes.push_back (note);
                selectedIndex = (int) notes.size() - 1;
                dragIndex = selectedIndex;
                dragMode = DragMode::create;
                dragGrabOffsetBeats = 0.0;
                dragGrabPitchOffset = 0;
                lastAuditionPitch = note.pitch;
                auditionPitch = note.pitch;
                auditionVelocity = note.velocity;
            }
        }
    }

    if (auditionPitch >= 0 && onAudition)
        onAudition (auditionPitch, auditionVelocity);
    if (changed)
        notifyChanged();
    else
        repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == DragMode::none || dragIndex < 0)
        return;

    int auditionPitch = -1;
    float auditionVelocity = 0.8f;
    {
        const juce::ScopedLock lock (notesLock);
        if (dragIndex >= (int) notes.size())
            return;
        auto& note = notes[(size_t) dragIndex];

        switch (dragMode)
        {
            case DragMode::move:
            {
                const double maxStart = juce::jmax (0.0, loopBeats - note.lengthBeats);
                note.startBeat = juce::jlimit (0.0, maxStart,
                                               snap (xToBeat (e.x) - dragGrabOffsetBeats));
                note.pitch = juce::jlimit (minPitch, maxPitch,
                                           yToPitch (e.y) + dragGrabPitchOffset);
                if (note.pitch != lastAuditionPitch)
                {
                    lastAuditionPitch = note.pitch;
                    auditionPitch = note.pitch;
                    auditionVelocity = note.velocity;
                }
                break;
            }
            case DragMode::resize:
            {
                const double endBeat = snap (xToBeat (e.x));
                note.lengthBeats = juce::jlimit (snapBeats, loopBeats - note.startBeat,
                                                 endBeat - note.startBeat);
                break;
            }
            case DragMode::create:
            {
                // 拖出一段距离后才按鼠标位置定长度，纯点击保持默认 1 拍
                if (std::abs (e.getDistanceFromDragStartX()) > 4)
                {
                    const double endBeat = snap (xToBeat (e.x)) + snapBeats;
                    note.lengthBeats = juce::jlimit (snapBeats, loopBeats - note.startBeat,
                                                     endBeat - note.startBeat);
                }
                break;
            }
            case DragMode::none:
                break;
        }
    }

    if (auditionPitch >= 0 && onAudition)
        onAudition (auditionPitch, auditionVelocity);
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    bool changed = false;
    {
        const juce::ScopedLock lock (notesLock);
        if (dragMode != DragMode::none && ! notesEqual (notes, dragStartNotes))
        {
            pushUndoSnapshot (dragStartNotes);
            changed = true;
        }
        dragMode = DragMode::none;
        dragIndex = -1;
        dragStartNotes.clear();
    }
    if (changed)
        notifyChanged();
    else
        repaint();
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    int pitch = -1;
    float velocity = 0.8f;
    {
        const juce::ScopedLock lock (notesLock);
        const int index = noteIndexAt (e.getPosition());
        if (index >= 0)
        {
            pitch = notes[(size_t) index].pitch;
            velocity = notes[(size_t) index].velocity;
        }
    }
    if (pitch >= 0 && onAudition)
        onAudition (pitch, velocity);
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent&,
                                const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY == 0.0f)
        return;
    if (juce::ModifierKeys::currentModifiers.isCtrlDown()
        || juce::ModifierKeys::currentModifiers.isCommandDown())
    {
        const float oldRowHeight = rowHeight;
        rowHeight = juce::jlimit (8.0f, 28.0f,
                                  rowHeight * (wheel.deltaY > 0.0f ? 1.15f : 1.0f / 1.15f));
        if (oldRowHeight > 0.0f)
            scrollY *= rowHeight / oldRowHeight;
    }
    else
    {
        scrollY -= wheel.deltaY * 90.0f;
    }
    clampScroll();
    repaint();
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    const bool ctrl = key.getModifiers().isCtrlDown()
                   || key.getModifiers().isCommandDown();
    const auto code = juce::CharacterFunctions::toLowerCase (
        (juce::juce_wchar) key.getKeyCode());

    if (ctrl && code == 'z')
    {
        if (key.getModifiers().isShiftDown())
            redo();
        else
            undo();
        return true;
    }
    if (ctrl && code == 'y')
    {
        redo();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        bool changed = false;
        {
            const juce::ScopedLock lock (notesLock);
            if (selectedIndex >= 0 && selectedIndex < (int) notes.size())
            {
                pushUndoSnapshot (notes);
                notes.erase (notes.begin() + selectedIndex);
                selectedIndex = -1;
                changed = true;
            }
        }
        if (changed)
            notifyChanged();
        return true;
    }
    return false;
}

//==============================================================================
// MIDI 导出与播放

bool PianoRoll::exportToMidiFile (const juce::File& file, int program,
                                  bool isDrums, double bpm) const
{
    std::vector<Note> snapshot;
    {
        const juce::ScopedLock lock (notesLock);
        snapshot = notes;
    }
    std::sort (snapshot.begin(), snapshot.end(),
               [] (const Note& a, const Note& b) { return a.startBeat < b.startBeat; });

    constexpr int ticksPerBeat = 480;
    const double safeBpm = juce::jlimit (20.0, 400.0, bpm);
    const int channel = isDrums ? 10 : 1;

    juce::MidiMessageSequence tempoTrack;
    tempoTrack.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    tempoTrack.addEvent (juce::MidiMessage::tempoMetaEvent (
                             (int) std::round (60000000.0 / safeBpm)), 0.0);

    juce::MidiMessageSequence noteTrack;
    if (! isDrums)
        noteTrack.addEvent (juce::MidiMessage::programChange (
                                channel, juce::jlimit (0, 127, program)), 0.0);
    // 自己按 tick 排序后依次加入，不依赖 sequence 内部的插入顺序；
    // 同一 tick 先 note off 后 note on。
    struct TimedMessage { double tick; bool isOn; juce::MidiMessage message; };
    std::vector<TimedMessage> timed;
    timed.reserve (snapshot.size() * 2);
    for (const auto& note : snapshot)
    {
        timed.push_back ({ note.startBeat * ticksPerBeat, true,
                           juce::MidiMessage::noteOn (channel, note.pitch,
                                                      note.velocity) });
        timed.push_back ({ (note.startBeat + note.lengthBeats) * ticksPerBeat, false,
                           juce::MidiMessage::noteOff (channel, note.pitch, 0.0f) });
    }
    std::sort (timed.begin(), timed.end(),
               [] (const TimedMessage& a, const TimedMessage& b)
               {
                   if (std::abs (a.tick - b.tick) > 1.0e-9)
                       return a.tick < b.tick;
                   return ! a.isOn && b.isOn;
               });
    for (auto& event : timed)
        noteTrack.addEvent (event.message, event.tick);
    noteTrack.updateMatchedPairs();

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote (ticksPerBeat);
    midiFile.addTrack (tempoTrack);
    midiFile.addTrack (noteTrack);

    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream stream (file);
    if (stream.failedToOpen())
        return false;
    return midiFile.writeTo (stream);
}

juce::MidiBuffer PianoRoll::renderBlock (double startBeat, double beatsPerSample,
                                         int numSamples) const
{
    juce::MidiBuffer buffer;
    if (numSamples <= 0 || beatsPerSample <= 0.0 || startBeat < 0.0)
        return buffer;

    std::vector<PlaybackNote> snapshot;
    double loop = 16.0;
    {
        const juce::ScopedTryLock tryLock (notesLock);
        if (! tryLock.isLocked())
            return buffer; // 编辑中，跳过这一块而不是阻塞音频线程
        loop = loopBeats;
        snapshot.reserve (notes.size());
        for (const auto& n : notes)
            snapshot.push_back ({ n.pitch, n.startBeat, n.lengthBeats, n.velocity });
    }
    if (loop <= 0.0 || snapshot.empty())
        return buffer;

    const double blockBeats = beatsPerSample * (double) numSamples;
    const double endBeat = startBeat + blockBeats;

    struct Event { int sample; bool isOn; int pitch; juce::uint8 velocity; };
    std::vector<Event> events;

    // 覆盖区间前一轮到后一轮，保证跨界与长音的 note off 都能落进来
    const long long firstCycle = (long long) std::floor (startBeat / loop) - 1;
    const long long lastCycle = (long long) std::floor (endBeat / loop) + 1;

    for (const auto& note : snapshot)
    {
        const auto velocity = (juce::uint8) juce::jlimit (
            1, 127, (int) std::round (note.velocity * 127.0f));
        for (long long cycle = firstCycle; cycle <= lastCycle; ++cycle)
        {
            const double onBeat = (double) cycle * loop + note.startBeat;
            const double offBeat = onBeat + note.lengthBeats;
            if (onBeat >= startBeat && onBeat < endBeat)
            {
                const int sample = (int) std::round ((onBeat - startBeat) / beatsPerSample);
                if (sample >= 0 && sample < numSamples)
                    events.push_back ({ sample, true, note.pitch, velocity });
            }
            if (offBeat >= startBeat && offBeat < endBeat)
            {
                const int sample = (int) std::round ((offBeat - startBeat) / beatsPerSample);
                if (sample >= 0 && sample < numSamples)
                    events.push_back ({ sample, false, note.pitch, 0 });
            }
        }
    }

    // 同一采样点先 note off 后 note on，避免同音高重触发被关掉
    std::sort (events.begin(), events.end(),
               [] (const Event& a, const Event& b)
               {
                   if (a.sample != b.sample) return a.sample < b.sample;
                   return ! a.isOn && b.isOn;
               });
    for (const auto& e : events)
        buffer.addEvent (e.isOn ? juce::MidiMessage::noteOn (1, e.pitch, e.velocity)
                                : juce::MidiMessage::noteOff (1, e.pitch),
                         e.sample);
    return buffer;
}
