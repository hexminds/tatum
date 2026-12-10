---
card_id: TC-315
title: 16 位 OMF COMDEF 公共符号
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-314
related_inv: [INV-01, INV-02, INV-03, INV-05, INV-06]
---

# TC-315 16 位 OMF COMDEF 公共符号

## 目标

- `tatum -f omf --syntax nasm` 接受 `common name size[:align]` 并写出
  `COMDEF(0xB0)`；引用公共符号的 16 位偏移与 `SEG` 走外部索引空间。
- `tatum-link` 解析 `COMDEF`：同一名字多个公共声明取最大 size 与最严
  对齐；真实定义（`PUBDEF`）优先；布局前把仍为公共的符号分配进专用
  BSS 输出节 `.common`。
- 非公共输入字节零变化；`.COM` 因多出 `.common` 节仍按单节约束报
  `LK028`。

## 依据

- [ADR-0223](../docs/adr/0223-omf-dos-linking.md) D11（批次 5）、D1/D3
- 上游：TC-314 已提交 `3124055`
- NASM 3.02 `-f obj` 实测：`common x 4` → `B0 01 78 00 61 04 01`；
  引用时 FIXUPP 外部索引 = 先 EXTDEF 后 COMDEF；COMDEF 记录类型是
  `0xB0`（不是 0x8E）。

## 变更级别与理由

