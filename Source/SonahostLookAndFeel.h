#pragma once

#include <JuceHeader.h>

//==============================================================================
// Sonahost 专业 DAW 深色主题
//
// 使用方式（主界面集成时）：
//     sonahost::SonahostLookAndFeel lookAndFeel;
//     juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);   // 或组件 setLookAndFeel
//
// 主界面自绘（轨道头、时间线、钢琴卷帘等）直接取 sonahost::theme 里的
// 颜色常量与辅助函数，保证整套界面配色一致。轨道颜色用 theme::trackColour (index)，
// index 可为任意整数（内部取模），同一轨道在轨道头 / 片段 / 混音台上用同一 index
// 即可保持同色。
//==============================================================================

namespace sonahost::theme
{
    //==========================================================================
    // 基础层次：深空灰底 -> 面板 -> 抬升面板 -> 控件面；凹陷区（时间线、输入框）更暗
    inline const juce::Colour backgroundDeep  { 0xff0c0f14 };  // 最底层（窗口外沿、时间线外）
    inline const juce::Colour background      { 0xff12151c };  // 主背景（深空灰）
    inline const juce::Colour panel           { 0xff181d28 };  // 面板
    inline const juce::Colour panelRaised     { 0xff1f2634 };  // 抬升面板 / 选中页签 / 浮层
    inline const juce::Colour panelInset      { 0xff0f131b };  // 凹陷区（时间线、卷帘、输入框）
    inline const juce::Colour control         { 0xff242c3c };  // 控件面（按钮、下拉框）
    inline const juce::Colour controlHover    { 0xff2c3648 };  // 控件悬停
    inline const juce::Colour controlDown     { 0xff1b2230 };  // 控件按下

    //==========================================================================
    // 描边与分隔线
    inline const juce::Colour outline         { 0xff2d3648 };  // 常规描边
    inline const juce::Colour outlineSoft     { 0xff222a3a };  // 弱分隔线
    inline const juce::Colour outlineStrong   { 0xff3d4a63 };  // 强描边（旋钮环、聚焦前）
    inline const juce::Colour gridLine        { 0xff212938 };  // 时间线 / 卷帘网格线
    inline const juce::Colour gridLineStrong  { 0xff2e394d };  // 小节线等强网格线

    //==========================================================================
    // 文字
    inline const juce::Colour textPrimary     { 0xffe9edf5 };
    inline const juce::Colour textSecondary   { 0xff9aa7bc };
    inline const juce::Colour textMuted       { 0xff66738c };
    inline const juce::Colour textDisabled    { 0xff49536a };
    inline const juce::Colour textOnAccent    { 0xff06222c };  // 强调色底上的深色字

    //==========================================================================
    // 青蓝强调色（主强调：选中、推子填充、旋钮弧、聚焦环）
    inline const juce::Colour accent          { 0xff35b5d6 };
    inline const juce::Colour accentBright    { 0xff63d2ee };
    inline const juce::Colour accentDeep      { 0xff1e7f9c };
    inline const juce::Colour accentFill      { 0xff1c4256 };  // 强调色淡填充（选中行底）
    inline const juce::Colour selection       { 0xff214e66 };  // 列表 / 文本选中底

    //==========================================================================
    // 功能色
    inline const juce::Colour success         { 0xff4cc38a };
    inline const juce::Colour warning         { 0xffe8b34b };
    inline const juce::Colour danger          { 0xffe5534b };
    inline const juce::Colour record          { 0xffe5484d };  // 录音红
    inline const juce::Colour playhead        { 0xfff5c451 };  // 播放头（暖琥珀，与青蓝形成对比）
    inline const juce::Colour waveform        { 0xff8fd8ec };  // 波形默认色
    inline const juce::Colour midiNote        { 0xff35b5d6 };  // MIDI 音符默认色

    //==========================================================================
    // 轨道多彩色板（12 色，低饱和专业配色）。trackColour (index) 任意整数取模。
    inline constexpr int numTrackColours = 12;
    juce::Colour trackColour (int index);

    //==========================================================================
    // 常用取色（与上面常量等价，供主界面画图代码语义化调用）
    juce::Colour backgroundColour();
    juce::Colour panelColour();
    juce::Colour panelRaisedColour();
    juce::Colour panelInsetColour();
    juce::Colour accentColour();
    juce::Colour outlineColour();
    juce::Colour textColour();
    juce::Colour secondaryTextColour();
    juce::Colour selectionColour();
    juce::Colour playheadColour();

    /** 电平表颜色：level01 为 0..1（0 dBFS 约对应 0.85~0.9 由调用方映射），
        绿 -> 黄 -> 红平滑过渡。 */
    juce::Colour meterColour (float level01);

    //==========================================================================
    // 自绘辅助（主界面画轨道头、片段、列表行时复用同一质感）

