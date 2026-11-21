---
card_id: TC-102
title: 收窄点两族与 --number-overflow 两档
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0068, ADR-0031, ADR-0051, ADR-0057, ADR-0061]
related_task: [TC-101]
related_inv: [INV-01]
---

# TC-102 收窄点两族与 `--number-overflow` 两档

## 目标

把「表达式 64 位求值、按使用位置收窄」这半句补成一条可选的机制：默认
仍是 `error`（现状零变化），新增 `--number-overflow <error|warn>` 与配置键
`"number-overflow"`；`warn` 档下**A 族收窄点**（字段宽度固定、截断即语义）
报 warning `AS241` 并把值截断到字段宽度、照常出产物，**B 族**（值域参与
编码形式选择）仍为硬错误。

## 依据

- ADR-0068 D1–D8（本卡的实施依据）。
- 实测（2026-11-22，NASM 3.02 / tatum Debug）：`db 300`、`dw 0x12345`、
  `mov al, 300` 在 NASM 是 warning + 截断 + rc=0；`push 0x100000000` 在
  NASM 被选成 `6A 00`（`push 0`，语义错误）——这是 B 族不降级的证据。
- `AS023` 在 `src/diag_codes.def` 是 `error`，error 不可抑制
  （`diag_suppress_check`），所以 warn 档必须用新码 `AS241`。
- `check_value()` 只在 `a->pass == 2` 生效、`emit_value()` 只在第二趟调用，
  因此两档的布局与第一趟逐字节相同（ADR-0068 D6）。

## 实现要点

1. `include/tatum/tatum.h`：`TATUM_NUMBER_OVERFLOW_ERROR`（0）/
   `TATUM_NUMBER_OVERFLOW_WARN`（1）；`TatumOptions.number_overflow`。
2. `src/config.h/.c`：`number_overflow` 字段、`KEY_NUMBER_OVERFLOW`、
   `config_defaults`、值解析（`error`/`warn`）、重复键检查、`config_print`。
3. `src/cli.c`：`{"number-overflow", 0, true}`、帮助文本、`-1` 哨兵解析、
   `cfg` 覆盖、写入 `opt`；非法值 → `CL001` + rc=2。
4. `src/lang_asm.h`：`LangAsmOptions.number_overflow`；`src/lang_run.c` 透传。
5. `src/lang_asm.c`：
   - `check_value()`：A 族，warn 档发 `AS241` 后返回 true（值由调用点的
     `put_le`/`put8` 截断）；error 档维持 `AS023`。
   - `emit_value()`：A 族，warn 档发 `AS241` 后继续写低 `width` 字节；
     `trunc`（`wrap`）保持无诊断。
   - B 族三处（`imm8_ext_fits` 两处、`AS200`、`AS201`、`AS205`）**不动**。
6. `src/diag_codes.def`：新增 `DIAG_CODE(AS241, warning, ...)`；
   `tests/gen_diag_codes.py` 重生成 `src/diag_codes_table.h` 与
   `docs/diagnostics.md`。
7. `src/expr.c`（ADR-0068 D9）：`parse_charconst` 改为解转义，与 lang 的
   `decode_quoted` 同一集合；抽出 `decode_charconst()` 供
   `expr_charconst_nbytes()` 复用；新增 `EX055`。
8. `src/preproc.c`（D9）：`PP027` 判据加 `expr_charconst_nbytes(...) >= 2`。

## 验收

- 单测：warn 档 `db 300` → `2C` + 一条 `AS241`；`mov al, 300` → `B0 2C`；
  B 族（负移位计数、符号扩展 imm8 兜底）在 warn 档仍报错；warn 档产物与
  `trunc` / `& 0xFF` 同字节。
- 单测（D9）：`%assign X '\n'` 折成 10、`db X` 出 `0A`；`db trunc(X)` 也是
  `0A`（修复前静默 `5C`）；`%assign K 'A'` 不报 `PP027`、`'ab'` 仍报；
  未知转义与 `\x` 后非十六进制报 `EX055`。
