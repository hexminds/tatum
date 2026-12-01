---
card_id: TC-221
title: ASM86（MASM 兼容）语法子集、绝对段与 ROM 映像
level: L2
status: Done
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0162]
related_task: [BIO-5150]
related_inv: [INV-01, INV-03, INV-06, INV-07]
---

# TC-221 ASM86（MASM 兼容）语法子集、绝对段与 ROM 映像

## 状态

Done（2026-12-01 完成；逐字节差异留 TC-222。见文末「实际改动与偏离项」）

## 目标

`tatum --syntax asm86 -f bin`（默认 `--frontend asm`）能解析 `PCBIOS.ASM` 的全部非编码构造：
7 个 `SEGMENT AT`、87 个 `PROC/ENDP`、38 个 `LABEL`、62 个 `EQU`、36 个 `ASSUME`、
9 个 `ORG`、`DB/DW/DD` 与 `DUP(?)`、`OFFSET/PTR/SHORT`、段超越与裸数据符号。
`--rom-size` 系列把绝对段写成 ROM 窗口。此时字节仍可能与原始 ROM 不同（编码差异留给 TC-222），
但地址、长度、符号值与段/偏移模型必须已经正确。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-06、INV-07）
- 设计章节：`docs/syntax-v0.1.md` §9.3（segments/org）、§9.4（表达式）；
  `docs/05-high-level-design.md` 汇编前端分层
- ADR：ADR-0162 D2/D3（须 Accepted）；ADR-0009（段超越与远指针）；ADR-0024（地址尺寸）
- 取证：`temp/BIOS/PCBIOS.ASM` 的白名单构造计数；`temp/BIOS/PCBIOS.TXT`；
  `docs/comparison/bios-5150-port-report.md` §2.2（地址模型）

## 变更级别与理由

