# e2e —— 真实 NASM 语料的端到端对拍

用公开的、规模过万行的 NASM 项目验证「真实程序能不能走通」，而不是
逐条指令的回归门禁。除 `nasm_syntax_corpus.py` 已注册为 CTest
`nasm_corpus_syntax` 外，其余脚本手动运行，不进常规门禁：判据是「与
同版本 NASM 产物逐字节相同」，依赖外部 NASM 与本机可执行文件；与
`tests/compare_nasm/` 的逐例矩阵是两条线。

结果与结论见
[`docs/comparison/libjpeg-turbo-corpus-2026-11.md`](../../docs/comparison/libjpeg-turbo-corpus-2026-11.md)。

## 输入材料（已入库）

语料是 libjpeg-turbo 的 SIMD 汇编原样副本，位置
[`tests/corpus/libjpeg-turbo-simd/`](../../tests/corpus/libjpeg-turbo-simd/UPSTREAM.md)
（98 文件 / 1,449,400 字节，提交 `ab2cb1a9`，**zlib License**）。版本、许可、
取用范围与内容树 sha256 见该目录的 `UPSTREAM.md`；更换提交时连报告数字一起改。

| 项 | 说明 |
| --- | --- |
| 目录布局 | 语料根下有 `simd/i386/*.asm`、`simd/x86_64/*.asm`、`simd/nasm/*.inc`、`simd/common/*.h` |
| 位宽开关 | 32 位 `elf32 -D__i386__`，64 位 `elf64 -D__x86_64__`（激活 `jsimdext.inc` 的 `%ifdef` 分支） |
| 默认值 | `corpus_diff.py --corpus` 不写就指向该目录，无需自备 |

## 脚本

| 脚本 | 作用 |
| --- | --- |
| `corpus_diff.py` | 主流程：tatum 预处理 → NASM 汇编 → 与纯 NASM 产物比可分配节字节 |
| `elf_sections.py` | 上者的依赖：读 ELF32/64，取出 `SHT_PROGBITS` + `SHF_ALLOC` 节 |
| `instr_mix.py` | 派生探针：从展开结果抽真实指令行，逐条在 `bits 32/64` 下与 NASM 比编码 |
| `patch_nolist.py` | 只去掉 `%macro`/`%imacro` 的 `.nolist` 限定；**现在只用于复现「修复前 0/71」**（ADR-0040 已支持该修饰） |
| `vmovq_exec.py` | 实机执行两种 `vmovq [m64], xmm` 编码，判定「越出 SDM 登记表」的编码语义是否相同 |
| `nasm_compat_probe.py` | 汇编前端（`--frontend=asm`，不经 tatum 预处理）直接吃语料，按诊断码归并差距 |
| `nasm_first_diff.py` | 按偏移定位第一处字节不同的语句（不依赖行号对齐） |
| `nasm_list_diff.py` | 按源行号对齐两边清单，逐语句定位第一处编码差异 |
| `nasm_err_lines.py` | 按诊断码归并每条错误的源码原文，便于逐条清扫 |

## 用法

```bash
export PATH="$HOME/AppData/Local/Programs/NASM:$PATH"
export TATUM_BIN=temp/build-v2/bin/Debug/tatum.exe

# 端到端：tatum 预处理 + NASM 汇编 vs 纯 NASM（语料用默认的入库副本）
# --work 是临时产物目录，放 temp/ 下（temp/ 在 .gitignore 内）
python tools/e2e/corpus_diff.py --work temp/corpus/work \
    --json temp/corpus/r.json

# 指令混合对拍（复用上面的 work 目录）
python tools/e2e/instr_mix.py --work temp/corpus/work

# 某个文件字节不同时：先按偏移定位，再按清单逐语句定位
python tools/e2e/nasm_first_diff.py simd/i386/jccolor-mmx.asm
python tools/e2e/nasm_list_diff.py simd/i386/jccolor-mmx.asm

# 按诊断码清扫错误源码行（可只给一个码）
python tools/e2e/nasm_err_lines.py [AS036]

# 汇编前端视角（不经 tatum 预处理）
python tools/e2e/nasm_compat_probe.py
```

`corpus_diff.py` 退出码：0 表示全部可比较文件字节相同，1 表示有文件未通过。
`--jobs` 控制并发（默认 8），`--label` 只影响输出标题。

## 判据为什么落在字节上

预处理输出允许空白与注释差异（`docs/language-specification.md` §3「未修改的行按输入
原文输出」，被宏改写的行才重新渲染），比文本会产生大量假阳性；比整文件会把
符号表、节头顺序这类与预处理无关的差异算成缺陷。所以只比**可分配节的字节**：

- 符号表、重定位、节头顺序不比；
- 基线自己编不过的文件（只作 `%include` 使用的片段）不计入分母；
- `instr_mix.py` 只收「操作数里除寄存器与宽度词外没有标识符」的行，脱离
  `equ`/外部符号也能独立汇编，保证每条都能单独复现。

## 什么时候该更新这份材料

- 语料换了提交：`tests/corpus/libjpeg-turbo-simd/UPSTREAM.md` 的版本表与
  内容树 sha256、报告 §2 的规模表与 §4 的数字都要重测，不能只改提交号。
- 缺口修掉了：`patch_nolist.py` 只在复现「修复前 0/71」这一历史事实时才需要
  （`.nolist` 已由 ADR-0040 D1 支持），报告 §4.1 已标注为历史记录。
- 新增语料（另一门语言、另一个目标格式）：另开一份报告，**不要**在本目录
  堆半权威的第二份结论。
