#include "SonahostLookAndFeel.h"

#include <cmath>

namespace sonahost
{

using juce::jlimit;
using juce::jmax;
using juce::jmin;

namespace
{
    //==========================================================================
    // 通用绘制小工具（文件内私有）

    /** 竖直微渐变填充圆角矩形：top 略亮、bottom 略暗，营造面板质感而非廉价高光。 */
    void fillVerticalGradient (juce::Graphics& g, juce::Rectangle<float> bounds,
                               juce::Colour top, juce::Colour bottom, float cornerRadius)
    {
        g.setGradientFill (juce::ColourGradient (top, bounds.getX(), bounds.getY(),
                                                 bottom, bounds.getX(), bounds.getBottom(),
                                                 false));
        g.fillRoundedRectangle (bounds, cornerRadius);
    }

    /** 控件面渐变：以 base 为中心色上下微调。 */
    void fillControlFace (juce::Graphics& g, juce::Rectangle<float> bounds,
                          juce::Colour base, float cornerRadius)
    {
        fillVerticalGradient (g, bounds,
                              base.brighter (0.10f), base.darker (0.12f), cornerRadius);
    }

    void strokeRounded (juce::Graphics& g, juce::Rectangle<float> bounds,
                        juce::Colour colour, float cornerRadius, float lineWidth = 1.0f)
    {
        g.setColour (colour);
        g.drawRoundedRectangle (bounds.reduced (lineWidth * 0.5f), cornerRadius, lineWidth);
    }

    /** 顶部 1px 高光线（只画上沿内侧，模拟面板受光）。 */
    void drawTopHighlight (juce::Graphics& g, juce::Rectangle<float> bounds,
                           float cornerRadius, float alpha = 0.07f)
    {
        juce::Path path;
        path.addRoundedRectangle (bounds.reduced (1.0f), cornerRadius);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (path);
        g.setColour (juce::Colours::white.withAlpha (alpha));
        g.fillRect (bounds.getX(), bounds.getY() + 1.0f, bounds.getWidth(), 1.0f);
    }

    /** 柔和投影（浮层、旋钮、推子帽）。 */
    void drawSoftShadow (juce::Graphics& g, const juce::Path& path,
                         float alpha = 0.35f, int radius = 6, int offsetY = 2)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (alpha), radius,
                          juce::Point<int> (0, offsetY)).drawForPath (g, path);
    }

    juce::Path roundedPath (juce::Rectangle<float> bounds, float cornerRadius)
    {
        juce::Path path;
        path.addRoundedRectangle (bounds, cornerRadius);
        return path;
    }

    /** 禁用态统一处理：去饱和 + 变暗。 */
    juce::Colour disabledColour (juce::Colour colour)
    {
        return colour.withSaturation (colour.getSaturation() * 0.25f).darker (0.35f);
    }

    juce::Font uiFont (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold
                                                           : juce::Font::plain));
    }

    float textWidth (const juce::Font& font, const juce::String& text)
    {
        return juce::GlyphArrangement::getStringWidth (font, text);
    }
} // namespace

//==============================================================================
// theme 命名空间实现

namespace theme
{
    juce::Colour trackColour (int index)
    {
        // 12 色低饱和轨道色板：暖 -> 冷 -> 紫粉，任意相邻色可区分且不刺眼
        static const juce::Colour palette[numTrackColours] =
        {
            juce::Colour (0xffe06c5b), // 陶土红
            juce::Colour (0xffe08a4c), // 橙
            juce::Colour (0xffdfb84f), // 琥珀黄
            juce::Colour (0xffa8c256), // 橄榄绿
            juce::Colour (0xff5cb87a), // 绿
            juce::Colour (0xff3fbfae), // 青绿
            juce::Colour (0xff35b5d6), // 青蓝（与强调色同族）
            juce::Colour (0xff4f8fe0), // 蓝
            juce::Colour (0xff6f7fe0), // 靛蓝
            juce::Colour (0xff9a6fe0), // 紫
            juce::Colour (0xffc45fb0), // 品红粉
            juce::Colour (0xffd66a8a)  // 玫瑰
        };

        const int wrapped = ((index % numTrackColours) + numTrackColours) % numTrackColours;
        return palette[wrapped];
    }

    juce::Colour backgroundColour()    { return background; }
    juce::Colour panelColour()         { return panel; }
    juce::Colour panelRaisedColour()   { return panelRaised; }
    juce::Colour panelInsetColour()    { return panelInset; }
    juce::Colour accentColour()        { return accent; }
    juce::Colour outlineColour()       { return outline; }
    juce::Colour textColour()          { return textPrimary; }
    juce::Colour secondaryTextColour() { return textSecondary; }
    juce::Colour selectionColour()     { return selection; }
    juce::Colour playheadColour()      { return playhead; }

    juce::Colour meterColour (float level01)
    {
        const float level = jlimit (0.0f, 1.0f, level01);

        // 三段平滑过渡：绿（安全）-> 黄（接近 0dB）-> 红（过载）
        if (level < 0.70f)
            return success.interpolatedWith (juce::Colour (0xffa8c256), level / 0.70f);

        if (level < 0.88f)
            return juce::Colour (0xffa8c256).interpolatedWith (warning,
                                                               (level - 0.70f) / 0.18f);

        return warning.interpolatedWith (danger, (level - 0.88f) / 0.12f);
    }

    void drawPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                    float cornerRadius, bool raised)
    {
        const auto base = raised ? panelRaised : panel;
        fillVerticalGradient (g, bounds, base.brighter (0.05f), base.darker (0.06f),
                              cornerRadius);
        drawTopHighlight (g, bounds, cornerRadius, 0.06f);
        strokeRounded (g, bounds, outlineSoft, cornerRadius);
    }

    void drawInsetPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                         float cornerRadius)
    {
        fillVerticalGradient (g, bounds, panelInset.darker (0.08f),
                              panelInset.brighter (0.03f), cornerRadius);
        strokeRounded (g, bounds, outlineSoft, cornerRadius);
        // 内侧上沿暗线，强化凹陷感
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (roundedPath (bounds.reduced (1.0f), cornerRadius));
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.fillRect (bounds.getX(), bounds.getY() + 1.0f, bounds.getWidth(), 1.0f);
    }

    void drawListBoxRowBackground (juce::Graphics& g, juce::Rectangle<int> area,
                                   bool isSelected, bool isAlternateRow, bool isMouseOver)
    {
        auto bounds = area.toFloat();

        if (isSelected)
        {
            // 选中行：强调色淡填充 + 左侧强调竖条
            fillVerticalGradient (g, bounds.reduced (2.0f, 1.0f),
                                  accentFill.brighter (0.08f), accentFill, 5.0f);
            g.setColour (accent);
            g.fillRoundedRectangle (bounds.getX() + 2.0f, bounds.getY() + 4.0f,
                                    3.0f, bounds.getHeight() - 8.0f, 1.5f);
        }
        else
        {
            if (isAlternateRow)
            {
                g.setColour (juce::Colours::white.withAlpha (0.022f));
                g.fillRect (bounds);
            }

            if (isMouseOver)
            {
                g.setColour (juce::Colours::white.withAlpha (0.045f));
                g.fillRoundedRectangle (bounds.reduced (2.0f, 1.0f), 5.0f);
            }
        }
    }
} // namespace theme

//==============================================================================
// 构造：ColourScheme 打底 + 逐控件 setColour（含靠颜色驱动的控件）

