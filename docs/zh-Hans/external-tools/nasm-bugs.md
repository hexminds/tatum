---
title: NASM 外部工具缺陷台账
doc_id: NASM-BUGS
version: 1.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# NASM 外部工具缺陷台账（NASM Bug Log）

> 本文件只记录 NASM 等外部工具自身的缺陷（非本仓代码缺陷）。
> 编号沿用 `.ai/bug-log.md` 的项目级 BUG-NNN 序列，
> 保证历史引用不变；编号一经分配永不改号、永不复用。
>
> 条目格式与 `.ai/bug-log.md` 相同：
> 现象 / 触发条件 / 根因 / 修复 / 验证 / 教训。本文件 append-only。

## BUG-015 NASM 3.02 的两个编码缺陷：`smsw` 漏发 `0x66`、描述符族 64 位形式丢 `REX.W`

- **日期**：2026-11-18T07:10:30+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，
  `nasm -v` 报 `NASM version 3.02 compiled on Jun 28 2026`）
  ——**不是本仓代码缺陷**。登记它的理由是：对拍基线自身不可靠，会让后续判定站错边。
- **现象**（除标注外均为 `bits 64`）：
  1. `smsw ax` 编出 `0F 01 E0`。该串在 64 位下是 `smsw eax`（iced 解码可证），
     即源码写 16 位、产物换成 32 位目的；`smsw ax`/`smsw eax`/`smsw rax`
     三条**编出完全相同的三个字节**。
     同一缺陷在 `bits 32` 下同样存在（`smsw ax` → `0F 01 E0`，即 `smsw eax`）。
  2. `sldt rax` 编出 `0F 00 C0`（无 `REX.W`），
     iced 解码为 `sldt eax`；
     `smsw rax` 同理编出 `0F 01 E0`（`smsw eax`）。两条都是**静默降级**，不是报错。
  3. 同族的 16 位形式反而是对的：`sldt ax` = `66 0F 00 C0`、
     `str ax` = `66 0F 00 C8`（16/32/64 三种位宽都对）
     ——说明缺陷是**局部**的，不是「整族都不发 `66`」。
  4. 内存形式也正确：`smsw word [rax]` 与 `smsw [rax]` 都是 `0F 01 20`（SDM：
     SMSW 的 m16 与操作数大小无关，永远不编 32/64 位宽度）。
  5. 以上全部**无告警**，`-w+all` 也 exit 0；而 `lmsw rax`、
     `smsw dword [rax]` 会报 error（`invalid combination of opcode and
     operands` / `invalid operand sizes for instruction`），可见校验只在
     部分路径上。
- **触发条件 / 复现**：
  ```
  printf 'bits 64\nsmsw ax\nsmsw eax\nsmsw rax\nsldt rax\n' > n.asm
  nasm -w+all -f bin -o n.bin n.asm && od -An -tx1 -v n.bin
  # 0f 01 e0 0f 01 e0 0f 01 e0 0f 00 c0
  ```
  逐条对照（`bits 64`；NASM 与 tatum 均本机实测，
  字节由 iced-x86 1.22.0 按 64 位解码判定）：

  | 源码 | NASM 3.02 | iced 解码 | tatum | 判定 |
  | --- | --- | --- | --- | --- |
  | `sldt ax` | `66 0F 00 C0` | `sldt ax` | 同 | 一致 |
  | `smsw ax` | `0F 01 E0` | `smsw eax` | `66 0F 01 E0`（`smsw ax`） | NASM 错 |
  | `smsw eax` | `0F 01 E0` | `smsw eax` | 同 | 一致 |
  | `sldt rax` | `0F 00 C0` | `sldt eax` | `48 0F 00 C0`（`sldt rax`） | NASM 错 |
  | `smsw rax` | `0F 01 E0` | `smsw eax` | `48 0F 01 E0`（`smsw rax`） | NASM 错 |
  | `smsw word [rax]` | `0F 01 20` | `smsw word [rax]` | 同 | 一致 |
  | `lldt rax` | `0F 00 D0` | `lldt ax` | 报错 | 口径差异（见下） |
- **根因**：第三方实现，未读 NASM 源码定位。从字节看，`0F 01 /4`（`smsw`）
  与 `0F 00`（`sldt`/`str`）的编码路径都没有按「操作数宽度 ≠ 模式默认宽度」
  发 `0x66`，也没有为 64 位目的置 `REX.W`；
  而 `sldt`/`str` 的 16 位形式有 `66`，说明两条路径的实现不一致。历史线索：
  NASM 邮件列表 2003 年已有「`SMSW eax` 与 `SMSW ax` 编码是否相同」
  的争论，结论是靠 `0x66` 区分——与当前行为对照，可见这是长期漏检而非新回归。
- **修复**：**不修**（第三方工具，本仓无权也无必要）。
  处置方式是把 S-02 钉死在「仅作对拍，不作标准」：
  - 本项目按 SDM + iced-x86 判定实现。
    ADR-0011 决策 3 已把 `smsw ax` 发 `66`、
    `smsw rax` 保留 `REX.W` 写成**刻意偏离**，
    记入 `docs/syntax-v0.1.md` §9.7（TC-008 已 Done）；本轮补记 `sldt rax` 也属同一条偏离。
  - `docs/reference/sources.md` 的 S-02 行与 §3「关键结论摘录」
    各加一条指针，避免后来者再按 NASM 行为「修正」tatum。
- **附带观察（不判缺陷，只记口径差异）**：`lldt rax`/`ltr rax`/`verr rax`/`verw rax`
  NASM 全部接受，并编成 r/m16 形式（`lldt rax` = `0F 00 D0`，
  iced 解码 `lldt ax`）。SDM 里这四条没有 r/m64 形式，
  tatum 选择报 `'lldt' requires a 16-bit register`。
  这是**严格性差异**，不是缺陷；不要因为「NASM 能编」就去放宽。
