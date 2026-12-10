---
card_id: TC-312
title: 16 位 OMF 目标文件与 DOS MZ/COM 链接
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223, ADR-0219]
related_task: ADR-0219 D5 第 5 阶段
related_inv: [INV-01, INV-02, INV-05, INV-06, INV-07]
---

# TC-312 16 位 OMF 目标文件与 DOS MZ/COM 链接

## 目标

- `tatum -f omf`：`bits 16` 源文件 → OMF 可重定位目标文件。
- `tatum-link`：读取 OMF，`-o *.com` 产单段 `.COM`，其他输出名产
  MZ EXE。
- 批次 1：16 位偏移与 PC 相对修正（已完成）。
- 批次 2：`SEG` 段基址修正与 MZ 重定位表（ADR-0223 D7/D8）。

## 依据

- [ADR-0223](../docs/adr/0223-omf-dos-linking.md)（Accepted）、
  ADR-0219 D5 第 5 阶段
- 上游：TC-311（32 位三格式）已完成并提交 `68f82d1`

## 变更级别与理由

L2：新增 16 位目标文件格式、MZ/COM 输出契约与诊断码。按
`change-control.md` §1 需 `Accepted` ADR（ADR-0223）。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_obj_omf.c`（新增）：OMF 记录写出。
- `src/lang_obj.h` / `lang_obj_internal.h`：`LANG_FMT_OMF` 与 writer 原型。
- `include/tatum/tatum.h`、`src/cli_args.c`、`src/outfile.c`：`-f omf`
  的选项枚举、帮助与格式名。
- `src/lang_run.c`、`src/lang_asm.c`、`src/lang_asm_directive.c`、
  `src/lang_asm_output.c`：格式映射、默认/强制 `bits 16`、writer 分派。
- `src/lang_asm_eval.c`、`src/lang_asm_encode.c`：OMF 只允许 16 位偏移与
  近分支 PC 相对；16 位近分支与 `mov r16, sym` 的符号引用发射重定位。
- `src/lang_asm_symbol.c`：对象格式错误文案补 `omf`。
- `src/link/link_omf.c`（新增）：OMF 记录读取、段/符号/修正合并。
- `src/link/link_mz.c`（新增）：MZ EXE 与 `.COM` 布局与写出。
- `src/link/link_internal.h`、`link_main.c`：位宽 16、OMF 分派、
  `-o *.com` 判定、入口、栈与诊断。
- `src/diag_codes.def`：`LK024`–`LK028`、`AS283`（OMF 要求 bits 16）、
  `OB004`（OMF 段/符号超过 16 位）。
- `src/CMakeLists.txt`：新增源文件。
- `tests/unit/test_link_omf.c`、`tests/unit/test_lang_omf.c`：
  记录读写、索引、分块、修正、错误码；MZ/COM 结构。
- `tests/link/dos_omf_e2e.py` 与 `tests/link/fixtures/omf16_*.asm`：
  结构端到端；有 NASM 时交叉读取 `nasm -f obj` 产物。
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`：注册用例。
- 文档：ADR-0223、ADR 索引、design-object-files、design-linker、
  testing、05/09、guide、status、log、diagnostics、test-cases。

### 2. 取向

- OMF 记录：`THEADR/LNAMES/SEGDEF/EXTDEF/PUBDEF/LEDATA/FIXUPP/MODEND`；
  长度字段含校验和，校验和使整条记录字节和为 0。
- 段：每个可分配节一条 `SEGDEF`，paragraph 对齐，class 由属性
  决定；BSS 只声明不写数据。
- 符号：全局定义 `PUBDEF`，外部 `EXTDEF`。局部符号不发布；引用局部
  定义符号时 `FIXUPP` 直接指向其所属段，目标偏移留在被修正字段里
  （NASM `-f obj` 实测同形，ADR-0223 D2 已同步修正）。
- 修正：`FIXUPP` 只写 16 位偏移与 PC 相对；段基址修正报 `AS020`；
  链接器遇到段基址修正报 `LK026`。
- MZ：头 0x20 段，镜像按段 paragraph 排列，合成 4 KiB 栈；
  `.COM` 单段 + `0x100` 零前缀。
- 复用 `LinkImage`/`LinkSym`/`LinkReloc`，不另建符号模型。

### 3. 兼容性与影响面