SonahostLookAndFeel::SonahostLookAndFeel()
    : juce::LookAndFeel_V4 (juce::LookAndFeel_V4::ColourScheme (
          theme::background,     // windowBackground
          theme::control,        // widgetBackground
          theme::panelRaised,    // menuBackground
          theme::outline,        // outline
          theme::textPrimary,    // defaultText
          theme::accentFill,     // defaultFill
          theme::textPrimary,    // highlightedText
          theme::selection,      // highlightedFill
          theme::textPrimary))   // menuText
{
    using namespace theme;

    // 不强制默认字体名：各平台系统默认无衬线对中文回退最稳，
    // 强行指定不存在/未注册的字体名会导致整界面无字形（实机截图验证）。

    // 窗口 / 对话框
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::DialogWindow::backgroundColourId, panel);
    setColour (juce::DocumentWindow::textColourId, textSecondary);
    setColour (juce::AlertWindow::backgroundColourId, panelRaised);
    setColour (juce::AlertWindow::textColourId, textPrimary);
    setColour (juce::AlertWindow::outlineColourId, outline);

    // 按钮
    setColour (juce::TextButton::buttonColourId, control);
    setColour (juce::TextButton::buttonOnColourId, accentFill);
    setColour (juce::TextButton::textColourOffId, textPrimary);
    setColour (juce::TextButton::textColourOnId, accentBright);
    setColour (juce::DrawableButton::backgroundColourId, control);
    setColour (juce::DrawableButton::backgroundOnColourId, accentFill);
    setColour (juce::HyperlinkButton::textColourId, accentBright);
    setColour (juce::ToggleButton::textColourId, textPrimary);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, textDisabled);

    // 推子 / 旋钮
    setColour (juce::Slider::backgroundColourId, panelInset);
    setColour (juce::Slider::thumbColourId, textPrimary);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, outlineStrong);
    setColour (juce::Slider::textBoxTextColourId, textPrimary);
    setColour (juce::Slider::textBoxBackgroundColourId, panelInset);
    setColour (juce::Slider::textBoxHighlightColourId, selection);
    setColour (juce::Slider::textBoxOutlineColourId, outlineSoft);

    // 下拉框 / 菜单
    setColour (juce::ComboBox::backgroundColourId, control);
    setColour (juce::ComboBox::textColourId, textPrimary);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::ComboBox::buttonColourId, control);
    setColour (juce::ComboBox::arrowColourId, textSecondary);
    setColour (juce::ComboBox::focusedOutlineColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panelRaised);
    setColour (juce::PopupMenu::textColourId, textPrimary);
    setColour (juce::PopupMenu::headerTextColourId, textMuted);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, selection);
    setColour (juce::PopupMenu::highlightedTextColourId, textPrimary);

    // 列表 / 树 / 表头
    setColour (juce::ListBox::backgroundColourId, panelInset);
    setColour (juce::ListBox::outlineColourId, outlineSoft);
    setColour (juce::TreeView::backgroundColourId, panelInset);
    setColour (juce::TreeView::linesColourId, outlineSoft);
    setColour (juce::TreeView::dragAndDropIndicatorColourId, accent);
    setColour (juce::TreeView::selectedItemBackgroundColourId, selection);
    setColour (juce::TreeView::oddItemsColourId, juce::Colours::transparentBlack);
    setColour (juce::TreeView::evenItemsColourId,
               juce::Colours::white.withAlpha (0.022f));

    // 滚动条
    setColour (juce::ScrollBar::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff46536c));
    setColour (juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);

    // 标签 / 文本框 / 光标
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, textPrimary);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::backgroundWhenEditingColourId, panelInset);
    setColour (juce::Label::textWhenEditingColourId, textPrimary);
    setColour (juce::Label::outlineWhenEditingColourId, accent);
    setColour (juce::TextEditor::backgroundColourId, panelInset);
    setColour (juce::TextEditor::textColourId, textPrimary);
    setColour (juce::TextEditor::highlightColourId, selection);
    setColour (juce::TextEditor::highlightedTextColourId, textPrimary);
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::TextEditor::shadowColourId,
               juce::Colours::black.withAlpha (0.35f));
    setColour (juce::CaretComponent::caretColourId, accentBright);

    // 页签
    setColour (juce::TabbedComponent::backgroundColourId, panel);
    setColour (juce::TabbedComponent::outlineColourId, outlineSoft);

    // 提示 / 进度 / 分组 / 气泡
    setColour (juce::TooltipWindow::backgroundColourId,
               panelRaised.withAlpha (0.97f));
    setColour (juce::TooltipWindow::textColourId, textPrimary);
    setColour (juce::TooltipWindow::outlineColourId, outline);
    setColour (juce::ProgressBar::backgroundColourId, panelInset);
    setColour (juce::ProgressBar::foregroundColourId, accent);
    setColour (juce::GroupComponent::outlineColourId, outlineSoft);
    setColour (juce::GroupComponent::textColourId, textSecondary);
    setColour (juce::BubbleComponent::backgroundColourId, panelRaised);
    setColour (juce::BubbleComponent::outlineColourId, outline);

    // MIDI 键盘（钢琴卷帘左侧 / 底部键盘）：白键暖灰、黑键深空灰、按下青蓝
    setColour (juce::MidiKeyboardComponent::whiteNoteColourId,
               juce::Colour (0xffd7dce6));
    setColour (juce::MidiKeyboardComponent::blackNoteColourId,
               juce::Colour (0xff171c26));
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId,
               juce::Colour (0xff8b95a9));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,
               accent.withAlpha (0.35f));
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId,
               accent.withAlpha (0.75f));
    setColour (juce::MidiKeyboardComponent::textLabelColourId, textMuted);
    setColour (juce::MidiKeyboardComponent::shadowColourId,
               juce::Colours::black.withAlpha (0.45f));
}

//==============================================================================
// 按钮：圆角 + 微渐变 + 细描边，悬停提亮、按下内陷、开关打开时强调色描边

void SonahostLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                const juce::Colour& backgroundColour,
                                                bool shouldDrawButtonAsHighlighted,
                                                bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const float cornerRadius = jmin (6.0f, bounds.getHeight() * 0.28f);

    // 分段控件（connected edges）相连一侧用直角
    const int edges = button.getConnectedEdgeFlags();
    juce::Path path;
    path.addRoundedRectangle (bounds.getX(), bounds.getY(),
                              bounds.getWidth(), bounds.getHeight(),
                              cornerRadius, cornerRadius,
                              (edges & juce::Button::ConnectedOnLeft) == 0
                                  && (edges & juce::Button::ConnectedOnTop) == 0,
                              (edges & juce::Button::ConnectedOnRight) == 0
                                  && (edges & juce::Button::ConnectedOnTop) == 0,
                              (edges & juce::Button::ConnectedOnLeft) == 0
                                  && (edges & juce::Button::ConnectedOnBottom) == 0,
                              (edges & juce::Button::ConnectedOnRight) == 0
                                  && (edges & juce::Button::ConnectedOnBottom) == 0);

    auto base = backgroundColour;
    if (! button.isEnabled())
        base = disabledColour (base);
    else if (shouldDrawButtonAsDown)
        base = base.darker (0.18f);
    else if (shouldDrawButtonAsHighlighted)
        base = base.brighter (0.12f);

    // 按下时渐变反转（上暗下亮）模拟内陷；平时上亮下暗
    g.setGradientFill (juce::ColourGradient (
        shouldDrawButtonAsDown ? base.darker (0.10f) : base.brighter (0.10f),
        bounds.getX(), bounds.getY(),
        shouldDrawButtonAsDown ? base.brighter (0.04f) : base.darker (0.12f),
        bounds.getX(), bounds.getBottom(), false));
    g.fillPath (path);

    if (! shouldDrawButtonAsDown && button.isEnabled())
        drawTopHighlight (g, bounds, cornerRadius, 0.08f);

    // 描边：开关打开 -> 青蓝；悬停 -> 提亮；键盘聚焦 -> 青蓝环
    auto border = theme::outline;
    if (button.getToggleState() && button.isEnabled())
        border = theme::accent.withAlpha (0.85f);
    else if (shouldDrawButtonAsHighlighted && button.isEnabled())
        border = theme::outlineStrong;
    if (! button.isEnabled())
        border = border.withAlpha (0.5f);

    g.setColour (border);
    g.strokePath (path, juce::PathStrokeType (1.0f));

    if (button.hasKeyboardFocus (false) && button.isEnabled())
    {
        g.setColour (theme::accent.withAlpha (0.9f));
        g.drawRoundedRectangle (bounds.reduced (1.5f),
                                jmax (2.0f, cornerRadius - 1.5f), 1.5f);
    }
}

void SonahostLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                          bool /*shouldDrawButtonAsHighlighted*/,
                                          bool shouldDrawButtonAsDown)
{
    auto font = getTextButtonFont (button, button.getHeight());
    g.setFont (font);

    auto colour = button.findColour (button.getToggleState()
                                         ? juce::TextButton::textColourOnId
                                         : juce::TextButton::textColourOffId);
    if (! button.isEnabled())
        colour = theme::textDisabled;
    g.setColour (colour);

    const int yIndent = jmin (4, button.proportionOfHeight (0.3f));
    const int cornerSize = jmin (button.getHeight(), button.getWidth()) / 2;
    const int fontHeight = juce::roundToInt (font.getHeight() * 0.6f);
    const int leftIndent = jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnLeft() ? 4 : 2));
    const int rightIndent = jmin (fontHeight, 2 + cornerSize / (button.isConnectedOnRight() ? 4 : 2));
    const int textWidthPx = button.getWidth() - leftIndent - rightIndent;

    if (textWidthPx > 0)
    {
        g.drawFittedText (button.getButtonText(),
                          leftIndent, yIndent + (shouldDrawButtonAsDown ? 1 : 0),
                          textWidthPx, button.getHeight() - yIndent * 2,
                          juce::Justification::centred, 2, 0.5f);
    }
}

juce::Font SonahostLookAndFeel::getTextButtonFont (juce::TextButton& /*button*/,
                                                   int buttonHeight)
{
    return uiFont (jlimit (11.5f, 15.0f, (float) buttonHeight * 0.52f), true);
}

//==============================================================================
// 开关式 ToggleButton：胶囊轨道 + 圆形滑块，打开时青蓝填充；文字在右侧

