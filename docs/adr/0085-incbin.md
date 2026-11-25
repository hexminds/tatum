---
title: NASM incbin 读入外部二进制文件
adr_id: ADR-0085
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0085 NASM `incbin` 读入外部二进制文件

- **状态**：Accepted（2026-11-24；按 ADR-0074 §4.2 的剩余缺口优先级，
  TC-120 收口后接 `incbin`）
- **日期**：2026-11-24（TC-121）
- **影响范围**：`src/lang_asm.c`、`src/lang_asm.h`、`src/lang_run.c`、
  `src/preproc.c`（`%ifdirective` 名字表）、`src/diag_codes.def`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`
  与文档。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0054（取证层级）、
  ADR-0078（`%ifdirective` 答的是本实现能力）、ADR-0073（`times` 语义）

## 1. 背景

`nasm_syntax_matrix` 的 `incbin` 仍是 `gap:`：

```asm
bits 16
incbin "payload.bin"
```

NASM 3.02 把文件字节原样写入当前节；Tatum 报 `AS121`（unsupported
instruction）。这是 ADR-0074 §4.2 登记的未支持项，也是 roadmap P16 里
`incbin` 之后只剩 `global sym` 与 8/16 位浮点两项之前的优先缺口。
`incbin` 是嵌入固件、位图、字库数据的唯一手段，没有等价的预处理替代。

## 2. 实测事实

### 2.1 取证口径

- 参考实现：NASM version 3.02 compiled on Jun 28 2026（`nasm-3.02-50-gfbdc88565`
  源码树）；`nasm -f bin` 逐字节读回。
- 源码：`asm/assemble.c` 的 `I_INCBIN` 分支、`asm/parser.c` 的形参与
  `critical` 求值、`macros/standard.mac` 的 `%imacro incbin 1-2+.nolist 0`
  （展开为 `%? %depend(%pathsearch(%1)),%2`）。
- 另有一组 18 条本地探针（不进门禁）覆盖边界，结果与 NASM 源码一致。

### 2.2 逐字节样本（`-f bin`，`payload.bin` = `00 01 … 0f`）

| 源码 | NASM 3.02 输出 |
| --- | --- |
| `incbin "payload.bin"` | `00 01 02 … 0f`（整文件） |
| `incbin "payload.bin", 1` | `01 02 … 0f`（跳过前 1 字节） |
| `incbin "payload.bin", 1, 2` | `01 02` |
| `incbin "payload.bin", 0, 0` | 空 |
| `incbin "payload.bin", 99` | 空（skip 越过 EOF 不报错） |
| `incbin "payload.bin", 14, 99` | `0e 0f`（count 夹到剩余长度） |
| `X equ 2` + `incbin "payload.bin", X, X+1` | `02 03 04`（表达式可求值） |
| `times 2 incbin "payload.bin", 1, 3` | `01 02 03 01 02 03` |
| `-I sub` + `incbin "inc.bin"`（文件在 `sub/`） | 找到并读入（标准宏里的 `%pathsearch`） |
| `incbin "nope.bin"` | error `unable to get length of file` |
| `incbin "payload.bin", -1, 2` | error `unable to seek on file` |
| `incbin "payload.bin", 1, -2` | error `out of memory!`（NASM 的临界错误） |
| `incbin` / `incbin 123` | error（宏参数个数 / `%pathsearch` 需要文件名） |
| `incbin "payload.bin", "x"` | error `second parameter is non-numeric` |
| `incbin "payload.bin", 1, 2, 3` | error `more than three parameters` |

NASM 把 skip/count 标为 `critical`，第一趟就必须求值（未定义符号直接
报错），与 `db` 的宽松求值不同。

## 3. 决策

- **D1 作用面**：只在 `--syntax=nasm` 下接受 `incbin`；Tatum 默认方言仍
  报 `AS121`，ADR-0074 D3「默认方言一字不改」的边界不变。
- **D2 语法**：1–3 个操作数。第一个必须是**字符串常量**（解码后作文件
  名，引号与转义沿用 `decode_quoted()`，即 ADR-0069 的三引号口径）；
  第二、第三个是**布局期可求值**的数值表达式，分别为 skip 与 count。
  缺参、非字符串、非数值、超过三个参数统一报新码 `AS250`。
- **D3 数值口径**：skip/count 以 `int64_t` 求值；负数按新码 `AS251`
  拒收（NASM 自身的负 skip 报 seek 错、负 count 直接 OOM，两者都是
  实现事故而非可用语义）。skip ≥ 文件长度时写 0 字节；count 省略时
  取剩余长度，count 大于剩余长度时夹到剩余长度。所有裁切在**布局期**
  完成，第一趟只累加长度，第二趟才读文件写字节。
- **D4 文件查找**：先按字面路径打开（进程 CWD），失败再依次尝试
  `-I` 目录。路径解析需要把 include 目录从 `TatumOptions` 传到
  `LangAsmOptions` 再到 `Asm`；这是新增的汇编侧选项，不改变 CLI。
- **D5 与 `times` / `struc` / nobits 的关系**：`incbin` 不进
  `times_body_forbidden()`，由既有 `asm_times()` 重复分派（每次重复
  重新读文件，与 NASM 一致）；在 `struc` 定义内按 `AS247` 拒收（会产出
  字节）；在 nobits 节内按 `AS126` 拒收。
- **D6 `%ifdirective`**：`ASM_DIR_NAMES[]` 加入 `incbin`，使
  `%ifdirective incbin` 从 0 转 1（能力变化，ADR-0078 D2 的同源约束）。
- **D7 诊断**：新增 `AS250`（语法）、`AS251`（负数/布局期不可求值）、
  `AS252`（打不开或读取失败）；`AS121` / `AS126` / `AS247` 复用。
  新码只增不改，由 `gen_diag_codes.py` 重生成码表。
- **D8 已知偏离**：Tatum 的 `incbin` 在汇编层读文件，不经过预处理器的
  `%pathsearch`/`%depend`，因此 `-M` 依赖输出**不**包含被嵌文件；
  相对路径按进程 CWD 解析，不按源文件目录解析。两者都登记为偏离，
  不伪装成 NASM 行为。

## 4. 替代方案

- **A 在预处理层实现标准宏**：照抄 NASM 的 `%imacro incbin`，靠
  `%pathsearch` + `%depend` 得到路径与依赖。否决：Tatum 的
  `--frontend=lang` 消费的是已展开文本，宏方案会让直接喂 lang 的输入
  无法使用 `incbin`；且文件大小/裁切仍要在汇编层做，等于两处实现。
- **B 两个方言都开放**：改 Tatum 默认方言的语言可见行为，推翻
  ADR-0074 D3 的边界，否决。
- **C 第一趟就把文件读进内存缓存**：省一次 I/O，但两趟之间文件可能
  变化，且让 `Asm` 持有大块字节缓冲、松弛轮复制成本上升；否决，按
  D3 每趟各读一次。
- **D 负 skip/count 照 NASM 报错**：NASM 的负 skip 是 seek 失败、负 count
  是 `out of memory!` 临界错误，都不是可用语义；按 D3 明确拒收更好。

## 5. 负面后果

- `LangAsmOptions` / `Asm` 各多两个字段，`asm_init()` 与 `relax_step()`
  的形参表变长；新增字段必须在 `asm_init()` 里显式初始化（栈上 `Asm`
  不 memset，此前 `equs` 与 `struc` 都在这里踩过）。
- 每趟读一次文件，`times N incbin` 读 N 次；超大文件在多次松弛下会
  重复 I/O。
- `-M` 依赖列表缺被嵌文件（D8），用户改了被嵌文件不会触发重新构建。

## 6. 复审触发条件

- 出现 `-M` 依赖漏掉 `incbin` 文件的实际构建事故 → 重开 D8，改为在
  预处理层注入 `%depend`。
- NASM 后续版本给 `incbin` 增加除 skip/count 之外的参数或改变负数口径
  → 重开 D2/D3。
- `%ifdirective incbin` 的宏矩阵用例出现 `diff` → 检查 D6 的名字表是否
  与 `asm_body()` 分派链再次漂移。

## 7. 风险与验证

- 矩阵：`incbin` 从 `gap:` 转 `same`；新增 skip、skip+count、count 为 0、
  skip 越界、count 越界、表达式、`times` 正例与缺参、非字符串、非数值、
  四参数、文件不存在负例（`nasm_err`）。
- 单测：逐字节断言上述样本；方言隔离断言 Tatum 方言仍 `AS121`。
- 回归：Debug/Release CTest、`tests/unit_tests.py`、`nasm_corpus_syntax`、
  `nasm_macro_matrix` 与七道文档门禁全绿；诊断码 480 → 483、覆盖同步。
