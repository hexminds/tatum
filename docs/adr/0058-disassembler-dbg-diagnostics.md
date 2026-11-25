---
title: 反汇编与交互前端的诊断（DS / DB）
doc_id: ADR-0058
adr_id: ADR-0058
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0058 反汇编与交互前端的诊断（`DS` / `DB`）

- 状态：Accepted（2026-11-21，D1–D9 经用户卡片确认）
- 相关：`ADR-0056`（诊断码与分级）、`ADR-0057`（按码抑制）、
  `ADR-0053`（反汇编共享数据表）、`ADR-0052`（`tatum-dbg`）、
  `design-disassembler.md` §7/§8、`diagnostics.md`、`reference/tatum-dbg.md`
- 上游：ADR-0056 D1 的 11 个前缀里 `DS`/`DB` 仍为零码；
  ADR-0056 D2「无码输出路径已删除」在这两个模块上尚未落地

## 1. 背景

ADR-0056 把「码是必需契约」写死，TC-080 删掉了无码输出路径，TC-079 报出
覆盖率 592/592 = 100%。但那个 100% 的口径是**统计 `diag_*` 调用点**，不包
括裸 `fprintf(stderr, ...)`。实测 `src/` 下还剩 **27 处**裸 stderr 输出：
`dbg.c` 23 处、`disasm_cmd.c` 4 处（`diag.c` 的 4 处在渲染器内，合法）。
也就是说 DS/DB 两个前缀不是「等新功能」，而是**已经存在的无码出口**被
统计盲区挡在门禁之外。

第二个缺口更严重：**反汇编器的「未识别」完全静默**。`lang_disasm_one()`
的设计是「永不失败」，认不出就退成 `db 0xXX`，上层只拿到一个 `known = 0`
布尔。实测 `--disasm-bits 32` 处理 `90 66 8E C0 D6 66 67`：

```text
00000000  90                       nop
00000001  66 8E                    db 0x66, 0x8E
00000003  C0 D6 66                 rcl dh, 0x66     ← 在指令中间重同步
00000006  67                       db 0x67
```

`66 8E` 认不出后只吃掉 2 字节便重新同步，把紧随的数据解成了一条不存在的
`rcl dh, 0x66`。**stderr 一个字都没有，退出码 0**。`known = 0` 这一个布尔
混了四种性质完全不同的情况：

| 情况 | 代码路径 | 用户该怎么处理 |
| --- | --- | --- |
| 未知操作码 | 没有任何形式匹配 | 这段可能根本不是代码 |
| 指令截断 | `trunc:` 标号，剩余字节不够 | 文件被截了，或起点不对 |
| 只有前缀、没有操作码 | `!scan_prefixes(&c)` | 同上 |
| 解码成功但 Tatum 汇编不回原字节 | `store_mem_width_differs` / `unrep_len` | 二进制来自别的汇编器，属语法表达力边界 |

前两类是「这段不是合法 x86」，后两类是「是合法 x86，但不是 Tatum 能写出来
的」——混在一起，用户既无法判断问题性质，也不知道该不该继续读这份清单。

第三个小缺口：`tatum-dbg` 的 23 处工具级消息（`tatum-dbg: unknown command
'x'`）没有级别、没有码，与同进程里走 `dbg_sink` 的汇编诊断
（`<dbg>:3: error[AS014]: ...`）是两套形态。

## 2. 决策

**D1 引擎只多一个「原因」，不改「永不失败」契约。**

`LangDisasmInsn` 增加字段

```c
/* 未识别的原因（ADR-0058 D2）。known == 1 时恒为 DS_REASON_NONE。 */
int reason;
```

取值 `LANG_DISASM_OK / UNKNOWN / TRUNCATED / PREFIX_ONLY / UNENCODABLE`。

