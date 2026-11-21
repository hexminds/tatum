---
card_id: TC-082
title: 反汇编诊断（DS001–DS005，reason 上报 + 聚合，ADR-0058）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0058, ADR-0056, ADR-0057, ADR-0053]
related_task: [TC-081, TC-066]
related_inv: [INV-06, INV-07]
---

# TC-082 反汇编诊断

## 目标

让 `tatum --disasm` 在被解码的字节不是合法 x86、或被截断、或「是合法 x86
但 tatum 写不出来」时开口说话：四类原因各一个码（`DS001`–`DS004`），运行末尾
一条汇总（`DS005`）。默认开、按类聚合、退出码不变。

同时清掉 `src/disasm_cmd.c` 的 4 处裸 `fprintf`（统计盲区的一部分）。

## 依据

- `docs/adr/0058-disassembler-dbg-diagnostics.md` D1–D5、D8、D9
- `docs/design-disassembler.md` §8（四类未识别的现状）与 §9（两个出口共用
  同一个渲染函数）、§7（「要提示这是 VEX/EVEX 不是坏字节是上层的事」）
- 用户已定：坐标 = 文件 + 字节偏移；默认开 + 聚合；四类分开成码

## 变更级别与理由

L2：`--disasm` 的 stderr 从「恒空」变成「有内容」，属 CLI 契约变化
（INV-07）；新增 5 个码与门禁第 7 条。不破既有字节：stdout 逐字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**

   | 文件 | 改什么 |
   | --- | --- |
   | `src/lang_disasm.h` | `LangDisasmInsn` 加 `int reason`；新增 `LANG_DISASM_OK/UNKNOWN/TRUNCATED/PREFIX_ONLY/UNENCODABLE` 枚举 |
   | `src/lang_disasm.c` | 四条返回路径各填一次 `reason`；加一个「是否撞到截断」的局部标记 |
   | `src/disasm_cmd.c` | 新增 `disasm_sink()` 与聚合器；4 处裸输出改 `IO006`/`IO001`/`IO005`；`disasm_run_file` 增抑制表入参 |
   | `src/cli.c` | `--disasm` 分支在调用前建 `Diag`、灌环境变量与 `--suppress`、`diag_bind` |
   | `src/diag_codes.def` | 追加 `DS001`–`DS005` |
   | `src/diag_codes_table.h` / `docs/diagnostics.md` | 重新生成 |
   | `tests/gen_diag_codes.py` | 第 7 条校验（裸 stderr 只能在 `*_sink` 内）+ `--self-test` 7 → 8 |
   | `tests/golden/run_disasm.cmake`（新增） | 反汇编专用运行器，见第 5 项 |
   | `tests/golden/cases/` + `expected/` | 四个 DS 用例（全开 / `--suppress DS` / `--suppress DS001` / 干净输入） |
   | `tests/unit/test_lang_disasm.c` | 四个 `reason` 各一例 |

2. **取向：`reason` 怎么填**

   `lang_disasm.c` 里三条出口：

   ```
   !scan_prefixes(&c)              → PREFIX_ONLY（已读前缀全按 db 输出）
   goto trunc（rd8 返回 < 0）      → 置 truncated 标记
   trunc: 标号处                    → 若 unrep_len > 0 则 UNENCODABLE
                                      否则若 truncated 则 TRUNCATED
                                      否则 UNKNOWN
   正常返回（手写族/候选命中）      → OK
   ```

   `UNENCODABLE` 优先于 `TRUNCATED`：`unrep_len` 只会在「解码成功但
   `store_mem_width_differs`」时被抬高，那时字节是够的。

   引擎**不碰 stderr**、不建 `Diag`、不计数——它连 `diag.h` 都不 include。
   这条边界是 D1 的落地形式，也是「永不失败」不被破坏的保证。

3. **取向：坐标与聚合都在 `disasm_cmd.c`**

   ```c
   /* line 承载字节偏移（ADR-0058 D3）；只在本文件成立，不改 diag.h。 */
   static void disasm_sink(void *user, int level, const char *code,
                           const char *file, int line, int col,
                           const char *message);
   /*   渲染 file:+0x%X: <level>[<code>]: <message>                     */
   ```

   `col` 恒为 0；`file` 为输入路径。偏移 > `INT_MAX` 时退化为无位置形态
   （`file: <level>[<code>]: msg`），并只可能出现在 >2 GiB 的输入上。

   聚合器是 `disasm_cmd.c` 里的局部结构：

   ```c
   typedef struct { unsigned long long bytes, db_bytes, total;
                    unsigned hits[4]; unsigned long long off[4]; } DsStats;
   ```

   首条判定 = `hits[k] == 0` 时发完整诊断，之后只 `hits[k]++`；末尾若
   `db_bytes > 0` 发一条 `DS005`。**被抑制的类不进 `hits`**：`report()` 在
   调 sink 之前就把被抑制的 warning 丢弃了，所以「首条是否已发」要由
   `Diag.suppressed` 的增量判断，不能只看 `hits`——实现上在发之前记一次
   `d.suppressed`，发完再比，相等说明被丢弃，此时不增 `hits`。

