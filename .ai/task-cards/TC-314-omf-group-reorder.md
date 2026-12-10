---
card_id: TC-314
title: 16 位 OMF 组自动重排
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-313
related_inv: [INV-01, INV-02, INV-05, INV-06]
---

# TC-314 16 位 OMF 组自动重排

## 目标

- 含 `group` 的 OMF 链接不再要求用户手工保证组员节序；链接器在布局前
  自动把每个组的成员排成连续块。
- 非组输入字节零变化；`.COM` 与无组 MZ 不受影响。
- 组结构无效（成员越界/重叠）仍报 `LK027`。

## 依据

- [ADR-0223](../docs/adr/0223-omf-dos-linking.md) D10（批次 4）、D9
- 上游：TC-313（批次 3）已提交 `e1abb93`

## 变更级别与理由

L2：改变含组输入的最终段序与段基址，属语言可见的链接行为；按
`change-control.md` §1 需 `Accepted` ADR（ADR-0223 D10）。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_omf.c`：新增 `omf_reorder_groups()`，在
  `link_omf_layout()` 开头、连续性检查之前调用；组块排序、节数组重排、
  符号/重定位/组成员下标重映射。
- `tests/unit/test_link_omf.c`：把 `test_group_not_contiguous` 改为
  `test_group_reorder`，核对重排后的节序、RVA 与组成员；保留无组用例。
- 文档：ADR-0223（v0.5 D10）、ADR 索引、design-linker §16、guide、
  diagnostics（LK027 文案）、status、log、本卡与交接记录。

### 2. 取向

- 布局前做**物理重排** `LinkImage.secs`，而不是只改 RVA 分配顺序：
  `link_mz_build` 按节下标顺序写镜像与重定位表，物理重排让所有下游
  路径保持一致。
- 块划分：每个组一个块（成员按原下标升序），非组节为单节块；块按块内
  最小原下标升序。这样每个组连续，非组节相对顺序不变，但可能整体跨过
  某个组块。
- 重排后重建 `remap[old] = new`，同步符号 `sec`、重定位
  `target_sec`/`frame_sec`、组成员下标；入口在重排之后解析，不映射。
- 一个节只属于一个组（D9），块不重叠；若成员下标越界或组结构破坏，
  报 `LK027`，不尝试猜测。

### 3. 兼容性与影响面

- `img->n_groups == 0` 时函数立即返回，非组字节不变。
- 含组输入的段序、段基址、MZ 表项位置会变，属 ADR-0223 D10 的预期。
- `.COM` 只有单节，重排为恒等映射。
- `LK027` 不再由普通“组员不连续”触发，仅保留为组结构无效/其他布局
  失败；需同步诊断文案与用户手册。

### 4. 被否决的方案与理由

- 保持 `LK027` 让用户手排：普通 `.text/.data/.bss` 源无端失败，违背
  DOS 组的使用方式。
- 只按 RVA 顺序布局、不重排 `secs`：`link_mz_build` 仍按原下标写镜像，
  段基址与镜像位置会不一致。
- 在汇编器/writer 改节序：目标文件应按源顺序保持稳定，重排属于链接
  布局职责。
- 对重叠组做拆分：一个节只能属于一个组，拆分既无意义又会改语义。

### 5. 验证方式

- 单元：`test_link_omf` 构造 `code,data,bss,extra` 且组 = {data,extra}
  （原下标 1、3，不连续），断言布局成功、节序变为
  `code,data,extra,bss`、RVA 为 0/16/32/48、组成员重映射为 1/2。
- 回归：现有组 frame/组 target/跨模块 e2e 与全部无组用例不变。
- 全量 Debug/Release ctest 与文档门禁。

## 白名单

- `src/link/link_omf.c`
- `tests/unit/test_link_omf.c`
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/guide-user-manual.md`、`docs/diagnostics.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 重排后漏映射某条重定位的 `target_sec`/`frame_sec` 会静默错位；用
  组内引用与跨模块外部引用用例双重覆盖。
- MZ 表项位置随段序变化，e2e 的既有组用例期望值需确认是否仍成立
  （当前组的块序与原序一致，应为恒等）。

## DoD

- [x] ADR-0223 D10 `Accepted`，本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败数（`test_link_omf` 301 检查中 9 失败）
- [x] 组员不连续输入自动重排后布局成功，符号/重定位/组下标一致
- [x] 无组输入与 `.COM` 字节不变
- [x] 全量 Debug/Release ctest 与文档门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实际改动：
  - `src/link/link_omf.c` 新增 `omf_reorder_groups()`：组块 + 单节块排序，
    物理重排 `LinkImage.secs`，重映射符号 `sec`、重定位
    `target_sec`/`frame_sec` 与组成员下标；在 `link_omf_layout()` 开头调用。
  - `tests/unit/test_link_omf.c` 的 `test_group_not_contiguous` 改为
    `test_group_reorder`，断言新节序/RVA/组成员。
  - 文档：ADR-0223 v0.5 D10、ADR 索引、design-linker §16、guide、
    diagnostics（LK027 文案）、status、log、本卡与交接记录。
- 偏离项：无。含组 e2e 的块序与原序一致，期望值未变。
- 验证：Debug/Release ctest、文档门禁、`test_link_omf` 301 检查。
- 未提交：等待用户授权。
