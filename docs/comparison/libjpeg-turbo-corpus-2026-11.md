---
title: libjpeg-turbo NASM 语料实测：32/64 位 3.7 万行的端到端验证
doc_id: REPORT-LJT-CORPUS
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: false
---

# libjpeg-turbo NASM 语料实测（2026-11）

> **本文件是一次性实测报告，不是行为事实的权威来源。** 预处理语义以
> [`../keywords.md`](../keywords.md)、[`../macro-system.md`](../macro-system.md)、
> [`../language-spec.md`](../language-spec.md) 为准；编码规则以
> [`../syntax-v0.1.md`](../syntax-v0.1.md)、[`../design-insn-tables.md`](../design-insn-tables.md)
> 为准。回归数字以 [`../development-status.md`](../development-status.md) 为唯一出处，
> 本文数字是**单次实测**，口径不同，不要互相覆盖。
>
> 语料在 [`../../tests/corpus/libjpeg-turbo-simd/`](../../tests/corpus/libjpeg-turbo-simd/UPSTREAM.md)
> （上游原样副本，zlib License，版本与内容树哈希见其 `UPSTREAM.md`），
> 脚本在 [`../../tools/corpus/`](../../tools/corpus/)；两者都**不进 CTest**
> （判据依赖外部 NASM 与真实可执行文件）。

## 1. 结论

用 libjpeg-turbo 的 SIMD 汇编（32 位 `simd/i386` 与 64 位 `simd/x86_64`，
合计 91 个文件 / 36,881 行 NASM 源）做端到端验证：

| 判据 | 结果 |
| --- | --- |
| 语料**原样**喂入（ADR-0040 落地后） | **71 / 71**，可分配节逐字节相同，累计 348,544 字节，零告警 |
| 32 位（`elf32`） | 44 / 44，源码 16,747 行，展开后 57,348 行 |
| 64 位（`elf64`） | 27 / 27，源码 9,494 行，展开后 36,939 行 |
| 修复前（历史） | 0 / 71：71 个文件全部被同一个语法缺口阻断 |

即：**预处理链路在真实代码上没有语义错误**。首次实测时唯一的阻断项是一个
NASM 3.x 的表达法——`%macro` / `%imacro` 参数个数后的 `.nolist` 限定
（`error: unexpected token after parameter count`），加上两类纯噪音告警。
三项已由 ADR-0040 / TC-041 修掉，**语料一字未改**即可 71/71 逐字节对齐
（94,287 行展开结果，`%if`/`%rep`/`times`/`equ`/嵌套 `%include` 全部走通）。

另有一处**非规范编码形式**（`vmovq`，语义经实机执行验证相同，见 §6.3），
已由 TC-044 / ADR-0042 修掉（§6.4）——现在逐条对拍的 `bytes_diff` 为 0。

## 2. 语料：为什么选它

`libjpeg-turbo` 的 `simd/` 是少数同时满足全部条件的公开 NASM 项目：

| 条件 | 该语料的情况 |
| --- | --- |
| 真是 NASM 写的 | 文件头注明 `should be assembled with NASM (Netwide Assembler) or Yasm`；不使用 cpp/自定义预处理器 |
| 同时有 32/64 位 | `simd/i386/`（56 个 `.asm`，其中 44 个可独立汇编）与 `simd/x86_64/`（35 个，27 个可独立）各一套，同一算法两份实现、宏层共用 |
| 规模过万行 | 36,881 行（32 位 22,989 / 64 位 13,892），展开后 94,287 行 |
| 宏系统有压力 | `jsimdext.inc` 里 `%imacro`/`%define`/`%if`/`%ifdef`/`%include`/`times`/`equ`/`%undef` 全用上，还有嵌套包含与「同名宏按位宽二选一」的写法 |
| 产物可对拍 | 汇编成 `elf32`/`elf64` 目标文件，可与 NASM 自己的产物逐节比较 |

版本与出处：

| 项 | 值 |
| --- | --- |
| 仓库 | `https://github.com/libjpeg-turbo/libjpeg-turbo` |
| 提交 | `ab2cb1a978682036a203e8d0745db39747e15eca`（2026-11-16） |
| 许可 | SIMD 汇编写明适用 **zlib License**（`LICENSE.md` §Component Licenses），可原样分发 |
| 入库位置 | `tests/corpus/libjpeg-turbo-simd/`（只取 `simd/{i386,x86_64,nasm,common}`，98 文件 / 1,449,400 字节） |
| 位宽开关 | 64 位靠 `-D__x86_64__` 激活 `jsimdext.inc` 的 `%ifdef __x86_64__` 分支；32 位用 `-D__i386__` |

