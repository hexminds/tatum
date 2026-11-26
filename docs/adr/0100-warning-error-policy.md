---
title: 警告分级（-W/-w 选项族与 warning→error 提升）
adr_id: ADR-0100
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-26
source_of_truth: false
---

# ADR-0100 警告分级（-W/-w 选项族与 warning→error 提升）

- **状态**：Accepted（2026-11-26，用户卡片批准 TC-137 按现方案开工）
- **日期**：2026-11-26
- **影响范围**：`include/tatum/tatum.h`、`src/cli.{c,h}`、`src/diag.{c,h}`、
  `src/diag_codes.def`、`tests/`、受控文档。
- **相关**：ADR-0056（码与分级）、ADR-0057（按码抑制）、ADR-0059
  （抑制统计）、ADR-0068 D3（明确无 `-Werror` 层）、ADR-0074 D3
  （`--syntax` 与 CLI 正交）、`docs/comparison/nasm-gap-analysis-2026-11.md`
  §1 T8、NASM 3.02 实测。

## 1. 背景与取证

### 1.1 NASM 3.02 实测（`nasm -h -w`，2026-11-26）

```
-w+x           enable warning x  (also -Wx)
-w-x           disable warning x (also -Wno-x)
-w[+-]error    promote all warnings to errors (also -Werror)
-w[+-]error=x  promote warning x to errors (also -Werror=x)
```

`-h -w` 列出 60 余个语义类（`user`、`pp-macro-redef-multi`、
`number-overflow`、`label-orphan` …），各自标注 `[on]` / `[off]` /
`[error]` 默认档。对同一份 `; %warning hello-from-user / mov eax, 1`
逐例独立目录实测：

| 参数 | 退出码 | 产物 | stderr |
| --- | --- | --- | --- |
| 无 | 0 | 6 B | `a.asm:1: warning: hello-from-user [-w+user]` |
| `-Werror` / `-w+error` | 1 | 无 | `a.asm:1: error: hello-from-user [-w+error=user]` |
| `-Werror=user` | 1 | 无 | 同上（保留原类标签） |
| `-Wno-user` | 0 | 6 B | 空 |
| `-Werror -Wno-error=user` | 0 | 6 B | `warning … [-w+user]` |
| `-w-error` | 0 | 6 B | `warning … [-w+user]` |
| `-Wfoobar`（未知类） | 0 | 6 B | 空（`unknown-warning` 类默认 off） |

结论：NASM 的 `-W` 族是**按语义类**的，enable/disable 与
promote/demote 是两套正交开关；提升后级别变 error，退出码 1、
无产物，文案仍带原类标签。

### 1.2 Tatum 现状

- 诊断码 491 个、11 个两位前缀（`AS CL DB DS EX IO LX OB PA PP SY`），
  抑制在 `src/diag.c:report()` 的 `emit()` 之前按码/前缀判断
  （ADR-0057 D4：完全丢弃，不计数、不进 sink、不触发 trace）。
- warning 不影响退出码（`include/tatum/tatum.h:82-88`），
  `--suppress` 三来源并集、没有减法（ADR-0057 D3），
  `--show-suppressed` 的 `CL020` 直接走 `emit()` 绕过抑制（ADR-0059 D3）。
- 现存 warning 码：`PP023/026/027/063/064/065/072/084/085/089/093/100/103`、
  `AS241`（仅 `--number-overflow warn`）、`DS001`–`DS005`。
  note 码：`CL020`、`EX015`、`SY002`、`PP073/074/105`。
  **没有默认 off 的 warning**（`AS241` 是 opt-in 的替代码，原位置默认报
  error `AS023`，见 ADR-0068 D3/D4）。
- ADR-0068 D3 已明确登记「本实现没有 `-Werror` / `-Wno-error` 这一层」。
  本 ADR 就是补这一层，不改变 ADR-0068 的字节口径。

## 2. 决策

### D1 CLI 形态：照抄 NASM 的拼写，类别改用 Tatum 两位前缀

