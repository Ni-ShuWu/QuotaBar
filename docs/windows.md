# QuotaBar for Windows

Windows 有 WinUI 3 和 C++ 单文件两种入口。便携版使用 C++20 和 Micula，无需 WebView2、WSL 或 .NET。使用 Antigravity CLI 查询时还需安装官方 `agy.exe`。

## WinUI 3 版

### 单文件启动

Windows 10/11 x64 用户只需复制 `dist\QuotaBar.exe` 并双击。默认启动正常账号模式，运行 `.\QuotaBar.exe --demo` 可查看离线演示。首次打开会自动把 WinUI 运行库、界面资源和托盘程序解压到 `%LOCALAPPDATA%\QuotaBar\WinUI\` 下按版本区分的目录，后续启动复用该目录。无需注册 MSIX 或开启开发者模式。启用了 statusLine 回调时，请保留回调所用的缓存目录。

从源码构建需要 Visual Studio C++ 桌面工具、Windows SDK、CMake、.NET 11 SDK 和 PowerShell 7。在仓库根目录执行以下命令。

```powershell
cmake -S . -B build -A x64
pwsh -File tools/portable.ps1
```

### 本地部署 MSIX 开发版

在 Windows 10 或 11 x64 上，从仓库根目录执行下列命令。需要 Visual Studio C++ 桌面工具、Windows SDK、CMake、.NET 11 SDK、WinApp CLI 0.7+ 和用于本地部署的开发者模式。

```powershell
cmake -S . -B build -A x64
cmake --build build --config MinSizeRel --target QuotaBarWinUI
Set-Location src/QuotaBar.WinUI
winapp run . --aot -c Release --arch x64 --devtools off --detach -- --demo
```

去掉末尾的 `-- --demo` 即可正常启动。Release 使用 Native AOT 预编译，调试时可去掉 `--aot -c Release`。WinUI 项目会把上一步生成的 `build/MinSizeRel/QuotaBar.exe` 一起打包。使用自定义构建目录时可通过 MSBuild 属性 `NativePath` 指定文件。请先退出相同模式的便携版，避免重复运行。

- Windows 10 使用桌面亚克力，Windows 11 优先使用云母。关闭透明效果、远程桌面或系统不支持时，背景可能显示为纯色。
- 点击列表账号切换详情。任务栏按钮显示当前账号第一个百分比指标，无百分比或刷新失败时清除进度。剩余量不超过 10% 时，主窗口显示红色进度和文字提醒。详细面板还会根据消耗速度提前标红。图钉单独固定通知区域的读数。
- 左键点击托盘图标或按已配置的快捷键显示、收起窗口。关闭窗口后继续在托盘运行。选择「… → 退出 QuotaBar」结束程序。
- 通过「详细面板与设置」打开原有面板，管理账号、查看费用或更改外观。WinUI 通过匿名管道接收显示数据，账号查询、登录和定时刷新由同一个 C++ 进程负责。

## 启动与托盘

以下说明适用于单文件版及 WinUI 版的「详细面板与设置」。

打开[最新正式版](https://github.com/Pimeng/QuotaBar/releases/latest)，在 **Assets** 中下载以 `-windows-x64.exe` 结尾的文件，保存到固定目录后双击运行。要试用尚未发布的改动，请参阅[开发版下载](../README.md#开发版下载)。

如需先看离线演示，可将文件重命名为 `QuotaBar.exe`，在该目录打开 PowerShell 运行以下命令。

```powershell
.\QuotaBar.exe --demo
```

演示会展开一次面板，使用两组 Codex、两组 Antigravity 以及 Claude 和 DeepSeek 模拟数据，其中首个账号只有周额度。不读取登录文件、不启动 CLI、不联网。退出演示后双击程序，即可查看本机账号。

Windows 演示固定使用 32.5% 和 79.9% 的剩余额度，费用、Token 和余额采用 325 或 799 测试排版，各周期独立展示。切换为已用额度时显示对应的补数。

- 正常启动后常驻 Windows 通知区域。左键打开额度面板，右键打开快捷菜单。点击常显图标时，面板和菜单贴齐任务栏。点击隐藏区图标时，两者在该图标正上方展开，底边贴齐系统浮窗顶边，靠近屏幕边缘时横向调整以免出界。QuotaBar 不会主动关闭系统浮窗。刷新或切换标签时保持对齐。再次点击、点击面板外或按 Esc 收起。
- 顶部前三个标签可以分别选择供应商。左键查看额度，右键更换该位置的供应商。空标签也可以左键选择平台。如果供应商已在另一个标签上显示，两个标签会交换位置。排列会自动保存，第四个标签固定为「总览」。按左右方向键可以切换标签。
- 点击账号名可以切换同一供应商的账号或选择「移除当前账号…」。总览可同时比较全部账号和模型组。每五分钟独立更新，单个账号失败不影响其他账号。点击更新时间刷新当前账号。Context Viewer 和导入报告按整个数据源刷新。总览的刷新按钮、F5 和托盘右键菜单的「立即刷新」会刷新全部。
- 拖动顶部前三个标签可以交换位置，滚轮切换已有账号的标签与总览。点击总览中的账号可临时查看详情，点击返回箭头、总览或按 Esc 回到之前的滚动位置。右键账号可刷新、固定到标签、固定托盘读数、重命名或移除。重命名仅修改本机显示名称。
- 点击底部图钉可临时保持面板展开，收起面板后解除。固定托盘读数是独立设置，在「设置 → 托盘显示账号」选择账号或「跟随面板」。「…」中可刷新全部、查看适用的服务状态、查看版本或退出。
- 安装并登录 tokens-cli 后，可在「…」或托盘右键菜单中选择「上报 Token 用量」。QuotaBar 会在后台执行一次 `tokens submit`，按 CLI 配置向 Tokens 平台提交统计。刷新额度不会触发上报。如果没有此选项，请确认 `tokens.exe` 或 `tokens.cmd` 已加入 PATH，修改 PATH 后重新启动 QuotaBar。
- 在设置中打开「隐私模式」可隐藏账号名称和金额。隐私模式用于面板展示，不能保护外部网站和文件选择器中的内容。「紧凑模式」会收起进度说明和费用统计，可按需展开 Codex 统计。
- 悬停进度条查看剩余额度、按进度应剩额度、差值、预计耗尽时间和具体重置时间。单击重置时间可切换这一行的日期和倒计时。进度颜色配合文字表示用量状态，不发送额度通知。
- 刷新失败时保留本次运行中上次成功的结果，显示过期标记和成功时间。点击「重新查询」重试。
- 「设置 → 全局快捷键」可录入 Ctrl、Alt 或 Win 配合字母、数字或 F1–F12 的组合，也可加 Shift。按 Esc 取消录入，按退格键清除绑定。快捷键默认关闭，设置后可从其他应用展开或收起面板。
- 「添加账号」跟随当前标签页，设置菜单和托盘菜单也沿用当前选择。Codex 页直接打开登录目录选择器，移除过默认账号后也可在设置中恢复。Antigravity 页仅显示本机登录、新建独立账号和导入已有目录。总览页按服务分组显示全部入口。
- 账号切换、添加和移除、设置及托盘右键菜单均跟随面板主题。默认跟随 Windows 的应用模式实时切换深浅色。可在「设置 → 外观」选择「跟随系统」「浅色」或「深色」。从面板打开添加账号、切换账号或设置菜单时，菜单对准点击处向上展开。上方空间不足时可向下展开或滚动。用键盘打开时，菜单对准当前按钮中央。菜单打开时可用方向键浏览，Enter 选择，Esc 逐级返回。
- 展开、收起、切换服务和更新额度时会平滑过渡。动画跟随 Windows「设置 → 辅助功能 → 视觉效果 → 动画效果」，关闭后直接显示最终状态。

## 账号总览与显示偏好

- 总览使用顶部同款图标区分服务，绿色「使用中」表示 Context Viewer 当前登录的账号。Antigravity 各模型的 5 小时和每周额度按列对齐。
- 「设置 → 隐藏 Claude 额度」默认关闭。开启后对所有 Antigravity 账号生效，隐藏 Claude 及与 GPT 共用的额度组，独立 GPT 组仍显示。详情、总览、顶部和托盘摘要同步更新，不改变额度采集和本地快照。
- Codex 和 Antigravity 的托盘图标显示所选账号各可见模型组中每个周期剩余最少的额度。有两个周期时上方是 5 小时、下方是每周，只有一个周期时仅显示一条。其他平台优先展示前两个有效百分比。总览下优先显示当前 Codex 账号。悬停查看各账号的周期摘要，过长会截断。0% 仍是有效数据。
- 「设置」或托盘右键菜单可移除账号、切换剩余量与已用量、切换倒计时与本地重置时间。
- 「用量仪表盘」和「服务状态」通过默认浏览器打开相应网站，使用浏览器自身的登录状态。不会把所选账号的凭据传给浏览器。
- 「移除」对登录目录仅移除监控记录，不注销或删除登录文件。注册表 `HKCU\Software\QuotaBar` 的 `Profiles` 保存目录、CLI 位置与各账号的数据源，`Display` 保存显示偏好，`ProviderTabs` 保存前三个标签的供应商顺序。默认名称取自目录名，`Label-…` 保存自定义名称，`TrayAccount` 保存固定账号标识，`Shortcut` 保存快捷键。账号按登录目录区分，无法检测不同目录是否登录了相同账号。

## 额度卡片和费用历史

- 额度和重置时间在同一行。进度条的细线标记当前时刻按计划应剩余或用掉的比例。默认保留主题底色，悬停图表可查看当日数据。可选的「悬停时高亮额度卡片」只在指针停留时显示蓝色高亮。
- 当服务给出有效周期和重置时间，且周期已过 3%，卡片会显示进度差和预计耗尽时间。差距在两个百分点以内视作进度正常。可指定每周工作 4、5、6 或 7 天，从当地时间周一开始计算。
- 选择「自动」时，Codex 在积累至少 3 个合格周后使用近期加权曲线预测，5 个合格周后可显示提前耗尽概率。其余情况按均匀消耗计算。Windows 在当前用户注册表中按账号标识的散列保存最近 8 周的时间、周重置点和百分比样本。历史不包含登录令牌或对话内容。
- Codex 支持[订阅日期](subscription.md)。有确切依据时显示到期、续费或有效期，接口不可用时仍可查看额度。
- 「统计本地费用和 Token」默认开启。每个 Codex 目录单独在后台读取本地会话，显示今日、最新一天、当前额度周期和近 30 天的数据。悬停在柱状图上查看每日明细。Windows 下可点击图表切换 Token 和费用。详见[统计与定价说明](cost.md)。
- 费用按模型单价折算，实际订阅账单以服务提供商为准。估算周期代表没有精确边界，≥ 表示已知下限。没有可用记录时不会生成演示数字。

## Codex

首次启动监控 `CODEX_HOME`，未设置时使用用户目录下的 `.codex`。添加其他账号时请选择含 `auth.json` 的独立文件夹。以下命令在单独的 PowerShell 窗口中为工作账号创建登录目录。

```powershell
$env:CODEX_HOME = "$env:LOCALAPPDATA\CodexProfiles\work"
New-Item -ItemType Directory -Force $env:CODEX_HOME
codex login
```

关闭该终端后，从原有桌面环境启动 QuotaBar。只支持 ChatGPT 文件登录。程序只读 `auth.json`，向 ChatGPT 查询额度，必要时使用同一账号查询订阅日期，或读取该账号登录文件中已有的套餐有效期。请求禁用重定向，不刷新或写回登录。接口为非公开接口，失效时需在相应目录重新登录。

## Google Antigravity

### Context Viewer 账号池

安装 [Antigravity Context Viewer](https://github.com/elviscjn-cjn/antigravity-context-viewer) 并在插件里添加账号后，QuotaBar 默认显示本机账号池。点击 Antigravity 页的账号名切换查看，菜单里的勾选表示正在查看的账号，「使用中」和标题旁的 ● 标记插件当前账号，切换查看不会更改 Desktop 登录。邮箱部分隐藏，账号增删和登录仍在插件中管理。可在「设置 → Antigravity · Context Viewer」关闭「显示本地账号池」。

- 每 5 秒检查一次本地文件变化，按插件快照原始采集时间标记过期。F5、点击更新时间或托盘「立即刷新」默认仅重新读取插件缓存。CLI 与独立账号保留各自的刷新方式，不根据邮箱猜测是否与账号池重复。
- 支持 `%LOCALAPPDATA%\AntigravityContextMeter`（或本地 `AG_METER_STATE_DIR`）下的 `accounts_state_v1.json` 与 `quota_intervals_v1.json`。旧版使用 `accounts_v1.json`，该文件可能同时含登录信息。程序在内存中就地解析，清除输入缓冲区，仅保留脱敏标识、账号状态及额度显示数据，不读取凭据保险库，不将插件账号复制到 QuotaBar 目录或注册表。
- **主动请求默认关闭**。在「设置 → Antigravity · Context Viewer → 允许手动刷新时主动请求额度」确认本机 Node.js 和插件模块路径后，手动刷新会通过已安装插件的 `refresh_quota` 操作核对整个账号池。每次至少间隔 60 秒，超时 120 秒。启动、定时检查、「仅重新读取本地快照」不会触发该操作。
- 主动请求需要安装可用的 Node.js 和带有 `lib\meter-accounts.js` 的插件。程序从插件 `installation.json` 的 `cliPath` 定位模块。只对可信的本地安装启用，授权路径记录在 `HKCU\Software\QuotaBar` 的 `ViewerBridge`，路径变化后需重新确认。该接口属于插件内部实现，版本变化可能影响兼容性。
- 插件会按自己的直查许可、账号状态和限流策略决定是否向 Google 发起请求，并可能更新其缓存与认证状态。若提示未允许直查，请核对 Context Viewer 的备用账号直查选项。QuotaBar 不强制覆盖该选项，失败时保留可用快照。

### 使用本机登录

1. 需要 [Antigravity CLI 1.5.22 或更高版本](https://antigravity.google/docs/cli/commands/usage/)。[Google 的统一登录](https://antigravity.google/docs/install/?tab=cli)支持在本机共享 Desktop 和 CLI 的登录，但 Desktop 安装目录不一定包含 agy.exe。Gemini API Key 不支持 usage。
2. 切到 Antigravity，点击「使用当前 Antigravity 登录…」，或在「添加 Antigravity 账号」中选「使用当前登录」。确认 CLI 的路径后，QuotaBar 调用 `agy --version` 和 `agy usage --json`，跟随 CLI 当前登录，无须复制凭据。程序只显示「当前登录」，usage 不提供邮箱，切换登录后请手动刷新。
3. 优先复用已确认的 CLI 路径。首次添加时检查 `ANTIGRAVITY_CLI_PATH`、`%APPDATA%\QuotaBar\Antigravity\bin\agy.exe`、`%LOCALAPPDATA%\agy\bin\agy.exe`、用户目录下的 `.local\bin` 和 `PATH`，也可以手动选择。QuotaBar 本身不会自动安装 CLI。
4. 需要登录时可在「设置 → Antigravity · 账号名 → 登录此账号」启动官方 CLI。后台查询不执行 login，也不读取 Google 登录凭据内容。

### 独立账号

- 「添加 Antigravity 账号 → 新建独立账号」自动创建 `%APPDATA%\QuotaBar\Antigravity\Profiles\Account-01` 等新目录，并打开 agy login。完成后按 F5。已有独立账号可用「导入已有目录」选择包含 .gemini 的 HOME 目录。旧版已保存的账号继续使用原路径。
- 独立账号仅在子进程中设置 `HOME`、`USERPROFILE` 和 `AGY_CLI_FORCE_FILE_TOKEN_STORAGE=1`。只在对应目录下存在 `.gemini\antigravity-cli\antigravity-oauth-token` 或其 `-unified` 版本时查询。该开关未公开，CLI 升级可能改变行为，请对照各自的 CLI 会话核对登录。独立查询失败时不会改查默认账号。请避免将账号目录同步到公共位置。
- 工作目录和快照在 `%APPDATA%\QuotaBar\Antigravity` 下按目录区分。当前登录仍沿用官方 CLI 的用户设置和系统凭据管理。移除监控记录不会清除 CLI 数据。

### 额度来源与 statusLine

在「设置 → Antigravity · 账号名」为当前选中的 Antigravity 账号单独选择来源。

- **自动** 优先调用 CLI，失败时显示该目录最近的快照、原始采集时间和失败原因。切换 Google 登录后旧快照可能属于之前的登录，请等新事件更新。
- **仅查询 CLI** 每五分钟查询一次。版本检查限时 3 秒，整个查询限时 90 秒，输出上限 1 MiB。
- **仅读取 statusLine 快照** 不启动 CLI 或发起额度请求。约每两秒检查快照是否变化，退出 agy 后仍可查看。

如需[官方 statusLine](https://antigravity.google/docs/cli/statusline/)，先将 QuotaBar.exe 放到固定位置。在对应账号子菜单选择「启用 statusLine 回调…」，确认修改该账号的 `.gemini\antigravity-cli\settings.json`。当前登录位于 `%USERPROFILE%` 下，独立账号在各自的 HOME 下。仅支持标准 JSON，会重新排版，保留其他设置，不覆盖已有第三方回调。选择「打开此账号的 agy」启动新的交互会话，等待第一条带额度的事件。移动或升级 EXE、更换回调或移除账号前，先用原程序「移除 statusLine 回调…」。

回调 `--antigravity-statusline <账号目录标识>` 从标准输入接收最多 1 MiB 的事件，正常时不输出内容。只保存额度项、重置时间和采集时间至 Snapshots 目录。空事件、错误输入和更早的事件不会覆盖快照，相同内容在一分钟内合并。原始会话和提示词不写入快照。

解析支持 usage 成功响应和直接的 groups、summary 或 response 数据，识别蛇形、驼峰及嵌套额度字段。各模型组单独显示，缺失或停用的窗口不显示百分比。周额度用尽导致 5 小时窗口停用时会提示。没有有效重置时间时只显示额度。statusLine 的剩余数量按实际数值显示，不换算为百分比。

测试目录里的模拟 agy.exe 只用于离线验证，不能用于实际登录。排查问题时不要公开凭据、请求头或原始响应。

## 更多平台

选择「更多平台」添加 Claude、GitHub Copilot、Kimi Code、Z.ai / 智谱、MiniMax、DeepSeek、OpenRouter、Moonshot、SiliconFlow、Cline Pass、OpenCode Go 或 OpenKodo。17 个入口包含地区和查询方式的不同选项，详见[服务列表和凭据说明](services.md)。窗口、余额和预算按服务实际返回的字段显示。

右键点击任意供应商标签，选择「添加平台…」可在该位置显示新添加的平台。直接输入的密钥保存在 Windows 凭据管理器中，移除对应账号时一并删除。也可以指定从环境变量读取，Claude 支持只读本机 Claude Code 登录文件。注册表仅保存服务标识、别名及凭据引用。

[连接 CodexBar 报告](codexbar.md) 可显示上游其他平台的快照。Windows 会检查本地文件更新，Linux 刷新时重读。报告需要单独导出，断开连接会保留源文件。

### Kimi Code Desktop

1. 在 Kimi Code Desktop 登录。无需安装 CLI 或复制密钥。
2. 在「更多平台」选择「Kimi Code」。也可以右键点击目标标签，选择「添加平台… → Kimi Code」。使用 `api.kimi.ai` 的账号请选择「Kimi Code (.ai)」。
3. 检测到匹配的本机登录后，托盘面板会预选「桌面登录」。确认名称后点击「添加账号」。每个地区可以跟随一个桌面登录，也可用密钥分别添加其他账号。

QuotaBar 检查 `%USERPROFILE%\.kimi-code\config.toml` 中的官方托管服务配置。设置了 `KIMI_CODE_HOME` 时使用该本地目录。仅支持文件存储的登录方式。

建议保持 Kimi Code Desktop 运行。QuotaBar 优先请求桌面端自己的用量接口，由 Desktop 负责续期。它从 `server\instances` 读取本机端口，确认连接属于默认安装目录下的 `Kimi Code.exe` 后，才使用 `server.token` 访问 `127.0.0.1`。本机授权信息不会发送给外部服务。

如果 Desktop 已关闭或本机接口不可用，QuotaBar 会尝试使用 `credentials\kimi-code.json` 中仍有效的访问令牌向对应地区的官方接口查询。QuotaBar 不保存令牌，不使用刷新令牌，不改写桌面端文件。

QuotaBar 每 5 秒检查一次登录文件的修改时间，发现变化就重新查询。若提示访问令牌已过期，请启动 Desktop，在桌面端查看用量后刷新。移除监控不会退出 Desktop。

## 从源码构建

安装 VS 2022 C++ 桌面开发工具、Windows SDK 和 CMake 3.24+。首次配置会下载校验过 SHA-256 的 Micula 和 yyjson 源码。依赖版本见 [CMakeLists.txt](../CMakeLists.txt)，[第三方声明](../NOTICE.txt) 随程序嵌入资源 101。

```powershell
cmake -S . -B build -A x64
cmake --build build --config MinSizeRel --parallel
ctest --test-dir build -C MinSizeRel --output-on-failure
(Get-Item build/MinSizeRel/QuotaBar.exe).Length
```

使用 LLVM-MinGW UCRT 交叉编译时，请指定 Windows 和 x86_64-w64-mingw32 目标对应的 clang、clang++、windres。

[返回项目首页](../README.md) · [Linux 指南](linux.md)