namespace
{
    constexpr float switchWidth  = 36.0f;
    constexpr float switchHeight = 20.0f;
    constexpr float switchGap    = 8.0f;
}

void SonahostLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                            bool shouldDrawButtonAsHighlighted,
                                            bool shouldDrawButtonAsDown)
{
    const bool enabled = button.isEnabled();
    const bool on = button.getToggleState();
    auto bounds = button.getLocalBounds().toFloat();

    // 轨道（垂直居中，高度不超过组件）
    const float trackH = jmin (switchHeight, bounds.getHeight());
    auto track = juce::Rectangle<float> (bounds.getX(),
                                         bounds.getCentreY() - trackH * 0.5f,
                                         switchWidth, trackH);
    const float radius = trackH * 0.5f;

    auto trackColour = on ? theme::accentDeep : theme::panelInset;
    if (! enabled)
        trackColour = disabledColour (trackColour);
    else if (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
        trackColour = trackColour.brighter (0.15f);

    if (on && enabled)
        fillVerticalGradient (g, track, theme::accent, theme::accentDeep, radius);
    else
        fillVerticalGradient (g, track, trackColour.darker (0.10f),
                              trackColour.brighter (0.04f), radius);
    strokeRounded (g, track,
                   on && enabled ? theme::accent.withAlpha (0.9f) : theme::outline,
                   radius);

    // 滑块
    const float knobDiameter = trackH - 6.0f;
    const float knobX = on ? track.getRight() - knobDiameter - 3.0f
                           : track.getX() + 3.0f;
    auto knob = juce::Rectangle<float> (knobX, track.getCentreY() - knobDiameter * 0.5f,
                                        knobDiameter, knobDiameter);
    drawSoftShadow (g, roundedPath (knob, knobDiameter * 0.5f), 0.40f, 4, 1);
    auto knobColour = enabled ? theme::textPrimary : theme::textDisabled;
    fillVerticalGradient (g, knob, knobColour, knobColour.darker (0.18f),
                          knobDiameter * 0.5f);
    strokeRounded (g, knob, juce::Colours::black.withAlpha (0.25f),
                   knobDiameter * 0.5f);

    // 文字
    if (button.getButtonText().isNotEmpty())
    {
        g.setFont (uiFont (13.5f));
        g.setColour (enabled ? button.findColour (juce::ToggleButton::textColourId)
                             : theme::textDisabled);
        auto textArea = bounds.withTrimmedLeft (switchWidth + switchGap);
        g.drawFittedText (button.getButtonText(), textArea.toNearestInt(),
                          juce::Justification::centredLeft, 1, 0.7f);
    }

    if (button.hasKeyboardFocus (false) && enabled)
    {
        g.setColour (theme::accent.withAlpha (0.9f));
        g.drawRoundedRectangle (track.expanded (2.0f), radius + 2.0f, 1.5f);
    }
}

void SonahostLookAndFeel::changeToggleButtonWidthToFitText (juce::ToggleButton& button)
{
    const auto text = button.getButtonText();
    const int textW = text.isEmpty()
                          ? 0
                          : juce::roundToInt (textWidth (uiFont (13.5f), text)
                                              + switchGap);
    button.setSize (jmin (460, (int) switchWidth + textW + 4), button.getHeight());
}

void SonahostLookAndFeel::drawTickBox (juce::Graphics& g, juce::Component& component,
                                       float x, float y, float w, float h,
                                       bool ticked, bool isEnabled,
                                       bool shouldDrawButtonAsHighlighted,
                                       bool /*shouldDrawButtonAsDown*/)
{
    juce::ignoreUnused (component);
    auto box = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
    const float radius = jmin (4.0f, box.getHeight() * 0.25f);

    if (ticked && isEnabled)
        fillVerticalGradient (g, box, theme::accent, theme::accentDeep, radius);
    else
        fillVerticalGradient (g, box, theme::panelInset.darker (0.06f),
                              theme::panelInset.brighter (0.05f), radius);

    strokeRounded (g, box,
                   shouldDrawButtonAsHighlighted && isEnabled ? theme::outlineStrong
                                                              : theme::outline,
                   radius);

    if (ticked)
    {
        // 对勾
        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.22f,
                              box.getY() + box.getHeight() * 0.52f);
        tick.lineTo (box.getX() + box.getWidth() * 0.42f,
                     box.getY() + box.getHeight() * 0.72f);
        tick.lineTo (box.getX() + box.getWidth() * 0.78f,
                     box.getY() + box.getHeight() * 0.28f);
        g.setColour (isEnabled ? theme::textOnAccent : theme::textDisabled);
        g.strokePath (tick, juce::PathStrokeType (jmax (1.6f, box.getHeight() * 0.14f),
                                                  juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    }
}

//==============================================================================
// 线性推子：凹陷轨道槽 + 青蓝填充 + 精致拇指（竖推子为混音台推子帽样式）

void SonahostLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y,
                                            int width, int height,
                                            float sliderPos, float minSliderPos,
                                            float maxSliderPos,
                                            juce::Slider::SliderStyle style,
                                            juce::Slider& slider)
{
    const bool enabled = slider.isEnabled();
    const bool isVertical = style == juce::Slider::LinearVertical
                            || style == juce::Slider::TwoValueVertical
                            || style == juce::Slider::ThreeValueVertical;
    const bool isBar = style == juce::Slider::LinearBar
                       || style == juce::Slider::LinearBarVertical;
    const bool isTwoValue = style == juce::Slider::TwoValueHorizontal
                            || style == juce::Slider::TwoValueVertical;
    const bool isThreeValue = style == juce::Slider::ThreeValueHorizontal
                              || style == juce::Slider::ThreeValueVertical;

    auto fillColour = slider.findColour (juce::Slider::trackColourId);
    auto thumbColour = slider.findColour (juce::Slider::thumbColourId);
    if (! enabled)
    {
        fillColour = disabledColour (fillColour);
        thumbColour = theme::textDisabled;
    }

    auto area = juce::Rectangle<float> ((float) x, (float) y,
                                        (float) width, (float) height);

    //--- 条形（LinearBar）：整条即进度填充 ------------------------------------
    if (isBar)
    {
        auto bar = area.reduced (1.0f);
        const float radius = jmin (5.0f, (isVertical ? bar.getWidth()
                                                     : bar.getHeight()) * 0.5f);
        fillVerticalGradient (g, bar, theme::panelInset.darker (0.06f),
                              theme::panelInset.brighter (0.04f), radius);
        strokeRounded (g, bar, theme::outlineSoft, radius);

        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (roundedPath (bar.reduced (1.0f), radius));
        g.setGradientFill (juce::ColourGradient (fillColour.brighter (0.15f),
                                                 bar.getX(), bar.getY(),
                                                 fillColour.darker (0.10f),
                                                 isVertical ? bar.getX() : bar.getRight(),
                                                 isVertical ? bar.getBottom() : bar.getY(),
                                                 false));
        if (style == juce::Slider::LinearBarVertical)
            g.fillRect (bar.getX(), sliderPos, bar.getWidth(),
                        bar.getBottom() - sliderPos);
        else
            g.fillRect (bar.getX(), bar.getY(), sliderPos - bar.getX(),
                        bar.getHeight());
        return;
    }

    //--- 轨道槽 -----------------------------------------------------------------
    const float trackThickness = 4.0f;
    const float centreX = area.getCentreX();
    const float centreY = area.getCentreY();

    juce::Rectangle<float> track;
    if (isVertical)
        track = { centreX - trackThickness * 0.5f, area.getY() + 2.0f,
                  trackThickness, area.getHeight() - 4.0f };
    else
        track = { area.getX() + 2.0f, centreY - trackThickness * 0.5f,
                  area.getWidth() - 4.0f, trackThickness };

    g.setColour (theme::panelInset);
    g.fillRoundedRectangle (track, trackThickness * 0.5f);
    strokeRounded (g, track, theme::outlineSoft, trackThickness * 0.5f);

    // 双极性范围（如声像 -1..1、增益 ±dB）在中心画刻度点
    const bool isBipolar = slider.getMinimum() < 0.0
                           && std::abs (slider.getMinimum() + slider.getMaximum()) < 1.0e-9;
    if (isBipolar && ! isTwoValue && ! isThreeValue)
    {
        g.setColour (theme::outlineStrong);
        if (isVertical)
            g.fillRect (centreX - 5.0f, centreY - 0.5f, 10.0f, 1.0f);
        else
            g.fillRect (centreX - 0.5f, centreY - 5.0f, 1.0f, 10.0f);
    }

    //--- 填充段 -----------------------------------------------------------------
    float fillStart, fillEnd;
    if (isTwoValue || isThreeValue)
    {
        fillStart = jmin (minSliderPos, maxSliderPos);
        fillEnd = jmax (minSliderPos, maxSliderPos);
    }
    else if (isBipolar)
    {
        const float centrePos = isVertical ? centreY : centreX;
        fillStart = jmin (centrePos, sliderPos);
        fillEnd = jmax (centrePos, sliderPos);
    }
    else if (isVertical)
    {
        fillStart = sliderPos;
        fillEnd = track.getBottom();
    }
    else
    {
        fillStart = track.getX();
        fillEnd = sliderPos;
    }

    if (fillEnd > fillStart)
    {
        juce::Rectangle<float> fill = isVertical
            ? juce::Rectangle<float> (track.getX(), fillStart,
                                      track.getWidth(), fillEnd - fillStart)
            : juce::Rectangle<float> (fillStart, track.getY(),
                                      fillEnd - fillStart, track.getHeight());
        g.setGradientFill (juce::ColourGradient (
            fillColour.brighter (0.18f), fill.getX(), fill.getY(),
            fillColour.darker (0.08f),
            isVertical ? fill.getX() : fill.getRight(),
            isVertical ? fill.getBottom() : fill.getY(), false));
        g.fillRoundedRectangle (fill, trackThickness * 0.5f);
    }

    //--- 拇指 -------------------------------------------------------------------
    auto drawThumb = [&] (float pos, bool isMainThumb)
    {
        if (isVertical)
        {
            // 混音台推子帽：横宽帽体 + 中央刻线
            const float capW = jmin (26.0f, area.getWidth() - 2.0f);
            const float capH = isMainThumb ? 15.0f : 11.0f;
            auto cap = juce::Rectangle<float> (centreX - capW * 0.5f,
                                               pos - capH * 0.5f, capW, capH);
            drawSoftShadow (g, roundedPath (cap, 3.5f), 0.45f, 5, 2);
            fillControlFace (g, cap, theme::controlHover, 3.5f);
            strokeRounded (g, cap, theme::outlineStrong, 3.5f);
            g.setColour (enabled ? theme::accentBright : theme::textDisabled);
            g.fillRect (cap.getX() + 3.0f, pos - 1.0f, cap.getWidth() - 6.0f, 2.0f);
        }
        else
        {
            const float diameter = isMainThumb ? 16.0f : 12.0f;
            auto knob = juce::Rectangle<float> (pos - diameter * 0.5f,
                                                centreY - diameter * 0.5f,
                                                diameter, diameter);
            drawSoftShadow (g, roundedPath (knob, diameter * 0.5f), 0.45f, 5, 2);
            fillVerticalGradient (g, knob, thumbColour,
                                  thumbColour.darker (0.22f), diameter * 0.5f);
            strokeRounded (g, knob, juce::Colours::black.withAlpha (0.35f),
                           diameter * 0.5f);
            // 中心小点
            g.setColour (enabled ? theme::accentDeep : theme::textDisabled);
            g.fillEllipse (knob.withSizeKeepingCentre (4.0f, 4.0f));
        }
    };

    if (isTwoValue)
    {
        drawThumb (minSliderPos, false);
        drawThumb (maxSliderPos, false);
    }
    else if (isThreeValue)
    {
        drawThumb (minSliderPos, false);
        drawThumb (maxSliderPos, false);
        drawThumb (sliderPos, true);
    }
    else
    {
        drawThumb (sliderPos, true);
    }
}

int SonahostLookAndFeel::getSliderThumbRadius (juce::Slider& slider)
{
    const auto style = slider.getSliderStyle();
    if (style == juce::Slider::LinearBar || style == juce::Slider::LinearBarVertical)
        return 0;
    return 9; // 与上面拇指尺寸（直径 16 / 推子帽高 15）匹配，避免端点裁切
}

juce::Label* SonahostLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (uiFont (12.0f));
    label->setJustificationType (juce::Justification::centred);
    label->setBorderSize (juce::BorderSize<int> (1, 2, 1, 2));
    return label;
}

