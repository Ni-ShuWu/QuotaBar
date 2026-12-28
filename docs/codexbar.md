# 在 QuotaBar 读取 CodexBar 额度报告

在已安装并配置好 [CodexBar CLI](https://github.com/steipete/CodexBar/blob/main/docs/cli.md) 的机器上导出 `usage` 报告，在 QuotaBar 里选择生成的 JSON 文件。可以跨机器复制。QuotaBar 只读取这个本地文件，不执行 CodexBar 命令，也不会用报告中的地址或账号向服务商发送请求。重新导出到同一路径，刷新 QuotaBar 即可看到新数据。

## 导出

Linux 终端中可运行

```sh
umask 077
codexbar usage --format json --json-only > "$HOME/codexbar-usage.json"
```

如果可以在 PowerShell 中调用 CLI，使用 UTF-8 输出，避免旧版 Windows PowerShell 的 `>` 重定向默认生成 UTF-16 文件。

```powershell
codexbar usage --format json --json-only | Set-Content -Encoding utf8 -Path "$HOME/codexbar-usage.json"
```

导出同一个服务的多个账号时，指定一个提供商并添加 `--all-accounts`。例如在 Linux 上导出 Codex 的所有可见账号

```sh
codexbar usage --provider codex --all-accounts --format json --json-only > "$HOME/codex-accounts.json"
```

**原始报告可能含邮箱、组织和错误信息。** 请保存在仅本人可读的目录，避免提交到仓库。定时更新建议先写临时文件，确认内容有效后替换原文件，以免刷新时读到半份报告。

## 可显示的内容

- 对照上游的 [120 个内置服务标识](https://github.com/steipete/CodexBar/blob/main/docs/provider-ids.md) 显示服务名。新增服务若沿用相同结构，也可以按简短标识显示。这里的兼容范围是通用报告格式，各服务的直接登录和联网查询另计。
- 读取 `usage.primary`、`secondary`、`tertiary`、`extraRateWindows`。按实际周期显示剩余额度和重置时间，跳过未知或占位窗口。参照[上游 Linux 实现](https://github.com/steipete/CodexBar/blob/main/Integrations/Linux/Shared/Usage.js)合并 Antigravity 中同一模型池的重复窗口。
- 读取 `credits`、`resetCredits.available`、`usage.providerCost` 和 `usage.details` 里能识别的数值行。明细中的百分数保留原意，不转换成剩余额度。图表和自由文本详情不导入。
- 同一报告里可以混合多个服务和账号。账号以遮盖后的邮箱片段和短标记或单独的短标记区分，原始错误内容不展示。快照优先取 `usage.updatedAt`，其次取积分或预算数据的更新时间。

文件应为 UTF-8 编码的 JSON 对象或数组，最多 16 MiB、256 条记录。每个账号最多显示 32 项，其中额度窗口最多 24 项。请使用 `usage` 输出，仪表盘、配置、登录文件和 TOON 输出不适用。