**91 个文件里只有 71 个能独立汇编**：另外 20 个是 `jc*ext-*.asm` /
`jd*ext-*.asm` 这类只作 `%include` 使用的片段，单独汇编会报
`symbol 'RGB_RED' not defined before use`（NASM 自己也报同样的错）。
它们的内容在被父文件包含时**已经计入** 94,287 行展开结果，不是被跳过。

## 3. 方法

对每个文件走三步，判据落在**字节**上而不是文本上：

```
基线  nasm -f elf32|elf64 -I simd/nasm -I simd/<位宽> -D__<位宽>__ src -o ref.o
被测  tatum --frontend=preproc  同样的 -I/-D                    src -o pp.asm
交叉  nasm -f elf32|elf64                                       pp.asm -o tat.o
判据  ref.o 与 tat.o 的全部 SHF_ALLOC PROGBITS 节字节相同
```

三个设计取舍：

- **比字节，不比文本**。预处理输出允许空白与注释差异（
  [`../language-spec.md`](../language-spec.md) §3 明确「未修改的行按原文输出」，
  只有被宏改写的行才重新渲染）；文本比较会产生大量假阳性。改用同版本 NASM
  把两边都编成目标文件，差异就只剩语义差异。
- **只比可分配节**。符号表、节头顺序、重定位条目由 NASM 生成，与预处理是否
  等价无关；拿整文件 `cmp` 会把 NASM 自己的时间戳类差异算成缺陷。
- **分母只算 NASM 自己也编得过的文件**。基线就失败的片段不算 tatum 的问题。

## 4. 结果 A：端到端预处理

### 4.1 修复前：0 / 71（历史）

ADR-0040 之前，71 个文件**全部**停在同一条：

```
simd/nasm/jsimdext.inc:342: error: unexpected token after parameter count in %imacro
```

`jsimdext.inc` 有 9 处 `%macro` / `%imacro` 带 `.nolist` 限定：

```nasm
%imacro ALIGNZ 1.nolist
    align       %1, db 0
%endmacro
```

`.nolist` 是 NASM 3.x 的「不要把本宏的展开写进清单」修饰，允许直接跟在参数
个数后面（也可以跟在区间之后、默认值之前：`%imacro ALIGNX 1-2.nolist 0xFFFF`）。
tatum 解析到这里就停，所以整份语料一行都出不来——**0 / 71 不是 71 个不同的
问题，是一个问题的 71 次复现**。

### 4.2 修掉缺口后：71 / 71

ADR-0040 之前，要先把 `jsimdext.inc` 里 9 处 `.nolist` 删掉（其余字节不动，
用 [`../../tools/corpus/patch_nolist.py`](../../tools/corpus/patch_nolist.py)
做）才能测出下表。ADR-0040 落地后**不再需要这个变体**，原样语料即得同一结果：

| 位宽 | 文件 | 源码行 | 展开行 | 可分配节字节 | 结果 |
| --- | --- | --- | --- | --- | --- |
| 32 位 `elf32` | 44 | 16,747 | 57,348 | 171,360 | 44 / 44 相同 |
| 64 位 `elf64` | 27 | 9,494 | 36,939 | 177,184 | 27 / 27 相同 |
| 合计 | 71 | 26,241 | 94,287 | 348,544 | 71 / 71 相同 |

覆盖到的写法（都是真实代码里出现的，不是构造用例）：

- `%imacro` 带默认值与区间：`%imacro ALIGNX 1-2 0xFFFF`
- `%if` 里嵌 `%if`、按 `%1 > N` 逐参数分支（`COLLECT_ARGS`）
- `%define` 带参数、同名宏反复 `%undef` + 重定义（`jccolor-sse2.asm` 里 6 次
  `%undef RGB_RED` + 7 次重复 `%include` 同一个片段）
- `times N dw ...` 数据展开、`equ` 常量参与移位与乘加表达式
- `%include` 嵌套（主文件 → `jsimdext.inc` → `jdct.inc`/`jcolsamp.inc`）

