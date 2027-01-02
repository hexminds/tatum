# Bug 台账（Bug Log）

> **append-only**：条目只增不改；根因确认后立即登记，不攒批。
>
> 本台账于 2026-11-15 启用（借自 lucia 项目的 TC-031 实践）。此前的缺陷记录散在 `docs/development-log.md` 的「遗留问题」段与 `docs/development-status.md` 的「未完成事项」表，**不迁移、不改写**；本文件只记录新登记的条目。

> **外部工具缺陷**：NASM 等外部工具自身的缺陷统一记录在 [`docs/external-tools/nasm-bugs.md`](../docs/external-tools/nasm-bugs.md)（ADR-0203）。2026-12-01 已把 BUG-015、033、038、040、041、042、044、045、046 整批迁出，编号保持不变；本文件自此只收本仓代码缺陷。

## 记录规则（强制）

1. **何时记**：
   - 涉及**仓库已入库代码**的真实缺陷——用户反馈的、自查的、探针暴露的、CI 暴露的——无论是否当场修复、是否属于当前任务范围，在根因确认（或明确「未定」）后一律登记 `BUG-NNN`（未修标 `Open` / 未定，当场修复标 `Fixed` 并附提交号或任务卡）。
   - 本次开发过程中**尚未入库**的新增/在改代码问题直接修复即可，无需登记 `BUG-NNN`。
   - 测试写错不算缺陷（属红阶段的正常修正），但暴露的接口误用值得记「教训」时可以记。
2. **格式**：每条一个 `## BUG-NNN`，六个字段齐全；根因未定位时写「未定（假设…）」并持续更新。
3. **环境类问题**（工具链、构建、宿主注入变量等非代码缺陷）同样登记，标 `类别: 环境`；但 **NASM 等外部工具自身的缺陷**记入 [`docs/external-tools/nasm-bugs.md`](../docs/external-tools/nasm-bugs.md)。
4. **与交接记录的关系**：交接的「Bug 记录」段只写 `BUG-NNN` + 一句话；细节在本文件，不重复。
5. **禁止**：把缺陷记成待办然后消失；删除或改写已有条目。
6. **时间戳**：「日期」写 ISO 8601 含秒与时区 `YYYY-MM-DDTHH:MM:SS+08:00`。
7. **编号**：按发现时间递增；编号一经分配永不改号、永不复用。

条目字段：

```
现象 / 触发条件 / 根因 / 修复 / 验证 / 教训
```

## 已知限制（非 Bug）

设计上有意为之、不应被当作缺陷处理的行为，登记在此以免重复排查：

- 单行宏不跟踪方括号 `[]`，多行宏调用跟踪（ADR-0004 已记录的取舍）。
- 差分测试在 Node 缺失时 SKIP 77，不作为失败（`AGENTS.md` §7.1）。
- 词法差分语料不含 `\r`：C 文本模式会把 CRLF 翻译为 LF。
- `docs/web/` 演示器的视觉确认无浏览器自动化，需人工 `file://` 检查。
- 客户端 safe-delete shim 的**批量删除闸**（阈值 50，按被删路径整棵树计数）会让 `unit_python` 在无人值守时 `SystemExit(1)`。它不是本项目的缺陷，且 **不能靠「合成一个目录再删」绕开**——`countTarget()` 会递归数目录内的文件。详见 `docs/09-operations.md` §3 与 BUG-002。

---

## BUG-001 宿主注入大小写重复的代理变量导致 MSVC 构建全崩

- **日期**：2026-11-15T12:02:00+08:00
- **类别**：环境
- **现象**：`cmake` 配置时报 `No CMAKE_C_COMPILER could be found`，
  但 `cl.exe` 确实存在且路径正确。
- **触发条件**：在 WorkBuddy 宿主会话内构建；环境中同时存在
  `HTTPS_PROXY` 与 `https_proxy`（`HTTP_PROXY` 与 `http_proxy` 同理）。
- **根因**：MSBuild 把进程环境复制进大小写不敏感的 `ProcessStartInfo.EnvironmentVariables`，两个仅大小写不同的键在插入时抛 `ArgumentException: 已添加项`，`cl.exe` 一次都没启动；CMake 的编译器探测失败后报成「找不到 C 编译器」。
- **修复**：构建/配置前 `unset https_proxy http_proxy`（只作用于当前
  shell，不改系统设置）。CMake 探测日志
  `CMakeFiles/CMakeConfigureLog.yaml` 可见真实错误 `MSB6001`。
- **验证**：`unset` 后配置成功（`-- Check for working C compiler ...
  skipped`），Debug/Release 构建零警告。
- **教训**：构建失败先看 `CMakeConfigureLog.yaml` 里的真实工具报错，不要被 CMake 的「找不到编译器」表层信息误导。

## BUG-002 宿主 safe-delete shim 让 unit_python 假失败