- 32/64 位链接行为与产物不变；`LinkImage.bits` 增 16。
- 新增 `-f omf` 只影响 `tatum` 的格式表与帮助；既有格式零变化。
- 新增 `LK024`–`LK028` 只影响 OMF/MZ 路径。
- 不修改宪章、ADR-0219 的非目标；16 位 OMF 的 32 位扩展不在本卡。

### 4. 被否决的方案与理由

- 16 位 COFF：用户选择 OMF。
- 自造 T16：失去 DOS 兼容性。
- 首批做 GRPDEF/LIDATA/COMDEF/32 位：范围过大。
- 用 DOSBox 做运行断言：外部依赖不可控，改用结构 Golden。

### 5. 验证方式

- 单元：记录字节 Golden、校验和、索引越界、LEDATA 分块、FIXUPP
  偏移/PC 相对、MZ 头与栈、COM 约束、损坏输入诊断。
- e2e：汇编 → 链接 → Python 解析 MZ/COM 头与镜像，核对入口、
  段、栈与修正后的字节；所有宿主运行，不需要 DOS。
- 有 NASM 时交叉验证其 `-f obj` 产物；缺失 SKIP 77。
- 全量 Debug/Release ctest 与四项文档门禁。

### 批次 2 方案（2026-12-11 增补，ADR-0223 D7/D8）

1. **改动点与文件**
   - `src/lang_parser.c` / `lang_parser.h`：`--syntax nasm` 下把 `SEG`
     解析为一元运算；新增 nasm 表达式入口。
   - `src/lang_asm_parse.c`：nasm 方言选用带 `SEG` 的表达式入口。
   - `src/lang_asm_eval.c`：`eval_write` 增加重定位类型提示；
     `SEG` 对可重定位符号产出 `LANG_R_SEG16`，仅 OMF 接受。
   - `src/lang_asm_encode.c` / `lang_asm_data.c`：`mov r16, SEG sym` 与
     `dw SEG sym` 按提示发射段重定位（字段必须 16 位）。
   - `src/lang_obj.h`：新增内部类型 `LANG_R_SEG16`。
   - `src/lang_obj_omf.c`：`FIXUPP` 写 LOC=2（M=1、FRAME=5、无目标
     位移），段目标 `0x54`、外部 `0x56`，字段写 0。
   - `src/link/link_internal.h`：新增 `LINK_R_SEG16`。
   - `src/link/link_omf.c`：解析 LOC=2 并登记段重定位；布局后回填
     目标节段号；`.COM` 报 `LK028`。
   - `src/link/link_mz.c`：写 `e_crlc`/`e_lfarlc` 与重定位表项，头按
     paragraph 扩展。
   - 测试与文档见白名单。
2. **取向**：复用 `LinkImage`/`LinkReloc`；段值 = 目标节 `rva / 16`；
   MZ 表项 `{段内偏移, 所在节段号}`；不引入新诊断码（`LK026`/`LK028`
   沿用）。
3. **兼容性与影响面**：批次 1 的 ABS16/PC16 字节不变；`SEG` 解析只在
   `--syntax nasm` 生效，其他方言与格式不变；MZ 头从固定 0x200 变为
   「至少 0x200、按表扩展」，无重定位时产物字节不变。
4. **被否决的方案**：把 `--syntax masm` 放开到 OMF（CLI 契约与 ROM
   语义牵连大）；用固定 0 表示段值（DOS 装入段未知，必然错）；在
   `.COM` 里编码段修正（单段也拿不到装入段）。
5. **验证方式**：厂商 oracle 用 NASM `-f obj` 的 `C8 .. 54/56` 形态；
   单元测试覆盖字段写 0、LOC=2 解析、MZ 表项与头部扩展、COM 拒绝；
   e2e 多段夹具核对 `e_crlc`、表项和回填值（期望值 = 节 `rva/16`）。

## 白名单

