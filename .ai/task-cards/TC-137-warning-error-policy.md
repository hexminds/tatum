---
card_id: TC-137
title: 警告分级：-W/-w 选项族与 warning→error 提升（T8 收尾）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-26
related_adr: [ADR-0100]
related_task: [T8]
related_inv: [INV-01, INV-05, INV-06, INV-08]
---

# TC-137 警告分级：-W/-w 选项族与 warning→error 提升

> **L2**：改 CLI 契约、公共 `TatumOptions` 结构与诊断级别语义，
> 必须先有 `Accepted` 的 ADR-0100。范围按 ADR-0100 D1/D6：CLI +
> 公共 API 字段；配置文件键、NASM 语义分类词表、enable 恢复语义
> 均不在本卡内。

## 目标与取证事实

NASM 3.02 `nasm -h -w` 与逐例实测（ADR-0100 §1.1）：

- `-Werror`/`-w+error` 把全部 warning 提升为 error；`-Werror=<类>`
  只提升一类；`-Wno-error[=<类>]` 反向；`-Wno-<类>` 禁用该类。
- 提升后 stderr 级别变 `error`、退出码 1、不产目标文件，文案保留
  原类别标签；`--suppress` 语义在 Tatum 已由 ADR-0057 固定。
- Tatum 有 491 码 / 11 前缀、warning 不影响退出码、无默认 off 的
  warning；`--suppress` 已在发射点完全丢弃（ADR-0057 D4）。

## 设计方案（五要素）

1. **改动点与文件**
   - `src/cli.{c,h}`：`OPTIONS[]` 增 `Werror`、`Wno-error`、`w`
     短选项；`usage()` 增说明；在 `cfg.suppress` 合并前后解析
     `-Wno-<spec>` / `-w-<spec>`（并入抑制并集）与提升操作。
   - `src/diag.{c,h}`：`Diag` 增 `warn_error_all` 与有序覆盖表；
     `diag_configure_warnings()` 由 `bind_diag()` 调用；`report()`
     在抑制之后、计数之前提升级别。
   - `src/diag_suppress.h`：复用 `diag_suppress_check()` 校验
     提升规格；增加「规格是否指向 warning」的静态判定，供 CLI
     与 diag 共用，避免两处口径漂移。
   - `src/diag_codes.def` + 生成物：新增 `CL023`（error）。
   - `include/tatum/tatum.h`：`TatumOptions` 增 `warn_error`、
     `warn_error_specs`、`n_warn_error_specs`；默认 0/NULL 即无提升。
   - `tests/unit_tests.py`、golden、`docs/syntax-v0.1.md`、
     `docs/comparison/nasm-gap-analysis-2026-11.md`、状态与编年。

2. **数据语义**
   - 规格词表沿用两位前缀 / 五位码；判定顺序：精确码 > 两位前缀 >
     全局布尔；同级后写覆盖前写。
   - 抑制先于提升：被 `--suppress` / `-Wno-` 丢弃的 warning 不产生
     error；note 永不提升；error 不可抑制。
   - 提升只改 `report()` 的 `level`，码与文案不变；提升至 error 后
     计入错误数、受 `--max-errors`、触发回溯钩子、退出码 1。

3. **错误与边界**
   - 纯 enable（`-W<spec>` / `-w+<spec>`，除 `error` 形式）报
     `CL023` 并退出码 2；未登记规格、只含 error 码的规格同样 `CL023`。
   - `-Werror=` 空规格、`-Wno-error=` 空规格报 `CL023`。
   - 不带任何 `-W` 选项时所有既有 golden 与三判据逐字节不变；
     `--show-config` 输出不变（D6）。

