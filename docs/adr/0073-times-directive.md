---
title: 引入 times 伪指令与 $$ 段首偏移：让布局按当前位置反算重复次数
adr_id: ADR-0073
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0073 引入 `times` 伪指令与 `$$` 段首偏移

- **状态**：Accepted（funnyddq 2026-11-22T23:27+08:00 选定「开卡：加 `times`」；
  同日按 TC-107 实现完毕。语言可见行为变更，按 `process/change-control.md` §5
  属 L2。D7 在实现时修正——原写「清单按展开后逐条记」，实际一条源语句必须
  对应一条清单记录，改为「记一行、类别跟随 body」，见 D7）
- **日期**：2026-11-22
- **影响范围**：`src/lang_lexer.c`（`$$` 记号）、`src/lang_parser.c`（`times`
  前缀）、`src/lang_asm.c`（布局期计数求值、重复编码、清单与 xref）、
  `src/diag_codes.def`（新码）、`docs/diagnostics.md`（生成）、
  `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/guide-user-manual.md` §9.3、
  `docs/03-requirements.md`（FR-102）、`tests/`
- **相关**：ADR-0065（xref 访问分类，其数据表已预留「`times` 计数里的符号记
  `A`」）、ADR-0068（收窄点与 critical 概念的最近邻）、ADR-0039（多错误恢复）、
  ADR-0027（`org` 参与绝对地址求值）

## 1. 背景

### 1.1 引导扇区是最小复现

IBM PC 的引导扇区要求产物**恰好 512 字节**、末两字节是 `55 AA`。NASM 的标准
写法靠「按当前位置反算填充量」：

```asm
    times 510 - ($ - $$) db 0
    dw 0xAA55
```

这不是语法糖。`510 - ($-$$)` 让填充量由「已经写了多少字节」决定，所以增删
代码时签名自动跟着走。TB 级工程里同一手法还用于结构体填充、页对齐表、
固件映像的分段定位。

### 1.2 现状四处都堵着

用户实测（2026-11-22T23:15+08:00，`build/bin/tatum.exe`）：

| 写法 | 结果 | 卡在哪 |
| --- | --- | --- |
| `times 4 db 0` | `PA006: unexpected token 'db' after expression` | **没有 `times` 伪指令**，`times` 被当普通标识符 |
| `db $$` | `PA006: unexpected token '$' after expression` | **没有 `$$`** |
| `resb 510 - $` | `AS129: resb count must be a constant expression` | 预留计数只认纯常量 |
| `align 510` | `AS135: align argument must be a positive power of two` | 对齐只认 2 的幂 |

`$` 本身是**有**的，且求值正确：`bits 16` 下 `db 0xAA` 之后写 `dw $`，产物是
`AA 01 00`（`$` = 1）；`dq $` 是 `AA 01 00 03 00 00 00 00 00 00 00`（`$` = 3）。
所以缺口不是「没有当前偏移」，而是「预留计数不让它进来」与「没有段首符号」。

`docs/guide-user-manual.md` §9.3 已把这条差异登记为「不支持 `$` 作 `resb`
计数，手算常量」，`times` 那行写的是「不存在（用 `#repeat` 或 `resb`）」。

### 1.3 手算能出产物，但布局不自洽

把填充量写成常量是能工作的：

```asm
bits 16
org 0x7C00
#const USED = 25
start:
    cli
    ...                  ; 25 字节代码
resb 510 - USED
dw 0xAA55
```

实测 **512 字节**，末两字节 `55 AA`，产物可直接引导。问题在维护：把
`mov ah, 0x0E`（2 字节）改成 `mov ax, 0x0E01`（3 字节），总长变成 **513
字节**，签名落到偏移 511–512。BIOS 只认 510 的两个字节，这份映像**不再
可引导**，而编译器不会提示任何异常——`USED` 是常量，它没有理由怀疑。

`times 510-($-$$)` 的全部价值就在这里：**布局自我约束**，代码长度变化自动
传导到填充量。缺了它，任何「产物必须有固定尺寸」的场景都退化为人工数数。