- **验证**：NASM 3.02（本机 `~/AppData/Local/Programs/NASM`）在
  `bits 16`/`bits 32`/`bits 64` 三种位宽下逐条实测；字节差一律用
  iced-x86 1.22.0 按对应位宽解码判责；tatum 侧字节取自
  `temp/build-v2/bin/Debug/tatum.exe --frontend lang`（TC-008 收口后，
  `b85f771`）。复现脚本留在 `temp/nasmbug/`（gitignored）。
- **教训**：
  1. **对拍出现字节差，先判责再动代码**。
     判责手段是「按对应位宽解码回读 + SDM 编码表」，
     不是「哪边看着合理就信哪边」。本轮 NASM 是错的一方——照它的字节改，
     等于把「写 16 位实际写 32 位」抄进本仓。
  2. NASM 的缺陷是**局部**的（`sldt`/`str` 的 16 位形式对、
     内存形式全对），不能因一处不可信就否定整批对拍；
     正确做法是给每个差异标「谁错、依据什么」，
     写进偏离清单，而不是笼统地说「NASM 不可靠」。
  3. 验收判据里不能出现「与 NASM 一致」这种措辞，
     只能是「与 SDM 一致、且解码回读能还原源码写法」。
     S-02 的可信度写的是「高（仅作对拍，不作标准）」，本条就是那句话的具体兑现。

## BUG-033 NASM 3.02 的两处地址尺寸缺陷：16 位 `movdir64b` 编错基址、32 位 `enqcmd` 被拒

- **日期**：2026-11-30T12:11:18+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，
  `nasm -v` 报 `NASM version 3.02 compiled on Jun 28 2026`）
  ——**不是本仓代码缺陷**。登记理由同 BUG-015：对拍基线自身不可靠，会让后续判责站错边。
- **现象**：
  1. `bits 16` 的 `movdir64b eax, [bx]`，
     NASM 编出 `67 66 0F 38 F8 07`（exit 0、无告警）。
     `67` 把地址尺寸切到 32 位后，ModRM `07` 按 32 位寻址解码为
     `[edi]`（iced-x86 1.22.0 回读即 `movdir64b eax,[edi]`），
     与源码的 `[bx]` 不符。同模式 `movdir64b ax, [bx]`
     反而正确（`66 0F 38 F8 07`），
     可见缺陷只在「目的 r32 + 源为 16 位地址」这一配对，NASM 既未报错也未做一致性校验。
  2. `bits 32` 的 `enqcmd eax, [ebx]` 与 `enqcmds eax, [ebx]`，NASM
     直接报 `error: invalid 16-bit effective address`（exit 1）并拒绝；
     同模式 `enqcmd ax, [bx]` 正常（`67 F2 0F 38 F8 07`）。SDM 的
     ENQCMD 条目写明寄存器宽度由地址尺寸决定（CS.D=1 时 32 位），
     iced-x86 1.22.0 在 32 位模式下也把 `F2 0F 38 F8 03` 解成
     `enqcmd eax,[ebx]`——即该形式应被接受。
  3. 两处的共同点是「把地址尺寸与操作数宽度当成了一件事」：
     一处按目的寄存器发了 `0x67` 却没核对基址，
     一处把合法的 r32 写法误判成 16 位有效地址。
- **触发条件 / 复现**：
  ```
  printf 'bits 16\nmovdir64b eax, [bx]\n' > a.asm
  nasm -f bin -o a.bin a.asm && od -An -tx1 -v a.bin
  # 67 66 0f 38 f8 07    ← 67 后按 32 位寻址，实际是 [edi]

  printf 'bits 32\nenqcmd eax, [ebx]\n' > b.asm
  nasm -f bin -o b.bin b.asm
  # error: invalid 16-bit effective address
  ```
  逐条对照（本机实测；字节差按对应位宽用 iced-x86 1.22.0 回读判责）：

  | 源码 | NASM 3.02 | iced 回读 | tatum | 判定 |
  | --- | --- | --- | --- | --- |
  | `bits 16` `movdir64b eax, [bx]` | `67 66 0F 38 F8 07` | `[edi]` | 报 `AS258` | NASM 错 |
  | `bits 16` `movdir64b ax, [bx]` | `66 0F 38 F8 07` | `[bx]` | 同 | 一致 |
  | `bits 32` `enqcmd eax, [ebx]` | 报错拒绝 | `enqcmd eax,[ebx]`（32 位解码） | `66 0F 38 F8 03` | NASM 错（误拒） |
  | `bits 32` `enqcmd ax, [bx]` | `67 F2 0F 38 F8 07` | 16 位寻址 `[bx]` | 同 | 一致 |
- **根因**：第三方实现，未读 NASM 源码定位。从行为看，
  第 1 处按目的寄存器（r32）选了地址尺寸并发出 `0x67`，
  但内存操作数仍按源码里的 16 位基址求值，没有「同一指令内地址尺寸必须一致」
  的校验；第 2 处在 32 位模式下对 r32 形式误用了 16 位有效地址路径，
  导致本应合法的 `enqcmd r32, m512` 被拒。
- **修复**：**不修**（第三方工具）。
  处置方式是把两处钉进「仅作对拍，不作标准」：
  - 本项目按 SDM + iced-x86 判定。TC-174 / ADR-0126 对
    `movdir64b eax, [bx]` 报 `AS258`（目的寄存器选择的 32
    位地址尺寸与内存的 16 位地址不一致），不产出 `[edi]`；
    `bits 32` 的 `enqcmd eax, [ebx]` 正常编出 `66 0F 38 F8 03`。
  - `nasm_syntax_matrix` 只收 NASM 确实正确的 19 条组合；
    上述两处写法不入 `same` 判据，
    细节由 `test_lang_asm` 的负例与反汇编往返用例锁定。
  - `docs/reference/sources.md` S-02 行与 §3 结论表补指针。