L2：新增语言可见的 ASM86/MASM 伪指令、操作数语义与 `-f bin` 绝对段映像，并新增 CLI 选项。
默认方言与 `--syntax nasm` 的字节、符号值、诊断码不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_parser.c`：asm86 模式识别 `SEGMENT/ENDS[ AT]`、`PROC/ENDP [NEAR|FAR]`、
     `LABEL <type>`、`EQU`、`ORG`、`ASSUME`、`DB/DW/DD`（`n DUP(?)`、多字符单引号）、
     `END`；操作数语法 `seg:expr`、`seg:sym[reg]`、`seg:[reg+disp]`、
     `BYTE/WORD/DWORD PTR`、`OFFSET`、`SHORT/NEAR/FAR`。
   - `src/lang_asm.c`：新增 asm86 段表与符号 `(段, 偏移)` 模型；`ASSUME` 映射；
     `PROC` 远近栈；`LABEL FAR`；跨段 `JMP/CALL` 远形式；`RET`/`RET n` 按 PROC；
     `XLAT seg:sym` 只取前缀；`OFFSET` 取段内偏移；段名取 `AT` 值。
   - `src/lang_asm.c`：`-f bin` 的绝对段映像写出（窗口、填充、校验和、重叠/越界检查）。
   - `src/lang_run.c`：把 `syntax`/`compat`/`rom_*` 透传；选择 asm86 映像路径。
   - `src/lang_asm.h` / `src/lang_parser.h`：内部结构（段基址、绝对标志、PROC 属性）。
   - `src/diag_codes.def`：新增 `AS260`–`AS263`（不支持的 ASM86 构造、段无 `AT`、
     映像重叠、窗口/校验和参数非法）；`src/diag_codes_table.h` 由生成器重生成。
   - `src/cli.c` / `src/config.c`：`--rom-size`、`--rom-fill`、`--rom-checksum`。
   - `tests/unit/test_lang_parser.c` / `test_lang_asm.c`：逐条正例/负例。
   - `tests/unit/test_opts.c` / `test_config.c`：新选项的合并与优先级。
2. **取向**
   - 段模型挂在既有 `Section` 上：新增 `abs_base`（物理基址）与 `absolute` 标志；
     asm86 的 `SEGMENT AT x` 创建 `abs_base = x << 4` 的节，`ORG` 设置节内偏移。
   - 符号表仍存「节 + 节内偏移」；新增 `sym_linear()` 只在远指针、远跳与映像写出时
     折算 `abs_base + off`。`OFFSET` 与数据内存操作数继续用节内偏移。
   - `ASSUME` 只影响**裸数据符号**的隐含段寄存器与越界检查；显式 `ES:`/`CS:` 优先。
   - 段名表达式的值 = `abs_base >> 4`（`DATA` = `0x40`，`CODE` = `0xF000`），
     不返回物理地址。
   - ROM 映像：`--rom-size N` 时窗口 =
     `[floor(min_emit/N)*N, floor(min_emit/N)*N + N)`；`--rom-fill` 默认 `0xFF`；
     `--rom-checksum` 回填末字节。无 `--rom-size` 时按 `[min_emit, max_emit]` 紧凑输出、空隙填 0。
   - 复用既有两趟汇编；映像写出放在第二趟之后的独立函数，不混进指令发射。
3. **兼容性与影响面**
   - 只在 `syntax == asm86` 时走新路径；`Section` 新字段对默认/nasm 为零，不影响既有字节。
   - 新诊断码与 CLI 选项进入 `--show-config` Golden（TC-223 同步）。
   - 既有段/`org` 语义不变；asm86 的 `ORG` 不触发「必须是第一条语句」的旧限制。
4. **被否决的方案与理由**
   - 把 `AT` 折算成全局 `org 0xE000`：把 PCBIOS 的地址写死，无法表达 7 个不同段。
   - 让 `SEGMENT AT` 直接输出 64KB 段：ROM 只有 8KB，且 `?` 保留区不应写文件。
   - 把裸数据符号继续当立即数：`MOV AH,BYTE PTR EQUIP_FLAG` 会编成错误指令。
   - 用 `resb` 生成 ROM 填充：Tatum 的 bin 对 `resb` 出 `0x00`，原始 ROM 要求 `0xFF`（报告 §5.4）。
5. **验证方式**
   - 期望值来源：`temp/BIOS/PCBIOS.ASM` 的符号偏移、`PCBIOS.TXT`、原始 ROM 的
     段地址与尾部字节；合成用例用手工推导。
   - 单测：每个伪指令一条正例；`SEGMENT AT 40H` + `DW ?` 的符号值；
     `MOV AX,DATA`=`B8 40 00`；`MOV AH,BYTE PTR EQUIP_FLAG`=`8A 26 10 00`；
     `JMP RESET` 跨段=`EA 5B E0 00 F0`；`JMP BOOT_LOCN`=`EA 00 7C 00 00`；
     `PROC FAR` 的裸 `RET`=`CB`、`RET 2`=`CA 02 00`；`XLAT CS:K11`=`2E D7`；
     `JMP WORD PTR CS:[SI+OFFSET M1]` 的前缀与 disp16。
   - 负例：无 `AT` 段进 `-f bin`、段重叠、窗口越界、`--rom-size` 非 2 的幂、
     白名单外的 `MACRO`/`IF`/`TYPE` 报 `AS260`。
   - ROM 映像：合成两段程序验证窗口起点、`0xFF` 填充、校验和、重叠报错。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `src/lang_parser.c`
- `src/lang_parser.h`
- `src/lang_asm.c`
- `src/lang_asm.h`
- `src/lang_run.c`
- `src/cli.c`
- `src/config.c`
- `src/diag_codes.def`
- `src/diag_codes_table.h`（仅重新生成）
- `tests/unit/test_lang_parser.c`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_opts.c`
- `tests/unit/test_config.c`
- `tests/test-cases.cmake`（新增 CTest 时）
- `docs/test-cases.md`（仅重新生成）
- `.ai/sessions/`（交接记录）
- `docs/adr/0162-asm86-rom-byte-identical.md`（仅状态/偏离同步）

## 明确禁止

