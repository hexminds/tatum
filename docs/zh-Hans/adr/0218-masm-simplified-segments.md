---
title: --syntax masm 简化段模型（首批 tiny/small）
adr_id: ADR-0218
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0218 `--syntax masm` 简化段模型（首批 tiny/small）

- **状态**：Accepted（2026-12-10 用户选定 MASM 下一批为「简化段模型」，
  同日确认按本 ADR 开工）
- **前置**：ADR-0217（`--syntax masm` 基础兼容批）
- **影响范围**：`src/lang_asm_directive.c`、`src/lang_asm.c`、
  `src/lang_asm_output.c`、`src/lang_asm_internal.h`、`src/diag_codes.def`、
  `tests/`、`docs/`

## 1. 背景

ADR-0217 首批只支持显式 `SEGMENT AT <段落>`。
常见 MASM 源使用简化段伪指令（`.MODEL` + `.CODE`/`.DATA`/…），
由链接器决定段基址。Tatum 的 `masm` 目前 `-f bin`，
没有链接器；必须给出一套**确定、可复现**的段排列规则，否则无法支持这类源。

## 2. 决策

### D1 首批模型：tiny 与 small

- `.MODEL tiny [, 语言类型]` 与 `.MODEL small [, 语言类型]`；
  语言类型（C/PASCAL/STDCALL/…）接受并忽略。
- `compact/medium/large/huge` 报 `AS282`，留后续批次。
- `.MODEL` 只能出现一次，且必须在任何代码/数据之前；否则 `AS282`。

### D2 简化段伪指令与映射

| 伪指令 | tiny | small |
| --- | --- | --- |
| `.CODE [name]` | `_TEXT` | `_TEXT`；带 `name` 报 `AS282` |
| `.DATA` | `_TEXT` | `_DATA` |
| `.DATA?` | `_TEXT` | `_BSS`（只允许未初始化数据） |
| `.CONST` | `_TEXT` | `CONST` |
| `.STACK [n]` | 仅记录栈大小，不占文件 | `STACK`，默认 1024 字节，不产生文件字节 |
| `.FARDATA [name]` | 报 `AS282` | `FAR_DATA` / `FAR_DATA_<name>` |

未写 `.MODEL` 就使用上述伪指令报 `AS282`。
简化段与显式 `SEGMENT AT` 互斥：混用报 `AS282`。

### D3 确定的 bin 布局

- 所有简化段都标为绝对段（`absolute = true`），
  由汇编器在**第一趟之后、第二趟之前**分配段落基址；
  符号值仍是段内偏移，`SEG` 返回段落基址。
- 固定顺序：`_TEXT` → `_DATA` → `CONST` → `_BSS` → `STACK` → `FAR_DATA*`；
  同角色按出现序。每个段从 16 字节边界开始，
  基址从 0 递增（`base = align16(cursor)`，`cursor = base + size`）。
- `.DATA?`/`.STACK` 只占地址空间、不产生初始化字节；若其后还有段，
  文件中的空洞按既有 `--rom-fill` 规则填充（默认 0x00）。
- 不自动插入 PSP、EXE 头或 `ORG 100h`。
  tiny 的 COM 布局由用户显式 `ORG 100h` 决定，文件会包含该前缀；在文档中写明。

### D4 预定义符号

分配基址后写入数值 `EQU`：

- `@code` = `_TEXT` 段落值；
- `@data` = `DGROUP` = tiny 的 `_TEXT` / small 的 `_DATA` 段落值；
- `@stack` = tiny 的 `_TEXT` / small 的 `STACK` 段落值；
- `@CodeSize` / `@DataSize` = 0（small/tiny 均为 near）；
- `DGROUP` 作为 `@data` 的别名。

`ASSUME` 仍按 ADR-0217 忽略，用户需自行装载 `DS`。

### D5 诊断

- 不支持的模型、混用 `SEGMENT AT`、带名 `.CODE`、
  tiny 下的 `.FARDATA`、`.DATA?` 中的初始化数据、
  无 `.MODEL` 的简化段：统一 `AS282`，带源位置。
- `.STACK` 参数必须是常量；负数报 `AS263`。

### D6 不做

对象格式、`GROUP` 伪指令、`compact/medium/large/huge`、
语言类型语义、自动 PSP/EXE 头、`.FARDATA?`、
`.MODEL` 的 `NEARSTACK/FARSTACK` 修饰。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 按源文件出现顺序排段 | 同一份源在不同书写顺序下产物不同，违背 INV-08；MASM 链接器也按组/类排序 |
| tiny 自动 `ORG 100h` | `-f bin` 会输出 0x100 字节前缀，且与显式 `ORG` 冲突；COM 语义应由用户决定 |
| 简化段保持非绝对段 | `SEG` 无值、ROM 映像不收录，等于没实现 |
| 首批直接做六种模型 | far code/data 需要新的操作数默认与多码段规则，风险远超本批 |

## 4. 后果与复审

- 正面：常见 small/tiny MASM 源可直接在 `-f bin` 下汇编，
  `SEG`/`@data` 可用。
- 负面：布局是 Tatum 自定的确定性规则，
  不等于真实链接器产物；32/64 位下的简化段不在本批。
- 复审触发：需要 far 模型、对象格式、PSP/EXE 头或 `.FARDATA?` 时。