- 配置单测：键解析、默认 `error`、非法值拒收、`--show-config` 往返。
- CLI：`--number-overflow bogus` → `CL001` + rc=2。
- Golden：warn 档字节级用例（数据 + 立即数），默认档负例仍拒收。
- 抑制：`--suppress AS241` 下 stderr 无输出、产物不变。
- 全量 ctest 双配置全绿；七道门禁全绿。

## 实际改动 / 偏离项（完成后填写）

### 改动

- `docs/adr/0068-number-overflow-mode.md`（新增，D1–D9）、`docs/adr/README.md`
- `include/tatum/tatum.h`：`TATUM_NUMBER_OVERFLOW_ERROR/WARN`、
  `TatumOptions.number_overflow`
- `src/config.h` / `src/config.c`：`number_overflow` 字段、`KEY_NUMBER_OVERFLOW`、
  默认值、解析、重复键、`config_print`
- `src/cli.c`：`--number-overflow`（选项表、帮助、解析、cfg 覆盖、opt 透传）
- `src/lang_asm.h` / `src/lang_run.c`：`LangAsmOptions.number_overflow`
- `src/lang_asm.c`：`Asm.number_overflow`、`asm_init()` / `relax_step()` 多一个
  参数、`check_value()` 与 `emit_value()` 的 warn 分支
- `src/expr.c` / `src/expr.h`：`decode_charconst()`（一份实现）、
  `expr_charconst_nbytes()`（新导出）、`parse_charconst()` 改解转义
- `src/preproc.c`：`PP027` 判据加 `expr_charconst_nbytes(...) >= 2`
- `src/diag_codes.def`：`AS241`（warning）、`EX055`；生成物
  `src/diag_codes_table.h` 与 `docs/diagnostics.md` 重出
- 测试：`test_lang_asm`（warn 档 9 个断言块）、`test_config`（键与往返）、
  `test_directives`（5 个字符常量/转义用例）、
  `tests/golden/cases/number_overflow_warn.tasm` +
  `expected/number_overflow_warn.hex`、
  `golden_number_overflow_warn` / `golden_number_overflow_error` /
  `golden_cli_number_overflow_invalid`、两个 `show_config` 期望文件加一行
- 文档：`syntax-v0.1.md` §2.4 / §9.7、`keywords.md`（选项 + 键）、
  `macro-system.md` §3.1、`03-requirements.md`（FR-96/97）、
  `07-traceability.md`、`plan/roadmap.md`、`development-status.md`、
  `development-log.md`、`test-cases.md`（重生成 267）

### 偏离项

- **ADR 初稿把 `push 0x100000000` 当 B 族例子，实现后纠正为 A 族**：它走
  `68 id` 这个固定 imm32 字段，warn 档下出 `68 00 00 00 00`（符合 D1 的
  「截断即语义」）。NASM 的 `6A 00` 才是 B 族错误——形式选择被截断污染。
  ADR 的观察 2、D3、§5 已按实测改写；`push` 不列入「B 族仍拒收」的清单。
- **`AS200` 没有专门用例**：它要求「形式已定为符号扩展 imm32 且值超出
  int32」，而形式选择阶段会先避开这种形式（`mov rax, 0x100000000` 直接选
  `48 B8` imm64）。保留为 error 分支，但不构造硬凑的用例。
- **`run_pipeline.cmake` 末尾加了一行 `message("${err2}")`**：warn 档的成功
  产物与 `trunc` 同字节，「有没有真的发 AS241」只能从 stderr 看，需要让
  ctest 的 `PASS_REGULAR_EXPRESSION` 能匹配到后段 stderr。
- **`expr_charconst_nbytes` 是新增的内部接口**（`src/expr.h`，不导出到
  `include/tatum/`）：它只为 `PP027` 的判据服务，避免在 preproc 里复制一份
  转义解码逻辑。
- **`tatum-dbg` 不暴露该选项**：它的 `LangAsmOptions` 走 `memset 0`，等价于
  默认 `error`。ADR-0068 的作用域只写 `tatum` 的 CLI 与配置。