## 2. 决策

### D1 引入 `times <count> <statement>`，前缀式

语法与 NASM 对齐：`times` 后接一个计数表达式，再接**一条**语句（数据伪指令
或指令）。`times 4 db 0` 产出 4 字节 0，`times 3 nop` 产出 3 个 `90`。

`times` 是**语句前缀**，不引入新语句类别：`start: times 3 nop` 合法（标签
属于整条语句），`times 2 start: nop` **不合法**（D5）。

### D2 引入 `$$`：当前节的起始偏移

`$$` 的值 = 当前节的基址：

| 格式 | `$` | `$$` | `$-$$` |
| --- | --- | --- | --- |
| `bin`（无 `section`） | `org` 基址 + 当前拼接偏移 | `org` 基址 + 该节拼接起始 | 节内偏移 |
| `bin`（`section` ≥2 个） | 同上 | 该节拼接起始的绝对偏移 | 节内偏移 |
| 对象格式 | 节内偏移 | `0` | 节内偏移 |

判据是清单的既有口径（`syntax` §9.3：「地址列 = `org` 基址 + 文件拼接偏移
（flat binary）或 0（elf64）」）——`$$` 不引入新算法，只是把「节基址」这个
中间量暴露成符号，`$-$$` 恒等于节内偏移，与 NASM 同义。

`$$` 只在汇编期存在，pp 阶段没有（与 `$` 一致，`EX007`）。

### D3 计数是 critical expression：必须布局期可求值

`times` 的计数在**布局期**（第一趟，定地址的那一趟）求值，只允许依赖：

- 字面量与常量（`#const` / `%assign` 折出的数值）；
- `$`（本条语句的起始偏移）与 `$$`；
- **本语句之前**已定义并已定址的标签。

拒收：前向引用（`times later - $$ db 0`，`later` 在后面）、未定义符号、
外部符号、需要重定位的值。理由是 Tatum 的布局是单遍推进——放置这条语句时
必须知道它占多少字节，否则它之后所有地址都是猜的。

这条与 NASM 的 critical expression（手册 §crit）同义：NASM 也拒绝
`times (label-$) db 0`（`label` 在后），并把 `times` 的参数列为关键表达式。

新增诊断码两个（编号以 `src/diag_codes.def` 实际下一个可用为准，此处按
现状写作 `AS242`/`AS243`）：

| 码 | 级别 | 文案要点 |
| --- | --- | --- |
| `AS242` | error | `times` 的计数在布局期不可求值，指出是哪个符号没有定址（前向引用与未定义共用一码，修复动作相同：把定义移到前面，或改成常量） |
| `AS243` | error | `times` 的计数为负（`-3`），提示「重复次数不能为负」 |

### D4 边界：0 合法、负数报错、上限共用 `--max-rep`

- `times 0 db 0` 合法，产出 0 字节（这让 `510-($-$$)` 在恰好填满时不报错）；
- 负数 → `AS243`；
- 上限复用 `--max-rep`（`EX042` 的既有语义，`while`/`#repeat`/`#for` 共用），
  `times 1000000000 db 0` 撞上限即中止，不先分配内存。

### D5 body 限定为「一条可重复语句」

允许：数据伪指令（`db`/`dw`/`dd`/`dq`/`resb`/`resw`/...）、指令。

拒绝（第一版均报 `AS242` 或专门的语法错误）：带标签的语句、段切换
（`section`）、位置指令（`org`/`align`/`bits`/`cpu`）、嵌套 `times`
（`times 2 times 3 db 0`）。理由：这些要么重复后语义不成立（同名标签定义
多次、节被切 N 次），要么让 critical 判定的诊断失去指向。NASM 允许其中
一部分，但没有任何已知源依赖它。

### D6 `resb` 的计数规则不变

