---
title: 接受 .nolist 修饰，并把单行宏重定义与 %undef 未定义改为静默
adr_id: ADR-0040
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0040 真实语料对齐：`.nolist` 修饰与两类多余告警

- **状态**：Accepted（用户 2026-11-19 在实测报告后选「修 .nolist + 告警」）
- **日期**：2026-11-19
- **影响范围**：`src/preproc.c`（`handle_macro_def`、`handle_define`、
  `handle_undef` 及各单行宏定义点）；契约文档
  [`keywords.md`](../keywords.md) §3、§4
- **相关**：[`../comparison/libjpeg-turbo-corpus-2026-11.md`](../comparison/libjpeg-turbo-corpus-2026-11.md)
  实测报告 §5；TC-041

## 1. 背景与问题

用 libjpeg-turbo 的 SIMD 汇编（91 文件 / 36,881 行，32/64 位各一套）做端到端
对拍，71 个可独立汇编的文件**全部**编不出任何产物：`jsimdext.inc` 有 9 处
`%imacro … 1.nolist`，Tatum 在参数个数之后遇到 `.nolist` 直接报
`unexpected token after parameter count`。整份翻译单元因此一行都没有输出，
缺口修掉之前无法判断其余语义是否正确（实测报告 §4.1）。

同一份语料还暴露两类**只报噪音、不影响输出**的偏差，累计 106 条：

| 写法 | Tatum | NASM 3.02 |
| --- | --- | --- |
| `%undef PIC`（`PIC` 本来没定义） | `warning: macro 'PIC' is not defined` | 静默 |
| `%define mmA xmm0` 重复定义 | `warning: macro 'mmA' redefined` | 静默 |
| `%define __FILE__ "user"` 覆盖预定义宏 | `warning: macro '__FILE__' redefined` | 静默 |

`%undef` 一个未定义的宏是「先保证没定义、再 `%ifdef`」这一写法的标准步骤，
`%define` 重定义是「每组寄存器换一次别名」的常规手法。真项目在「告警即失败」
的构建里会被这两条直接卡死，而噪音会把真错误埋掉。

## 2. 决策

三条一起改，都落在 `preproc` 前端，判据统一为「与 NASM 3.02 的默认行为一致」：

- **D1 接受并忽略 `.nolist`**。`%macro`/`%imacro`/`%rmacro`/`%irmacro` 的参数
  个数（或 `MIN-MAX` 区间）之后允许出现一个 `.nolist` 记号，解析时从记号流中
  摘除，不产生任何语义。位置按 NASM 语法：紧跟参数个数/区间、在默认值列表
  之前（`%imacro ALIGNX 1-2.nolist 0xFFFF`）。只接受**一次**，出现第二个
  `.nolist` 仍按 `unexpected token` 报错。
- **D2 单行宏重定义静默**。`%define`/`%idefine`/`%xdefine`/`%defstr`/
  `%strcat`/`%strlen` 等单行（`MK_*` 非多行）宏替换旧定义时不告警，后者生效。
- **D3 `%undef` 未定义静默**。目标在两个命名空间都不存在时不告警、不报错。

不动的部分：**多行宏**重定义仍告警（NASM 也告警，`-w+pp-macro-redef-multi`），
`%unmacro` 删除不存在的多行宏仍告警，`%assign` 的静默语义保持原状。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 忽略参数个数之后的任意 `.xxx` 修饰 | 拼错（`.nolst`）会被静默吞掉，等于放弃诊断；NASM 只认 `.nolist` |
| 先补 `-w`/`-Werror` 开关，默认保持告警 | `-w` 是 T8 整块未做的新子系统；为三条告警先引入开关，会让「默认行为」长期分叉，且真实项目的默认构建仍然失败 |
| 只在语料里删掉 `.nolist`（`patch_nolist.py`） | 那是测量手段，不是修复：任何用到 NASM 3.x 这一写法的项目都进不来 |
| 把预定义宏重定义单独保留告警 | NASM 对 `%define __FILE__ "user"` 也静默（实测），保留会让「与 NASM 一致」这条判据自相矛盾 |

## 4. 后果

**正面**

- libjpeg-turbo 语料从 **0/71** 变为 **71/71** 节字节相同，不需要改语料；
  这条材料从此是可重复的验收基线（`tools/corpus/`）。
- 该语料上的告警从 106 条降到 **0** 条，真错误不再被埋。
- 不新增 CLI 契约、不引入开关，`-w` 仍留给 T8 统一设计。

**负面**

- 单行宏名字写错后被静默覆盖，不再有提示；只能等到展开期以
  `undefined symbol` 或值错误的形式暴露。
- `%undef` 拼写错误同样静默。缓解：多行宏与 `%unmacro` 仍告警；`%undef`
  删错后通常紧跟一次展开失败。
- 与「告警尽量多」的直觉相反，需要在 `keywords.md` 里写明这是**刻意的
  NASM 对齐**，否则后来者会当缺陷改回去。

## 5. 复审触发条件

- 引入 `-w`/`-Werror`（T8）时，本节三条要重新审视默认档位。
- NASM 改变这三处的默认告警策略（升级 NASM 后跑一次
  `tools/corpus/` 即可观测）。
- 出现依赖「重定义告警」发现真实缺陷的案例。