juce::Font SonahostLookAndFeel::getSliderPopupFont (juce::Slider& /*slider*/)
{
    return uiFont (12.5f, true);
}

int SonahostLookAndFeel::getSliderPopupPlacement (juce::Slider& /*slider*/)
{
    return juce::BubbleComponent::above | juce::BubbleComponent::below;
}

//==============================================================================
// 旋转旋钮：底环弧 + 青蓝值弧 + 渐变旋钮体 + 指示线

void SonahostLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y,
                                            int width, int height,
                                            float sliderPosProportional,
                                            float rotaryStartAngle,
                                            float rotaryEndAngle,
                                            juce::Slider& slider)
{
    const bool enabled = slider.isEnabled();
    auto bounds = juce::Rectangle<float> ((float) x, (float) y,
                                          (float) width, (float) height)
                      .reduced (2.0f);
    const float diameter = jmin (bounds.getWidth(), bounds.getHeight());
    auto square = bounds.withSizeKeepingCentre (diameter, diameter);
    const auto centre = square.getCentre();
    const float arcRadius = diameter * 0.5f - 2.0f;
    const float arcThickness = jmax (2.5f, diameter * 0.07f);

    const float angle = rotaryStartAngle
                        + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    auto pointOnArc = [&] (float a, float r)
    {
        // JUCE 角度约定：0 在正上方，顺时针为正
        return juce::Point<float> (centre.x + r * std::sin (a),
                                   centre.y - r * std::cos (a));
    };

    // 底环（完整行程）
    {
        juce::Path trackArc;
        trackArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (enabled ? slider.findColour (juce::Slider::rotarySliderOutlineColourId)
                             : theme::outlineSoft);
        g.strokePath (trackArc, juce::PathStrokeType (arcThickness,
                                                      juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    // 值弧（双极性从中心画起，如声像旋钮）
    const bool isBipolar = slider.getMinimum() < 0.0
                           && std::abs (slider.getMinimum() + slider.getMaximum()) < 1.0e-9;
    const float valueStartAngle = isBipolar
                                      ? (rotaryStartAngle + rotaryEndAngle) * 0.5f
                                      : rotaryStartAngle;
    if (std::abs (angle - valueStartAngle) > 0.001f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                jmin (valueStartAngle, angle),
                                jmax (valueStartAngle, angle), true);
        auto arcColour = slider.findColour (juce::Slider::rotarySliderFillColourId);
        if (! enabled)
            arcColour = disabledColour (arcColour);
        g.setColour (arcColour);
        g.strokePath (valueArc, juce::PathStrokeType (arcThickness,
                                                      juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    // 起止端点小刻度
    g.setColour (theme::textMuted.withAlpha (enabled ? 0.8f : 0.4f));
    for (float a : { rotaryStartAngle, rotaryEndAngle })
    {
        auto p = pointOnArc (a, arcRadius);
        g.fillEllipse (p.x - 1.2f, p.y - 1.2f, 2.4f, 2.4f);
    }

    // 旋钮体
    const float knobRadius = arcRadius - arcThickness - 3.0f;
    auto knob = juce::Rectangle<float> (centre.x - knobRadius, centre.y - knobRadius,
                                        knobRadius * 2.0f, knobRadius * 2.0f);
    drawSoftShadow (g, roundedPath (knob, knobRadius), 0.45f, 6, 2);
    fillVerticalGradient (g, knob,
                          enabled ? theme::controlHover.brighter (0.08f)
                                  : disabledColour (theme::control),
                          enabled ? theme::controlDown : disabledColour (theme::controlDown),
                          knobRadius);
    strokeRounded (g, knob, theme::outlineStrong, knobRadius);
    drawTopHighlight (g, knob, knobRadius, 0.10f);

    // 指示线（从近中心到边缘）
    const auto inner = pointOnArc (angle, knobRadius * 0.35f);
    const auto outer = pointOnArc (angle, knobRadius - 2.5f);
    g.setColour (enabled ? theme::accentBright : theme::textDisabled);
    g.drawLine (juce::Line<float> (inner, outer),
                jmax (2.0f, diameter * 0.055f));
    g.fillEllipse (outer.x - 1.6f, outer.y - 1.6f, 3.2f, 3.2f);
}

//==============================================================================
// 下拉框：控件面 + 右侧箭头区（分隔线 + 人字箭头），聚焦青蓝描边

namespace
{
    int comboArrowWidth (const juce::ComboBox& box)
    {
        return jmin (24, box.getHeight());
    }
}

void SonahostLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height,
                                        bool isButtonDown, int buttonX, int buttonY,
                                        int buttonW, int buttonH, juce::ComboBox& box)
{
    juce::ignoreUnused (buttonX, buttonY, buttonW, buttonH);
    const bool enabled = box.isEnabled();
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);
    const float radius = jmin (6.0f, bounds.getHeight() * 0.28f);

    auto base = box.findColour (juce::ComboBox::backgroundColourId);
    if (! enabled)
        base = disabledColour (base);
    else if (isButtonDown)
        base = base.darker (0.15f);
    fillControlFace (g, bounds, base, radius);
    drawTopHighlight (g, bounds, radius, 0.07f);

    const bool focused = box.hasKeyboardFocus (false) && enabled;
    strokeRounded (g, bounds,
                   focused ? box.findColour (juce::ComboBox::focusedOutlineColourId)
                           : box.findColour (juce::ComboBox::outlineColourId),
                   radius, focused ? 1.5f : 1.0f);

    // 箭头区
    const float arrowZoneW = (float) comboArrowWidth (box);
    const float dividerX = bounds.getRight() - arrowZoneW;
    g.setColour (theme::outlineSoft);
    g.fillRect (dividerX, bounds.getY() + 5.0f, 1.0f, bounds.getHeight() - 10.0f);

    const float cx = dividerX + arrowZoneW * 0.5f;
    const float cy = bounds.getCentreY();
    juce::Path chevron;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 4.0f, cy - 2.0f);
    auto arrowColour = box.findColour (juce::ComboBox::arrowColourId);
    if (! enabled)
        arrowColour = theme::textDisabled;
    g.setColour (arrowColour);
    g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
}

juce::Font SonahostLookAndFeel::getComboBoxFont (juce::ComboBox& /*box*/)
{
    return uiFont (13.5f);
}

void SonahostLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (9, 1,
                     jmax (10, box.getWidth() - comboArrowWidth (box) - 13),
                     box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

//==============================================================================
// 弹出菜单：抬升面板底、选中项圆角强调填充、勾选标记、快捷键弱化右对齐

void SonahostLookAndFeel::drawPopupMenuBackground (juce::Graphics& g,
                                                   int width, int height)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    // 菜单窗口为不透明矩形，填满全幅并加细描边（圆角会露出窗口底色，故不用）
    fillVerticalGradient (g, bounds, theme::panelRaised.brighter (0.04f),
                          theme::panelRaised.darker (0.05f), 0.0f);
    g.setColour (theme::outline);
    g.drawRect (bounds.reduced (0.5f), 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillRect (1.0f, 1.0f, bounds.getWidth() - 2.0f, 1.0f);
}

void SonahostLookAndFeel::drawPopupMenuItem (juce::Graphics& g,
                                             const juce::Rectangle<int>& area,
                                             bool isSeparator, bool isActive,
                                             bool isHighlighted, bool isTicked,
                                             bool hasSubMenu,
                                             const juce::String& text,
                                             const juce::String& shortcutKeyText,
                                             const juce::Drawable* icon,
                                             const juce::Colour* textColourToUse)
{
    if (isSeparator)
    {
        g.setColour (theme::outlineSoft);
        g.fillRect (area.getX() + 10, area.getCentreY(),
                    area.getWidth() - 20, 1);
        return;
    }

    auto bounds = area.toFloat();
    if (isHighlighted && isActive)
    {
        fillVerticalGradient (g, bounds.reduced (3.0f, 1.5f),
                              theme::selection.brighter (0.10f), theme::selection,
                              5.0f);
    }

    auto textColour = textColourToUse != nullptr
                          ? *textColourToUse
                          : findColour (isHighlighted && isActive
                                            ? juce::PopupMenu::highlightedTextColourId
                                            : juce::PopupMenu::textColourId);
    if (! isActive)
        textColour = theme::textDisabled;

    auto content = area.reduced (8, 0);

    // 勾选标记（左侧固定槽位）
    auto tickArea = content.removeFromLeft (18);
    if (isTicked)
    {
        auto tickBox = tickArea.toFloat().withSizeKeepingCentre (13.0f, 13.0f);
        juce::Path tick;
        tick.startNewSubPath (tickBox.getX() + 2.0f, tickBox.getCentreY());
        tick.lineTo (tickBox.getX() + 5.0f, tickBox.getBottom() - 2.5f);
        tick.lineTo (tickBox.getRight() - 1.5f, tickBox.getY() + 2.5f);
        g.setColour (isActive ? theme::accentBright : theme::textDisabled);
        g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    }

    // 图标
    if (icon != nullptr)
    {
        auto iconArea = content.removeFromLeft (22).reduced (2, 3);
        icon->drawWithin (g, iconArea.toFloat(), juce::Justification::centred,
                          isActive ? 1.0f : 0.4f);
    }

    // 子菜单箭头（右侧）
    if (hasSubMenu)
    {
        auto arrowArea = content.removeFromRight (16).toFloat();
        const float cx = arrowArea.getCentreX();
        const float cy = arrowArea.getCentreY();
        juce::Path chevron;
        chevron.startNewSubPath (cx - 2.0f, cy - 4.0f);
        chevron.lineTo (cx + 2.5f, cy);
        chevron.lineTo (cx - 2.0f, cy + 4.0f);
        g.setColour (textColour.withAlpha (0.75f));
        g.strokePath (chevron, juce::PathStrokeType (1.6f,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
    }

    // 快捷键（右侧弱化）
    if (shortcutKeyText.isNotEmpty())
    {
        auto shortcutArea = content.removeFromRight (
            juce::roundToInt (textWidth (uiFont (12.0f), shortcutKeyText)) + 14);
        g.setFont (uiFont (12.0f));
        g.setColour (isActive ? theme::textMuted : theme::textDisabled);
        g.drawFittedText (shortcutKeyText, shortcutArea,
                          juce::Justification::centredRight, 1, 0.8f);
    }

    g.setFont (getPopupMenuFont());
    g.setColour (textColour);
    g.drawFittedText (text, content, juce::Justification::centredLeft, 1, 0.8f);
}

juce::Font SonahostLookAndFeel::getPopupMenuFont()
{
    return uiFont (13.5f);
}

void SonahostLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text,
                                                     bool isSeparator,
                                                     int standardMenuItemHeight,
                                                     int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 10;
        return;
    }

    idealHeight = jmax (26, standardMenuItemHeight);
    // 左侧勾选槽 + 图标预留 + 文字 + 右侧箭头/快捷键余量
    idealWidth = juce::roundToInt (textWidth (getPopupMenuFont(), text)) + 78;
}

//==============================================================================
// 菜单栏

int SonahostLookAndFeel::getDefaultMenuBarHeight()
{
    return 28;
}

void SonahostLookAndFeel::drawMenuBarBackground (juce::Graphics& g, int width, int height,
                                                 bool /*isMouseOverBar*/,
                                                 juce::MenuBarComponent& menuBar)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    auto base = theme::panel;
    fillVerticalGradient (g, bounds, base.brighter (0.05f), base.darker (0.05f), 0.0f);
    g.setColour (theme::outlineSoft);
    g.fillRect (0.0f, bounds.getBottom() - 1.0f, bounds.getWidth(), 1.0f);
}

void SonahostLookAndFeel::drawMenuBarItem (juce::Graphics& g, int width, int height,
                                           int /*itemIndex*/,
                                           const juce::String& itemText,
                                           bool isMouseOverItem, bool isMenuOpen,
                                           bool /*isMouseOverBar*/,
                                           juce::MenuBarComponent& menuBar)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);

    if (isMenuOpen || isMouseOverItem)
    {
        g.setColour (isMenuOpen ? theme::selection
                                : juce::Colours::white.withAlpha (0.06f));
        g.fillRoundedRectangle (bounds.reduced (2.0f, 3.0f), 5.0f);
    }

    g.setFont (getMenuBarFont (menuBar, 0, itemText));
    g.setColour (isMenuOpen || isMouseOverItem
                     ? theme::textPrimary
                     : theme::textSecondary);
    g.drawFittedText (itemText, bounds.toNearestInt(),
                      juce::Justification::centred, 1, 0.8f);
}

