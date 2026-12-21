# 声宿 Sonahost

一款**开箱自带音色**、也能挂载真实 VST3 插件的桌面音乐宿主软件（C++ + JUCE），Windows / macOS / Linux 三平台。

**没有插件、没有采样库也能直接用**：软件内置完整采样音色库（FluidR3 GM，128 件乐器+多套鼓组，189 个 preset 全部可选），打开就是内置钢琴，弹键盘即出声。VST3 插件是扩展，不是必需品——有了再挂，没有也不影响演奏和编曲。
仓库：https://github.com/MistHowlJade/sonahost

设计取向：**音质与完整度优先**（按最佳方案，不抠包体积）。只保留 hosting/GUI/audio 必需模块（无 webview、无 curl）；完整 FluidR3 GM 音色库（约 142MB）随包分发，音频线程零分配、零锁阻塞，插件扫描带缓存与增量（二次启动不重扫），界面无重型动画，电平表只刷新顶部一小块。

打开软件 → 内置钢琴直接弹（左侧乐器库 189 件搜索/分类/收藏，单击试听选用）→ 钢琴卷帘写旋律或导入 MIDI 编曲 → 人声修音 → 想扩展再扫描 VST3 插件挂进效果链 → 录音导出 WAV。

## 功能

- **内置音色库（开箱即用，v0.3.0 全放开）**：完整 FluidR3 GM 采样库随包分发（`soundbank/sonahost.sf2`，约 142MB），**189 个 preset 全部在界面可选**（GM 128 件 + 变体音色 + 31 套鼓组），左侧乐器库按 17 类分类浏览、中文/英文搜索、星标收藏（持久保存）、单击试听选用、右键菜单；乐器槽「加载」菜单同样按分类列全部乐器。自带混响。源码构建时用 `tools/fetch_soundbank.py` 获取（`--lite` 可生成约 26MB 精简版）。
- **钢琴卷帘（v0.3.0）**：4 小节循环编辑，左键添加/拖动/拉长、右键删除、吸附 0.25 拍、撤销重做（Ctrl+Z/Y）、双击试听、滚轮滚动、Ctrl+滚轮缩放；用当前内置乐器循环播放，导出 MIDI / WAV；预置原创示例旋律，工程文件保存卷帘音符。
- **人声修音（v0.3.0）**：离线修音，选单人声干声 WAV → 选调性（大调/小调）与修正强度 → 基频检测吸附调内最近音、保时长移调导出，报告修正前后中位偏差（音分）。伴奏与人声混在一起的音频不适合修。
- **界面与交互（v0.3.0）**：借鉴 FL Studio / Ableton Live / Logic Pro / Cubase / Studio One 分区——顶部走带栏、左侧浏览器（乐器/VST3 页签）、中央编辑区（编曲/卷帘/修音页签）、右侧检查器插件链、底部键盘；深色专业主题、轨道配色、电平表；快捷键：空格播放/停、F7 卷帘、F8 搜乐器、F9 编曲、R 录音、Ctrl+S 保存。
- **编曲 A-B 循环（v0.3.0）**：播放中设循环起点/终点，自动跳回循环段练习。
- **多轨编曲**：导入 MIDI 文件，按通道分轨用内置音色播放；走带播放/停止/循环/进度拖动，每轨混音台（音量/声像/静音），可过效果链录音，可一键导出整首伴奏 WAV。

- **插件扫描**：一键扫描各平台标准 VST3 目录，也可自选文件夹；扫描结果按乐器/效果分类列出（名称、厂商、类别）。损坏或加载失败的插件会被隔离跳过并报错，不会拖垮宿主（JUCE KnownPluginList + dead man's pedal 机制）。插件列表缓存到用户配置目录，下次打开不用重扫。
- **插件链**：1 个乐器槽 + 4 个效果槽串联，每槽可加载/替换/旁通/移除，可打开插件自带编辑器窗口（插件没有编辑器时自动用通用参数编辑器）。
- **演奏**：屏幕 MIDI 键盘（鼠标点击）、电脑键盘映射（A W S E D F T G Y H U J K…，Z/X 切八度）、真实 MIDI 输入设备选择。
- **音频设备**：内置音频设置界面（设备、采样率、缓冲大小）。Windows 上使用 WASAPI（ASIO 需要 Steinberg ASIO SDK 授权，暂未包含，见「已知限制」）。没有音频设备时软件不会崩溃，插件扫描/加载照常。
- **音频输入直通**：内置音色选「无（音频输入直通）」时，麦克风/线路输入直通效果链，方便人声过效果录音。
- **录音**：一键把主输出录成 WAV（24-bit），保存在系统音乐目录的 `Sonahost` 文件夹，文件名带时间戳；顶部有实时电平表。
- **工程保存/读取**：保存插件链、每个插件的内部状态、旁通状态、BPM、主增益到 `.sonahost` 工程文件；打开时若有插件缺失，会明确列出是哪一个，不会静默失败。
- **自制测试插件**：附带两个真实 VST3 插件源码（合成器乐器 + 延迟效果），编译后可直接挂进宿主验证，也可当作自己写插件的起点。

## 各平台 VST3 标准目录

| 平台 | 目录 |
| --- | --- |
| Windows | `C:\Program Files\Common Files\VST3` |
| macOS | `/Library/Audio/Plug-Ins/VST3`、`~/Library/Audio/Plug-Ins/VST3` |
| Linux | `~/.vst3`、`/usr/lib/vst3`、`/usr/local/lib/vst3` |

把你的 `.vst3` 插件放进对应目录，点「扫描标准目录」即可；放在别处就用「扫描文件夹…」。

