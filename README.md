# QuotaBar

Windows 原生 Codex 额度托盘小工具。C++20、Micula、WinHTTP 和 yyjson，目标是单个 x64 EXE 小于 1,000,000 字节。无需 WebView2、WSL、Node 或 .NET。

## 使用

- 在 Windows 11 上运行 QuotaBar.exe。数字和进度条都表示剩余量。重置时间按本地时区显示。
- 每 5 分钟查询一次，支持手动刷新。关闭窗口或按 Esc 收到托盘，左键切换面板，右键可以刷新或退出。
- 运行 `QuotaBar.exe --demo` 可用固定模拟数据预览，不读账号、不联网。
- 需要 Codex CLI 的 ChatGPT 文件登录。找不到凭据时请检查 CODEX_HOME、登录状态和凭据存储方式。仅使用系统凭据库或 API Key 的账号暂不支持。

## 数据边界

只读 CODEX_HOME 下的 auth.json，未指定时使用用户目录下的 .codex/auth.json。读取整个文件到内存，只提取 tokens.access_token 与可选的 tokens.account_id。仅向 https://chatgpt.com/backend-api/wham/usage 发起 HTTPS GET，使用 Windows 代理及证书校验，禁止重定向。不刷新登录、不写回凭据、不上传日志、不保存额度历史，无自动更新。

这是非官方接口，返回格式可能变化。错误时清空旧数值，无法识别的时间窗口显示为破折号。排查问题时请勿公开 auth.json、请求头或原始响应。

## 构建

安装 VS 2022 C++ 桌面开发工具、Windows SDK 和 CMake 3.24+。首次配置会下载校验过 SHA-256 的 Micula 和 yyjson 源码。依赖版本见 CMakeLists.txt，第三方许可见 NOTICE.txt，随程序嵌入资源 101。

~~~powershell
cmake -S . -B build -A x64
cmake --build build --config MinSizeRel --parallel
ctest --test-dir build -C MinSizeRel --output-on-failure
(Get-Item build/MinSizeRel/QuotaBar.exe).Length
~~~

非 Windows 主机也可用 CMake 构建并运行离线解析测试。Windows 交叉编译可使用 LLVM-MinGW UCRT，指定目标系统 Windows 和 x86_64-w64-mingw32 的 clang、clang++、windres。