不因为 `times` 出现而放宽 `AS129`。`resb N` 仍是「预留 N 个元素、不写字节」，
计数必须纯常量；`times N db 0` 是「写 N 个零字节」。两者在 `bin` 下都增大
文件，在对象格式下分属 `.bss` 与 `.data`，混作一谈会让「预留」这个词失去
意义。放宽 `AS129` 是另一条独立提案（见 §3 方案 B）。

### D7 清单记一行，语句类别跟随 body

- 清单：`times 3 nop` 记 **1 行**（`times` 是语句前缀，一条源语句对应一条
  清单记录），字节列是该行展开后的全部字节（`90 90 90`）。这与 ADR-0060
  的「stmts 按语句计」一致；按展开后逐条记会让一条源语句变成三行，反过来
  破坏清单与源码的行对应关系。
- 语句类别（`LstRec.kind`）**跟随 body**：`times 3 nop` 记为 `INSN`、
  `times 4 db 0` 记为 `DATA`，于是 `stmts − insns − data` 的口径保持自洽
  （一条源语句只占一格），且 stats 里的 `insns`/`data` 仍是「语句条数」而
  不是「展开后的元素个数」。
- xref：计数里出现的符号按 **`A`**（只取地址不访存）记入，这与 ADR-0065
  数据表里已有的「`times`/`org`/`align`/`%rep` 计数里的符号 → `A`」一致。

### D8 `times` 是上下文关键字，不无条件占号

只在**语句起始位置**且后接表达式时按伪指令前缀解析。因此：

- `times: db 1` 仍是名为 `times` 的标签；
- `db times`、`mov ax, times` 仍按符号解析（未定义就报未定义）；
- 既有源不需要迁移——只要不把 `times` 当语句起始的伪指令用，语义一字不变。

### D9 明确不做

- `times` 的计数出现在 pp 阶段（`%if times ...`）——`times` 是布局期概念，
  pp 只认自己的常量；
- 与 `%rep` / `#repeat` 的互相嵌套（`%rep 2 times 3 db 0` 能work，因为
  `%rep` 先把 `times 3 db 0` 复制成两行，这是自然结果，不作为契约）；
- `dup` 风格的 `db 4 dup(0)` 别名（`resb` 已覆盖，且语法族不同）。

## 3. 替代方案

**方案 B：只放宽 `AS129`，让 `resb`/`resw` 的计数吃布局期表达式。**
最小切口——不引入 `times`、不引入 `$$`，写 `resb 510 - ($ - start)` 即可
（用段首标签替代 `$$`）。未选的原因有两个：一是语法与 NASM 差得远，用户从
NASM 迁过来的源仍要改；二是 `resb` 是「预留」语义，让它的计数依赖当前
偏移，等于把 `.bss` 的大小变成布局的函数，与「预留不写字节」的定义缠在
一起。方案 B 可以作为后续补丁独立评估，与 D1 不冲突。

**方案 C：外部补齐工具**（先汇编出 `.text`，再用脚本 pad 到 512 并写签名）。
失去单命令闭环，且「固定尺寸」从语言契约退化成构建脚本约定，不做。

**方案 D：只做 `times`、不做 `$$`。** 那样 `510-($-$$)` 仍写不出来，只能
`times 510-($-start) db 0`（要求 `start` 恰在节首）。用户明确要的是
`times 510-($-$$)` 能直接跑，所以 `$$` 必须一起给。

## 4. 风险

- **新关键字**：缓解见 D8。回归面是「以 `times` 开头且后接表达式的语句」——
  这种语句在现有语法下本来就是错的（`times 4 db 0` 现在报 `PA006`），不会
  把能跑的源变红。
- **critical 判定的诊断质量**：这是 `01.asm` 那类「报错位置看不懂」的同族
  问题。`AS242` 必须说出「哪个符号没有定址」，不能只说「不是常量」。
- **大计数**：`times 0x100000000 db 0` 若先分配后检查会 OOM。实现必须
  先判上限（`--max-rep`）再编码，且分块写入而非一次性构造缓冲。