- **日期**：2026-11-15T12:04:00+08:00
- **类别**：环境
- **现象**：`ctest -R unit_python` 失败，堆栈指向
  `tests/unit_tests.py` 的 `temp_out.unlink()`，抛出
  `SystemExit: 1`，并伴随大量 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED]`。
- **触发条件**：宿主的 `PYTHONPATH` 指向 sandbox shim 目录，测试批量清理临时文件达到阈值。
- **根因**：shim 的 `sitecustomize.py` 接管 `Path.unlink`，批量删除超过阈值时要求交互确认，非交互进程直接 `SystemExit(1)`。测试代码本身无误。
- **修复**：跑 Python 测试前 `unset PYTHONPATH`。
- **验证**：同一命令在干净环境下 `1/1 Passed`；Debug/Release 完整
  ctest 均 214/214。
- **教训**：测试失败先看堆栈是否落在项目代码之外；宿主注入的 shim 会在项目文件里制造「看起来是项目 bug」的假象。

## BUG-003 build/ 目录残留旧路径缓存，直接构建必失败

- **日期**：2026-11-15T12:02:30+08:00
- **类别**：环境
- **现象**：`cmake --build build --config Debug` 报
  `The source directory "C:/Users/marcv/src/tatum" does not exist`。
- **触发条件**：项目从 `C:/Users/marcv/src/tatum` 迁到
  `C:/Users/marcv/src/hexminds/tatum` 之后，`build/` 是迁移前遗留。
- **根因**：`build/CMakeCache.txt` 的 `CMAKE_HOME_DIRECTORY` 与
  `CMAKE_CACHEFILE_DIR` 记录的是旧绝对路径，CMake 拒绝跨目录复用缓存。
- **修复**：另建构建树 `cmake -S . -B temp/build-v2 -G "Visual Studio 18 2026"`；原 `build/` 未删除（属用户环境，未经确认不动）。
- **验证**：新构建树配置、构建、ctest 全部通过。
- **教训**：项目搬家后必须重建构建目录；`docs/development-status.md` 里的构建命令需注明这一点，否则下个会话会重复踩。

- **后续（2026-11-15T12:52:00+08:00）**：已收口。旧构建树整体移入
  `temp/build-legacy-20261115` 留档，`build/` 按新路径重新配置
  （`CMAKE_HOME_DIRECTORY:INTERNAL=C:/Users/marcv/src/hexminds/tatum`），
  `cmake --build build` 可直接使用。构建命令与本次迁移注意事项已写入
  `docs/09-operations.md` §2，不再依赖会话记忆。

## BUG-004 xmm16-31 / ymm16-31 未登记，AVX-512 高位寄存器不可用

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/数据
- **现象**：`vaddps xmm16, xmm1, xmm2` 报 `symbol 'xmm16' not defined`；
  `vgatherdps xmm1{k1}, [rax+xmm30]` 报"变址不是 xmm 寄存器"。
- **触发条件**：任何用到 16..31 号 xmm/ymm 的 EVEX 形式。此前没有指令能把 xmm/ymm 的号段推到 16 以上（zmm 无此问题，`zmm16..31` 早已存在），因此一直未暴露。
- **根因**：`tools/regs.dat` 里 xmm/ymm 只登记了 0..15，AVX-512 的 32 个
  128/256 位寄存器名缺了一半。
- **修复**：补 `xmm16..31`（16 字节）与 `ymm16..31`（32 字节）各 16 行并
  重新生成 `lang_cpu_tables.h`。
- **验证**：`vaddps xmm16,xmm1,xmm2`、`vaddps xmm1{k1},xmm17,xmm18`、
  `vgatherdps xmm17{k1},[rax+xmm30]` 与 NASM 3.02 逐字节一致。
- **教训**：「寄存器名不存在」这类缺口在只有 16 位号段的编码时代是隐形的；引入 32 寄存器寻址（VSIB 的索引 bit4）时必须先核对寄存器表号段。

## BUG-005 `mov rax, [ymm0]` 静默编成 `[xmm0+disp32]`

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/静默错误
- **现象**：VSIB 变址接入 `parse_mem` 后，`mov rax, [ymm0]` 返回码 0，
  产出 `48 8b 04 05 00000000`（把 ymm0 当成 SIB 索引编掉）。
- **触发条件**：VSIB 内存出现在非 gather/scatter 指令上。
- **根因**：GPR 族的类型词匹配（`match_gpr_desc`）没有 VSIB 判定，只有向量族的 `match_vpath_desc` 加了；于是 GPR 形式照常接受这个操作数。
- **修复**：`match_gpr_desc` 在内存分支开头拒绝 `op->vsib`。
- **验证**：`mov rax, [ymm0]` 与 `mov rax, [xmm0]` 均报错；既有 215 个测试全绿（单元测试里 `asm_fail("mov rax, [ymm0]")` 原本靠解析期报错，修复后靠匹配期报错）。
- **教训**：新增一种操作数形态时，**两条**匹配路径（VPATH 与 GPATH）都要过一遍；只改一条会留下"另一条路径静默接受"的口子。

## BUG-006 VEX/SSE 不校验 rm 向量寄存器号，bit4 被丢弃

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/静默错误
- **现象**：`reg_field` 与 `vvvv` 有范围检查，但 ModRM.rm 位置的向量寄存器没有；`vaddps xmm0, xmm1, xmm16` 会把 xmm16 编成 xmm0。
- **触发条件**：rm 位置出现 16..31 号向量寄存器（BUG-004 修复后可达）。
- **根因**：`emit_vex_modrm`/`emit_legacy_modrm` 只在入参 `reg_field` 上
  做了 `> 15` 校验，rm 走的是位与（`code & 7`）。
- **修复**：新增 `check_vec_rm_range`，两处 vec_rm 分支各调用一次。
- **验证**：`movaps xmm16, xmm0` 报 `xmm/ymm 16-31 require an EVEX form`。
- **教训**：一个编码字段的扩展位检查要覆盖它出现的**每个**位置（reg、vvvv、rm、SIB.index、base），漏一个就是一条静默错编码通道。

## BUG-007 高位向量寄存器没有 EVEX 回退，`vaddps xmm16,...` 硬报错

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/兼容性
- **现象**：`vaddps xmm16, xmm1, xmm2` 报 `invalid VEX register encoding`，
  而 NASM 编出 `62 e1 74 08 58 c2`（EVEX，aaa=0）。
- **触发条件**：无装饰符且操作数含 16..31 号向量寄存器。行序规则「VEX 在前、EVEX 在后」让匹配先撞上 VEX 形式。
- **根因**：匹配期没有考虑寄存器号对编码形式的约束，只有"有装饰符才走 EVEX"这一条规则。
- **修复**：新增 `ol_uses_high_vec`，匹配期跳过 kind 0/1（VEX/legacy）形式让 EVEX 接住；全部失败时给出明确的 `requires an EVEX form` 诊断。
- **验证**：`vaddps xmm16,xmm1,xmm2`、`vaddps ymm16{k1},ymm1,ymm2` 与 NASM
  逐字节一致；`movaps xmm16,xmm0`（无 EVEX 行）报错，与 NASM 一致。
- **教训**：形式选择条件不止"有没有装饰符"；寄存器号也是一种隐含的编码约束，必须进匹配期而不是发射期。

## BUG-008 装饰符挂错操作数位置被静默丢弃

- **日期**：2026-11-15T16:12:40+08:00
- **类别**：编码/静默错误
- **现象**：`vaddps zmm1, zmm2{sae}, zmm3`、`vaddss xmm1, xmm2, xmm3{sae}` 都返回码 0，但产出的是**不带舍入控制**的字节（`62 f1 6c 48 58 cb`，与不加装饰符完全相同）；`{1toN}` 挂在非 rm 操作数上同样被丢弃。
- **触发条件**：装饰符写在非目的（舍入/SAE）或非 `ModRM.rm`（广播）的操作数上。NASM 对这两类写法都报 `{{rn-sae}} is not an expected decorator`。
- **根因**：`emit_insn_form` 的 EVEX 分支只从 `ol->ops[reg_idx].rc` 读舍入、只从 `rm->bcst` 读广播，其余操作数上的同名字段无人检查，也没有兜底诊断；掩码有"只允许目的"的循环检查，`rc`/`bcst` 没有对应检查。
- **修复**：在掩码检查之后加一轮位置校验：`rc` 只允许 `dest_idx`，`bcst` 只允许 `rm_idx`，越位报错（不静默忽略）。
- **验证**：上述两条现在报 `rounding decorator is only allowed on the
  destination operand`；`test_lang_asm` 新增 2 条反例，215/215 全绿，
  NASM 3.02 对拍 105 例 0 差异。
- **教训**：装饰符是"操作数的属性"而不是"指令的属性"，每个字段都要有位置约束；只实现"读哪个字段"而不校验"字段挂在谁身上"，等于给静默错编码留门。顺带说明：`ER`/`SAE` 两种权限也必须分开声明，用一条 "接受舍入"的布尔量会让 `vmaxps`/`vaddps` 互相误放行。

## BUG-009 混合 VEX/EVEX 助记符的扩展门控按助记符做前置拦截，`cpu avx512f` 编不出 EVEX FMA

- **日期**：2026-11-16T02:19:48+08:00
- **类别**：编码/能力门控
- **现象**：`cpu avx512f` 下 `vfmadd132ps zmm1, zmm2, zmm3` 报 `instruction 'vfmadd132ps' requires FMA`，退出码非 0；同一条在 `cpu skylake-avx512` 下正常编出 `62 f2 6d 48 98 cb`。受影响的是 **所有 VEX 与 EVEX 形式并存、且两者扩展要求不同**的助记符族。
- **触发条件**：某个助记符的首个形式（数据行序靠前者）要求的扩展不在当前 `cpu` 的能力闭包内，而同助记符的其它形式要求的是另一个扩展——FMA 恰好是典型：VEX 行要 `fma`，EVEX 行只要 `avx512f`，而 `avx512f` 的能力闭包父级是 `avx2`、**不含 `fma`**。
- **根因**：两处叠加。
  1. `dispatch_insn` 里 `insn_db_lookup(mn)` 拿到 `InsnDef` 后先用 `idf->feat` 做**助记符级前置拦截**。`InsnDef.feat` 只是首个形式的要求，用它拦截等于让首个形式的能力要求代表整族。
  2. 删掉前置拦截后仍然失败：`enc_insn_db` 的形式匹配循环里 `if (!cpu_has(...)) { cpu_allows(...); return false; }` **立即返回**，第一条不满足的 VEX 行就断了整条匹配链，后面的 EVEX 行永远轮不到。
- **修复**：
  1. `dispatch_insn` 删掉助记符级能力拦截，只保留 `idf` 存在性判断，把能力检查完全下放到 `enc_insn_db`。
  2. `enc_insn_db` 改为**记缺口继续试**：新增 `CpuFeat feat_blocked`，形式能力不足时记下第一个缺口（`if (!feat_blocked) feat_blocked =f->feat;`）后 `continue`；全部形式试完且 `best_pos < 0` 时，若 `feat_blocked` 非 0 才用它出诊断，且插在 `imm_blocked` 分支之前，保持原有诊断优先级。
  3. 抽出 `cpu_has(a, feat)`，让 `cpu_allows` 复用它，判据统一为
     `feat == 0 || !a->cpu_restricted || (a->cpu_feat & feat) == feat`。
- **验证**：`cpu avx512f` 下 EVEX 打包（`vfmadd132ps zmm1..`）、标量（`vfmadd132ss xmm1..`）均通过，`cpu avx512vl` 下 `vfmadd132ps ymm16, ...` 通过，`cpu avx2` 与 `cpu avx512f` 下 128 位打包被拒（语义正确：VEX 要 `fma`、EVEX 要 `vl`，两条都不通）。FMA 对拍 461 例 0 差异；10 个历史对拍套件（C8、B4、B5 六片）全 0 差异，说明没有既有助记符的接受集被放宽或收紧；Debug 215/215。副作用一并记下：`cpu avx512f` 下标量 `vfmadd132ss` 现在选中 EVEX 形式（`62 f2 6d 08 99 cb`）而非 VEX，这是"逐形式检查"的应有行为。
- **教训**：`InsnDef.feat` 是"首形式的要求"，不是"助记符的要求"；凡是把它当助记符级约束用的地方都会在混合 VEX/EVEX 族上出错。测试侧的对应教训更值得记：**只在 `skylake-avx512` 这类超集 cpu 上验证会完全掩盖该缺陷**（超集同时含 `fma` 与 `avx512f`），新族必须至少在「只有 VEX 侧扩展」「只有 EVEX 侧扩展」「两者都有」三种 cpu 下各测一次。同一助记符在不同 cpu 下选中的形式可能不同，故期望字节不唯一。

## BUG-010 存储形式（/s）的舍入/SAE 装饰符落点与取值位不一致，`EVEX.b` 被静默丢弃

- **日期**：2026-11-17T16:13:25+08:00
- **类别**：编码/装饰符
- **现象**：`cpu avx512f` 下 `vcvtps2ph ymm1, zmm2, {sae}, 3` 编出 `62 f3 7d 48 1d d1 03`，而 NASM 为 `62 f3 7d 18 1d d1 03`——`EVEX.b` 丢了、噪声位因此被当成无 SAE 的形式；带掩码的 `vcvtps2ph [rax]{k1}, zmm1, {sae}, 3` 同样少 b（`49` 应为 `19`）。更糟的是不报错，字节「看着对」。
- **触发条件**：`/s` 存储形式 + 舍入/SAE 装饰符。本批之前没有这类指令（`vcompress*`、`vpmov*2*` 等存储形式都不收舍入），故缺陷潜伏。
- **根因**：三处口径不一致。
  1. NASM 把 `{sae}` 写成 imm8 之前的独立组；`extract_tail_decorator` 摘下后按"目的操作数"落到 `ops[0]`。
  2. `/s` 形式的目的在 `ModRM.rm`（`rm_idx = 0`）、被转换的数据在 `ModRM.reg`（`reg_idx = nops-1-ib`），故装饰符落在目的位。
  3. 位置校验按 `dest_idx`（= rm）放行，但取值与权限检查只看 `ol->ops[reg_idx].rc`——取到的是 0，b 位不置、ER/SAE 权限也不校验（`{rn-sae}` 因此被静默接受）。
- **修复**：
  1. 新增 `rnd_idx = ol->ops[reg_idx].rc ? reg_idx : dest_idx`，取值、
     `ll` 与 `br` 全部改用它。
  2. 位置校验放宽为「目的位或 reg 位」，其余位置仍报
     `rounding decorator is only allowed on the destination operand`。
  3. 「舍入要求寄存器源」判据改为按真实数据操作数取：`(f->store ? &ol->ops[reg_idx] : rm)->kind == OP_MEM`——存储形式看 reg 侧，其余仍看 rm 侧，既有行为不变。
- **验证**：`test_lang_asm` 三条存储 SAE 用例由「字节不符」转绿（`62 f3 7d 18` / `62 f3 7d 19`），`{rn-sae}` 由"静默接受"转为 `does not accept embedded rounding`。NASM 3.02 对拍 76 例 0 差异；10 个历史对拍套件（C8 73、B4 105、B5 七片 85/71/87/141/46/87/101、FMA 461）全 0 差异，说明非存储形式的舍入路径未受影响；Debug/Release 215/215。
- **教训**：「装饰符位置」与「装饰符取值」是两套坐标，改写任一侧都要检查另一侧；`/s` 形式把目的与数据源分到 rm/reg 两侧，凡是按「`ops[0]` 即目的」推的代码在这种形式上都会错位。测试侧的教训：只测寄存器目的会漏掉内存目的那半——两者共用同一段校验，但 `dest_idx` 与 `reg_idx` 的组合不同，只有都跑一遍才能确认。

## BUG-011 型号表 Intel 行自 Westmere 起全缺 `aes`，`cpu haswell` 编不出 `aesenc`

- **日期**：2026-11-17T18:00:27+08:00
- **类别**：数据（`tools/cpus.dat`）
- **现象**：`cpu haswell` 下 `aesenc xmm1, xmm2` 报 `unsupported instruction 'aesenc'`（实际是能力门控拦住），而 Haswell 及更早的 Westmere 起就有 AES-NI。D3 落数据行时暴露：`aes` 键在 `[isa]` 里存在、AMD 型号行也写了，唯独 Intel 型号行一条都没写。
- **触发条件**：任何 Intel 型号名 + AES-NI 指令族。VAES 同理：Ice Lake 客户端起、Zen 3 起支持，型号行同样缺 `vaes`。
- **根因**：`aes` 键当初作为"正交扩展"登记时只补了 AMD 型号行（Bulldozer 起确实都支持），Intel 侧漏写；由于此前没有任何指令使用 `aes` 键，型号闭包缺这一位从未被任何测试触达。属「键存在但型号表未覆盖」的数据缺口，不是编码缺陷。
- **修复**：Intel 型号行补 `aes` 17 个（westmere 起，含 skylake-avx512/
  cascadelake/sapphirerapids）；补 `vaes` 7 个（icelake、tigerlake、
  alderlake、raptorlake、sapphirerapids、zen3、zen4）。Skylake-SP 与
  Cascade Lake 确实没有 VAES，不补。
- **验证**：`test_lang_asm` 新增 `cpu westmere`/`cpu haswell` 编
  `aesenc` 的正例与 `cpu haswell`/`cpu skylake-avx512`/`cpu cascadelake`/
  `cpu zen3` 编 `vaes*` 的反例；`cpu icelake`/`cpu zen4` 编 zmm 的正例。
  对拍脚本的 cpu 门控段 14 例全符合预期。
- **教训**：`[isa]` 新增键时**两处都要落**——数据行的 `feat` 与型号行的闭包；只写一侧时，指令能编（`cpu all` 下）却在真实型号名上编不出。检查手段：新增键后立刻用该键与一个代表型号各跑一条指令。

## BUG-012 SLDT/STR/SMSW 的 16 位形式不发射 `66`，与 32 位写法编出同一串字节

- **日期**：2026-11-18T01:20:00+08:00
- **类别**：编码（`src/lang_asm.c` 手写描述符编码器 `enc_desc_rm`）
- **现象**：`sldt ax` 编出 `0F 00 C0`，与 `sldt eax` 完全相同；`str ax` 同样是 `0F 00 C8`（= `str ebx`）。iced-x86 1.22.0 把 `0F 00 C0` 解码为 `sldt eax`，即实际写入 EAX、RAX 高 48 位被清零，而源码写的是 16 位目的。NASM 3.02 对 `sldt ax`/`str ax` 发 `66`（`66 0F 00 C0` /`66 0F 00 C8`），iced 解码为 `sldt ax`。
- **触发条件**：`sldt`/`str`/`smsw` 的 16 位寄存器形式（三者 `allow_wide = true`，有 16/32/64 三种操作数大小）。`smsw ax` 编出 `0F 01 E0`（= `smsw eax`），但 **NASM 也缺这个 `66`**；`smsw rax` 的 `48 0F 01 E0` 反而比 NASM（丢 REX.W）正确。`lmsw`/`lldt`/`ltr`/`verr`/`verw` 只有 16 位操作数形式，不需要 `66`，行为正确。
- **根因**：`enc_desc_rm` 只按 `w == 8` 发射 REX.W，**没有** `w == 2` 时发射 `0x66` 的分支——手写路径把这三条指令当成「16 位是唯一宽度」的同族处理，但 SLDT/STR/SMSW 是操作数大小敏感的指令（SDM 的 r/m16、r/m32 与 REX.W 三种形式）。
- **修复**：未修复（待决策）。建议在寄存器分支按 `w == 2 && 助记符存在 32 位形式` 发射 `0x66`；只对 SLDT/STR/SMSW 生效，不改 LM SW/LLDT/LTR/VERR/VERW。内存形式维持现状（两侧工具都不发 `66`，iced 对 `0F 00 00` 同样解码为 `sldt [rax]`）。
- **影响面**：会改动 3 条既有字节断言（`sldt ax`、`str ax`、`smsw ax` 在 `tests/unit/test_lang_asm.c` 的 `asm_ok` 期望值）与 `smsw ax` 相对 NASM 的单侧差异说明，属用户可见的编码行为变更，按 AGENTS 需先获批。
- **教训**：手写编码器里「同一函数服务多条指令」时，宽度敏感度是逐条不同的（`allow_wide` 一个布尔不足以表达「有几档操作数大小、要不要 `66`」）。这类差异只有拿 NASM + iced 逐宽度对拍才会暴露——E 批评估正是用「ax/eax/rax 三档同助记符」的对拍发现的。

## BUG-012 修复补记（TC-008，2026-11-18T07:04:30+08:00）

- **状态**：Fixed
- **修复**：`src/lang_asm.c` 的 `enc_desc_rm` 两处——（1）寄存器目的按「宽度 != 当前模式默认宽度」发射 `0x66`（`(w == 2 && bits != 16) ||(w == 4 && bits == 16)`，只在 `allow_wide` 的三条助记符上生效），`0x66` 发在 REX 之前；内存形式一律不发（宽度由操作码固定为 r/m16）。（2）新增守卫 `w == 8 && a->bits == 16`，报 `64-bit operand is not available in 16-bit mode`。
- **比原记录多出来的那一半**：BUG-012 只记了 `bits 64` 的漏 `66`，修复时实测发现同一函数在 `bits 16` 反向也错——`sldt eax` 编成 `0F 00 C0`（= `sldt ax`，32 位目的被降级）、`smsw rax` 编成 `0F 01 E0`（= `smsw ax`，静默降级）。三条 `bits 16` 正例与三条负例已一并纳入 TC-008 的断言与 Golden。
- **刻意偏离 NASM**：`smsw ax` 在 `bits 64` 发 `66 0F 01 E0`，NASM 3.02 漏发（编出的是 `smsw eax`）。决策与理由见 ADR-0011 §3，记录在 `syntax-v0.1.md` §9.7 的偏离清单里。
- **验证**：`test_lang_asm` 6858 项（红阶段 12 条失败全部为字节差/诊断）；Golden `lang_desc_rm_prefix` 62 字节（bits 16 段 30 + bits 64 段 32），NASM 3.02 逐字节对拍（差异仅 `smsw` 两行，均为有意）、iced-x86 1.22.0 按对应位宽反汇编逐条还原 18 条指令、`len` 之和等于两段长度；完整 ctest Debug/Release 均 228/228。
- **教训**：手写编码器里的「宽度来源」必须显式写成**双向**规则（宽度 > 默认要补前缀、宽度 < 默认也要补前缀），只写「64 位才发 REX.W」等于默认了另外两种宽度都存在且默认正确。多个助记符共用一个函数时，`allow_wide` 这类布尔开关要参与前缀判断，否则只有 r/m16 形式的 `lldt` 一族会被误加 `66`。

## BUG-013 `bits 16` 下 `push`/`pop`/`jmp`/`call` 的裸内存操作数撞上 `D64` 行报「64 位操作数不可用」

- **日期**：2026-11-18T06:05:00+08:00
- **类别**：编码（数据表行序 + `src/lang_asm.c` 的 `emit_gpr_form` 宽度默认）
- **现象**：`bits 16` 下 `push [bx]`、`pop [bx]`、`jmp [bx]`、`call [bx]`
  全部报 `error: 64-bit operand is not available in 16-bit mode`，
  而同一语句写成 `push word [bx]` 就正常（`FF 37`，与 NASM 一致）、
  `jmp word [bx]` 则报另一条误导文案
  `operand 1 of 'jmp' must be an immediate operand`。NASM 3.02 接受这些
  裸写法：`push [bx]` = `FF 37`、`pop [bx]` = `8F 07`、
  `jmp [bx]` = `FF 27`、`call [bx]` = `FF 17`。
- **触发条件**：`bits 16` + 内存操作数**未写宽度前缀** + 该助记符的数据表里 `D64`（默认 64 位）形式排在同位宽的 16 位形式之前。当前命中的是 `push m64`、`pop m64`、`jmp rm64`、`call rm64` 四行。
- **根因**：两段叠加。①匹配侧：`m64`/`rm64` 的 `mem_w` 表达的是「默认宽度」而不是「必须宽度」，所以宽度未定的裸内存操作数**匹配成功**；②发射侧：`emit_gpr_form` 在 `width == 0 && f->d64` 时把宽度补成 8，随后 `a->bits == 16 && width == 8` 分支直接 `diag_error_at` + `return false`。`enc_insn_db` 里该路径是 `return emit_insn_form(...)`，发射阶段的失败**不会**回退去试后面的形式，因此数据表里排在后面的 `push m16`/`pop m16` 永远轮不到。
- **修复**：`jmp`/`call` 已由 **TC-006** 修掉（新插 4 行 16 位近间接形式排在 `rm64` 之前，`B16` 限定仅在 `bits 16` 可选）。`push`/`pop` **仍未修**，两条候选：
  1. 数据侧：给 `push m16`/`pop m16` 加 `D16` 并把行序前移到 `m64` 之前；难点是 `bits 64` 下 `push word [rax]` 仍需走 `m16`（发 `66`），所以还得保留一条不带 `B16` 的路径，不能简单加 `B16`。
  2. 匹配侧：`bits 16` 下把「`D64` + 宽度未定的内存操作数」判为未匹配而不是匹配成功，让后面的 16 位形式自然接管。方向更正确，但改的是匹配/发射契约（L2，需 ADR），且会同时影响四条指令路径。
- **验证**：改前实测 `bits 16` + `push [bx]` → `64-bit operand is not
  available in 16-bit mode`，`push word [bx]` → `FF 37`；TC-006 之后
  `jmp [bx]` → `FF 27`、`call [bx]` → `FF 17`。`push`/`pop` 的裸写法仍红。
- **教训**：`D64`/`D16` 这类「默认宽度」形式在数据表里**有顺序依赖**——它比「必须宽度」的形式更容易先匹配，而发射阶段的硬失败又不回退。给同一助记符补窄位宽形式时，行序不是排版风格而是语义（INV-04「首匹配，行序即语义」），必须显式写进任务卡的设计方案。

## BUG-013 修复补记（TC-007，2026-11-18T06:32:43+08:00）

- **状态**：Fixed
- **修复**：`tools/insns.dat` 的 `push`/`pop` 各 2 行——`m64` 加 `B64`、`m16` 加 `D16`，行序不变。`bits 16` 下 `m64` 被 `B64` 挡掉，裸内存与 `word` 都由 `m16` 接手（`D16` 补 16 位宽度，不发 `0x66`）；`bits 64` 下裸内存仍由 `m64` 的 `D64` 先接走，只有显式 `word` 才落到 `m16` 并发 `0x66`。C 源码与生成器零改动。
- **否决的「拆成两行」写法**：原计划拆成「`m16`+`D16`+`B16`」与「`m16`+`B64`」两行，被生成器直接拒绝——`form of 'push' with operand list 'm16' duplicates line 1761 (ambiguous:identical signature and immediate)`。**重复行检查只看「操作数签名 + 立即数码」，不看 `B16`/`B64`/`D16`/`D64`**，同一助记符不能有两条同类型词的行。这反过来逼出了更短的解：用模式门控分工，不拆行。
- **验证**：`bits 16` 的 `push [bx]`=`FF 37`、`pop [bx]`=`8F 07`、`push [0x1234]`=`FF 36 34 12`、`push es:[bx]`=`26 FF 37`；`bits 64` 七条基线字节零变化；NASM 3.02 对拍 26/27 逐字节相同（唯一不同是 `push word 0x1234`——宽度前缀不允许修饰立即数，属既有刻意规则）；`test_lang_asm` 6822 项、Golden `lang_push_pop_16`。
- **教训（新增）**：`insns.dat` 的「同签名多行」只能靠**类型词或立即数后缀**区分，不能靠模式标志（`B16`/`B64`/`D16`/`D64`）区分——后者的组合要写在**同一行**的 GPR 标志位上。判断「要不要拆行」时先查 `gen_insn_tables.py` 的重复行检查，别先改数据再撞。

## BUG-014 64 位模式仍接受段寄存器 `push`/`pop`（`push es` 编出 `06`）

- **日期**：2026-11-18T06:32:43+08:00
- **类别**：编码（数据表 `FIXED` 行缺模式限定；生成器 `FIXED` 语法不支持）
- **现象**：`bits 64` 下 `push es`/`pop es`/`push cs`/`pop ss`/`push ds`/
  `pop ds` 全部编出单字节（`06`/`07`/`0E`/`17`/`1E`/`1F`），而 NASM 3.02
  对六条全部报 `instruction not supported in 64-bit mode`。64 位模式只剩
  `push fs`/`push gs`（`0F A0`/`0F A8`）与 `pop fs`/`pop gs` 合法，而这两个
  段寄存器 tatum 尚未支持。
- **触发条件**：`bits 64` + `push`/`pop` + `es`/`cs`/`ss`/`ds`。
- **根因**：`tools/insns.dat` 的六行是 `FIXED.06`/`FIXED.07`/…，无模式限定；而 `FIXED` 规格的编码串只认 `o16`/`o32`/`m64` 三个前缀（`ENC_FIXED_RE`），没有 `B16`/`B64` 这类模式限定，所以「只在 16 位可用」这个事实在当前数据层表达不出来。`bits 32` 落地后这三条还要在 32 位模式放行，届时 `B16` 也不够用，得改成「仅 64 位禁用」。
- **修复**：已修复（2026-11-18，TC-014 / ADR-0014，提交 `3d2ef0e`）。按候选 2 落地，限定词定名 `FIXED.n64.*`：`ENC_FIXED_RE` 的前缀组加 `n64`，`InsnForm` 增 `n64` 字段，七行改成 `FIXED.n64.06`/`.07`/`.0E`/`.16`/`.17`/`.1E`/`.1F`（补上原文漏记的 `push ss`），`emit_insn_form` 在 `only64` 旁报 `instruction '%s' is not available in 64-bit mode`。判据是 `bits == 64` 而不是「列出 16 与 32」——`bits 32`（G4）落地后七条天然放行，不必再改这里。
- **验证**：`bits 64` 七条全部报错；`bits 16` 仍是 `06`/`07`/`0E`/`16`/`17`/`1E`/`1F`（`test_lang_asm` 逐条断言）；`push fs`/`push gs` 仍报 `undefined symbol`，属另一条（`fs`/`gs` 未登记为寄存器）。
- **验证（改前）**：`bits 64` + 上述六条 → tatum 编出单字节、NASM 报错；
  实测（2026-11-18，`temp/build-v2`，commit `cdb4c16` 之后）。
- **教训**：`FIXED` 规格是唯一没有模式门控能力的编码类——凡「某模式下非法」的单字节指令都会被它静默放行。补 `bits 16` 的段寄存器写法时只验证了 16 位侧，没回头验证 64 位侧，是这次漏检的直接原因。

## BUG-016 16 位模式下合法的 disp16（0x8000–0xFFFF）被拒，逼出会算错地址的绕法

- **日期**：2026-11-18T09:20:00+08:00
- **类别**：本仓代码缺陷（`src/lang_asm.c` 的 16 位内存操作数分析）
- **现象**：`bits 16` 下内存操作数的 16 位位移按**有符号**校验，导致 `0x8000`–`0xFFFF` 一律报 `displacement 59510 out of range for disp16`。这些值在 16 位模式完全合法——disp16 是 16 位数，`0xE876` 与 `-0x178A` 是同一串字节 `76 E8`。
  ```
  printf 'bits 16\norg 0xE000\nmov al, cs:[si+M7]\nM7:\n' > t.tasm
  tatum --no-config --frontend lang -f bin -o t.bin t.tasm
  # error: displacement 59510 out of range for disp16
  ```
  NASM 3.02 对同一源码编出 `2E 8A 84 76 E8`（disp16 = `0xE876`），不报错；SDM 的 ModRM 表里 disp16 是无符号 16 位字段，没有「必须 ≤ 0x7FFF」之说。
- **根因**：`lang_asm.c` 的 16 位分支用 `value_fits(v, 16, true)`（`signed_only=true`，合法域 `[-0x8000, 0x7FFF]`）。32 位分支用 `value_fits(v, 32, true)` 是同一类问题，只是当前没有触发样本。
- **危害不止报错**：这个限制会**逼出错误的绕法**。IBM 5150 BIOS 移植里，表寻址写成 `cs:[SI+OFFSET M7]`（`M7` 在 `F000:E876`），因为 tatum 拒收 `0xE876`，移植脚本改成 `cs:[SI+M7-0xE000]` —— 编出来的位移是 `0x0876`，**比正确地址少 `0xE000`**，而汇编器一声不响。6 处受影响（`INT 10h` 的模式表 `M5`/`M6`/`M7`、中断向量遍历 `M1`/`K7X`、`V1`），全部落在关键路径。发现途径是 `tools/bios-port/verify_rom.py` 的语义级对拍（它把 `cs:[di-1776h]` 与 `cs:[di+876h]` 判为不等），逐条 zip 的字节比对反而看不出来。
- **修复**：16 位位移的合法域改为「有符号或无符号 16 位」，即 `[-0x8000, 0xFFFF]`（`disp_fits()`，只用于「整个字段原样写入」的位置；disp8 与立即数仍走 `value_fits(..., true)`，因为它们要按符号扩展语义判宽）。**32 位的同类问题不在本次修**：`bits 32` 在 tatum 里尚未实现（`error: 32-bit output is not implemented yet`），没有样本可验证，推迟到 G4 与 32 位后端一起做（TC-011 的偏离项已记录）。
- **验证**：`test_lang_asm` 增正负例（`cs:[si+0xE876]` 出 `76 E8`、`[di-0x1776]` 出 `8A E8`、`0x10000` 仍报错）；`nasm_diff` 增三条对拍；BIOS 移植去掉 `-0xE000` 后重新生成并跑 `verify_rom.py`（语义差异降到 0）。
- **教训**：
  1. **「拒绝合法输入」会诱导出错误的绕法**，而绕法一旦固化进产物就不再报错。范围校验先问「单位是位数还是数值符号」，不要默认 signed。
  2. 只有语义级比对能定位这类问题：字节级只能报「同长异写」，`89`/`8B` 那种方向位噪声会把 6 处地址错完全淹掉。

## BUG-016 修复补记（TC-011，2026-11-18T09:26:27+08:00）

- **状态**：Fixed（提交 `98d7ebb`）
- **修复**：`src/lang_asm.c` 在 `value_fits` 之后新增 `disp_fits(v, bits) = value_fits(v, bits, true) || value_fits(v, bits,false)`，16 位位移校查处改用它。**不动 `value_fits` 本身**——`disp8` 要按符号扩展、立即数要按值域定编码宽度，两者的「signed」是语义而不是疏忽。32 位的同类放宽**未做**：`bits 32` 在 tatum 里尚未实现（G4），改完没有任何用例能验证。
- **否决的写法**：在表达式层把超范围值折算成有符号（`v - 0x10000`）——会连带改变 `dw 0xE876`、`mov ax, 0xE876` 这类**数据**的求值结果，破坏「立即数保持无符号」的既有行为，影响面远大于本缺陷。
- **验证**：`test_lang_asm` 红 `1 of 6973 checks failed` → 绿 6974 项；
  `nasm_diff_8086` 292 例（`mismatch` 0）；`iced_check_8086` 通过；
  `ctest -C Debug|Release` 均 231/231；IBM 5150 BIOS 删掉 `-0xE000` 绕法后
  重跑 `tools/bios-port/verify_rom.py`，**语义差异 0 组**。
- **教训（新增）**：
  1. 差异判据不要留人为容差。漂移（原始偏移 − 产物偏移）随地址**单调不减**，落在两个对齐点之间的地址其漂移必在两点之间——用区间判定既严格又可审计；`--tolerance` 那种旋钮一加上就会掩盖真问题。
  2. **数据区会把漂移表带歪**：两侧各自把数据表当指令解码后会「恰好对齐」出 7、22 这种离谱漂移，建表前必须凭清单的 `db`/`dw`/`resb` 行剔除。


## BUG-017 `PROC FAR` 里的裸 `RET n` 被编成近返回（`C2` 而非 `CA`）

- **日期**：2026-11-18T09:21:47+08:00
- **类别**：移植侧缺陷（`tools/bios-port/masm2tatum.py`），不是 tatum 编码器的问题
- **现象**：IBM 5150 BIOS 里三处 `RET 2 / THROW AWAY FLAGS` 在原始 ROM 中是 `CA 02 00`（`retf 2`），翻译后编成 `C2 02 00`（`ret 2`）。栈上少弹了一个 CS，中断处理返回即炸。
  ```
  # 原始 ROM          tatum 产物
  CA 02 00            C2 02 00        ; KEYBOARD_IO / DISKETTE_IO / CASSETTE_IO 三处
  ```
- **根因**：MASM 的 `RET` 是**近返回还是远返回由所在过程的 `FAR`/`NEAR` 属性决定**，源码本身看不出来。tatum 没有过程概念，翻译器又是逐行直译，于是 `RET 2` 落到默认的近返回形式 `C2`。
- **修复**：`masm2tatum.py` 第二趟发射时维护 `proc_far` 栈（`PROC` 入栈、`ENDP` 出栈，依据 `PROC FAR` 的 `FAR` 关键字），栈顶为真时把 `ret` 改写成 `retf`。修完后源码里「`PROC FAR` 内的裸 `RET`」共 3 处，与原始 ROM 的 3 个 `CA` 字节一一对应，没有遗漏也没有多改。
- **验证**：`verify_rom.py` 的结构差异从 26 段降到 8 段（另 15 段在数据区），剩余 8 段 = 6 个 1981 汇编器插入的 `nop` + 2 个 `xlat` 等价替换。
- **教训**：
  1. **汇编器的默认值可能来自上下文，而不是助记符本身**。`RET`、`CALL`、`MOV` 的字面形都在源码里，但宽度/远近由 `PROC`/`ASSUME`/字段类型隐式决定。逐行直译的老汇编源码，必须先找齐这些「上下文默认值」。
  2. 差异是「一个字节的 opcode 变化」（`C2`/`CA`）时，字节级比对只会报「同长异写」，语义级对拍才能点出 `ret` 与 `retf` 的区别。

## BUG-018 段超越写在无内存操作数的指令上，被当成标签定义

- **日期**：2026-11-18T09:21:47+08:00
- **类别**：本仓代码缺陷（`lang` 前端语句识别）
- **现象**：`cs: xlatb` 编出 `D7`，**段前缀静默丢失**（NASM 3.02 编 `2E D7`）；换成自带内存操作数的指令（`cs: lodsb`）则直接报错，而且报的是不相干的 `duplicate symbol 'cs'`：
  ```
  bits 16
      cs: xlatb
      cs: lodsb
  # error: duplicate symbol 'cs'（第 3 行），note: previous definition ... （第 2 行）
  ```
- **根因**：`<段>:` 只在「后面跟着内存操作数」时被识别成段超越；后跟 `xlatb`/`lodsb` 这类**无操作数**指令时，前半句被当成 `cs` 标签定义（`cs:` 定义了一个叫 `cs` 的标签，`xlatb` 是标签后的第一条语句），段前缀因此消失。`xlatb` 之所以不报 `duplicate symbol` 只是因为源码里只写了一次 `cs:`。
- **危害**：`2E D7` 与 `D7` 差一个 CS 段超越，`XLAT` 会去读 DS 而不是 CS。IBM 5150 BIOS 的 `XLAT CS:K11`/`XLAT CS:K9` 正好用这个写法，移植脚本只能改写成语义等价但多 1 字节的 `mov al, cs:[bx]`（`2E 8A 07`）。
- **状态**：未修。属前端语句识别，改动落在 `lang_lex/lang_asm` 的「标签 vs 段前缀」判定，需要单独开卡（黄区）。当前影响被移植侧的等价替换兜住，ROM 语义不受影响。
- **追记（2026-11-18T09:52 复核，订正上文的对照数据）**：
  1. **`cs: xlatb` 不是任何一家的合法写法**。NASM 3.02 对它报 `instruction expected, found ':'`；上文说的 `2E D7` 是 NASM 对 **`cs xlatb`**（无冒号的前缀词形式）的输出，被错挂到带冒号的写法上了。MASM 的写法是 `XLAT CS:表名`——段超越挂在**可选的表操作数**上，1981 年的汇编器据此编出 `2E D7`，原始 ROM 的这两个字节可证。另两点实测：NASM 也接受**方括号内**的 `mov al, [cs:bx]`（`2E 8A 07`，tatum 按 ADR-0009 §3 刻意拒绝）；前缀词可以**独占一行**（`cs` 换行 `xlatb`），字节与 `cs xlatb` 完全相同（`2E D7`），风险在于孤立前缀会粘到后面任意字节上，而不是「不同义」。三种写法对照：
     ```
                  NASM 3.02              MASM (1981)          tatum
     xlatb        D7                     XLAT → D7            D7
     cs xlatb     2E D7                  （不支持前缀语句）   报错 unsupported instruction 'cs'
     cs: xlatb    报错 instruction       不适用               静默编 D7（cs: 当标签定义）
                  expected, found ':'
     XLAT CS:表   语法不同               2E D7                报错（xlat 期望 0 操作数）
     mov al,cs:[bx] 2E 8A 07             等价                2E 8A 07
     ```
  2. 因此缺陷性质应记为「**非法输入被静默接受**」，而不是「不支持某种写法」：`<标识符>:` 在语句开头无条件当标签定义，**不校验名字是否与寄存器/关键字冲突**（`ax:`/`bx:`/`cs:`/`ds:` 四例 NASM 全部拒绝，tatum 全部接受、不报错、不产生字节）。更糟的是这个 `cs` 标签**永远无法被引用**——操作数位置的 `cs` 仍解析为段寄存器（`jmp cs` 报 `must be an immediate operand`，`[cs]` 报地址寄存器非法）。
  3. 「无内存操作数的指令没有段超越表达方式」是**另一个问题**（能力缺口，不是本条）：NASM 走前缀词，MASM 走文档操作数。tatum 的段超越契约是「写在方括号外、紧跟内存操作数」，且 §9.7 与 ADR-0009 §3 已**刻意否决**前缀语句 `es mov ax, [bx]`——所以这条路属既定设计，不是漏实现；要扩展须另开 ADR。
  4. 建议拆成两件事：**(a) 缺陷，可直接开卡**——标签定义处拒绝寄存器名与关键字，报「标签名不能是寄存器」；**(b) 能力，需 ADR**——为 `xlat`/ 串指令提供段超越，形态在「MASM 式文档操作数」与「NASM 式前缀词」之间选，后者要推翻 ADR-0009 §3 的否决。

- **追记（2026-11-18T10:20 处置，问题 (b) 已解决、问题 (a) 仍开放）**：
  - **(b) 能力缺口已消**：ADR-0013 + TC-012 落定「段前缀词」——`es`/`cs`/`ss`/`ds` 作语句首词、与 `rep`/`lock` 同层，可作用于 `xlat`/`xlatb`、`lods*`、`movs*`、`cmps*`（源操作数）。`cs xlatb` 现在编 `2E D7`，与 NASM 的 `cs xlatb`、MASM 的 `XLAT CS:表` 三方一致；`stos*`/`scas*` 因 ES 段不可超越而报错（刻意比 NASM 严）。上一段说的「要推翻 ADR-0009 §3 的否决」实测不必：ADR-0009 §3 否的是**跨语句** 前缀（`#repeat` 展开后「下一条」不可判定），同语句前缀词有 `rep` /`lock` 在先，不冲突。ADR-0013 因此只**收窄** ADR-0009 §2(1) 的适用范围，并把对 `es mov ax, [bx]` 的否决理由改写为「同一件事不给两种写法」（原理由已被 `rep`/`lock` 的先例推翻）。
  - **(a) 缺陷仍开放**：`cs:`/`ax:`/`mov:` 这类带冒号的非法标签定义依旧静默通过，`cs: xlatb` 仍然编出 `D7`（丢前缀）。修法：标签定义处校验名字，命中寄存器/关键字/助记符即报错。**未修的原因是它属另一类改动（语句识别），按「一张卡一个模块一类改动」分开走**，开卡后补。
  - 对 IBM 5150 移植的影响：翻译器可把 `XLAT CS:表` 直译成 `cs xlatb`，去掉 `mov al, cs:[bx]` 兜底，产物那两处与原始 ROM 的 `2E D7` 逐字节对齐（详见 TC-013）。
- **追记（2026-11-18T11:55 处置，问题 (a) 已解决）**：ADR-0015 + TC-015 在标签定义处加了校验（提交 `3d2ef0e`）。拒绝集合比上一段建议的更窄——判据是「这个名字在**操作数位置**会不会被优先解释成别的东西」，只有三个来源：寄存器表命中（`ax`/`al`/`rax`/`es`/`cs`/`ss`/`ds`/`xmm0`/`st` …）、宽度词命中（`byte`/`word`/`dword`/`qword`/`tword`）、字面量 `st`。诊断两条：`label name 'cs' is a register` 与 `label name 'byte' is a size specifier`。实测推翻了上一段「命中助记符即拒」的建议：把 30 余个保留词逐个定义成标签再 `jmp` 回引，`mov:`/`org:`/`bits:`/`cpu:`/`align:`/`section:`/`db`–`dq`/`resb:`/`far:`/`near:`/`short:`/`strict:`/`rel:`/`rep:`/`lock:` **全部** 编出 `90 EB FD`——标签可达，与操作数位置毫无冲突；局部 `.ax:`/`.cs:` 同样可达（`90 90 EB FD`，NASM 3.02 一致）。拒绝它们只会造出比 NASM 更严、且无人受益的差异，故一律放行。现在 `cs: xlatb` 报 `label name 'cs' is a register`，不再静默编出 `D7`；`cs xlatb`（`2E D7`）与段超越 `mov ax, cs:[si]`（`2E 8B 04`）零变化。

## BUG-019 `bits 64` 下 `mov r16, sreg` 少发 `66`、`mov r32, sreg` 被编成写段寄存器