## 5. 结果 A 暴露的缺口

### 5.1 P1（阻断，**已修**）：`%macro` / `%imacro` 参数个数后的 `.nolist`

| 项 | 内容 |
| --- | --- |
| 现象 | `%macro foo 1.nolist` 与 `%imacro bar 1.nolist` 都报 `unexpected token after parameter count in %macro` / `… in %imacro` |
| NASM 行为 | 允许；`.nolist` 只影响清单输出，不影响展开 |
| 影响 | 只要某一层 include 用了它，整份翻译单元一行产物都没有 |
| 判据 | 与本项目其它「清单/诊断修饰不改变语义」的处理一致，接受后**忽略**（tatum 不出清单，`.nolist` 无对应语义） |
| 状态 | **已修**（TC-041 / ADR-0040 D1）：紧跟参数个数或 `MIN-MAX` 区间的 `.nolist` 从记号流摘除，大小写不敏感；位置不对或拼错仍报错 |

修复前的复现（两行即可，不需要语料；现在退出码 0）：

```nasm
%macro foo 1.nolist
db %1
%endmacro
foo 1
```

`tatum --no-config -o out.txt q.asm` → `error: unexpected token after
parameter count in %macro`。

### 5.2 P3（噪音，**已修**）：两处 NASM 不告警、tatum 告警的写法

| 写法 | tatum | NASM 3.02 | 出现次数 |
| --- | --- | --- | --- |
| `%undef PIC`（`PIC` 本来就没定义） | `warning: macro 'PIC' is not defined` | 静默 | 71 / 71 文件，每文件 1 次 |
| `%define mmA xmm0` 重复定义同名宏 | `warning: macro 'mmA' redefined` | 静默 | 35 次 |

`jsimdext.inc:268` 的 `%undef PIC` 是标准写法（「先保证没定义，再 `%ifdef PIC`」），
`jcolsamp.inc` 反复重定义 `mmA` 也是刻意的（每次换一组寄存器别名）。两处都
不改变输出，但会让真实项目在「告警即失败」的构建里卡住，且 71×N 条噪音会把
真错误埋掉。

**已修**（TC-041 / ADR-0040 D2、D3）：单行宏重定义与 `%undef` 未定义改为静默，
多行宏重定义仍告警（NASM 也告警）。修复后该语料告警数为 **0**。

## 6. 结果 B：指令混合对拍（派生探针）

§4 只验证「文本变换是否等价」。指令编码正确性另做一次探针：把 94,287 行展开
结果按行抽出、去重，只留**不依赖外部符号**的行（操作数里除寄存器与宽度词外
没有标识符），每条在 `bits 32` 与 `bits 64` 下各编一次。

| 项 | 值 |
| --- | --- |
| 抽出指令行 | 39,138 条 |
| 去重后形态 | 5,551 种 |
| 因依赖 `equ`/外部符号跳过 | 6,726 条（无法脱离上下文单独汇编） |

### 6.1 分布

| 判据 | bits 32 | bits 64 |
| --- | --- | --- |
| 逐字节相同 | 3,529（63.6%） | 4,386（79.0%） |
| **字节不同** | 10（0.2%） | 20（0.4%） |
| tatum 拒绝 | 752（13.5%） | 1,128（20.3%） |
| 该位宽下本就不合法（NASM 也拒） | 1,260（22.7%） | 17（0.3%） |

`bits 32` 的 `nasm_reject` 偏多，是因为探针把两套源码混在一起抽行，64 位独有的
写法在 `bits 32` 下本来就编不过（NASM 报 `instruction not supported in 32-bit
mode`），不是 tatum 的问题。把「两边都能编」当分母：

| 判据 | bits 32 | bits 64 |
| --- | --- | --- |
| 可比较 | 4,291 | 5,534 |
| 相同 | 3,529（**82.2%**） | 4,386（**79.3%**） |
| 不同 | 10（0.2%） | 20（0.4%） |

**30 条差异全部是同一个助记符 `vmovq`**，其余 7,885 条可比较形态逐字节一致。

### 6.2 拒绝项的分类（占比 17–20%）

