---
title: MASM 方言完整化：批次计划与边界（L2/L3）
adr_id: ADR-0231
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0231 MASM 方言完整化：批次计划与边界（L2/L3）

- **状态**：Accepted（2026-12-11 用户指示「按计划实现 MASM 完整功能」，
  批准本 ADR 的批次划分与边界；各批次开工前另建 `Confirmed` 任务卡）。
- **影响范围**：`--syntax masm` 的预处理器、语法与汇编语义；
  `-f bin` 输出；后续批次触及对象输出与链接。其它方言零变化。
- **前置**：ADR-0217（MASM 基础兼容批）、ADR-0218（`.MODEL tiny|small`
  简化段）。

## 1. 背景

MASM 方言至今只有两批落地（TC-306/ADR-0217、TC-307/ADR-0218），
覆盖开关、大小写不敏感、处理器伪指令、`PUBLIC`/`EXTRN` 声明、
`ALIGN`/`EVEN`、不嵌套 `DUP`、`SEG/TYPE/LENGTH/SIZE`、
`LABEL`、`PROC/ENDP`（无形参）、`SEGMENT AT`、
数值 `EQU`、`DB–DQ`、`.MODEL tiny|small` 与简化段。
真实 MASM 源几乎必用的宏、条件汇编、`=`/`TEXTEQU`、`STRUCT`、
`PROC` 形参与 `INVOKE`、`.MODEL` 其它档位全部报 `AS282`。

同时存在两处**不属于「本批不做」的缺陷**：
`.FARDATA?` 被静默当成 `.FARDATA`（ADR-0218 D6 明写不做，
且会写出初始化字节）；`OPTION`/`EXTERNDEF` 落到通用指令路径，
报 `AS067`（far pointer 段必须是常量）这种与原因无关的诊断。

## 2. 决策

### D1 基准与范围

以 **MASM 6.11 的 16 位（DOS）语义**为基准，`-f bin` 先行；
32 位 `.MODEL flat` 与对象输出单列批次（B6），不夹在语法批次里做。

### D2 批次划分

| 批次 | 内容 | 级别 | 卡 |
| --- | --- | --- | --- |
| B1 | 诊断归口：`.FARDATA?` 显式拒绝、`OPTION`/`EXTERNDEF`/`INCLUDELIB` 等语句头保留字归 `AS282`、手册悬空引用 | L0/L1 | TC-326 |
| B2 | `name = expr` 可重定义数值等价；`@@:`/`@F`/`@B` 匿名标号 | L2 | TC-327 |
| B3 | MASM 预处理器：`MACRO/ENDM`、命名形参与默认值/`:REQ`、`LOCAL`、`&`/`!`、`REPT/REPEAT/IRP/IRPC/WHILE`、`IF` 族与 `.ERR` 族、`INCLUDE/INCLUDELIB`、`EQU <text>`/`TEXTEQU`/`CATSTR/SUBSTR/SIZESTR/INSTR` | L2 | 开工时建卡 |
| B4 | 类型与结构：`STRUCT/STRUC/UNION/RECORD/TYPEDEF/MASK/WIDTH`、`DF/DT/DO/DY/DZ`、浮点字面量、嵌套 `DUP`、`COMM` | L2 | 开工时建卡 |
| B5 | 过程模型：`PROC` 形参、`LOCAL`、`USES`、`INVOKE`、`PROTO`、调用约定（`C`/`STDCALL`/`PASCAL`/`SYSCALL`） | L2 | 开工时建卡 |
| B6 | 段模型与输出：`.MODEL compact/medium/large/huge/flat`、`GROUP`/`DGROUP` 伪指令、`.STARTUP/.EXIT/.DOSSEG/.RADIX`、MASM 源的 OMF 对象输出与链接 | L3 | 开工时另立 ADR |

批次之间保持「源文件集合单调变大」：
B3 之前能汇编的源，B4 之后仍然汇编且字节不变。

### D3 预处理器取向（B3）

`--syntax masm` 目前复用 NASM 预处理器（`%` 前缀、
`%macro`/`%1`），MASM 的宏语法与之不同。
B3 在 `PP` 上增加 **MASM 方言标志**，复用现有记号引擎（`TokVec`、
宏存储、条件栈、`%include` 的文件栈），只替换三处：