- **日期**：2026-11-18T12:35:00+08:00
- **类别**：编码（`mov r/m16, sreg` 与 `mov sreg, r/m16` 的模式与位宽解析）
- **发现**：TC-017 实测 `bits 64` + `mov ax, fs` 时与 NASM 不一致，追查发现 `es`/`cs`/`ss`/`ds` 同样中招——**与 fs/gs 无关，是既有缺陷**。
- **现象**（`bits 64`，NASM 3.02 对照）：

  | 源码 | tatum | NASM | 差异 |
  | --- | --- | --- | --- |
  | `mov ax, es` | `8C C0` | `66 8C C0` | 少 `66`：64 位模式默认 32 位操作数，`8C C0` 实为 `mov eax, es` |
  | `mov ax, fs` | `8C E0` | `66 8C E0` | 同上 |
  | `mov eax, es` | `8E C0` | `8C C0` | **方向错**：编成了 `mov es, eax`（写段寄存器而非读） |
  | `mov es, ax` | `8E C0` | `8E C0` | 一致 |
  | `mov es, eax` | `8E C0` | `8E C0` | 一致 |

- **根因（初判，待确认）**：`tools/insns.dat` 只有两行——`mov r16/m16,sreg GPR.N66.NONE:8C/s` 与 `mov sreg,r16/m16 GPR.N66.NONE:8E/r`。`r16/m16` 只覆盖 16 位寄存器，`mov eax, es`（gpr32）没有对应形式；而它在 64 位模式下**没有报错**，反而落到 `8E` 行产出写段寄存器的字节，说明匹配阶段对该组合有回退路径需要一并查。`N66` 的语义是「不发 66」，在 16 位模式下正确（`mov ax, es` = `8C C0`），但在 64 位模式下这条形式**需要** `66`——同一个标志在两种模式下含义相反。
- **影响**：`bits 64` 里 `mov r16, sreg` 静默编成 32 位读、`mov r32, sreg` 静默编成写段寄存器。两者都不会报错，属静默错码。16 位模式不受影响（`mov ax, es` = `8C C0`，TC-017 之前与之后都正确）。
- **修复**：未修复。候选：
  1. 新增 `mov r32/m32, sreg`（`8C/s`，无 `66`）与 `mov r64, sreg`
     （`8C/s` + REX.W）两行，`N66` 只保留给 16 位行；
  2. 给 `r16/m16` 类型词按 `bits` 拆成 `B16`/`B64` 两组形式（`bits 16` 不发 `66`、`bits 64` 发 `66`），与 `push imm` 的既有做法一致。
  倾向 2：一行一个模式，符合 `guide-add-instruction.md` 第 48 条。
- **验证**：`bits 64` + 上表五个写法，实测（2026-11-18，`temp/build-v2`）。该缺陷与 TC-016/TC-017 无关：本次未触碰 `mov r16/m16, sreg` 与 `mov sreg, r16/m16` 两行数据、`no66` 的发射逻辑与 `r16/m16` 类型词，是在 TC-017 对照 NASM 时连带发现的。

## BUG-019 修复补记（TC-018，2026-11-18T21:10:00+08:00）

> append-only：上文不改写，本条只订正与补完。两条候选都未采用，实际修法在第三条里——上文「倾向 2」的结论被 ADR-0018 §5 否决。

- **订正上文现象表（两处）**：
  1. 「`mov eax, es` → `8E C0`，**方向错**：编成了 `mov es, eax`」**是测量假象，不是缺陷**。复现脚本复用同一个输出文件，`mov eax, es` 编译失败（`rc != 0`）时 `t.bin` 保留了上一例 `mov es, eax` 的 `8E C0`，看起来像「编出了写段寄存器的字节」。逐例独立目录重测后确认它实际报 `operand 2 of 'mov' must be a 16/32/64-bit general register`。**教训**：探针必须每例独立目录（或先删输出文件），否则失败例会继承前例字节——这与 `--frontend lang` 漏写那次是同一类陷阱。
  2. 补两条上文漏记的现象（同为 `bits 64`）：`mov word [rax], es` tatum 与 NASM 3.02 **都**给 `8C 00`（两实现同错，应为 `66 8C 00`）；`mov rax, es` NASM 给 `8C C0`，缺 `REX.W`（BUG-015 家族的 NASM 侧缺陷，判据按 SDM 取 `48 8C C0`）。
- **根因（已确认，ADR-0018 §1.3）**：`emit_gpr_form` 的 `0x66` 判据本身已经是模式感知的 `width == 2 && !no66 && a->bits != 16`——「`bits 16` 不发 `66`」已由 `a->bits != 16` 守卫承担。`N66` 在 `8C` 行是**重复抑制**：`bits 16` 多余、`bits 64` 有害；而在 `8E` 行正确且必要（只取低 16 位，位宽不改变编码）。**同一标志在两条行上正确取值相反**才是真根因。上文猜的「匹配阶段有回退路径」不存在。判据另用 iced-x86 交叉确认：`8C C0` = `MOV_rm32_Sreg`（288）、`66 8C C0` = `MOV_rm16_Sreg`（287）、`48 8C C0` = `MOV_rm64_Sreg`（289）。
- **修复（ADR-0018 D1）**：`8C` 行删 `N66` → `mov r16/m16,sregGPR.NONE:8C/s`；`8E` 行保留 `N66`，并在 `insns.dat` 注释与 ADR 里写明「两行含义相反，改前先读 ADR-0018，不要统一清理掉」。**未改 `src/lang_asm.c`**，类型词与形式数不变（75 / 2213 / 1042）。
  - `bits 16` 零变化（守卫接管）：`mov ax, es` 仍 `8C C0`、
    `mov word [bx], es` 仍 `8C 07`。
  - `bits 64`：`mov ax, es` = `66 8C C0`、`mov ax, fs` = `66 8C E0`、
    `mov word [rax], es` = `66 8C 00`。
  - **连带行为变化**：裸内存 `mov [rax], es` 由 `8C 00` 变 `66 8C 00`。新行为与全仓惯例一致（`mov [rax], ax` = `66 89 00`——裸内存宽度取类型词的 `m16`）；旧 `8C 00` 是 `N66` 掩盖宽度推导的巧合结果。
  - **未修完**：`mov eax, es` / `mov rax, es` / `mov es, eax` /`mov es, rax` 仍报错（ADR-0018 D3/D4 经用户决定推迟，判据冻结在 TC-018「推迟项」表，后续开卡直接取用）。
- **验证**（2026-11-18，`temp/build-v2`）：`test_lang_asm` **7280** 项全过
  （新增 22 条断言）；`nasm_diff_8086` 303 例 0 mismatch；
  `iced_check_8086` 276 例核对 0 mismatch；ctest Debug **232/232**、
  Release **232/232**；四道文档门禁全绿。
- **状态**：静默错码部分**已修复**；缺形式部分**已推迟**（ADR-0018 D3/D4）。跟踪：TC-018、ADR-0018。

## BUG-020 `jcxz` 在 32/64 位模式编成别的助记符（静默错码）

- **类别**：代码缺陷（编码错误，静默）
- **日期**：2026-11-19T00:40:00+08:00
- **现象**：`jcxz` 的数据行是 `BR.sjmp:E3`，不带任何地址尺寸信息。`E3` 数哪个计数寄存器**由地址尺寸决定**，于是：
  | 模式 | tatum | NASM 3.02 | `E3` 在该模式的真身 |
  | --- | --- | --- | --- |
  | `bits 16` | `E3` | `E3` | JCXZ（对） |
  | `bits 32` | `E3` | `67 E3` | **JECXZ**（错） |
  | `bits 64` | `E3` | 报错 | **JRCXZ**（错） |
  `jecxz`/`jrcxz` 两个助记符则完全不存在（`unsupported instruction`）。
- **触发条件**：任何非 16 位模式下的 `jcxz`。
- **根因**：`BR.sjmp` 只表达「只有 rel8 形式、不参与松弛」，没有表达「计数寄存器宽度固定」的字段；ADR-0021/ADR-0023 的地址尺寸判据都以「有内存操作数」为前提（`mem_addr_bits`），无操作数的分支指令推不出。16 位模式恰是默认值，所以一直没暴露。
- **修复**（TC-024 / ADR-0024 §7.1）：`ENC_BR_RE` 加可选限定
  `BR.A16|A32|A64.sjmp:<opc>`，`InsnForm.ia`（0 = 随模式）在
  `emit_branch_form` 里按 `ia != mode_addr_bits(a)` 发 `0x67`；
  `ia == 16` 在 `bits 64` 拒绝、`ia == 64` 在非 64 位拒绝。数据行：
  `jcxz` 加 `A16`，新增 `jecxz`（`A32`，i386）与 `jrcxz`（`A64`）。
  `loop`/`loope`/`loopne` 不带限定——它们恒数默认尺寸的寄存器。
- **验证**：12 组合（4 助记符 × 3 模式）与 NASM 3.02 逐字节一致，其中 `bits 64` 的 `jcxz` 与 `bits 16/32` 的 `jrcxz` 两侧都报错；`test_lang_asm` 新增 7 条断言；`bits 16` 的 `jcxz` 字节不变。
- **教训**：「只有 rel8 的分支」不等于「模式无关的编码」。地址尺寸与操作数尺寸是两套默认值，凡是**名字里带寄存器**的隐式操作数（`jcxz`/`jecxz`/`jrcxz`、`movs`/`cmps` 那类隐式 DS:SI），都要单独判「宽度从哪来」。

## BUG-021 助记符的唯一形式被模式门控排除时，静默零字节输出

- **类别**：代码缺陷（诊断缺失 + 零字节输出，静默）
- **日期**：2026-11-19T00:55:00+08:00
- **现象**：
  | 写法 | 修复前 | 应为 |
  | --- | --- | --- |
  | `bits 32` + `les ax, [bx]` | rc=0，输出只有 `67` | 报错 |
  | `bits 64` + `les ax, [rax]` | rc=0，输出为空 | 报错 |
  即语句既没编出指令，也没报错，`rc` 还是 0。
- **触发条件**：某助记符的**全部**形式都被模式门控（`B16`/`B32`/`B64`/`n64`）在匹配阶段排除，且源码操作数个数与形式相同。
- **根因**：`enc_insn_db` 在所有形式落空后调 `expect_nops(a, d->mn, ol->n, INSN_FORMS[d->first_form].nops, ...)`；该函数在 `got == want` 时直接返回 `true`（它的职责只是报「操作数个数不对」）。同一坑此前只在**装饰符**路径被发现并加了守卫（源码里那段注释即为此），模式门控路径没覆盖。
- **修复**（TC-024）：匹配循环记 `mode_skip`，在 `best_pos < 0` 且
  `same_nops` 时报 `instruction '%s' is not available in %d-bit mode`。
- **验证**：`bits 32`/`bits 64` 的 `les`/`lds` 现在都报错；`bits 64` 的 `pusha` 文案不变（FIXED 的 `n64` 仍走发射阶段）；`test_lang_asm` 新增 2 条断言，其余 7764 项全过。
- **教训**：「兜底报错函数返回值」不能当作「编码成功」用——`expect_nops` 在个数对得上时返回 `true` 是设计使然，任何新的 `continue` 路径都要自问「全被跳过时谁负责报错」。

## BUG-022 `invlpg` 只判 80286，在 286 上静默编出 386 指令

- **类别**：代码缺陷（能力门控缺失，静默）
- **日期**：2026-11-18T00:00:00+08:00
- **现象**：
  | 写法 | 修复前 | 应为 |
  | --- | --- | --- |
  | `bits 16` + `cpu 286` + `invlpg [bx]` | rc=0，输出 `0F 01 3F` | 报 `requires i386` |
- **触发条件**：`invlpg`（`0F 01 /7`）是 80386 引入的指令，经手写编码器 `enc_desc_mem()` 发射，而该函数入口只判了 `CPU_FEAT_I286`。
- **根因**：`enc_desc_mem()` 同时服务 `sgdt`/`sidt`/`lgdt`/`lidt`（80286）与 `invlpg`（80386），门控写死成两者共同的 `I286`。同批的 `enc_desc_rm()` 没有这个问题（它服务的 12 条都是 80286）。
- **修复**（TC-027）：`enc_desc_mem()` 增加 `CpuFeat feat` 参数（0 = 无额外要求），五个调用点里只有 `invlpg` 传 `CPU_FEAT_I386`。仍**先**判 `I286`：8086 上要保留「`0F` 前缀根本不存在」这条更准确的文案。
- **验证**：`cpu 8086` 报 `requires 80286 or later (0F-prefixed opcodes
  do not exist on the 8086)`、`cpu 286` 报 `requires i386`、`cpu 386`
  起正常；`test_lang_asm` 新增 2 条断言，其余 7938 项全过。
- **教训**：「同一族共用两个 80286 指令」不等于「能力要求也相同」。手写编码器的入口判据是按**函数**写的，而函数是按**编码形状**划分的——形状相同、引入层级不同的指令（这次的 `0F 01 /7`）必须按调用点传参，不能沿用函数名上的那一档。

## BUG-023 `8C` 的内存形式接受 `dword`/`qword` 标注，但内存侧恒写 2 字节

- **类别**：代码缺陷（语法误导，静默）
- **日期**：2026-11-20T14:22:00+08:00
- **现象**（`bits 64`，tatum `--frontend lang -f bin`）：
  | 写法 | tatum（修前） | 硬件实测写入 | iced `memory_size` | MASM |
  | --- | --- | --- | --- | --- |
  | `mov word [rax], es` | `66 8C 00` | 2 字节 | 2 | `8C 00` |
  | `mov dword [rax], es` | `8C 00` | **2 字节** | 2 | `A2022` |
  | `mov qword [rax], es` | `48 8C 00` | **2 字节** | 2 | `A2022` |
- **触发条件**：`8C` 的目的操作数是**带显式宽度的内存**。寄存器目的（`mov eax, es` = `8C C0`、`mov rax, es` = `48 8C C0`）没有这个问题。
- **根因**：TC-067 依 ADR-0018 D3 的「写出宽度**就是**操作数尺寸」新增了 `r32/m32,sreg` 与 `r64/m64,sreg` 两行。该结论对**寄存器目的**成立，对**内存目的**不成立：`8C` 的内存操作数在 SDM 里恒为 `m16`，`0x66` 与 `REX.W` 只改寄存器侧的位宽，内存写入宽度始终 2 字节。于是 `mov dword [rax], es` 接受了标注却忽略它——写的不是 4 字节。
- **修复**：**已修复（2026-11-20，TC-068 / ADR-0018 补记）**。内存形式由 `r32/m32` / `r64/m64` 收回 `r32/m16` / `r64/m16`（与 `8E` 侧同构），显式 `dword` / `qword` 内存标注改报 `operand 1 of 'mov' must be a 2-byte memory operand (explicit size is 4 bytes)`；寄存器目的三条字节零变化。解码侧 `8C 00` / `48 8C 00` 成为 tatum 汇编不出的编码，反汇编整条退 `db`。
- **验证**：`python tools/probes/masm_probe.py es` 对照三家；
  硬件探针 `temp/masm/hwprobe/`（`ml64` 发原始字节 + C 侧填 `0xFF` 读回）：
  `8C 00` / `66 8C 00` / `48 8C 00` 三种前缀**都只写 2 字节**，
  而 `8C C0` / `48 8C C0` 写 32/64 位、`66 8C C0` 只写 16 位。
  单测 `test_lang_asm` 8546 全通过、`test_lang_disasm` 1494 全通过。
- **教训**：**放宽可接受写法，前提是写法声称的语义真的生效**。原先的「宁宽勿窄」措辞（TC-067 日志）把「多收几种写法」当成收益，而这里多收的两种写法是**谎报宽度**——比拒收更危险，因为它不报错、还编出了字节。
- **追加教训（2026-11-20 复查）**：本条最初的判据来自 iced 的 `memory_size`，而 ADR-0018 §1.2 当年恰好看漏了同一个字段、只读了 `Code` 名（`MOV_rm32_Sreg`），据此断言「`8C 00` 写 4 字节」。**同一份取证里 iced 的两处输出互相矛盾，当年只取了一处。** 解码器可以当第二意见，不能当判据；行为事实用硬件探针，形式声明用手册（ADR-0054 §9 的 0.5 条把层级写死）。

## BUG-024 复用同一 CASE 的两条 pipeline 用例共享中间 `.pp` 路径，`ctest -j` 下互抢

- **类别**：测试缺陷（用例间不隔离，只在并行下暴露）
- **日期**：2026-11-22T12:30:00+08:00
- **现象**：`ctest -j 6` 跑全量时 `golden_number_overflow_error` 偶发失败，
  报的是 `preproc stage failed (rc=1); the case must preprocess cleanly`
  加 `error[IO004]: cannot write output file
  'build/tests/golden/number_overflow_warn.pp'`——**与它要断言的
  `AS023` 毫无关系**。串行跑、或单独跑这一条，永远不复现。
- **触发条件**：两条用例用 `-DCASE=` 指向**同一份源文件**，且都交给 `run_pipeline.cmake` / `run_pipeline_fail.cmake` 驱动；两个脚本都用 `get_filename_component(_name "${CASE}" NAME_WE)` 推导中间文件路径，于是 `_pp` 落在同一个 `<NAME_WE>.pp` 上。`--number-overflow` 的正/负两路正是这个形状（ADR-0068 D7 要求同一份源同时钉住 warn 档与默认档）。
- **根因**：中间产物路径只由 CASE 决定，不由**用例**决定。TC-102 引入负向那条时只改了 `ARGS2` 与 `EXPECT_RC`，没人注意两条用例共用了输出路径。
- **修复**（TC-103 附带；缺陷由 TC-102 引入、在 TC-103 的并行验证中发现）：两个驱动脚本加可选 `STEM`（默认仍是 `NAME_WE`），负向用例传 `-DSTEM=number_overflow_error`。其余用例行为零变化。
- **验证**：`ctest --test-dir build -C Debug` → 269/269；`-C Release` → 269/269；`-R "golden_number_overflow" -j 8` 连跑 20 轮全通过（修复前在 `-j 6` 全量里实测复现过 1 次，串行从不复现）。
- **教训**：**并行的测试用例之间，任何写盘路径都必须是「用例名」的函数，不能是「输入文件名」的函数。** 同一份输入被多条用例复用时（正/负两路、不同档位、不同前端），这是必然踩到的坑；串行门禁会把这类缺陷一直藏着，直到某天开了 `-j` 才以「flaky」的面目出现。

## BUG-025 `--frontend=asm` 下 lang 阶段诊断的行号是 `.pp` 行，不是源行

- **类别**：诊断质量（默认前端给出的位置指错文件行）
- **日期**：2026-11-23T02:10:00+08:00
- **现象**：同一份源、同一处错误，两个前端报的行号差一倍——
  ```
  $ tatum --frontend=lang -f bin -o x.bin ln3.asm
  ln3.asm:3:1: error[AS198]: operand size required for 'mov' ...
  $ tatum --frontend=asm  -f bin -o x.bin ln3.asm
  ln3.asm:6:1: error[AS198]: operand size required for 'mov' ...
  ```
  源文件只有 3 行，错误在**第 3 行**。默认前端（ADR-0072 之后默认就是 `asm`）报 6；`--frontend=lang` 报 3（正确）。
- **触发条件**：`--frontend=asm` 或 `-a`，且 lang 阶段产生任何诊断。pp 阶段自己的 `PP…` 诊断不受影响。语料里凡是脚本按 `--frontend=asm` 聚合错误的场合都会看到偏移（这也是 `temp/nasm_err_lines.py` 当初改成「先 `-E` 落 `.pp`、再 `--frontend=lang` 编 `.pp`」两段走的原因）。
- **根因（已定位）**：`run_pipeline()`（`src/preproc.c`）把 `pp_opt.emit_line_markers` 恒置 1（ADR-0071 D4），于是中间流是「一行 `%line 源行 "文件"` + 一行语句」的形态；lang 侧把标记收进 `LangSrcMap`（ADR-0063 D4）只供**清单/符号表**用（`src/lang_asm.c:9128` 附近），**诊断路径不查这张表**，直接把语句在中间流里的行号（`pp_line`）当源行打印。理论上应为 `src_line`/`file`/`chain`。
- **影响**：位置信息错（行号约等于 2×源行，文件字段恰好是源文件名，更迷惑），不影响产物字节与退出码。
- **修复**：**已修（TC-131 / ADR-0095，2026-11-25）**。比原判断多一层：位置表只由 `lang_exec` 在**执行** `%line` 时建，而 parse 在 exec 之前，所以「只让诊断出口查表」修不到 `PA…`。落地做法：diag 的 `report()` 加线程局部位置重映射钩子（400+ 调用点零改动）＋ 建表前移到 parse 之前（按行扫记号）＋ 标记解析收成 `lang_srcmark_parse()` 一处。`in_macro` 为真时列号置 0（主位置落在调用行，与 NASM 3.02 的主位置一致）；两条 gap 另记（`LX…`、NASM 的「定义处」附注）。验证：新增 10 例（`TestDiagSourceMap`），Debug/Release CTest 各 280/280、三判据不变。原判断保留在下面，作为「只查表不够」的教训。
- **原判断**：正确做法是在诊断出口按 `lang_srcmap_find(a->srcmap,line)` 映射一次（`file`/`line`/`chain` 三者都要换），并把映射放进 `Asm` 可访问的位置；这会同时影响 `AS…`/`LX…` 全部诊断与 `--show-suppressed` 的统计文案，需要单独一张卡与全量 golden 复核。
- **验证**：`temp/syn/ln3.asm`（3 行，第 3 行 `mov [eax], 1`）两前端对比，
  见「现象」段。
- **教训**：**中间产物带位置标记，就必须在所有出口消费它，不能只给清单用。**「清单行号对得上」曾让这条缺陷看起来像已修——实际只有清单查表。

## BUG-026 中文 Windows 控制台按 GBK 解释 UTF-8 输出，中文全成乱码

- **日期**：2026-11-28T00:06:46+08:00
- **现象**：真终端里在 `tatum-dbg` 的 raw 行编辑器中输入 `; 中文注释 abc`，屏幕上显示乱码；手输中文与整行粘贴都一样。清单注解 `; 占 N 字节`（TC-146 新增）在终端里同样是乱码，重定向到文件再打开则正常。
- **触发条件**：Windows 控制台代码页不是 UTF-8（中文系统默认 936），且有非 ASCII 文本被写到**控制台**。重定向到文件/管道时不触发。
- **根因**：程序内部一切文本都是 UTF-8 字节（`05-high-level-design.md` §7.3、清单「UTF-8」），而控制台把字节按**它自己的代码页**解释。`中` 的 `E4 B8 AD` 按 GBK 解码即为 `涓` 加半个字，成串即乱码。输入侧没有问题：raw 模式读 `ReadConsoleInputW`，拿到的是 UTF-16 码元，与代码页无关；`le_apply` 把码点编成 UTF-8 存进缓冲区，缓冲区的字节是对的——乱码只出在**回显的解码**这一步。实测 `chcp` = 936、注册表 `ACP` = 936，可直接复现。
- **影响**：中文（以及任何非 ASCII）在终端上不可读；`tatum-dbg` 的宽度表再准也无从体现（乱码的显示宽度与真实字符无关）。产物字节、退出码与管道输出都不受影响。
- **修复**：**已修（TC-147，2026-11-28）**。新增 `src/console.{c,h}`：进程启动时（两个 `main` 的首行，早于任何输出）把 Windows 控制台的输出代码页切到 65001；`stdin` 是控制台时连输入代码页一起切（`fgets` 回退路径要按 UTF-8 收字节）。判据是 `GetConsoleMode()` 成功——重定向的流一个字节都不碰；改动过就 `atexit` 恢复，因为代码页是**控制台**的状态、跨进程共享。POSIX 空实现（终端就是字节流，编码由 locale 决定）。
- **验证**：`test_console` 3 项（性质断言：调用前后代码页要么不变、要么正好是 `CP_UTF8`；返回值与实际状态一致；重复调用恒 `false`）；`unit_tests.py` 417 条、全部 Golden 与对拍逐字节不变（stdout 全走管道，本改动在那里是空操作）；Debug/Release CTest 各 283 项。真终端人工：手输与粘贴 `; 中文注释 abc` 逐字正确，退出后 `chcp` 仍为 936。
- **教训**：**「我们写的是什么编码」与「终端按什么编码读」是两件事。** 之前所有编码相关的检查（Golden、往返、对拍）都在管道里跑，管道没有代码页，于是「中文能正确显示」这条用户侧能力一直没有判据；真终端回执才发现。以后凡是只能靠屏幕才看得见的性质（颜色、宽度、代码页），都要在卡的验收里单列一条人工项，别指望 CTest 覆盖。

## BUG-027 折行整行重绘时旧行残留，屏幕重复显示同一行内容