- **`$$` 与 `org` 的交互**：`org` 必须是第一条汇编语句（既有约束）。若将来
  允许 `org` 后置，`$$` 的语义要重新定义——本条不涉及，但要在实现时留注释。

## 5. 测试口径

| 用例 | 期望 |
| --- | --- |
| `times 4 db 0` | 4 字节 `00 00 00 00` |
| `times 3 nop` | 3 字节 `90 90 90` |
| `times 510-($-$$) db 0` + `dw 0xAA55`（代码 25 字节） | **512 字节**，末两字节 `55 AA` |
| `times 0 db 0` | 0 字节，rc=0 |
| `times -1 db 0` | `AS243`，rc=1 |
| `times later-$$ db 0`（`later` 在后） | `AS242`，rc=1 |
| `times 2 lbl: nop` | 语法错误，rc=1 |
| `times 2 times 3 db 0` | 语法错误，rc=1 |
| `times 3 nop` 的清单 | 1 行、字节 `90 90 90`、类别 `INSN`（D7） |
| 与 NASM 逐字节对拍 | 同一份 MBR 源，产物与 `nasm -f bin` 完全一致 |

判据自检要求：把「计数必须布局期可求值」的判断改成「任何表达式都接受」后，
`times later-$$ db 0` 必须红；把上限判断去掉后，大计数用例必须超时或被 OOM
挡住（说明护栏真的在起作用，而非碰巧没触发）。

## 6. 实现记录（2026-11-22）

- `src/lang_ast.h` / `src/lang_ast.c`：新增 `LANG_EXPR_SECBASE`（`$$`）。
- `src/lang_parser.c`：`parse_atom` 按「相邻两个 `$`」识别 `$$`——词法器把
  每个 `$` 切成独立标点，所以判据是 `peek(1)` 也是 `$`；新增
  `lang_parse_expr_prefix()`，解析一个**前缀**表达式并返回消耗的记号数
  （`lang_parse_expr_tokens` 要求吃完整个切片，`times` 需要「在语句内部找
  分界」，两者不能共用）。
- `src/lang_asm.c`：
  - `asm_stmt_inner()` 拆成「剥标签 + `asm_body()`」两层，`times` 分支对同一
    段 body 反复调用 `asm_body()`；第一趟/第二趟的区分仍在 `asm_body` 内部，
    `times` 不重复判断。
  - `asm_times()`：布局期求值；`first_unresolved()` 在求值前扫表达式，把
    前向引用与未定义统一报 `AS242` 并点名符号（不让它落到 `asm_eval` 的
    `AS012`，那条文案丢掉了「布局期」这层约束）；负数与超上限报 `AS243`；
    body 白名单拒收位置类伪指令、嵌套 `times` 与带标签 body。
  - eval 的两处（标量求值、带 refs 的求值）补 `SECBASE`；`expr_has_symbol()`
    把它计入「引用符号」，于是 `align $$` 仍按「必须是常量」拒绝。
  - `Asm.max_rep` 字段 + `asm_init(..., max_rep)` 参数，值来自
    `LangAsmOptions.max_rep`（0 表示用 `TATUM_DEFAULT_MAX_REP`）。
- `src/lang_run.c`：主路径把 `opt->max_rep` 传进 `aopt`；交互式路径（
  `tatum-dbg`）不设，走默认。
- `src/diag_codes.def`：`AS242`（error）、`AS243`（error）；
  `docs/diagnostics.md` 重生成（446 码 / 665 调用点，覆盖率 665/665）。
- 测试：`tests/unit_tests.py` 的 `TestTimes`（17 条）；golden
  `golden_times_mbr`、`golden_times_mbr_grow`、`golden_times_forward_ref`。

验证（2026-11-22T23:5x+08:00）：两份 MBR 源与 `nasm -f bin` **逐字节相同**；
`times_mbr_grow` 把 2 字节指令换成 3 字节后产物仍是 **512 字节**、签名仍在
偏移 510（手算常量版本在这里会变 513）；判据自检——把
`golden_times_mbr_grow.hex` 改一个字节即判红。