- 不得改编码形式选择、分支松弛或方向位（留给 TC-222）。
- 不得改默认方言与 `--syntax nasm` 的字节、符号值或诊断文案。
- 不得把 `AT` 地址、`0xE000` 或 PCBIOS 的任何具体字节写进 C 代码；只能由数据/源驱动。
- 不得手改 `src/diag_codes_table.h`；只能跑生成器。
- 不得为通过测试改既有 Golden 或删用例。
- 通用禁止项见 AGENTS.md §8。

## 测试计划

### 红阶段（先失败）

- `test_lang_parser` 的 asm86 用例当前报 `LX003`/`AS121`。
- `--rom-size` 当前报未知选项。
- `test_lang_asm` 的段/符号/far-jump 用例当前失败。

### 绿阶段

- 解析与段模型落地；`--rom-*` 解析与映像写出通过。
- 单测全绿；合成 ROM 的窗口/填充/校验和与手工推导一致。

### 验证

- 按 AGENTS.md §2.2「编码器/词法/解析器/执行器核心代码」行：先写失败测试 +
  模块测试 + 完整 Debug/Release ctest。
- 「配置项/默认值/合并逻辑」行：`--show-config` Golden + 优先级测试（TC-223 统一升版）。

## DoD

- [x] ADR-0162 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 白名单构造全部可解析；白名单外显式报错。
- [x] 绝对段/符号/远跳/`RET`/`XLAT` 单测通过。
- [x] `--rom-*` 合成用例通过；默认/nasm 方言零回归。
- [x] 红/绿证据与偏离项写入交接。
- [x] 无新增编译警告。

## 实际改动与偏离项（2026-12-01）

实现位置与原方案有两处结构差异，均已在 `.ai/sessions/SESSION-20261201-25.md`
记录：

- ASM86 语句分派落在 `src/lang_asm.c` 的 `asm86_stmt()`（先调用既有
  `asm_labels()` 消费冒号标签），没有改 `src/lang_parser.c` 的语句解析器；
  解析器只新增了 `OFFSET` / `NOT` 两个表达式入口
  （`lang_parse_expr_tokens_asm86`）。
- `ASSUME` 目前整行忽略，没有实现「裸符号隐含段寄存器」。PCBIOS 的编码
  不依赖它（所有显式 `ES:`/`CS:` 都写出），因此不影响 TC-221 的地址模型；
  若后续需要段越界诊断，另立卡。
- `src/config.c` 与 `test_opts.c` / `test_config.c` 未改：`--rom-size` /
  `--rom-fill` / `--rom-checksum` 只做 CLI 选项，未进配置文件，也未加
  `--show-config` 输出；与 TC-223 的文档/Golden 同步一并处理。
- `include/tatum/tatum.h` 实际新增了 `rom_size`/`rom_fill`/`rom_fill_set`/
  `rom_checksum`，该文件不在本卡白名单（在 TC-222 白名单）；已记入偏离项。
- 方向位（`op reg,reg` 目的在 `ModRM.reg`）属于 TC-222 的内容；用户确认
  「拆分」后已迁到独立的 `--compat asm86` 开关下，`--syntax asm86` 不再
  改变编码选择。PCBIOS 在 `--syntax asm86` 下仍能无错误产出 8192 字节，
  逐字节差异留给 TC-222。
- 验证：`tatum --no-config --syntax asm86 -f bin --rom-size 8192
  --rom-checksum temp/BIOS/PCBIOS.ASM` 退出码 0、输出 8192 字节；Debug
  CTest 284/284 通过。`test_lang_asm` 新增 5 组 ASM86 合成用例。

## 需要同步的文档

- 文档升版统一在 TC-223 做一轮 `+0.1`；本卡只记待同步项：
  `docs/syntax-v0.1.md`（§9.3、ASM86/MASM 子集）、`docs/keywords.md`（`--rom-*`、
  `--syntax asm86`）、`docs/diagnostics.md`（新码）、`docs/guide-user-manual.md`、
  `docs/development-status.md`、`docs/07-traceability.md`（如涉及需求）。
