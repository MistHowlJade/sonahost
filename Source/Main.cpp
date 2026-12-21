#include <JuceHeader.h>
#include "MainComponent.h"
#include "SelfTest.h"

#include <iostream>

namespace
{

void printHelp()
{
    std::cout
        << "声宿 Sonahost — 内置音色 + VST3 插件宿主（开箱即用，插件为扩展）\n"
        << "用法:\n"
        << "  Sonahost                                    启动图形界面\n"
        << "  Sonahost --self-test <乐器.vst3> <效果.vst3> <输出.wav>\n"
        << "                                              无头自检：加载两个插件、喂 MIDI、离线渲染 WAV 并输出 JSON 报告\n"
        << "  Sonahost --scan <目录或.vst3路径>            无头扫描插件并输出 JSON（损坏插件会报错跳过）\n"
        << "  Sonahost --render-midi <输入.mid> <输出.wav> [音色库.sf2]\n"
        << "                                              用内置音色渲染 MIDI 文件并输出 JSON 报告\n"
        << "  Sonahost --builtin-test <输出.wav> [音色库.sf2]\n"
        << "                                              内置音色逐乐器自检并输出 JSON 报告\n"
        << "  Sonahost --arrangement-test <输入.mid> <输出.wav> [音色库.sf2]\n"
        << "                                              编曲导入分轨+导出自检并输出 JSON 报告\n"
        << "  Sonahost --vocal-test <输出.wav>            修音自检（合成跑调人声验证）\n"
        << "  Sonahost --pianoroll-test <输出.mid>        钢琴卷帘自检（导出 MIDI+渲染事件）\n"
        << "  Sonahost --version                          显示版本\n"
        << "  Sonahost --help                             显示本帮助\n";
}

// 返回 >=0 表示已处理命令行模式（值为退出码），-1 表示启动图形界面。
int runCommandLineMode (const juce::StringArray& args)
{
    if (args.contains ("--help") || args.contains ("-h"))
    {
        printHelp();
        return 0;
    }

    if (args.contains ("--version"))
    {
        std::cout << "Sonahost " << JUCE_APPLICATION_VERSION_STRING << std::endl;
        return 0;
    }

    auto argsAfter = [&args] (const char* flag)
    {
        juce::StringArray result;
        const int index = args.indexOf (flag);
        for (int i = index + 1; i < args.size(); ++i)
            result.add (args[i]);
        return result;
    };

    if (args.contains ("--self-test"))
        return runSelfTest (argsAfter ("--self-test"));
    if (args.contains ("--render-midi"))
        return runRenderMidi (argsAfter ("--render-midi"));
    if (args.contains ("--builtin-test"))
        return runBuiltinTest (argsAfter ("--builtin-test"));
    if (args.contains ("--arrangement-test"))
        return runArrangementTest (argsAfter ("--arrangement-test"));
    if (args.contains ("--vocal-test"))
        return runVocalTest (argsAfter ("--vocal-test"));
    if (args.contains ("--pianoroll-test"))
        return runPianoRollTest (argsAfter ("--pianoroll-test"));

    const int scanIndex = args.indexOf ("--scan");
    if (scanIndex >= 0)
    {
        if (scanIndex + 1 >= args.size())
        {
            std::cout << "{\"ok\":false,\"error\":\"用法: Sonahost --scan <目录或.vst3路径>\"}" << std::endl;
            return 2;
        }
        return runScanTest (args[scanIndex + 1]);
    }

    return -1;
}

} // namespace

class SonahostApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Sonahost"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String&) override
    {
        // 命令行模式（自检/扫描/渲染）：不开窗口，跑完带退出码退出。
        // 入口统一走 START_JUCE_APPLICATION，保证 Windows 下正确生成
        // WinMain 并链接 JUCEApplicationBase::main（juce_gui_basics 提供）。
        const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
        const int cliResult = runCommandLineMode (args);
        if (cliResult >= 0)
        {
            setApplicationReturnValue (cliResult);
            quit();
            return;
        }

        mainWindow = std::make_unique<MainWindow> (juce::String::fromUTF8 ("声宿 Sonahost"));
    }

    void shutdown() override
    {
        mainWindow.reset();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, juce::Colour (0xff14171d), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (SonahostApplication)