| 形式 | 语义 |
| --- | --- |
| `-Werror` / `-w+error` | 全局提升所有 warning 为 error |
| `-Wno-error` / `-w-error` | 取消全局提升（默认档） |
| `-Werror=<spec>` / `-w+error=<spec>` | 只提升 `<spec>` 命中的 warning |
| `-Wno-error=<spec>` / `-w-error=<spec>` | 只取消 `<spec>` 的提升 |
| `-Wno-<spec>` / `-w-<spec>` | 等价于 `--suppress <spec>`（禁用该 warning/note） |

`<spec>` 与 `--suppress` 共用词表：两位前缀或五位码，大小写敏感。
`-Werror=PP072` 只提升脚本主动告警；`-Werror=PP` 提升整个前缀。
`-Wno-error` 与 `-Wno-<spec>` 是两种不同操作（前者 demote，后者
disable），按拼写区分，不做模糊匹配。重复选项按出现顺序处理。

### D2 只提升 warning；note 与 error 的既有规则不变

`note` 是附加上下文（宏回溯链、定义处附注、抑制汇总），提升它会把
正常成功路径变成失败路径，且 NASM 没有 note 这一层。实现上只在
`level == DIAG_WARNING` 时考虑提升。`error` 恒不可抑制（ADR-0057 D1），
`--suppress` 的既有校验与 `CL017/018/019` 文案不变。

### D3 抑制先于提升；不提供 `-W+<spec>` 的恢复语义

`report()` 的顺序为：位置重映射 → 抑制判定 → 提升判定 → 计数/输出。
因此 `--suppress PP072 -Werror` 仍丢弃该条，不产生 error；这与
NASM 的 `-Wno-user -Werror` 一致（禁用优先于提升）。

`-W<spec>` / `-w+<spec>` 这类**纯 enable** 写法报新码 `CL023`
（"warning … is enabled by default; …"），因为 Tatum 没有默认 off 的
warning，接受它只能是空操作；若此前被 `-Wno-`/`--suppress` 关掉，
接受它还会与 ADR-0057 D3 的「并集、无减法」冲突。明确报错好过
「以为恢复了其实没恢复」。`-Werror` / `-w+error` 是提升而非 enable，
不受本条限制。

### D4 提升状态：全局布尔 + 按规格覆盖

在 `Diag` 内维护 `warn_error_all`（默认 0）与有序的规格覆盖表
（每项为 "提升/取消" + 规格码）。判定时**精确码优先于两位前缀**，
同级以最后一次出现为准：

| 组合 | PP072 | PP023 |
| --- | --- | --- |
| `-Werror` | error | error |
| `-Werror -Wno-error=PP072` | warning | error |
| `-Werror=PP072` | error | warning |

规格必须指向至少一个 warning 码：写成 error 码或未登记规格报
`CL023`；写成只覆盖 note 的前缀/码同样报 `CL023`（避免用户以为
提升生效）。

### D5 实现位置与公共 API

- `src/diag.c:report()`：抑制之后、错误上限/计数之前把 `level` 从
  `DIAG_WARNING` 改成 `DIAG_ERROR`；文案与码不变。`emit()` 与
  `report_limit()` 看到的都是提升后的级别，回溯钩子照常触发。
- `include/tatum/tatum.h` 的 `TatumOptions` 增 `int warn_error` 与
  `const char *const *warn_error_specs` / `int n_warn_error_specs`
  （规格字串形如 `"PP072"` / `"-PP072"`，负号表示 demote）。
  CLI 把 `-W…` 解析后填入；库调用方不填即默认无提升。
- `src/cli.c`：新增选项与解析，非法规格统一 `CL023`；CLI 的
  `-Wno-<spec>` 直接并入 `cfg.suppress`，复用 ADR-0057 的三来源并集。
- `src/diag_codes.def` 增 `CL023`（error）并重生成码表；
  不复用 `CL018`（文案是 "invalid suppress spec"，会误导）。

### D6 本卡不加配置文件键

NASM 本身没有配置文件；`--suppress` 的配置键是 Tatum 自己的扩展，
但提升层是 CLI 语义的直接移植，加配置键会额外引入两份 golden 与
优先级矩阵。本卡只做 CLI + 公共 API 字段，`--show-config` 输出不变。
需要时另开卡（见 §5 复审触发条件 3）。

### D7 退出码、产物与既有判据零变化（未提升时）

