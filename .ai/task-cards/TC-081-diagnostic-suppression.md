---
card_id: TC-081
title: 按码抑制诊断（--suppress / 配置项 / TATUM_SUPPRESS，ADR-0057）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0057, ADR-0056]
related_task: [TC-080]
related_inv: [INV-06]
---

# TC-081 按码抑制诊断

## 目标

按 ADR-0057 落地抑制机制：`warning`/`note` 可按码或按前缀关闭，三个来源
（环境变量 / 配置文件 / 命令行）取并集，`error` 不可抑制，生效表在
`--show-config actual` 回显。

## 依据

- `docs/adr/0057-diagnostic-suppression.md` D1–D7
- 上游：ADR-0056 §6 条件 3；用户选「三处都支持 / `--suppress <码|前缀>` /
  error 不可抑制 / 静默 + 配置回显」

## 变更级别与理由

L2（新增用户可见选项与环境变量、配置文件新键、三个新码、一个生成物）。
不破既有输出：不带抑制参数时行为逐字节不变。

## 设计方案（编码前必填）

1. **生成物 `src/diag_codes_table.h`**（D6）
   ```c
   /* 由 tests/gen_diag_codes.py 生成，请勿手工编辑 */
   static const DiagCodeEntry DIAG_CODE_TABLE[] = {
       {"CL001", DIAG_ERROR},
       ...
   };
   #define DIAG_CODE_TABLE_LEN 421
   ```
   `DiagCodeEntry` 定义在 `src/diag_codes_table.h` 自身的守卫块里之前？不行
   ——生成物不该定义类型。类型放 `src/diag.h`：`typedef struct { const char
   *code; int level; } DiagCodeEntry;`。生成物只含数组。
   校验第 6 条：重新生成的内容与已提交文件逐字节一致。

2. **`Diag` 扩展**（`src/diag.h` / `diag.c`）
   ```c
   #define DIAG_MAX_SUPPRESS 64
   typedef struct Diag {
       ...
       char suppress[DIAG_MAX_SUPPRESS][6]; /* "AS014" 或 "AS" */
       int  n_suppress;
       int  suppressed;                     /* 被丢弃的诊断条数 */
   } Diag;
   ```
   - `int diag_add_suppress(Diag *d, const char *spec, char *err, size_t n)`：
     校验长度/前缀/登记/级别，成功写入表并返回 0；失败返回 -1 并填 `err`。
     **由调用方决定错误码**（CLI 用 `CL017`/`CL018`/`CL019`，库内直接返回）。
   - `static bool is_suppressed(const Diag *d, const char *code)`：长度 2 比
     前缀，长度 5 全比。
   - `report()` 最前面（计数之前）：`if (level != DIAG_ERROR &&
     is_suppressed(d, code)) { d->suppressed++; return; }`。

3. **`TatumOptions` 增加两个字段**（`include/tatum/tatum.h`）：
   `const char *const *suppress; int n_suppress;`。`preproc.c` 在建立 `Diag`
   后逐条 `diag_add_suppress`（失败时按 `CL018` 报并返回 1——库调用方给错
   规格不该静默）。

4. **配置项**（`src/config.h` / `config.c`）：`char suppress[64][6]; int
   n_suppress;`，键 `"suppress"` 值为字符串数组；`config_print_json` 输出。
   解析时用同一套校验（复用 `diag_add_suppress` 需要 Diag 实例，改为抽一个
   不依赖 Diag 的 `diag_suppress_check(spec, &level)` 更好：返回 0=合法
   （level 回填）、-1 长度非法、-2 未登记）。

5. **CLI**（`src/cli.c`）：OPTIONS 加 `{"suppress", 0, true}`；帮助文本；
   解析顺序固定为 **环境变量 → 配置文件 → 命令行**（并集），任何一条非法
   立即 `diag_tool_error_c` 并退 2（用法错误）。合并表统一放在 `TatumConfig`
   里，最后赋给 `TatumOptions`。

6. **测试**
   - `tests/unit/test_diag.c`：直连 `diag_add_suppress` 的六种情形。
   - `tests/unit/test_config.c`：`"suppress": ["PP"]` 解析与回显。
   - `tests/golden`：`--suppress PP072` 下 `%warning` 不输出且退 0；
     `--suppress PP071`（error）输出 `tatum: error[CL017]: …`。
   - `gen_diag_codes.py --self-test` 增加脏表用例（6 → 7）。