`lang_disasm_one()` 的返回长度契约、`known` 语义、`db` 的输出形态**全部不变**：
反汇编器依旧没有「错误」这个出口（`design-disassembler.md` §8）。`reason`
只是把已有的四条内部路径如实上报，日志与统计完全由出口层决定。

不把原因写进 `db` 文本（`db 0x66 ; unknown`）——文本必须始终能被 Tatum
重新汇编出相同字节，注释会破坏往返判据。

**D2 四类未识别各一个码，另加一个汇总码，全部是 `warning`。**

| 码 | 级别 | 触发 | 消息形态（英文，与既有诊断一致） |
| --- | --- | --- | --- |
| `DS001` | warning | 没有任何形式匹配 | `no instruction matches 0x66 0x8E` |
| `DS002` | warning | 剩余字节不够构成一条指令 | `instruction truncated: 3 of 5 bytes available` |
| `DS003` | warning | 有前缀但没有操作码 | `prefix byte 0x67 with no following opcode` |
| `DS004` | warning | 解码成功但 Tatum 汇编不回原字节 | `bytes 0x66 0x8E 0xC0 are valid x86 but not expressible in tatum syntax` |
| `DS005` | warning | 运行结束时的汇总 | `3 of 7 bytes (42.9%) left as data: DS001 x2, DS003 x1` |

四类分开的理由是**处置完全不同**（见 §1 的表）：把 DS001 与 DS004 合并会
让「这段不是代码」和「这段是代码只是 Tatum 写不出来」失去区分，而后者正是
`design-disassembler.md` §8.1 一直在维护的那类边界。

`DS005` 的百分比 `P` 保留一位小数；分母是本次输入的字节总数，分子是所有
`db` 序列长度之和（DS002/DS003 吃掉的字节也计入）。

`disasm_cmd.c` 现有的 4 处裸输出改用**既有** IO 码，不新增码：
打不开输入 = `IO006`、`malloc/realloc` 失败 = `IO001`、读取失败 = `IO005`。
级别 `error`，退出码 1 与现在一致。

**D3 坐标是「输入文件 + 字节偏移」，渲染 `file:+0x1A:`。**

反汇编没有源码行号，硬套 `line` 会渲染出 `s.bin:1:` 这种看着像行号、
其实是偏移的坐标。ADR-0052 D6 已经把「会话序号」当作 `tatum-dbg` 的坐标
（理由：INV-06 要的是**可定位的坐标**，不是「磁盘行号」），本 ADR 沿用同一
判断：对反汇编，最自然的坐标是字节偏移。

实现上**不动 `diag.c`、不动 `TatumDiagSink` 签名**：`disasm_cmd.c` 自带一个
`disasm_sink()`（与 `dbg.c` 的 `dbg_sink` 同一模式），`diag_bind` 之后所有
DS 诊断都经它渲染：

```text
s.bin:+0x1: warning[DS001]: no instruction matches 0x66 0x8E
```

偏移用大写十六进制、带 `+0x` 前缀、**不补零**（`%X` 直出），与清单地址列同为
十六进制便于和行对齐。`line` 字段在 disasm 上下文里承载偏移（`DIAG_MAX_OFFSET =
INT_MAX` 为上限，超过即退化为无位置形态），这条约定只写在 `disasm_cmd.c`，不改
公共头。

**空位置用 `-1` 而不是 `0`**：`line == 0` 在 `diag` 的公共语义里表示「无行号」，
但偏移 `0` 是合法坐标（文件头第一个字节认不出是最常见的情形），两者只能用符号
区分。因此 `disasm_sink` 判 `line >= 0` 就渲染偏移、`line < 0` 才退化成无位置
形态；汇总行故意传 `-1`（它不是某个字节的坐标，而是整份输入的统计）。这条是
落地时发现的：最初按 `line > 0` 判，`8C 00` 这种「第一个字节就写不出」的输入
永远丢坐标。

**D4 默认开，按「类」聚合：每类只报首条 + 运行末尾一行汇总。**

