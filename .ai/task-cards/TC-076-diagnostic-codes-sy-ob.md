---
card_id: TC-076
title: 诊断码推进第四批：SY / OB 两个前缀清零
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073, TC-074, TC-075 延续]
related_inv: [INV-06]
---

# TC-076 诊断码推进第四批：SY / OB 两个前缀清零

## 目标

按 ADR-0056 D7 继续按批推进，把两个小前缀一次清零，并顺带收掉驱动里仅剩
的 3 处（属 `IO`/`CL` 既有码族）：

| 前缀 | 文件 | 调用点 | 码 |
| --- | --- | --- | --- |
| `SY` 符号表 | `src/lang_symbol.c` | 2 | `SY001`（error）、`SY002`（note） |
| `OB` 目标文件写出 | `src/lang_obj.c` | 5 | `OB001`（复用 3 次）、`OB002`、`OB003` |
| `IO`/`CL`（顺带） | `src/lang_run.c` | 3 | `IO005`、`CL006`（复用）、`CL007`（复用） |

改完后码表 100 → **106**，覆盖率 **170/586（29.0%）→ 180/586（30.7%）**；
未打码的前缀只剩 `PP`/`AS`/`DS`/`DB` 四个。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D2（可选契约，按前缀分批）、D7（其余
  模块按批推进）、D8（码绑定语义、按修复动作分族）
- 上游：TC-075 收口后用户在卡片中选择「SY + OB 小批」

## 变更级别与理由

L2（语言可见行为：诊断行多出 `[码]`）。不新立 ADR：本批只是 ADR-0056 D7 的
又一次执行，任务卡即授权。

## 设计方案（编码前必填）

1. **两个前缀各自的码族**
   - `SY001`：同一符号表里名字重复定义（`lang_symtab_define` 的 error 分支）。
   - `SY002`（note）：前一次定义的位置。与 `SY001` **必须拆开**——级别不同
     （error vs note），D6 的「一个码一个级别」不许合并。
   - `OB001`：目标格式没有对应的重定位类型（内部类型无法映射）。
     **三处复用**：ELF32、COFF、Mach-O 三个 writer 各报一次同样的意思，
     修复动作都是「要么换格式、要么别用这个重定位」。
   - `OB002`：重定位偏移超出节区末尾（ELF32 的回填越界）。
   - `OB003`：节区名超过目标格式的长度上限（Mach-O 的 `MACHO_NAME_MAX`）。
2. **驱动里 3 处的归属**（不新立前缀，按语义并入既有前缀）
   - `IO005`：读取输入文件失败（`ferror` 分支）。
   - `CL006` **复用**：`--list` 与 `--emit-asm`/`--dump-tokens` 互斥，与 CLI
     解析期那处是同一含义、同一修复动作。
   - `CL007` **复用**：`--dependencies` 之于 lang。原计划新立 `CL016`
     （「选项合法但当前前端不支持」），写完发现 CLI 侧对同一句话已用 `CL007`，
     文案一字不差、含义相同——按 D8 同码，改为扩 `CL007` 的描述。
3. **验证方式**：`gen_diag_codes.py --check`（码表与覆盖率）、完整
   Debug + Release ctest。本批不加用例：`golden_lang_asm_duplicate` 等既有
   失败用例只匹配消息正文，加码不影响。

## 允许改动的文件（白名单）

- `src/diag_codes.def`
- `src/lang_symbol.c`、`src/lang_obj.c`、`src/lang_run.c`（仅 `diag_*` → `diag_*_c`）
- `docs/diagnostics.md`（生成物）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-076-diagnostic-codes-sy-ob.md`
- `.ai/sessions/SESSION-20261121-05.md`

## 明确禁止

- 不得改任何诊断文案、级别或退出码——本批只加码。
- 不得动 `lang_asm.c`（`AS`）、`preproc.c`（`PP`）、`lang_disasm.c`（`DS`）、
  `dbg.c`（`DB`）。
- 不得把 `SY001`/`SY002` 合成一个码（级别不同）。
- 不得手改 `docs/diagnostics.md`。

## 测试计划（先于实现填写）

- 复用 `diag_codes_check` 门禁；改完先跑 `--check` 看码表/覆盖率是否对齐。
- 手工抽查两条：重复符号（`SY001` + `SY002` 两条诊断成对出现）、
  `--dependencies` 配 lang 前端（`CL007`）。
- 回归：Debug + Release 各 249 条。

## 验收

- [x] `gen_diag_codes.py --check` 绿，码表 100 → **106**，覆盖率
      **170/586 → 180/586（30.7%）**
- [x] `SY`/`OB` 两个前缀无未打码点；`lang_run.c` 清零
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）
- [x] 受控文档升版（本轮 `+0.1`）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/diag_codes.def`：新增 6 个码（`SY001`/`SY002`、`OB001`–`OB003`、
  `IO005`），码表 100 → 106；`CL007` 的描述扩成「前置未满足或该前端不支持」。
- `src/lang_symbol.c`（2 处）、`src/lang_obj.c`（5 处）、`src/lang_run.c`
  （3 处）：`diag_*` → `diag_*_c`，文案与级别一字未动。
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`、本卡、`.ai/sessions/SESSION-20261121-05.md`。

**与设计方案的差异**

1. **没新立 `CL016`**：`lang_run.c` 的 `--dependencies` 那条本想用「选项合法
   但前端不支持」的新码，写完发现 CLI 侧对**同一句话**早已用 `CL007`，文案
   一字不差、含义相同。按 D8「码绑定语义」必须同码，于是删掉新码、扩
   `CL007` 的描述。码表因此是 **106** 而非卡里预估的 107。
2. 顺带收掉 `lang_run.c` 的 3 处属范围扩大，已在卡的目标表里列明并说明理由
   （只剩 3 处，留着就是孤儿）。

**红/绿证据**

- 绿：`diag_codes --check` `OK 106 个码 / 180/586`；`--self-test` 5/5；
  手工抽查重复符号（`SY001` + `SY002` 成对出现，error 与 note 各一条）、
  `--dependencies` 之于 lang（`CL007`）；Debug + Release 各 **249/249**；
  五道文档门禁 + `doc_version --check` 全绿。

**未解决问题**：`PP`（94）→ `AS`（296，最大头）→ `DS`/`DB`。
