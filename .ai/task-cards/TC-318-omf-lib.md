---
card_id: TC-318
title: 16 位 OMF Microsoft Library 按需拉取
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-317
related_inv: [INV-01, INV-02, INV-03, INV-05]
---

# TC-318 16 位 OMF Microsoft Library 按需拉取

## 目标

- `tatum-link` 能读 Microsoft Library（`!<arch>` 归档）容器，按未定义
  符号只拉取需要的 16 位 OMF 成员；迭代到不动点。
- OMF 分支接受 `-l <name>` 与 `-L <dir>`；`-l` 参数含路径或以 `.lib`
  结尾时按路径打开，否则在搜索目录中找 `<name>.lib`、`<name>`。
- 不支持/损坏的库报新 `LK029`，被拉取的非 OMF 成员报 `LK030`；不带
  `-l` 的既有 OMF 链接字节零变化。

## 依据

- ADR-0223 D14（本批次）、D1（记录子集）、D3（linker 输入与符号）、
  D5（诊断）
- 上游：TC-317 `278a94a`（16 位 OMF LIDATA 读写）

## 变更级别与理由

L2：新增一种输入容器格式（库文件）并改变 OMF 分支的 `-l` 语义（由
`LK009` 拒绝变为接受），属公共 CLI 契约与格式契约变化；按
`change-control.md` §1 需 `Accepted` ADR（ADR-0223 D14）与
`Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_lib.c`（新增）：解析归档头/成员头/长名表/两个链接
  成员，建符号→成员映射；提供 `link_lib_load_file`、`link_lib_load_mem`、
  `link_lib_free` 与 `link_lib_resolve_omf`（按需拉取）。
- `src/link/link_internal.h`：新增 `LinkLib`/`LinkLibMember` 类型与
  上述函数声明。
- `src/link/link_main.c`：OMF 分支放开 `-l`；新增 `resolve_omf_lib`；
  读库、拉取、释放的编排。
- `src/CMakeLists.txt`、`tests/unit/CMakeLists.txt`：把 `link_lib.c`
  加入 `tatum-link` 与链接器单测源集合。
- `src/diag_codes.def`：新增 `LK029`、`LK030`；`LK005` 文案加入静态库。
- `tests/unit/test_link_omf.c`：新增库容器与拉取用例（见 §5）。
- `tests/link/dos_omf_e2e.py`：新增 Python 库打包器与 `-l` e2e。
- `tests/test-cases.cmake`、`docs/test-cases.md`、`docs/diagnostics.md`
  （后两者为生成物）：同步说明、检查数与诊断文案。
- 文档：ADR-0223、`docs/adr/README.md`、`docs/design-linker.md`、
  `docs/05-high-level-design.md`、`docs/development-status.md`、
  `docs/development-log.md`。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- 容器：整文件读入内存；成员以 `(名, 数据指针, 长度, 头偏移, 已拉取)`
  表示。第一链接成员按大端解析（符号项数 + 成员头偏移 + 符号名），
  第二链接成员按小端解析（成员数 + 偏移 + 符号数 + 16 位 1 基索引 +
  符号名）；优先第二个，缺失回退第一个。偏移指向成员头起点。
- 拉取：`link_lib_resolve_omf(img, libs, n)` 反复扫描所有库的符号表，
  直到一轮没有新成员被拉取。只拉“镜像中 `sec == -1` 且 `!common`”
  的符号所在成员；成员只拉一次；拉取复用 `link_omf_load_mem`，成员名
  作为诊断文件名。
- 成员格式：首字节必须是 `0x80`（THEADR），否则 `LK030`；解析错误由
  OMF 读取器给出 `LK024`/`LK025`。