juce::Font SonahostLookAndFeel::getMenuBarFont (juce::MenuBarComponent& /*menuBar*/,
                                                int /*itemIndex*/,
                                                const juce::String& /*itemText*/)
{
    return uiFont (13.5f);
}

//==============================================================================
// 滚动条：细、半透明胶囊拇指，无两端按钮

void SonahostLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& scrollBar,
                                         int x, int y, int width, int height,
                                         bool isScrollbarVertical,
                                         int thumbStartPosition, int thumbSize,
                                         bool isMouseOver, bool isMouseDown)
{
    juce::ignoreUnused (scrollBar);
    auto trackArea = juce::Rectangle<float> ((float) x, (float) y,
                                             (float) width, (float) height);

    // 轨道：极淡底槽，悬停时稍明显
    g.setColour (juce::Colours::white.withAlpha (isMouseOver ? 0.035f : 0.018f));
    g.fillRoundedRectangle (trackArea.reduced (isScrollbarVertical ? 2.5f : 0.0f,
                                               isScrollbarVertical ? 0.0f : 2.5f),
                            3.0f);

    if (thumbSize <= 0)
        return;

    juce::Rectangle<float> thumb;
    if (isScrollbarVertical)
        thumb = { trackArea.getX() + 2.0f, (float) thumbStartPosition,
                  trackArea.getWidth() - 4.0f, (float) thumbSize };
    else
        thumb = { (float) thumbStartPosition, trackArea.getY() + 2.0f,
                  (float) thumbSize, trackArea.getHeight() - 4.0f };

    auto colour = findColour (juce::ScrollBar::thumbColourId);
    const float alpha = isMouseDown ? 0.95f : (isMouseOver ? 0.80f : 0.55f);
    if (isMouseDown || isMouseOver)
        colour = colour.brighter (0.15f);
    g.setColour (colour.withAlpha (alpha));
    g.fillRoundedRectangle (thumb, jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

void SonahostLookAndFeel::drawScrollbarButton (juce::Graphics& g,
                                               juce::ScrollBar& /*scrollBar*/,
                                               int width, int height,
                                               int buttonDirection,
                                               bool /*isScrollbarVertical*/,
                                               bool isMouseOverButton,
                                               bool /*isMouseDown*/)
{
    // getScrollbarButtonSize 返回 0 时不会走到这里；保留小箭头以防外部强制启用按钮。
    // buttonDirection: 0=上 1=右 2=下 3=左
    const float cx = (float) width * 0.5f;
    const float cy = (float) height * 0.5f;
    juce::Path arrow;
    switch (buttonDirection)
    {
        case 0: arrow.addTriangle (cx - 3.5f, cy + 2.0f, cx + 3.5f, cy + 2.0f, cx, cy - 2.5f); break;
        case 1: arrow.addTriangle (cx - 2.0f, cy - 3.5f, cx - 2.0f, cy + 3.5f, cx + 2.5f, cy); break;
        case 2: arrow.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 2.5f); break;
        default: arrow.addTriangle (cx + 2.0f, cy - 3.5f, cx + 2.0f, cy + 3.5f, cx - 2.5f, cy); break;
    }
    g.setColour (theme::textSecondary.withAlpha (isMouseOverButton ? 0.95f : 0.55f));
    g.fillPath (arrow);
}

int SonahostLookAndFeel::getDefaultScrollbarWidth()
{
    return 11;
}

int SonahostLookAndFeel::getMinimumScrollbarThumbSize (juce::ScrollBar& /*scrollBar*/)
{
    return 28;
}

int SonahostLookAndFeel::getScrollbarButtonSize (juce::ScrollBar& /*scrollBar*/)
{
    return 0; // 现代 DAW 风格：无两端箭头按钮
}

//==============================================================================
// 标签 / 文本框

void SonahostLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    const auto background = label.findColour (juce::Label::backgroundColourId);
    if (! background.isTransparent())
        g.fillAll (background);

    if (! label.isBeingEdited())
    {
        auto colour = label.findColour (juce::Label::textColourId);
        if (! label.isEnabled())
            colour = theme::textDisabled;

        g.setColour (colour);
        g.setFont (getLabelFont (label));
        auto textArea = label.getBorderSize().subtractedFrom (label.getLocalBounds());
        g.drawFittedText (label.getText(), textArea,
                          label.getJustificationType(),
                          jmax (1, (int) ((float) textArea.getHeight()
                                          / label.getFont().getHeight())),
                          label.getMinimumHorizontalScale());
    }

    const auto outlineColour = label.findColour (juce::Label::outlineColourId);
    if (! outlineColour.isTransparent())
    {
        g.setColour (outlineColour);
        g.drawRect (label.getLocalBounds(), 1);
    }
}