一个 1 KB 的随机字节块实测有 433 条指令、19 条 `db`；非代码段里 1 字节
1 行会在几 KB 的文件上直接刷掉上千行 stderr，把真正要看的清单挤走。

规则：
1. 每一类**第一次**出现时发一条完整诊断（带该条自己的偏移与字节）；
2. 同类后续只计数，不再输出；
3. 运行结束时若任一计数非零，发一条 `DS005` 汇总（带各类计数）；
4. 被 `--suppress` 掉的类**不计数**——抑制的语义是「我不关心这条」，
   汇总里再出现它就是与 ADR-0057 D4 的「完全丢弃」自相矛盾。

**D5 `--disasm` 开始读配置文件，三个抑制来源与批处理对齐；配置错就报错终止。**

`--disasm` 原先刻意「不进前端、不读配置、不写产物」（`cli.c` 的注释与
`guide-user-manual.md` 都这么写）。本 ADR **推翻其中的「不读配置」**：

- 抑制的三个来源（`TATUM_SUPPRESS` / `"suppress"` / `--suppress`）必须
  一致，否则「我在 `tatum.jsonc` 里关了 DS001，为什么反汇编还报」是必然
  会遇到的问题；
- 配置文件非法是**用户已经犯的错**，静默跳过等于把它藏起来。用户口径：
  「配置文件错直接提示，终止程序运行」——与本工具其它路径
  （`CL012`/`CL013`，退 2）完全一致。

```text
$ echo '{ bad json' > tatum.jsonc
$ tatum --disasm fw.bin
tatum: error[CL013]: tatum.jsonc:2: ... : invalid JSON
$ echo $?
2
```

代价是 `--disasm` 不再「在任何目录都能跑」：工作目录里有坏掉的
`tatum.jsonc` 时它会失败。这个代价被接受，理由是一致性比「反汇编恰好
不需要配置」的便利更重要，而且用户可以用 `--no-config` 显式绕开。

实施次序：`--disasm` 的**选项冲突校验留在原位**（`CL008` 无输入、
`CL006` 与 `-o`/`--list`/`--emit-asm`/`--dump-tokens` 互斥），**执行点
移到配置合并之后**、`--show-config actual` 之前——保持既有优先级
（`--disasm` 仍压过 `--show-config actual`）。`--config`/`--no-config`
的互斥校验（`CL006`）因此对 `--disasm` 也开始生效。

**D6 `tatum-dbg` 的 23 处工具级输出打码，形态 `tatum-dbg: <level>[<code>]: msg`。**

`dbg_sink` 增加一个分支：`file == NULL && line == 0` 时渲染工具级形态
（`tatum-dbg: error[DB007]: unknown option`），其余分支不变（会话诊断仍是
`<dbg>:N:`）。`main()` 在建 `Dbg` **之前**先 `diag_init` + `diag_bind`，
这样 `parse_args` 阶段的启动参数错误也走同一个 sink——否则启动期的 5 处
错误会落到 `diag.c` 的默认 sink 上渲染成 `tatum: ...`，同一个进程两种前缀。

码按语义拆（不按调用点）：

| 码 | 触发 |
| --- | --- |
| `DB001` | 会话输入行超长被丢弃 |
| `DB002` | 汇编源码缓冲已满，语句被丢弃 |
| `DB003` | 交互会话里输入了不允许的指令/伪指令（`b`/`bits`/`org` 一类） |
| `DB004` | 命令参数取值非法（十六进制地址/条数、`org`、`B` 的位宽） |
| `DB005` | 地址超出镜像范围（`D`/`U`） |
| `DB006` | `W` 写文件失败（打不开、写失败、关闭失败） |
| `DB007` | 启动选项非法（`-b`/`-o` 取值、未知选项、意外参数） |
| `DB008` | 未知命令 |

级别一律 `error`：被拒绝的是「用户这一条输入」，会话继续运行。注意
`tatum-dbg` 的**退出码不由诊断驱动**（交互会话只有启动失败才非 0），
这与批处理「error 出现即退 1」不同，要写进 `reference/tatum-dbg.md`。