提升后的 warning 计入 `diag_error_count()`，因此退出码为 1、受
`--max-errors` 约束、走既有「有错不产出」路径；不新增输出通道。
未给 `-W` 选项时，所有 golden、三判据、`--show-suppressed`、
对象字节、清单与 `-E` 输出逐字节不变。

### D8 类别词表不照搬 NASM 的语义分类

不建立 `user` / `pp-macro-*` / `number-*` 等第二套类名与映射表：
Tatum 的两位前缀已经是稳定的类别词表（ADR-0056 D1），再叠一层会让
同一条码有两个名字。登记为与 NASM 的**有意偏离**：
`-Werror=PP` 对应 NASM 的一组 `pp-*` 类，粒度不同但语义等价。

## 3. 否决的方案

- **甲：照搬 NASM 全部 warning 类与默认档**。要给 491 个码重新分类、
  维护第二套词表，且多数 NASM 类（`float-denorm`、`reloc-abs-*` 等）
  在 Tatum 无对应诊断；收益只是拼写一致，成本是长期双份维护。
- **乙：在 sink 出口做提升**。计数、`--max-errors`、回溯钩子与退出码
  都在 `report()` 里决定，出口提升会产生「级别是 error 但退出码 0」
  的分裂状态。
- **丙：`-W+<spec>` 做抑制表减法**。要改 ADR-0057 D3（三来源并集、
  无减法）并追踪规格来源，牵动环境变量/配置/CLI 三处优先级；本卡
  不碰既有契约，改用 D3 的明确报错。
- **丁：同步加配置键**。双份 golden 与优先级测试，而 CLI 已覆盖全部
  语义（D6）。
- **戊：note 也参与提升**。note 是附加说明，提升会把宏回溯链本身
  变成失败原因，与 NASM 也无对应。

## 4. 负面后果

- NASM 脚本里 `-Wuser` 一类 enable 写法在 Tatum 报 `CL023`，需要删掉
  该参数；这是有意偏离，写进对比报告。
- `-Wno-<spec>` 与 `--suppress` 同义，无法表达「配置里抑制、命令行
  恢复」（ADR-0057 D3 的既有约束）。
- 提升后 warning 计入 errors，会影响仓内 9 处以
  `diag_error_count()` 判定「是否出现新问题」的恢复/兜底路径；这在
  `-Werror` 下是预期行为，但要逐处复核，不允许出现「提升后静默
  吞掉第二条诊断」。
- `TatumOptions` 增字段属公共结构变化（项目未承诺二进制 ABI 稳定）。

## 5. 复审触发条件

1. 出现任何**默认 off** 的 warning 码 → 重审 D3 的 enable 拒绝，
   届时要同时定义恢复语义与优先级。
2. 用户要求「配置抑制、命令行恢复」或 `-W+<spec>` → 先改 ADR-0057
   D3，再改本 ADR。
3. 用户要求配置文件支持提升层 → 新开 ADR，同时补 golden 与优先级矩阵。
4. NASM 升级改变 `-W` 语义（当前基线 3.02）→ 重新取证 §1.1。
5. 提升后出现产物/清单差异或既有 golden 非预期变化 → 停实现，
   按 `change-control.md` §4 记偏离并等人工决策。

## 6. 验证

1. **取证**：§1.1 的 8 组 NASM 实测逐条留档，新增选项拼写在
   `nasm -h -w` 中可查。
2. **红→绿**：先加黑盒用例（建议 10 例）确认全红：全局提升、
   按码提升、按前缀提升、demote 覆盖、禁用优先、`--suppress`
   不被提升、纯 enable 报 `CL023`、error 码规格报 `CL023`、
   note 不提升、退出码与无产物。
3. **零变化**：不带 `-W` 的 Debug/Release CTest、`unit_tests.py`、
   三判据（NASM 语法/宏/语料矩阵）、七道门禁全绿且 golden 逐字节不变。
4. **文档**：`syntax-v0.1.md` §9 CLI 覆盖表、`nasm-gap-analysis` T8、
   `development-status.md` / `development-log.md` / 会话交接同步；
   诊断码计数与 ADR 索引由门禁校验。
