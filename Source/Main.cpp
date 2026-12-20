#include <JuceHeader.h>
#include "MainComponent.h"
#include "SelfTest.h"

#include <iostream>

class SonahostApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Sonahost"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String&) override
    {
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

namespace
{

void printHelp()
{
    std::cout
        << "声宿 Sonahost — VST3 插件宿主\n"
        << "用法:\n"
        << "  Sonahost                                    启动图形界面\n"
        << "  Sonahost --self-test <乐器.vst3> <效果.vst3> <输出.wav>\n"
        << "                                              无头自检：加载两个插件、喂 MIDI、离线渲染 WAV 并输出 JSON 报告\n"
        << "  Sonahost --scan <目录或.vst3路径>            无头扫描插件并输出 JSON（损坏插件会报错跳过）\n"
        << "  Sonahost --version                          显示版本\n"
        << "  Sonahost --help                             显示本帮助\n";
}

} // namespace

int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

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

    const int selfTestIndex = args.indexOf ("--self-test");
    const int scanIndex = args.indexOf ("--scan");

    if (selfTestIndex >= 0 || scanIndex >= 0)
    {
        // 无头模式：只初始化消息管理器，不开窗口
        juce::ScopedJuceInitialiser_GUI juceInitialiser;

        if (selfTestIndex >= 0)
        {
            juce::StringArray testArgs;
            for (int i = selfTestIndex + 1; i < args.size(); ++i)
                testArgs.add (args[i]);
            return runSelfTest (testArgs);
        }

        if (scanIndex + 1 >= args.size())
        {
            std::cout << "{\"ok\":false,\"error\":\"用法: Sonahost --scan <目录或.vst3路径>\"}" << std::endl;
            return 2;
        }
        return runScanTest (args[scanIndex + 1]);
    }

    juce::JUCEApplicationBase::createInstance = [] () -> juce::JUCEApplicationBase*
    {
        return new SonahostApplication();
    };
    return juce::JUCEApplicationBase::main (argc, const_cast<const char**> (argv));
}
