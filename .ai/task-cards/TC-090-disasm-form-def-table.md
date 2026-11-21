---
card_id: TC-090
title: form→def 平坦表：替掉 def_of_form 的线性扫描
level: L1
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0004, ADR-0038, ADR-0053]
related_task: [TC-089, TC-088]
related_inv: [INV-04]
---

# TC-090 form→def 平坦表：替掉 `def_of_form` 的线性扫描

## 目标

TC-089 把 4 倍差距定位到 `def_of_form()`：单条缓存 + 从 `INSN_DEFS[0]`
顺序扫，且在候选边循环里**无条件**调用。本卡把这次扫描换成一次查表，
要求**零语义变化**、并把组扩展族形态的耗时打下来。

## 依据（TC-089 实测，1 MiB/类，Release）

| 形态 | 不同 def | 未命中 | 扫描步 | 循环内非渲染（周期/条） | 周期/步 |
| --- | --- | --- | --- | --- | --- |
| `mov rax, rbx` / `push rbp` / `48 05` | 1–3 | 0 | 0 | 87–143 | — |
| `inc rax`（`FF`） | 5 | 5 | 1268 | 1948 | 1.54 |
| `add rax, 1`（`83`） | 8 | 8 | 3038 | 4508 | 1.48 |
| `shl rax, {1,3}`（`C1`/`D1`） | 8 | 8 | 4986 | 7151–7224 | 1.43–1.45 |

`周期/扫描步` 在四个形态上稳定 1.43–1.54 → 那部分开销就是扫描本身。
`INSN_DEFS` 1204 条、按助记符字母序，所以桶内 def 越靠后越贵。

## 变更级别与理由

L1：`index_build()` 里多一张**派生**索引表（`INSN_DEFS`/`INSN_FORMS` 本身
不动），`def_of_form()` 改为查表。`insns.dat`、生成物、桶结构、边序、
裁决规则、诊断、CLI、Golden 全部不变。

**唯一的可观察量是耗时**；输出必须逐字节相同，否则本卡作废（说明查表与
扫描不等价，那时要回头查 `first_form`/`n_forms` 的覆盖关系）。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `src/lang_disasm.c` | `InsnIndex` 加 `int32_t *form_def`；`index_build()` 填充；`def_of_form()` 改查表，**保留扫描作为分配失败时的回退** |
   | `tools/bench_disasm.py` | 若需要，把 TC-089 的 9 条形态固化进 `--shapes` 以便复现 A/B |
   | `docs/design-disassembler.md` | §8.5 的修法行改为「已落地」并补实测 |
   | `docs/development-status.md` / `development-log.md` | 本批记录

2. **取向：为什么是平坦表而不是二分**

   `INSN_DEFS[i].first_form` 单调递增，二分能把 ~1000 步降到 ~11 步，改动
   更小。但桶内 8 条边每次都是**同一批 form**，二分省不掉分支预测失败；
   平坦表是一次 load（2462 × 4 B ≈ 10 KB，L1 边缘、L2 稳），且与既有的
   `head`/`edge_form`/`edge_next` 同属「派生索引」，概念上不多一层。
   用 `int32_t` 而不是 `int16_t`：与边上其它表同类型，省掉符号扩展，10 KB
   的代价可以接受。

3. **取向：保留线性扫描作为回退**

   `index_build()` 的既有写法是「分配失败就把指针置空、`built = true`，
   后续各函数见 NULL 各自降级」。`def_of_form()` 必须跟着这个约定：`form_def`
   为 NULL 时退回原来的扫描，**保证内存不足时只是慢，不是错**。这一点要
   写成注释，否则下一个人会以为回退是死代码删掉。

4. **被否决的方案**

   - **把 `def_of_form()` 推迟到 ext 检查之后**（TC-089 的 D3）：查表后单次
     成本已经接近 0，再省没有意义，反而让「哪个候选能命中」的代码路径更难读。
   - **按桶预存 def 指针**（每边直接存 `InsnDef *`）：边表会从 4 B 涨到 8 B，
     内存翻倍换不到可测收益，且 2462 个 form 已能覆盖所有边。
   - **改 `INSN_DEFS` 的顺序让热 def 靠前**：助记符顺序是生成物契约的一部分，
     动它牵出 Golden 与文档，收益还不如查表。