- **验证**：NASM 3.02（本机 `~/AppData/Local/Programs/NASM`）在
  `bits 16`/`bits 32`/`bits 64` 下逐条实测；字节差用 iced-x86 1.22.0
  按对应位宽解码判责。tatum 侧：`test_lang_asm` 9258→**9327**、
  `test_lang_disasm` 1789→**1969**，`nasm_syntax_matrix` 306→**325**
  （19 条全 `same`），`nasm_diff` 306 / `iced_check` 276 零 mismatch。
- **教训**：
  1. **地址尺寸、操作数宽度、`0x67` 是三个要一起校验的量**。
     只看目的寄存器（第 1 处）或只看源码字面宽度（第 2 处）
     都会把不一致悄悄放过去；正确做法是像 `AS258` 那样，
     在发射前把每个内存操作数的 `mem_addr_bits()` 与指令级 `ia` 对齐。
  2. 对拍矩阵只收「NASM 确实正确」的组合；
     已知 NASM 缺陷的写法单列为负例，并在条目里写清「谁错、
     依据什么」，不能为了全绿而放宽本仓的校验。

## BUG-038 NASM 3.02 漏登记 vcvt{s,d}2usi 与 vcvtt{s,d}2usi 的 {er}/{sae} 装饰符
- **日期**：2026-11-30T17:10:00+08:00
- **类别**：第三方工具（NASM 3.02 的装饰符表）——不是本项目缺陷，但会让对拍矩阵无法覆盖装饰符写法。
- **现象**：`vcvtsd2usi rax, xmm0, {rn-sae}` 与 `vcvttsd2usi eax, xmm0, {sae}` 在 NASM 3.02 下分别报
  `error: {{rn-sae}} is not an expected decorator` 与 `error: {{sae}} is not an expected decorator`；
  同一助记符不带装饰符的写法可以正常汇编。
- **触发条件**：用 NASM 3.02 汇编 AVX-512 无符号转换的嵌入式舍入/SAE 形式（`vcvt*2usi` / `vcvtt*2usi` 共 8 个助记符）。
- **根因**：NASM 的装饰符表未给这 8 个助记符登记 ER/SAE；
  同族有符号的 `vcvtss2si`/`vcvtsd2si` 可以带装饰符。
  第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。判责以 SDM + iced-x86 为准：把 EVEX P2 的 `b` 位置 1 后，
  iced-x86 1.22 对操作码 `79` 解码出 `{rne-sae}`、对 `78` 解码出 `{sae}`；NASM 生成的裸字节本身与 tatum 一致。
  `nasm_syntax_matrix` 只收无装饰符写法；装饰符字节由 `test_lang_asm` 单测钉住（`62 F1 FF 18 79 C0`、
  `62 F1 7F 18 78 C0` 等），`docs/reference/sources.md` 的 NASM 条目补指针。
- **验证**：NASM 3.02 逐条实测（本机 `~/AppData/Local/Programs/NASM`）；iced-x86 1.22.0 回读；
  tatum 侧 `test_lang_asm` 9652 checks、`test_lang_disasm` 2513 checks、`nasm_syntax_matrix` 439 条
  （417 条逐字节相同、与 EXPECT 不符 0）。
- **教训**：
  1. 装饰符合法性以 SDM / iced-x86 为准，NASM 的装饰符表不是规格。
  2. 第三方工具拒绝某个写法时先分清是「语法层漏登记」还是「字节层不一致」；本例字节一致，只是装饰符解析拒绝。
  3. 矩阵判据只收双方都能编的写法，装饰符形态用单测兜住，不能为了让用例变绿而放弃覆盖。

## BUG-040 NASM 3.02 对 AVX512-FP16 标量与 16 位广播误用 4 字节 disp8 刻度
- **日期**：2026-11-30T21:40:00+08:00
- **类别**：第三方工具（NASM 3.02 的 EVEX 元组表）
  ——不是本项目缺陷，但会让 FP16 的对拍矩阵在非零位移上出现字节差。
- **现象**：`vaddph zmm1, zmm2, word [rax+2]{1to32}` 在 NASM 3.02 下编成
  `62 F5 6C 58 58 88 02 00 00 00`（disp32），`word [rax+4]{1to32}` 编成
  `62 F5 6C 58 58 48 01`；`vmaxsh xmm1, xmm2, word [rax+2]` 同样退成 disp32，
  `[rax+4]` 则是 disp8=01。按 SDM 的 Tuple1 Scalar / 16 位广播（N=2），
  `+2` 应为 disp8=01、`+4` 应为 disp8=02。
- **触发条件**：NASM 3.02 汇编 AVX512-FP16 的 `vmaxsh`/`vminsh`/`vsqrtsh` 标量形式，
  以及全部 `*ph` 的 `m16bcst` 广播形式，且位移非零。
- **根因**：NASM 的 EVEX 元组表把这几个形式按 4 字节元素压缩（等价于 T4），
  SDM/iced-x86 是 2 字节（T2）。
  同族的 `vaddsh`/`vsubsh`/`vmulsh`/`vdivsh` 在 NASM 下刻度正确（+2→01、
  +4→02），说明是表项局部错误而非全局规则。第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。tatum 按 SDM 用 `.T2` 编码：`+2`→`48 01`、
  `+4`→`48 02`；iced-x86 1.22 对 tatum 产出的两种字节都解码出正确地址（`word [rax+2]`
  / `word [rax+4]`，广播为 `word bcst`）。
  矩阵对两条非零位移用例显式登记 `diff:`（`avx10-vaddph-bcst-disp2`、
  `avx10-vmaxsh-disp4`），NASM 修好后标签会失败并提示更新；其余 FP16 用例避开非零位移或用寄存器形式。
