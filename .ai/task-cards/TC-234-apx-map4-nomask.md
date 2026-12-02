---
card_id: TC-234
title: BUG-049：APX map4 四形式补 NM（禁掩码与广播）
level: L1
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: []
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-234 BUG-049：APX map4 四形式补 `NM`

## 状态

Confirmed（2026-12-02T08:15:00+08:00 用户经选项卡片选定「修 BUG-049」，
选项说明为「四条 map4 行加 NM，补矩阵负例与反汇编负例，跑四判据」，
即本卡 §设计方案 的授权依据）
Completed（2026-12-02T08:35:00+08:00 红→绿与四判据完成，文档已收口；
2026-12-02T08:15:21+08:00 经用户授权提交 `028c742` 并推送 origin/master）

## 目标

`push2` / `push2p` / `pop2` / `pop2p` 四条 EVEX map4 形式漏了 `NM`，导致
`push2 rax{k5}, rbx` 被编成 `62 f4 7c 1d ff f3`（EVEX.aaa=5）并被同字节回读为
`push2 rax{k5}, rbx`，而 NASM 3.02 报 `mask not permitted on this operand`。
本卡补上 `NM`，并补两侧负例与表锁缺口。

## 依据

- 缺陷记录：`.ai/bug-log.md` BUG-049（现象 / 根因 / 修法）
- 规范条款：XED `datafiles/apx-f/apx-evex-dec.txt`（`EVAPX()` 的
  `MASK[0-1]==0`）、`apx-fields.txt`（aaa[1:0]=0、aaa[2]=NF）、
  `docs/comparison/intelxed-crosscheck-2026-12.md` §3.2
- 取证：NASM 3.02 `-f bin` 实测（本卡 §验证方式 的红阶段记录）
- 设计章节：`docs/design-insn-tables.md` §5（`NM` 的语义与收窄经过，
  1245 行「权限模型的一处收窄」）
- 取证层级：ADR-0054 §9（硬件 > 手册 > 参考实现 > 解码器）

## 变更级别与理由

**L1**：`insns.dat` 第一层纯数据行 + 测试补强，不新增编码种类、不改生成物
契约、不改公共 API 与 CLI、不改语言可见行为（合法编码字节零变化）。
`nasm_syntax_matrix.py` 的 `classify()` 收紧属于「让实现符合脚本自述语义」
（脚本第 21 行定义 `nasm_err` 为「两侧都必须拒绝」，实现只看了 NASM 一侧），
不改 `docs/testing.md` §1.1 的验证矩阵，故不触发 L2。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：四条 APX 行加 `NM`（`EVEX.LIG.NDD.B1.NM.NP.M4:FF/6`
     等），并补注释说明「B1 不是广播、aaa 低两位必须为 0」。
   - `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重新生成，
     **不手改**（INV-02）。
   - `tests/unit/test_lang_asm.c`：TC-230 块的负例组补五个掩码写法。
   - `tests/unit/test_lang_disasm.c`：TC-230 块补三条 `aaa != 0` 的 `db` 退化。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc234-*` 三条并登记
     `nasm_err`；`classify()` 收紧成「nasm 拒绝且 tatum 也拒绝」。
   - 文档：`development-status.md` / `development-log.md` / 交接记录。
2. **取向**
   - 只借现成的 `NM` 字段（`InsnForm.nomask`），不新增 APX 专用标志。
   - 不碰 `emit_evex_prefix()` 与 `parse_evex()`：两侧已有 `nomask` 消费点
     （`lang_asm.c:7746` 报 `AS213`、`lang_disasm.c:1812` 判 aaa≠0 即拒），
     数据到位即生效。
   - `B1` 保持原样：它管的是「EVEX.b 恒为 1」，与掩码无关。