5. **兼容性与影响面**

   - 生成的表头、`insns.dat`、诊断码表、CLI、Golden 零变化。
   - `def_of_form()` 的调用点只有一处（候选边循环），改动面收敛。
   - 不新增运行时依赖；分配失败走回退，不引入新的失败模式。

6. **验证方式**

   - **语义**：`test_lang_disasm` 1602 项（含全量往返 `ok 2719 / bad 5`）、
     `test_lang_asm` 8588 项、golden 的 `disasm_*` 逐字节比对；
     Debug/Release 完整 ctest 262/262。
   - **性能**：`tests/unit_tests.py` 里的反汇编用例 + `bench_disasm` 四档
     前后对比；单形态用 TC-089 的 9 条做同形态 A/B。
   - **判据**：`shl rax, {1,3}` 与 `add rax, 1` 应接近 `mov rax, rbx`
     （差异只剩渲染与走桶）；若仍差 2 倍以上，说明还有第二个热点，本卡
     不追加改动，另立卡。

## 验收标准

- [x] `form_def` 表在 `index_build()` 里建好，分配失败回退扫描
- [x] `test_lang_disasm` 1602 / `test_lang_asm` 8588 / golden 全过
- [x] Debug + Release 完整 ctest 262/262
- [x] 四档 `bench_disasm` 前后数字 + 9 条单形态同形态 A/B
- [x] `design-disassembler.md` §8.5 补实测，status/log 同步
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动的三处**（`src/lang_disasm.c`）：

1. `InsnIndex` 加 `int32_t *form_def`；
2. `index_build()` 里分配并回填（整张置 `-1` → 按 `first_form`/`n_forms`
   连续段写 def 下标），分配失败清指针、与其余三张边表同一套降级；
3. `def_of_form()` 改查表，`form_def == NULL` 时退回原扫描。

`tools/bench_disasm.py` 的 `SHAPES` 加了 4 条（`shl rax, 3`、`shl rax, 1`、
`inc rax`、`add rax, 0x12345678`），把 TC-089 的临时脚本固化成正式探针。

**偏离 2 处**：

- **类型用 `int32_t` 不用 `int16_t`**（设计里写的是 `int16_t`）。理由：与
  `head`/`edge_form`/`edge_next` 同类型，省掉符号扩展；10 KB vs 5 KB 无关紧要。
- **不在 `def_of_form()` 里调 `index_build()`**。第一版加了这句「防御」，
  实测让 `known-repeat` 慢 1–3%（2.20s → 2.23–2.26s）：那是单 def 形态、
  每指令只查一次表，多一次调用就显形。删掉后回落到 +0.7%（噪声内）。
  代码里写了注释说明「唯一调用点在 `bucket_head()` 之后；若有调用点抢在
  建索引之前用，`form_def` 为 NULL 会自然退到扫描——慢，不会错」。

**收益**（2 MiB/类、3 次中位，同脚本 A/B）：`shl rax, 1` **6.10x**、
`shl rax, 3` **5.25x**、`nop` **3.72x**、`add rax, 1` **3.66x**、
`add rax, 0x12345678` 3.09x、`inc rax` 2.26x；单 def 的 7 条形 1.01–1.06x。
四档（5 次中位）：`roundtrip` 2.6→**4.7 MB/s（+81%）**、`random` 1.8→
**3.4（+89%）**、`prefix-dense` 12.5→13.1（+5%）、`known-repeat` 0
（对照组）。

**判据达成情况**：设计里的判据是「`shl rax, {1,3}` 与 `add rax, 1` 应接近
`mov rax, rbx`」——改后 152.8 / 185.1 / 153.2 万 vs 183.6 万，**同档**，
无需另立第二张卡。

**语义证据**：`test_lang_disasm` 1602 项（含全量往返）、`test_lang_asm` 8588 项、
golden `disasm_*` 逐字节、Debug/Release ctest 各 **262/262**（含
`fuzz_smoke` 的两条出口）。
