---
title: 符号 type 指令（STT_FUNC / STT_OBJECT）
adr_id: ADR-0046
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-19
source_of_truth: true
---

# ADR-0046 符号 `type` 指令：给符号表标出函数与对象

- **状态**：Accepted（用户 2026-11-19 对三个分叉全部选推荐项：独立
  `type` 指令、win64 接受 `object` 写 0、可作用于任意符号；卡见 TC-054）
- **日期**：2026-11-19
- **影响范围**：`src/lang_asm.c`（新指令 + 校验）、`src/lang_obj.{c,h}`
  （符号记录加类型、两个 writer 各一处）、`docs/syntax-v0.1.md`、
  `docs/design-object-files.md`；语言可见行为：新增一条指令
- **相关**：`roadmap` §12 的 P9 剩余项（Mach-O 之外的另一支）；ADR-0045
  （win64 writer）

## 1. 背景与问题

现在所有符号都写 `STT_NOTYPE`（`design-object-files.md` §3.1 原文：
「所有符号 type=STT_NOTYPE（初版不做 `type` 指令）」）。后果不是「看起来
不专业」，而是三件实际的事：

1. **链接器少了一层信息**。`--gc-sections`、`--print-gc-sections`、
   `-ffunction-sections` 的归并、以及 lld 的 `--icf` 都按 `STT_FUNC`
   决定能否按函数粒度处理；NOTYPE 一律被当作「不知道」。
2. **COFF 侧 `Type` 恒 0**，链接器与 PDB 生成器判断不出函数入口。
3. **反汇编/调试工具显示退化**：`objdump -t`、`readelf -s` 里全是
   `NOTYPE`，人工核对符号表时看不出哪是函数、哪是数据。

`-f win64`（TC-053）落地后，「同一份源、两种对象格式」已经是产品的承诺，
类型信息也该在两边都表达出来。

### 实测基线（NASM 3.02）

| 源 | `-f elf64` 的 `st_info` | `-f win64` 的 `Type` |
| --- | --- | --- |
| `global a1:function` | `0x12`（GLOBAL + FUNC） | `0x0020` |
| `global a1:object` | `0x11`（GLOBAL + OBJECT） | **报错**：`unrecognised symbol type 'object'` |
| `global a1:data` | `0x11`（GLOBAL + OBJECT） | 同上报错 |
| `extern baz:function` | `0x12` + `SHN_UNDEF` | `0x0020` + `SectionNumber 0` |
| 未声明类型 | `0x10`（GLOBAL + NOTYPE） | `0x0000` |

两条附带事实：NASM 只允许**在 `global`/`extern` 行上**带类型，裸标签级的
`loc: function` 会报 `instruction expected`；`data` 与 `object` 在 ELF 侧
同义（都写 OBJECT），COFF 侧两个都不收。

## 2. 决策

### D1 独立指令 `type <name> <kind>`，不给 `global`/`extern` 加 `:kind` 后缀

```asm
type add function
type counter object
```

理由：

- 现有 `global a, b, c` 是**逗号分隔的纯名单**，`split_operands` 与
  `merge_local_refs`（`.name` 归属）都按「每项一个标识符」写死。加
  `:kind` 后缀要让每个项再拆一级，且 `global a, b:function` 里
  「`function` 只修饰 `b` 还是修饰整串」没有直觉答案。
- 本项目「明确优于隐式」：类型是符号的属性声明，与「让符号可见」
  （`global`）是两件事，用两条指令各自表达更清楚。
- NASM 的 `:kind` 写法是语法宿主的产物（`global` 后面本来就是
  `name[:type]` 列表），我们没有这个包袱。

名字操作数同样走 `merge_local_refs`，所以 `.name` 形式可用
（`type .loop function` 归属到当前归属基），与 `global`/`extern` 一致。

### D2 kind 词表只有 `function` 与 `object`

不收 NASM 的 `data` 别名（两词一义会让「同一个东西有两种写法」进入
规范）；不收 `notype`（默认值就是它，写出来只是噪声）。非法词报：

```text
a.asm:3:12: error: unknown symbol type 'data'; expected 'function' or 'object'
```

词表大小写不敏感（`FUNCTION` 同样接受），与 `global`/`EXTERN` 等既有
指令的处理一致。

### D3 可作用于任意符号，不要求是 `global`

`type` 之后校验「该符号在文件里有定义，或已 `extern` 声明」，二者皆无则
在第一趟末报 `type symbol 'x' is not defined`（与 `global symbol 'x' is
not defined` 同一时机、同一措辞风格）。

- **不要求 global**：本地符号同样进 `.symtab`（ELF 里是 LOCAL），
  `STT_FUNC` 对 LOCAL 合法且有用（调试器要它）。NASM 拒收本地符号的
  类型只是因为它的语法没地方写，不是格式限制。