- **日期**：2026-11-28T15:52:26+08:00
- **现象**：真终端（Windows pwsh）在 `tatum-dbg` 的 A 模式拉窄窗口后打超长行 `mov ax, 111111111111111111111`，屏幕重复出现 3 行完全相同的内容；用户回执贴出三行。
- **触发条件**：raw 行编辑路径 + 折行（显示列超过 `term_cols`）+ 窗口变窄或重绘后行数变少。管道环境（`isatty` 假）不触发。
- **根因**：`le_render()` 从 `st->cur_row` 回到起点后，只在**本次新内容覆盖到的每一行**写 `\x1b[K` 清行尾；当新内容比旧内容短、或列宽变化导致折行数减少时，旧画面多出来的那些行完全没有清除，成为残影。另一个放大因素：`le_read_line()` 只在进入时取一次 `term_cols_now()`，同一行编辑期间窗口变化不会重取，`layout()` / `seg_end()` 仍按旧列宽排版，与终端实际折行位置不一致。
- **影响**：仅屏幕显示——内容重复、光标错位，容易误以为输入被重复提交。`st->buf` 与产物字节、退出码均不受影响。
- **修复**：**已修（TC-150，2026-11-28）**。`le_render()` 在回到旧画面首行后按上次 `st->rows` 逐行 `ESC[K` 清完，再回到首行画新内容；单行画面不发额外序列。`le_read_line()` 改为每轮重绘前重取终端列宽（不放在 `le_render()` 内，以免单测被宿主终端宽度污染）。
- **验证**：机器侧新增 `render_clears_stale_rows_when_shorter`：断言旧 2 行 → 新 1 行的完整字节流，并锁定单行 → 单行序列不变；绿阶段 `test_lineedit` 115 项全绿。**真终端回执通过**（2026-11-28，用户按同一序列复测「无残影」；沿用 Windows pwsh 环境，版本未提供）。
- **教训**：**整行重绘必须先按旧画面清除，再画新画面**——只清新内容覆盖的区域，在内容变短时必然留残影。这类问题在管道/Golden 里完全看不见，只能靠真终端人工项覆盖。

## BUG-028 Windows raw 路径收不到括号粘贴标记，多行粘贴逐行提交

- **日期**：2026-11-28T15:52:26+08:00
- **现象**：真终端（Windows pwsh）复制 3 行汇编粘进 `tatum-dbg` 的 A 模式，三行被逐行提交，停在第三行、前两行已执行。
- **触发条件**：Windows raw 行编辑 + 多行粘贴。POSIX 分支不受影响（终端会发 `ESC[200~` / `ESC[201~`）。
- **根因**：`le_read_key()` 的 Windows 分支只在收到**字面** `ESC[200~` 时置 `g_paste`，之后把 `VK_RETURN` 转成 `\n` 而非提交。但 Windows `ReadConsoleInputW` 收不到 conhost 的括号粘贴标记——粘贴内容以逐字符 `KEY_EVENT` 送达，换行是普通 `VK_RETURN`，`g_paste` 恒假，于是每行立即触发 `LE_KEY_ENTER`。这不是匹配器写错，而是**终端→应用**的协议在该平台不可用。
- **影响**：多行粘贴的可用性（会被拆成多条语句提交）；不改输出字节与退出码。清单原写「不逐行提交」是 POSIX 口径，对 Windows 不成立。
- **修复**：**已修（TC-152 / ADR-0108，2026-11-28）**，且是**有条件**的修复：`le_term_init()` 在输入句柄上再试 `ENABLE_VIRTUAL_TERMINAL_INPUT`，成功则改读 `ReadFile` 的 VT 字节流、与 POSIX 共用同一份 ESC/UTF-8/括号粘贴解析器（`le_read_key_stream()`）；设置失败仍退回 `ReadConsoleInputW`，那条路径的现象按平台限制保留。不是「设了标志就好」——标记只存在于 VT 字节流里。另修掉共享解析器里非 ASCII 码点多移一位的老缺陷（BUG-029）。
- **验证**：机器侧已绿——`tests/unit/test_lineedit.c` 注入
  `ESC[200~…\r\n…ESC[201~`，断言粘贴内的 `\r`/`\n` 是行边界键、退出后的
  `\r` 恢复 ENTER（`stream_bracketed_paste_keeps_lines`、
  `stream_paste_line_boundaries`），Debug/Release 全量 CTest 通过。
- **真终端回执（2026-11-28T23:17，Windows Terminal + pwsh，版本未提供）**：TC-152 落地后同一操作（`A` 模式粘 `mov ax, 1` / `mov bx, 2` /`add ax, bx`）**不再逐行提交**，用户回执「工作正常」——逐行执行这一现象消失，VT 路径确认生效。TC-153 落地后同一序列为「第一行进缓冲、其余排队，三次 Enter 逐行原样汇编」，用户再次回执「工作正常」。**主路径关闭**；同一时段**老 conhost 粘 3 行也排队**（2026-11-28T23:22 用户回执），说明该终端同样接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`——原先「conhost 无括号标记、只能逐行提交」的判断**作废**；native 回退路径保留，但本轮没有实测终端触发它。未单独回执项：Linux xterm（待环境）、粘贴含空行与 `Ctrl-C` 丢弃剩余行的边界行为。
- **教训**：括号粘贴是终端主动发给应用的协议，应用不能单方面开启。跨平台验收必须按平台分列，不能把 POSIX 的行为写成通用承诺。

## BUG-029 行编辑字节解析器把非 ASCII 码点多移 6 位，中文落成非法 UTF-8

- **日期**：2026-11-28T20:40:40+08:00
- **现象**：POSIX 真终端在 `tatum-dbg` 里敲中文（或粘贴含中文的行），缓冲区落进 4 字节非法 UTF-8，回显乱码、列宽与光标错位，提交给汇编器的也是非法字节。`中`（U+4E2D）解出来是 `0x4000E2D`。
- **触发条件**：raw 行编辑的**字节路径**上任何非 ASCII 输入——POSIX 一直如此；Windows 从 TC-152 起 VT 路径也走这份解码（native 路径用 UTF-16 码元，不受影响）。
- **根因**：`le_read_key()` 的 UTF-8 组装先按首字节取有效位并左移（2 字节 `<<6`、3 字节 `<<12`、4 字节 `<<18`），紧随其后的循环又为每个续字节左移 6 位，相当于整串多移了一个位宽。`utf8_encode()` 再把越界码点编成 4 字节，于是 `中` 的 3 字节序列变成 4 字节垃圾。
- **修复**：**已修（TC-152 / ADR-0108，2026-11-28）**。首字节只取有效位（`&0x1F` / `&0x0F` / `&0x07`），移位交给续字节循环；改动落在抽出来的共享解析器 `le_read_key_stream()` 里，只此一处。
- **验证**：`tests/unit/test_lineedit.c` 新增
  `stream_utf8_two_three_four_bytes`，用 é(2 字节) / 中(3 字节) /
  😀(4 字节) 三档断言 `LeKey.cp` 逐一还原；Debug/Release 全量 CTest 通过。
- **教训**：ADR-0104 落地以来，行编辑的按键用例全是 `le_apply` 的**合成键**，平台层「字节 → 码点」这一跳没有一条断言，错位因此一直静默——POSIX 真终端中文输入从未被机器侧覆盖，只能靠人工回执。抽共享实现时顺手补上三档宽度的表驱动断言，成本几分钟，收益是这类错位再不会静默。

## BUG-030 粘贴超过 256 行时后半截被并成一行、且抢在已排队行之前提交

- **日期**：2026-11-29T00:48:12+08:00
- **现象**：向 `tatum-dbg` 的 `A` 模式粘贴 300 行源码，第一行不是粘贴的第 1 行，而是第 257～300 行用空格连成的一大坨；按回车提交它之后，才轮到第 1～256 行逐条浮出。全程没有任何提示。
- **触发条件**：单次粘贴超过 `LE_PEND_MAX`（256 行）——`pend_push()` 失败
  之后的那一段。
- **根因**：ADR-0109 §2.4 把「队满」的收尾定成「换行落空格、内容不丢」，并在 `PASTE_END` 里加了 `if (!pend_overflow && pend_n > 0)` 跳过队首回填。两处叠加的后果与定案相反：①尾段被空格连成一行，作为汇编语句没有意义；②尾段留在缓冲区里，于是**第一个被提交**，先入队的那 256 行反倒在它之后，顺序整个颠倒；③`pend_total` 只数真正入队的行，提示停在 `256/256`，用户得不到「被截断」的任何信号。单测里那句「队满时不做队首回填，避免打乱顺序」把因果写反了，所以红灯从未亮过。
- **影响**：超限粘贴的内容既错序又变形，且不可解释；饱和前的行为不受影响。
- **修复**：**已修（TC-156 / ADR-0111，2026-11-29）**。队满时**整行丢弃**（`pend_dropped` 计数，不再落空格）；`PASTE_END` 一律回填队首，顺序与粘贴一致；`tatum-dbg` 在 `le_read_line` 返回后取一次计数，发一条 `warning[DB011]` 说明丢了多少行；`Ctrl-C` / EOF 出口清零计数、不报警告。
- **验证**：`tests/unit/test_lineedit.c` 改写队满用例
  （`paste_queue_cap_drops_rest_keeps_order`）——断言队满后缓冲区为空、
  计数递增、`PASTE_END` 回填队首、提示为 `1/256`；新增
  `paste_queue_dropped_cleared_by_cancel` 断言取消/EOF 后读回 0。
  改前旧断言 `CHECK_STR(buf, "y ")` / `"y "` 在改后必红（`""` / `"x"`），
  即本条缺陷的机器侧证据。Debug/Release 全量 CTest 通过。
- **教训**：「内容不丢」不等于「行为正确」——一条退化路径只要改变了内容归属或顺序，就必须有断言把顺序本身钉住，否则定案文字会与实际行为长期背离而没有人发现。


## BUG-031 内存缺显式尺寸被报成「必须是通用寄存器」（SSE 形态）

- **现象**：`bits 64` 下 `cvtsi2sd xmm0, [eax]` 与 `cvtsi2ss xmm0, [eax]`
  报 `error[AS105]: operand 2 of 'cvtsi2sd' must be a 32-bit general register`，
  而同族 VEX 形态 `vcvtsi2sd xmm0, xmm1, [eax]` 报的是
  `error[AS119]: operand size required ... (add dword or qword)`。
  两条指令都收内存操作数（`m32!`/`m64!`），按提示改不出来——用户被引向
  「换成寄存器」，真正要补的只是宽度词。
- **根因**：`enc_insn_db()` 全部形式落空时按「失配位置最靠后」挑一条报，判定是 `if (pos > best_pos)`（严格大于）。`cvtsi2sd` 的行序是 `r32`/`r64`/`m32!`/`m64!`，前两条对内存操作数在 pos 1 报 `MATCH_KIND`（只收寄存器），后两条在同一位报 `MATCH_NEED_SIZE`；同位置平局时行序在前的 `r32` 胜出，诊断遂变成类型错误。
- **修复**：在平局处加一条规则——`tag == MATCH_NEED_SIZE`、`best_tag == MATCH_KIND` 且失配操作数是内存时，让 `NEED_SIZE` 胜出（ADR-0120 D1 / TC-168）。不改行序（INV-04）、不按助记符特判（INV-03）、不改诊断码集。
- **验证**：`tests/unit/test_lang_asm.c` 三条新断言（两条缺尺寸、一条寄存器写错仍报类型错误）先红后绿（`3 of 9058 checks failed` → `9058 checks passed`）；双侧邻居场景实测未变（`mov [rax], cr0`、`addsd xmm0, eax`、`paddd xmm0, eax`、`setz [rax]`）；Debug/Release 全量 CTest 各 284/284。审计报告两条候选的诊断文本随之刷新，分类计数 944/334/599 不变。
- **教训**：诊断优先级规则一旦建立在「行序」上，数据行的书写顺序就会偷偷决定用户看到的错误信息；同族不同形态（SSE 与 VEX）报两种话，往往不是语义差异，而是候选集差异——查这类问题的入口是行序，不是文案。

## BUG-032 x87 的 WAIT（`0x9B`）排在地址尺寸前缀之后

- **现象**：`bits 64` 下 `fstsw word [eax]` 编出 `67 9B DD 38`，NASM 3.02 编出 `9B 67 DD 38`——两侧都成功但字节不同，属矩阵里最危险的 `diff` 类；既有用例全用 `[rax]`/`[bx]`（不触发 `0x67`），所以长期没被抓到。
- **根因**：`encode_insn()` 先发语句级前缀组（`rep`/`lock` → 段超越 → `0x67`），再把 `dispatch_insn()` 产出的指令体拼上去；而 `emit_x87_form()` 把 WAIT 的 `0x9B` 当作**指令体首字节**写进临时缓冲，于是 `0x67` 落到了 FWAIT 之前。`9B` 是独立的 FWAIT 指令，不是可被前缀修饰的操作码，必须排在所有前缀之前。
- **修复**：拼装前剥离指令体首字节 `0x9B`，先发它、再发前缀组、最后拼余下字节；`body_shift` 减去被剥离的字节数，使指令体内记录的重定位偏移与 RIP 回填项整体平移（ADR-0122 D3）。无前缀时两种写法字节相同，行为不变。
- **验证**：`fstsw word [eax]`=`9B 67 DD 38`、`fstcw [eax]`=`9B 67 D9 38`
  与 NASM 逐字节相同；`fstsw word [rax]`/`fstsw ax`/`finit`/`fwait` 等
  无前缀形式字节不变；语法矩阵 x87 八条全 `same`，全量 270 条不符 0；
  `test_lang_asm` 9112 项、`test_lang_disasm` 1688 项通过。
- **教训**：前缀顺序的问题只在「WAIT + 地址尺寸前缀」同时出现时显形，按单条指令铺用例抓不到，得按**前缀组合**铺。另一个坑：`SBuf.data` 是 `char *`，判首字节必须转 `unsigned char`——`tmp.data[0] == 0x9B` 在 MSVC 的 `char` 有符号下恒假，首版修补静默失效，靠临时插桩才看出 `tmp0=FFFFFF9B`。

## BUG-034 pre-commit 在 Windows 选中 `python3` 应用执行别名，三道文档门禁静默失败

- **日期**：2026-11-30T12:24:00+08:00
- **类别**：环境 / 工具链（`.githooks/pre-commit` + Windows `python3.exe` 应用执行别名）——不是本仓产品代码缺陷，但会让提交门禁误红且无诊断。
- **现象**：`git commit` 被拒绝，钩子只打印 `✗ check_docs`、`✗ gen_test_docs --check`、`✗ doc_version --check`，随后是「提交被拒绝」，**没有任何脚本输出**。把同样三条命令换成 `python tests/check_docs.py` 等在 PowerShell 手动执行，全部通过。
- **根因**：钩子按 `python3`、`python`、`py` 的顺序取第一个 `command -v` 能找到的解释器，但不校验它是否真的可执行。本机 PATH 中 `python3.exe` 指向 `%LOCALAPPDATA%\Microsoft\WindowsApps\python3.exe`（应用执行别名）；在 Git sh 的非交互调用下该存根直接以非零退出且不输出。`run_check()` 捕获到的 `out` 为空，于是三道门禁都表现为「✗ + 空输出」。`command -v` 只判存在，不判可用。
- **修复**：未改仓库脚本（避免在同一提交里混入门禁改动）。提交时把临时目录中的 `python3.exe`（复制自 `py.exe` 启动器）前置到 `PATH`，三道门禁即全部通过；`8bfcca1` 与 `139012a` 均由此完成。建议把钩子的解释器选择改为逐个候选执行 `-c "import sys"` 验证可用，或至少把 `python` 放在 `python3` 之前，并在失败时输出解释器路径与退出码。
- **验证**：`Get-Command python3 -All` 显示来源为
  `%LOCALAPPDATA%\Microsoft\WindowsApps\python3.exe`；前置 shim 后钩子
  依次打印 `✓ check_docs`、`✓ gen_test_docs --check`、
  `✓ doc_version --check`。真实解释器
  `%LOCALAPPDATA%\Programs\Python\Python315\python.exe` 手动执行通过。
- **教训**：
  1. **解释器发现也是门禁的一部分**：`command -v` 成功不等于命令可执行；Windows 的应用执行别名是典型反例。
  2. 门禁失败时必须输出被捕获的 `out`、解释器路径与退出码；当前 `out` 为空时现场只剩「✗」，无法区分「检查未通过」与「根本没跑起来」。
  3. 这类修复应单独成提交并附最小复现，不应与业务/文档改动混在同一提交里。

## BUG-034 修复补记（2026-11-30T12:32:43+08:00）

- **修复**：`.githooks/pre-commit` 的解释器选择改为 `python` → `python3` → `py`，并对每个候选执行 `-c 'import sys'` 验证可用后才采用；`run_check()` 失败时附带解释器名与退出码，输出为空时打印解释器路径。检查内容与退出码语义未变，未用 `--no-verify`。
- **验证**：在 Git sh（`C:\Program Files\Git\bin\sh.exe`）中逐个探测：
  `python` → Python 3.15（可用）、`python3` → WindowsApps 别名（失败）、
  `py` → 可用。直接执行更新后的钩子得到 `✓ check_docs` /
  `✓ gen_test_docs --check` / `✓ doc_version --check`，rc=0，未使用
  临时 shim。
- **备注**：用户在 pwsh 中直接运行 `python`（非全路径）正常，与此一致；问题只在旧钩子优先选中了 `python3` 别名。

## BUG-035 文档中心的站外链接全部 404（AGENTS.md、源码、任务卡等）

- **日期**：2026-11-30T12:42:16+08:00
- **类别**：站点/工具（`website/.vitepress/config.mts` +
  `website/scripts/prepare-docs.mjs`）
- **现象**：文档中心首页的 `AGENTS.md`、`.ai/README.md`、`tests/*.py`、`tools/*` 等链接点击后 404；右上角「在 GitHub 上编辑此页」也指向不存在的 `main` 分支。
- **触发条件**：访问由 VitePress 构建的文档中心（`srcDir` 是
  `website/.docs/`，只镜像 `docs/`）。
- **根因**：源文档用 `../AGENTS.md`、`../../tests/...` 这类相对路径指向仓库内 `docs/` 之外；`prepare-docs.mjs` 只复制并修补文本，没有改写这些链接，构建产物里它们仍是相对路径，而镜像站没有对应页面。`config.mts` 的 `ignoreDeadLinks` 又把这类链接排除在死链检查外，于是构建为绿、链接为 404。`editLink` 另把分支硬编码成 `main`，远端默认分支实为 `master`。
- **修复**：`prepare-docs.mjs` 在镜像层把目标落在 `docs/` 之外的链接、以及 `docs/` 内无入口页的目录链接，改写为 `https://github.com/hexminds/tatum/{blob|tree}/master/<仓库相对路径>`；源文档保持相对路径不变。`config.mts` 删除 `ignoreDeadLinks`，让真实死链在构建期失败；`editLink` 改用 `repoBranch = 'master'`。
- **验证**：`node scripts/prepare-docs.mjs` 报告 `站外链接改写 24 处`；
  对 `website/.docs/**/*.md` 复跑审计，`docs/` 之外残留链接 0 条；
  `npm run docs:build` 通过（11.71s），生成的 `index.html` 中
  `AGENTS.md` 指向 `blob/master/AGENTS.md`、`superpowers/` 指向
  `tree/master/docs/superpowers`，`edit/master/docs` 出现于编辑链接。
- **教训**：用 `ignoreDeadLinks` 压掉告警会让「构建绿」与「链接可达」脱钩；镜像站对站外引用必须在镜像层改写，而不是只屏蔽检查。

## BUG-036 VitePress 构建在 ADR-0125 的行内 `{{...}}` 上失败

- **日期**：2026-11-30T12:42:16+08:00
- **类别**：站点/工具（`website/.vitepress/config.mts`）
- **现象**：`npm run docs:build` 在
  `adr/0125-cpu-feat-128-bit-mask.md` 处失败，报
  `Error parsing JavaScript expression: Expected number in radix 16`。
- **触发条件**：文档行内代码包含 C 初始化器字面量 `` `{{0x...ull, 0x...ull}}` ``（ADR-0125 第 73/85/91/136 行附近）。
- **根因**：VitePress 只给围栏代码块加 `v-pre`，行内 `<code>` 仍参与 Vue 模板编译；`{{...}}` 被当成插值表达式，`0x...` 不是合法 JS 数字。
- **修复**：在 `markdown.config` 中包装 `code_inline` 渲染规则，给行内 `<code>` 补 `v-pre`，关闭 Vue 对行内代码的编译。
- **验证**：重新构建通过；生成的 `adr/0125-cpu-feat-128-bit-mask.html` 保留字面量 `{{0x...ull, 0x...ull}}`，无表达式解析错误。
- **教训**：文档里的 `{{` 在围栏代码块里安全、在行内代码里不安全；新增此类写法必须过一次站点构建，不能只跑 Markdown 文本检查。

## BUG-037 AVX-512ER 标量 sd 形式的元组写成 T4（应为 T8）

- **日期**：2026-11-30T15:59:23+08:00
- **类别**：指令数据行（`tools/insns.dat` 的 `vrcp28sd`/`vrsqrt28sd`）
- **现象**：`vrcp28sd xmm0, xmm1, [rax+8]` 在 tatum 下编出
  `62 F2 F5 08 CB 40 02`，NASM 3.02 与 iced-x86 为 `... 40 01`；
  `[rax+64]` 在 tatum 下为 `... 40 10`，NASM 为 `... 40 08`。
  `vrsqrt28sd` 同理（`CD`）。同族 `vrcp28ss`/`vrsqrt28ss` 的 `T4` 正确。
- **触发条件**：汇编这两条指令的任何 `disp8` 内存操作数（`--syntax nasm` 与默认方言相同）。
- **根因**：两条数据行的元组写成 `.T4`，但形式是 64 位标量（`xmm/m64`），Tuple1 Scalar 的 `disp8×N` 中 N=8；应写 `.T8`。此前矩阵与单测没有覆盖这两条指令的 `disp8` 比例，缺陷未暴露。
- **修复**：两行 `.T4` → `.T8`，重新生成 `src/lang_insn_tables.h`；
  矩阵与单测各补 `[rax+8]`（→`01`）与 `[rax+64]`（→`08`）回归。
- **验证**：修正后 tatum 与 NASM 3.02 逐字节相同，iced-x86 回读同名；
  `nasm_syntax_matrix` 与 `test_lang_asm` 覆盖。
- **教训**：标量 `sd` 族一律 `T8`、`ss` 族 `T4`；只看字节长度发现不了，必须用「元素字节的非整数倍位移」实测（`+4`/`+8` 与 `+64` 两个点同时看），否则 `disp8` 差异会被相同长度掩盖。

## BUG-039 文档门禁的需求编号正则只认两位，FR-100～FR-103 从未被覆盖校验
- **日期**：2026-11-30T18:20:00+08:00
- **类别**：工具/门禁（`tests/check_docs.py`）
- **现象**：`check_docs.py` 报 `107 requirements traced`，而 `03-requirements.md` 实际有 103 条 FR + 8 条 NFR（111 条）。FR-100～FR-103 既不计入「已定义」，文件里对它们的引用也不进入 ID 引用校验；追踪覆盖门禁对这 4 条静默放行。
- **触发条件**：需求编号进入三位数（FR-100 起）后运行 `tests/check_docs.py`。
- **根因**：`REQ_ROW_RE` 与 `REF_RE` 的 FR/NFR 分支写成 `\d{2}`，只匹配两位编号；`07-traceability.md` 的 111 行本身齐全，所以没有报错，只是覆盖口径少算了 4 条。
- **修复/处置**：两处改为 `\d{2,}`（仍要求至少两位），并在 `03-requirements.md` 修正过期的「74 条 FR + 6 条 NFR」与「971 个助记符 / 1984 个形式」表述；`00-index.md` 的「66 条 FR + 6 条 NFR」同步改为 103/8。
- **验证**：`python tests/check_docs.py` 报
  `199 docs, 3872 id refs, 111 requirements traced, 132 ADRs`；FR-100～FR-103
  在 ADR-0071/0072/0073 与 status/log 中的引用全部通过定义校验；
  `doc_version.py --check` 与 `gen_test_docs.py --check` 通过。
- **教训**：
  1. 编号正则要用「至少 N 位」而不是「恰好 N 位」，否则跨位数时静默漏检。
  2. 门禁统计数字与人工口径（103+8=111）对不上时，先查门禁而不是先信数字。
  3. 受控文档里的运行数字一旦写成具体值就会过期；能用「一千多个」这类量级表述时不要写死。

## BUG-043 `bits 32`/`16` 下 VEX/EVEX/XOP 形式接受 64 位通用寄存器
- **日期**：2026-12-01T00:00:00+08:00
- **类别**：本项目缺陷（编码器匹配层）。
- **现象**：`bits 32` 下下列写法被接受并编出带 REX.W 的形式，而 NASM 3.02 一律拒绝（`instruction not supported in 32-bit mode`）：
  1. `andn rax, rbx, rcx` → `C4 E2 E0 F2 C1`（VEX）
  2. `vcvtss2si rax, xmm0` → `C4 E1 FA 2D C0`（VEX）
  3. `blcfill rax, rbx` → `8F E9 F8 01 CB`（XOP）
  4. `llwpcb rax` → `8F E9 F8 12 C0`（XOP）
  `bits 16` 同样接受 `blcfill rax, rbx`。
- **触发条件**：非 64 位模式下，形式匹配到 `kind=0/6/11` 且操作数里含 64 位通用寄存器。legacy/GPR（AS185）、SSE（AS105/AS234）、MOFFS 等路径已有自己的模式判定，不受影响。
- **根因**：`dispatch_insn` 选行时只比较操作数类型与宽度，没有检查 `a->bits`；VEX/EVEX/XOP 的发射路径也不像 legacy 那样补模式判定。`f->w` 不能作为判据——`m64` 内存形式在 32 位模式合法。
- **修复**：在匹配成功分支、发射之前，对 `kind=0/6/11` 遍历操作数；若为 `OP_REG` 的通用寄存器且宽度为 8、当前模式不是 64，就在该操作数位置报 `AS185`（与 legacy 同文案）。SSE 的 `umonitor rax` 仍走原路径，保留更具体的 AS234。
- **验证**：新增 5 条 `bits 32`/`bits 16` 负例（VEX/XOP）与 4 条正例
  （`andn eax,...`、`llwpcb eax`、`movsd xmm0, qword [eax]`、
  `fld qword [eax]`，字节与 NASM 3.02 一致）；`test_lang_asm` 12050 条、
  Debug/Release 全量 CTest、矩阵 1091 条、审计 1187/91/599 均通过；
  合法输入字节与反汇编不变。
- **教训**：
  1. 模式门应放在「匹配成功后的统一入口」，按 kind 各补一份迟早会漏；但要避开已有更具体诊断的路径，先确认各发射器的既有判定。
  2. 判据看操作数是不是 `OP_REG` 的 GPR，而不是 `f->w`：64 位数据宽度可以由 `m64` 内存合法表达，`bits 32` 也能编。
  3. 补新编码种类（如 XOP）时，应同时问一句「它继承的共用路径缺哪些模式判定」，否则新形式会复制旧缺口。

## BUG-049 APX map4 未禁掩码装饰符，`push2 rax{k5}, rbx` 被接受

- **日期**：2026-12-02T07:51:23+08:00
- **类别**：本项目缺陷（编码器 / 反汇编的 APX 语义校验）。
- **现象**：四条 APX EVEX map4 形式接受并编出 AVX-512 掩码装饰符：

  ```text
  push2 rax{k5}, rbx   → 62 f4 7c 1d ff f3   （NASM 3.02 报
                                              error: mask not permitted on this operand）
  62 f4 7c 1d ff f3    → push2 rax{k5}, rbx  （反汇编同样接受）
  62 f4 7c 1c ff f3    → push2 rax{k4}, rbx  （aaa=4 实为 NF=1）
  ```

  受影响助记符：`push2` / `pop2` / `push2p` / `pop2p`（`tools/insns.dat:4302-4305`）。
- **触发条件**：APX map4 形式带 `{k1}`–`{k7}`；或反汇编上下文 `aaa != 0`。
- **根因**：`nomask` 只在数据行标了 `NM` 时生效（`tools/gen_insn_tables.py:1105,1164`；编码器注释见 `src/lang_asm.c:7742-7744`，反汇编判定见 `src/lang_disasm.c:1812`）。四条 APX 行只标了 `B1`/`LIG`，漏了 `NM`。而 APX 的 `EVEX.aaa` 与 AVX-512 同字段不同语义：低两位必须为 0，bit2 是 NF（XED `EVAPX()` 的 `MASK=0 / MASK=4` 之外一律 error）。
- **修复（2026-12-02T08:20 已实施，TC-234）**：四条行加 `NM`（纯数据改动，编码器与反汇编零改动）：

  ```text
  push2    r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:FF/6    apx
  push2p   r64,r64  EVEX.LIG.NDD.B1.W.NM.NP.M4:FF/6  apx
  pop2     r64,r64  EVEX.LIG.NDD.B1.NM.NP.M4:8F/0    apx
  pop2p    r64,r64  EVEX.LIG.NDD.B1.W.NM.NP.M4:8F/0  apx
  ```

  副作用：`aaa=4`（NF=1）今后按不可解码退回 db。本项目尚未建模 NF，拒绝比静默当掩码正确；将来做 NF 时须改成「低两位为 0、bit2 允许」的专门校验。
- **验证（已补）**：五个掩码写法（`{k5}`、`{k5}{z}`、`push2p {k1}`、`pop2 {k3}`、`pop2p {k1}`）改前 tatum 全部接受并编出 `62 f4 7c 1d` 一类字节、改后全部 `AS213`；反汇编三条 `aaa != 0` 的字节退回 `db`；`test_lang_asm` 12981→**12991**、`test_lang_disasm` 8090→**8099**；矩阵 1340→**1343**（新增三条 `tc234-*` 登记 `nasm_err`，不符 0）；`check_insn_tables`、审计 `--check`、Debug/Release **284/284** 全绿，0 warning。同批修掉 `nasm_syntax_matrix.py` 的 `classify()`：`nasm_err` 此前只判 NASM 一侧拒绝，tatum 照编也判通过——这正是本缺陷能长期漏检的原因之一。
- **教训**：
  1. 「同字段不同语义」不能靠默认不校验兜底。EVEX 的 `aaa`/`b` 在 APX 下变成 NF/ND，AVX-512 的掩码与广播在此空间全部不成立；新增编码空间时要专门问一句「哪些既有装饰符在这里不成立」。
  2. 数据行的拒绝能力是**逐行声明**的（`NM`），不是按 kind 继承的。加 APX 形式时照抄 `B1`/`LIG` 而漏 `NM`，得到的是「能编但编错语义」。
  3. **负例用例存在 ≠ 负例有效**。`nasm_syntax_matrix.py` 的 `classify()` 在 `nasm_err` 分支只看了 NASM 的返回码，tatum 照编也算通过；本缺陷因此连「补一条负例」都拦不住。判据必须两侧都验，测试脚手架本身也要按它自述的语义审一遍。

## BUG-050 传统 GPR 路径静默截断 EGPR（r16–r31），`add rax, r16` 编成 `r8`

- **日期**：2026-12-02T11:27:49+08:00
- **类别**：本项目缺陷（编码器 / 传统 GPR 前缀路径）。
- **现象**：`cpu apx` 下 `r16`–`r31` 可被词法/匹配层接受，但传统 GPR 形式只取寄存器号低 3 位发 ModRM、REX 只有一位扩展位，bit4 被丢弃：

  ```text
  add rax, r16   → 4C 01 C0   （实为 add rax, r8；NASM 3.02 给 D5 48 01 C0）
  add r16, rax   → 49 01 C0   （实为 add r8, rax；NASM 给 D5 18 01 C0）
  mov rax, r16   → 4C 89 C0
  push r16       → 41 50
  ```

- **触发条件**：任意未支持 REX2/EVEX 的 kind 4（GPR）或 kind 4 `/o` 形式，操作数写成 EGPR。ADR-0172 D7 只拦了 EGPR 作内存基址/变址（`AS264`），寄存器操作数没有入口守卫。
- **根因**：`emit_modrm()` 对 `rm`/`reg` 只发 `code & 7`，`build_rex()` 只发 REX 的 R/X/B 三位；EGPR 的 bit4 在传统路径没有承载位，且匹配阶段不检查寄存器号，最终静默产出语义不同的字节。
- **修复（2026-12-02，TC-239 / ADR-0177）**：传统 GPR 加 `R2OK` 行标志，`add` 的 11 条传统行标 1；`{rex2}` 或出现 EGPR 时把 REX 换成 `D5 payload`（R4/B4 落位），`add rax, r16` 恢复为 `D5 48 01 C0`。未标 `R2OK` 的形式收到 EGPR 时报 `AS269`，不再发 `r8` 的字节（`mov rax, r16`、`push r16` 变为错误）；显式 `{rex2}` 只在 64 位 + `cpu apx` 下可用。
- **验证（已补）**：`test_lang_asm` 13026→**13211**、`test_lang_disasm`
  8140→**8436**；矩阵 1355→**1419**（1368 `same`、不符 0），其中
  `tc239-rex2-*`/`tc239-egpr-*` 覆盖字节、往返与冲突负例；Debug/Release
  各 **284/284**，0 warning。
- **教训**：
  1. **「新寄存器类」必须同时审编码位与入口守卫**。只加寄存器名、只拦一种用法（内存）不够；凡是 `code & 7` 的发射点都要问 bit4 去哪了。
  2. 静默截断比报错危险：它让错误字节看起来完全合法，现有矩阵与往返用例都测不到。新增寄存器类时先写「截断即错」的负例，再谈支持。
  3. 前缀类特性（REX2）适合做成「同一形式换前缀」，复用既有行序与立即数择优；复制整套数据行会让每条形状都要重新对齐一次。

## BUG-051 反汇编对 16 位 EGPR 的 REX2 丢 66，往返字节不一致

- **日期**：2026-12-02T15:15:56+08:00
- **类别**：本项目缺陷（反汇编器 / REX2 宽度渲染）。
- **现象**：`66 D5 10 89 C0`（RAW 字节，语义为 `mov r16w, ax`）被解成 `{rex2} mov r16d, eax`；把该文本重新汇编得到 `D5 10 89 C0`，`66` 字节被静默丢掉，违反「产物可重编」的往返判据。
- **触发条件**：长模式 REX2 字节同时带 `0x66` 与 B4/X4（寄存器号 16–31），且形式是寄存器-寄存器（内存基址走的 `render_reg_apx()` 用地址宽度，不受影响）。
- **根因**：`render_reg_apx()` 只放行 `width == 8/4`，宽度 2 的 EGPR 渲染失败后，两趟候选循环的第二趟把 `66` 当强制前缀丢弃并重算宽度，于是以 32 位名字渲染成功。第二趟本意是服务 SSE 强制前缀，这里却让一条本可解码的字节换成了错误宽度。
- **修复（2026-12-02，TC-250 / ADR-0188）**：`render_reg_apx()` 放行 `width == 2` 与 `1`（渲染 `r<code>w` / `r<code>b`），第一趟即可成功，文本为 `{rex2} mov r16w, ax`，重编字节与输入一致。
- **验证（已补）**：`test_lang_disasm` 新增 30 条解码（含 `66 D5 10 89 C0`、`67 66 D5 50 8B 40 04`）与一段整段往返；10348→**10595** 全绿；矩阵 1726→**1752**（0 不符）；Debug/Release 各 **284/284**、0 warning。
- **教训**：
  1. **候选第二趟会掩盖渲染失败**。凡是「第一趟失败 → 丢前缀重试」的路径，都要用往返用例确认丢掉的字节确实属于可丢的强制前缀。
  2. 新寄存器宽度的支持不能只看汇编侧；反汇编的宽度渲染是白名单式的，漏一档就会以「更短的名字」静默产出，不会报错。

## BUG-052 Linux 严格 C11 下 fileno 隐式声明导致构建失败

- **日期**：2026-12-05T17:30:00+08:00
- **类别**：本项目缺陷（构建配置 / 跨平台兼容层）。
- **现象**：Ubuntu 26.04.1 / GCC 15.2.0 上按项目既定配置
  (`CMAKE_C_EXTENSIONS OFF` → `-std=c11`) 全量构建时，`src/compat.h`
  的 `tatum_isatty()` 报 3 处 `implicit declaration of function 'fileno'`
  （`-Wimplicit-function-declaration`，GCC 14+ 升级为 error），构建在
  14% 处中断；Windows MSVC 走 `_WIN32` 分支用 `_fileno`，不受影响。
- **触发条件**：非 Windows 平台 + GCC 14+（或 Clang 把该警告当错误）
  + 项目严格 C11 构建。`__STRICT_ANSI__` 定义后 glibc 不暴露 POSIX
  的 `fileno` 声明。
- **根因**：`compat.h` 在严格 C11 下调用 POSIX 函数 `fileno`，但没有定义任何 feature test macro；MSVC 分支用 `_fileno` 掩盖了该问题。
- **修复（2026-12-05，TC-292）**：`CMakeLists.txt` 非 MSVC 分支加 feature test macro，在编译器命令行全局定义，保证在所有系统头之前生效。初版用 `_POSIX_C_SOURCE=200809L` 只解决 fileno，GCC 继续暴露 `realpath`（XSI 扩展，需 `__USE_XOPEN_EXTENDED`）；最终改用 `_XOPEN_SOURCE=700`，glibc `features.h` 会同时推导出 `_POSIX_C_SOURCE=200809L` 与 `__USE_XOPEN_EXTENDED`，一并覆盖两处。另在 `preproc_macro.c` 两处给 `StrVec.v`（`char **`）加显式转换到 `const char *const *`，满足 `src_init_lines()` 的只读签名。编译错误清零后静态链接仍报 `floor()` 未解析（TC-281 引入，MSVC 无独立 math 库故未暴露），给 `tatum_core` 在非 MSVC 平台链接 `m`。单测 `test_lang_asm.c` 的 `rmdir` 隐式声明（非 MSVC 分支漏 include `<unistd.h>`）也一并补齐。全量 CTest 又暴露第 7 处：`test_directives` 的字符串字面量含 `??)`（C trigraph），GCC 严格 C11 下替换为 `]` 而 MSVC 不实现 trigraph，导致 `%str(%??)` 喂进预处理器变成 `%str(%]`，3 项断言失败；用 `\?\?` 转义打断问号序列修复（字符串拼接无效——trigraph 替换在翻译阶段 1），不改判据与期望。共 7 处，同一根因：Windows 编译器与头文件路径的宽容（以及不实现 trigraph）遮蔽了严格 C11 + GCC 14+ 的检查。
- **验证（已补）**：Ubuntu 26.04.1 / GCC 15.2.0 上 Debug/Release 全量构建零错误；全量 CTest 通过（数字见当轮交接）；产物字节与 Windows 基线一致（由既有 NASM/iced 对拍用例覆盖）。
- **教训**：
  1. **「MSVC 能编译」不等于跨平台兼容层正确**：`compat.h` 的 `_WIN32` 分支遮蔽了 POSIX 分支的 feature macro 缺失，直到换 GCC 才暴露。跨平台单点封装必须同时验证两侧。
  2. **feature test macro 必须在编译器命令行定义**：写在头文件里太晚（调用点常先包含其它系统头），只有 CMake 全局定义能保证在任何 `#include` 之前生效。

