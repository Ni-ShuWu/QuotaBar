<p align="center">
  <img src="src/linux/quotabar.svg" width="64" height="64" alt="">
</p>

<h1 align="center">QuotaBar</h1>

<p align="center">在 Windows 和 Linux 系统托盘里，查看多个 AI 账号的剩余额度、重置时间和用量趋势。</p>

<p align="center">
  <a href="https://github.com/Pimeng/QuotaBar/actions/workflows/windows.yml"><img src="https://github.com/Pimeng/QuotaBar/actions/workflows/windows.yml/badge.svg?branch=main" alt="Windows 构建状态"></a>
  <a href="https://github.com/Pimeng/QuotaBar/actions/workflows/linux.yml"><img src="https://github.com/Pimeng/QuotaBar/actions/workflows/linux.yml/badge.svg?branch=main" alt="Linux 构建状态"></a>
</p>

<p align="center">
  <strong><a href="https://github.com/Pimeng/QuotaBar/releases/latest">下载最新正式版</a></strong> ·
  <a href="#快速开始">快速开始</a> ·
  <a href="#开发版下载">开发版下载</a> ·
  <a href="docs/windows.md">Windows 指南</a> ·
  <a href="docs/linux.md">Linux 指南</a> ·
  <a href="docs/services.md">支持的服务</a> ·
  <a href="#从源码构建">从源码构建</a>
</p>

<p align="center">
  <img src="docs/screenshots/windows-codex.png" width="274" alt="Windows 深色模式下的 Codex 每周额度、预计耗尽时间和 30 天费用图">
  &nbsp;&nbsp;
  <img src="docs/screenshots/windows-antigravity.png" width="300" alt="Windows 浅色模式下的 Antigravity 分模型额度与重置时间">
</p>
<p align="center"><sub>Windows 离线演示 · Codex 与 Antigravity · <a href="docs/linux.md">查看 Linux 界面</a></sub></p>

## 快速开始