1. **指令识别**：语句头是裸标识符且大小写不敏感命中 MASM
   指令表时进入 MASM 分支（NASM 的 `%` 前缀分支不变）。
2. **宏定义与形参替换**：`name MACRO p1, p2:REQ` 记录形参名，
   宏体内裸标识符按形参表替换（不是 `%1`）；
   `&` 连接、`!` 转义、`LOCAL` 生成唯一名。
3. **条件汇编**：`IF/IFE/IFDEF/IFNDEF/IFB/IFNB/IFIDN/IFIDNI/ELSE/ELSEIF/ENDIF`，
   表达式沿用现有求值器。

**不复用** NASM 的 `%macro` 实现直接改名——两者的形参模型（位置 vs 命名）、
默认值语法、`LOCAL` 语义、`&` 拼接都不同，硬套会让两边都难维护。

### D4 文本等价（B3）

`EQU <text>` 与 `TEXTEQU` 产出**文本宏**（复用
`MacroStore` 的 `MK_LAZY` 条目），
`CATSTR/SUBSTR/SIZESTR/INSTR` 作为文本函数在预处理期求值。
`name = expr` 不进预处理器：它是汇编期的数值等价（B2），语义上等价于可重定义的 `EQU` 常量。

### D5 匿名标号（B2）

`@@:` 在汇编前重写为唯一名（`@@0001`…），
`@F`/`@B` 按源序改写为「下一个/上一个」`@@` 的唯一名。
重写发生在 IR 语句表上，一趟完成，因此前向 `@F` 不需要额外的相位机制。
宏展开后的 `@@` 同样处理（B3 的展开先于本步）。

### D6 对象输出（B6）

MASM 源的对象输出需要 OMF-386 writer 与链接器接受面，
与 ADR-0224/ 0225 的 NASM 侧实现共享记录层。B6 开工前另立 ADR（L3），
本 ADR 只登记「B6 之前 `--syntax masm` 仍只接受 `-f bin`」。

### D7 不做

- `OPTION` 全表（只做诊断归口，不实现 `CASEMAP`/`DOTNAME` 等开关）。
- `HLL` 项（`.WHILE`/`.IF`/`.REPEAT` 高级语法糖）。
- `PROLOGUE`/`EPILOGUE` 用户宏与 `INVOKE` 的浮点/结构传参。
- Windows API 头文件兼容（`windows.inc` 级别）。
- 调试信息（`/Zi` 对应的 CodeView for OMF）。

### D8 验证

每批次：先写失败测试（记录命令与现象）
→ 模块测试 → 全量 Debug/Release ctest → 五项门禁。
与 MASM 的对照以**手工推导的字节** 为准（仓库不引入 MASM 作为依赖）；
`nasm` 只在 NASM 方言路径做对拍，不作为 MASM 语义的判据。

## 3. 被否决的方案

| 方案 | 理由 |
| --- | --- |
| 把 MASM 宏改写成 `%macro` 语法后交给 NASM 预处理器 | 形参模型与 `LOCAL`/`&` 语义不同，转换层本身就是第二个实现，且错误位置会指向生成文本而非源 |
| 一次性做完 B1–B6 再提交 | 单批过大，无法用「源文件集合单调变大」回归；评审与回滚成本都高 |
| B1 直接把 `.FARDATA?` 实现成 BSS 段 | ADR-0218 D6 明写不做；静默写初始化字节是缺陷，先改成显式拒绝，是否支持另案 |
| 用 `@@` 的数值后缀（`@@1`）替代唯一名 | 与用户写的 `@@1` 冲突，且大小写不敏感方言下更易撞名 |
| 让 `=` 也进预处理器 | `=` 的值依赖汇编期符号（`$`、段偏移），预处理期求不出来 |

## 4. 后果与复审

- **正面**：批次边界清晰，每批都能独立验证与回滚；
  B1 立即消除两处误诊断；B2/B3 覆盖真实 MASM 源最常用的构造。
- **负面**：MASM 预处理器是与 NASM 预处理器并列的第二套实现，
  维护面积增加；`@@` 重写引入一次 IR 遍历。
- **复审触发**：需要 `OPTION` 语义、HLL 项、
  `INVOKE` 高级传参、MASM 对象输出，
  或 MASM 6.11 之外的基准（如 MASM 5.0 的 `ENDP` 前必须 `RET` 之类）。
