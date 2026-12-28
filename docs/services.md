# 在线查询额度和余额

在「更多平台」中选择服务和地区。Windows 可以直接输入密钥或令牌，由 Windows 凭据管理器保存，也可以选择从环境变量读取。Linux 版支持环境变量，也可以临时输入密钥，该账号只保留到退出程序为止。请只填写凭证本身，不带 `Bearer ` 或 `token ` 前缀。环境变量需要在启动 QuotaBar 的会话中设置，修改后请重新启动应用。

直接查询各平台时，QuotaBar 使用固定的 HTTPS 地址发起 GET 请求。Windows 的 [Kimi Code Desktop 登录](windows.md#kimi-code-desktop)优先通过本机桌面端查询。不同地区的地址和默认环境变量分开配置，查询失败不会换到另一个地区尝试。以下地址和字段参考 [CodexBar 的服务实现](https://github.com/steipete/CodexBar/tree/main/Sources/CodexBarCore/Providers)。表里的变量名由 QuotaBar 使用。

| 添加账号时选择 | 环境变量 | 显示内容 |
| --- | --- | --- |
| [Claude](https://github.com/steipete/CodexBar/blob/main/docs/claude.md) | `CLAUDE_CODE_OAUTH_TOKEN` | 5 小时、每周、分模型每周、Routines、额外用量 |
| [GitHub Copilot](https://github.com/steipete/CodexBar/blob/main/docs/copilot.md) | `COPILOT_GITHUB_TOKEN` | 高级请求、对话和补全的剩余比例或不限量 |
| [Kimi Code](https://github.com/steipete/CodexBar/blob/main/docs/kimi.md) | `KIMI_CODE_API_KEY` | `api.kimi.com` 实际返回的 5 小时、每周和月度总额度，以及月度用量明细 |
| Kimi Code (.ai) | `KIMI_CODE_INTL_API_KEY` | `api.kimi.ai` 的相同套餐窗口 |
| [Z.ai](https://github.com/steipete/CodexBar/blob/main/docs/zai.md) | `Z_AI_API_KEY` | 国际个人 Coding Plan 和 MCP |
| 智谱 BigModel | `BIGMODEL_API_KEY` | 国内个人 Coding Plan 和 MCP |
| [MiniMax 国际](https://github.com/steipete/CodexBar/blob/main/docs/minimax.md) | `MINIMAX_CODING_API_KEY` | 分模型周期额度、文本每周额度 |
| MiniMax 国内 | `MINIMAX_CN_CODING_API_KEY` | 国内套餐对应的分模型额度 |
| [DeepSeek](https://github.com/steipete/CodexBar/blob/main/docs/deepseek.md) | `DEEPSEEK_API_KEY` | 按币种显示总余额 |
| [OpenRouter 余额](https://github.com/steipete/CodexBar/blob/main/docs/openrouter.md) | `OPENROUTER_API_KEY` | 账户总充值减去总用量，单位 USD |
| OpenRouter 密钥 | `OPENROUTER_API_KEY` | 当前密钥的剩余预算，有上限时展示百分比，未返回剩余额时展示已用金额 |
| [Moonshot 国际](https://github.com/steipete/CodexBar/blob/main/docs/moonshot.md) | `MOONSHOT_API_KEY` | 开放平台可用余额，单位 USD |
| Moonshot 国内 | `MOONSHOT_CN_API_KEY` | 开放平台可用余额，单位 CNY |
| [SiliconFlow 国际](https://github.com/steipete/CodexBar/blob/main/docs/siliconflow.md) | `SILICONFLOW_API_KEY` | 国际站账户总余额，单位 USD |
| [Cline Pass](https://github.com/steipete/CodexBar/blob/main/docs/clinepass.md) | `CLINE_API_KEY` | 5 小时、每周和每月额度 |
| [OpenCode Go](https://github.com/steipete/CodexBar/tree/main/Sources/CodexBarCore/Providers/OpenCodeGo) | `OPENCODE_API_KEY` | 滚动 5 小时、每周和每月额度 |
| [OpenKodo](https://openkodo.ai/docs/api) | `OPENKODO_API_KEY` | 套餐名称、5 小时、每周和月度额度、重置时间与分模型请求数估算 |

## OpenKodo

在「更多平台 → OpenKodo」填写账号名，选择「密钥」或「环境变量」。使用环境变量时，在启动 QuotaBar 前设置 `OPENKODO_API_KEY`。也可以右键点击任意供应商标签，在「添加平台…」中选择 OpenKodo。

QuotaBar 只调用 [OpenKodo 的订阅用量接口](https://openkodo.ai/docs/api) `GET https://api.openkodo.ai/api/plugin/usage`，不调用模型。5 小时和每周额度按固定周期重置，月度额度在 `period_end` 重置。面板使用官方的已用百分比计算剩余额度，旧版积分字段不折算为美元。

模型行显示当前 5 小时内的请求数和预估上限。不同模型的计费权重可能不同，请求次数占比与套餐已用百分比可能有差异。服务未返回的窗口会自动隐藏。

## 凭证和权限

- Claude 也可选择 Claude Code 本机登录。读取 `CLAUDE_CONFIG_DIR` 或默认用户目录 `~/.claude` 下的 `.credentials.json` 中的 `claudeAiOauth.accessToken`，不写回文件。令牌需要 `user:profile` 权限。普通 Anthropic API Key 和仅支持推理的令牌无法查询订阅额度。令牌过期后请在 Claude Code 重新登录。
- Copilot 需要获准访问 `api.github.com/copilot_internal/user` 的 GitHub OAuth 令牌。该内部接口可能变化，目前仅支持 GitHub 公共站点。
- Kimi Code 支持套餐密钥，Windows 还可直接[跟随 Desktop 当前登录](windows.md#kimi-code-desktop)。查询 Moonshot 开放平台余额需要单独的开放平台密钥。
- Kimi Code 的[新版额度字段](https://github.com/MoonshotAI/kimi-code/blob/main/packages/account/src/managed-usage.ts)决定显示哪些周期。服务同时返回新旧格式时，仅用重置时间吻合的旧计数校准已有窗口。若提供月度明细，Kimi Code 和其他功能的已用百分比都以月度总额度为分母。
- MiniMax 需要有查询套餐权限的 Coding Plan 密钥。
- OpenRouter 的余额和密钥查询分别使用 `/api/v1/credits` 和 `/api/v1/key`。部分密钥只能读取本身用量，此时请选择「OpenRouter 密钥」。
- 仅显示响应中能识别的额度和余额。缺少 5 小时窗口时不补占位行。余额可为负数，按原币种显示。未接入浏览器登录或团队用量的服务可尝试[本地报告](codexbar.md)。

请求地址和解析代码见 [services.h](../src/services.h)。[离线测试](../tests/services.cpp) 使用模拟响应，覆盖两套 Kimi 数据格式、地区选择、余额和空值等情况，无需联网或提供令牌。