4. **测试策略（红→绿）**
   - 红阶段先加 `TestWarningErrorPolicy`（10 例）：全局提升 error、
     `-Werror=PP072` 只提升一条、`-Werror=PP` 提升前缀、
     `-Werror -Wno-error=PP072` 覆盖、`-Wno-PP072` 禁用优先、
     `--suppress PP072 -Werror` 不产生 error、`-Wuser` 报 `CL023`、
     `-Werror=CL020` 报 `CL023`（note）、`-Werror=AS014` 报 `CL023`
     （error）、`PP072` 提升后退出码 1 且无产物。
   - 补 C 单测验证库 API 字段生效；不新增运行时依赖。
   - 绿色后跑 Debug/Release CTest、`unit_tests.py`、三判据、七道门禁。

5. **文档同步**
   - `syntax-v0.1.md` §9 CLI 表加 `-W` 族与有意偏离；
     `nasm-gap-analysis-2026-11.md` §1 T8 的 `-w/-Werror` 行改「部分/已落地」并注明偏离。
   - `docs/development-status.md` / `docs/development-log.md` /
     `.ai/sessions/` 交接；ADR-0100 转 Accepted。

## 白名单（允许改动）

`include/tatum/tatum.h`、`src/cli.{c,h}`、`src/diag.{c,h}`、
`src/diag_suppress.h`、`src/diag_codes.def`、`src/diag_codes_table.h`、
`tests/`、`tests/golden/expected/`、`docs/adr/README.md`、
`docs/adr/0100-warning-error-policy.md`、`docs/syntax-v0.1.md`、
`docs/comparison/nasm-gap-analysis-2026-11.md`、
`docs/development-status.md`、`docs/development-log.md`、
`.workbuddy/memory/`。不改 `src/config.{c,h}`（D6），不改既有诊断码
文案与 `--suppress` 契约（ADR-0057）。

## 验收

- [x] ADR-0100 转 Accepted、本卡转 Confirmed（人工批准范围）
- [ ] 红阶段：新用例在改实现前 10/10 失败
- [ ] 绿阶段：10/10 通过，`CL023` 计数与调用点全部登记
- [ ] 不带 `-W` 时 golden、三判据、七道门禁逐字节零变化
- [ ] Debug/Release CTest 各 280/280、`unit_tests.py` 全绿
- [ ] 受控文档、ADR 索引、状态与编年同步
- [ ] 提交信息含 type 前缀与 TC-137/ADR-0100 锚点（待用户授权）

## 实际改动 / 偏离项

- 已按方案落地：`src/cli.c` 短选项 `W`/`w` 与解析、`src/diag.{c,h}`
  的全局布尔 + 有序覆盖表、`src/diag_suppress.h` 共用校验、
  `preproc.c:bind_diag()` 装填公共 API 字段、新码 `CL023` 并重生成
  码表与 `docs/diagnostics.md`。
- **偏离/边界**：① 规格词表用 Tatum 两位前缀/五位码，不照搬 NASM 语义类；
  ② 纯 enable 明确报 `CL023`；③ 不加配置键、`--disasm` 组合报 `CL006`
  （ADR-0100 D3/D6/D7）；④ `TatumOptions` 增三个字段，未承诺 ABI 稳定。
- **调用点计数**：新增三处 `diag_*_c`（CLI 规格错 `CL023`、库规格错
  `CL023`、disasm 组合错 `CL006`），798→802（拆 CLI 报错分支后又多
  一处）。期间怀疑诊断码生成器的「包装出口」启发式会把新函数误判
  （形参含 `code` 且邻近有 `diag_*_c`），把 `warn_is_error()` 参数改名
  `diag_code` 后计数未变，确认 802 即真实值。
- **验证**：红阶段 10 例在改动前二进制上全红；绿阶段 10/10；
  C 单测 `test_diag` 124→133（公共 API 提升与 `-PP072` 取消提升两路径）；
  `unit_tests.py` 346→356；Debug/Release CTest 各 280/280；
  三判据与七道门禁全绿；诊断码 491→492、调用点 798→802。
- **环境**：VS 2026 更新后旧构建树 `temp/build-rel` 缓存的 cl.exe 路径
  失效，改用新建的 `temp/build137-rel` / `temp/build137-dbg`。
