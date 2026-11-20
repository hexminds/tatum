---
card_id: TC-064
title: 反汇编器第二批之一：VEX（C4/C5）
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0053]
related_task: [P12]
related_inv: [INV-01]
---

# TC-064 反汇编器第二批之一：VEX（`C4`/`C5`）

> **L2**：只动 `src/lang_disasm.c` 与测试；不改 `insns.dat`、不改编码路径、
> 不动 Golden 期望字节。决策依据 `adr/0053-disassembler-shared-tables.md`
> D7，渲染契约见 `design-disassembler.md` §7.2。
>
> 第二批按前缀**再拆两半**：VEX（本卡）与 EVEX（另立卡）。拆的理由是
> EVEX 的成本不在前缀而在装饰符——`{k}{z}`、`{1toN}`、`{rn-sae}` 的渲染
> 位置与权限判定要逐条对齐汇编器的接受面，和 VEX 的「多一个 vvvv 操作数」
> 不是一类问题；混在一张卡里，判据失焦。

## 目标

`kind = 0`（VEX）全部可解：`C5` 两字节与 `C4` 三字节前缀、四种 `role`
（0/NDS/NDD/NDS3）、`store`（`/s`）、`L0`/`L1`/`L_AUTO`、`ib` 立即数，
文本必须能被 tatum 重新汇编出相同字节（往返判据，ADR-0053 D3）。

## 设计方案

1. **前缀解析**（`scan_prefixes` 之后）：`C5`/`C4` 不再是「未知操作码」，
   在 `lang_disasm_one` 的操作码阶段识别，解析出 `map`/`pp`/`w`/`l`/`vvvv`
   与扩展位，然后按 `(class=1, map, opc)` 取候选（索引里的 class 1 早就
   预留好了，`kind_class()` 已把 `kind=0` 归到 1）。
2. **候选校验**：`pp` 必须与实际一致；`w` 必须与 `W` 位一致（`f->w` 为
   0/1 的确定值，`L_AUTO` 只出现在 `l` 上）；`l` 为 0/1 时必须等于 `L` 位，
   `L_AUTO` 跳过。`map` 由前缀直接给出，不进目录校验。
3. **操作数定位**：按 §7.2 的表由 `role`/`store` 反推每个操作数取自哪里
   （`reg`/`rm`/`vvvv`），而不是固定「第一个是 reg、最后一个是 rm」。
4. **向量寄存器**：`reg`/`rm`/`vvvv` 一律按形式里该操作数的类型词定宽度
   （xmm 16 / ymm 32），VEX 只有 0–15 号（`R̄X̄B̄` 各一位），不做 zmm。
5. **`L_AUTO` 的宽度**：不校验 `L`，宽度由类型词给出；`vx` 一类「随 L」
   的类型词按 `L` 位取 16/32。

## 改动清单（白名单）

- `src/lang_disasm.c`（VEX 前缀解析 + `role` 定位 + `render_kind0`）
- `tests/unit/test_lang_disasm.c`（VEX 用例）
- `tests/unit_tests_disasm.py`（golden 往返会自动覆盖，无需改）
- 文档：`design-disassembler.md`（§7.2 已补）、`plan/roadmap`、
  `development-status`、`development-log`、`test-cases.md`（若新增用例说明）

## 测试计划

| 类别 | 用例 |
| --- | --- |
| 前缀 | `C5` 两字节（map=1、无 X/B）、`C4` 三字节（map=2/3） |
| `pp` | `NP`/`66`/`F3`/`F2` 四档各一例（`vaddps` / `vaddpd` 类） |
| `role` | NDS（`vaddps xmm1, xmm2, xmm3`）、NDS3（第三源进 `vvvv`）、NDD（目的进 `vvvv`） |
| 宽度 | `L0`（xmm）、`L1`（ymm）、`L_AUTO`（随操作数） |
| 内存 | rm 为内存时的四种寻址、`{1toN}` **不**出现（`bcst` 只属 EVEX） |
| 立即数 | `0F 3A` 的 `+ib`（`vcmpps`/`vshufps` 类） |
| `andn`/`bextr` 类 | GPR 操作数的 VEX 形式（`vvvv` 是 GPR） |
| 退化 | `C4`/`C5` 后字节不足、`pp` 无匹配 → `db` |

## 验收

- [x] `C5`/`C4` 两种前缀都能解，`len` 与 `dump` 一致
- [x] 四种 `role` 与 `store` 的操作数位置正确
- [x] 往返：`test_lang_asm` 里全部 VEX 用例（`asm_ok` 源码逐条）字节一致
- [x] VEX 未覆盖到的字节仍按 `db` 退化，不静默跳过
- [x] EVEX（`62`）仍按 `db` 处理，留给下一张卡
- [x] 五道文档门禁全绿；Debug/Release 全量 ctest 全绿
- [x] `tatum` 既有产物字节零变化

## 验收结果