- **允许前向**：`type` 可以写在定义之前，与 `global` 前置声明同类。
- **允许 extern**：`extern` 符号带 FUNC 是链接期有意义的（PLT/桩判断）。

### D4 映射表

| kind | ELF64 `st_info` type | COFF `Type` |
| --- | --- | --- |
| 未声明 | `STT_NOTYPE`(0) | `0x0000` |
| `function` | `STT_FUNC`(2) | `0x0020`（`DTYPE_FUNCTION << 4`） |
| `object` | `STT_OBJECT`(1) | `0x0000` |

COFF 的 `object` 写 0 而不是某个 `T_*` 类型码：`IMAGE_SYM_TYPE_CHAR/
SHORT/INT/…` 是**调试符号**的基本类型描述，对象符号（数据）在 MSVC 的
产物里也是 0，链接器不读它。因此「`object` 在 COFF 上没有可写的东西」
是符合规范与工具链事实的，不是偷懒。

**与 NASM 的刻意差异**：NASM 的 win64 后端直接拒收 `object`/`data`。
我们接受并写 0，理由是「同一份源应该能同时编 `-f elf64` 与 `-f win64`」，
而 NASM 那条限制是它后端没实现，不是 COFF 的要求。此差异记入
`syntax-v0.1.md` 的格式差异清单。

### D5 幂等与冲突

- 同一符号重复声明**相同**类型 → 幂等，允许（与重复 `global x` 一致）。
- 声明**不同**类型 → 报 `symbol 'x' already has type 'function'`
  （报在第二次声明处，带行列号）。
- `type` 在 flat binary 下报 `'type' requires an object format (elf64 or
  win64)`，与 `global`/`extern` 同一处理（D4 的 `org` 口径）。

### D6 不改 `st_size`，不做函数体大小

`st_size` 仍恒 0（`design-object-files.md` §5 现状）。`function` 类型
并不要求非零 size——ELF 允许 `st_size = 0` 的 FUNC 符号，链接器不依赖它。
算 size 要「下一个标签/节末 − 符号值」，跨节、对齐填充、多条入口都会
让语义含糊，属于另一个决策；本 ADR 明确不做。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `global foo:function`（NASM 写法） | 要改 `split_operands` 与每项的 `.name` 归属；`global a, b:function` 语义含糊 |
| 标签级 `foo: function` | 与 `foo: dq 0` 的标签冒号语法冲突，解析要先看后面跟的是类型词还是指令 |
| 只允许 `global`/`extern` 符号带类型 | 本地符号在 ELF 里也进 `.symtab`，拒绝没有格式依据；还会把 `type` 与 `global` 的书写顺序绑死 |
| COFF 侧照 NASM 拒收 `object` | 同一份源无法跨格式；拒收的理由是 NASM 后端没实现，不是 COFF 规范 |
| COFF 的 `object` 写 `T_DWORD`(15) 之类 | 那是调试符号的基本类型码，链接器不读，写了反而与 MSVC 产物不一致 |
| 顺手把 `st_size` 也算出来 | 跨节/对齐/多入口的语义要单独决策，混进来会让本卡验收标准不可判定 |

## 4. 后果

- `LangObjSym` 加一个 `sym_type` 字段（内部枚举，取值与 ELF `STT_*`
  数值对齐：0/1/2），`asm_finalize_obj()` 原样带进 `LangObj`。
- `lang_obj_add_sym()` 改为返回新符号下标（现有调用点忽略返回值即可，
  测试不受影响），便于「先建记录、后置类型」。
- ELF writer 的 `st_info` 与 COFF writer 的 `Type` 各改一处；节符号
  （`STT_SECTION`）不受影响。
- 新增三条诊断：`unknown symbol type '…'`、
  `type symbol '…' is not defined`、`symbol '…' already has type '…'`，
  外加 flat binary 下的 `'type' requires an object format`。
- 文档：`syntax-v0.1.md` 的指令清单与格式差异、`design-object-files.md`
  的 §3.1（符号表）、§5（ELF 符号）、§7.4（COFF 符号）。
- **不做的事**：不算 `st_size`、不加 `tls`/`common` 类型、不支持一条
  指令带多个符号名（有意保持「一条声明一个符号」，将来要加列表也不破坏
  现有写法）。

## 5. 复审触发条件

1. 需要 `st_size`（函数体大小、`/Gy` 折叠、`--icf` 的等价判断）时。
2. 需要 `tls`/`common`/`weak` 之类更多符号属性时——那时应合并成一次
   「符号属性表」的重构，而不是逐条加指令。
3. NASM 的 win64 后端开始接受 `object`/`data` 时（基线行为变了，
   §2 D4 的差异说明要重写）。