## BUG-053 16 位 OMF 公共符号夹具用近调用配 retf，运行跑飞卡死

- **日期**：2026-12-11T15:00:00+08:00
- **类别**：本项目缺陷（测试夹具 / 16 位调用约定）。
- **现象**：`dos_omf_e2e` 夹具链接出的 `app.exe` 在 DOS 下运行立即卡死/
  跑飞。
- **触发条件**：`omf16_common.asm` 用 `call other`（近调用，`E8`），库里
  `other` 以 `retf`（`CB`）结束。
- **根因**：近调用只压入 IP，远返回弹出 IP:CS；CS 取自未初始化的栈，于是跳转到任意段。夹具此前只做结构 Golden、从未实际执行，所以 e2e 一直通过。
- **修复（2026-12-11，TC-315 后续）**：`omf16_common_lib.asm` 的 `other`
  改为近返回 `ret`（`0xC3`），`dos_omf_e2e.py` 的偏移 16 断言同步改为
  `0xC3`。
- **验证（已补）**：`dos_omf_e2e.py` 在 tatum 与 NASM 两路均通过；重新生成的 `app.exe` 偏移 16 为 `C3`，`call` 返回后执行 `mov ax,4C00;int 21h` 正常退出。
- **教训**：结构 Golden 不能代替调用约定自检；夹具若宣称可运行，必须保证 call/ret 配对，DOS 下错配会直接跑飞。

## BUG-054 COFF64 `REL32` with trailing immediate bytes omits `REL32_1..5` adjustment

- **日期**：2026-12-15T05:51:00+08:00
- **类别**：本项目缺陷（COFF64 重定位生成与 `tatum-link` 解析）。
- **现象**：在 `win64` COFF 输出中执行 `add dword ptr [matum_g_value], 1`（`83 05 <disp32> 01`）并用 `tatum-link` 链接后，运行时把 `1` 加到了 `matum_g_value` 的第 2 字节（`1234` 变成 `1490 = 1234 + 256`）。
- **触发条件**：x86-64 `RIP`-relative 内存操作数后紧跟 `imm8`/`imm16`/`imm32`（例如 `add dword ptr [sym], 1`、`mov dword ptr [sym], 42`）并输出 `-f win64` COFF。
- **根因**：
  1. `src/lang_asm_mem_encode.c` 的 `resolve_rip_fixes()` 对 `LANG_R_X86_64_PC32` 硬编码 `addend = field - 4`，未扣除 `disp32` 之后的尾随立即数字节数 `tail`。
  2. `src/lang_obj_coff.c` 的 `coff_reloc_type()` 将所有 `LANG_R_X86_64_PC32` 一律映射为 `IMAGE_REL_AMD64_REL32`（`0x0004`），未按 `tail = 1..5` 映射为 `IMAGE_REL_AMD64_REL32_1..5`（`0x0005..0x0009`）。
  3. `src/link/link_coff.c` 未识别 `COFF_REL_REL32_1..5`（`0x0005..0x0009`）。
- **修复（2026-12-15，TC-368）**：`resolve_rip_fixes()` 按 `tail = b->len - (pfx_len + fx->off + 4)` 计算 `addend = field - 4 - tail`；`lang_obj_coff.c` 在 `win64` 下按 `tail = 1..5` 发射 `0x0004 + tail`；`link_coff.c` 接受 `0x0005..0x0009` 并在 `addend` 中减去对应 `tail`。

## BUG-055 `--syntax=masm -f win64` bare data symbol (`lea rdx, sym`) encodes as `ADDR32` instead of `RIP`-relative

- **日期**：2026-12-15T05:51:00+08:00
- **类别**：本项目缺陷（MASM 64 位内存操作数解析）。
- **现象**：`--syntax=masm -f win64` 下 `lea rdx, sym` 编成 `48 8D 14 25 <disp32>`（`ADDR32` SIB），导致 `tatum-link` 在默认 `--image-base 0x140000000` 报 `LK008: ADDR32 relocation overflows in '.text'`。
- **触发条件**：`--syntax=masm` + 64 位对象格式（`-f win64`）+ 不带方括号的裸数据符号（`lea rdx, sym` / `mov rax, sym`）。
- **根因**：`src/lang_asm_parse.c` 的 `asm86` 裸数据符号分支只置了 `op->kind = OP_MEM` 和 `op->disp`，漏掉了像 `src/lang_asm_mem.c` 那样在 `a->bits == 64 && lang_fmt_is_obj(a->format)` 时置 `op->rip_rel = true`。
- **修复（2026-12-15，TC-368）**：在 `src/lang_asm_parse.c` 裸数据符号路径上，当 `a->masm && a->bits == 64 && lang_fmt_is_obj(a->format)`（且非 `wrt` 绝对修饰）时置 `op->rip_rel = true`。

## BUG-056 `tatum-link` `resolve_dll()` frees `q` before returning it on `-L <dir> -l <dll>`

- **日期**：2026-12-15T06:57:00+08:00
- **类别**：本项目缺陷（`tatum-link` DLL 路径解析 UAF / 双重释放）。
- **现象**：传入 `-L C:\Windows\System32 -l kernel32`（不经 Windows SDK `.lib`）时，Debug 版报 `error[LK006]: cannot open DLL` 且路径打印乱码，Release 版以 `-1073740940`（`0xC0000374`，`STATUS_HEAP_CORRUPTION`）崩溃。
- **触发条件**：`tatum-link` 传入 `-L <dir> -l <dll>` 且 `<dir>/<dll>.dll` 存在。
- **根因**：`src/link/link_main.c` `resolve_dll()` 的 `-L` 循环内写为 `char *res = file_exists(q) ? q : join3(paths->items[i], "/", name); free(q); return res;`，当 `file_exists(q)` 为真时先释放 `q` 再返回悬垂指针 `q`，随后 `link_dll_load_file()` 读取已释放内存并在 `main()` 结尾再次 `free(path)` 触发堆破坏。
- **修复（2026-12-15，TC-369）**：改为与下方 `SystemRoot/System32` 分支一致：`if (file_exists(q)) return q;` 提前返回，仅在走无后缀路径分支时 `free(q)`。

## BUG-057 Windows `CreateProcessA` / minimal env causes `tmpfile()` to fail with `IO007`

