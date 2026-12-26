# QuotaBar

Windows 11 原生多账号额度面板，支持 Codex 和 Google Antigravity。C++20 + Micula，单个 x64 EXE，目标小于 1,000,000 字节。无需 WebView2、WSL 或 .NET。Antigravity 查询另需官方 agy.exe。

## 账号总览

- 每个登录目录独立查询，每五分钟更新，单个账号失败不影响其他账号。点击「全部刷新」可立即查询，进行中的请求不会重复启动。
- 「紧凑」同屏比较各账号、各模型组的 5 小时和每周剩余百分比。「详情」显示进度条、倒计时和本地重置时间。破折号表示没有可识别的数据。
- 关闭或按 Esc 收到托盘，左键切换面板，右键刷新或退出。托盘提示只摘录每个账号的第一个模型组，过长会截断。
- QuotaBar.exe --demo 使用两组 Codex 和两组 Antigravity 模拟数据，不读取登录文件、不启动 CLI、不联网。
- 「移除」仅移除监控记录，不注销或删除登录文件。注册表 HKCU\Software\QuotaBar 的 Profiles 只保存目录与 CLI 位置。名称取自目录名，同一服务请用不同名称。账号按登录目录区分，无法检测不同目录是否登录了相同账号。

## Codex

首次启动监控 CODEX_HOME，未设置时使用用户目录下的 .codex。添加其他账号时请选择含 auth.json 的独立文件夹。可在单独的 PowerShell 窗口为每个账号完成 CLI 登录，例如：

~~~powershell
$env:CODEX_HOME = "$env:LOCALAPPDATA\CodexProfiles\work"
New-Item -ItemType Directory -Force $env:CODEX_HOME
codex login
~~~

关闭该终端后，从原有桌面环境启动 QuotaBar。只支持 ChatGPT 文件登录。程序只读 auth.json，只提取 tokens.access_token 和可选的 tokens.account_id。只向 https://chatgpt.com/backend-api/wham/usage 发起 HTTPS GET，禁用重定向，不刷新或写回登录。接口为非公开接口，失效时需在相应目录重新登录。

## Google Antigravity

1. 安装支持 [agy usage --json](https://antigravity.google/docs/cli/commands/usage/) 的官方 Antigravity CLI（1.5.22 或更新版本）。
2. 在「添加账号 → Antigravity」选一个独立的本地空文件夹，例如 D:\Accounts\google-work。首次添加时选择可信的官方 agy.exe，确认后在 CLI 中完成 agy login。回到面板点击「全部刷新」。
3. 下一账号重复以上步骤，使用另一个文件夹。已有独立文件登录的用户可直接选择包含 .gemini 的 HOME 目录，不要选择 .gemini 本身。
4. 不同模型组分开显示，不对组内模型求和。目前仅显示 CLI 提供的 5 小时和周百分比，不将次数或其他周期转换成百分比。

每个账号用独立子进程和 HOME / USERPROFILE，设置 AGY_CLI_FORCE_FILE_TOKEN_STORAGE=1，仅在检测到该目录的 .gemini\antigravity-cli\antigravity-oauth-token 或带 -unified 后缀的文件时查询。QuotaBar 不读取 Google 令牌内容，不使用默认系统登录兜底。登录、令牌存储与更新、CLI 日志均由 agy 自行处理。请使用私有目录，避免云盘同步。文件存储开关未公开，可能随 CLI 版本变化。usage 不返回身份，请对照各登录窗口验证账号。不会自动切换 IDE 或轮换账号。

测试目录里的模拟 agy.exe 只用于离线验证，不能用于实际登录。排查问题时不要公开凭据、请求头或原始响应。

## 构建

安装 VS 2022 C++ 桌面开发工具、Windows SDK 和 CMake 3.24+。首次配置会下载校验过 SHA-256 的 Micula 和 yyjson 源码。依赖版本见 CMakeLists.txt，第三方许可见 NOTICE.txt，随程序嵌入资源 101。

~~~powershell
cmake -S . -B build -A x64
cmake --build build --config MinSizeRel --parallel
ctest --test-dir build -C MinSizeRel --output-on-failure
(Get-Item build/MinSizeRel/QuotaBar.exe).Length
~~~

非 Windows 主机也可用 CMake 构建并运行离线解析测试。Windows 交叉编译可使用 LLVM-MinGW UCRT，指定目标系统 Windows 和 x86_64-w64-mingw32 的 clang、clang++、windres。