    /** 抬升面板：微渐变 + 细描边 + 顶部高光线。raised=false 时用普通 panel 色。 */
    void drawPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                    float cornerRadius = 8.0f, bool raised = true);

    /** 凹陷面板：更暗的底 + 内描边，适合时间线、卷帘、波形区。 */
    void drawInsetPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                         float cornerRadius = 6.0f);

    /** ListBox / 列表行背景（LookAndFeel 无行绘制虚函数，在 ListBoxModel::
        drawListBoxItem 里先调用本函数再画行内容）。 */
    void drawListBoxRowBackground (juce::Graphics& g, juce::Rectangle<int> area,
                                   bool isSelected, bool isAlternateRow,
                                   bool isMouseOver = false);
}

//==============================================================================
namespace sonahost
{

class SonahostLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SonahostLookAndFeel();
    ~SonahostLookAndFeel() override = default;

    //==========================================================================
    // 按钮
    void drawButtonBackground (juce::Graphics&, juce::Button&,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&,
                         bool shouldDrawButtonAsHighlighted,
                         bool shouldDrawButtonAsDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    //==========================================================================
    // 开关 / 勾选框
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted,
                           bool shouldDrawButtonAsDown) override;
    void drawTickBox (juce::Graphics&, juce::Component&,
                      float x, float y, float w, float h,
                      bool ticked, bool isEnabled,
                      bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;
    void changeToggleButtonWidthToFitText (juce::ToggleButton&) override;

    //==========================================================================
    // 推子 / 旋钮
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Font getSliderPopupFont (juce::Slider&) override;
    int getSliderPopupPlacement (juce::Slider&) override;

    //==========================================================================
    // 下拉框 / 弹出菜单 / 菜单栏
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu,
                            const juce::String& text,
                            const juce::String& shortcutKeyText,
                            const juce::Drawable* icon,
                            const juce::Colour* textColourToUse) override;
    juce::Font getPopupMenuFont() override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator,
                                    int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;

    int getDefaultMenuBarHeight() override;
    void drawMenuBarBackground (juce::Graphics&, int width, int height,
                                bool isMouseOverBar, juce::MenuBarComponent&) override;
    void drawMenuBarItem (juce::Graphics&, int width, int height, int itemIndex,
                          const juce::String& itemText, bool isMouseOverItem,
                          bool isMenuOpen, bool isMouseOverBar,
                          juce::MenuBarComponent&) override;
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int itemIndex,
                               const juce::String& itemText) override;

    //==========================================================================
    // 滚动条
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y,
                        int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override;
    void drawScrollbarButton (juce::Graphics&, juce::ScrollBar&, int width, int height,
                              int buttonDirection, bool isScrollbarVertical,
                              bool isMouseOverButton, bool isMouseDown) override;
    int getDefaultScrollbarWidth() override;
    int getMinimumScrollbarThumbSize (juce::ScrollBar&) override;
    int getScrollbarButtonSize (juce::ScrollBar&) override;

    //==========================================================================
    // 标签 / 文本框
    void drawLabel (juce::Graphics&, juce::Label&) override;
    juce::Font getLabelFont (juce::Label&) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height,
                                   juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height,
                                juce::TextEditor&) override;

    //==========================================================================
    // 页签
    void drawTabButton (juce::TabBarButton&, juce::Graphics&,
                        bool isMouseOver, bool isMouseDown) override;
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&,
                                       int w, int h) override;
    int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
    int getTabButtonOverlap (int tabDepth) override;
    juce::Font getTabButtonFont (juce::TabBarButton&, float height) override;

    //==========================================================================
    // 提示 / 进度 / 对话框 / 窗口
    void drawTooltip (juce::Graphics&, const juce::String& text,
                      int width, int height) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText,
                                           juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;

    void drawProgressBar (juce::Graphics&, juce::ProgressBar&, int width, int height,
                          double progress, const juce::String& textToShow) override;

    void drawAlertBox (juce::Graphics&, juce::AlertWindow&,
                       const juce::Rectangle<int>& textArea,
                       juce::TextLayout& textLayout) override;
    juce::Font getAlertWindowFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowTitleFont() override;

    void fillResizableWindowBackground (juce::Graphics&, int w, int h,
                                        const juce::BorderSize<int>& border,
                                        juce::ResizableWindow&) override;
    void drawResizableFrame (juce::Graphics&, int w, int h,
                             const juce::BorderSize<int>& border) override;
    void drawCornerResizer (juce::Graphics&, int w, int h,
                            bool isMouseOver, bool isMouseDragging) override;
    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&,
                                     int w, int h, int titleSpaceX, int titleSpaceW,
                                     const juce::Image* icon,
                                     bool drawTitleTextOnLeft) override;

    //==========================================================================
    // 分组框 / 树 / 表头 / 气泡浮层
    void drawGroupComponentOutline (juce::Graphics&, int w, int h,
                                    const juce::String& text,
                                    const juce::Justification& position,
                                    juce::GroupComponent&) override;
    void drawTreeviewPlusMinusBox (juce::Graphics&,
                                   const juce::Rectangle<float>& area,
                                   juce::Colour backgroundColour,
                                   bool isOpen, bool isMouseOver) override;
    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&,
                                const juce::String& columnName, int columnId,
                                int width, int height, bool isMouseOver, bool isMouseDown,
                                int columnFlags) override;
    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&,
                                   const juce::Path& path,
                                   juce::Image& cachedImage) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SonahostLookAndFeel)
};

} // namespace sonahost
