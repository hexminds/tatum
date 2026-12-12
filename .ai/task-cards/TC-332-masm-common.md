---
card_id: TC-332
title: MASM COMM 公共变量（未初始化存储）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-12
related_adr: [ADR-0231]
related_task: [B4]
related_inv: [INV-01, INV-06, INV-08]
---

# TC-332 MASM COMM 公共变量（ADR-0231 B4 最后一项）

## 目标

让 `--syntax masm` 接受 `COMM` 公共变量声明，并在 `-f bin` 下保留未初始化
空间、注册可寻址符号：

```asm
.MODEL tiny
COMM total:WORD            ; 占 2 字节未初始化空间，TYPE total=2 LENGTH=1 SIZE=2
COMM NEAR buf:BYTE:1024    ; 占 1024 字节，TYPE=1 LENGTH=1024 SIZE=1024
```

现状（2026-12-12）：`comm` 仍在 `masm_reject_word` 拒绝表，统一报
`AS282`；这是 ADR-0231 B4 批次剩下的最后一项，做完即封批。

## 依据

- ADR-0231 D2：B4 = 「类型与结构：`STRUCT/STRUC/UNION/RECORD/TYPEDEF/
  MASK/WIDTH`、`DF/DT/DO/DY/DZ`、浮点字面量、嵌套 `DUP`、`COMM`」。
  本卡做 `COMM`；D1 以 MASM 6.11 16 位（DOS）语义为基准，`-f bin` 先行；
  D8 字节按手工推导（不引入 MASM 作依赖）。
- `docs/syntax-v0.1.md` §9.5 第五批：「其余 B4 项（`COMM`）仍报 `AS282`」
  与「白名单外（`COMM`、…）」两处需移除 `COMM` 并补行为描述。

## 变更级别与理由