juce::Font SonahostLookAndFeel::getLabelFont (juce::Label& label)
{
    return label.getFont(); // 尊重主界面设置的标题/正文字号层级
}

void SonahostLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height,
                                                    juce::TextEditor& editor)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);
    const float radius = jmin (6.0f, bounds.getHeight() * 0.28f);
    auto base = editor.findColour (juce::TextEditor::backgroundColourId);
    if (! editor.isEnabled())
        base = disabledColour (base);
    // 输入框为凹陷面：上暗下微亮
    fillVerticalGradient (g, bounds, base.darker (0.08f), base.brighter (0.04f), radius);
}

void SonahostLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height,
                                                 juce::TextEditor& editor)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);
    const float radius = jmin (6.0f, bounds.getHeight() * 0.28f);
    const bool focused = editor.hasKeyboardFocus (true) && editor.isEnabled();

    if (focused)
    {
        // 外发光 + 青蓝描边
        g.setColour (theme::accent.withAlpha (0.25f));
        g.drawRoundedRectangle (bounds.expanded (1.0f), radius + 1.0f, 2.5f);
        strokeRounded (g, bounds,
                       editor.findColour (juce::TextEditor::focusedOutlineColourId),
                       radius, 1.2f);
    }
    else
    {
        auto colour = editor.findColour (juce::TextEditor::outlineColourId);
        if (! editor.isEnabled())
            colour = colour.withAlpha (0.5f);
        strokeRounded (g, bounds, colour, radius);
    }
}

//==============================================================================
// 页签：选中页抬升 + 青蓝顶线，未选中弱化，悬停提亮

void SonahostLookAndFeel::drawTabButton (juce::TabBarButton& button, juce::Graphics& g,
                                         bool isMouseOver, bool /*isMouseDown*/)
{
    auto& bar = button.getTabbedButtonBar();
    const auto orientation = bar.getOrientation();
    const bool isFront = button.isFrontTab();
    const bool enabled = button.isEnabled();

    auto bounds = button.getLocalBounds().toFloat();
    // 页签之间留 2px 间隙；贴内容一侧不缩进，与内容面板衔接
    switch (orientation)
    {
        case juce::TabbedButtonBar::TabsAtTop:
            bounds = bounds.reduced (1.0f, 0.0f).withTrimmedTop (3.0f); break;
        case juce::TabbedButtonBar::TabsAtBottom:
            bounds = bounds.reduced (1.0f, 0.0f).withTrimmedBottom (3.0f); break;
        case juce::TabbedButtonBar::TabsAtLeft:
            bounds = bounds.reduced (0.0f, 1.0f).withTrimmedLeft (3.0f); break;
        case juce::TabbedButtonBar::TabsAtRight:
            bounds = bounds.reduced (0.0f, 1.0f).withTrimmedRight (3.0f); break;
    }
    const float radius = 6.0f;

    // 贴内容侧直角、远离内容侧圆角
    juce::Path path;
    const bool roundTop    = orientation == juce::TabbedButtonBar::TabsAtTop;
    const bool roundBottom = orientation == juce::TabbedButtonBar::TabsAtBottom;
    const bool roundLeft   = orientation == juce::TabbedButtonBar::TabsAtLeft;
    const bool roundRight  = orientation == juce::TabbedButtonBar::TabsAtRight;
    path.addRoundedRectangle (bounds.getX(), bounds.getY(),
                              bounds.getWidth(), bounds.getHeight(), radius, radius,
                              roundTop || roundLeft, roundTop || roundRight,
                              roundBottom || roundLeft, roundBottom || roundRight);

    if (isFront)
    {
        g.setGradientFill (juce::ColourGradient (
            theme::panelRaised.brighter (0.05f), bounds.getX(), bounds.getY(),
            theme::panelRaised.darker (0.03f), bounds.getX(), bounds.getBottom(),
            false));
        g.fillPath (path);
        g.setColour (theme::outlineSoft);
        g.strokePath (path, juce::PathStrokeType (1.0f));

        // 强调线（远离内容的一侧）
        g.setColour (theme::accent);
        switch (orientation)
        {
            case juce::TabbedButtonBar::TabsAtTop:
                g.fillRect (bounds.getX() + radius, bounds.getY(),
                            bounds.getWidth() - radius * 2.0f, 2.0f); break;
            case juce::TabbedButtonBar::TabsAtBottom:
                g.fillRect (bounds.getX() + radius, bounds.getBottom() - 2.0f,
                            bounds.getWidth() - radius * 2.0f, 2.0f); break;
            case juce::TabbedButtonBar::TabsAtLeft:
                g.fillRect (bounds.getX(), bounds.getY() + radius,
                            2.0f, bounds.getHeight() - radius * 2.0f); break;
            case juce::TabbedButtonBar::TabsAtRight:
                g.fillRect (bounds.getRight() - 2.0f, bounds.getY() + radius,
                            2.0f, bounds.getHeight() - radius * 2.0f); break;
        }
    }
    else if (isMouseOver && enabled)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillPath (path);
    }

    // 文字（竖排页签旋转 -90 度）
    const auto font = getTabButtonFont (button, (float) button.getHeight());
    auto textColour = isFront ? theme::textPrimary : theme::textSecondary;
    if (! enabled)
        textColour = theme::textDisabled;
    else if (isMouseOver && ! isFront)
        textColour = theme::textPrimary;

    g.setFont (font);
    g.setColour (textColour);

    if (orientation == juce::TabbedButtonBar::TabsAtLeft
        || orientation == juce::TabbedButtonBar::TabsAtRight)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::rotation (
                            -juce::MathConstants<float>::halfPi,
                            bounds.getCentreX(), bounds.getCentreY()));
        auto rotated = juce::Rectangle<float> (0.0f, 0.0f,
                                               bounds.getHeight(), bounds.getWidth())
                           .withCentre (bounds.getCentre());
        g.drawFittedText (button.getButtonText(), rotated.toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);
    }
    else
    {
        g.drawFittedText (button.getButtonText(),
                          bounds.reduced (8.0f, 0.0f).toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);
    }
}

