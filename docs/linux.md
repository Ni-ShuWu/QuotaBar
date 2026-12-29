# QuotaBar for Linux

Linux 版使用 Qt 6 托盘，和 Windows 版共用 C++ 额度解析器。发行包在 Ubuntu 24.04 x86_64 上构建，依赖系统 Qt。其他发行版可从源码编译。

<p align="center">
  <img src="screenshots/linux-codex.png" width="310" alt="Linux 版 Codex 离线演示，显示每周额度、费用和 Token 统计">
</p>

## 先试效果

打开[最新正式版](https://github.com/Pimeng/QuotaBar/releases/latest)，在 **Assets** 中下载以 `-linux-x86_64.tar.gz` 结尾的文件。要试用尚未发布的改动，请参阅[开发版下载](../README.md#开发版下载)。

在 Ubuntu 24.04 上，将压缩包保存为 `QuotaBar-linux-x86_64.tar.gz`，进入下载目录运行以下命令。

```sh
sudo apt install libqt6widgets6 libqt6network6 libqt6svg6 libxcb1 qt6-qpa-plugins ca-certificates fonts-noto-cjk
tar -xzf QuotaBar-linux-x86_64.tar.gz
./QuotaBar/bin/quotabar --demo
```

演示直接展开 Codex Pro 示例，显示每周剩余 56%、预测、套餐日期、预估费用和近 30 天图表。从顶部标签切换到 Antigravity 或总览，通过标签菜单的「添加平台… → 更多平台」可以预览添加账号表单。演示只用模拟数据，不读取账号和会话、不请求服务、不启动 CLI，也不保存演示设置。退出后去掉 `--demo` 即可使用真实账号。

- 左键托盘图标切换面板。顶部前三个标签可以分别指定供应商。左键查看额度，右键更换该位置的供应商。空标签也可以左键选择平台。选中另一标签上的供应商时，两个位置会互换。排列自动保存，第四个标签固定为「总览」。
- 点击账号名可切换同一供应商的账号或选择「移除当前账号…」，在「总览」中点击「添加账号」可以选择来源。「设置」可移除账号、切换已用与剩余额度、隐藏 Antigravity 的 Claude 分组。托盘右键菜单也保留添加和移除入口。
- 拖动顶部前三个标签可以交换位置，滚轮切换已有账号的标签与总览。点击总览中的账号可临时查看详情，点击返回箭头、总览或按 Esc 回到之前的滚动位置。右键账号可刷新、固定到标签、固定托盘读数、重命名或移除。重命名仅修改本机显示名称。
- 点击底部图钉可临时保持面板展开，收起面板后解除。固定托盘读数是独立设置，在「设置 → 托盘显示账号」选择账号或「跟随面板」。「…」中可刷新全部、查看适用的服务状态、查看版本或退出。
- 安装并登录 tokens-cli 后，可在「…」或托盘右键菜单中选择「上报 Token 用量」。QuotaBar 会在后台执行一次 `tokens submit`，按 CLI 配置向 Tokens 平台提交统计。刷新额度不会触发上报。如果没有此选项，请检查桌面会话的 PATH 是否包含 `tokens` 所在目录。
- 在设置中打开「隐私模式」可隐藏账号名称和金额。隐私模式用于面板展示，不能保护外部网站和文件选择器中的内容。「紧凑模式」会收起进度说明和费用统计，可按需展开 Codex 统计。
- 悬停进度条查看剩余额度、按进度应剩额度、差值、预计耗尽时间和具体重置时间。单击重置时间可切换这一行的日期和倒计时。进度颜色配合文字表示用量状态，不发送额度通知。
- 刷新失败时保留本次运行中上次成功的结果，显示过期标记和成功时间。点击「重新查询」重试。
- 点击时间刷新当前账号。报告按整份文件重读，总览的刷新按钮和 F5 刷新全部。
- X11 下可在「设置 → 全局快捷键」注册组合键，默认关闭。Wayland 下先启动 QuotaBar，从该对话框复制带完整路径的 `quotabar --toggle` 命令，粘贴到桌面环境的自定义快捷键设置中。命令仅切换当前用户会话中已运行的面板。
- 「设置 → 外观」默认选择「跟随系统」，收到 Qt 应用调色板更新时自动切换。也可固定为「浅色」或「深色」。
- 切换账号、添加账号和设置菜单对准点击处向上展开，上方空间不足时会向下展开或滚动。用 Tab 聚焦相应按钮，按 Enter、空格或方向下键时，菜单对准按钮中央。子菜单贴着当前行展开，鼠标斜向进入时会保留原菜单。方向键可浏览选项，Esc 关闭菜单或返回额度面板。
- 每 5 分钟刷新已添加的来源。可随时点击更新时间或按 F5。托盘模式按 Esc 收起。
- GNOME 可能需要启用 AppIndicator 扩展。没有系统托盘时会显示独立窗口，关闭窗口即退出。Wayland 可安装 `qt6-wayland`，弹窗位置及托盘按键行为受桌面环境影响。

## 阅读额度面板

<p align="center">
  <img src="screenshots/linux-accounts.png" width="620" alt="深色总览按账号列出额度，浅色 Kimi Code 表单可选择密钥或环境变量">
</p>

- 「总览」用平台图标区分账号，按模型合并显示 5 小时和每周额度。点账号名可查看重置时间、用量趋势及可用的费用明细。
- 额度区默认保留主题色，需要时可在菜单中开启「悬停时高亮额度卡片」。进度条表示已用或剩余额度，竖线表示按当前时间预计应处的位置。将鼠标悬停在倒计时上可查看具体重置时间，也可在设置中开启「显示具体重置时间」。未提供重置时间、周期不明确或刚重置时可能没有预测。
- 「每周工作天数」默认自动选择，历史样本不足时按时间均匀推算。也可设为每周 4 到 7 天，从周一开始计入工作日。直接查询的 Codex 账号有足够的历史数据后会参考最近 8 周的用量，至少有 5 个有效周期时可显示历史耗尽概率。
- Codex 优先显示服务返回的订阅日期。如额度查询成功，非免费套餐缺少日期且账号标识可用，会向同一 ChatGPT 站点补查订阅信息。查询失败时可使用本地登录记录中尚未过期的有效期。到期、续订和有效期分别标注，无法确认时省略。
- 「统计本地费用和 Token」默认开启，在后台读取该 Codex 目录下 `sessions` 和 `archived_sessions` 的本地用量记录。多个账号共用一个目录时，费用会合并统计。美元金额按模型单价估算，与实际账单可能不同。时间按本地日期划分，当前周期优先取每周额度的重置边界，缺少边界时按本周一开始估算。`≥` 代表记录可能不完整。将鼠标悬停在每日柱形上可查看日期、金额和 tokens 明细。

详见[本地费用估算方法](cost.md)和[订阅日期说明](subscription.md)。

## 账号和数据来源

- 首次正常启动读取 `$CODEX_HOME/auth.json`，未设置时读取 `~/.codex/auth.json`，向 ChatGPT 查询 Codex 额度。支持从多个登录目录添加账号。仅支持包含登录令牌的文件，过期后请使用 Codex CLI 重新登录。只显示服务实际返回的额度周期。
- 「Antigravity · 当前 agy 登录」使用当前用户的 `agy usage --json`，请先安装并登录支持此命令的 CLI。默认从 PATH 查找，可用 `ANTIGRAVITY_CLI_PATH` 指定可信可执行文件的绝对路径。Linux 版暂未接入 Windows Context Viewer 账号池和独立 agy 登录流程。
- 「更多平台 → Claude → 本机登录」读取 `$CLAUDE_CONFIG_DIR/.credentials.json`，未设置时读取 `~/.claude/.credentials.json`。若凭据由系统钥匙串管理，可改用菜单中的 Claude 环境变量入口。
- 在「更多平台」选择服务后，填写账号名并选择「环境变量」或「密钥」。直接输入的密钥只用于本次运行，退出后需要重新添加。要在重启后继续查询，请使用指定的环境变量。点击「添加账号」后才会发起 HTTPS 查询。桌面启动器通常不会继承终端临时设置的变量。
- 「更多平台 → 连接 CodexBar 报告」读取选中的 JSON 文件，刷新时重读，单文件上限 16 MiB、256 条记录。请参阅[报告导出方法](codexbar.md)。QuotaBar 不会执行报告中的命令或连接报告中提供的地址。

Qt 设置默认位于 `~/.config/QuotaBar/QuotaBar.conf`（或相应的 `$XDG_CONFIG_HOME` 目录），保存来源、路径、显示选项及 Codex 的账号标识摘要和每周额度采样。采样包含时间、重置时间和已用百分比，不保存令牌、对话正文或费用明细。移除监控会清除该来源的额度采样，保留原始登录文件和会话。

## 编译和离线测试

需要 CMake 3.24+、C++20 编译器和 Qt 6.2+。首次配置会下载校验过的 yyjson 源码。在 Ubuntu 24.04 上运行

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-svg-dev libxcb1-dev qt6-qpa-plugins
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/src/linux/quotabar --demo
```

可执行 `cmake --install build --prefix "$HOME/.local" --strip` 安装到个人目录，需确保桌面会话的 PATH 包含 `~/.local/bin`。只编译解析器测试时，配置阶段传入 `-DQUOTABAR_BUILD_LINUX=OFF` 即可跳过 Qt。

[返回项目首页](../README.md) · [Windows 指南](windows.md)