- **验证**：NASM 3.02 逐条实测（本机 `~/AppData/Local/Programs/NASM`，
  bits 64）；iced-x86 1.22.0 回读 tatum 字节；`nasm_syntax_matrix` 471 条
  （447 条逐字节相同、2 条登记 diff、与 EXPECT 不符 0）。
- **教训**：
  1. 元组刻度不能只看「一侧能编」；元素宽度必须回到 SDM 的 tuple 类型。
  2. 同一族内出现「有的助记符对、有的错」时，优先怀疑对拍工具的局部表项，
     再用第二条基线（iced-x86）判责，而不是改自己的实现去迁就。
  3. 已知字节差要显式登记 `diff:` 并写明「谁对、为什么」，不能沉在细节里。

## BUG-041 NASM 3.02 的 AVX512-FP16 转换表缺口（128 位广播 / 无符号 ER）
- **日期**：2026-11-30T23:10:00+08:00
- **类别**：第三方工具（NASM 3.02 的 AVX512-FP16 转换指令表）
  ——不是本项目缺陷，但会让 FP16 转换的对拍矩阵出现「NASM 拒绝、tatum 接受」的单侧用例。
- **现象**：以下 10 个形式 NASM 3.02 报错，SDM 与 iced-x86 1.22 都支持：
  1. `vcvtph2pd xmm0, word [rax]{1to2}`
  2. `vcvtph2qq xmm0, word [rax]{1to2}`
  3. `vcvtph2uqq xmm0, word [rax]{1to2}`
  4. `vcvttph2qq xmm0, word [rax]{1to2}`
  5. `vcvttph2uqq xmm0, word [rax]{1to2}`
  6. `vcvtuqq2ph xmm0, qword [rax]{1to2}`
  7. `vcvtuqq2ph xmm0, qword [rax]{1to4}`
  8. `vcvtuqq2ph xmm0, qword [rax]{1to8}`
  9. `vcvtudq2ph ymm0, zmm1, {rn-sae}`
  10. `vcvtuqq2ph xmm0, zmm1, {rn-sae}`
- **触发条件**：NASM 3.02 汇编上述 128 位 `m16bcst` 广播（前 5 条）、
  `vcvtuqq2ph` 的全部广播宽度（6–8）、
  以及两条无符号转换的 512 位 ER（9–10）。普通寄存器形式、其余宽度与其余助记符均正常。
- **根因**：NASM 3.02 的 FP16 转换表对 128 位广播与无符号变体的 `{er}` 登记不完整；
  同族的有符号版本（如 `vcvtqq2ph`）
  在相同写法下正常。第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。tatum 按 SDM/iced 编出：
  - 前 5 条 128 位广播 `62 F5 7D 18 xx 00`（`5A/7B/79/7A/78`），
  - `vcvtuqq2ph` 三档广播 `62 F5 FF 18/38/58 7A 00`，
  - 两条 ER `62 F5 7F 18 7A C1` 与 `62 F5 FF 18 7A C1`。
    矩阵把这 10 条排除在 `same` 判据之外（按 BUG-038 先例，
    注释写明由单测按 iced 字节覆盖）；单测的表驱动用例逐条断言上述字节。
- **验证**：NASM 3.02 逐条实测；iced-x86 1.22 编码器给出期望字节；
  `nasm_syntax_matrix --filter avx10-vcvt` 85 条逐字节相同、
  0 条不符；全量矩阵 652 条 0 条不符；`test_lang_asm` 10284 条通过、
  `test_lang_disasm` 4013 条通过。
- **教训**：
  1. 同一族里「有符号全过、无符号个别拒」时，
     先按 iced/SDM 判责，不要为了矩阵全绿删掉合法形式。
  2. 128 位广播是 NASM FP16 转换表的薄弱区，
     后续补转换族时要先探 L0 广播，而不是只测 L2。
  3. NASM 的缺陷用例不应登记为 `gap:`（那是 tatum 缺口），
     应排除出 `same` 并保留单测字节断言。

## BUG-042 NASM 3.02 对 AVX10.2 的 16 位标量/广播同样误用 4 字节 disp8 刻度
- **日期**：2026-11-30T23:55:00+08:00
- **类别**：第三方工具（NASM 3.02 的 AVX10.2 表）
  ——BUG-040 的同源缺陷，不是本项目缺陷。
- **现象**：下列写法 NASM 3.02 编出的 disp8 比
  SDM 元组规则大 1 位（按 4 字节元素压缩），或直接退回 disp32：
  1. `vaddbf16 zmm0, zmm1, [rax+0x08]{1to32}` → `62 F5 75 58 58 40 02`
     （SDM 应为 `... 40 04`，`T2`）
  2. `vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}` → `62 F5 75 58 58 40 10`
     （SDM 应为 `... 40 20`）
  3. `vaddbf16 xmm0, xmm1, [rax+0x40]{1to8}` → `62 F5 75 18 58 40 10`
     （SDM 应为 `... 40 20`）
  4. `vcomisbf16 xmm0, [rax+0x02]` → `62 F5 7D 08 2F 80 02 00 00 00`
     （`T2` 下 0x02 可压成 disp8=01；NASM 按 4 字节刻度判定不可压）
  5. `vminmaxsh`/`vminmaxph`/`vcomxsh` 的 `m16` 与 `m16bcst` 同样受影响。
- **触发条件**：AVX10.2 中元素宽度为 16 位的标量内存操作数与 `m16bcst` 广播；
  寄存器形式与 32/64 位元素不受影响。
- **根因**：与 BUG-040 相同——NASM 在 disp8 压缩时对
  `b16`/`m16` 取了 4 字节元组刻度。NASM 手册的 AVX10.2 操作数模板本身写的是 `b16`，
  说明其意图仍是 16 位广播，压缩表项与操作数表不一致。