4. **兼容性与影响面**

   - `--disasm` 的 **stdout 逐字节不变**（最重要的一条），只多 stderr。
   - `--disasm` **开始读配置文件**（ADR-0058 D5，对「不读配置」既有契约的
     正式推翻）：选项冲突校验（`CL008`/`CL006`）留在原位，**执行点移到
     配置合并之后**、`--show-config actual` 之前，保持 `--disasm` 压过
     `--show-config actual` 的既有优先级。抑制的三个来源因此全部生效。
   - 配置文件非法时 `--disasm` 退 2（`CL012`/`CL013`），与其它路径一致；
     `--config`/`--no-config` 互斥校验（`CL006`）也开始对它生效。
   - `cli.c` 里「不进前端、不读配置、不写产物」的注释改成「不进前端、
     不写产物」，`guide-user-manual.md`/`09-operations.md` 的对应说法同步。
   - 退出码不变：DS 全是 warning，`--disasm` 仍恒 0；打不开/读不出才 1。
   - 现有 golden 无 `--disasm` 用例，不需要改既有期望；但 `run_case.cmake`
     丢弃 stderr 且强制 rc==0，不能复用（见第 5 项）。

5. **验证方式**

   - **单测**（`test_lang_disasm`）：`D6` → UNKNOWN；`B8 01 00`（bits 32）
     → TRUNCATED；`66 67` → PREFIX_ONLY；`66 8E C0` → UNENCODABLE；
     `90` → OK。期望值来源：`lang_disasm.c` 的四条返回路径（本文第 2 项），
     字节与 `design-disassembler.md` §8 的例子一致。
   - **golden**：新建 `run_disasm.cmake`，`--disasm` 不接受 `-o`，因此不能
     复用 `run_case.cmake`。运行器三步：
     ① 把 `cases/<name>.tasm`（内容只有 `db 0x66, 0x8E, …`）用
     `--frontend lang -f bin` 汇编成临时 `.bin`——**不往 git 里塞二进制**
     （`.gitattributes` 是 `* text=auto eol=lf`，二进制会被改坏）；
     ② 跑 `--disasm <bin> --disasm-bits N`；
     ③ 分别与 `expected/<name>.out`（stdout）与 `expected/<name>.err`
     （stderr）逐字节比较，并断言 rc。
   - 用例：`disasm_unknown_bytes`（`90 66 8E C0 D6 66 67`，断言 stdout
     四行与今天一致、stderr 三行、rc=0）、`disasm_suppress_all`
     （`--suppress DS`，stderr 空）、`disasm_suppress_one`
     （`--suppress DS001`，stderr 只剩 DS003/DS005 且汇总不含 DS001）、
     `disasm_suppress_config`（工作目录放 `tatum.jsonc` 写
     `"suppress": ["DS"]`，stderr 空——验证三来源对齐）、
     `disasm_bad_config`（同目录放语法错误的 `tatum.jsonc`，期望 rc=2 且
     stderr 含 `CL013`——验证 D5 的代价是显式的）、
     `disasm_clean`（`90 90 90`，stderr 空）。
   - **门禁**：`gen_diag_codes.py --check` 报 `OK 437 / 599`；第 7 条注入
     一处裸 `fprintf(stderr)` 判红；`--self-test` 8/8。
   - **回归**：Debug + Release 完整 ctest；`--disasm` 的 stdout 与 U 的
     版式逐字节不变。

6. **文档**：`design-disassembler.md` §8/§9/§10、`diagnostics.md`（生成）、
   `09-operations.md` §7、`adr/README.md` 登记 ADR-0058、
   `development-status.md`、`development-log.md`。

## 验收标准

- [x] 四个 `reason` 与 `known` 自洽：`known == 1` ⇒ `reason == OK`，反之
      `reason != OK`（单测断言）
- [x] `--disasm` 的 stdout 在 golden 用例上与改动前逐字节相同（实际 **7 个**
      用例，不是计划里的 4 个）
- [x] `90 66 8E C0 D6 66 67` 在 `--disasm-bits 32` 下 stderr 报 `+0x1` DS001、
      `+0x6` DS003 两条首条 + 一条 DS005 汇总，rc 仍为 0（坐标不补零，`+0x1`
      而非计划书写的 `+0x01`）