- `src/lang_obj_omf.c`、`src/lang_obj.h`、`src/lang_obj_internal.h`
- `include/tatum/tatum.h`、`src/cli_args.c`、`src/outfile.c`
- `src/lang_run.c`、`src/lang_asm.c`、`src/lang_asm_internal.h`
- `src/lang_asm_directive.c`、`src/lang_asm_eval.c`、`src/lang_asm_encode.c`
- `src/lang_asm_output.c`、`src/lang_asm_symbol.c`、`src/lang_asm_parse.c`
- `src/lang_parser.c`、`src/lang_parser.h`（nasm 方言的 `SEG` 一元运算）
- `src/link/link_omf.c`、`link_mz.c`、`link_internal.h`、`link_main.c`
- `src/diag_codes.def`、`src/diag_codes_table.h`、`src/CMakeLists.txt`
- `tests/unit/test_link_omf.c`、`test_lang_omf.c`、`tests/unit/CMakeLists.txt`
- `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_*.asm`
- `tests/CMakeLists.txt`、`tests/test-cases.cmake`
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-object-files.md`、`docs/design-linker.md`、`docs/testing.md`
- `docs/syntax-v0.1.md`（nasm 方言 `SEG` 运算符）
- `docs/05-high-level-design.md`、`docs/09-operations.md`、
  `docs/guide-user-manual.md`
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/diagnostics.md`、`docs/test-cases.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- OMF `FIXUPP` 位域与索引语义容易写反；以 NASM 产物与字节 Golden 双重核对。
- MZ 重定位表首批为空，多段程序的段基址装载需第二批；文档必须写明。
- 现代宿主无 DOS 运行环境，只能结构验证；不得以结构通过冒充运行通过。

## DoD

- [x] ADR-0223 `Accepted`，本卡 `Confirmed`
- [ ] 先写失败测试并记录命令与失败数
- [x] `tatum -f omf` 能产出可被自研链接器读取的 OMF
- [x] `tatum-link` 能产 MZ EXE 与 `.COM` 并通过结构 Golden
- [x] DOSBox 0.74-3 实测 MZ（含 `SEG`）与 `.COM` 输出正确
- [x] 批次 2：`SEG` 段基址修正与 MZ 重定位表通过结构 Golden
- [x] 全量 Debug/Release ctest 与文档门禁通过
- [x] 无新增编译警告，未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- **批次 2 实际改动**
  - `src/lang_parser.c`/`.h`、`src/lang_asm_parse.c`：新增 nasm 方言
    表达式切片，只把 `SEG` 解析为一元运算（`type/length/size` 仍限
    masm）。
  - `src/lang_asm_eval.c`：`eval_write` 新增 `uint32_t *reloc_hint`
    出参；`SEG` 对绝对段返回段落常量，否则仅 OMF 产出
    `LANG_R_SEG16`；非 OMF 报 `AS282`；`reloc_type_supported` 接受
    OMF 的 `LANG_R_SEG16`。
  - `src/lang_asm_encode.c`、`src/lang_asm_data.c`：`mov r16, SEG sym`
    与 `dw SEG sym` 登记 `LANG_R_SEG16`，字段必须 16 位（否则
    `AS020`）；其余 5 处 `eval_write` 传 NULL。
  - `src/lang_obj.h`：`LANG_R_SEG16 = 1012`。
  - `src/lang_obj_omf.c`：`FIXUPP` 首字节 `0xC8|disp_hi`（M=1、
    LOCAT=2），本地段 `FixDat=0x54`、外部 `0x56`，无目标位移；
    LEDATA 字段写 0。与 NASM 3.02 `-f obj` 实测同形。
  - `src/link/link_internal.h`：`LINK_R_SEG16`。
  - `src/link/link_omf.c`：解析 `LOC=2`（要求 M=1、P=1，带目标位移
    报 `LK026`），回填目标节 `rva/16`；`.COM` 报 `LK028`。
  - `src/link/link_mz.c`：写 `e_crlc`/`e_lfarlc=0x1C` 与表项
    `{段内偏移, 所在节段号}`；表超出 `0x200` 时按 paragraph 扩展头。
    `.COM` 文件不带 0x100 前缀（DOS 自己装到 `PSP:0x100`），仅绝对
    16 位值 `+0x100`；DOSBox 实测修正。
  - 测试：`test_lang_omf` 43→50、`test_link_omf` 330→501；
    `dos_omf_e2e` 新增 `omf16_seg.asm`。
- **偏离项**
  - 本批次实现与测试同轮完成，未留下纯红阶段的失败命令/失败数记录；
    以 NASM `-f obj` oracle 与单测覆盖替代。DoD 对应项保持未勾。
  - `design-linker.md` 旧文写「外部 PC 相对在批次 1 报 `LK026`」，
    与实现及 ADR-0223 D3 不符；本次按 ADR 更正为支持。
  - 未提交改动，等待授权。
