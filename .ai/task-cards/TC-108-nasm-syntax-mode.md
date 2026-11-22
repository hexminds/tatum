---
card_id: TC-108
title: 落地 --syntax=nasm：NASM 词法、equ、section 属性、裸内存默认宽度与 align 填充
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
related_adr: [ADR-0074, ADR-0072, ADR-0069, ADR-0068, ADR-0073]
related_task: [TC-105, TC-106, TC-107]
related_inv: [INV-01]
---

# TC-108 落地 `--syntax=nasm`

## 目标

在 `--frontend=asm`（pp → lang）这条链上增加 NASM 方言，使**未经修改的
NASM 源码**能直接汇编，且产物与 `nasm -f bin|elf32|elf64` 逐字节相同：

- 入库语料 libjpeg-turbo SIMD 的 71 个可独立汇编文件从 **0/71 → 69/71**
  （余 2 个只差 `struc`，见「偏离项」，转后续卡）；
- 语法矩阵从 **22/46 → 47/52**（脚本已扩充到 56 条写法，5 条登记为已知
  缺口），且逐字节相同；
- 默认方言（`--syntax=tatum`）**行为一字不改**，280 条既有用例零迁移。

## 依据

- ADR-0074 D1–D7。词法规则以 NASM 3.02 源码为准：`include/nctype.h`
  （`NCT_IDSTART`/`NCT_ID`）、`nasmlib/nctype.c`（字符表）、
  `asm/stdscan.c`（`$` 歧义、`;` 注释）、`nasmlib/readnum.c` 与
  `include/nasmlib.h:radix_letter`（进制前缀/后缀）、`macros/standard.mac`
  （`ALIGN` 默认填充 `nop`）。
- 实测（2026-11-23T01:10+08:00）：语料 0/71；错误集中在 `LX004 '@'`
  3269、`LX003` 936、`LX001` 168（`;` 注释里的撇号引发的次生错误）。

## 设计方案

### 1. 开关

- `include/tatum/tatum.h`：`TATUM_SYNTAX_TATUM` / `TATUM_SYNTAX_NASM`，
  `TatumOptions.syntax`。
- `src/cli.c`：`--syntax <tatum|nasm>`，非法值报既有用法错误码。
- `src/lang_run.c`：把 `opt->syntax` 同时传给 `LangLexOptions.nasm` 与
  `LangAsmOptions.nasm`。

### 2. 词法（`src/lang_lexer.c`）

nasm 模式按 NASM 表复刻，tatum 模式走原来的分支：

| 规则 | tatum | nasm |
| --- | --- | --- |
| `;` | 同行语句分隔符 | 行注释到行尾 |
| 标识符首字符 | `[A-Za-z_]` | `[A-Za-z_ . @ ?]` + 非 ASCII |
| 标识符后续 | 同上 + 数字 | 首字符集 + 数字 + `$ # ~` |
| `..@N.name` / `..start` | `..` 是运算符 | `.` 后接 `.` 再跟标识符字符时整串扫 |
| 数字 | `0x`/`0b`/`0o` 前缀，禁止 `_` 与后缀 | 前缀 `0<字母>` 与 `$`、后缀 `<字母>`、`_` 分隔符 |
| 非 ASCII | `LX004` | 标识符字符（与 NASM 的 ctype 一致） |

`radix_letter` 照抄 NASM：`b/y`=2、`o/q`=8、`h/x`=16、`d/t`=10；前缀与后缀
同时出现时取较大基数。`$` 后接十六进制数字才是数字，`$$` 仍是 BASE，
`$` 后接标识符字符是转义符号名。

### 3. 基础伪指令（`src/lang_asm.c`）

- **`equ`**：`name equ expr`。布局期求值、不许前向引用；值进汇编器的
  绝对常量表，表达式求值命中后直接得到数值（不产生重定位）。
- **`section .name align=N`**：空格分隔属性；接受 `align=`、
  `progbits`/`nobits`、`exec`/`noexec`、`write`/`nowrite`、`alloc`/`noalloc`。