## 快速上手

1. 打开声宿，内置钢琴已就绪，直接弹底部键盘或电脑键盘（A-K）出声；左侧乐器库搜索或按分类选 189 件乐器（单击试听选用，点星收藏）。
2. 想用自己的插件：点「扫描标准目录」，在左侧列表双击乐器插件（蓝色标记）进乐器槽（自动替换内置音色，移除后自动回到内置钢琴）；双击效果插件（绿色标记）进效果槽。也可以点每个槽的「加载」按钮选。
3. 点槽位「打开界面」调插件参数；「旁通」可临时关掉某个插件对比听。
4. 用底部键盘或电脑键盘弹奏；有 MIDI 键盘的话在顶部「MIDI 输入」里选设备。
5. 点红色「● 录音」开始录主输出，再点一次停止，WAV 在音乐目录 `Sonahost` 文件夹里。
6. 「保存工程」把当前插件链和参数存下来，下次「打开工程」恢复。

## 命令行模式

```bash
# 无头自检：真实加载乐器+效果两个 VST3，喂 MIDI 离线渲染 WAV，输出 JSON 报告
Sonahost --self-test <乐器.vst3> <效果.vst3> <输出.wav>

# 无头扫描：扫描目录或单个 .vst3，输出 JSON；损坏插件报错跳过、不崩溃
Sonahost --scan <目录或.vst3路径>

# 用内置音色渲染 MIDI 文件（多通道、按 program change 选音色），输出 JSON
Sonahost --render-midi <输入.mid> <输出.wav> [音色库.sf2]

# 内置音色逐乐器自检（189 件逐个渲染验非静音），输出 JSON
Sonahost --builtin-test <输出.wav> [音色库.sf2]

# 修音自检（合成跑调人声验证偏差下降）/ 卷帘自检（导出 MIDI+渲染事件）
Sonahost --vocal-test <输出.wav>
Sonahost --pianoroll-test <输出.mid>

Sonahost --version
Sonahost --help
```

## 从源码构建

需要 CMake ≥ 3.22、C++17 编译器。JUCE 8.0.15 由 CMake FetchContent 自动拉取（首次构建需要联网）。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 3
```

内置音色库（源码仓库不放 142MB 的 .sf2 二进制——超过 GitHub 单文件限制，走 Release 附件随包分发；源码构建用脚本获取）：

```bash
python3 tools/fetch_soundbank.py          # 获取完整 FluidR3 GM 到 soundbank/sonahost.sf2
python3 tools/fetch_soundbank.py --lite   # 或生成约 26MB 精简版（7 件乐器）
```

运行时把 `soundbank/` 文件夹放在程序同目录（macOS 放在 .app 同级或 Contents/Resources），或用环境变量 `SONAHOST_SOUNDBANK` 指定路径。

产物：
- 宿主：`build/Sonahost_artefacts/Release/Sonahost`（Windows 为 `Sonahost.exe`，macOS 为 `Sonahost.app`）
- 测试乐器：`build/SonahostTestSynth_artefacts/Release/VST3/SonahostTestSynth.vst3`
- 测试效果：`build/SonahostTestDelay_artefacts/Release/VST3/SonahostTestDelay.vst3`

Linux 额外依赖：

```bash
sudo apt-get install -y libasound2-dev libfreetype6-dev libx11-dev \
  libxext-dev libxinerama-dev libxrandr-dev libxcursor-dev
```

仓库带 GitHub Actions workflow（`.github/workflows/build.yml`）：push 到 `main` 自动构建 Windows/macOS/Linux 三平台产物；打 `v*` tag 自动发 Release。

## 已知限制

- **人声修音（音高修正）本期没有**。录音已支持（主输出录 WAV、人声可过效果链），修音计划下一期做（音高检测 + 调性吸附），架构上预留为效果槽插件或内置模块。界面上没有假的修音按钮。
- **Windows 无 ASIO**：ASIO 需要 Steinberg 的 ASIO SDK（单独授权），本期用 WASAPI，延迟对演奏基本够用；下一期可评估接入。
- **只支持 VST3**：不支持 VST2（.dll）、AU、LV2、CLAP。绝大多数现代插件都有 VST3 版。
- **未签名**：Windows/macOS 构建没有代码签名，首次打开可能被 SmartScreen/Gatekeeper 拦一下，需要手动允许。
- **内置音色授权**：音色库裁剪自 FluidR3 GM SoundFont（作者 Frank Wen，MIT 授权），采样引擎 TinySoundFont（MIT）。随软件分发时保留本说明即可；裁剪脚本在 `tools/trim_soundfont.py`。
- **JUCE 授权**：JUCE 是 GPLv3 / 商业双授权。本项目源码按 GPLv3 使用 JUCE：个人使用、学习、修改都没问题；如果要闭源分发或商用，需要购买 JUCE 商业授权，或把整个项目按 GPLv3 开源分发。分发前请确认你的使用方式符合授权。
- 插件在宿主进程内运行：个别有 bug 的第三方插件仍可能导致宿主崩溃（这是所有 DAW 的共同问题）；扫描阶段已用隔离机制降低风险，重要工程请勤保存。

## 目录结构

```
Source/            宿主源码（引擎、内置音色、界面、自检；third_party/tsf.h 为 TinySoundFont）
soundbank/         内置音色库 sonahost.sf2（完整版约 142MB，Release 附件随包；源码用 tools 脚本获取）
tools/             音色库裁剪/获取脚本
examples/TestSynth 自制测试乐器插件（VST3）
examples/TestDelay 自制测试效果插件（VST3）
.github/workflows  三平台 CI 构建
```