L2：新增语言可见的 `common` 声明与链接期公共区分配，属新编码种类与
链接行为；按 `change-control.md` §1 需 `Accepted` ADR（ADR-0223 D11）。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_obj.h`：`LangObjSym` 增加 `common`、`common_size`、
  `common_align`；`LangObj` 无需新字段。
- `src/lang_asm_internal.h`：声明 `asm_common`。
- `src/lang_asm.c`：`asm_body` 分派 `common`；`times` 禁用表补 `common`。
- `src/lang_asm_symbol.c`：实现 `asm_common`（常量求值、范围/对齐校验、
  登记 symtab 与 `sym_order`）；`asm_validate_decls` 拒绝 common 与
  global/extern 同名。
- `src/lang_asm_output.c`：finalize 时把 common 三字段复制进 `LangObj`。
- `src/lang_obj_omf.c`：外部索引分两段（先 EXTDEF 后 COMDEF）；写
  `COMDEF`；引用公共符号沿用 0x56。
- `src/link/link_internal.h`：`LinkSym` 增加 common 字段；声明
  `link_sym_add_common`。
- `src/link/link_merge.c`：实现公共符号登记/合并；定义到来时清除公共。
- `src/link/link_omf.c`：解析 `COMDEF`、扩展外部索引空间、布局前分配
  `.common`。
- `src/diag_codes.def`：新增 `AS285`；`LK025` 文案去掉 COMDEF。
- 测试：`tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`、
  `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_common*.asm`。

### 2. 取向

- 组装器只服务 16 位近模型：`size` 取 1..65535，`align` 默认 1、必须是
  2 的幂且 `size % align == 0`（NASM 对非整除会静默截断，本仓报
  `AS285`）。编码用 NASM 实测的 `0x61`（near + 对齐字节）；
  `data type 0x62`（NASM `common x 4:0`）不支持，链接侧报 `LK025`。
- 外部索引空间固定「先全部 EXTDEF、后全部 COMDEF」，与符号声明顺序
  无关；`FIXUPP` 的 target 沿用合并序号，公共符号按外部目标（0x56）。
- 链接器把公共符号登记为「未定义 + common + size/align」，不在解析时
  分配；所有输入读完后、布局前统一分配，才能实现取最大/真实定义优先。
- `.common` 是专用 BSS 输出节（paragraph 对齐），追加在所有输入节之后；
  公共块按各自对齐占位，符号值 = 节内偏移。未引用公共照常分配。

### 3. 兼容性与影响面

- 不含 `common` 的输入：EXDEF 集合与顺序不变，字节零变化。
- `.common` 是新输出节：含公共的 MZ 段序/镜像长度/`SS` 会变化，属预期；
  `.COM` 多节时报 `LK028`。
- `LK025` 文案变化会影响 `docs/diagnostics.md` 生成物；`AS285` 新增一条。
- 公共符号的 16 位偏移以 `.common` 为 frame；需要访问公共区的程序必须
  用 `seg <common>` 装载 `.common` 段（不做自动并入 DGROUP）。

### 4. 被否决的方案与理由

- 解析时立即分配（ELF/COFF 现有做法）：无法取多个 `COMDEF` 的最大
  size/对齐，也无法让后到的真实定义替换公共区。
- 把公共塞进现有 `.bss`：`.bss` 可能不存在，且用户 `.bss` 不一定在
  DGROUP；隐式并入会改变既有节语义。
- 复刻 NASM 的非整除截断与 `:0` far common：静默丢字节，且 16 位近
  模型用不到 far；报错更安全。
- 用固定 `0x8E` 当 COMDEF：与 NASM 3.02 实测不符，`0x8E` 不是 COMDEF。

### 5. 验证方式

- `test_lang_omf`：构造含 common 的 `LangObj`，断言 `COMDEF` 记录体
  `01 78 00 61 08 02`（`common x 16:2`）、无 `EXTDEF`、`FIXUPP` 目标
  为 0x56 + 合并索引；EXTDEF 与 COMDEF 混排时索引先 EXTDEF 后 COMDEF。
- `test_link_omf`：两个模块同 name 公共（8/4 与 16/8）合并为 16/8；
  布局后 `.common` 大小 16、符号偏移 0、重定位回填 0；真实定义模块
  覆盖公共后不再建 `.common`；`.COM` 报 `LK028`。
- `dos_omf_e2e.py`：新夹具用 tatum 与 `nasm -f obj` 各汇编一次，链接
  后核对 MZ 头与镜像；断言 `COMDEF` 记录存在。
- 全量 Debug/Release ctest 与文档门禁。

## 白名单

- `src/lang_obj.h`、`src/lang_obj_omf.c`
- `src/lang_asm.c`、`src/lang_asm_internal.h`、`src/lang_asm_symbol.c`
- `src/lang_asm_output.c`
- `src/link/link_internal.h`、`src/link/link_merge.c`、`src/link/link_omf.c`
- `src/diag_codes.def`
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`
- `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_common*.asm`
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-object-files.md`、`docs/design-linker.md`
- `docs/guide-user-manual.md`、`docs/diagnostics.md`（生成）
- `docs/development-status.md`、`docs/development-log.md`
- `docs/test-cases.md`（生成）、`tests/test-cases.cmake`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 外部索引空间次序错位会让 FIXUPP 指向错符号；用「先 extern 后
  common」与 NASM 产物互操作双重覆盖。
- `.common` 作为新节改变 MZ 布局；e2e 断言镜像长度与段号需按新节序。
- 公共符号与真实定义同名时若未清除 common 标记，会重复占位；单元
  用例双向覆盖（先公共后定义、先定义后公共）。

## DoD

- [x] ADR-0223 D11 `Accepted`，本卡 `Confirmed`
- [ ] 先写失败测试并记录命令与失败数（偏离：实现先于测试写入，见下）
- [x] `common` 写出 `COMDEF`，引用走外部索引空间
- [x] 链接器合并公共、真实定义优先、`.common` 分配正确
- [x] 非公共输入字节不变；`.COM` 约束保持 `LK028`
- [x] 全量 Debug/Release ctest 与文档门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实际改动：按白名单全部落地；新增 `AS285`、`LK025` 文案调整、两个
  e2e 夹具；NASM `-f obj` 的 PUBDEF/EXTDEF/COMDEF/LEDATA/FIXUPP 记录逐
  字节一致。
- 偏离项：实现先于测试写入，未单独记录“红”阶段失败数；后续正确性批次
  仍先写失败测试。未做公共符号自动并入 DGROUP。
- 验证：`test_lang_omf` 79、`test_link_omf` 343、`dos_omf_e2e.py` 通过；
  Debug/Release ctest 各 304/304；check_docs、gen_test_docs --check、
  doc_version --check、check_context_budget（含 --boot）通过。
- 未提交：等待用户授权。
