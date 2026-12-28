# QuotaBar for Linux

Linux 版使用 Qt 6 托盘，和 Windows 版共用 C++ 额度解析器。GitHub Actions 的 Linux 构建提供 Ubuntu 24.04 x86_64 的压缩包，依赖系统 Qt。其他发行版可从源码编译。

## 先试效果

在 Ubuntu 24.04 上解压 Actions 下载的 ZIP 后，进入包含 tar.gz 的目录运行

```sh
sudo apt install libqt6widgets6 libqt6network6 qt6-qpa-plugins ca-certificates fonts-noto-cjk
tar -xzf QuotaBar-linux-x86_64.tar.gz
./QuotaBar/bin/quotabar --demo
```

演示使用模拟的 Codex Pro 和 Antigravity 额度，直接展开面板，不请求服务、不启动 CLI，也不保存演示设置。退出后去掉 `--demo` 即可使用真实账号。

- 左键托盘图标切换面板，开头的下拉框可在总览和单个来源之间切换。右键托盘或点面板里的「菜单」可添加和移除监控、切换深色外观、切换已用与剩余额度、隐藏 Antigravity 的 Claude 分组或退出。
- 每 5 分钟刷新已添加的来源。可随时点「刷新」或按 F5。托盘模式按 Esc 收起。
- GNOME 可能需要启用 AppIndicator 扩展。没有系统托盘时会显示独立窗口，关闭窗口即退出。Wayland 可安装 `qt6-wayland`，弹窗位置及托盘按键行为受桌面环境影响。

## 账号和数据来源

- 首次正常启动读取 `$CODEX_HOME/auth.json`，未设置时读取 `~/.codex/auth.json`，向 ChatGPT 查询 Codex 额度。支持从多个登录目录添加账号。仅支持包含登录令牌的文件，过期后请使用 Codex CLI 重新登录。只显示服务实际返回的额度周期。
- 「Antigravity · 当前 agy 登录」使用当前用户的 `agy usage --json`，请先安装并登录支持此命令的 CLI。默认从 PATH 查找，可用 `ANTIGRAVITY_CLI_PATH` 指定可信可执行文件的绝对路径。Linux 版暂未接入 Windows Context Viewer 账号池和独立 agy 登录流程。
- 「Claude Code · 当前登录」读取 `$CLAUDE_CONFIG_DIR/.credentials.json`，未设置时读取 `~/.claude/.credentials.json`。若凭据由系统钥匙串管理，可改用菜单中的 Claude 环境变量入口。
- 其他在线服务在「添加账号」中列出对应的环境变量。启动前在当前会话设置所需变量，选择服务后才会发起 HTTPS 查询。桌面启动器通常不会继承终端临时设置的变量。
- 「CodexBar · 本地报告」读取选中的 JSON 文件，刷新时重读，单文件上限 16 MiB、256 条记录。请参阅[报告导出方法](codexbar.md)。QuotaBar 不会执行报告中的命令或连接报告中提供的地址。

Qt 设置默认位于 `~/.config/QuotaBar/QuotaBar.conf`（或相应的 `$XDG_CONFIG_HOME` 目录），仅保存来源名称、文件路径和显示选项。移除监控不会删除登录文件、修改环境变量或退出账号。

## 编译和离线测试

需要 CMake 3.24+、C++20 编译器和 Qt 6.2+。首次配置会下载校验过的 yyjson 源码。在 Ubuntu 24.04 上运行

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-qpa-plugins
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/src/linux/quotabar --demo
```

可执行 `cmake --install build --prefix "$HOME/.local" --strip` 安装到个人目录，需确保桌面会话的 PATH 包含 `~/.local/bin`。只编译解析器测试时，配置阶段传入 `-DQUOTABAR_BUILD_LINUX=OFF` 即可跳过 Qt。