- **日期**：2026-12-15T10:12:00+08:00
- **类别**：本项目缺陷（Windows `tmpfile()` 路径行为）。
- **现象**：`matum` `compiler_mtm -o` 通过 `CreateProcessA` 直接拉起 `tatum.exe` 时，`tatum` 报 `error[IO007]: cannot create temporary file`；最小环境变量或工作目录在只读驱动器根目录时可稳定复现。
- **触发条件**：Windows 下调用 `src/preproc.c`（2 处）或 `src/preproc_stdmac.c`（1 处）中的 MSVC CRT `tmpfile()`。
- **根因**：MSVC UCRT `tmpfile()` 默认尝试在当前盘符根目录（如 `C:\`）创建临时文件，未回退到系统临时目录（`TMP`/`TEMP`/`USERPROFILE`/`Windows\Temp`），在非提权或 `CreateProcessA` 子进程环境下因权限失败返回 `NULL`。
- **修复（2026-12-15，TC-375）**：在 `src/outfile.h` / `src/outfile.c` 新增 `tatum_tmpfile()`（`_WIN32` 下走 `GetTempPathA` + `GetTempFileNameA` + `CreateFileA(FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE)` + `_open_osfhandle` + `_fdopen(..., "w+b")`；非 Windows 保持 `tmpfile()`），并替换上述 3 处调用。

## BUG-058 `web_demo_smoke` 在并行 CTest 下因外链字体阻塞 `load` 而超时假失败

- **日期**：2026-12-18T16:25:00+08:00
- **类别**：本项目缺陷（测试脚本 `website/scripts/demo-smoke.mjs`）。
- **现象**：并行运行全量 CTest（`-j`）时 `web_demo_smoke` 报「页面加载超时：演示器脚本未就绪」失败，单独运行脚本 10/10 通过。
- **触发条件**：`docs/web/index.html` 头部引用 `fonts.googleapis.com` 外链样式表；脚本 `waitReady()` 以 `document.readyState === 'complete'` 判就绪，且等待上限只有 20 秒。
- **根因**：无头浏览器加载外链样式受网络/代理与并行负载影响，`load` 事件长时间不触发，`readyState` 停在 `interactive`；另有 CDP 调用无超时、清理阶段 WebSocket 关闭可能拖住事件循环的历史问题。
- **修复（2026-12-18，TC-399）**：`website/scripts/demo-smoke.mjs` 启动参数加 `--no-proxy-server` 与 `--host-resolver-rules=MAP * ~NOTFOUND` 阻断外链；就绪条件改为只看 `TATUM_LEXER_DFA` 与演示器 DOM；等待统一放宽为 30/30/60 秒并给每个 CDP 调用加 60 秒超时；超时诊断输出页面快照；清理后留 5 秒 unref 强制退出兜底。
- **验证**：Debug / Release 全量 `ctest -j 8` 均 311 项注册、100% passed、0 failed（2 项 Windows 平台跳过）。

## BUG-059 `test_console` 仍按 TC-147 旧契约断言输出代码页，与 ADR-0252 冲突

- **日期**：2026-12-20T16:15:59+08:00
- **类别**：本项目缺陷（测试契约未随 ADR 同步）。
- **现象**：Windows 全量 `ctest` 中 `test_console` 稳定失败：`FAIL tests/unit/test_console.c:39: after == CP_UTF8`，1/4 checks failed。
- **触发条件**：任意 Windows CTest 运行；TC-405 全量验收首次记录为既有失败，实为 ADR-0252 落地后遗留的旧断言。
- **根因**：`tests/unit/test_console.c` 写于 TC-147 / BUG-026 时代，检查 `GetConsoleOutputCP()` 是否切到 65001；而 ADR-0252 D3 已改为「输出只设 `_O_U8TEXT` 流模式、永不改输出代码页，只有输入侧 `SetConsoleCP(CP_UTF8)` 是全局状态」。`src/console.c` 与 `src/console.h` 已按新契约实现，测试没有跟着改。
- **影响**：仅测试红，不影响产物字节、CLI、运行时编码行为或真终端回执；但它掩盖了真正的契约（输出 CP 不变、输入 CP 仅在 stdin 为控制台时变），使全量门禁长期留 1 项失败。
- **修复**：**已修（TC-406，2026-12-20）**：测试改为先判断 `stdin` 是否控制台，再断言输入 CP：`GetConsoleCP()` 在控制台 stdin 下为 `CP_UTF8`、否则保持原值；同时显式断言 `GetConsoleOutputCP()` 前后不变。POSIX 路径保持空操作断言。未改 `src/console.{c,h}`。
- **验证**：Debug/Release `ctest -R '^test_console$'` 通过；全量 Debug/Release `ctest -j 16` 318/318（2 项 Windows 平台跳过）。
- **教训**：ADR 改变平台边界契约后，旧测试可能仍钉着被否决的方案；判责要先读 Accepted ADR 与实现头的纪律条款，别按测试名或历史 bug 台账推断实现。

## BUG-060 Windows SDK 下 `shellapi.h` 先于 `windows.h` 导致全树构建失败

- **日期**：2026-12-20T16:15:59+08:00
- **类别**：本项目缺陷（构建阻塞，Windows SDK 头文件顺序）。
- **现象**：当前 Windows SDK（10.0.26100.0）编译 `src/compat.c` 时报 `shellapi.h(114,1): error C2061: syntax error: identifier 'STDAPICALLTYPE'`，随后 `C1003` 停止编译；Debug 构建 rc=1。
- **触发条件**：`src/compat.c` 在 `_WIN32` 分支中先包含 `<shellapi.h>` 再包含 `<windows.h>`；`STDAPICALLTYPE` / `DECLSPEC_IMPORT` 尚未定义。
- **根因**：包含顺序违背 Win32 SDK 的前置依赖；`<shellapi.h>` 依赖 `<windows.h>` 先提供基础类型与调用约定宏。该回归在 TC-405 会话中曾临时修过，但当前 HEAD 仍保留旧顺序。
- **影响**：所有包含 `compat.c` 的目标（核心库与 `test_config`）无法构建，因而任何 CTest 验证都无法进行；不影响源码语义或产物设计。
- **修复**：**已修（TC-406，2026-12-20）**：把 `<windows.h>` 移到 `<shellapi.h>` 之前，保留 `WIN32_LEAN_AND_MEAN` / `NOMINMAX`，不改其他逻辑。
- **验证**：Debug/Release 全树构建零错误，全量 CTest 318/318。
- **教训**：Windows SDK 头文件顺序本身就是构建契约；`shellapi.h` 必须晚于 `windows.h`。遇到 MSVC 大量 `STDAPICALLTYPE` / `DECLSPEC_IMPORT` 语法错误，先查包含顺序而不是怀疑 SDK 损坏。

## BUG-061 `--syntax=masm` 32/64-bit `call <reg>` / `jmp <reg>` misreported as `AS012 undefined symbol`

- **Date**: 2026-12-23
- **Category**: Product bug (parser operand classification; high severity — blocks `matum` function-pointer tests on `--syntax=masm -f win64`).
- **Symptom**: Under `tatum --syntax=masm -f win64` (and `-f win32`), `call rax` / `jmp rax` (and all 32/64-bit GPRs including `r8`–`r15` and `eax`–`edi`) fail with `AS012: undefined symbol 'rax'`, while `call qword ptr [rax]` succeeds.
- **Trigger**: Any indirect register `call` or `jmp` using a 32-bit or 64-bit GPR under `--syntax=masm`.
- **Root Cause**: `masm` inherits the `asm86` operand-parsing path via `a->asm86 = asm86 || masm` (`src/lang_asm.c:892, 1136`). In `src/lang_asm_parse.c:791`, `parse_operand()` short-circuits before `reg_lookup()` when `a->asm86 && a->asm86_branch && !asm86_indirect_jump_reg(v[i].text)` (originally added for 16-bit IBM PC 5150 BIOS so labels like `K1` would not collide with AVX-512 `k0`–`k7`). `asm86_indirect_jump_reg()` (`src/lang_asm_symbol.c:534`) hardcoded only the eight 16-bit GPRs (`ax..di`), forcing all 32/64-bit GPRs into `asm_parse_expr()` → `OP_IMM` → `AS012`.
- **Impact**: Blocks all 6 function-pointer tests in `matum` (`mov rax, qword ptr [rbp - N]` + `call rax`) and any 32/64-bit MASM indirect register call/jump.
- **Fix**: **Fixed (TC-413, 2026-12-23)** — changed `asm86_indirect_jump_reg(int bits, const char *name)` (`src/lang_asm_symbol.c`, `src/lang_asm_internal.h`, `src/lang_asm_parse.c`) to query `reg_lookup()` (`RegDef`) filtered by `!r->sreg` and `bits` (16-bit: `width==2 && code<8`; 32-bit: `(width==2||4) && code<8`; 64-bit: `width==2||4||8`), and required single-token operand (`i + 1 == n`), preserving 16-bit BIOS label behavior (`K1`–`K7` stay labels).
- **Verification**: TDD Red (`test_masm_indirect_branch_reg_win64_and_win32` failed 1/1 with `AS012`) → Green (1/1 OK, verified `FF D0`, `41 FF D3`, `FF 10`, `FF E0`, `41 FF E7`, 32-bit `FF D0`/`FF E7`, `jmp K1`, negative `call eax` in 64-bit not `AS012`); full Debug & Release `ctest` 324/324 each; `format.py --check` OK.
- **Lesson**: Never duplicate register sets as hardcoded string lists outside `REGS[]` / `reg_lookup()`, and when a 32/64-bit dialect (`masm`) inherits a 16-bit flag (`a->asm86`), audit every `a->asm86` branch for implicit 16-bit assumptions.

## BUG-062 `--syntax=masm` 32/64-bit unary `NOT` (`~`) silently truncates `0..255` constants to 8 bits

- **Date**: 2026-12-23
- **Category**: Product bug (expression evaluator; silent miscompilation in 32/64-bit MASM).
- **Symptom**: Under `--syntax=masm` in 32-bit or 64-bit mode, `and rax, NOT 7` evaluates `NOT 7` as `+248` (`0x000000F8`) instead of `-8` (`0xFFFFFFFFFFFFFFF8`), encoding `48 25 F8 00 00 00` (zeroing bits 8..63 of `rax`) instead of `48 83 E0 F8`.
- **Trigger**: Any unary `NOT <const>` with `0 <= const <= 255` under `--syntax=masm` in `bits 32` or `bits 64`.
- **Root Cause**: `src/lang_asm_eval.c:831` gated the 1982 IBM 5150 BIOS 8-bit mask rule (`(~v) & 0xFF`, ADR-0162 D2) on `a->asm86` without checking `a->bits == 16`. Because `masm` sets `a->asm86 = asm86 || masm`, the 8-bit truncation leaked into 32-bit and 64-bit MASM.
- **Impact**: Silent miscompilation of standard alignment/bitmask idioms such as `and rax, NOT 7` or `and eax, NOT 3`.
- **Fix**: **Fixed (TC-414, 2026-12-23)** — restricted `src/lang_asm_eval.c:831` 8-bit `NOT` rule to `a->asm86 && a->bits == 16`.
- **Verification**: TDD Red (`test_masm_not_unary_32_64_no_8bit_truncation` failed 1/1: emitted `48 25 F8 00 00 00`) → Green (1/1 OK: 64-bit `48 83 E0 F8`, 32-bit `83 E0 FC`, 16-bit `24 7F`); full Debug & Release `ctest` 324/324 each.
- **Lesson**: Every `a->asm86` quirk introduced for 16-bit BIOS compatibility must also check `a->bits == 16` unless it genuinely applies to 32/64-bit MASM.

## BUG-063 `--syntax=masm` 64-bit `PROC`/`LOCAL`/`USES` falls back to 16-bit `bp` and emits 32-bit prologue/epilogue

- **Date**: 2026-12-23
- **Category**: Product bug (MASM procedure frame & operand base register in 64-bit mode).
- **Symptom**: Under `--syntax=masm -f win64`, referencing a `PROC` `LOCAL` variable fails or uses 16-bit `bp` (`src/lang_asm_parse.c:938`), `masm_ensure_prologue()` / `masm_proc_ret()` omit the `0x48` REX.W prefix (`mov ebp, esp` / `sub esp, N` / `mov esp, ebp`, truncating `rsp` to 32 bits and truncating `sub` > 127 to 16-bit immediate), `align_to_slot()` uses 2-byte slots, and `USES` silently drops `r8`–`r15`.
- **Trigger**: Any 64-bit MASM `PROC` using `LOCAL`, parameters, or `USES`.
- **Root Cause**: 2-way `a->bits == 32 ? ... : ...` ternaries in `src/lang_asm_parse.c:938` and `src/lang_asm_masm_proc.c` (`align_to_slot`, `masm_proc_stmt`, `masm_ensure_prologue`, `masm_proc_ret`) fell into the 16-bit branch when `a->bits == 64`, and `USES` checked `r->code < 8`.
- **Impact**: Any 64-bit MASM `PROC` with `LOCAL`/`USES` either fails to assemble or emits broken 32-bit stack-pointer instructions.
- **Fix**: **Fixed (TC-414, 2026-12-23)** — updated `src/lang_asm_parse.c:940` (`rbp`/`ebp`/`bp`) and `src/lang_asm_masm_proc.c` (`align_to_slot`, `masm_proc_stmt`, `masm_ensure_prologue`, `masm_proc_ret`) to emit 8-byte slots, `0x48` REX.W prologue/epilogue (`55 48 89 E5`, `48 83/81 EC`, `48 89 EC 5D`), and `0x41` REX.B for `r8`–`r15` in `USES`.
- **Verification**: TDD Red (`test_masm_proc_local_uses_win64` failed 1/1: emitted `55 89 E5 83 EC 08 53 67 48 8B 46 F8 5B 89 EC 5D C3`) → Green (1/1 OK: exact `55 48 89 E5 48 83 EC 08 53 41 54 48 8B 45 F8 41 5C 5B 48 89 EC 5D C3` and large 256-byte `48 81 EC 00 01 00 00`); full Debug & Release `ctest` 324/324 each.
- **Lesson**: Never write 2-way `bits == 32 ? X32 : X16` ternaries in code reachable from 64-bit mode; always branch explicitly on `64`, `32`, and `16`.

## BUG-064 32/64-bit `MOV r/m8, r8` and `C6` memory stores write operand-width bytes instead of one byte

- **Date**: 2026-12-24
- **Category**: Product bug (execution engine, wide path; silent memory corruption in `tatum-dbg` execution).
- **Symptom**: In 32/64-bit execution, an 8-bit store to memory (`mov byte [mem], r8` = `88`/`8A` with `to_rm`, and `mov byte [mem], imm8` = `C6`) writes the operand width (`4` bytes, or `2` with `0x66`, or `8` with `REX.W`) instead of one byte, zeroing the following bytes.
- **Trigger**: Any 8-bit MOV/C6 store to a memory operand executed in 32-bit or 64-bit mode.
- **Root Cause**: `src/exec.c` (pre-TC-418) `exec_step_wide` passed `m.width` as the width argument to `wrm_put()` for the `88..8B` and `C6/C7` cases, while `wrm_put`'s memory branch did `wmem_put(c, m->addr, w, v)` regardless of `width8`; the 16-bit path's `rm_write` handled the byte case correctly.
- **Impact**: Memory writes past the target byte clobbered adjacent bytes; found by the TC-418 differential test (old wide path vs unified core).
- **Fix**: **Fixed (TC-418, 2026-12-24)** — the unified core uses one `rm_put(..., w, ...)` call with the effective operand width (`w = 1` for 8-bit ops), so every mode writes exactly the operand width.
- **Verification**: TDD/differential Red (3 mismatches in the first 100,000 random 16/32/64 instruction streams, all in the byte-store neighbor bytes) → Green (unit `exec_8bit_store_writes_one_byte`; 500,000 differential iterations / 1.2M steps, 0 mismatches against the old code with this one call site corrected); full Debug & Release `ctest` 326/326.
- **Lesson**: A "width" parameter that means operand size at one layer and register-class size at another must be resolved at the store helper boundary; passing the mode width into a byte store silently widens it.


## BUG-065 Divergent COFF 8-byte Name decoders across `link_coff`, `nm_coff`, and `ar_coff`

- **Date**: 2026-12-27T14:05:00+08:00
- **Category**: Product bug (object-format decoding; unbounded string-table read in `tatum-link` and missing `/N` resolution in `tatum-ar`).
- **Symptom**: (1) `link_coff.c:coff_name` accepted a COFF string-table entry whose terminating NUL lay past the declared `strsize`, reading out of bounds via `str_dup`; (2) `ar_coff.c` only checked `rd32(sym) != 0` and indexed legacy `/N` long symbol names literally as `"/N"` instead of resolving them from the string table, diverging from `link_coff.c` and `nm_coff.c`.
- **Trigger**: Any COFF object with an unterminated string-table entry within `strsize` (in `tatum-link`) or a `/decimal` long symbol name (in `tatum-ar`).
- **Root Cause**: Three independent hand-written decoders of the COFF 8-byte `Name` union (`src/link/link_coff.c:58`, `src/nm/nm_coff.c:17`, `src/ar/ar_coff.c:55`) drifted in boundary checks and `/N` support.
- **Fix**: **Fixed (TC-435, 2026-12-27)** — consolidated COFF 8-byte `Name` decoding into a single bounded leaf helper `objfmt_coff_name()` in `src/objfmt/objfmt.{h,c}` (checking `strtab != NULL`, `4 <= off < str_size`, and `memchr(strtab + off, 0, str_size - off) != NULL`, plus overflow-safe `/decimal` parsing with short-name fallback for non-numeric `/foo`). `link_coff.c`, `nm_coff.c`, and `ar_coff.c` now all delegate to `objfmt_coff_name()`.
- **Verification**: TDD Red (`test_link_coff` 3/46 failed on `test_bounded_string_table_name`; `test_ar_lib` 1/169 failed on `test_coff_slash_long_symbol_scan`, got `"/4"` want `"long_archive_fn"`) → Green (`test_link_coff`, `test_ar_lib`, `nm_e2e` all pass, plus direct `objfmt_coff_name` boundary checks); full Debug/Release `ctest`.
- **Lesson**: Shared binary format field decoders (not just endian primitives) belong in `src/objfmt/` so writers and all readers (`link`, `ar`, `nm`) enforce identical bounds and encoding rules.

## BUG-066 Repository Python scripts crash under Python 3.9 (`write_text(newline=)`)

- **Date**: 2026-12-27
- **Category**: Developer tooling / test-platform bug (`Path.write_text(newline=)` is Python 3.10+).
- **Symptom**: On macOS 11.7.11 where CMake pins Python 3.9.8 (`/usr/local/bin/python3.9`), CTest cases `insn_tables_gen`, `masm_pp_e2e`, `unit_python` and `unit_disasm` fail with `TypeError: write_text() got an unexpected keyword argument 'newline'`.
- **Trigger**: Running any repository Python generator/gate/test that writes LF-only text via `Path.write_text(..., newline="\n")` under Python 3.9.
- **Root Cause**: `Path.write_text` gained the `newline` parameter only in Python 3.10; the documented minimum is 3.9 (`docs/operations.md` §1.3).
- **Fix**: **Fixed (TC-449, 2026-12-27)** — replaced all 61 call sites in 22 scripts with `Path.write_bytes((text).encode("utf-8"))` (identical LF-only UTF-8 bytes on every platform).
- **Verification**: `python3.9 -m py_compile` on all changed scripts; Debug `ctest -R "insn_tables_gen|masm_pp_e2e|unit_python|unit_disasm"` 4/4 pass; full Debug/Release `ctest` green with Python 3.9.8.
- **Lesson**: Newer `pathlib` keyword arguments are a compatibility hazard for the documented minimum Python; write bytes explicitly when LF-only output matters.

## BUG-067 `LC_SEGMENT[_64].fileoff` unaligned made `filesize > vmsize` in Mach-O objects

- **Date**: 2026-12-27
- **Category**: Product bug (object writer; malformed Mach-O rejected by macOS tools).
- **Symptom**: `tatum -f macho64` (and `macho32`) emits objects with `filesize > vmsize` whenever `hdr_len + sizeofcmds` is not a multiple of the maximum section alignment; even minimal `nop` yields `vmsize = 1`, `filesize = 9`. macOS `otool` and `ld -r` reject them (`filesize field in LC_SEGMENT_64 greater than vmsize field`).
- **Trigger**: Every `-f macho64`/`-f macho32` output whose header plus load commands is not aligned to the largest section alignment.
- **Root Cause**: `macho_write()` used `fileoff = hdr_len + sizeofcmds` while section layouts were aligned up from `hdr_len + sizeofcmds`, pushing the leading gap into `filesize` but not into `vmsize`.
- **Fix**: **Fixed (TC-451 / ADR-0271, 2026-12-27)** — align the segment `fileoff`/`foff` start to `max_align`; `filesize = foff - seg_fileoff`; `vmsize = addr` unchanged.
- **Verification**: TDD red (11 failed checks in `test_lang_obj`) → green (725 checks); `otool -tv`/`otool -l`/`ld -arch x86_64 -r`/`ld -arch i386 -r` accept outputs; `clang` links and runs a `macho64` hello object.
- **Lesson**: Segment `fileoff` must itself honour the segment's internal alignment; otherwise the virtual-to-file mapping (`sec_addr == sec_off - fileoff`) breaks even when every section is aligned.

## BUG-068 Static `MH_EXECUTE` images rejected by macOS dyld (missing symbol/bind commands)

- **Date**: 2026-12-27
- **Category**: Product bug (Mach-O executable writer; runtime abort on macOS).
- **Symptom**: `tatum-link` static `MH_EXECUTE` output aborts under macOS 11.7.11 dyld (exit -6) with `dyld: malformed mach-o image: missing LC_SYMTAB, LC_DYLD_INFO, or LC_DYLD_CHAINED_FIXUPS`; iteratively `missing LC_DYSYMTAB`, `otool` requiring `LC_SYMTAB`, and `dyld: libdyld.dylib support not present for LC_MAIN` after `LC_MAIN` was accepted.
- **Trigger**: Linking any Mach-O 64 static image without `-l` on macOS.
- **Root Cause**: `link_macho_out.c` emitted `LC_DYLD_INFO_ONLY` only when `n_imports > 0`, and wrote neither `LC_DYSYMTAB`/`LC_SYMTAB` nor any dylib dependency that provides libdyld for `LC_MAIN`.
- **Fix**: **Fixed (TC-452 / ADR-0272, 2026-12-27)** — unconditional all-zero 48-byte `LC_DYLD_INFO_ONLY`, 80-byte `LC_DYSYMTAB` and 24-byte `LC_SYMTAB`; static images also emit `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib` while staying import-free.
- **Verification**: Red (`macho64_e2e`: static exited -6, want 42) → green (static structure ok + exit 42); `macho64_struct` green.
- **Lesson**: macOS dyld's load-command validation is layered; fix each reported gap at the contract level (ADR-0272) rather than suppressing the runtime check.

## BUG-069 `-l system` dynamic link fails on macOS 11+ because libSystem is not on disk

- **Date**: 2026-12-27
- **Category**: Product bug (Mach-O dynamic library lookup; system cache-only libraries).
- **Symptom**: On macOS 11.7.11, `tatum-link -l system` reports `/usr/lib/libSystem.B.dylib: error[LK019]: cannot open dynamic library`; `/usr/lib/libSystem.B.dylib` does not exist as a file (only in the dyld shared cache), blocking the dynamic half of `macho64_e2e`.
- **Trigger**: Any Mach-O dynamic link with `-l system`/`System`/`libSystem` on macOS 11 or later.
- **Root Cause**: `resolve_macho_lib()` and `link_macho_lib_load_mem()` assumed a readable `.dylib` file on disk and had no TAPI text-stub path.
- **Fix**: **Fixed (TC-453 / ADR-0273, 2026-12-27)** — `resolve_macho_lib()` keeps the disk dylib first and otherwise probes `libSystem.B.tbd` (`$SDKROOT`, CommandLineTools/Xcode SDKs, `-L` directories); `link_macho_lib_load_mem()` parses the bounded `--- !tapi-tbd` subset (`install-name`, `symbols`/`weak-symbols`, `data`/`thread-local`, `$ld$` skip, `LK019` on empty/invalid).
- **Verification**: Red (`test_link_macho_dyn` 18 of 62 checks failed; `macho64_e2e` LK019) → green (`test_link_macho_dyn` 62 checks passed; `macho64_e2e` static and dynamic structure ok + exit 42); `docs/diagnostics.md` coverage 1705/1705.
- **Lesson**: On modern macOS, system-library export information lives in SDK `.tbd` stubs; reading the text stub keeps export validation (`LK017`/`LK020`) intact instead of bypassing it.

## BUG-070 `check_nobits_write` 越界读 `a->secs[-1]`（尚未进入任何段时）

- **日期**：2026-12-28T01:10:31+08:00
- **类别**：产品缺陷（汇编器第二趟；内存越界读）
- **现象**：ASan 报 `heap-buffer-overflow`：`src/lang_asm_data.c:317` 读 4 字节，地址落在段数组**起点之前 96 字节**（`a->secs[-1].type`，`sizeof(Section) = 144`、`offsetof(Section, type) = 48`）。用 GCC 15.2 `-fsanitize=address` 复现：`test_lang_asm_reloc` 在 `asm_ok("bits 64\no64\n")` 处中止。
- **触发条件**：第二趟（`a->pass == 2`）里出现「尚未进入任何段」（`a->cur == -1`）却要发字节的语句——即独立成句的 `o64` 前缀（ADR-0249 D1），且它出现在任何 `section` 之前。
- **根因**：`check_nobits_write()` 直接用 `a->secs[a->cur].type` 判断当前段是否 nobits，没有先判 `a->cur >= 0`。`Asm.cur` 的约定是 `-1` 表示尚未进入任何段（`src/lang_asm_internal.h`），而 `src/lang_asm.c:349` 的独立 `o64` 路径在调用 `sec_current()`（会惰性建出默认 `.text`）**之前**就调 `check_nobits_write()`，于是读到 `a->secs[-1]`。其余五个调用点都在 `sec_current()` 之后，`a->cur >= 0` 恒成立。
- **修复**：**已修复（TC-460，2026-12-28）** —— `check_nobits_write()` 的条件加 `a->cur >= 0 &&` 短路守卫（`src/lang_asm_data.c`）。`a->cur < 0` 表示尚未进入任何段，也就不存在 nobits 段，语义不变；其余五个调用点在 `sec_current()` 之后，`a->cur >= 0` 恒成立，不受影响。
- **验证**：远端 Ubuntu 26.04.1 / GCC 15.2.0 的 ASan 树（`-fsanitize=address -DTATUM_STATIC_LINK=OFF`）：修复前 `test_lang_asm_reloc` 在 `check_nobits_write` 处中止，修复后 **13815 项检查全过、0 条 ASan 报告**；同一 ASan 树的 `-R "^test_"` 范围 **37/37**、全量 **329/329**；Windows Debug/Release 各 **329/329**。牙齿：`tests/unit/test_lang_obj.c` 的 D10 负例（`section .bss` 后 `db 1` / `nop`）仍然报 `AS126`，守卫没有把检查关掉。
- **教训**：`Asm.cur` 的 `-1` 哨兵值必须在下标前判掉；凡是「当前段」语义的访问都要先过 `sec_current()` 或显式判 `>= 0`。第一趟不读 `a->secs`（`&&` 短路），所以这个越界只在第二趟暴露——单趟测试容易漏。

## BUG-071 `%undefalias` 把宏名指针交给 `ms_remove`，释放后继续比较（use-after-free）

- **日期**：2026-12-28T01:10:31+08:00
- **类别**：产品缺陷（预处理器宏存储；use-after-free）
- **现象**：ASan 报 `heap-use-after-free`：`src/macro.c:272` 的 `strcmp` 读了已被释放的 3 字节缓冲区。释放点同为 `remove_key()` 内的 `macro_free()`（`src/macro.c:278`），调用链 `%undefalias` → `handle_undefalias`（`src/preproc_directive.c:375`）→ `ms_remove` → `remove_key`。
- **触发条件**：对某个**别名宏**执行 `%undefalias NAME`，且该名字在同一个存储桶里还有别的定义（重载）或后续要继续扫桶。
- **根因**：`handle_undefalias()` 传的是 `m->name`——这个缓冲区归被删除的宏所有。`remove_key()` 在循环里 `macro_free(dead->m)` 释放了 `dead->m->name`，随后循环继续用 `key` 做 `strcmp((*link)->m->name, key)`；当 `key` 正好指向刚释放的那份名字时，就是读已释放内存。`ms_remove()` 的其它调用点传的都是外部缓冲（token 文本或 `str_trim_dup` 的副本），只有这一处把存储自己拥有的指针传了进去。
- **修复**：**已修复（TC-460，2026-12-28）** —— `remove_key()` 内部对键取一份私有副本（`str_dup`）再比较（`src/macro.c`），存储不再持有会被自己释放的指针；`handle_undefalias()` 保持原样（把 `m->name` 交给 `ms_remove()` 是合法用法，存储自己必须扛得住）。
- **验证**：同一 ASan 树：修复前 `test_directives` 在 `strcmp` 处 use-after-free 中止，修复后 **1567 项检查全过、0 条 ASan 报告**；ASan 树全量 **329/329**；Windows Debug/Release 各 **329/329**。牙齿：`tests/unit/test_directives.c` 的 `%undefalias` 用例（别名被删、普通宏保留）仍然成立，删除语义未变。
- **教训**：把「存储自己拥有的指针」交回给「会释放它的 API」是典型的别名缺陷；删除类 API 必须在入口就切断指针别名，而不是指望调用方守规矩。

## BUG-072 `test_link_bin` 用 24 字节栈缓冲声明 25 字节长度（测试侧越界读）

- **日期**：2026-12-28T01:10:31+08:00
- **类别**：测试缺陷（单测夹具；栈越界读）
- **现象**：ASan 报 `stack-buffer-overflow`：`src/link/link_image.c:167` 的 `memcpy` 从 24 字节的栈数组 `rec0` 读了 25 字节。调用点是 `tests/unit/test_link_bin.c:525`。
- **触发条件**：运行 `test_link_bin` 的 `test_bin_tatum_metadata` 用例。
- **根因**：该用例故意喂一个「记录长度不是 24 的倍数」的畸形 `.tatum.symtab` 块来触发 `LK008`，写法是 `add_sec(&bad, ".tatum.symtab", 2, 8, false, rec0, 25)`——`len` 写成 25，缓冲区 `rec0` 仍是 `uint8_t rec0[24]`。`link_section_append()` 按约定照抄 `len` 字节，长度校验 `LK008` 发生在之后的 `link_bin_layout()`，所以拷贝先越界。
- **修复**：**已修复（TC-460，2026-12-28）** —— 畸形长度用例改用独立的 25 字节缓冲（`badlen`），畸形点仍是长度值本身（25 不是 24 的倍数）（`tests/unit/test_link_bin.c`）；产品侧 `link_section_append()` 照抄调用方声明的字节数是 API 约定，不改。
- **验证**：同一 ASan 树：修复前 `test_link_bin` 栈越界读中止，修复后 **138 项检查全过、0 条 ASan 报告**；ASan 树全量 **329/329**；Windows Debug/Release 各 **329/329**。牙齿：该用例仍断言 `LK008`，畸形长度的门禁没有被削弱。
- **教训**：故意喂畸形长度时，「畸形」必须落在**值**上而不是落在**缓冲大小**上；否则测的是自己的夹具，不是被测代码。

## BUG-073 COFF `LARGEST` 选择跨输入时保留两份副本（较旧副本未丢弃，二次发射）

- **日期**：2026-12-28T21:40:00+08:00
- **类别**：产品缺陷（`tatum-link` COFF COMDAT 读取；选择规则 6 语义偏差）
- **现象**：两个 `-f win64` 对象各声明 `section .text(exec, comdat=largest, leader=f)`，先 2 字节（`AA C3`）后 3 字节（`BB 90 C3`），`tatum-link -o out.exe -e f a.obj b.obj` 退出码 0、不报错，但输出 `.text` 的 VirtualSize 为 19：先按 16 字节对齐放第一份 2 字节，再放第二份 3 字节——两份副本都在镜像里；leader `f` 被重定向到较新副本。
- **触发条件**：同一 COMDAT key（leader 符号名）在**不同输入对象**里出现，且选择号为 `largest`(6)、后出现的副本严格更大。
- **根因**：`src/link/link_coff.c` 的 COMDAT 处理在 `sel == 6 && cs[i].size > rec->size` 时只更新 `LinkComdat` 记录并把 `comdat_replace[i]` 置位、`continue`，**没有把较早副本标记为 `dropped`**；而每个输入对象在解析后立刻走 `link_section_append` 布局（`src/link/link_coff.c` 的 section 循环），较早输入的节已经写进 `LinkImage`，此后无法撤回。即「保留较大者」在即时布局架构下只做到了「leader 指向较大者」，字节层面仍是二次发射。
- **修复**：**已修复（2026-12-28，TC-468，L1）** —— `src/link/link_coff.c` 拆成解析队列与合并两阶段：`link_coff_load_mem()` 只解析并把输入节点挂到 `img->pending_coff`（拥有节字节、符号表与重定位副本），`link_coff_flush()` 先跨全部待合并输入跑 COMDAT 选择（`LARGEST` 胜出时把较早副本的待合并节标记为 `dropped`），再按输入顺序走原合并路径；`link_main.c` 的三个输入循环与 `link_lib.c` 的归档成员加载后调用 flush。**边界（仍保留）**：归档（`.lib`）成员逐成员 flush，跨归档成员的 `LARGEST` 仍只做 leader 重定向（旧副本已合并、无法撤回），`rec->winner == NULL` 时走 `replace_leader` 分支保持原行为。
- **验证**：`tests/unit/test_link_coff.c` 新增 `test_comdat_largest_deferred`（2/3 字节、等长、先大后小、单副本字节与符号偏移）；`tests/link/coff_comdat_e2e.py` 的 `largest` 用例改为严格字节断言（`BB 90 C3`、两次链接逐字节一致）并增加大节 + 后续 `.data` 的 VMA 前移检查（`.data` RVA `0x2000`）；全量 Debug/Release CTest 334/334。选择 1/2/3/4/5 的端到端断言仍为严格字节/退出码判据。
- **教训**：「即时布局 + 后到者裁决」的组合会让任何「保留较大/替换较早」规则只能做到符号重定向；写选择规则测试时要区分「符号指向正确」与「字节只发射一次」。
- **跟踪卡**：`.ai/task-cards/TC-468-link-comdat-largest-deferred-layout.md`（`Done`，2026-12-28，L1）——把 COFF 输入的节合并延迟到全部直接输入解析完之后，跨输入统一裁决 `largest` 再合并，使直接输入的产物只留较大的一份；归档（`.lib`）成员因解析循环需要立即登记符号，仍保留今日行为，作为卡内明确记录的边界。

## BUG-074 Mach-O `__LINKEDIT.vmaddr` overlapped `__DATA` when `__bss` zerofill was present

- **Date**: 2026-12-28
- **Category**: Product bug (Mach-O executable layout; malformed image rejected by macOS kernel).
- **Symptom**: `tatum -f macho64` + `tatum-link -e _start` on any input with a non-empty `.bss` produced an image whose `__LINKEDIT.vmaddr` equalled `__DATA.vmaddr` (`otool -l`: `__DATA vmaddr 0x100001000 vmsize 0x1000 fileoff 4096 filesize 0`, `__LINKEDIT vmaddr 0x100001000 fileoff 4096 filesize 320`); running it gave `SIGKILL` (exit 137) even for a 100-byte `.bss`. Moved to `.data`, the image exited 0.
- **Trigger**: Any Mach-O link whose `__DATA` has zerofill bytes so that `data_vmsize > data_filesize` (`__bss`-only, or `__data` plus `__bss` crossing a page).
- **Root Cause**: `link_macho_out.c` kept a single `L.linkedit_off` (`data_off + data_filesize`) and passed it to the `__LINKEDIT` segment command as both `fileoff` and `vmaddr`; with zerofill the virtual range of `__DATA` extends past its file range, so `__LINKEDIT`'s virtual address fell inside `__DATA.vmsize`.
- **Fix**: **Fixed (TC-469, 2026-12-28)** — `MachLayout.linkedit_vm_off = has_data ? data_off + data_vmsize : text_vmsize` drives the `__LINKEDIT` `vmaddr`; `linkedit_off` stays the file offset (`bind_off`, `sig_off`, `link_filesize`, file fill); overflow guard covers the new field. 64-bit and 32-bit share the path.
- **Verification**: Unit red (2 of 132 checks: `link.vmaddr >= data.vmaddr + data.vmsize` in the `__data`+5000 B `__bss` and `__bss`-only cases) → green 132/132; `macho64_e2e` red (`__LINKEDIT vmaddr overlaps __DATA`) → green with both new `__bss` fixtures exiting 42 on macOS 11.7.11; the matum `b100.s` probe now shows `__LINKEDIT vmaddr 0x100002000 fileoff 4096` and exits 42.
- **Lesson**: A Mach-O segment has two independent progressions across a zerofill section — virtual (`vmsize`) and file (`filesize`); a single offset variable that feeds both fields is only correct while no `__bss` exists.

## BUG-075 Mach-O PC32 addend not written back to section bytes (`[rel sym]` + trailing immediate tail bytes)

- **Date**: 2026-12-28
- **Category**: Product bug (Mach-O object writer; implicit addend for PC-relative relocations).
- **Symptom**: `add dword [rel value], 1` / `mov dword [rel value], 7` / `add dword [rel value], 100000` assembled with `-f macho64` and linked by `tatum-link` wrote to `value + tail` (1 or 4 bytes past) instead of `value`; `mov ebx, dword [rel value]` (no trailing immediate) was correct. matum TC-0189 / MAC-09 `tests/asm/inline_asm` produced `1234 / 1490` instead of `1234 / 1235`.
- **Trigger**: Any RIP-relative memory operand with trailing immediate bytes (`tail > 0`) in a Mach-O object (macho64 or macho32).
- **Root Cause**: `src/lang_asm_mem_encode.c` `resolve_rip_fixes()` computes `addend = field - 4 - tail`, but `src/lang_obj_macho.c` emitted only `r_address`/`r_info` without writing `rel->addend` into section bytes. `src/link/link_macho.c` reads the field and subtracts 4 for pcrel relocations, recovering `field - 4` (tail = 0). Same root cause as `BUG-054` (COFF64 `REL32_1..5`, fixed by `TC-368` / `5db76ad9`), left over in the Mach-O writer.
- **Fix**: **Fixed (TC-472, 2026-12-28)** — `src/lang_obj_macho.c` `macho_write()` builds a per-section copy of section bytes and patches 4-byte PC-relative `SIGNED`/`BRANCH` fields to `rel->addend + 4 = field - tail` before emitting section data (`tail == 0` leaves bytes unchanged). Out-of-range or out-of-bounds fields report `OB002`. `docs/design-object-files.md` §8.3/§9.1 updated.
- **Verification**: Red `test_lang_obj` 3/936 checks failed (field `0` vs `-1`/`-4`/`-4`) and `macho64_e2e` failed (`PC32 field 0, want -1`); green `test_lang_obj` 936/936, `macho64_e2e` with 4 new fixtures (object field bytes `-1`/`-4`/`-4`/`0`; macOS exit codes 211/114/7/210 = `(1235, 101234, 7, 1234) & 0xFF`), full Debug/Release CTest.
- **Lesson**: For object formats with implicit addends, every writer path must be checked against the linker's addend decoding rule; fixing one writer (`BUG-054` COFF64) does not close sibling writers (Mach-O 64/32).
- **Tracking card**: `.ai/task-cards/TC-472-macho-pc32-addend-tail.md` (`Confirmed`, 2026-12-28, L0); inbox `.ai/inbox/MATUM-TC0189-tatum-macho-pc32-addend-tail.md`.

## BUG-076 `check_insn_tables.py` fails in temp dir because `env_config.py` is not copied (`insn_tables_gen`)

- **Date**: 2026-12-28
- **Category**: Test/tooling regression (introduced by `TC-471` / `88fa4546`).
- **Symptom**: CTest `insn_tables_gen` fails with `ModuleNotFoundError: No module named 'env_config'` when `check_insn_tables.py` runs `gen_insn_tables.py` / `gen_cpu_tables.py` inside a temporary `tools/` copy.
- **Status**: `Closed` (verified 2026-12-28, SESSION-20261228-21). Not reproducible on the clean `master` tree (`55690a58`): CTest `insn_tables_gen` passes (`python tools/verify.py --only "insn_tables_gen|unit_python"`, Debug, VS2026/14.52). The TC-473 baseline ran on a tree with uncommitted `tools/` changes, so the temporary `tools/` copy could lag `env_config.py`; no product or script change is needed. Note: upstream `e96740f0` is the BUG-075 Mach-O fix and is unrelated to this failure mode.

## BUG-077 `test_pass_cli_replace_existing` fails on Windows with `IO004` (`unit_python`)

- **Date**: 2026-12-28
- **Category**: Test/platform issue (`tests/unit_tests/__init__.py`).
- **Symptom**: CTest `unit_python` fails in `TestGolden.test_pass_cli_replace_existing` with `tatum: error[IO004]: cannot write output file 'tests/golden/_temp_preexist_*.out'` (exit code 1).
- **Status**: `Closed` (verified 2026-12-28, SESSION-20261228-21). Matches the transient parallel-CTest `IO004` already characterized in `.ai/handoff-practices.md` (re-run the case solo before suspecting product code; solo re-run passed). The clean-tree TC-475 T3 run passed full Debug/Release 337/337 including this case, and the targeted `unit_python` run on `55690a58` Debug passes. No product-code defect; no code change.

## BUG-078 `bits 16` legacy-SSE rows emit the wrong `66` operand-size prefix (`rdrand`/`rdseed`/`movbe`, ...)

- **Date**: 2026-12-29
- **Category**: Product bug (assembler; legacy-SSE prefix emission in `emit_legacy_modrm`).
- **Symptom**: in `bits 16`, `rdrand ax` assembles to `66 0f c7 f0` while NASM 3.02 emits `0f c7 f0`, and `rdrand eax` assembles to `0f c7 f0` while NASM emits `66 0f c7 f0` (same inversion for `rdseed`; `movbe ax, [bx]` → tatum `66 0f 38 f0 07` vs NASM `0f 38 f0 07`; `movbe eax, [ebx]` → tatum `67 0f 38 f0 03` vs NASM `67 66 0f 38 f0 03`). `bits 32` and `bits 64` agree with NASM for all of these.
- **Trigger**: any legacy-SSE row (`SSE.66`/`SSE.NP`/...) assembled in `bits 16` where the `66` byte selects operand size instead of being a mandatory SSE prefix.
- **Root Cause**: `emit_legacy_modrm()` (`src/lang_asm_encode_legacy.c:646-654`) writes the forced `pp` prefix byte unconditionally; `tools/insns.dat:1715-1720` models `rdrand`/`rdseed` `r16` as `SSE.66` and `r32` as `SSE.NP`, so in 16-bit mode the operand-size prefix is inverted instead of being decided by `want_size_prefix()`.
- **Status**: `Fixed` (2026-12-29, `TC-485`) — added `O16`/`O32` flags to `ENC_LEGACY_RE` in
  `tools/gen_insn_tables.py` (reusing existing `InsnForm.op16`/`op32`), converted 147 paired
  `r16`/`r32` rows in `tools/insns.dat` (`rdrand`/`rdseed`/`movbe`/`popcnt`/`lzcnt`/`tzcnt`/
  `crc32`/`movrs`/`hint_nop0..63`), emitted mode-aware `0x66` before mandatory `pp` in
  `emit_legacy_modrm()`, and updated `pp_matches()` in `src/lang_disasm_render.c`. Verified with
  18/18 NASM 3.02 byte-exact `tc485-*` matrix cases and `test_lang_disasm`.
- **Lesson**: when verifying new instruction fixtures in `bits 16`, compare tatum bytes with NASM 3.02; do not assume `SSE.66`/`SSE.NP` rows are mode-aware.

## BUG-079 `exec.c` `decode_modrm()` misses `disp32` for SIB `mod=0, base=5` (e.g. `C6 04 25`)

- **Date**: 2026-12-29
- **Category**: Product bug (executor; ModRM/SIB displacement decoding in `src/exec.c`).
- **Symptom**: In 32-bit flat mode, `mov byte [0xB8000], 0x41` (`C6 04 25 00 80 0B 00 41`) returns `EXEC_OK` while advancing `ip` by only 4 bytes instead of 8, leaves memory at `0xB8000` untouched, reads the first displacement byte as `imm8`, and silently writes `0x00` to `0x00000000`.
- **Trigger**: Any 32-bit or 64-bit instruction with a SIB memory operand using `mod == 0 && (sib & 7) == 5` (`[disp32]` or `[disp32 + index*scale]`).
- **Root Cause**: `decode_modrm()` (`src/exec.c:949-968`) sets `base = 16` (no base register) for `mod == 0 && (sib & 7) == 5`, then initializes `dbytes = 0` afterward without setting `dbytes = 4` for the SIB `mod=0, base=5` case.
- **Status**: `Fixed` (2026-12-29, `TC-487`) — moved `int dbytes = 0;` before `if (rm_low == 4)` in `decode_modrm()` (`src/exec.c`) and set `dbytes = 4;` inside `if (mod == 0 && (sib & 7) == 5)`. Verified with 32-bit flat `mov byte [0xB8000], 0x41` and `mov eax, [esi*4 + 0x2000]`, 64-bit `lea` with positive/negative `disp32` and `[r8*4 - 0x20]`, and `tatum_embed_cpu_step()` write-callback regression test.
- **Lesson**: When decoding SIB `base == 5`, always couple `base = 16` (no base) with `dbytes = 4` per Intel SDM Vol. 2A Table 2-3.

## BUG-080 `exec.c` missing `MOV` `moffs` opcodes `A0`–`A3` (returns `EXEC_ERR_UNSUPPORTED` / code 1)

- **Date**: 2026-12-31
- **Category**: Product bug (executor; missing primary opcode arms in `src/exec.c`).
- **Symptom**: In 8086 real mode, `mov al, [0x1081]` (`A0 81 10`) traps with `EXEC_ERR_UNSUPPORTED` (code 1), while register-indirect `mov al, [bx]` (`8A 07`) succeeds. The same omission affects `A1` (`mov rAX, moffs`), `A2` (`mov moffs, al`), and `A3` (`mov moffs, rAX`) in 16/32/64-bit modes.
- **Trigger**: Executing any `MOV` accumulator-to/from-moffs instruction (`0xA0`–`0xA3`).
- **Root Cause**: `exec_step()` in `src/exec.c` has no `case 0xA0:`/`0xA1:`/`0xA2:`/`0xA3:` arm in its primary opcode `switch`, so they fall through to `default: r = EXEC_ERR_UNSUPPORTED;`.
- **Status**: `Fixed` (2026-12-31, `TC-504`) — added `case 0xA0: case 0xA1: case 0xA2: case 0xA3:` in `exec_step()` (`src/exec.c`), handling 16/32/64-bit `moffs` offset width, byte vs `md.width` operand size, `DS` default + segment override in 16-bit segmented mode, and flat `mem_get`/`mem_put` otherwise. Verified with `exec_moffs_a0_a3()` (TDD red 50/6314 → green 6314/6314) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: Disassembly and assembly supporting an encoding does not imply `exec_step()` implements its primary opcode; keep an executor test for every emitted short form (`A0`–`A3`).

## BUG-081 `exec.c` `reg8_set()` zeroes bits 16..63 on `AH`/`CH`/`DH`/`BH` writes

- **Date**: 2026-12-31
- **Category**: Product bug (executor; 8-bit high-byte register write mask in `src/exec.c`).
- **Symptom**: In 32-bit and 64-bit modes, writing to `AH`, `CH`, `DH`, or `BH` (e.g. `mov ah, 0x99`, `add ch, 1`, `setnz dh`, `xchg ah, bh`) clears bits 16..63 of `RAX`/`RCX`/`RDX`/`RBX` instead of preserving them per Intel SDM Vol. 1 §3.4.1.1.
- **Trigger**: Any instruction that calls `reg8_set()` (directly or via `op_set()`) with `r` in 4..7 and `rex == 0` while bits 16..63 of the corresponding GPR are non-zero.
- **Root Cause**: `reg8_set()` (`src/exec.c:135`) masks the existing GPR with `& 0x00FFULL` instead of `& ~0xFF00ULL`.
- **Status**: `Fixed` (2026-12-31, `TC-506`) — changed `reg8_set()` (`src/exec.c:135`) mask from `& 0x00FFULL` to `& ~0xFF00ULL`, matching `LAHF` and Intel SDM Vol. 1 §3.4.1.1. Verified with `exec_reg8_preserve_upper()` (TDD red 10/6332 → green 6332/6332) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: High-byte register masks must clear only bits 8..15 (`~0xFF00ULL`), never upper bits above bit 15.

## BUG-082 `exec.c` `POP SP`/`ESP`/`RSP` (`0x5C`) overwrites popped value with `sp + step`

- **Date**: 2026-12-31
- **Category**: Product bug (executor; `POP` register writeback order in `src/exec.c`).
- **Symptom**: Executing `pop sp` (16-bit), `pop esp` (32-bit), or `pop rsp` (64-bit) (`0x5C`) discards the value loaded from the stack and leaves `SP`/`ESP`/`RSP` set to `old_sp + step`.
- **Trigger**: Any `0x5C` instruction without `REX.B` (in 16/32/64-bit modes).
- **Root Cause**: `case 0x58..0x5F` in `exec_step()` (`src/exec.c:3713-3714`) writes the popped value to `dst` first and unconditionally writes `sp + step` to `EXEC_SP` afterward.
- **Status**: `Fixed` (2026-12-31, `TC-507`) — reordered `reg_set(cpu, EXEC_SP, sp_w, sp + step)` before `reg_set(cpu, dst, dst_w, val)` in `case 0x58..0x5F` (`src/exec.c`). Verified with `exec_pop_sp()` (TDD red 6/6343 → green 6343/6343) and Debug/Release CTest (345/345 passed including standalone `unit_python` rerun after transient Windows `IO004` race).
- **Lesson**: Per Intel SDM Vol. 2B `POP`, always read the stack slot, increment `SP`/`ESP`/`RSP`, and write the destination register last so `POP SP/ESP/RSP` does not clobber itself.

## BUG-083 `exec.c` `CMOVcc` does not zero-extend 32-bit dest when false in 64-bit mode

- **Date**: 2026-12-31
- **Category**: Product bug (executor; `CMOVcc` false-branch 32-bit write semantics in `src/exec.c`).
- **Symptom**: In 64-bit mode, executing a 32-bit `CMOVcc` whose condition is false (e.g. `cmovnz eax, dword [rbx]` with `ZF=1`) leaves bits 63:32 of the destination GPR non-zero instead of zero-extending to 64 bits per Intel SDM Vol. 2A `CMOVcc`.
- **Trigger**: Any `0F 40..4F` instruction in 64-bit mode with 32-bit operand size (`md.width == 4`) and a false condition while bits 63:32 of the destination GPR are non-zero.
- **Root Cause**: The `CMOVcc` arm in `exec_step()` (`src/exec.c:2788`) only calls `op_set()` when `jcc_taken()` is true, skipping the 32-bit-in-64-bit zero-extension when false.
- **Status**: `Fixed` (2026-12-31, `TC-508`) — added `else if (md.bits == 64 && md.width == 4) { reg_set(cpu, rm.reg, 4, reg_get(cpu, rm.reg, 4)); }` in `exec_step()`'s `CMOVcc` handler (`src/exec.c`). Verified with `exec_cmovcc_false_zero_extend()` (TDD red 2/6351 → green 6351/6351) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: In x86-64, 32-bit `CMOVcc` is a destination-writing instruction even when the condition is false (SDM Vol. 2A `CMOVcc` "Operation"); `reg_set()` alone only handles the true branch.

## BUG-084 `exec.c` `XADD` writeback order loses sum when `src` and `dst` alias

- **Date**: 2026-12-31
- **Category**: Product bug (executor; `XADD` register writeback order in `src/exec.c`).
- **Symptom**: Executing `xadd r, r` where both operands are the same register (e.g. `xadd eax, eax` with `eax = 5`) leaves the old value (`5`) in the register instead of `2 * old` (`10`), while still updating flags for `5 + 5`.
- **Trigger**: Any `0F C0` or `0F C1` register-to-register `XADD` with `rm.rm == rm.reg`.
- **Root Cause**: `exec_step()` (`src/exec.c:3013-3014`) calls `rm_put(..., sum)` before `op_set(..., dst)`, so the second write overwrites the sum with `dst`.
- **Status**: `Fixed` (2026-12-31, `TC-509`) — reordered `op_set(cpu, rm.reg, w, md.rex, dst)` before `rm_put(cpu, &rm, w, md.rex, sum)` in `exec_step()`'s `XADD` handler (`src/exec.c`). Verified with `exec_xadd_self_alias()` (TDD red 5/6361 → green 6361/6361) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: Match SDM pseudocode write order (`SRC := DEST; DEST := TEMP;`) so self-aliasing register operands keep `DEST`'s final value.

## BUG-085 `exec.c` `ROL`/`ROR` missing modulo operand-width reduction

- **Date**: 2026-12-31
- **Category**: Product bug (executor; rotate count reduction in `src/exec.c`).
- **Symptom**: For 8-bit and 16-bit `ROL`/`ROR` with `(count & 0x1F) >= w * 8`, `exec.c` runs the unreduced count instead of reducing modulo `w * 8`: `rol al, 8` (with `AL=0x80, CF=0`) sets `CF=1` instead of leaving `CF=0`, and `rol al, 9` fails to update `OF` even though `tempCOUNT == 1`.
- **Trigger**: Any `0xC0/C1/D2/D3` `/0` (`ROL`) or `/1` (`ROR`) with `w == 1` or `w == 2` and `(count & 0x1F) >= w * 8` (not divisible by 32).
- **Root Cause**: `exec_step()` (`src/exec.c:2098`) reduces `count` modulo `w * 8 + 1` only for `RCL`/`RCR` (`rm.reg >= 2`), omitting modulo `w * 8` for `ROL`/`ROR` (`rm.reg <= 1`).
- **Status**: `Fixed` (2026-12-31, `TC-510`) — replaced the `RCL`/`RCR`-only modulo in `exec_step()` (`src/exec.c`) with `count %= (rm.reg >= 2) ? (w * 8 + 1) : (w * 8);`. Verified with `exec_rol_ror_mod()` (TDD red 1/6373 → green 6373/6373) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: Per Intel SDM Vol. 2B `RCL/RCR/ROL/ROR`, reduce masked counts modulo `size` for `ROL`/`ROR` and modulo `size + 1` for `RCL`/`RCR` before checking `count == 0` or `count == 1`.

## BUG-086 `exec.c` 32-bit stack instructions use `sp_w = 8` instead of `4`

- **Date**: 2026-12-31
- **Category**: Product bug (executor; 32-bit stack pointer width in `src/exec.c`).
- **Symptom**: In 32-bit mode, 15 stack instruction arms (`PUSHF`/`POPF`, `PUSH`/`POP Sreg`, `CALL`, `RET`, `RET imm16`, `PUSH`/`POP r`, `PUSHA`/`POPA`, `PUSH imm`, `ENTER`, `LEAVE`) use `sp_w = 8` instead of `4`, so `ESP` does not wrap modulo 2^32 (e.g., `RET` from `0xFFFFFFFC` leaves `gpr[EXEC_SP] == 0x100000000ULL` instead of `0x0`, and `PUSH` from `0x0` yields `0xFFFFFFFFFFFFFFFCULL` instead of `0xFFFFFFFCULL`).
- **Trigger**: Any stack operation in 32-bit mode that wraps `ESP` past `0` or `0xFFFFFFFF`, or executes with non-zero bits 63:32 in `gpr[EXEC_SP]`.
- **Root Cause**: 15 arms in `exec_step_core()` (`src/exec.c`) compute `int sp_w = md.bits == 16 ? 2 : 8;` instead of checking `md.bits == 32 ? 4 : 8`.
- **Status**: `Fixed` (2026-12-31, `TC-511`) — changed all 15 occurrences of `int sp_w = md.bits == 16 ? 2 : 8;` in `exec_step_core()` (`src/exec.c`) to `int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);`. Verified with `exec32_sp_and_ea_wrap()` (TDD red 7/6390 → green 6390/6390) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: In 32-bit mode, stack pointer arithmetic must use `sp_w = 4`, matching `exec_string()`'s `addr_w`.

## BUG-087 `exec.c` `decode_modrm()` does not mask 32-bit effective addresses to 32 bits

- **Date**: 2026-12-31
- **Category**: Product bug (executor; 32-bit ModRM effective address calculation in `src/exec.c`).
- **Symptom**: In 32-bit mode, `decode_modrm()` computes `ea + disp` using 64-bit `reg_get(..., 8)` without masking the result to `uint32_t`. A negative displacement crossing 0 (e.g., `lea eax, [ebx - 4]` with `EBX = 0`) produces `0xFFFFFFFFFFFFFFFCULL` instead of `0xFFFFFFFCULL`, and non-zero bits 63:32 leak into the effective address.
- **Trigger**: Any 32-bit ModRM memory operand or `LEA` whose effective address wraps modulo 2^32 or whose base/index register has non-zero bits 63:32.
- **Root Cause**: `decode_modrm()` (`src/exec.c`) assigns `out->addr = ea + disp;` without masking to 32 bits when `md->bits == 32`.
- **Status**: `Fixed` (2026-12-31, `TC-511`) — masked `out->addr` to `uint32_t` when `md->bits == 32` in `decode_modrm()` (`src/exec.c`). Verified with `exec32_sp_and_ea_wrap()` (TDD red 7/6390 → green 6390/6390) and full Debug/Release CTest (345/345 each, 2 Windows skips).
- **Lesson**: Mask 32-bit effective addresses modulo 2^32 after adding base, scaled index, and displacement.

## BUG-088 `exec.c` `exec_reg_set()` zeroes bits 16..63 on high-byte writes

- **Date**: 2026-12-31
- **Category**: Product bug (executor debug helper; 8-bit high-byte register write mask in `src/exec.c`).
- **Symptom**: Calling `exec_reg_set(cpu, index, 1, value)` (for `AH`/`CH`/`DH`/`BH`) clears bits 16..63 of `cpu->gpr[index]` instead of preserving them per Intel SDM Vol. 1 §3.4.1.1 and `reg8_set()` (`BUG-081`).
- **Trigger**: Any `exec_reg_set()` call with `index` in `0..7` and `high_byte != 0` when bits 16..63 of `cpu->gpr[index]` are non-zero.
- **Root Cause**: `exec_reg_set()` (`src/exec.c:4358`) masks the existing GPR with `& 0x00FFu` instead of `& ~0xFF00ULL`.
- **Status**: `Fixed` (2026-12-31, `TC-512`) — changed `exec_reg_set()` (`src/exec.c`) high-byte mask from `& 0x00FFu` to `& ~0xFF00ULL`, matching `reg8_set()` (`BUG-081`) and Intel SDM Vol. 1 §3.4.1.1. Verified with `register_accessors()` (TDD red 1/6391 → green 6391/6391), Debug CTest (345/345 including standalone `unit_python` rerun after transient Windows `IO004` race), and Release CTest (345/345, 2 Windows skips).
- **Lesson**: High-byte register masks in both executor and debug helpers must preserve bits 63:16 (`~0xFF00ULL`).

## BUG-089 MASM/ASM86 data directives drop relocations in object mode

- **Date**: 2027-01-01
- **Category**: Product bug (assembler data emission & expression evaluation in `src/lang_asm_directive.c`, `src/lang_asm_eval.c`).
- **Symptom**: `tatum --syntax=masm -f win64` emits `nrel=0` for `QWORD <sym>`, `QWORD OFFSET <sym>`, and `dq <sym>` in `.const`/`.data`, writing raw section offsets (`0x00`, `0x01`, ...) instead of `IMAGE_REL_AMD64_ADDR64` (`0x0001`) relocations. Reported by `matum` via handoff `MATUM-TC0349-masm-qword-sym-reloc.md`.
- **Trigger**: Any symbol reference inside MASM/ASM86 data directives (`db`/`dw`/`dd`/`dq`/`BYTE`/`WORD`/`DWORD`/`QWORD`) when assembling to an object format (e.g., `-f win64`).
- **Root Cause**: Two stacked issues: (1) `asm86_data()` and `masm_item_emit()` (`src/lang_asm_directive.c`) call `asm_eval()` + `emit_value()` directly instead of `emit_data_value()`, bypassing `eval_write()` and `reloc_add()`; (2) `asm_eval_refs()` (`src/lang_asm_eval.c`) does not pass through unary `"offset"`, so `QWORD OFFSET <sym>` would fail with `AS015` once routed through `eval_write()`.
- **Status**: `Fixed` (2027-01-01, `TC-516`) — exported `emit_data_value()` from `src/lang_asm_data.c` (declared in `src/lang_asm_internal.h`), routed `asm86_data()` and `masm_item_emit()` (`src/lang_asm_directive.c`) through it, and allowed unary `"offset"` pass-through in `asm_eval_refs()` (`src/lang_asm_eval.c`). Verified with `test_masm_win64_data_relocs()` (TDD red 8/960 → green 960/960), Debug/Release CTest (345/345 each, 2 Windows skips), and CLI repro matrix against `build/release/bin/tatum.exe`.
- **Lesson**: Reuse `emit_data_value()` for all data-directive expression operands so object-mode relocation handling stays single-sourced across dialects.

## BUG-091 Multi-object `-g` COFF link concatenates `.debug$S` sections verbatim, producing a non-conforming CodeView stream

- **Date**: 2027-01-02T02:40:00+08:00
- **Category**: Product bug (linker PE debug-section merging, `src/link/link_coff.c`).
- **Symptom**: Linking two `tatum -f win64 -g` objects (`a.obj` with `_start`/`helper`, `b.obj` with `third`) via `tatum-link -g -e _start a.obj b.obj -o ab.exe` yields a PE image whose `.debug$S` section is the first object's complete CodeView section (signature `4` + `f3`/`f4`/`f2`/`f1` subsections, `0xdc` bytes) immediately followed by the second object's complete `.debug$S` (starting with a second signature `4`). A CodeView 8 `.debug$S` stream allows one signature followed by subsections; the extra signature is parsed as subsection kind `4`, so `third`'s `S_LABEL32` is unreachable (`tatum --disasm --disasm-symbols` shows `_start`/`helper` only) and conforming CodeView consumers hit the same break. `.debug$T` is likewise concatenated with repeated signatures.
- **Trigger**: Linking two or more `-g` COFF objects into one PE image (`tatum -f win64 -g ...` + `tatum-link -g`).
- **Root Cause**: `link_coff.c` routes `.debug$S`/`.debug$T` (kept by `ADR-0282` D7) through `link_section_find_or_add(img, sec->name, ...)` and `link_section_append()` raw bytes, so same-named sections are byte-concatenated without CodeView subsection/record merging or relocation rebasing of section/line records.
- **Status**: `Fixed` (TC-525, 2027-01-02) — `src/link/link_coff.c` records one `LinkCvChunk` per kept `.debug$S`/`.debug$T` input section, and the new `src/link/link_codeview.c` rebuilds each output section into one conforming stream in `link_coff_flush()` before layout: single signature, canonical `f3`/`f4`/`f2`/`f1` subsections, unioned STRTAB with remapped FILECHKMS `NameIndex` values, one LINES header plus one line block per input rebased by the input's merged `.text` base, concatenated SYMBOLS/type records with exact duplicates dropped, and kept relocations remapped through a byte-origin map (the LINES header relocations of every input after the first are dropped). Malformed input stays fail-soft; single-object `-g` images are byte-identical.
- **Lesson**: Keeping same-named debug sections by raw append is only valid for a single input section; self-describing formats with a section signature must be merged at the record/subsection level or emitted under distinct names.

## BUG-092 Assembler emits non-conforming CodeView `S_LABEL32` field order and flags width

- **Date**: 2027-01-02T03:40:00+08:00
- **Category**: Product bug (CodeView encoder, `src/codeview.c`).
- **Symptom**: `tatum -f win64/-f win32 -g` writes each `S_LABEL32` (`0x1105`) record as `reclen(2) + kind(2) + flags(u32) + offset(u32 SECREL) + segment(u16 SECTION) + name` (name at record offset 14). The conforming layout — emitted by NASM 3.02 (`output/codeview.c` writes SECREL u32 at field base, SECTION u16 at +4, FLAG u8 at +6, then the name) and consumed by LLVM (`SymbolRecordMapping.cpp` maps `LabelSym` as `CodeOffset`, `Segment`, `Flags` (1-byte `ProcSymFlags`), `Name`) — is `reclen(2) + kind(2) + offset(u32 SECREL) + segment(u16 SECTION) + flags(u8) + name` with the name at record offset 11. A conforming consumer therefore reads Tatum's zero flags word as `CodeOffset`, the low half of the offset as `Segment`, and the name from the wrong position.
- **Trigger**: Every `-g` COFF object or PE image produced by `tatum`/`tatum-link`.
- **Root Cause**: `ADR-0102` D3 (TC-141) fixed the segment width (4 → 2 bytes) and the `SECREL`/`SECTION` relocation types but kept the original flags-first u32 field, so the record still has a non-spec field order. `ADR-0309`'s disassembler decoder matches Tatum's writer, so tatum-produced images label correctly internally while NASM-produced `.debug$S` streams decode to nothing (fail-soft).
- **Status**: `Fixed` (TC-526, 2027-01-02) — `src/codeview.c` now emits the canonical order (`offset` SECREL u32, `segment` SECTION u16, `flags` u8, name at record offset 11) and the `src/disasm_symbols.c` decoder (`collect_cv_symbols()`) reads the same layout (minimum record total 12). Writer and decoder changed in one commit; `-g` `.debug$S` bytes changed (each `S_LABEL32` record shrinks 3 bytes). Red phase: `test_win64_label32_canonical_layout` failed against the old writer (`b'' != b'_start'` at payload offset 7); green phase the NASM 3.02 mixed-link probe decodes `nhelper` from a NASM-produced `.debug$S` stream, which previously yielded no labels (fail-soft).
- **Lesson**: When fixing a record layout against a reference implementation, diff the full field order and every field width, not only the fields named in the evidence; field-order drift is invisible to a self-consistent producer/consumer pair.

## BUG-093 ELF64 static output pads the file stream to NOBITS `.bss` offsets, shifting section headers and failing `-g` links with LK011

- **Date**: 2027-01-02T03:56:00+08:00
- **Category**: Product bug (linker ELF output layout, `src/link/link_elf_out.c`).
- **Symptom**: `tatum -f elf64` + `tatum-link` on an object whose `.data` ends unaligned to `.bss` alignment (minimal repro: `.text` return 42, `.data` = `db 1,2,3`, `.bss` = `resb 16`) produces a static ELF64 with a corrupted section header table — `readelf -S` reports `Size of section 1 is larger than the entire file!` and unreadable section names because every header field is shifted — and `tatum-link -g` on the same object fails `error[LK011]: cannot build ELF image` (exit 1). Reported downstream as matum `BUG-174` (blocks matum CM-10 Linux GDB verification).
- **Trigger**: Static ELF64/ELF32 link where a NOBITS allocatable section (`.bss`, `.tbss`, or a nobits keep-section) follows a file-backed RW section whose end is not aligned to the NOBITS section's alignment; any `-g`/`--emit-symtab` link then fails at the first `.debug_*` section.
- **Root Cause**: `set_section_offsets()` advances a `.bss` section's `file_off` to its aligned memory offset, and both alloc-section emission loops in `link_elf_build()` / `link_elf_build_debug()` executed `put_zero(out, s->file_off - out->len)` for every section including `bss` (`!s->bss` only guarded the data copy). The padded bytes pushed `out->len` past `rw_file_end`, while `.debug_*`/`.symtab`/`.shstrtab`/`shoff` offsets were computed from `rw_file_end`: the debug writer hit `out->len > s->file_off` (LK011) and the default writer shifted every trailing section while the header table still pointed at the old offsets.
- **Status**: `Fixed` (TC-528, 2027-01-02) — both emission loops now skip NOBITS sections entirely (`if (s->bss) continue;`), matching the PE writer, so NOBITS contributes only memory (`p_memsz`) and never file bytes. Regression added to `tests/link/elf64_e2e.py` (`assert_section_table_sane` + the unaligned `.data`/aligned `.bss` layout with and without `-g`); red run against the old writer failed at `assert sh["name"]` (shifted section headers), green run passes and `repro_g` links rc=0 with `.debug_*`/`.symtab`/`.strtab` intact; the no-`.bss` control output is unchanged.
- **Lesson**: In a layout where a NOBITS section's `file_off` is an aligned memory offset, "skip the data copy" is not enough — the file-position bookkeeping (padding and the monotonic `out->len` check) must skip the section too, or one NOBITS section shifts every later file-backed section.

## BUG-094 DWARF `.debug_line`/CU file name ignores the `%line` source marker

- **Date**: 2027-01-02T09:21:45+08:00
- **Category**: Product bug (DWARF emitter, `src/dwarf.c`; source-file resolver absent in `src/lang_ir.c`).
- **Symptom**: Assembling a Tatum-dialect input that carries `%line <line> "<file>"` markers with `tatum -g -f elf64` maps line numbers to addresses, but `.debug_line`'s single `file_names` entry and the CU `DW_AT_name` are the assembler input path. Downstream `matum -g` objects point at the temporary `/tmp/matum_<pid>_0.s`; `readelf --debug-dump=decodedline` lists that temp path and `gdb -ex "break app.mtm:3"` reports `No source file named app.mtm.` Reported as `matum` `BUG-180` (`TC-0363`, `ADR-0071`); same wrong name on Mach-O DWARF 2.
- **Trigger**: `-g` on any ELF/Mach-O input whose governing `%line` marker names a file other than the assembler input path (first byte-producing `.text` statement).
- **Root Cause**: `emit_info()` and `emit_line()` received only the input `name` (`src/lang_run.c`), while `lang_ir_debug_line()` consulted `LangSrcMap` only for the line number; no companion resolver returned the marker's file name, so both the CU DIE and the file table ignored `%line` despite `ADR-0099` D3 requiring the source file from `lang_srcmap_find()`.
- **Status**: `Fixed` (2027-01-02, `TC-533`) — added `lang_ir_debug_file()` (`src/lang_ir.c`) sharing the `lang_srcmap_find()` criterion, and `dwarf_source_file()` (`src/dwarf.c`) resolving the single file name from the marker governing the first byte-producing `.text` span (input path fallback; single-entry table kept per ADR-0099 D2). New tests: `test_elf64_dwarf_file_name_follows_line_marker`, `test_elf64_dwarf_file_name_defaults_to_input`, `test_elf64_dwarf_file_name_single_entry_first_row`, `test_macho64_dwarf_file_name_follows_line_marker` (red 7/10 failed against the old binary, green 18/18 passed). Ubuntu (`readelf 2.46`, `gdb 17.1`) with a rebuilt `tatum -g` + `tatum-link -g`: `decodedline` lists `CU: app.mtm` and `app.mtm` lines 2/3/4, `break app.mtm:3` stops at `_start () at app.mtm:3` and prints source text.
- **Lesson**: When the position table carries a file as well as a line, every debug-info consumer must resolve both through the same single criterion; a single-entry file table needs a deterministic choice (first emitted row) documented alongside the multi-file limitation.

## BUG-095 `tatum.exe` crashes with `0xC0000409` (`FAST_FAIL_INVALID_ARG`) on every interactive Windows console due to `_O_U8TEXT`

- **Date**: 2027-01-02T10:36:00+08:00
- **Category**: Product bug (`src/console.c`, introduced by `ADR-0252` D3 commit `ce0b70f4`).
- **Symptom**: Running `build\release\bin\tatum.exe` directly from an interactive Windows PowerShell/cmd — even `tatum.exe --version` or `--color=never` — immediately crashes with exit code `-1073740791` (`0xC0000409`, `STATUS_STACK_BUFFER_OVERRUN` / `__fastfail(FAST_FAIL_INVALID_ARG)`). Windows Application Event Log records faulting offset `0x000a5af4` (`_invalid_parameter_noinfo_noreturn` → `int 0x29`). Piped/redirected invocations (including CTest and agent shells) do not crash.
- **Trigger**: Launching `tatum.exe` (or `tatum-dbg.exe`) with `stdout` or `stderr` attached to a real Windows console handle (`GetConsoleMode` succeeds).
- **Root Cause**: `src/console.c:55-60` calls `_setmode(_fileno(stdout), _O_U8TEXT)` and `_setmode(_fileno(stderr), _O_U8TEXT)` when the handle is a console. Under MSVC UCRT, `_O_U8TEXT` is strictly for **wide** stdio (`wprintf`/`fwprintf`/`fputws`); any **narrow** stdio call (`printf`, `fprintf`, `puts`, `fwrite`, `fputs`) on an `_O_U8TEXT` stream triggers `_invalid_parameter_noinfo_noreturn()` → `__fastfail(5)`. Piped/redirected streams skip `_setmode`, which hid the crash from CTest and non-interactive shells.
- **Status**: `Fixed` (2027-01-02, `TC-539`) — reverted the output side in `src/console.c` from `_O_U8TEXT` to `SetConsoleOutputCP(CP_UTF8)` with `atexit` restoration (matching the input side and pre-`ce0b70f4` implementation); updated `tests/unit/test_console.c` to verify narrow `fputs` succeeds after `tatum_console_utf8()`. Debug and Release builds succeed with zero warnings; `test_console.exe` passes (`6 checks passed` in both Debug and Release). `ADR-0252` D3 deviation noted for owner follow-up.
- **Lesson**: Never set `_O_U8TEXT` on a stream consumed by narrow `stdio`; any console-mode code path must be verified in a real interactive console, not only under redirected CTest pipes.

## BUG-096 ELF64 `-shared` output omits `DT_HASH`/`DT_GNU_HASH`, causing glibc `undefined symbol` lookup failures at runtime

- **Date**: 2027-01-02T13:47:00+08:00
- **Category**: Product bug (`src/link/link_elf_out.c`, `ADR-0280` `-shared` ELF64 emitter).
- **Symptom**: On Linux (Ubuntu 26.04, glibc `ld-linux-x86-64.so.2`), `data_import_e2e` fails with `ELF64 data import run rc=127` and `symbol lookup error: elf_app: undefined symbol: gvar`, even though `readelf --dyn-syms libdata.so` shows `gvar` (`OBJECT GLOBAL DEFAULT`) and `gfunc` (`FUNC GLOBAL DEFAULT`).
- **Trigger**: Linking an ELF64 executable against a `tatum-link -shared` `.so` and running it under glibc's dynamic loader.
- **Root Cause**: `elf_dyn_prepare()` / `link_elf_fixup()` in `src/link/link_elf_out.c` emit `.dynsym`/`.dynstr`/`.dynamic` with `DT_SONAME`, `DT_STRTAB`, `DT_SYMTAB`, `DT_STRSZ`, `DT_SYMENT`, `DT_BIND_NOW`, `DT_FLAGS`, and `DT_NULL`, but emit neither `DT_HASH` (SysV hash section `.hash`, `SHT_HASH`) nor `DT_GNU_HASH`. glibc requires at least one hash table to resolve exported symbols from a shared object. In addition, `tests/link/data_import_e2e.py` ran `elf_app` without `LD_LIBRARY_PATH` and hid `stderr` in the assertion message.
- **Status**: `Fixed` (2027-01-02, `TC-545`) — added `ELF_SHT_HASH = 5`, `elf_sysv_hash()`, `".hash"` in `k_order`, `.hash` allocation + `DT_HASH` reservation in `elf_dyn_prepare()`, SysV bucket/chain population + `DT_HASH` emission in `link_elf_fixup()`, and `SHT_HASH` section header metadata (`sh_link = dynsym`, `sh_entsize = 4`) in `src/link/link_elf_out.c`. Added structural `.hash`/`DT_HASH`/SysV-lookup assertions plus `LD_LIBRARY_PATH` and `stderr` reporting in `tests/link/data_import_e2e.py`. Red run failed on missing `.hash`; green on Windows Debug/Release and Ubuntu 26.04 Release (all 352/353 passed excluding stale `docs/diagnostics.md`, regenerated below), including live glibc execution returning `42`.
- **Lesson**: Dynamic loader consumers require hash tables in `.dynamic` to make `.dynsym` exports discoverable at runtime; structural `.dynsym` checks alone do not catch missing loader metadata.

## BUG-097 `IN`/`OUT` (`0xE4–0xE7`, `0xEC–0xEF`) ignore `0x66` operand-size override in 16-bit mode

- **Date**: 2027-01-03T01:11:00+08:00
- **Category**: Product bug (`src/exec.c`, `ADR-0285` D2 port I/O).
- **Symptom**: In 16-bit mode, `66 E5 <imm8>` / `66 E7 <imm8>` (`IN EAX, imm8` / `OUT imm8, EAX`) and `66 ED` / `66 EF` (`IN EAX, DX` / `OUT DX, EAX`) invoke `on_port_in`/`on_port_out` with `width = 2` instead of `4`, truncating 32-bit port accesses (e.g., PCI `0xCF8`/`0xCFC` config space discovery) to 16 bits.
- **Trigger**: Executing any `IN`/`OUT` (`0xE4–0xE7` or `0xEC–0xEF`) with a `0x66` operand-size override prefix while `md.bits == 16`.
- **Root Cause**: Three defects combined: (1) the `md.bits == 16` prefix loop (`src/exec.c:177-218`) did not consume `0x66` at all, (2) `md.stack_w` forced `2` whenever `md.op66` was set (`src/exec.c:219`), and (3) `INS`/`OUTS` (`src/exec.c:1134`), `IN`/`OUT imm8` (`src/exec.c:1298`), and `IN`/`OUT DX` (`src/exec.c:1327`) all computed `int w = width8 ? 1 : (md.bits == 16 || md.op66 ? 2 : 4);`, using `||` instead of an XOR toggle against default mode width.
- **Status**: `Fixed` (2027-01-03, `TC-561`) — parsed `0x66` in the 16-bit prefix loop (`md.op66 = 1; md.width = 4;`), fixed `md.stack_w` to derive from `md.width`, and fixed all three port-I/O width expressions (`0x6C–0x6F`, `0xE4–0xE7`, `0xEC–0xEF`) to `((md.bits == 16) != (md.op66 != 0)) ? 2 : 4`. Added 4 regression tests (`66 E5`/`66 E7`/`66 ED`/`66 EF` in 16-bit mode; red 16/7258 failed). Per owner approval (Option B), updated `phase7_profile_gating`'s `c_bswap66` (`66 0F C8` on `8086`) from `EXEC_ERR_UNSUPPORTED` to `EXEC_ERR_UD` because it now decodes as 32-bit `BSWAP EAX`. Debug & Release builds succeeded with 0 warnings; `test_exec.exe` passed **7258 checks** and `test_emu_m5b.exe` passed **48 checks** in both configurations.
- **Lesson**: Operand-size override (`0x66`) is an XOR toggle against default mode width (`16` ↔ `32`), never a logical OR that forces 16-bit.

## BUG-098 `MOV r/m,Sreg` (`0x8C`) register destinations are always written at 16 bits, ignoring operand size (`66`/`REX.W`/32-bit default)

- **Date**: 2027-01-03T10:30:00+08:00
- **Category**: Product bug (`src/exec.c` `case 0x8C`, introduced by the `ADR-0286` D3 rule 3 convention and fixed by tests that codify it).
- **Symptom**: `8C C0` in 32-bit mode (`MOV EAX, ES`) leaves the upper 16 bits of `EAX` unchanged instead of zero-extending the selector; `66 8C C0` in 32-bit mode and `48 8C C0` in 64-bit mode likewise only replace the low 16 bits of the full destination register. The assembler side (`tools/insns.dat` lines 2045–2066, `GPR.NONE:8C/s` forms) already encodes the linear-width operand contract. Direct contradiction of `ADR-0018` §1.4 hardware measurements (`8C C0` → `EAX=0x0000002B`; `66 8C C0` → keeps bits 16–63; `48 8C C0` → `RAX=0x000000000000002B`; memory destinations `8C 00`/`66 8C 00`/`48 8C 00` always write 2 bytes) and of `INV-01` (spec / implementation / tests must describe the same behavior).
- **Trigger**: Executing `0x8C` with a register destination (`ModRM.mod == 3`) in any mode: the engine executes `exec_i_rm_put(c, &rm, 2, md.rex, sel)` unconditionally (`src/exec.c:1497-1506`), so the write width is fixed at `2` instead of `md.width`.
- **Root Cause**: `ADR-0286` D3 rule 3 derived the "always 16 bits" rule from the memory-destination half of `ADR-0018` §1.4 (which is genuinely fixed at 2 bytes) and incorrectly generalized it to register destinations; `src/exec.c` follows that rule, and `tests/unit/test_exec.c` (register-width cases around lines 2621–2632, 2653–2660) encoded the wrong expectation.
- **Status**: `Fixed` (2027-01-03, `TC-566`, `ADR-0326` D1) — `0x8C` now writes register destinations at `md.width` via `exec_i_op_set` (16-bit mode or `66`: 16 bits preserving upper bits; 32/64-bit default: 32 bits, zero-extending in 64-bit mode per `ADR-0300`; `REX.W`: 64 bits), while memory destinations keep the 2-byte `exec_i_rm_put`. Updated the fixed-width expectation at `tests/unit/test_exec.c` (`48 8C C0`) and added `phase25_mov_sreg_fsgs_width` plus `cpu_phase25_public_contract`; red 98/7599, green 7599/7599 (`test_exec`), 1711/1711 (`test_tatum_embed`).
- **Lesson**: A hardware measurement for one addressing form (memory destination) is not a rule for the other form (register destination); when a decision record's convention contradicts the recorded measurement, treat the convention and any test built on it as suspect together.