7. **文档**：`09-operations.md` §7、`guide-user-manual.md` §2.2/§6、
   `syntax-v0.1.md` §8.4、`diagnostics.md`（生成）、`adr/README.md` 登记
   ADR-0057、`00-index.md` 若需要。

## 验收标准

- [x] 不带抑制参数时，全部 golden 与单测输出逐字节不变（show-config 的期望
      文件因新增键而 +1 行，属预期变更）
- [x] `--suppress` / `TATUM_SUPPRESS` / `"suppress"` 三来源并集生效
- [x] `error` 码被拒（`CL017`）、未登记与长度非法被拒（`CL018`）、
      超过 64 条被拒（`CL019`）
- [x] `--show-config actual` 回显合并后的抑制表
- [x] `src/diag_codes_table.h` 与 `.def` 一致，门禁第 6 条 + self-test 7/7
- [x] Debug + Release 完整 ctest 全绿（各 253/253）；两配置 0 警告
- [x] 受控文档升版；ADR-0057 登记进 `adr/README.md`
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/diag.h` / `src/diag.c`：`Diag` 加 `suppress[64][6]` / `n_suppress` /
  `suppressed`；`diag_add_suppress()`；`report()` 在计数前丢弃被抑制的
  warning/note。
- `src/diag_suppress.h`（新增）：`diag_suppress_check()` 作为 `static inline`
  ——**因为 `test_config` 不链核心库**，放 `diag.c` 会 LNK2019。
- `src/diag_codes_table.h`（新增，生成物）：`{码, 级别}` 静态表。
- `tests/gen_diag_codes.py`：`render_table()` / `validate_table()`，第 6 条
  校验，`--self-test` 6 → **7**。
- `src/config.h` / `config.c`：`suppress[64][6]` + `n_suppress`；`"suppress"`
  键解析（复用 `diag_suppress_check`）、打印。
- `src/cli.c`：`--suppress` 选项与帮助、`parse_suppress_value()`（逗号分隔 +
  去重）、`merge_suppress()`、`TATUM_SUPPRESS` 环境变量、三来源并集；
  **顺带清掉 42 处 `;;`**（TC-077 折行脚本残留）。
- `include/tatum/tatum.h`：`TatumOptions.suppress` / `n_suppress` +
  `TATUM_MAX_SUPPRESS`。
- `src/preproc.c`：`bind_diag()` 把 `opt` 的抑制表交给 `Diag`，非法规格在
  bind 之后报 `CL017`/`CL018`/`CL019`。
- `src/diag_codes.def`：新增 `CL017`/`CL018`/`CL019`，码表 421 → **424**。
- 测试：`test_diag` 86 → **100**、`test_config` **300**（含 `same_config`
  的抑制表比较）；四个 golden 用例 + `tests/test-cases.cmake` 四条说明；
  `expected/show_config_*.json` 加 `"suppress": []`。
- 文档：新增 `docs/adr/0057-diagnostic-suppression.md`；`adr/README.md`、
  `09-operations.md` §7、`guide-user-manual.md` §2.2 + 诊断章、
  `syntax-v0.1.md` §8.4、`diagnostics.md`（生成）、`development-status`、
  `development-log`。

**红/绿证据**

- 绿：`gen_diag_codes --check` `OK 424 / 592`；`--self-test` 7/7；
  Debug / Release 各 **253/253**；五道文档门禁 + `doc_version` 全绿。
- 实测：`--suppress PP072` 下 `%warning` 无输出且退 0；`--suppress PP071`
  → `tatum: error[CL017]: suppress 'PP071': error codes cannot be suppressed`
  退 2；`TATUM_SUPPRESS=PP073 --suppress PP072 --suppress SY --show-config
  actual` → `"suppress": ["PP073", "PP072", "SY"]`。

**与设计方案的差异**

1. 校验函数从 `diag.c` 移到 `diag_suppress.h` 的 `static inline`——设计方案
   只写了「抽一个不依赖 Diag 的 `diag_suppress_check`」，没料到 `test_config`
   是独立编译（不链核心库），链接期才发现。
2. 覆盖率分母从 586 涨到 **592**（新增 6 个调用点：preproc 3 + cli 3），
   不是计划里写的「不变」。
3. 计划外清掉 `cli.c` 的 42 处 `;;`。

**未解决问题**：`DS`/`DB` 零调用点；ADR-0057 §6 的复审条件（按文件抑制、
`--show-suppressed`）未做。