**D7 `U` 命令首版不发 DS 诊断。**

`U` 的每一行已经同时显示字节与 `db` 文本，8 行转储里「哪几条没认出来」
一眼可见；再在交互界面上叠聚合行会污染 `U` 的版式（那是契约，见
`design-disassembler.md` §9）。与 ADR-0057 D7「首版不覆盖 `tatum-dbg`」
同一取舍。要开见 §6 条件 3。

**D8 门禁增加第 7 条：裸 stderr 只允许出现在 `*_sink` 函数体内。**

`diag_codes_check` 目前只看 `diag_*` 调用点，这正是 27 处裸输出一直没被
抓住的原因。第 7 条按**结构特征**识别（与第 5 条识别格式化辅助出口同一
手法）：扫描 `src/*.c`，`fprintf(stderr` / `fputs(..., stderr)` 的每一次
出现都必须落在名字以 `_sink` 结尾的函数体里，否则判红并打印文件与行号。

落实后 `src` 里的裸 stderr 只剩 `diag.c:default_sink`、
`dbg.c:dbg_sink`、`disasm_cmd.c:disasm_sink` 三处渲染器，都是合法出口。

**D9 退出码不变。**

`tatum --disasm` 认不全一份二进制不是失败：DS 全是 `warning`，退出码恒 0；
只有输入打不开/读不出（`IO001`/`IO005`/`IO006`）才退 1。这与
`design-disassembler.md` §8「永不失败」和 INV-07 一致。

## 3. 备选与否决

| 方案 | 否决理由 |
| --- | --- |
| 未识别字节直接报 `error` 并退 1 | 与「反汇编器永不失败」直接冲突；`U` 的用途就是转储任意字节，退 1 等于让工具不可用 |
| 原因写进 `db` 文本（`db 0x66 ; unknown`） | 注释破坏往返判据：文本必须能被 Tatum 重新汇编出相同字节 |
| 四类合成一个 `DS001`，细分只写在 message 里 | 排障时无法只筛「真未知」；四类处置完全不同 |
| 逐条报（不聚合） | 1 KB 随机数据 19 行、非代码段上千行，把清单挤走；且 `--disasm` 的常见调用是「整份二进制过一遍」 |
| 默认关，新增 `--disasm-diag` | 默认发现不了问题，等于不做；该选项还要占一个 CLI 槽位 |
| 坐标用 `tatum: warning[DS001]: ... at offset 0x1` | 偏移只能塞进 message；且要给 INV-06「必须带源位置」开例外（CL 已事实这么做，但没有契约文字） |
| 偏移塞进既有 `line` 字段且不改渲染 | 渲染成 `s.bin:1:`（十进制、看着像行号），坐标单位含糊 |
| 改 `TatumDiagSink` 签名加 offset 参数 | 破坏公共 ABI；为一条内部需求动公开契约 |
| 让 `--disasm` 继续不读配置文件（只取环境变量 + 命令行） | 「`tatum.jsonc` 里关了 DS001 却不生效」是必然会被问到的问题；且配置文件非法时静默跳过，等于把用户已有的错误藏起来。一致性优先（D5） |
| 让 `U` 也发 DS 诊断 | 交互式 8 行转储里 `db` 与字节已可见，聚合行会污染 `U` 的固定版式 |
| 把 27 处裸 `fprintf` 都改成 `diag_*` 而不加门禁 | 下一次新增裸输出又要靠人眼；ADR-0056 D2 的承诺（无码路径已删除）必须由门禁保证 |

## 4. 后果

- **新增 5 个码**：`DS001`…`DS005`；新增 8 个码 `DB001`…`DB008`。码表
  424 → **437**。