打开 **[最新正式版（Release）](https://github.com/Pimeng/QuotaBar/releases/latest)**，在 **Assets** 中按平台选择文件，无需登录 GitHub。

| 平台 | 文件名后缀 | 启动方式 |
| --- | --- | --- |
| Windows 11 x64 | `-windows-x64.exe` | 下载后双击运行，无需安装 |
| Linux x86_64 | `-linux-x86_64.tar.gz` | [安装 Qt 6 运行库](docs/linux.md#先试效果)，解压后运行 `./QuotaBar/bin/quotabar` |

**想先看看界面？** 启动时加上 `--demo` 即可离线预览。演示使用模拟数据，不读取登录文件，也不联网。详见 [Windows 示例](docs/windows.md#启动与托盘)和 [Linux 示例](docs/linux.md#先试效果)。

正常启动后，左键点击托盘图标展开面板，右键打开快捷菜单。顶部前三个标签左键查看额度，右键更换该位置的供应商，排列会自动保存。第四个标签固定为「总览」，可以比较全部账号的额度。

| 想做什么 | 操作 |
| --- | --- |
| 快速切换 | 在顶部滚动滚轮，拖动前三个标签可以交换位置 |
| 查看其他账号 | 点击账号名比较剩余额度，或在总览中点击账号查看详情，按 Esc 返回 |
| 固定托盘读数 | 在总览中右键账号，或打开「设置 → 托盘显示账号」 |
| 刷新额度 | 点击更新时间刷新当前账号，按 <kbd>F5</kbd> 刷新全部。在线账号默认每 5 分钟刷新一次 |
| 上报 Token 用量 | 检测到 [tokens-cli](https://github.com/missuo/tokens) 后，点击面板底部「…」或右键托盘图标，选择「上报 Token 用量」 |
| 查看用量进度 | 悬停在进度条上查看详情，单击重置时间切换日期和倒计时 |
| 暂时保持面板展开 | 点击底部图钉，再点一次取消。「…」里可以打开服务状态、查看版本或退出 |
| 录屏或缩小面板 | 在设置中打开隐私模式或紧凑模式。隐私模式遮挡账号名称和金额，紧凑模式可按需展开用量统计 |

「设置 → 外观」可跟随系统或固定深浅色。全局快捷键默认关闭，配置方式见 [Windows](docs/windows.md#启动与托盘) 和 [Linux](docs/linux.md#先试效果)。Linux 桌面没有系统托盘时会显示独立窗口。

### 开发版下载

想试用尚未发布的改动，可以登录 GitHub，打开 [Windows Actions](https://github.com/Pimeng/QuotaBar/actions/workflows/windows.yml?query=branch%3Amain) 或 [Linux Actions](https://github.com/Pimeng/QuotaBar/actions/workflows/linux.yml?query=branch%3Amain)，选择 `main` 分支最近一次成功的构建。

在 **Artifacts** 中下载 `QuotaBar-x64` 或 `QuotaBar-linux-x86_64`，先解压 ZIP。Windows 可直接运行其中的 `QuotaBar.exe`，Linux 还需解压其中的 `.tar.gz`。

## 连接账号

| 来源 | 如何接入 |
| --- | --- |
| **Codex** | 首次启动自动查找 `CODEX_HOME`，未设置时使用 `~/.codex`。多个账号可分别添加含 `auth.json` 的登录目录。 |
| **Google Antigravity** | 两端都能读取当前 `agy` 登录。Windows 还支持[独立账号、statusLine 快照和 Context Viewer 账号池](docs/windows.md#google-antigravity)。 |
| **Kimi Code Desktop** | Windows 上选择「更多平台 → Kimi Code → [桌面登录](docs/windows.md#kimi-code-desktop)」，无需安装 CLI。 |
| **OpenKodo** | 在「更多平台」选择 OpenKodo，可查看 5 小时、每周和月度套餐额度，以及分模型请求数。 |
| **Claude、GitHub Copilot、DeepSeek 等** | 在「更多平台」选择服务和地区。[17 个查询入口](docs/services.md)涵盖不同地区和计费方式。 |
| **CodexBar** | [导入本地 JSON 报告](docs/codexbar.md)，在源文件更新后刷新即可查看新快照。 |

## 读懂额度面板

- **还剩多少？** 面板只显示服务返回的额度周期。账号只有周额度时，只显示每周进度和重置时间。
- **能撑到重置吗？** 进度条上的细线标出按计划消耗时的额度。QuotaBar 会根据消耗速度估算耗尽时间，也可按每周工作天数调整预测。
- **最近用了多少？** Codex 面板汇总当天、当前周期和近 30 天的 Token 与估算费用。悬停在柱状图上查看每日明细。费用按模型单价折算，`≥` 表示已知下限，实际账单以服务商为准。

了解[费用估算与日志范围](docs/cost.md)和[订阅日期的判断依据](docs/subscription.md)。

## 数据与隐私

在线查询会向对应服务发送必要的认证信息。Windows 可将手动输入的密钥保存在系统凭据管理器中，Linux 手动输入的密钥只用于当前会话。两端都支持从环境变量读取密钥。Codex 的本地用量统计默认开启，在本机扫描会话日志，可在设置里关闭。

「上报 Token 用量」在后台执行一次 `tokens submit`，由 tokens-cli 使用自己的登录和配置向 Tokens 平台提交统计，范围可能包含 QuotaBar 当前账号以外的用量。启动、刷新和离线演示都不会触发上报。

Context Viewer 默认读取本地缓存。只有在 Windows 设置中明确启用主动请求后，手动刷新才会调用插件查询账号池。提交问题时请先遮盖邮箱和账号标识，勿上传登录文件、密钥或原始报告。

## 从源码构建

Windows 另有 [WinUI 3 + MVVM 版](docs/windows.md#winui-3-版)，提供多账号窗口和任务栏进度。原有的 C++ 单文件版仍可独立构建。

需要 CMake 3.24+ 和支持 C++20 的编译器。首次配置会下载依赖源码。

<details>
<summary>Windows · Visual Studio 2022 或更高版本，C++ 桌面开发工具和 Windows SDK</summary>

```powershell
cmake -S . -B build -A x64
cmake --build build --config MinSizeRel --parallel
ctest --test-dir build -C MinSizeRel --output-on-failure
.\build\MinSizeRel\QuotaBar.exe --demo
```

</details>

<details>
<summary>Linux · Qt 6.2+、Ninja 和 C++20 编译器</summary>

在 Ubuntu 24.04 上可按[构建指南](docs/linux.md#编译和离线测试)安装依赖。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/src/linux/quotabar --demo
```

</details>

## 致谢

QuotaBar 的菜单交互、用量估算和服务图标参考或改编自 [CodexBar](https://github.com/steipete/CodexBar)。Windows 界面使用 [Micula](https://github.com/Tianming-Wu/micula)，Linux 界面使用 Qt 6，两端共用基于 [yyjson](https://github.com/ibireme/yyjson) 的解析器。详见[第三方许可与声明](NOTICE.txt)。