- **处置**：不改 NASM。tatum 数据行对 `m16bcst` 与 `m16` 一律写 `.T2`（ADR-0138 D2），
  即 `disp8 = 位移/2`；矩阵对 16 位广播/标量只用零位移，
  避免把 NASM 的刻度错误混进 `same` 判据；单测显式断言 tatum 的 `T2`
  字节（`vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}`=`... 40 20`、
  `vcomisbf16 xmm0, [rax+0x02]`=`... 40 01`）。
- **验证**：NASM 3.02 逐条实测；`iced-x86` 1.22 对 AVX10.2 全部字节为 `(bad)`，
  判责依据是 SDM 的 Tuple1 Scalar（16 位元素 N=2）
  与 BUG-040 的既有结论，不是「NASM 能编就对」。
  `test_lang_asm` 11006 条通过；`test_lang_disasm` 4854 条通过；
  全量矩阵 774 条中 750 条逐字节相同、0 条与 EXPECT 不符。
- **教训**：
  1. 第三方工具的同一缺陷会在新指令族复现；
     补新族时要先探 16 位标量/广播的 disp8，而不是假定只有 FP16 中招。
  2. 没有第二基线（iced 不识别 AVX10.2）时，
     判责要回到 SDM 的元组类型，并引用同源 BUG，不能拿 NASM 字节当标准。
  3. 单测可以断言 SDM 字节，矩阵则应避开未定的非零位移，二者分工要写清。

## BUG-044 NASM 3.02 的 Key Locker 门控与操作数宽度校验有误

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，
  `nasm -v` 报 `NASM version 3.02 compiled on Jun 28 2026`）
  ——**不是本仓代码缺陷**。登记理由同 BUG-015：对拍基线自身不可靠，会让后续判定站错边。
- **现象**（均为 `bits 64`，`-f bin` 实测）：
  1. **不校验显式宽度前缀**。`aesenc128kl xmm0, oword [rax]`、
     `aesenc128kl xmm0, dword [rax]` 与不写宽度前缀的 `[rax]`
     编出同一串 `F3 0F 38 DC 00`；`aesencwide128kl oword [rax]`
     与 `aesencwide128kl qword [rax]` 同样都编成 `F3 0F 38 D8 00`。
     该操作数是 384 位的 Key Locker 句柄（SDM 记作 `m384`），
     `dword`/`qword`/`oword` 都不是合法宽度，NASM 只是静默忽略。
  2. **CPU 层级错误**。`cpu nehalem` 下 `encodekey128 eax, ebx`
     报 `no instruction for this cpu level`，
     但 `cpu ivybridge` 下同样源码被接受、编出 `F3 0F 38 FA C3`。
     Key Locker 是 Tiger Lake 才引入的扩展（`CPUID.07H:ECX[23]`），Ivy Bridge 不可能支持。
- **判责依据**：SDM Vol.2A 的 `AESENC128KL`/`AESENCWIDE128KL` 条目把操作数明确写成 `m384`，
  CPUID 列是 `AESKLE`（`CPUID.19H:EBX[0]`）、
  `WIDE_KL`（`CPUID.19H:EBX[2]`），且 `ENCODEKEY*` 的 `#UD` 条件包含 `KL` 位。
  宽度与能力两处都与 NASM 的行为不符，不是本仓实现有问题。
- **本仓口径**（ADR-0158）：
  1. 类型词 `m384` 的 `mem_w=48`，显式宽度不等于 48 报
     `AS235`（`aesenc128kl xmm0, qword [rax]` → `48-byte memory operand`）。
  2. 能力按 SDM 分级：`loadiwkey` 用 `kl`，`encodekey*`/`aes*kl` 用 `kl+aeskle`，
     四个 `wide` 形式再加 `widekl`；
     型号只挂 `tigerlake`/`alderlake`/`raptorlake`。**不跟随 NASM 的 cpu 层级。**
- **验证**：NASM 3.02 逐条实测（上列字节与报错原文）；
  `test_lang_asm` 12350 条、矩阵 1166 条（1142 条逐字节相同、不符 0）均通过。
- **教训**：
  1. 「NASM 接受了」不等于「写法合法」：
     新族的显式宽度与 CPU 层级都要单独对照 SDM，不能把 NASM 的宽容当标准。
  2. 同一次取证里对 NASM 的质疑必须逐条复核。AMX 批次初稿曾把 `tileloadd tmm0, [rsp+rbx]`
     的 `C4 E2 7B 4B 04 1C` 误判为「缺 disp32」，
     复核 SIB 表 2-2 与 iced-x86（同一串解为 `tileloadd tmm0,[rsp+rbx]`、
     长度 6）后确认 **NASM 正确**：带 SIB 时 base=100 就是 RSP，
     无基址的特例是 base=101。该误判已在 ADR-0159 §2 与 §4 撤回，未作为缺陷登记。
  3. 判责顺序固定为「SDM 原文 → 第二种解码器 → 实测字节」，
     三者不一致时先怀疑自己的读法。

## BUG-045 NASM 3.02 的 AMX-FP8/AMX-TF32/AMX-TRANSPOSE 缺少 LONG/PROT 元数据

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，
  `nasm -v` 报 `NASM version 3.02 compiled on Jun 28 2026`）——**不是本仓代码缺陷**。
- **现象**（`-f bin` 实测）：`bits 16` 与 `bits 32` 下，
  下列 AMX 指令被接受，且编出的字节与 `bits 64` 完全相同：
  1. `tmmultf32ps tmm0, tmm1, tmm2` → `C4 E2 69 48 C1`；
  2. `tdpbf8ps tmm0, tmm1, tmm2` → `C4 E5 68 FD C1`；
  3. `ttransposed tmm0, tmm1` → `C4 E2 7A 5F C1`。
     同族的 `tcmmimfp16ps`/`tcmmrlfp16ps`、`tdpfp16ps`、
     `tdpbf16ps`、`tileloaddrs` 在 `bits 16`/`bits 32`
     下均被正确拒绝（`instruction not supported in ... mode`）。