| 项 | 结果 |
| --- | --- |
| `C5`/`C4` 两种前缀 | `test_lang_disasm` 的 `C5 E8 58 CB`（map1/L0）、`C5 EC`（L1）、`C4 E2 69 00 CB`（map2）、`C4 E3 6D 06 CB 01`（map3+ib）全部解出，`len` 与 `dump` 的字节列一致 |
| `pp` 四档 | `NP`/`66`/`F3`/`F2` → `vaddps`/`vaddpd`/`vaddss`/`vaddsd` 逐条匹配 |
| `role` 四种 | NDS（`vaddps`）、NDD（`vpsllw xmm1, xmm2, 3`）、NDS3（`bextr eax, ecx, edx`）、0（`vmovdqa ymm0, ymm1`）位置全对 |
| `store`（`/s`） | `C5 FA 11 08` → `vmovss dword [rax], xmm1` |
| `L0`/`L1`/`L_AUTO` | `vaddps xmm1` 与 `vaddps ymm1` 同 opcode 只靠 `L` 区分，均正确；`L_AUTO` 形式不校验 `L` |
| 扩展位 | `C5 68 58 C3` → `vaddps xmm8, …`；`C4 C1 28 58 CB` → `… xmm10, xmm11`（`R̄X̄B̄` 取反解码） |
| `W` 位 | `C4 E3 FD 00 CA 03` → `vpermq`（W1）与 `C5 FC 77` → `vzeroall`（W1）正确；W 位对不上的编码退化成 `db` |
| `16`/`32` 位的 `C5` | `C5 00` 在 16 位解成 `lds ax, word [bx+si]`、在 32 位解成 `lds eax, dword [eax]`，不进 VEX 路径 |
| GPR 操作数 | `C4 E2 70 F2 C2` → `andn eax, ecx, edx`（`vvvv` 是 GPR） |
| 无操作数 | `C5 F8 77` → `vzeroupper` |
| 往返（单测） | `test_lang_disasm` **737 checks passed**（TC-063 收口时 522；本卡新增 28 条 VEX/退化用例与 2 段整段往返） |
| 往返（golden） | `unit_tests_disasm` 10/10；`golden_statements_roundtrip` 的 `KNOWN_NON_ROUNDTRIP` 仍为空，VEX 语句从「解不出」直接变成「通过」 |
| 往返（全量扫描） | `temp/rt_asm.py` 扫 `test_lang_asm` 的 3116 条源码：`stmt ok=1494 bad=1248 skip(data)=64 asm_fail=3`；TC-063 收口时 `ok=959`，本卡 +535 条。非 EVEX 的残余失败只剩两条已知非缺陷（带标签的 `db 0, 0, 0`、`cmp rax, .k` 的符号立即数全宽编码） |
| EVEX | `62 F1 7C 48 58 C1` 仍输出 `db 0x62` + 后续按线性扫描继续，未静默跳过 |
| CTest | Debug **245/245**、Release **245/245** |
| 既有产物 | 245 例全绿即字节零变化（golden 期望字节未动一行） |

## 偏离项

1. **多加了一条原计划没有的 `W` 校验**（`render_kind0` 里 `f->w != rex_w`）。
   计划只写了「`pp` 与 `L` 校验」，实测发现漏掉 `W` 会把 `vpermq`（仅 W1）
   认成 W0 的编码、把 `vpshufb`（仅 W0）认成 W1 的编码，两向都错。补上后
   全量扫描的 `ok` 从 1355 抬到 1494——多出来的是原本被错认形式「抢占」、
   重编后字节不符的语句。代价见偏离项 2。
2. **`WIG` 指令带 `W1` 会退化成 `db`**。tatum 自己按 `f->w` 发 `W`，产不出
   这种字节；别的汇编器发出来时这里认不出。写进 `design-disassembler.md` §8，
   不影响往返判据。
3. **`C5`/`C4` 在 16/32 位模式下是 `LDS`/`LES`**，计划没提，实现时必须先判
   （16 位恒 `LDS`；32 位看次字节高两位是否为 `11`），否则 16 位用例全部解错。
4. **`tests/unit_tests_disasm.py` 一行没改**。原计划写「golden 往返自动覆盖」，
   实际是「自动受益」：VEX 语句原先直接落进 `db` 也算往返成功（`db` 能编回
   原字节），所以用例不会红；真正证明 VEX 落地的是全量扫描的 `ok` 增量与
   `test_lang_disasm` 的解码文本断言。
5. **`vpblendd` 一类 tatum 未收录的助记符不在本卡范围**。汇编器本身就拒收
   （`unsupported instruction`），没有可对拍的基线，反汇编器只按表工作，表里
   没有就无从解码——不构成本卡判据缺口。
6. **`test_lang_disasm.c` 的 `DEC_CASES` 多了 6 条计划外的用例**：`W` 两向
   错配（`C4 E3 7D 00 CA 03`、`C4 E2 E9 00 CB`）、`C5 FC 77`（`vzeroall`）、
   `C5 FE 6F 48 20`（`vmovdqu` 内存）、`C5 E8 58 8C 8B 34 12 00 00`（SIB +
   disp32）、`62`（EVEX 退化）。