- **`lang_disasm.h` 增加 `reason` 字段与四个枚举值**（内部头，不属公共 API）。
- **`disasm_cmd.c`**：新增 `disasm_sink()`、聚合计数器与 `DS005` 汇总；
  4 处裸输出改 `IO006`/`IO001`/`IO005`。
- **`cli.c`**：`--disasm` 的选项冲突校验留在原位，**执行点移到配置合并
  之后**（D5）；在调用 `disasm_run_file` 前用合并后的三来源抑制表建立
  `Diag` 并 `diag_bind`，签名增加抑制规格入参。`cli.c` 里「不读配置」
  那段注释与 `guide-user-manual.md`/`09-operations.md` 的对应说法要一起改。
- **`dbg.c`**：`dbg_sink` 增加工具级分支；`main()` 提前 `diag_init`；
  21 处裸输出改 8 个 DB 码。
- **`tests/gen_diag_codes.py`**：新增第 7 条校验 + `--self-test` 8/8。
- **用户可见输出变化**：`tatum --disasm` 默认多出 stderr（可用
  `--suppress DS` 关闭）；`tatum-dbg` 的 21 条消息多出 `error[DB00x]:`。
  两者都要同步 golden 与文档。
- **`--disasm` 的行为变化（D5）**：开始读配置文件，因此配置文件非法
  （`CL012`/`CL013`）会让它退 2——而今天是照常输出清单。
- **不改**：`--disasm` 的 stdout 逐字节不变（最重要的一条回归项）；
  `U` 的版式不变；退出码不变。

## 5. 验证

- **机制级**（`test_lang_disasm`）：四个 `reason` 各一例——`D6`（未知）、
  `B8 01 00`（截断）、`66 67`（只有前缀）、`66 8E C0`（解码成功但汇编不回）；
  并断言 `known == 1` 时 `reason == OK`。
- **契约级**（golden）：`s.bin`（`90 66 8E C0 D6 66 67`）在
  `--disasm-bits 32` 下 stderr 三行（`+0x1` DS001、`+0x6` DS003、
  末尾 DS005 汇总 `3 of 7 bytes (42.9%)`），stdout 与今天逐字节相同，
  退出码 0；`s2.bin`（`8C 00 B8 01 00`）验证 DS004 与 DS002 各自成码且
  偏移 0 渲染成 `+0x0`；
  `--suppress DS` 后 stderr 为空；`--suppress DS001` 后汇总里不含 DS001；
  `tatum.jsonc` 里写 `"suppress": ["DS"]` 时 stderr 同样为空（D5 的
  三来源对齐）；工作目录放一份语法错误的 `tatum.jsonc` 时退 **2** 且报
  `CL013`（D5 的代价）。
- **门禁级**：第 7 条注入一处裸 `fprintf(stderr)` 判红；`--self-test` 8/8；
  `diag_codes_check --check` 报 `OK 437`。
- **交互级**（`test_dbg`，若有）：`tatum-dbg` 输入 `x` 命令输出
  `tatum-dbg: error[DB008]: unknown command 'x'`。
- **回归级**：Debug + Release 完整 ctest 全绿；`--disasm` 与 `U` 的 stdout
  逐字节不变。

## 6. 复审触发条件

1. `--disasm` 因为「目录里有坏掉的 `tatum.jsonc`」而失败，被用户判为噪音：
   退回「只在显式 `--config` 时读配置」，或让 `--disasm` 只为 `suppress`
   一个键读配置。
2. 需要「未识别字节报错并影响退出码」（例如作为二进制校验器用）：
   那是一个新用途，需要独立的开关与退出码定义，不能改 D9 的默认。
3. `U` 需要行内 DS 诊断：届时先定「诊断插在转储的哪一侧」再改版式，
   版式本身是契约（`design-disassembler.md` §9）。
4. `DB` 码需要可抑制：交互会话没有配置入口，届时要加一条交互命令
   或 `tatum-dbg` 的启动选项（ADR-0057 §6 条件 4 的同类问题）。