void SonahostLookAndFeel::drawTabAreaBehindFrontButton (juce::TabbedButtonBar& bar,
                                                        juce::Graphics& g, int w, int h)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h);
    g.setColour (theme::background);
    g.fillRect (bounds);

    // 与内容面板的分隔线
    g.setColour (theme::outlineSoft);
    switch (bar.getOrientation())
    {
        case juce::TabbedButtonBar::TabsAtTop:
            g.fillRect (0.0f, bounds.getBottom() - 1.0f, bounds.getWidth(), 1.0f); break;
        case juce::TabbedButtonBar::TabsAtBottom:
            g.fillRect (0.0f, 0.0f, bounds.getWidth(), 1.0f); break;
        case juce::TabbedButtonBar::TabsAtLeft:
            g.fillRect (bounds.getRight() - 1.0f, 0.0f, 1.0f, bounds.getHeight()); break;
        case juce::TabbedButtonBar::TabsAtRight:
            g.fillRect (0.0f, 0.0f, 1.0f, bounds.getHeight()); break;
    }
}

int SonahostLookAndFeel::getTabButtonBestWidth (juce::TabBarButton& button, int tabDepth)
{
    const auto font = getTabButtonFont (button, (float) tabDepth);
    const int textW = juce::roundToInt (textWidth (font, button.getButtonText()));
    return jlimit (64, 220, textW + 32);
}

int SonahostLookAndFeel::getTabButtonOverlap (int /*tabDepth*/)
{
    return 0; // 间隙由 drawTabButton 内缩进实现
}

juce::Font SonahostLookAndFeel::getTabButtonFont (juce::TabBarButton& button, float height)
{
    return uiFont (jlimit (11.5f, 14.0f, height * 0.44f), button.isFrontTab());
}

//==============================================================================
// 工具提示

namespace
{
    juce::TextLayout layoutTooltipText (const juce::String& text, float maxWidth)
    {
        juce::AttributedString attributed;
        attributed.setJustification (juce::Justification::centredLeft);
        attributed.append (text, uiFont (12.5f), theme::textPrimary);
        juce::TextLayout layout;
        layout.createLayout (attributed, maxWidth);
        return layout;
    }
}

void SonahostLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text,
                                       int width, int height)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);
    const float radius = 6.0f;
    drawSoftShadow (g, roundedPath (bounds, radius), 0.45f, 8, 3);
    fillVerticalGradient (g, bounds, theme::panelRaised.brighter (0.06f),
                          theme::panelRaised.darker (0.04f), radius);
    strokeRounded (g, bounds, theme::outline, radius);

    auto layout = layoutTooltipText (text, bounds.getWidth() - 18.0f);
    layout.draw (g, bounds.reduced (9.0f, 6.0f));
}

juce::Rectangle<int> SonahostLookAndFeel::getTooltipBounds (const juce::String& tipText,
                                                            juce::Point<int> screenPos,
                                                            juce::Rectangle<int> parentArea)
{
    auto layout = layoutTooltipText (tipText, 380.0f);
    const int w = juce::roundToInt (layout.getWidth()) + 20;
    const int h = juce::roundToInt (layout.getHeight()) + 14;

    juce::Rectangle<int> bounds (screenPos.x + 14, screenPos.y + 20, w, h);
    if (bounds.getBottom() > parentArea.getBottom())
        bounds.setY (screenPos.y - h - 10); // 下方放不下则翻到光标上方
    return bounds.constrainedWithin (parentArea);
}

//==============================================================================
// 进度条：凹陷槽 + 青蓝渐变填充；不确定进度为滑动光段

void SonahostLookAndFeel::drawProgressBar (juce::Graphics& g, juce::ProgressBar& bar,
                                           int width, int height, double progress,
                                           const juce::String& textToShow)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height)
                      .reduced (0.5f);
    const float radius = jmin (6.0f, bounds.getHeight() * 0.5f);

    fillVerticalGradient (g, bounds,
                          bar.findColour (juce::ProgressBar::backgroundColourId)
                              .darker (0.06f),
                          bar.findColour (juce::ProgressBar::backgroundColourId)
                              .brighter (0.04f),
                          radius);
    strokeRounded (g, bounds, theme::outlineSoft, radius);

    auto foreground = bar.findColour (juce::ProgressBar::foregroundColourId);
    auto inner = bounds.reduced (1.5f);
    const float innerRadius = jmax (2.0f, radius - 1.5f);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (roundedPath (inner, innerRadius));
    g.setGradientFill (juce::ColourGradient (foreground.brighter (0.20f),
                                             inner.getX(), inner.getY(),
                                             foreground.darker (0.08f),
                                             inner.getRight(), inner.getY(), false));

    if (progress >= 0.0)
    {
        const float fillWidth = inner.getWidth()
                                * (float) jlimit (0.0, 1.0, progress);
        if (fillWidth > 0.5f)
            g.fillRect (inner.getX(), inner.getY(), fillWidth, inner.getHeight());
    }
    else
    {
        // 不确定进度：光段来回滑动（ProgressBar 自带定时重绘驱动）
        const float segmentWidth = inner.getWidth() * 0.32f;
        const double phase = (double) (juce::Time::getMillisecondCounter() % 1400)
                             / 1400.0;
        const float travel = inner.getWidth() + segmentWidth;
        const float segmentX = inner.getX() - segmentWidth
                               + (float) phase * travel;
        g.fillRect (segmentX, inner.getY(), segmentWidth, inner.getHeight());
    }

    if (textToShow.isNotEmpty())
    {
        g.setFont (uiFont (jlimit (10.5f, 13.0f, bounds.getHeight() * 0.55f), true));
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawFittedText (textToShow, bounds.translated (0.0f, 1.0f).toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);
        g.setColour (theme::textPrimary);
        g.drawFittedText (textToShow, bounds.toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);
    }
}

//==============================================================================
// 警告 / 确认对话框

void SonahostLookAndFeel::drawAlertBox (juce::Graphics& g, juce::AlertWindow& alertWindow,
                                        const juce::Rectangle<int>& textArea,
                                        juce::TextLayout& textLayout)
{
    auto bounds = alertWindow.getLocalBounds().toFloat();
    fillVerticalGradient (g, bounds, theme::panelRaised.brighter (0.04f),
                          theme::panelRaised.darker (0.05f), 0.0f);
    g.setColour (theme::outline);
    g.drawRect (bounds.reduced (0.5f), 1.0f);
    // 顶部强调细线
    g.setColour (theme::accent.withAlpha (0.8f));
    g.fillRect (0.0f, 0.0f, bounds.getWidth(), 2.0f);

    // 图标（textArea 左侧预留了空间时绘制）
    const auto iconType = alertWindow.getAlertType();
    if (iconType != juce::AlertWindow::NoIcon && textArea.getX() >= 56)
    {
        auto iconArea = juce::Rectangle<float> (18.0f, (float) textArea.getY() + 2.0f,
                                                34.0f, 34.0f);
        juce::Colour ringColour = theme::accent;
        juce::String glyph = "i";
        if (iconType == juce::AlertWindow::WarningIcon)
        {
            ringColour = theme::warning;
            glyph = "!";
        }
        else if (iconType == juce::AlertWindow::QuestionIcon)
        {
            ringColour = theme::accentBright;
            glyph = "?";
        }

        g.setColour (ringColour.withAlpha (0.16f));
        g.fillEllipse (iconArea);
        g.setColour (ringColour);
        g.drawEllipse (iconArea.reduced (1.0f), 2.0f);
        g.setFont (uiFont (19.0f, true));
        g.drawFittedText (glyph, iconArea.toNearestInt(),
                          juce::Justification::centred, 1);
    }

    textLayout.draw (g, textArea.toFloat());
}

juce::Font SonahostLookAndFeel::getAlertWindowFont()
{
    return uiFont (13.5f);
}

juce::Font SonahostLookAndFeel::getAlertWindowMessageFont()
{
    return uiFont (13.5f);
}

juce::Font SonahostLookAndFeel::getAlertWindowTitleFont()
{
    return uiFont (16.0f, true);
}

//==============================================================================
// 窗口背景 / 边框 / 标题栏

void SonahostLookAndFeel::fillResizableWindowBackground (juce::Graphics& g, int w, int h,
                                                         const juce::BorderSize<int>& /*border*/,
                                                         juce::ResizableWindow& window)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h);
    const auto base = window.getBackgroundColour();
    // 极 subtle 的竖直渐变，避免大面积纯色发闷
    fillVerticalGradient (g, bounds, base.brighter (0.025f), base.darker (0.04f), 0.0f);
}