- **判责依据**：SDM Vol.2A 的 AMX 章节规定这些指令只在 64
  位模式合法（`tmm` 寄存器只存在于 64 位模式）；
  NASM 手册 F.1.102 中 `TCMMIMFP16PS`/`TCMMRLFP16PS` 带 `LONG,PROT,X86_64`，
  而 `TMMULTF32PS`、`TDPBF8PS`、
  `TTRANSPOSED` 缺少 `LONG`/`PROT`，NASM 只是忠实执行了自己不完整的元数据。
- **本仓口径**（ADR-0159、ADR-0160）：AMX 全部形式带 `B64`，
  `bits 16`/`bits 32` 一律拒绝；不跟随 NASM 的接受范围。
- **验证**：NASM 3.02 逐条实测（上列字节与报错原文）；
  `ndisasm -b 64` 对 `bits 64` 字节原样解回。
- **教训**：
  1. NASM 的 `LONG` 元数据在同一族内也可能不一致；
     新模式族要逐条核对 `bits 16`/`bits 32`，不能只抽一条代表。
  2. 「NASM 接受了」不等于「模式合法」；AMX 的模式判据以 SDM 为准。

## BUG-046 NASM 3.02 的 AMX-AVX512 缺 LONG/PROT 元数据

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02）
  ——**不是本仓代码缺陷**；与 BUG-045 同类，但属另一个特性族。
- **现象**（`-f bin` 实测）：`bits 16` 与 `bits 32` 下，
  下列 AMX-AVX512 指令被接受，且字节与 `bits 64` 完全相同：
  1. `tcvtrowd2ps zmm0, tmm1, eax` → `62 F2 7E 48 4A C1`；
  2. `tilemovrow zmm0, tmm1, 3` → `62 F3 7D 48 07 C1 03`。
- **判责依据**：SDM Vol.2A 的 AMX 章节规定 AMX 指令只在 64
  位模式合法（`tmm` 与 `zmm` 的该组合也不例外）；
  NASM 手册 F.1.102 只给这些行标 `AMXAVX512`，缺 `LONG`/`PROT`/`X86_64`。
- **本仓口径**（ADR-0161）：12 个 AMX-AVX512 形式全部带 `B64`，
  `bits 16`/`bits 32` 一律拒绝；不跟随 NASM 的接受范围。
- **验证**：NASM 3.02 逐条实测；`ndisasm -b 64` 对 64 位字节原样解回。
- **教训**：与 BUG-045 合并看，NASM 的 AMX 家族模式元数据是逐族不一致的；
  每引入一个新 AMX 族，都要单独核对 `bits 16`/`bits 32`。

## BUG-047 NASM 3.02 对 SHA512 / SM3 / SM4 的校验缺口（SM4 接受 zmm、SM3 立即数截断）

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02）——**不是本仓代码缺陷**。
- **现象**（`-f bin`、`bits 64` 实测，均 rc=0 且无告警）：
  1. `vsm4key4 zmm0, zmm1, zmm2` → `62 F2 76 48 DA C2`；
     `vsm4rnds4 zmm0, zmm1, zmm2` → `62 F2 77 48 DA C2`；
  2. `vsm3rnds2 xmm0, xmm1, xmm2, 0x100` → `C4 E3 71 DE C2 00`；
     `vsm3rnds2 xmm0, xmm1, xmm2, 0x1FF` → `C4 E3 71 DE C2 FF`。
- **判责依据**：SDM 的 SHA512/SM3/SM4 只有 VEX 形态（SM4 到 256 位，
  SHA512/SM3 另有宽度限制），没有 EVEX/zmm；
  iced-x86 1.22 把 `62 F2 76 48 DA C2` 解成 `(bad)`。
  imm8 超界时 NASM 静默截断，未按其他立即数的越界检查报错。
- **本仓口径**（ADR-0165）：SM4 只接受 xmm/ymm，zmm 报宽度错误；
  `vsm3rnds2` 的 imm8 超界报值域错误；两处均不跟随 NASM。
- **验证**：NASM 3.02 逐条实测（上列字节与 rc）；
  tatum 对应负例全部拒绝；iced-x86 解码确认 EVEX 形态无效。
- **教训**：覆盖审计不能以「NASM 接受」
  作为合法性依据；新族的宽度上限与立即数边界要单独设负例，
  尤其是模板不会覆盖的 zmm 与超界值。

## BUG-048 NASM 3.02 把 `bswap ax` 编成 `xchg`、把 `jmpe ax` 编成未分配操作码

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02）——**不是本仓代码缺陷**。
- **现象**（`-f bin`、`bits 64` 实测，均 rc=0 且无告警）：
  1. `bswap ax` → `86 C4`；iced-x86 1.22 解为 `xchg al, ah`（`86 /r`
     是 8 位 `xchg`），既不是 `bswap` 也不是任何 16 位交换；
  2. `jmpe ax` → `66 0F 00 F0`；`0F 00 /6` 在 `0F 00` 组里是未分配
     编码，iced-x86 解为 `(bad)`。
- **判责依据**：SDM 的 `BSWAP` 只有 32/64 位形式（`0F C8+rd` 加 `REX.W`），
  没有 16 位；`0F 00` 组只定义
  `/0`–`/5`（`sldt`/`str`/`lldt`/`ltr`/`verr`/`verw`），
  `/6` 未分配。两处都是 NASM 自身的编码表缺陷，不是本仓缺形式。
- **本仓口径**（ADR-0167）：
  `bswap ax` 继续报 `AS105`（目的必须是 32 位通用寄存器），
  `jmpe` 继续报 `AS121`（不登记）。覆盖审计里这两条候选按「外部工具缺陷」结案，不补形式。
- **验证**：NASM 3.02 逐条实测（上列字节与 rc=0）；iced-x86 1.22 解码 `86 C4` → `xchg al, ah`、
  `66 0F 00 F0` → `(bad)`；tatum 对应负例仍拒绝。