- [x] `--suppress DS` 后 stderr 为空；`--suppress DS001` 后汇总不含 DS001；
      `tatum.jsonc` 的 `"suppress"` 对 `--disasm` 生效（三来源对齐）
- [x] 工作目录里的 `tatum.jsonc` 非法时 `--disasm` 退 2 并报 `CL013`
- [x] `disasm_cmd.c` 的 4 处裸 `fprintf` 全部改码
- [ ] 门禁第 7 条**判据就位但未接入** `main()`（`dbg.c` 21 处未打码，接入即
      本提交变红），按计划留到 TC-083 —— 见偏离项
- [x] `diag_codes_check --check` `OK 429`、`--self-test` 8/8（429 是实际值，
      计划里的 437 是估算）
- [x] Debug + Release 完整 ctest 全绿（各 **260/260**）；两配置 0 警告
- [x] 受控文档升版；ADR-0058 转 Accepted 并登记 `adr/README.md`
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**落地与设计一致的 8 处**：`LangDisasmInsn.reason` + 五个枚举；
`Ctx.oob` 补截断判据；`disasm_cmd.c` 整文件重写（`disasm_sink` + `DsStats`
聚合 + `fmt_bytes`）；4 处裸输出改 `IO006`/`IO001`/`IO005`；`DS001`–`DS005`
进 `.def`；`--disasm` 执行点移到配置合并之后；`run_disasm.cmake` + 7 个
golden；`diag_warning_count()`。

**偏离 3 处（都写进 ADR-0058 或本文）**：

1. **坐标的空位置用 `-1` 而不是 `0`**（D3 落地细节）。`line == 0` 在 `diag`
   的公共语义里是「无行号」，但偏移 `0` 是合法坐标——按 `line > 0` 判会让
   `8C 00` 这种「第一个字节就写不出」的输入永远丢坐标。改为判 `line >= 0`，
   汇总行传 `-1`（它不是某个字节的坐标）。ADR D3 已补一段说明。
2. **`UNENCODABLE` 的代表字节是 `8C 00`，不是本文 §5 写的 `66 8E C0`**。
   实测 `66 8E C0` 只吃 `66` 就重新同步，定性为 `UNKNOWN`（报 `DS001`）；
   `8C 00` 才是「解码成功但汇编不回」。
3. **golden 从 6 个增到 7 个**：补 `disasm_trunc_unencodable`
   （`8C 00 B8 01 00`），让 `DS002`/`DS004` 也有契约级覆盖，并顺手把
   「偏移 0 也要渲染 `+0x0`」钉成用例。原 6 个用例里 `DS002`/`DS004` 只有
   单测覆盖。

**顺带修的两处**：

- `gen_diag_codes.py` 的 `strip_comments` 丢块注释里的换行，门禁报的行号
  整体偏小（`dbg.c:130` 实为 `146`），已修正。
- `cases/disasm_unknown_bytes.tasm` 的注释原写「混了四类情况」，实际只触发
  `DS001`/`DS003`，改成如实描述。

**验证结果**：

- `test_lang_disasm` 1572 → **1602**（`check_reason`/`check_reasons`）。
- CTest 253 → **260**，Debug 与 Release 全量均通过；两配置 0 警告。
- 门禁：`diag_codes_check --check` `OK 429 / 601`、`--self-test` **8/8**；
  `gen_test_docs --check`（260）、`doc_version --check`、`check_docs`、
  `check_insn_tables`、`check_doc_cpu_names` 全绿。
- 第 7 条（裸 stderr 只能在 `*_sink` 内）**扫描与判据已进 `--self-test`，
  但未接入 `main()` 判红**：`dbg.c` 还有 21 处未打码，接入会让本次提交是
  红的，按计划留到 TC-083 与 `DB` 码一起生效。

**一处环境说明**：Debug 全量 ctest 曾有一轮 `unit_python` 失败，原因是
`tests/golden/_temp_*` 的批量清理被本机 Agent 沙箱的 safe-delete 护栏拦截
（`SAFE_DELETE_BULK_CONFIRM_REQUIRED`）打断了 Python 进程，不是断言失败；
单独复跑 198 项全过、无残留后全量复跑亦全过。CI 与普通终端无此护栏。

**未解决问题**：门禁第 7 条未接入 `main()`（`dbg.c` 21 处待 TC-083）；
`tatum-dbg` 的 `U` 不发 DS（ADR-0058 D7，首版刻意）；`--disasm` 与 `-o`
仍互斥（未做「反汇编产物落盘」）。