3. **兼容性与影响面**
   - 合法编码零变化：`push2 rax, rbx` 仍是 `62 f4 7c 18 ff f3`，
     `.nomask` 只在有装饰符时生效。
   - 反汇编侧：`aaa != 0` 的字节从「认成 push2」变为 `db`（BUG-049 的第二个
     症状：`62 f4 7c 1c` 的 aaa=4 实为 NF=1）。
   - 计数变化：形式数、助记符数、能力键、诊断码均不变；`test_lang_asm`、
     `test_lang_disasm` 与矩阵用例数各 +N。
4. **被否决的方案与理由**
   - **新增 `NOAAA` 标志**：将来建模 NF（`aaa[2]`）时要单独区分，但当前只需
     表达「aaa 必须为 0」，`NM` 已经够；提前造标志会让 NDS/NF 批次再来一次
     改名——那是 ADR-0170 §6 留给后续批次的活。
   - **在 `emit_evex_prefix()` 里按 `map == 4` 硬编码拒绝 aaa**：违反 INV-03
     （行为必须由数据表驱动），且会把将来合法的 NF 形式一并挡死。
   - **只补编码器、不管反汇编**：BUG-049 的另一半就是「同字节回读成 `{k5}`」，
     只改一侧会让往返仍不一致。
5. **验证方式**
   - 红阶段（改前实测，2026-12-02T08:12）：五个写法 NASM 全部
     `mask not permitted on this operand`、tatum 全部接受并产出
     `62 f4 7c 1d`、`62 f4 7c 9d`、`62 f4 7c 1b`、`62 f4 fc 19`（两条）。
   - 绿阶段期望：五个写法全部 `AS213`；`62 F4 7C 1D FF F3`、
     `62 F4 7C 9D FF F3`、`62 F4 7C 1B 8F C3` 解码为 `db`；合法七条字节不变。
   - 四判据：矩阵（含新增 `tc234-*`）、Debug/Release CTest、
     审计 `--check`、`check_insn_tables.py`；0 warning。

## 白名单（允许改动的文件）

- `tools/insns.dat`
- `src/lang_insn_tables.h`（生成物）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `.ai/bug-log.md`（BUG-049 状态回写）
- `docs/development-status.md` / `docs/development-log.md`
- `.ai/task-cards/TC-234-apx-map4-nomask.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T08:30）：
  - `tools/insns.dat`：四条 APX 行加 `NM`，并把注释补成「`B1` 不是广播、
    `aaa` 低两位必须为 0、bit2 是 NF」。
  - `src/lang_insn_tables.h`：重生成，只有四个 `.nomask` 由 0 变 1
    （1713 助记符 / 3531 形式不变）。
  - `tests/unit/test_lang_asm.c`：五个掩码负例（`{k5}`、`{k5}{z}`、
    `push2p {k1}`、`pop2 {k3}`、`pop2p {k1}`）。
  - `tests/unit/test_lang_disasm.c`：三条 `aaa != 0` 的 `db` 退化，向量取
    五字节（`62 F4 7C 1D FF` 等）——形式未命中时回退只吃「前缀 + 操作码」，
    ModRM 的长度要靠形式才定得下来，喂六字节会让断言 `len == n` 失败。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc234-*` 三条并登记
    `nasm_err`；`classify()` 收紧为「两侧都拒绝」。
  - 文档：BUG-049 回写修复/验证并补第三条教训；`development-status.md`
    第 206 条与计数表；`development-log.md` 条目；本卡。
- 验证：红阶段五个写法 tatum 全部接受（`62 f4 7c 1d` / `9d` / `1b`、
  `62 f4 fc 19` 两条）、NASM 全部拒绝；绿阶段全部 `AS213`，合法七条字节不变，
  三条非法 `aaa` 字节退回 `db`；`test_lang_asm` 12981→**12991**、
  `test_lang_disasm` 8090→**8099**；矩阵 1340→**1343**（不符 0）；
  `check_insn_tables.py` 通过；审计 1268/10/599 与 `--check` 一致；
  Debug/Release 各 **284/284**、0 warning。
- 偏离项：无。卡内方案与实际改动一致；`NM` 与 `B1` 的先后顺序按既有行
  惯例写成 `B1.NM`，生成器不校验标志顺序。
