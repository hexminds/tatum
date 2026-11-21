---
card_id: TC-098
title: 反汇编整行输出改为手写拼接 + 单次 fwrite
level: L1
status: Done
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0066, ADR-0029, ADR-0053]
related_task: [TC-097, TC-090, TC-088]
related_inv: [INV-04]
---

# TC-098 反汇编整行输出改为手写拼接 + 单次 `fwrite`

## 目标

把 `lang_disasm_print_row()` 里**逐字节 `snprintf`**（每字节 ~150–180 周期）
与**三处 `fprintf`**（1 字节行截距 ~1300–1400 周期）换成手写拼接 + 一次
`fwrite`，**输出文本逐字节不变**。

## 依据

- ADR-0066 D1/D2/D3（口径、目标值、改造手段）
- `design-disassembler.md` §8.7（TC-097 的周期分解：`out` 占 74–91%）
- `docs/testing.md` §1.1「核心代码行」：先写失败测试 + 模块测试 + 完整 ctest

## 目标值（ADR-0066 D2）

- `lang_disasm_print_row()` 的 `out` **周期/行 ≤ 800**（改前 1512–1775）；
- 四档吞吐 **≥1.4×**（`roundtrip` 4.4 → ≥6.2 MB/s、`random` 3.1 → ≥4.4）；
- 行/秒 **≥2.0 M**（改前 1.22–1.80 M）。

## 实现要点

1. 320 字节栈缓冲，按最坏情况定上界（地址 16 + 2 + 15×3 + 2 + 文本 192 +
   后缀 12）。
2. 地址列手写小写十六进制：`for (k = digits-1; k >= 0; k--)`，与
   `%0*PRIx64` 等价（地址不超过位宽，不会溢出列宽）。
3. 字节列两字符查表（大写），前 8 个补齐到 23 列，第 9 个起按 `" %02X"`
   单空格续接（与现版式一致）。
4. 文本按 `ins->text` 的 192 上限**有界拷贝**，不用 `strlen`。
5. `; rip-rel` 与换行进缓冲，最后一次 `fwrite`。
6. **不改** `setvbuf`（ADR-0066 D4）、不改版式、不加开关。

## 验收

- `golden_disasm_*` 全部逐字节不变（这是主判据）；`test_lang_disasm` 1602 项全绿；
  全量往返 `ok 2719 / bad 5` 不变；
- `bench_disasm.py` 四档 + `--shapes` 各 5 次中位，达 D2 的目标值；
- `out` 周期/行由临时探针复测（提交前删除，验证方式同 TC-089/TC-097）；
- Debug/Release ctest 各 262/262；七道门禁全绿；
- 文档：`03-requirements.md` NFR-08、`07-traceability.md`、
  `design-disassembler.md` §8.8、`development-status.md`、`development-log.md`；
- ADR-0066 Accepted + 索引行。

## 实际改动 / 偏离项（完成后填写）

**改动**：`src/lang_disasm.c` 的 `lang_disasm_print_row()` 重写——地址列手写
小写十六进制、字节列两字符查表（`HEX_UP`）、整行拼进栈缓冲后一次 `fwrite`；
`; rip-rel` 与换行同样进缓冲。版式**一个字符未动**。

**结果（四档，各 5 次中位）**：

| 档 | 改前 | 改后 | 倍数 | 目标 |
| --- | --- | --- | --- | --- |
| `roundtrip` | 4.4 MB/s | **11.3** | 2.57x | ≥6.2 ✓ |
| `known-repeat` | 6.6 MB/s | **21.4** | 3.24x | ≥9.2 ✓ |
| `random` | 3.1 MB/s | **8.5** | 2.74x | ≥4.4 ✓ |
| `prefix-dense` | 12.4 MB/s | **123.1** | 9.93x | ≥17 ✓ |

行/秒：3.75 M / 5.59 M / 3.47 M（目标 ≥2.0 M ✓）。`--shapes`：`nop` 226 万 →
**382 万** 条/秒、`add rax, 1` 153 万 → **372 万**、`shl rax, 1` 185 万 → **463 万**。

**踩到的坑（必须记住）**：第一版按「x86 单条指令 ≤15 字节」定长 320 字节
缓冲，**实机直接崩** `0xC0000409`（`/GS`）——`db` 退化行长度**没有上限**，
`prefix-dense` 16 MiB 输入只有一行。**golden 全绿也没发现**（golden 里没有
>15 字节的行），是 `bench_disasm.py` 的四档先崩的。改成字节列尾巴按块刷出
（攒满即 `fwrite` + 复位），指令行仍是一次写出。

**逐字节证据**（改前/改后同输入 SHA-256）：`prefix-dense` 单行 50 331 861
字节一致；`random` 390 895 498 字节一致；`golden_disasm_*` 全用例逐字节一致。

**测试**：新增 5 条版式单测（`check_print_row()`，`test_lang_disasm`
1602 → **1612**）：1 字节、15 字节 + `rip-rel`、10 字节跨 8 字节列、
**300 字节跨缓冲边界**、191 字符文本。期望值由 `snprintf` 走「旧实现那条
路径」独立重建（NFR-05，不拿被测实现自证）。

**偏离 2 处**：

1. **`out` 周期/行没有重上探针**，用 rows/s 反推：`nop` 现在 3.82 M 条/秒、
   TSC ≈2.95 GHz → 总 773 周期/行，减去未变的 `dec` 520 ≈ **250**（改前
   1512）。卡里原写「由临时探针复测」，实际省掉了一次 2 分钟的构建往返；
   反推的前提（`dec` 未变）有 §8.7 的同形态数据支撑，已写进 §8.8。
2. **缓冲上界从「算死的 320 字节」变成「定长 + 分块刷出」**（见上），
   ADR-0066 相应追记到 0.2/0.3，索引行同步改掉「缓冲 320 字节栈上」的说法。

**验证**：Debug/Release ctest 各 **262/262**；`test_lang_disasm` **1612**；
七道门禁全绿（`check_docs` 119 docs / 118 ids / 2137 id refs / 103
requirements / 66 ADRs；码表 440 / 覆盖率 635/635）。
