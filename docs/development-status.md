# 当前开发状态

> **快照日期：2026-11-11**。本文件是当前状态快照，每完成一个批次后
> **整体重写**；完整历史见 `docs/development-log.md`，阶段计划与范围
> 边界见 `docs/development-plan.md`。

## 当前阶段：P8 指令集覆盖扩展与指令表基础设施收尾

目标：在已就位的 EVEX/VEX 编码能力上扩大指令覆盖（AVX-512 F 全集、
BW/DQ/CD/VL、VEX 时代缺口），完成掩码寄存器指令与 gather/scatter 两项
新编码能力，并收尾指令表文档欠账。

## 现状要点（计划依据）

- `tools/cpus.dat` 中**尚无任何指令使用**的扩展键：`mmx`、`amd3dnow`、
  `sse4a`、`fma`、`f16c`、`bmi2`、`aes`、`avx512dq`、`avx512vl`、
  `avx512er`、`avx512pf`（11 个）。
- `lang_asm.c` 中仍由手写编码器处理的指令：`in`/`out`、描述符指令
  （sgdt/sidt/lgdt/lidt/invlpg、sldt/str/lldt/ltr/verr/verw、
  smsw/lmsw）、字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q）。
- `design-insn-tables.md` 改进计划（A1–A4、B5、B6、C7、C8、D9）已
  全部实施。

## 最近完成（倒序）

1. **2026-11-11 C2 + B1.1 + B1.4**（`ebff9a0`）：`.T2`/`m256`、`/s`
   掩码目的与内存目的 `{z}` 校验、标量 T1S；传送/广播、压缩/扩展、
   18 个窄化存储助记符；形式 1291、助记符 778。
2. **2026-11-11 词法 DFA 文档 / `--dump-tokens` + `empty_ws`**
   （`70a21bc`）：独立计划 6 个任务完成；差分语料 100 条；`empty_ws`
   配置与 `whitespace` 默认 preserve。
3. **2026-11-10 B1.5/B1.6**（`c9bfd26`）：算术扩展与 CD 计数/冲突。
4. **2026-11-10 B1.3**（`b3b6c89`）：三目逻辑、洗牌、排列。
5. **2026-11-10 B1.2**（`584f25a`）：移位与旋转；修复装饰符静默成功 bug。
6. **2026-11-10 A1–A4**（`72171ae`…`45b2083`）：文档与数据一致性收尾。

## 下一步（建议顺序）

1. **C1 掩码寄存器指令**（下一步，独立能力）：`kand`/`kandn`/`kor`/
   `kxor`/`kxnor`/`knot`/`kadd`/`kshiftl`/`kshiftr`/`kunpck`、
   `ktest`/`kortest`、`kmov`（k↔k、k↔m8..m64、k↔r32/r64）。需放开
   `k` 作为源/ModRM.rm 的限制，并支持无 vvvv 的 EVEX 掩码形式。
   完成后补齐 B1.7（`vpmovm2d/q`、`vpmovd2m/q`）与 B2 的 k 位置形式。
2. **B2 AVX-512BW/DQ**：BW 打包整数/字节字传送、DQ 的 W1 逻辑与转换；
   按需登记 T1S4/T1S8 等元组。
3. **B3 AVX-512VL 形式**：为 B1/B2 的 512 位指令补 xmm/ymm 形式，并
   引入 `avx512vl` 门控（当前已知缺口）。
4. **C3 gather/scatter（VSIB）**：本阶段最大改造，动手前先补设计说明。
5. **B4 ER/PF**（可选，PF 依赖 C3）。
6. **D1–D5 VEX 时代缺口**（FMA3/F16C/AES-NI/BMI2/SSE4a）、**D6 MMX
   评估**、**E 手写编码器迁移评估**、**F 性能改进**（可选）。

## 未完成事项与遗留问题

| 事项 | 状态/影响 | 去向 |
| --- | --- | --- |
| B1.7 掩码↔向量传送 | 等待 C1 的 k 位置能力 | C1 之后 |
| xmm/ymm EVEX 未按 `avx512vl` 门控 | 纯 avx512f 下可编出真实硬件需 VL 的指令 | B3 |
| `vpmovsx`/`vpmovzx` 的 EVEX 形式 | 未实现（本批只做窄化存储） | B2 或后续按需 |
| T1S4/T1S8 等固定元素数元组 | 未登记；当前批次无需 | B2 转换指令按需 |
| 词法 DFA 计划 4 条 deferred minors | 见计划文档末尾「实施记录」 | 择机修复 |
| 差分测试依赖 Node | 缺失时 SKIP 77，不阻塞 CI | 保留 |
| corpus 不含 `\r` | C 文本模式会把 CRLF 翻译为 LF | 文档已注明 |
| 网站演示器视觉确认 | 无浏览器自动化，需人工 `file://` 检查 | 人工 |

工作区状态：干净（无未提交改动）；最近一次完整验证为 Debug/Release
**214/214**。

## 关键数字（2026-11-11）

| 指标 | 数值 |
| --- | --- |
| `insns.dat` 数据行 | 1529 行（含注释）；1291 个形式、778 个助记符 |
| 操作数类型词 | 57 个 |
| 编码规格 | 7 类（VEX / EVEX / SSE / FIXED / X87 / GPR / BR） |
| CTest 用例 | 214（Debug、Release 均全通过） |
| `test_lang_asm` 检查项 | 3018 |
| 词法差分语料 | 100 条（`tests/lexer_diff/corpus.json`） |

## 构建与测试命令

`cmake`/`ctest` 不在 PATH 中，使用 Visual Studio 18 自带版本：

```sh
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CTEST="/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
"$CMAKE" --build build --config Debug
"$CTEST" --test-dir build -C Debug --output-on-failure
"$CMAKE" --build build --config Release
"$CTEST" --test-dir build -C Release --output-on-failure
python tests/check_insn_tables.py
```

## 文档地图

| 文档 | 用途 |
| --- | --- |
| `docs/development-plan.md` | 阶段计划、范围边界、任务组与风险 |
| `docs/development-log.md` | 完整开发编年（append-only，含每批遗留问题） |
| `docs/development-status.md` | 当前状态快照（本文件，每批重写） |
| `docs/design-insn-tables.md` | 指令表架构、三层边界、§5 批次实施记录 |
| `docs/syntax-v0.1.md` | 语言规范；§9 指令覆盖；§9.7 已知缺口 |
| `docs/design-object-files.md` | P9 ELF64 目标文件设计 |
| `docs/superpowers/plans/*.md` | 独立计划及其「实施记录」 |
| `AGENTS.md` | 开发、测试、文档与提交的强制规范 |

## 维护规则

1. **每批完成**：在 `development-log.md` 末尾追加一节（含提交哈希、
   测试结果、遗留问题），并整体重写本文件；两者与代码同批提交。
2. **不重复细节**：技术细节写 `design-insn-tables.md` / 规范文档 / 计划
   文档，本文件只做摘要与链接。
3. **遗留问题不得丢失**：新发现的问题要么修复，要么进入本文件“未完成
   事项与遗留问题”表并在 log 对应条目记录。
4. **数字以实际命令为准**：更新关键数字前重新执行 `ctest -N` /
   生成器/检查脚本，不凭记忆填写。
