# Codex 订阅日期

订阅日期描述当前套餐的结算状态。5 小时和每周额度的重置时间独立显示。QuotaBar 不会用重置时间、登录令牌过期时间或上次刷新时间推算订阅日期。

| 显示含义 | 依据 |
| --- | --- |
| 续费 | 服务明确给出有效期和自动续费标记 `will_renew: true` |
| 到期 | 服务明确给出有效期和 `will_renew: false` |
| 有效至 | 登录文件中存在同一账号的有效期，自动续费状态未知 |

## 在线账号

1. 使用当前监控目录内 `auth.json` 的 Codex 登录，先读取 `https://chatgpt.com/backend-api/wham/usage`。若响应给出 `active_until` 和布尔型 `will_renew`，直接使用这组日期。
2. 查询额度成功、未提供日期、套餐非 Free 且登录文件有有效账号 UUID 时，向同一主机发送只读请求 `GET /backend-api/subscriptions?account_id=<UUID>`。复用同一访问令牌和 `ChatGPT-Account-Id`，禁用重定向及浏览器 Cookie。若响应明确包含账号 ID，必须匹配当前账号。日期格式或续费标记无法识别时忽略该响应。
3. 订阅接口无法提供日期时，检查同一登录文件的 `tokens.id_token`。仅使用 `https://api.openai.com/auth` 中 `chatgpt_account_id` 与当前账号匹配、`chatgpt_subscription_active_until` 仍在未来的记录。该值来自登录时的本地快照，可能滞后。此解析不校验签名，仅用于辅助展示，不能用于身份验证、账号选择或授权。

[上游 CodexBar](https://github.com/steipete/CodexBar/blob/main/Sources/CodexBarCore/OpenAIWeb/OpenAIDashboardFetcher.swift) 可以通过已登录的网页会话读取订阅详情。QuotaBar 只使用已配置的 Codex 登录。部分 CLI 登录缺少账单访问权限，可能只显示额度。订阅请求失败不影响额度刷新。以 ChatGPT 账户中的实际订阅信息为准。

## 本地报告

[导入 CodexBar 的 JSON 报告](codexbar.md) 时，读取当前条目 `usage.subscriptionExpiresAt` 或 `usage.subscriptionRenewsAt`。Codex 条目缺少这些字段时，尝试同一条目的 `openaiDashboard`。如果报告列出的账户 ID 或邮箱彼此冲突，则跳过这个补充来源。导入过程不发起网络请求。仅含日期的值保留原日期，带时区的时间按本地时区显示。

[离线测试](../tests/subscription.cpp) 使用合成数据，覆盖续费、到期、日期缺失、免费套餐、账号不匹配、错误响应、本地登录字段和上游报告。未用真实账号验证账单接口权限。