- **裸内存默认宽度**：`width == 0` 且没有模式默认（`d16`/`d64`）可用时取
  byte；`d16` 在 nasm 模式下取**模式默认**（bits 16/32/64 → 2/4/8），
  修掉 `bits 32` 下 `push [eax]` 现在发 `66 FF 30` 的字节差。
- **`align`**：nasm 模式默认填充 `0x90`；`align N, db V` 与 `align N, V`
  都接受。

## 测试计划

1. `tests/compare_nasm/nasm_syntax_matrix.py`（新增）：46 条 NASM 写法，
   两边各编一次 `-f bin`，判据是**字节相同**；nasm 编不过的条目不进分母。
2. `tools/corpus/corpus_diff.py` 增加 `TATUM_SYNTAX` 环境变量（或 `--syntax`），
   语料 71 个文件按对象格式比较 `SHF_ALLOC PROGBITS` 节字节。
3. `tests/unit_tests.py`：新增 `TestNasmSyntax`，每个词法规则与每条伪指令
   至少一条；另加「同一输入在 tatum 模式下仍按旧语义报错」的隔离断言。
4. 回归：既有 280 条 CTest、`TestTimes` 17 条、`TestDefaultFrontend` 全绿。

落地时的两处调整（与计划的差异，缘由写在括号里）：

- 第 2 条没有改 `corpus_diff.py`（它比的是「nasm 直接汇编 vs nasm 汇编 pp
  产物」，语义不同），而是新增 `tools/corpus/nasm_syntax_corpus.py`，
  专做 `tatum --syntax=nasm` vs `nasm` 的**节字节**比较；两者都注册成
  CTest，各带一张「已知缺口」表（`EXPECT` / `KNOWN_GAP`），缺口补上而表
  没改时用例失败。
- 矩阵脚本的用例从 46 条扩到 56 条：除原 46 条外补了 `dd`/`dq` 浮点、
  括号分组、NOTBASE、VEX 可省略操作数五条（都是本卡新实现的语义，必须
  有回归钉子）。

## 验收标准（落地时按实测口径改写）

- 语料 **69/71 逐字节相同、`bytes_diff` 归零**（余 2 个只差 `struc`，
  已登记为 `KNOWN_GAP` 并转后续卡；原定的 71/71 见「偏离项」说明为何拆开）；
- 语法矩阵 **47/52 逐字节相同**，其余 5 条逐条登记为已知缺口（`struc`、
  `default rel`、`global` 于 `-f bin`、`[es:di]`、`incbin`），缺口补上而
  标签没改时脚本会失败；
- 默认方言全量 CTest **280/280**、`tests/unit_tests.py` 全绿（含新增
  `TestNasmSyntax` 21 条，其中一半是「默认方言仍按旧语义」的隔离断言）；
- 五道门禁全绿；`docs/syntax-v0.1.md` §9.5.3 与 `docs/guide-user-manual.md`
  §2.2 说明新开关与「哪些差异仍是刻意保留」。

## 风险

- `;` 的语义按方言切换，混用两种写法的源会得到不同切分——只能靠显式
  `--syntax` 隔离，不做自动探测。
- flat binary 下 `section align=` 暂不生效（ADR-0074 §4），语料全是对象格式。
- 逐字节一致是长尾：本卡承诺的是语料与矩阵两个判据，不承诺「任意 NASM 源
  字节相同」。

## 实际改动

代码集中在三个文件，语义细节与逐条依据见 ADR-0074 §4.3 / §6。

