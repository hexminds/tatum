---
title: NASM `[map]` 映射文件在 --syntax=nasm 下支持
adr_id: ADR-0212
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0212 NASM `[map]` 映射文件在 `--syntax=nasm` 下支持

- **状态**：Accepted（2026-12-10 用户要求收口 `[map]` 缺口）
- **日期**：2026-12-10
- **影响范围**：`src/lang_asm.c`（白名单与分派）、
  `src/lang_asm_internal.h`（`Asm.map_*`）、`src/lang_asm_output.c`
  （`render_map`）、`src/lang_asm.h`（`LangAsmOptions` 的 `map` /
  `map_path_out` / `output_name`）、`src/lang_run.c`（写出映射文件）、
  `src/lang_asm_directive.c`（`asm_map`）、`docs/08-security-privacy.md`
  （源码可写文件）、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、
  `docs/adr/0074-nasm-syntax-mode.md` §4.2
- **相关**：ADR-0074（NASM 方言）、ADR-0208（方括号伪指令）、
  ADR-0210/0211（同批缺口）、TC-300（本卡）

## 1. 背景与问题

`[map]` 让 NASM 在汇编时输出映射文件（段布局与符号地址）。tatum 没有
映射产物，TC-294 起以 `AS277` 拒收并登记为缺口。NASM 3.02 实测
（2026-12-10）：

| 写法 | NASM 行为 |
| --- | --- |
| `[map]` | 摘要映射写到 **stdout** |
| `[map all]` | 摘要 + 段详情 + 符号写到 **stdout** |
| `[map f.map]` | 摘要写到文件 `f.map` |
| `[map all f.map]` | 完整映射写到文件 |
| 第二条 `[map ...]` | 不生效（第一份生效） |
| `[map a b c]` | 接受，多余记号忽略 |
| `[map "q.map"]` | 文件名按字面含引号，打不开则报错 |

映射内容是 NASM 自己的文本格式：`- NASM Map file -`、源文件/输出文件、
程序 origin、段摘要（Vstart/Start/Stop/Length/Class/Name），`all` 时
再加每段详情与按段分组的符号（Real/Virtual/Name）。

## 2. 决策

### D1 只接受方括号形式，只在 `--syntax=nasm` 下

`map` 加入 ADR-0208 白名单；裸写不新增分派。

### D2 形式与生效规则

- `[map]`：摘要 → stdout；
- `[map all]`：完整映射 → stdout；
- `[map <file>]`：摘要 → 文件；
- `[map all <file>]`：完整映射 → 文件；
- 第一条 `[map]` 生效，后续忽略；多余记号忽略；
- 参数按原始记号文本使用，不剥引号（与 NASM 的实测一致）。

### D3 文本格式

沿用 NASM 的表格骨架，首行写 `tatum Map file`（不冒充 NASM）：

```
- tatum Map file --------------------------------------------------------------

Source file:  <源文件>
Output file:  <输出文件或 ->

-- Program origin -------------------------------------------------------------

%08X

-- Sections (summary) ---------------------------------------------------------

Vstart            Start             Stop              Length    Class     Name
...（每段一行，Vstart/Start/Stop 为 org + 文件偏移，Length 为段大小）

-- Sections (detailed) --------------------------------------------------------
（仅 all：每段 class/length/start/align/follows/vstart/valign/vfollows）

-- Symbols --------------------------------------------------------------------
（仅 all：按段分组，Real 与 Virtual 都取 org + 文件偏移 + 符号偏移）
```

- `class`：`progbits` / `nobits`（按段的 `LANG_SEC_NOBITS`）。
- `align`/`valign`：只有显式 `align=` 时打印数值，否则 `not defined`；
  `follows`/`vfollows` 暂不支持，固定 `not defined`。
- 符号跳过 UNDEF（`section < 0`）与节符号（`section_sym`）。
- 与 NASM 的差异（首行、缺失属性、虚地址口径）属于本产物定义，
  Golden 用例以本文为准。

### D4 分层：汇编器只产文本，CLI 负责写文件

`lang_asm` 不做文件 I/O。`LangAsmOptions` 新增：

- `SBuf *map`：非 NULL 时收集映射文本（仅当源码出现 `[map]`）；
- `const char **map_path_out`：非 NULL 时写回目标路径，`NULL` = stdout；
- `const char *output_name`：表头的输出文件名，`NULL` 记作 `-`。

`lang_run.c` 在目标文件与清单写出之后调用既有
`outfile_write_text`；写失败按既有输出错误路径失败。目标文件也是
stdout 时，映射文本排在其后（与 NASM 一样无法与二进制分离，文档写明）。

### D5 安全边界

`[map]` 让源码指定一个写文件路径，这是新增的源码级文件写能力，与
NASM 一致。路径按当前工作目录解析，不改变 tatum 的权限边界；在
`docs/08-security-privacy.md` 记入「源码被视为可信输入，映射路径由
用户负责」。不提供删除/覆盖保护，与目标文件写出同一口径。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 接受 `[map]` 但不写文件 | 静默丢失用户请求；ADR-0208 §3 已否决「无操作接受」 |
| 只支持文件形式，无文件名的 `[map]` 报错 | NASM 接受并写 stdout，会制造新的拒收差异 |
| 在 `lang_asm` 内直接 `fopen` 写文件 | 汇编器是纯函数层，单元测试与库调用方不需要文件系统副作用 |
| 复刻 NASM 首行与全部虚地址字段 | tatum 没有 vstart/valign/follows 概念，写假值比写 `not defined` 更误导 |
| 每条 `[map]` 都写一份 | NASM 实测只有第一份生效；跟随实测 |

## 4. 后果

**正面**

- `[map]`/`[map all]` 及文件形式可用，最后一个方括号缺口关闭。
- 映射与清单共用布局数据，不新增第二套地址算法。

**负面**

- 新增一个用户可见产物；格式与 NASM 有已声明差异（首行、虚地址字段）。
- 源码获得写文件能力，安全文档需要更新。
- 目标与映射同为 stdout 时输出会混合，只能文档约定顺序。

## 5. 复审触发条件

- 需要与 NASM 映射逐字节对拍，或引入 vstart/valign/follows；
- 需要多份 `[map]` 或映射路径的沙箱约束；
- 对象格式的 Virtual 地址有独立语义需求。

## 6. 依据

- NASM 3.02 实测（2026-12-10）：见 §1 表格与 `[map all]` 的输出样本。
- `Section`/`LangObjSym` 布局：`src/lang_asm_internal.h`、`src/lang_obj.h`。
- 输出写入口：`lang_run.c` 的 `outfile_write_text`（与清单同路径）。