L2：`--syntax masm` 语言可见行为变化（此前显式拒绝的源开始被接受，产出
字节与符号），需 `Accepted` ADR（ADR-0231）与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_directive.c`：从 `masm_reject_word` 移除 `"comm"`；在语句头
  分派（`.model`/`.data` 同层的 `if (a->masm)` 块）新增 `masm_comm(a, s,
  body)`，实现解析、未初始化保留与符号登记。
- `src/lang_asm_symbol.c`：如需，新增「内建类型名 → 元素尺寸」小助手
  （否则在 `masm_comm` 内联）；复用既有 `define_label`、`asm86_width_set`、
  `asm86_length_set`、`masm_sym_ty_set`、`masm_type_size`。
- `tests/unit/test_lang_asm.c`：新增正负用例。
- 文档同步：`docs/syntax-v0.1.md`、`docs/development-status.md`、
  `docs/development-log.md`。

### 2. 取向

- **语法**（MASM 6.11）：`COMM [[NEAR|FAR]] [langtype] label:type[:count]
  [, …]`，逗号分隔多个声明；距离/语言类型前缀「粘性」——对后续声明生效
  直到显式改回。`langtype`（`C`/`BASIC`/`FORTRAN`/`PASCAL`/`SYSCALL`/
  `STDCALL`）接受并忽略（对 bin 字节无影响，与 `.MODEL` 语言类型同取向）。
- **距离**：`NEAR`（默认）→ 本批实现；`FAR` → 仍报 `AS282`（far 数据段与
  对象输出属 B6，见 ADR-0231 D2/D6）。
- **类型**：内建类型取元素尺寸——`BYTE`/`SBYTE`=1、`WORD`/`SWORD`=2、
  `DWORD`/`SDWORD`=4、`FWORD`=6、`QWORD`=8、`TBYTE`=10；结构/记录/typedef
  名经 `masm_type_size`（跟随 typedef 别名）取尺寸；未知类型报 `AS012`。
- **存储**：`COMM [NEAR] label:type[:count]` 在 `-f bin` 下保留
  `size(type)*count` 字节**未初始化**空间，复用 `?` 的保留路径（pass1 推进
  `sc->size`，pass2 `sbuf_fill(0x00)` 但不 `mark_init`）；落段规则与 `.DATA?`
  一致（tiny → `_TEXT`、small → `_BSS`），复用 `masm_open_seg` 幂等打开，
  未 `.MODEL` 报 `AS282`。
- **符号**：每个声明经 `define_label` 定址当前段偏移；`asm86_width_set
  (label, 元素尺寸)` 与 `asm86_length_set(label, count)` 让 `TYPE`/`LENGTH`/
  `SIZE` 直接可用；若类型是结构/记录名再 `masm_sym_ty_set(label, type)`，
  使 `label.field` 成员访问可解析。
- **重复声明**：同一名字二次 `COMM` 落入 `define_label` 既有重复符号诊断
  （SY001）；跨模块「取最大尺寸」合并是链接器语义，单文件 bin 无合并对象，
  本批不做。

### 3. 兼容性与影响面

- NASM / ASM86 / asm86-v2 方言零改动（新代码全 `a->masm` 门槛）；NASM 的
  `asm_common`（OMF-only，`-f omf`）路径不动。
- MASM 既有 `TYPE`/`LENGTH`/`SIZE`、`?`/`n DUP(?)`、`.DATA?` 字节输出不变；
  `comm` 仅从「报 `AS282`」变为「产出字节 + 符号」，不影响其它语句。
- 无既有 Golden 需要重写（`COMM` 此前全为拒绝用例，见「源文件集合单调
  变大」不变式）。

### 4. 被否决的方案与理由

- **复用 NASM `asm_common`（OMF COMDEF 路径）**：B4 只 `-f bin`，无 COMDEF
  记录；且 MASM 语义是「未初始化保留 + 可寻址符号」，不是 OMF 公共符号，
  硬套会让两方言语义混在一条路径上。
- **按初始化零字节写（`mark_init`）**：公共变量是未初始化数据，应走 `?`
  路径，ROM 映像不复制它；写初始化字节会在 ROM 输出里多出不应存在的
  数据。
- **本批支持 `FAR` 或对象输出**：far 数据段与 OMF 输出属 B6，另立 ADR。
- **跨声明「取最大尺寸」合并**：链接器语义，单文件 bin 无合并对象，本批
  按重复符号诊断处理，避免为一个 bin 下不可观察的行为增加状态。

### 5. 验证方式

- `test_lang_asm`（`masm` 选项）正例：`COMM x:BYTE:10` 保留 10×`00`、
  `TYPE x`=1、`LENGTH x`=10、`SIZE x`=10；`COMM NEAR y:WORD`；一条语句
  逗号分隔多声明；结构类型 `COMM p Point` 的成员访问 `p.field`；落段
  （tiny `_TEXT` / small `_BSS`）。负例：`FAR`、未知类型、重复声明、无
  `.MODEL`。期望字节按 MASM 6.11 16 位语义手工推导。
- 端到端：`temp/b4probe/` 新源 `tatum --syntax masm -f bin` 逐字节核对。
- 全量 Debug/Release ctest 与五项门禁（引用 AGENTS.md §2.2 对应行）。

## 允许改动的文件（白名单）

- `src/lang_asm_directive.c`
- `src/lang_asm_symbol.c`（仅当需新增「内建类型名 → 元素尺寸」助手）
- `tests/unit/test_lang_asm.c`
- `docs/syntax-v0.1.md`、`docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得改 NASM / ASM86 / asm86-v2 方言接受面与字节输出。
- 不得改 `asm_common`（NASM OMF 路径）与既有 `TYPE`/`LENGTH`/`SIZE`/`?`
  保留路径的语义。
- 不得实现 `FAR` COMM、far 数据段、对象输出（属 B6）。
- 不得手改生成物（`diagnostics.md` 等只重新生成）。
- 通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改测试：`tests/unit/test_lang_asm.c`（`masm` 选项）。
- 红阶段命令与预期失败：`ctest -R test_lang_asm`，新增正例先报 `AS282`；
  负例先无对应诊断码。
- 失败路径：`FAR`、未知类型、重复声明、无 `.MODEL`。

## 验收

- [ ] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2 对应行执行完整 Debug/Release ctest
- [ ] 生成物已重新生成并通过检查脚本
- [ ] 受控文档已升版且本卡只做一轮 `+0.1`
- [ ] 提交信息含 type 前缀与编号锚点
- [ ] 无新增编译警告

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/syntax-v0.1.md` §9.5（MASM 方言第五批扩展）

## 实际改动 / 偏离项（完成后填写）

<留待完成时填写>