| 文件 | 改动 |
| --- | --- |
| `include/tatum/tatum.h` | `TATUM_SYNTAX_TATUM` / `TATUM_SYNTAX_NASM`、`TatumOptions.syntax` |
| `src/cli.c` | `--syntax <tatum\|nasm>`（默认 `tatum`；非法值退出码 2） |
| `src/lang_run.c` | `opt->syntax` 同时传给词法与汇编两侧 |
| `src/lang_lexer.c` / `.h` | NASM 标识符字符表、`;` 行注释、`..@N.name` 整串扫描、`readnum` 的进制前后缀与 `_`、`$` 三义判定 |
| `src/lang_asm.c` | `equ` 常量表、`section .n align=`、裸内存默认 byte 与模式默认宽度、立即数宽度声明（`decl_w`）、`short`/`near`（`br_dist`）、括号分组与乘法分配（`nasm_distribute_mem`）、NOTBASE 的 base/index 互换、VEX 可省略操作数、本地近分支内联、无基址绝对地址 `rm=101`、局部符号的重定位加数口径（`eval_write` 的 `pc_rel`）、整型数据伪指令的浮点字面量、`align` 填 `0x90`、孤立局部标签、`rep` 一类前缀不算标签 |
| `tools/insns.dat` + `tools/xref_access.dat` | 补 `vpalignr`（xmm/ymm 两行，NASM 同口径）与 xref 访问类 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增，CTest `nasm_syntax_matrix`（56 条写法，`EXPECT` 表防漂移） |
| `tools/corpus/nasm_syntax_corpus.py` | 新增，CTest `nasm_corpus_syntax`（71 个 eligible 文件，`KNOWN_GAP` 表防漂移） |
| `tests/unit_tests.py` | 新增 `TestNasmSyntax`（21 条，含方言隔离断言） |
| 文档 | ADR-0074 §2–§6、`syntax-v0.1.md` §9.5/§9.5.3、`keywords.md` §7、`guide-user-manual.md` §2.2（顺带订正 `--frontend` 缺省值）、`diagnostics.md` 重生成 |

## 偏离项

逐条登记在 ADR-0074 §4.2，这里只列与本卡验收的关系：

1. **`struc`/`endstruc`/`istruc`/`at`/`iend` 未实现**——语料 `jchuff-sse2`
   （i386 与 x86_64 各一份）的唯一阻塞项：它的字段成员是 `struc` 定义的
   绝对偏移，缺了 `struc` 就退化成「孤立局部标签 + 符号位移」，于是同时
   报 `AS003`/`AS165`/`AS052`/`AS121`/`CL016`。这两个文件登记在
   `tools/corpus/nasm_syntax_corpus.py` 的 `KNOWN_GAP` 里，**另有后续卡**。
2. **`default rel|abs`**：矩阵用例 `default-rel` 登记为缺口。`rel` 前缀本身
   已支持（`[rel sym]`），缺的是全局默认值切换。
3. **`global sym:function` 于 `-f bin`**：NASM 接受（类型对二进制无意义），
   tatum 报 `AS155`（`global` 要求对象格式）。矩阵用例 `rel-address`
   因此仍靠 `global f`（无类型）验证。
4. **`[es:di]` 括号内段超越**：仍要求写成 `es:[di]`（`AS029`）。
5. **`db`/`dw` 的浮点字面量**：`dd`/`dq` 已支持（按 fp32/fp64 位模式），
   但 NASM 的 1/2 字节对应 8/16 位浮点格式（`db 1.5` → `3C`），未实现，
   仍报 `AS011`。
6. **括号内的 `dword` 地址尺寸强制**：`lea rdi,[dword rdi-2]` 在 NASM 里
   强制 disp32，tatum 报 `AS036`。
7. **`--frontend=asm` 的诊断行号**：lang 阶段打印的是中间流行号而非源行号，
   与方言无关但会在本卡的脚本里看到偏移；已登记 **BUG-025**，单独处理。

## 收口验证（2026-11-23 实测，Debug）

- Debug 全量 CTest **280/280**（含新增 `nasm_syntax_matrix`；`nasm_corpus_syntax`
  见下）与 `tests/unit_tests.py` 全绿；
- `tools/corpus/nasm_syntax_corpus.py`：`files=91 baseline_fail=20 eligible=71
  pass=69`，`与登记不符=0`；
- `tests/compare_nasm/nasm_syntax_matrix.py`：56 条、NASM 通过 52、逐字节
  相同 47、与 `EXPECT` 不符 0；
- 五道文档门禁全绿（`docs/test-cases.md` 已重生成）。
