---
card_id: TC-319
title: 32 位 OMF 目标文件写出（writer 批次）
level: L2
status: Done
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0224]
related_task: TC-317
related_inv: [INV-01, INV-02, INV-03, INV-08]
---

# TC-319 32 位 OMF 目标文件写出（writer 批次）

## 目标

- `tatum -f omf` 接受 `bits 16` 与 `bits 32`；32 位节写出 OMF-386
  记录：SEGDEF 的 P 位、32 位形式的 SEGDEF/PUBDEF/LEDATA/LIDATA/
  FIXUPP/MODEND，以及 `LOC=9` 的 32 位绝对/自相对修正。
- 16 位路径字节零变化；`tatum-link` 本批不读 32 位 OMF（仍按既有
  诊断拒绝）。
- 用户已选定批次范围：先做 writer，链接器读入另立下一批。

## 依据

- ADR-0224（本批次，Proposed 待批准）
- ADR-0223（16 位 OMF 读写、D13 LIDATA、D14 库）
- ADR-0048（32 位目标文件）、ADR-0222（32 位链接）
- 外部判据：Intel OMF 1.1 / IBM OS/2 32-bit OMF（Use32、数值字段
  宽度规则）与 NASM 3.02 `-f obj` 实测

## 变更级别与理由

L2：新增一种目标文件位宽能力（语言可见的 `-f omf` + `bits 32`），
改变格式契约与 `AS283` 诊断文案；按 `change-control.md` §1 需
`Accepted` ADR 与 `Confirmed` 任务卡。本卡当前为 Draft，ADR 为
Proposed，批准后才写实现代码。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_internal.h`：`Section` 增加节级 `bits`（16/32），
  在节创建与 `bits` 伪指令执行时维护。
- `src/lang_obj.h`、`src/lang_obj_omf.c`：`LangObjSection` 增加
  `bits`；OMF writer 按节位宽选择记录形状（见 §2）。
- `src/lang_asm_output.c`：节创建时写入当前 `bits`；把 `Section.bits`
  复制到 `LangObjSection`；OMF 默认位宽仍为 16。
- `src/lang_asm_directive.c`：`bits` 伪指令对 OMF 放行 16/32，并更新
  当前节 `bits`；`bits 64` 仍报 `AS283`。
- `src/lang_asm_eval.c`：OMF 的 `reloc_type_supported` 在 32 位节内
  接受 32 位绝对与 32 位自相对重定位；16 位偏移与 `SEG16` 保持。
- `src/diag_codes.def`（+ 生成的 `src/diag_codes_table.h`）：`AS283`
  文案改为“只接受 bits 16 或 bits 32”；不新增诊断码。
- `tests/unit/test_lang_omf.c`：新增 32 位记录字节与边界用例。
- `tests/link/omf32_writer.py`（新增）：tatum/NASM 双侧 OMF-386 语义
  对拍；NASM 缺失时退出 77。
- `tests/test-cases.cmake`、`tests/CMakeLists.txt`：注册新脚本；
  `docs/test-cases.md`、`docs/diagnostics.md`（生成物）随之重生成。
- 文档：`docs/adr/0224-omf32-writer.md`、`docs/adr/README.md`、
  `docs/adr/0223-omf-dos-linking.md`（交叉引用）、
  `docs/design-object-files.md`、`docs/syntax-v0.1.md`、
  `docs/keywords.md`、`docs/05-high-level-design.md`、
  `docs/development-status.md`、`docs/development-log.md`。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- **位宽来源**：节级 `bits`。`bits` 伪指令作用于当前节，新节继承当前
  `bits`；同一模块允许 16/32 位节并存，SEGDEF 用 P 位逐节表达。
  非 OMF 格式不读该字段。
- **SEGDEF**：ACBP = `0x68 | (bits == 32 ? 0x01 : 0)`（A=3、C=2、
  P=use32）；长度 ≤ `0xFFFF` 用 `0x98` + 2 字节，超过用 `0x99` +
  4 字节；B 位恒 0。
- **数据**：按块偏移选 `0xA0/0xA1`（LEDATA）与 `0xA2/0xA3`
  （LIDATA）；`0xA3` 的 Repeat Count 为 4 字节，仍只写平铺字面块；
  1 KiB 分块与“重定位字段不跨块”不变。
- **PUBDEF**：同段全部公共符号偏移 ≤ `0xFFFF` 用 `0x90`，否则整条用
  `0x91` + 4 字节偏移。
- **FIXUPP**：16 位节保持 `0x9C` + 2 字节目标位移；32 位节写
  `0x9D` + 4 字节目标位移。LOC/M 映射：32 位绝对 `9/1`、32 位
  自相对 `9/0`、16 位偏移 `1/1`、段基址 `2/1`。内部绝对目标继续把
  “符号偏移 + 加数”写入字段，外部只写加数；自相对字段清零。
- **MODEND**：任一节为 32 位时写 `0x8B`，否则 `0x8A`；body 均为 0。
- **COMDEF**：模块含 32 位节时 `size/align` 允许超过 `0xFFFF`，
  用 `0x81/0x84/0x88` 变长编码；纯 16 位模块维持 64 KiB 上限。
- **诊断**：`AS020` 在 32 位节内接受 32 位绝对/自相对，其余宽度仍
  拒绝；`AS283` 仅文案变化。

### 3. 兼容性与影响面

- 16 位 `-f omf` 的记录序列、字节与校验和不变；Golden 与 e2e 应
  零改动通过。
- 其他格式不读节级 `bits`，`LangObjSection` 结构增长不影响公共 API
  （内部头文件）。
- `AS283` 文案变化影响 `docs/diagnostics.md` 与相关 Golden；诊断码
  数量不变。
- `tatum-link` 行为不变：32 位 OMF 成员仍被拒绝（既有 `LK024/025`
  路径），下一批再放开。

### 4. 被否决的方案与理由

- 模块级单一 `bits`、拒绝混节：实现更小，但 `bits` 切换后已发射的
  节会被静默按最终位宽编码；节级字段只多一个 `uint8_t`。
- 32 位节一律写 `0x99/0x91/0xA1/0xA3/0x9D`：形状统一，但小段与
  NASM 的按值选宽全面不同，判据更弱；规范明确允许 16 位字段零扩展。
- 32 位节一律不写 LIDATA：简化 writer，但与 D13 的压缩语义和 16 位
  路径不一致。
- 本批同时做 `tatum-link` 读入并链接为 PE32：需在同一张卡里定义输出
  格式选择、`-l` 与 DLL 导入语义，范围过大。

### 5. 验证方式

- 红：先加 `test_lang_omf` 的 32 位用例，因 writer 仍按 16 位写而
  失败；`omf32_writer.py` 因 `bits 32` 报 `AS283` 失败。
- 绿（单测）：逐记录核对字节与校验和，覆盖
  1. `bits 32` 小段：`0x98` + ACBP `0x69`、`0x90`、`0xA0`、`0x9D`、
     `0x8B`；
  2. 段长 > `0xFFFF`：`0x99` + 4 字节长度；
  3. 符号偏移 > `0xFFFF`：`0x91` + 4 字节偏移；
  4. 数据块偏移 > `0xFFFF`：`0xA1`/`0xA3`；
  5. 32 位外部绝对（`dd sym`）与外部自相对（`call sym`）：LOC=9、
     M=1/M=0、4 字节目标位移；
  6. `SEG sym` 与 `dw sym` 在 32 位节：LOC=2/1，M=1；
  7. 16/32 混节：P 位、`0x9C/0x9D` 与 `MODEND` 选择；
  8. `COMDEF` 大尺寸编码；
  9. 边界：`bits 64` → `AS283`，8/64 位重定位 → `AS020`。
- 绿（e2e）：同一份 `bits 32` 源文件分别用 `tatum -f omf` 与
  `nasm -f obj`（`section ... use32`）汇编；Python 解析两侧记录后按
  语义比较节、符号、公共量、数据与规范化 FIXUPP。忽略已登记偏离：
  ACBP 对齐位、THEADR 模块名、COMENT、分块与 LIDATA 压缩。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/lang_asm_internal.h`、`src/lang_asm_output.c`、
  `src/lang_asm_directive.c`、`src/lang_asm_eval.c`