void SonahostLookAndFeel::drawResizableFrame (juce::Graphics& g, int w, int h,
                                              const juce::BorderSize<int>& /*border*/)
{
    g.setColour (theme::outlineSoft);
    g.drawRect (juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h)
                    .reduced (0.5f),
                1.0f);
}

void SonahostLookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h,
                                             bool isMouseOver, bool isMouseDragging)
{
    g.setColour (theme::textMuted.withAlpha (isMouseDragging ? 0.95f
                                             : isMouseOver   ? 0.75f
                                                             : 0.40f));
    // 右下角三条斜线
    for (int i = 0; i < 3; ++i)
    {
        const float offset = 3.0f + (float) i * 4.0f;
        g.drawLine ((float) w - offset, (float) h - 2.0f,
                    (float) w - 2.0f, (float) h - offset, 1.4f);
    }
}

void SonahostLookAndFeel::drawDocumentWindowTitleBar (juce::DocumentWindow& window,
                                                      juce::Graphics& g, int w, int h,
                                                      int titleSpaceX, int titleSpaceW,
                                                      const juce::Image* icon,
                                                      bool drawTitleTextOnLeft)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h);
    fillVerticalGradient (g, bounds, theme::panel.brighter (0.05f),
                          theme::panel.darker (0.04f), 0.0f);
    g.setColour (theme::outlineSoft);
    g.fillRect (0.0f, bounds.getBottom() - 1.0f, bounds.getWidth(), 1.0f);

    int textX = titleSpaceX;
    if (icon != nullptr && drawTitleTextOnLeft)
    {
        const int iconSize = jmin (h - 10, 20);
        g.drawImageWithin (*icon, textX, (h - iconSize) / 2, iconSize, iconSize,
                           juce::RectanglePlacement::centred);
        textX += iconSize + 8;
    }

    g.setFont (uiFont (13.5f, true));
    g.setColour (window.findColour (juce::DocumentWindow::textColourId));
    g.drawFittedText (window.getName(),
                      textX, 0, jmax (10, titleSpaceW - (textX - titleSpaceX)), h,
                      drawTitleTextOnLeft ? juce::Justification::centredLeft
                                          : juce::Justification::centred,
                      1, 0.8f);
}

//==============================================================================
// 分组框：细描边圆角框 + 标题嵌在上沿缺口处

void SonahostLookAndFeel::drawGroupComponentOutline (juce::Graphics& g, int w, int h,
                                                     const juce::String& text,
                                                     const juce::Justification& position,
                                                     juce::GroupComponent& group)
{
    const auto font = uiFont (12.0f, true);
    const float textW = text.isEmpty() ? 0.0f : textWidth (font, text) + 10.0f;
    const float topY = font.getHeight() * 0.5f;
    auto bounds = juce::Rectangle<float> (1.0f, topY, (float) w - 2.0f,
                                          (float) h - topY - 1.0f);
    const float radius = 7.0f;

    float textX = bounds.getX() + 10.0f;
    if (position.testFlags (juce::Justification::horizontallyCentred))
        textX = bounds.getCentreX() - textW * 0.5f;
    else if (position.testFlags (juce::Justification::right))
        textX = bounds.getRight() - 10.0f - textW;

    // 带缺口的圆角框路径（上沿在标题处断开）
    juce::Path path;
    const float gapStart = textX - 3.0f;
    const float gapEnd = textX + textW + 3.0f;
    path.startNewSubPath (gapEnd, bounds.getY());
    path.lineTo (bounds.getRight() - radius, bounds.getY());
    path.quadraticTo (bounds.getRight(), bounds.getY(),
                      bounds.getRight(), bounds.getY() + radius);
    path.lineTo (bounds.getRight(), bounds.getBottom() - radius);
    path.quadraticTo (bounds.getRight(), bounds.getBottom(),
                      bounds.getRight() - radius, bounds.getBottom());
    path.lineTo (bounds.getX() + radius, bounds.getBottom());
    path.quadraticTo (bounds.getX(), bounds.getBottom(),
                      bounds.getX(), bounds.getBottom() - radius);
    path.lineTo (bounds.getX(), bounds.getY() + radius);
    path.quadraticTo (bounds.getX(), bounds.getY(),
                      bounds.getX() + radius, bounds.getY());
    if (gapStart > bounds.getX() + radius)
        path.lineTo (gapStart, bounds.getY());

    g.setColour (group.findColour (juce::GroupComponent::outlineColourId));
    g.strokePath (path, juce::PathStrokeType (1.0f));

    if (text.isNotEmpty())
    {
        g.setFont (font);
        g.setColour (group.findColour (juce::GroupComponent::textColourId));
        g.drawFittedText (text,
                          juce::roundToInt (textX + 5.0f), 0,
                          juce::roundToInt (textW - 10.0f),
                          juce::roundToInt (font.getHeight()),
                          juce::Justification::centredLeft, 1, 0.8f);
    }
}

//==============================================================================
// 树展开按钮 / 表头 / 气泡浮层

void SonahostLookAndFeel::drawTreeviewPlusMinusBox (juce::Graphics& g,
                                                    const juce::Rectangle<float>& area,
                                                    juce::Colour /*backgroundColour*/,
                                                    bool isOpen, bool isMouseOver)
{
    auto box = area.withSizeKeepingCentre (jmin (14.0f, area.getWidth()),
                                           jmin (14.0f, area.getHeight()));
    fillControlFace (g, box, isMouseOver ? theme::controlHover : theme::control, 3.5f);
    strokeRounded (g, box, isMouseOver ? theme::outlineStrong : theme::outline, 3.5f);

    g.setColour (isMouseOver ? theme::accentBright : theme::textSecondary);
    const float inset = 3.5f;
    g.fillRect (box.getX() + inset, box.getCentreY() - 0.75f,
                box.getWidth() - inset * 2.0f, 1.5f);
    if (! isOpen)
        g.fillRect (box.getCentreX() - 0.75f, box.getY() + inset,
                    1.5f, box.getHeight() - inset * 2.0f);
}

void SonahostLookAndFeel::drawTableHeaderBackground (juce::Graphics& g,
                                                     juce::TableHeaderComponent& header)
{
    auto bounds = header.getLocalBounds().toFloat();
    fillVerticalGradient (g, bounds, theme::panelRaised.brighter (0.04f),
                          theme::panelRaised.darker (0.05f), 0.0f);
    g.setColour (theme::outlineSoft);
    g.fillRect (0.0f, bounds.getBottom() - 1.0f, bounds.getWidth(), 1.0f);
}

void SonahostLookAndFeel::drawTableHeaderColumn (juce::Graphics& g,
                                                 juce::TableHeaderComponent& /*header*/,
                                                 const juce::String& columnName,
                                                 int /*columnId*/,
                                                 int width, int height,
                                                 bool isMouseOver, bool isMouseDown,
                                                 int columnFlags)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);

    if (isMouseOver || isMouseDown)
    {
        g.setColour (juce::Colours::white.withAlpha (isMouseDown ? 0.07f : 0.04f));
        g.fillRect (bounds);
    }

    const bool sortedForwards =
        (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
    const bool sortedBackwards =
        (columnFlags & juce::TableHeaderComponent::sortedBackwards) != 0;
    const bool isSorted = sortedForwards || sortedBackwards;

    auto textArea = bounds.reduced (8.0f, 0.0f);
    if (isSorted)
        textArea.removeFromRight (14.0f);

    g.setFont (uiFont (12.0f, true));
    g.setColour (isSorted ? theme::accentBright : theme::textSecondary);
    g.drawFittedText (columnName, textArea.toNearestInt(),
                      juce::Justification::centredLeft, 1, 0.8f);

    if (isSorted)
    {
        const float cx = bounds.getRight() - 11.0f;
        const float cy = bounds.getCentreY();
        juce::Path arrow;
        if (sortedForwards)
            arrow.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 3.0f);
        else
            arrow.addTriangle (cx - 3.5f, cy + 2.0f, cx + 3.5f, cy + 2.0f, cx, cy - 3.0f);
        g.setColour (theme::accentBright);
        g.fillPath (arrow);
    }

    // 列分隔线
    g.setColour (theme::outlineSoft);
    g.fillRect (bounds.getRight() - 1.0f, 4.0f, 1.0f, bounds.getHeight() - 8.0f);
}

void SonahostLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox& /*box*/,
                                                    juce::Graphics& g,
                                                    const juce::Path& path,
                                                    juce::Image& /*cachedImage*/)
{
    drawSoftShadow (g, path, 0.50f, 14, 4);
    g.setColour (theme::panelRaised);
    g.fillPath (path);
    g.setColour (theme::outline);
    g.strokePath (path, juce::PathStrokeType (1.0f));
}

} // namespace sonahost