| 类别 | 次数 | 典型 | 判定 |
| --- | --- | --- | --- |
| `unsupported register expression in memory operand` | 1,152 | `mov ecx, dword [(eax) + 8]` | **语法差异**：`lang` 不收 NASM 的括号分组表达式，不是编码缺陷 |
| `size prefix requires a memory operand` | 382 | `sub esp, byte 4` | **语法差异**：`lang` 的宽度词只约束内存操作数，立即数不接受 `byte` 提示 |
| 3DNow! | 140 | `pfadd mm6, mm2`、`pi2fd`、`femms`、`pfsubr` | 已知未做（`plan/roadmap.md` §12 P11） |
| SSE/AVX 表缺 | 196 | `pinsrw xmm0, word [..], 2`、`pmovmskb edi, xmm2`、`vpalignr`、`prefetch` | **真实覆盖缺口**，见下 |
| NASM 两操作数简写 | 10 | `vpor ymm0, ymm1`、`vpsrldq xmm0, imm` | NASM 独有简写（省略与目标相同的源），`lang` 要求写全 |

两处值得单独立项的**数据表缺口**（都是 libjpeg-turbo 的真实用法，`insns.dat`
只登记了 MMX 形式）：

| 助记符 | 已登记 | 缺 | NASM 参考字节 |
| --- | --- | --- | --- |
| `pinsrw` | `mm,r32/m16,imm8`（`0F C4`） | `xmm,r32/m16,imm8`（`66 0F C4`） | `66 0F C4 C0 02` |
| `pmovmskb` | `r32,mm`（`0F D7`） | `r32,xmm`（`66 0F D7`） | `66 0F D7 C0` |

### 6.3 `vmovq`：30 条字节差异的判定

| 写法 | NASM | tatum |
| --- | --- | --- |
| `vmovq xmm1, [esi+ecx]` | `C5 FA 7E 0C 0E`（VEX2，`F3.0F.WIG 7E`） | `C4 E1 F9 6E 0C 0E`（VEX3，`66.0F.W1 6E`） |
| `vmovq [edi], xmm0` | `C5 F9 D6 07`（VEX2，`66.0F.WIG D6`） | `C4 E1 F9 7E 07`（VEX3，`66.0F.W1 7E`） |

两点判断依据，顺序不能反：

1. **先看是不是语义错**。SDM 里 `66.0F.W1 7E /r` 只登记给 `r64` 目的，
   内存目的的规定编码是 `66.0F.WIG D6`；tatum 在内存目的上用了 `7E`。这类
   「越出登记表」的编码不能靠解码器推断——iced 对两种字节都解成
   `vmovq qword ptr [rdi], xmm0`（store），但解码器宽容不等于硬件容忍。
2. **再用真实 CPU 判**。把两种编码各自编成一段
   `movq xmm0, rdx; vmovq [rax], xmm0; ret`，用 `VirtualAlloc` 申请可执行页
   直接调用（[`../../tools/corpus/vmovq_exec.py`](../../tools/corpus/vmovq_exec.py)）：
   两种编码都把 `0x1122334455667788` 写进了目标地址，**语义相同**。

所以这不是正确性缺陷，是**非规范形式 + 长 1~2 字节**：`7E/s` 应当改成
`D6`，`66.0F.W1 6E` 应当按 `F3.0F.WIG 7E` 走 2 字节 VEX。归到「编码长度
未优化」一类，与 [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md)
§2.3 的 T6 同类，不是新缺陷。

### 6.4 后续：`vmovq` 已收口（TC-044 / ADR-0042）

§6.1 的「30 条差异」与 §6.3 的判定记的是 **TC-044 之前**的状态。2026-11-19
把 `vmovq` 的 VEX 部分按 SDM 拆成五行（GPR 形式与内存形式分开，后者走
`WIG`），同一份入库语料逐条重跑：

| 判据 | TC-044 之前（§6.1） | TC-044 之后 |
| --- | --- | --- |
| `bytes_diff` | 30 | **0** |
| `same` | 7,885 | **8,113** |
| 可比较形态 | 7,915 | 8,113 |

`same` 增加 228 条，其中 30 条是本节这批 `vmovq`，其余来自 P2（TC-042 补的
`pinsrw`/`pextrw`/`pmovmskb` 的 xmm 形式）。文件层判据不变（71/71）。

**判据现在是干净的「零字节差」**：`instr_mix.py` 的 `bytes_diff` 归零后，
任何新的字节差都意味着编码真的出了问题，不必再人工排除 `vmovq` 噪声。