- **教训**：审计的「NASM 接受」只说明 NASM 愿意编，
  不说明编码合法；遇到 16 位 `bswap` 或 `0F 00 /6` 这类形状，
  先用 iced-x86 解码判责，再决定是补形式还是记缺陷。

## BUG-052 NASM 3.02 对 80/128 位浮点溢出写非规范 NaN 形状而非 Inf

- **日期**：2026-12-03T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02）——**不是本仓代码缺陷**。
- **现象**（`-f bin`、`bits 64` 实测，rc=0、无告警）：
  1. `dt 2e4932` → `cd f6 7e 5c a9 b2 2c d7 ff 7f`；
     `do 2e4932` → `75 4b d0 e3 37 d0 99 ed fd b8 52 65 59 ae ff 7f`。指数域已是
     `0x7FFF`，尾数却保留非规范值，
     既不是 Inf（`80 ff 7f` / `ff 7f`）也不是正常有限数；
  2. `dt 1.1898e4932`、`dt 1.2e4932`、`do 1.2e4932` 同样写
     `exp=0x7FFF` + 任意尾数；
  3. 但 `dt 1e4933`、`do 1e4933` 又写成正确的 Inf，
     `dt 2e4933` 亦同——说明缺陷只在「刚超过最大有限值」
     的一段十进制输入上触发，不是统一的溢出策略。
- **判责依据**：IEEE 754 的 80 位扩展与 128 位四精度都把
  `exp=全 1 且尾数为 0` 定为 Inf；超过最大有限值加半个 ulp 的输入必须舍入成 Inf。
  NASM 写出的 `exp=全 1 + 非零尾数` 是 NaN 形状，
  不是任一舍入方向的合法结果。tatum 的任意精度原型（ADR-0199）
  在 `dt/do 1e4932`、`1e4933`、最大有限值边界与 172 条随机向量上均与 NASM 一致，
  唯这两条溢出缺陷不同——差异仅由 NASM 一侧产生。
- **本仓口径**（ADR-0199 D2）：按 IEEE 写 Inf；
  矩阵用 `tc281-dt-overflow-nasm-garbage`
  /`tc281-do-overflow-nasm-garbage` 的 `diff:` 标签登记，不模仿 NASM。
- **验证**：`nasm -f bin` 逐条实测（上列字节与 rc=0）；
  `tatum--syntax nasm -f bin` 对同输入写 `00 … 80 ff 7f` / `00 … ff 7f`；
  两者在非溢出边界（最大有限值、`1e4933`、次正规、下溢）逐字节相同。
- **教训**：对拍遇到溢出边界不能默认「NASM 那侧对」；
  先按 IEEE 推导舍入，再用多条边界向量确认是系统性缺陷还是单个输入问题。

## BUG-053 NASM 3.02 对 `vmaxsh` 两操作数省略源写法用错操作码
- **日期**：2026-12-03T00:00:00+08:00
- **类别**：第三方工具（NASM 3.02 的 AVX512-FP16 可选源展开）——不是本仓缺陷。
- **现象**（`-f bin`、`bits 64`）：
  - `vmaxsh xmm0, xmm1` → `62 F5 7E 08 57 C1`；
  - `vmaxsh xmm0, [rax]` → `62 F5 7E 08 57 00`。
    两者按 iced-x86 1.22.0 解码均为 `(bad)`。
    同一助记符的三操作数形式 `vmaxsh xmm0, xmm1, xmm2` / `[rax]` 编成
    `62 F5 7E 08 5F C1` / `5F 00`，iced 解码为合法 `vmaxsh`。
- **根因**：NASM 在「省略中位源」
  的展开路径里取到 `57`（同族的 `vmaxss` 操作码），
  而 M5 的 `VMAXSH` 是 `5F`。第三方工具缺陷，未读 NASM 源码定位。
- **本仓口径**：tatum 的两操作数 `vmaxsh` 走 `M5:5F` 的 `NDD` 展开（`vvvv=目的`），
  字节 `62 F5 7E 08 5F C1`；不模仿 NASM 的 `57`。
  形式审计把该行记为 `diff`，并在此登记判责。
- **验证**：NASM 3.02 与 iced-x86 1.22.0 逐条实测（上列字节）；
  tatum 的三/两操作数寄存器与内存形式均解码为合法 `vmaxsh`。
- **教训**：可选源展开路径与显式三操作数路径可能取到不同的表项；
  对拍出现「3 操作数对、2 操作数错」时先按第二条基线判责。

## BUG-054 NASM 3.02 的 21 条 AMX 行漏标 `LONG`，32 位模式宽松接受

- **日期**：2026-12-03T21:40:46+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02）
  ——**不是本仓代码缺陷**。由 ADR-0204 的复审触发条件（形式审计的
  21 条 AMX 32 位 `AS234`）引出，用户选定只读复审后登记。
- **现象**（`nasm -f bin`，`bits 32` 下 rc=0、无告警，`bits 64` 下同样接受）：
  1. `t2rpntlvwz0 tmm0,[eax]` → `c4 e2 78 6e 04 20`；`t2rpntlvwz0rs`、
     `tconjtfp16 tmm0,tmm1`、`tdpbf8ps tmm0,tmm1,tmm2`、
     `tmmultf32ps tmm0,tmm1,tmm2`、`ttransposed tmm0,tmm1` 同样接受。
  2. 这 21 条恰好是形式审计里 tatum 报 `AS234` 的那 21 条：
     `t2rpntlvwz*` 8 条、`tconj*`/`tt*` 9 条、
     `td*f8ps` 4 条、`tmmultf32ps` / `ttransposed` 各 1 条。
  3. **对照**：同族但正确标了 `LONG` 的 `tdpbssd`、`tilezero`、
     `ldtilecfg` 在 `bits 32` 下报
     `instruction not supported in32-bit mode`（rc=1）
     ——说明缺陷是**逐行漏标**，不是 NASM 对 AMX 整体放开 32 位。
