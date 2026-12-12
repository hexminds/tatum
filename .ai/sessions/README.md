# 会话交接记录

每轮 AI 协作结束写一份，命名 `SESSION-<YYYYMMDD>-<两位序号>.md`。

- 模板与规则：`docs/process/session-handoff.md`。
- 检索入口：`INDEX.md`（日期 / 会话 / 主体 / 位置），会话启动只读最新一份。
  `INDEX.md` 是生成物：写完记录后跑 `python tools/gen_ai_index.py`，不要手改。
- 记录「这一轮实际发生了什么」；`docs/development-status.md` 记录
  「现在在哪儿」，`docs/development-log.md` 记录「怎么走到今天的」。
- **只归档，不删除**：跨月后移到 `archive/<YYYY-MM>/`（2026-11 及更早已在 `archive/2026-11/`）。
- 单份 ≤ 8 KB（`tools/check_context_budget.py` 门禁）；细节写进 log，交接只留结论与指针。