## 7. 边界：这次没有证明什么

- **没有验证 `lang` 前端的 NASM 兼容度**。按
  [`../language-spec.md`](../language-spec.md) §1，`lang` 是与 NASM 无关的
  另一门语言；§6 的拒绝项大多是语法差异（括号分组、立即数宽度词、两操作数
  简写），不能读成「tatum 编不出这些指令」。
- **§4 的 71/71 不能外推成「tatum 能编 NASM 源码」**。这条链路上 NASM 仍是
  汇编器，tatum 只做预处理；它证明的是**预处理语义等价**。
- **没有覆盖 16 位与实模式**。语料里没有 16 位代码，`bits 16` 的正确性由
  `tests/compare_nasm/` 的 306 例矩阵负责。
- **没有做性能结论**。§4 的展开行数只用来标定规模；耗时未采集，不与
  ADR-0038 的数字比较。

## 8. 复现

语料**随仓库携带**，不需要克隆：
[`../../tests/corpus/libjpeg-turbo-simd/`](../../tests/corpus/libjpeg-turbo-simd/UPSTREAM.md)
是提交 `ab2cb1a9` 的 `simd/{i386,x86_64,nasm,common}` 原样副本（98 文件 /
1,449,400 字节，zlib License，内容树 sha256 记录在 `UPSTREAM.md`）。

```bash
export PATH="$HOME/AppData/Local/Programs/NASM:$PATH"
export TATUM_BIN=temp/build-v2/bin/Debug/tatum.exe

# 1. 端到端（--corpus 省略即用入库语料；--work 是临时产物目录）
python tools/corpus/corpus_diff.py --work temp/corpus/work --label "原样"

# 2. 指令混合对拍（复用第 1 步的展开结果）
python tools/corpus/instr_mix.py --work temp/corpus/work

# 3. vmovq 两种编码的实机判定（可选，需 x86-64 与本机可执行栈）
python tools/corpus/vmovq_exec.py
```

要复现「ADR-0040 之前的 0/71」，需两件事同时具备：把工作树退到 ADR-0040
之前，并让语料带 `.nolist`（原样语料已能直通，正是修复的结果）：

```bash
mkdir -p temp/corpus/ljt-nolist
cp -r tests/corpus/libjpeg-turbo-simd/simd temp/corpus/ljt-nolist/simd
python tools/corpus/patch_nolist.py temp/corpus/ljt-nolist   # 去掉 .nolist
git stash                                                     # 退到 ADR-0040 之前
python tools/corpus/corpus_diff.py --corpus temp/corpus/ljt-nolist \
    --work temp/corpus/w_old --label "修复前"                  # 预期 0/71
git stash pop
```

临时产物在 `temp/`（`.gitignore` 内），脚本在 `tools/corpus/`，**不进 CTest**：
判据依赖外部 NASM 与真实可执行文件，验证的是「真实程序能走通」，与
`tests/compare_nasm/` 的逐条回归门禁是两条线。

语料入库带来的一个约束：改 `tests/corpus/libjpeg-turbo-simd/` 下任何字节，
本报告 §4 的数字就失去可比性。要换版本按 `UPSTREAM.md` 的流程走，并同步
更新 §2 与 §4。

## 9. 建议的下一步

| 优先级 | 动作 | 状态 |
| --- | --- | --- |
| P1 | 接受并忽略 `%macro`/`%imacro` 的 `.nolist` 限定 | **已落地**（TC-041 / ADR-0040 D1） |
| P1 | `%undef` 未定义宏、`%define` 重定义改为静默（与 NASM 一致） | **已落地**（TC-041 / ADR-0040 D2、D3） |
| P2 | 补 `pinsrw xmm,r32/m16,imm8` 与 `pmovmskb r32,xmm` | **已落地**（TC-042） |
| P3 | `vmovq` 改用 `D6` / 2 字节 VEX 形式 | **已落地**（TC-044 / ADR-0042，见 §6.4） |
| — | 把 `tools/corpus/` 接成可选的手工验收（不进 CTest） | 待定（现在按需手工跑） |

前两项已落地，这份语料现在是**可重复的验收基线**：原样喂入即 71/71，
任何一项回退都会立刻在 §4 的数字上表现出来。剩余两项只影响「能编多少写法」
与「产物长度」，不影响本报告的核心判据。