- `src/lang_obj.h`、`src/lang_obj_omf.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`（生成）
- `tests/unit/test_lang_omf.c`、`tests/link/omf32_writer.py`（新增）
- `tests/test-cases.cmake`、`tests/CMakeLists.txt`
- `docs/test-cases.md`、`docs/diagnostics.md`（生成）
- `docs/adr/0224-omf32-writer.md`（新增）、`docs/adr/README.md`、
  `docs/adr/0223-omf-dos-linking.md`
- `docs/design-object-files.md`、`docs/syntax-v0.1.md`、
  `docs/keywords.md`、`docs/05-high-level-design.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- **位宽切换**：`bits` 是全局状态，若只在写对象时采样会误判已发射
  的节；必须先落节级字段并用混节用例钉住。
- **LOC=9 的自相对公式**：16 位路径按“目标 - (P + 2)”回填，32 位
  必须改为 4 字节字段宽度；单测直接断言字段与 FIXUPP 位移，避免只
  看“能链”而漏掉差 2。
- **记录宽度选择**：SEGDEF/PUBDEF/LEDATA 的宽度按“该记录涉及的最大
  值”整条选择，不能逐项混写；用例覆盖“一个符号越界、整条变 32 位”。
- **与 NASM 的已知偏离**：ACBP 对齐、THEADR、COMENT、分块与 LIDATA
  压缩会让字节不同；e2e 只比较语义，偏离必须写进 ADR 与本卡。
- **LIDATA32**：`0xA3` 的 Repeat Count 宽度与校验和容易写错；以手工
  推导字节做单测，不依赖 NASM（NASM 不产 LIDATA）。

## DoD

- [x] ADR-0224 `Accepted`，本卡 `Confirmed`（用户批准后）
- [x] 先写失败测试并记录命令与失败现象（旧 Release 二进制上 `bits 32`
      报 `AS283`）
- [x] 节级位宽、SEGDEF/PUBDEF/LEDATA/LIDATA/FIXUPP/MODEND/COMDEF
      的 32 位形状实现
- [x] `bits 64` 与不支持的位宽仍报 `AS283`；重定位宽度门控正确
- [x] 16 位 OMF 字节零变化，既有 Golden/e2e 全过
- [x] 32 位单测与 tatum/NASM 语义对拍通过
- [x] 全量 Debug/Release ctest 与五项文档门禁通过
- [ ] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- **实际改动**：`Section`/`LangObjSection` 增加节级 `bits`；`bits`
  放行 16/32 并更新当前节；`reloc_type_supported` 在 32 位节接受
  `R_X86_64_32/32S`；`lang_obj_omf.c` 按值选择 `0x98/0x99`、
  `0x90/0x91`、`0xA0/0xA1`、`0xA2/0xA3`，32 位节写 `0x9D` + 4 字节
  目标位移（LOC=9），含 32 位节用 `0x8B` 与 32 位 `COMDEF`；`AS283`
  文案改为 16/32；新增 `omf32_writer.py` 并在 CTest 注册；单测新增
  3 组用例（105 → 157 检查）。
- **偏离项**：
  1. 与 NASM 的 32 位语义对拍额外忽略“段名前导点”（NASM 把 `.text`
     写成 `text`），已写入 ADR-0224 D9 与 handoff-practices；这是既有
     命名差异，不是本批引入。
  2. 32 位节内 `dw sym` 仍按 `LOC=1` 写 16 位偏移，但 FIXUPP 记录用
     `0x9D`、目标位移 4 字节（记录级宽度），与 NASM 的 use32 行为一致；
     e2e 未覆盖该组合，单测覆盖 LOC/M 但未覆盖 `dw`+`0x9D`，登记为
     已知未测组合。
  3. `bits` 在同一节内多次切换时以最后一次为准（OMF 段属性只有 P
     一位），已在 ADR-0224 D2 与语法文档登记。
- **验证**：`test_lang_omf` 157 检查；`omf32_writer` 结构 Golden +
  NASM 3.02 语义对拍；全量 Debug/Release ctest 各 305/305（8/9/11
  三个 e2e 按环境 SKIP）；五项门禁通过。旧二进制先复现红（`bits 32`
  报 `AS283`），新二进制转绿。
- **提交**：未提交，等待授权。