- **根因**：NASM 源码 `~/github/netwide-assembler/nasm/x86/insns.dat`
  第 5408–5440 行的 21 条 AMX 行标志位为 `NEVER` / `AMXTRANSPOSE`
  /`AMXFP8` / `AMXTF32` 等，**漏了 `LONG`**；
  `x86/iflags.py` 把 `LONG` 定义为 "Long mode"，
  `asm/assemble.c` 在 `bits==32` 时按 `IF_LONG` 返回 `MERR_BADMODE`。
  同文件第 5391–5398 行的 `tdpbssd` 等 AMX-INT8 行带 `LONG`，故正确拒收。已追到源码，非推测。
- **修复**：NASM 上游需给这 21 行补 `LONG`（本仓不改 NASM）。
  本仓不模仿：继续用 `B64` 门控在 32 位报 `AS234`（ADR-0204 §决策 1），
  审计把 21 条归入 NASM 宽松，不补形式、不去掉 `B64`。
- **验证**：三方口径一致——
  - S-01：AMX 指令页 `64/32 bit Mode Support` 列 = `V/N.E.`（左 64 位支持、
    右 32 位不可编码），
    见 `TDPBSSD/…` 指令页与 Intel AMX 指令集参考（319433-057 第 3 章）；
  - S-09：XED `datafiles/amx-*` 的 AMX 条目 PATTERN 全部带
    `mode64`（可查 `LDTILECFG`、`TDPBF8PS`、`TDPBSSD`）；
  - S-02：21 条中的 6 条代表例在 `bits 32` 全部接受、
    3 条对照全部拒收（上列字节与 rc）。
- **教训**：`gap_reject` 的「NASM 接受」只说明 NASM 愿意编，
  不等于该形式在架构内存在；遇到整族「32 位被接受」时先看同族其他行是否正确拒收，
  再用 SDM 的 `64/32 bit Mode Support`
  与 XED 的 `mode64` 双重裁决，别把外部工具的数据表漏标当成补码依据。
  复审来由见 ADR-0204 §复审触发条件；本轮未触发改判。

## BUG-055 NASM 3.02 在 64 位对 `push dword` 按值域自相矛盾

- **日期**：2026-12-10
- **类别**：环境 / 外部工具（S-02 NASM 3.02）——**不是本仓代码缺陷**。
  由 ADR-0214 的取证引出（`push imm` 显式操作数尺寸）。
- **现象**（`nasm -f bin`，均为 `bits 64`）：
  1. `push dword 5` → rc=1，`error: instruction not valid with 32-bit
     operand size`；`push dword 0` / `-5` 同样报错。
  2. `push dword 0x7fffffff` → rc=0，
     编出 `68 FF FF FF 7F`（实际是 qword 栈操作数 + imm32，
     与「32 位操作数尺寸非法」的结论相反）；`push dword sym`（标签）同样接受。
  3. `push dword 0x80000000` → rc=0，`68 00 00 00 80`，另附
     `warning: signed dword exceeds bounds`。
- **根因**：NASM 在 `bits 64` 下把 `dword` 声明映射到「尝试 32 位操作数尺寸」；
  当值可由 imm8 符号扩展还原时它先选中 `6A` 短形式，
  随后在短形式上检查操作数尺寸并报错；值需要 imm32 时它改走 `68`，
  这条路径跳过了操作数尺寸检查，于是同一声明按值域在「报错 / 接受」
  之间摇摆。SDM 的 `PUSH` 页只给 16/64 位长模式操作数，
  没有 32 位栈操作数，所以两条路径不可能都成立。
- **修复**：NASM 上游应统一在长模式拒绝 `push dword`（本仓不改 NASM）。
  本仓不模仿摇摆行为：`bits 64` 的 `push dword` 一律报 `AS281`（ADR-0214 D4），
  矩阵里 `tc302-b64-push-dword-long` 登记 `gap:`。
- **验证**：
  - S-01：`PUSH` 指令页 `Operand Size` 段，长模式只有 16/64；
  - S-02：上列三组实测（`temp/pushprobe/probe5.py`，可重跑）；
  - 本仓：`push dword 5` / `push dword 0x7fffffff`
    / `push dword sym` 全部 `AS281`，短值与长值口径一致。
- **教训**：外部汇编器的「拒绝/接受」结论也要按**值域**采样；
  只在一个值上验证会把「检查挂在短形式之后」的缺陷误读成规则。
  对拍脚本遇到同一写法两侧结论不同时，先补短/长两个值再判责。

## BUG-016 NASM 3.02 `group` 不接受带前导点的节名

- **日期**：2026-12-11T10:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，
  `nasm -f obj`）——**不是本仓代码缺陷**。
- **现象**：`group dgroup .data .bss` 报 `undefined segment`（或
  `parser: instruction expected`），即使 `.data`/`.bss` 已由
  `section .data` / `section .bss` 定义；改用无点节名（`section data`
  / `section bss` + `group dgroup data bss`）后正常产出 `GRPDEF`。
- **触发条件**：NASM 3.02 的 `group` 成员名按裸标识符解析，
  `.` 不在节名查找路径里。
- **根因**：NASM 的 `group`
  语法不接受带点的节名（与 `section` 的命名空间不一致）。
- **修复**：不修 NASM；
  本仓 `group` 同时接受带点与不带点的节名（ADR-0223 D9）。
  NASM 对拍夹具改用无点节名，不能把该限制当成 Tatum 的限制。
- **验证**：`build/nasm_group_probe/` 的 `-f obj` 实测（不入库）；
  `tests/link/dos_omf_e2e.py` 的组夹具用 Tatum 汇编。
- **教训**：外部工具的「不支持」可能是语法层限制而不是语义限制；
  对拍夹具要单独维护，不要直接复用本仓的源。