- CLI：`-l` 参数含 `/`、`\` 或以 `.lib` 结尾按路径；否则在 `-L`
  目录与当前目录中依次找 `<name>.lib`、`<name>`；找不到或读不了报
  `LK029`。
- 诊断：`LK029` 覆盖归档头、成员头终止符/大小、长名表偏移、字典成员
  偏移、成员数据越界、缺少链接成员；`LK030` 覆盖非 OMF 成员。

### 3. 兼容性与影响面

- 不带 `-l` 的 OMF 命令行走原路径，MZ/COM 字节不变；现有
  `-l`+OMF→`LK009` 的负例需同步改为“找不到库时 `LK029`”。
- COFF/ELF/Mach-O 的 `-l` 语义（DLL / 共享库 / dylib）不变。
- 新增两个诊断码只影响 `docs/diagnostics.md` 与用户可见文案；调用点
  计数随新增调用点变化。
- 单测源集合新增 `link_lib.c` 后，链接器单测二进制会多编译一个文件，
  不影响既有用例。

### 4. 被否决的方案与理由

- 把 `.lib` 当位置参数自动嗅探：与“对象文件直接传”混淆，且错误信息
  难以指向“库”；沿用 `-l` 与 `-L` 的既有外形更一致。
- 预加载整库所有成员：未引用模块的数据/符号会进入镜像，改变链接结果。
- 库内按 PUBDEF 自行扫描而不读链接成员：偏离 Microsoft Library 规范，
  也会把损坏字典隐藏成“能链”；字典缺失按 `LK029` 明确拒绝。
- 在库层解析 COFF/32 位 OMF 成员：与 16 位 OMF 链接无意义，报
  `LK030` 更清楚。
- 为入口符号强制拉取成员：DOS 程序的入口通常在主模块，`-e` 指向库
  成员属于罕见用法；需要时再用 `-u` 单独立项。

### 5. 验证方式

- 红（实现前）：新增单测因 `link_lib_*` 未定义无法编译，Python e2e 因
  `-l` 报 `LK009` 失败。
- 绿（单测）：库容器用例覆盖
  1. 第二链接成员（LE）按需拉取：只拉定义 `foo` 的成员，定义 `unused`
     的成员不拉（`img.n_inputs` 与节数锁定）；
  2. 迭代：被拉成员引用 `bar`，同一库的后续成员定义 `bar`，最终
     `n_inputs` 增加 2；
  3. 第一链接成员（BE）回退；
  4. 长名成员（`//` + `/<偏移>`）；
  5. 错误：坏魔数/截断/字典偏移非法/缺链接成员 → `LK029`，非 OMF
     成员 → `LK030`，被拉成员重复定义 → `LK004`。
- 绿（e2e）：把 `tatum -f omf` 的两个产物与一个未引用模块打包为
  `.lib`，分别用 `-l <路径>` 与 `-L <目录> -l <名>` 链接，断言 MZ 与
  直接传多个 `.obj` 的输出逐字节相同；未引用模块不进入镜像；损坏库
  报 `LK029`，COFF 成员库报 `LK030`。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/link/link_lib.c`（新增）、`src/link/link_internal.h`、
  `src/link/link_main.c`、`src/CMakeLists.txt`、`tests/unit/CMakeLists.txt`
- `src/diag_codes.def`
- `tests/unit/test_link_omf.c`、`tests/link/dos_omf_e2e.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/diagnostics.md`（生成）
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/05-high-level-design.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 归档偏移口径：成员偏移是“成员头起点”而不是数据起点；先用
  `llvm-lib` 产物核对字节，再写解析，避免整体偏 60 字节。
- 库符号大小写：现有 OMF 符号表精确匹配，库映射也精确匹配；不引入
  大小写折叠，避免与非库路径不一致。
- 拉取顺序不确定性：按库顺序 + 库内字典顺序扫描，结果确定；单测断言
  成员拉取数量而非内存地址。
- 既有负例变化：`-l`+OMF 的 `LK009` 断言改为 `LK029`（库不存在），
  属契约变化，需在 ADR/设计/测试说明中同步。

## DoD

- [x] ADR-0223 D14 `Accepted`（v0.9），本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败现象
- [x] 库容器读取（两个链接成员、长名、损坏路径）
- [x] 按需拉取（迭代到不动点、未引用成员不拉、非 OMF → `LK030`）
- [x] CLI `-l`/`-L` 接入 OMF；不带 `-l` 的既有输出字节零变化
- [x] 全量 Debug/Release ctest 与五项文档门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 新增 `src/link/link_lib.c`：归档头/成员头/长名表/两个链接成员解析，
  `LinkLib` 符号→成员映射，`link_lib_resolve_omf` 按需拉取；成员偏移
  按“成员头起点”处理（llvm-lib 实测）。
- `link_main.c` 放开 OMF 的 `-l`，新增 `resolve_omf_lib`（含路径或
  `.lib` 直接打开，否则 `-L` 目录与当前目录找 `<name>.lib`/`<name>`）。
- `diag_codes.def` 新增 `LK029`/`LK030`，`LK005` 文案加入静态库。
- 测试：`test_link_omf` 473 检查（5 组库用例 +61）；e2e 用 Python
  `build_ms_lib` 打包，`-l`/`-L` 与直接链接多个 `.obj` 逐字节相同。
- 偏离：只有一个 `/` 链接成员时无法按出现顺序区分第一/第二，改为先做
  第二（小端）结构探测再回退第一（大端）；已在 ADR D14 与本卡记录。
- 既有负例：`-l` + OMF 的 `LK009` 变为“库不存在报 `LK029`”。
- 验证：Debug/Release ctest 各 303/304，唯一失败为 `web_demo_smoke`
  300 秒超时（脚本自身 10/10 通过，属本机环境）；五项门禁通过。
- 提交：未提交（未获授权）。
