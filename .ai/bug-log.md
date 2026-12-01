# Bug 台账（Bug Log）

> **append-only**：条目只增不改；根因确认后立即登记，不攒批。
>
> 本台账于 2026-11-15 启用（借自 lucia 项目的 TC-031 实践）。此前的
> 缺陷记录散在 `docs/development-log.md` 的「遗留问题」段与
> `docs/development-status.md` 的「未完成事项」表，**不迁移、不改写**；
> 本文件只记录新登记的条目。

## 记录规则（强制）

1. **何时记**：开发中发现的任何缺陷——用户反馈的、自查的、探针暴露的、
   CI 暴露的——在根因确认（或明确「未定」）后立即登记。测试写错不算
   缺陷（属红阶段的正常修正），但暴露的接口误用值得记「教训」时可以记。
2. **格式**：每条一个 `## BUG-NNN`，六个字段齐全；根因未定位时写
   「未定（假设…）」并持续更新。
3. **环境类问题**（工具链、构建、宿主注入变量等非代码缺陷）同样登记，
   标 `类别: 环境`。
4. **与交接记录的关系**：交接的「Bug 记录」段只写 `BUG-NNN` + 一句话；
   细节在本文件，不重复。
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
- 客户端 safe-delete shim 的**批量删除闸**（阈值 50，按被删路径整棵树计数）
  会让 `unit_python` 在无人值守时 `SystemExit(1)`。它不是本项目的缺陷，且
  **不能靠「合成一个目录再删」绕开**——`countTarget()` 会递归数目录内的文件。
  详见 `docs/09-operations.md` §3 与 BUG-002。

---

## BUG-001 宿主注入大小写重复的代理变量导致 MSVC 构建全崩

- **日期**：2026-11-15T12:02:00+08:00
- **类别**：环境
- **现象**：`cmake` 配置时报 `No CMAKE_C_COMPILER could be found`，
  但 `cl.exe` 确实存在且路径正确。
- **触发条件**：在 WorkBuddy 宿主会话内构建；环境中同时存在
  `HTTPS_PROXY` 与 `https_proxy`（`HTTP_PROXY` 与 `http_proxy` 同理）。
- **根因**：MSBuild 把进程环境复制进大小写不敏感的
  `ProcessStartInfo.EnvironmentVariables`，两个仅大小写不同的键在插入
  时抛 `ArgumentException: 已添加项`，`cl.exe` 一次都没启动；
  CMake 的编译器探测失败后报成「找不到 C 编译器」。
- **修复**：构建/配置前 `unset https_proxy http_proxy`（只作用于当前
  shell，不改系统设置）。CMake 探测日志
  `CMakeFiles/CMakeConfigureLog.yaml` 可见真实错误 `MSB6001`。
- **验证**：`unset` 后配置成功（`-- Check for working C compiler ...
  skipped`），Debug/Release 构建零警告。
- **教训**：构建失败先看 `CMakeConfigureLog.yaml` 里的真实工具报错，
  不要被 CMake 的「找不到编译器」表层信息误导。

## BUG-002 宿主 safe-delete shim 让 unit_python 假失败

- **日期**：2026-11-15T12:04:00+08:00
- **类别**：环境
- **现象**：`ctest -R unit_python` 失败，堆栈指向
  `tests/unit_tests.py` 的 `temp_out.unlink()`，抛出
  `SystemExit: 1`，并伴随大量 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED]`。
- **触发条件**：宿主的 `PYTHONPATH` 指向 sandbox shim 目录，测试批量
  清理临时文件达到阈值。
- **根因**：shim 的 `sitecustomize.py` 接管 `Path.unlink`，批量删除
  超过阈值时要求交互确认，非交互进程直接 `SystemExit(1)`。测试代码
  本身无误。
- **修复**：跑 Python 测试前 `unset PYTHONPATH`。
- **验证**：同一命令在干净环境下 `1/1 Passed`；Debug/Release 完整
  ctest 均 214/214。
- **教训**：测试失败先看堆栈是否落在项目代码之外；宿主注入的 shim
  会在项目文件里制造「看起来是项目 bug」的假象。

## BUG-003 build/ 目录残留旧路径缓存，直接构建必失败

- **日期**：2026-11-15T12:02:30+08:00
- **类别**：环境
- **现象**：`cmake --build build --config Debug` 报
  `The source directory "C:/Users/marcv/src/tatum" does not exist`。
- **触发条件**：项目从 `C:/Users/marcv/src/tatum` 迁到
  `C:/Users/marcv/src/hexminds/tatum` 之后，`build/` 是迁移前遗留。
- **根因**：`build/CMakeCache.txt` 的 `CMAKE_HOME_DIRECTORY` 与
  `CMAKE_CACHEFILE_DIR` 记录的是旧绝对路径，CMake 拒绝跨目录复用缓存。
- **修复**：另建构建树 `cmake -S . -B temp/build-v2 -G "Visual Studio 18 2026"`；
  原 `build/` 未删除（属用户环境，未经确认不动）。
- **验证**：新构建树配置、构建、ctest 全部通过。
- **教训**：项目搬家后必须重建构建目录；`docs/development-status.md`
  里的构建命令需注明这一点，否则下个会话会重复踩。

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
- **触发条件**：任何用到 16..31 号 xmm/ymm 的 EVEX 形式。此前没有指令
  能把 xmm/ymm 的号段推到 16 以上（zmm 无此问题，`zmm16..31` 早已存在），
  因此一直未暴露。
- **根因**：`tools/regs.dat` 里 xmm/ymm 只登记了 0..15，AVX-512 的 32 个
  128/256 位寄存器名缺了一半。
- **修复**：补 `xmm16..31`（16 字节）与 `ymm16..31`（32 字节）各 16 行并
  重新生成 `lang_cpu_tables.h`。
- **验证**：`vaddps xmm16,xmm1,xmm2`、`vaddps xmm1{k1},xmm17,xmm18`、
  `vgatherdps xmm17{k1},[rax+xmm30]` 与 NASM 3.02 逐字节一致。
- **教训**：「寄存器名不存在」这类缺口在只有 16 位号段的编码时代是隐形的；
  引入 32 寄存器寻址（VSIB 的索引 bit4）时必须先核对寄存器表号段。

## BUG-005 `mov rax, [ymm0]` 静默编成 `[xmm0+disp32]`

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/静默错误
- **现象**：VSIB 变址接入 `parse_mem` 后，`mov rax, [ymm0]` 返回码 0，
  产出 `48 8b 04 05 00000000`（把 ymm0 当成 SIB 索引编掉）。
- **触发条件**：VSIB 内存出现在非 gather/scatter 指令上。
- **根因**：GPR 族的类型词匹配（`match_gpr_desc`）没有 VSIB 判定，只有
  向量族的 `match_vpath_desc` 加了；于是 GPR 形式照常接受这个操作数。
- **修复**：`match_gpr_desc` 在内存分支开头拒绝 `op->vsib`。
- **验证**：`mov rax, [ymm0]` 与 `mov rax, [xmm0]` 均报错；既有 215 个
  测试全绿（单元测试里 `asm_fail("mov rax, [ymm0]")` 原本靠解析期报错，
  修复后靠匹配期报错）。
- **教训**：新增一种操作数形态时，**两条**匹配路径（VPATH 与 GPATH）都要
  过一遍；只改一条会留下"另一条路径静默接受"的口子。

## BUG-006 VEX/SSE 不校验 rm 向量寄存器号，bit4 被丢弃

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/静默错误
- **现象**：`reg_field` 与 `vvvv` 有范围检查，但 ModRM.rm 位置的向量寄存器
  没有；`vaddps xmm0, xmm1, xmm16` 会把 xmm16 编成 xmm0。
- **触发条件**：rm 位置出现 16..31 号向量寄存器（BUG-004 修复后可达）。
- **根因**：`emit_vex_modrm`/`emit_legacy_modrm` 只在入参 `reg_field` 上
  做了 `> 15` 校验，rm 走的是位与（`code & 7`）。
- **修复**：新增 `check_vec_rm_range`，两处 vec_rm 分支各调用一次。
- **验证**：`movaps xmm16, xmm0` 报 `xmm/ymm 16-31 require an EVEX form`。
- **教训**：一个编码字段的扩展位检查要覆盖它出现的**每个**位置（reg、
  vvvv、rm、SIB.index、base），漏一个就是一条静默错编码通道。

## BUG-007 高位向量寄存器没有 EVEX 回退，`vaddps xmm16,...` 硬报错

- **日期**：2026-11-15T14:41:52+08:00
- **类别**：编码/兼容性
- **现象**：`vaddps xmm16, xmm1, xmm2` 报 `invalid VEX register encoding`，
  而 NASM 编出 `62 e1 74 08 58 c2`（EVEX，aaa=0）。
- **触发条件**：无装饰符且操作数含 16..31 号向量寄存器。行序规则「VEX 在前、
  EVEX 在后」让匹配先撞上 VEX 形式。
- **根因**：匹配期没有考虑寄存器号对编码形式的约束，只有"有装饰符才走
  EVEX"这一条规则。
- **修复**：新增 `ol_uses_high_vec`，匹配期跳过 kind 0/1（VEX/legacy）形式
  让 EVEX 接住；全部失败时给出明确的 `requires an EVEX form` 诊断。
- **验证**：`vaddps xmm16,xmm1,xmm2`、`vaddps ymm16{k1},ymm1,ymm2` 与 NASM
  逐字节一致；`movaps xmm16,xmm0`（无 EVEX 行）报错，与 NASM 一致。
- **教训**：形式选择条件不止"有没有装饰符"；寄存器号也是一种隐含的编码
  约束，必须进匹配期而不是发射期。

## BUG-008 装饰符挂错操作数位置被静默丢弃

- **日期**：2026-11-15T16:12:40+08:00
- **类别**：编码/静默错误
- **现象**：`vaddps zmm1, zmm2{sae}, zmm3`、`vaddss xmm1, xmm2, xmm3{sae}`
  都返回码 0，但产出的是**不带舍入控制**的字节（`62 f1 6c 48 58 cb`，
  与不加装饰符完全相同）；`{1toN}` 挂在非 rm 操作数上同样被丢弃。
- **触发条件**：装饰符写在非目的（舍入/SAE）或非 `ModRM.rm`（广播）的
  操作数上。NASM 对这两类写法都报
  `{{rn-sae}} is not an expected decorator`。
- **根因**：`emit_insn_form` 的 EVEX 分支只从 `ol->ops[reg_idx].rc` 读
  舍入、只从 `rm->bcst` 读广播，其余操作数上的同名字段无人检查，也没有
  兜底诊断；掩码有"只允许目的"的循环检查，`rc`/`bcst` 没有对应检查。
- **修复**：在掩码检查之后加一轮位置校验：`rc` 只允许 `dest_idx`，
  `bcst` 只允许 `rm_idx`，越位报错（不静默忽略）。
- **验证**：上述两条现在报 `rounding decorator is only allowed on the
  destination operand`；`test_lang_asm` 新增 2 条反例，215/215 全绿，
  NASM 3.02 对拍 105 例 0 差异。
- **教训**：装饰符是"操作数的属性"而不是"指令的属性"，每个字段都要有
  位置约束；只实现"读哪个字段"而不校验"字段挂在谁身上"，等于给静默
  错编码留门。顺带说明：`ER`/`SAE` 两种权限也必须分开声明，用一条
  "接受舍入"的布尔量会让 `vmaxps`/`vaddps` 互相误放行。

## BUG-009 混合 VEX/EVEX 助记符的扩展门控按助记符做前置拦截，`cpu avx512f` 编不出 EVEX FMA

- **日期**：2026-11-16T02:19:48+08:00
- **类别**：编码/能力门控
- **现象**：`cpu avx512f` 下 `vfmadd132ps zmm1, zmm2, zmm3` 报
  `instruction 'vfmadd132ps' requires FMA`，退出码非 0；同一条在
  `cpu skylake-avx512` 下正常编出 `62 f2 6d 48 98 cb`。受影响的是
  **所有 VEX 与 EVEX 形式并存、且两者扩展要求不同**的助记符族。
- **触发条件**：某个助记符的首个形式（数据行序靠前者）要求的扩展
  不在当前 `cpu` 的能力闭包内，而同助记符的其它形式要求的是另一个
  扩展——FMA 恰好是典型：VEX 行要 `fma`，EVEX 行只要 `avx512f`，
  而 `avx512f` 的能力闭包父级是 `avx2`、**不含 `fma`**。
- **根因**：两处叠加。
  1. `dispatch_insn` 里 `insn_db_lookup(mn)` 拿到 `InsnDef` 后先用
     `idf->feat` 做**助记符级前置拦截**。`InsnDef.feat` 只是首个形式
     的要求，用它拦截等于让首个形式的能力要求代表整族。
  2. 删掉前置拦截后仍然失败：`enc_insn_db` 的形式匹配循环里
     `if (!cpu_has(...)) { cpu_allows(...); return false; }` **立即
     返回**，第一条不满足的 VEX 行就断了整条匹配链，后面的 EVEX 行
     永远轮不到。
- **修复**：
  1. `dispatch_insn` 删掉助记符级能力拦截，只保留 `idf` 存在性判断，
     把能力检查完全下放到 `enc_insn_db`。
  2. `enc_insn_db` 改为**记缺口继续试**：新增 `CpuFeat feat_blocked`，
     形式能力不足时记下第一个缺口（`if (!feat_blocked) feat_blocked =
     f->feat;`）后 `continue`；全部形式试完且 `best_pos < 0` 时，
     若 `feat_blocked` 非 0 才用它出诊断，且插在 `imm_blocked` 分支
     之前，保持原有诊断优先级。
  3. 抽出 `cpu_has(a, feat)`，让 `cpu_allows` 复用它，判据统一为
     `feat == 0 || !a->cpu_restricted || (a->cpu_feat & feat) == feat`。
- **验证**：`cpu avx512f` 下 EVEX 打包（`vfmadd132ps zmm1..`）、标量
  （`vfmadd132ss xmm1..`）均通过，`cpu avx512vl` 下
  `vfmadd132ps ymm16, ...` 通过，`cpu avx2` 与 `cpu avx512f` 下
  128 位打包被拒（语义正确：VEX 要 `fma`、EVEX 要 `vl`，两条都不通）。
  FMA 对拍 461 例 0 差异；10 个历史对拍套件（C8、B4、B5 六片）全
  0 差异，说明没有既有助记符的接受集被放宽或收紧；Debug 215/215。
  副作用一并记下：`cpu avx512f` 下标量 `vfmadd132ss` 现在选中 EVEX
  形式（`62 f2 6d 08 99 cb`）而非 VEX，这是"逐形式检查"的应有行为。
- **教训**：`InsnDef.feat` 是"首形式的要求"，不是"助记符的要求"；
  凡是把它当助记符级约束用的地方都会在混合 VEX/EVEX 族上出错。测试
  侧的对应教训更值得记：**只在 `skylake-avx512` 这类超集 cpu 上验证
  会完全掩盖该缺陷**（超集同时含 `fma` 与 `avx512f`），新族必须至少在
  「只有 VEX 侧扩展」「只有 EVEX 侧扩展」「两者都有」三种 cpu 下各测
  一次。同一助记符在不同 cpu 下选中的形式可能不同，故期望字节不唯一。

## BUG-010 存储形式（/s）的舍入/SAE 装饰符落点与取值位不一致，`EVEX.b` 被静默丢弃

- **日期**：2026-11-17T16:13:25+08:00
- **类别**：编码/装饰符
- **现象**：`cpu avx512f` 下 `vcvtps2ph ymm1, zmm2, {sae}, 3` 编出
  `62 f3 7d 48 1d d1 03`，而 NASM 为 `62 f3 7d 18 1d d1 03`——`EVEX.b`
  丢了、噪声位因此被当成无 SAE 的形式；带掩码的
  `vcvtps2ph [rax]{k1}, zmm1, {sae}, 3` 同样少 b（`49` 应为 `19`）。
  更糟的是不报错，字节「看着对」。
- **触发条件**：`/s` 存储形式 + 舍入/SAE 装饰符。本批之前没有这类
  指令（`vcompress*`、`vpmov*2*` 等存储形式都不收舍入），故缺陷潜伏。
- **根因**：三处口径不一致。
  1. NASM 把 `{sae}` 写成 imm8 之前的独立组；
     `extract_tail_decorator` 摘下后按"目的操作数"落到 `ops[0]`。
  2. `/s` 形式的目的在 `ModRM.rm`（`rm_idx = 0`）、被转换的数据在
     `ModRM.reg`（`reg_idx = nops-1-ib`），故装饰符落在目的位。
  3. 位置校验按 `dest_idx`（= rm）放行，但取值与权限检查只看
     `ol->ops[reg_idx].rc`——取到的是 0，b 位不置、ER/SAE 权限也不校验
     （`{rn-sae}` 因此被静默接受）。
- **修复**：
  1. 新增 `rnd_idx = ol->ops[reg_idx].rc ? reg_idx : dest_idx`，取值、
     `ll` 与 `br` 全部改用它。
  2. 位置校验放宽为「目的位或 reg 位」，其余位置仍报
     `rounding decorator is only allowed on the destination operand`。
  3. 「舍入要求寄存器源」判据改为按真实数据操作数取：
     `(f->store ? &ol->ops[reg_idx] : rm)->kind == OP_MEM`——存储形式看
     reg 侧，其余仍看 rm 侧，既有行为不变。
- **验证**：`test_lang_asm` 三条存储 SAE 用例由「字节不符」转绿
  （`62 f3 7d 18` / `62 f3 7d 19`），`{rn-sae}` 由"静默接受"转为
  `does not accept embedded rounding`。NASM 3.02 对拍 76 例 0 差异；
  10 个历史对拍套件（C8 73、B4 105、B5 七片 85/71/87/141/46/87/101、
  FMA 461）全 0 差异，说明非存储形式的舍入路径未受影响；
  Debug/Release 215/215。
- **教训**：「装饰符位置」与「装饰符取值」是两套坐标，改写任一侧都要
  检查另一侧；`/s` 形式把目的与数据源分到 rm/reg 两侧，凡是按
  「`ops[0]` 即目的」推的代码在这种形式上都会错位。测试侧的教训：只测
  寄存器目的会漏掉内存目的那半——两者共用同一段校验，但 `dest_idx`
  与 `reg_idx` 的组合不同，只有都跑一遍才能确认。

## BUG-011 型号表 Intel 行自 Westmere 起全缺 `aes`，`cpu haswell` 编不出 `aesenc`

- **日期**：2026-11-17T18:00:27+08:00
- **类别**：数据（`tools/cpus.dat`）
- **现象**：`cpu haswell` 下 `aesenc xmm1, xmm2` 报
  `unsupported instruction 'aesenc'`（实际是能力门控拦住），而 Haswell
  及更早的 Westmere 起就有 AES-NI。D3 落数据行时暴露：`aes` 键在
  `[isa]` 里存在、AMD 型号行也写了，唯独 Intel 型号行一条都没写。
- **触发条件**：任何 Intel 型号名 + AES-NI 指令族。VAES 同理：Ice Lake
  客户端起、Zen 3 起支持，型号行同样缺 `vaes`。
- **根因**：`aes` 键当初作为"正交扩展"登记时只补了 AMD 型号行（Bulldozer
  起确实都支持），Intel 侧漏写；由于此前没有任何指令使用 `aes` 键，
  型号闭包缺这一位从未被任何测试触达。属「键存在但型号表未覆盖」的
  数据缺口，不是编码缺陷。
- **修复**：Intel 型号行补 `aes` 17 个（westmere 起，含 skylake-avx512/
  cascadelake/sapphirerapids）；补 `vaes` 7 个（icelake、tigerlake、
  alderlake、raptorlake、sapphirerapids、zen3、zen4）。Skylake-SP 与
  Cascade Lake 确实没有 VAES，不补。
- **验证**：`test_lang_asm` 新增 `cpu westmere`/`cpu haswell` 编
  `aesenc` 的正例与 `cpu haswell`/`cpu skylake-avx512`/`cpu cascadelake`/
  `cpu zen3` 编 `vaes*` 的反例；`cpu icelake`/`cpu zen4` 编 zmm 的正例。
  对拍脚本的 cpu 门控段 14 例全符合预期。
- **教训**：`[isa]` 新增键时**两处都要落**——数据行的 `feat` 与型号行的
  闭包；只写一侧时，指令能编（`cpu all` 下）却在真实型号名上编不出。
  检查手段：新增键后立刻用该键与一个代表型号各跑一条指令。

## BUG-012 SLDT/STR/SMSW 的 16 位形式不发射 `66`，与 32 位写法编出同一串字节

- **日期**：2026-11-18T01:20:00+08:00
- **类别**：编码（`src/lang_asm.c` 手写描述符编码器 `enc_desc_rm`）
- **现象**：`sldt ax` 编出 `0F 00 C0`，与 `sldt eax` 完全相同；`str ax`
  同样是 `0F 00 C8`（= `str ebx`）。iced-x86 1.22.0 把 `0F 00 C0` 解码为
  `sldt eax`，即实际写入 EAX、RAX 高 48 位被清零，而源码写的是 16 位
  目的。NASM 3.02 对 `sldt ax`/`str ax` 发 `66`（`66 0F 00 C0` /
  `66 0F 00 C8`），iced 解码为 `sldt ax`。
- **触发条件**：`sldt`/`str`/`smsw` 的 16 位寄存器形式（三者
  `allow_wide = true`，有 16/32/64 三种操作数大小）。`smsw ax` 编出
  `0F 01 E0`（= `smsw eax`），但 **NASM 也缺这个 `66`**；`smsw rax` 的
  `48 0F 01 E0` 反而比 NASM（丢 REX.W）正确。`lmsw`/`lldt`/`ltr`/
  `verr`/`verw` 只有 16 位操作数形式，不需要 `66`，行为正确。
- **根因**：`enc_desc_rm` 只按 `w == 8` 发射 REX.W，**没有** `w == 2` 时
  发射 `0x66` 的分支——手写路径把这三条指令当成「16 位是唯一宽度」的
  同族处理，但 SLDT/STR/SMSW 是操作数大小敏感的指令（SDM 的 r/m16、
  r/m32 与 REX.W 三种形式）。
- **修复**：未修复（待决策）。建议在寄存器分支按
  `w == 2 && 助记符存在 32 位形式` 发射 `0x66`；只对 SLDT/STR/SMSW 生效，
  不改 LM SW/LLDT/LTR/VERR/VERW。内存形式维持现状（两侧工具都不发
  `66`，iced 对 `0F 00 00` 同样解码为 `sldt [rax]`）。
- **影响面**：会改动 3 条既有字节断言（`sldt ax`、`str ax`、`smsw ax`
  在 `tests/unit/test_lang_asm.c` 的 `asm_ok` 期望值）与 `smsw ax` 相对
  NASM 的单侧差异说明，属用户可见的编码行为变更，按 AGENTS 需先获批。
- **教训**：手写编码器里「同一函数服务多条指令」时，宽度敏感度是逐条
  不同的（`allow_wide` 一个布尔不足以表达「有几档操作数大小、要不要
  `66`」）。这类差异只有拿 NASM + iced 逐宽度对拍才会暴露——E 批评估
  正是用「ax/eax/rax 三档同助记符」的对拍发现的。

## BUG-012 修复补记（TC-008，2026-11-18T07:04:30+08:00）

- **状态**：Fixed
- **修复**：`src/lang_asm.c` 的 `enc_desc_rm` 两处——（1）寄存器目的按
  「宽度 != 当前模式默认宽度」发射 `0x66`（`(w == 2 && bits != 16) ||
  (w == 4 && bits == 16)`，只在 `allow_wide` 的三条助记符上生效），
  `0x66` 发在 REX 之前；内存形式一律不发（宽度由操作码固定为 r/m16）。
  （2）新增守卫 `w == 8 && a->bits == 16`，报
  `64-bit operand is not available in 16-bit mode`。
- **比原记录多出来的那一半**：BUG-012 只记了 `bits 64` 的漏 `66`，
  修复时实测发现同一函数在 `bits 16` 反向也错——`sldt eax` 编成
  `0F 00 C0`（= `sldt ax`，32 位目的被降级）、`smsw rax` 编成
  `0F 01 E0`（= `smsw ax`，静默降级）。三条 `bits 16` 正例与三条负例
  已一并纳入 TC-008 的断言与 Golden。
- **刻意偏离 NASM**：`smsw ax` 在 `bits 64` 发 `66 0F 01 E0`，NASM 3.02
  漏发（编出的是 `smsw eax`）。决策与理由见 ADR-0011 §3，记录在
  `syntax-v0.1.md` §9.7 的偏离清单里。
- **验证**：`test_lang_asm` 6858 项（红阶段 12 条失败全部为字节差/诊断）；
  Golden `lang_desc_rm_prefix` 62 字节（bits 16 段 30 + bits 64 段 32），
  NASM 3.02 逐字节对拍（差异仅 `smsw` 两行，均为有意）、iced-x86 1.22.0
  按对应位宽反汇编逐条还原 18 条指令、`len` 之和等于两段长度；
  完整 ctest Debug/Release 均 228/228。
- **教训**：手写编码器里的「宽度来源」必须显式写成**双向**规则
  （宽度 > 默认要补前缀、宽度 < 默认也要补前缀），只写「64 位才发
  REX.W」等于默认了另外两种宽度都存在且默认正确。多个助记符共用一个
  函数时，`allow_wide` 这类布尔开关要参与前缀判断，否则只有 r/m16
  形式的 `lldt` 一族会被误加 `66`。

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
- **触发条件**：`bits 16` + 内存操作数**未写宽度前缀** + 该助记符的数据表
  里 `D64`（默认 64 位）形式排在同位宽的 16 位形式之前。当前命中的是
  `push m64`、`pop m64`、`jmp rm64`、`call rm64` 四行。
- **根因**：两段叠加。①匹配侧：`m64`/`rm64` 的 `mem_w` 表达的是「默认
  宽度」而不是「必须宽度」，所以宽度未定的裸内存操作数**匹配成功**；
  ②发射侧：`emit_gpr_form` 在 `width == 0 && f->d64` 时把宽度补成 8，
  随后 `a->bits == 16 && width == 8` 分支直接 `diag_error_at` +
  `return false`。`enc_insn_db` 里该路径是 `return emit_insn_form(...)`，
  发射阶段的失败**不会**回退去试后面的形式，因此数据表里排在后面的
  `push m16`/`pop m16` 永远轮不到。
- **修复**：`jmp`/`call` 已由 **TC-006** 修掉（新插 4 行 16 位近间接形式
  排在 `rm64` 之前，`B16` 限定仅在 `bits 16` 可选）。
  `push`/`pop` **仍未修**，两条候选：
  1. 数据侧：给 `push m16`/`pop m16` 加 `D16` 并把行序前移到 `m64` 之前；
     难点是 `bits 64` 下 `push word [rax]` 仍需走 `m16`（发 `66`），
     所以还得保留一条不带 `B16` 的路径，不能简单加 `B16`。
  2. 匹配侧：`bits 16` 下把「`D64` + 宽度未定的内存操作数」判为未匹配
     而不是匹配成功，让后面的 16 位形式自然接管。方向更正确，但改的是
     匹配/发射契约（L2，需 ADR），且会同时影响四条指令路径。
- **验证**：改前实测 `bits 16` + `push [bx]` → `64-bit operand is not
  available in 16-bit mode`，`push word [bx]` → `FF 37`；TC-006 之后
  `jmp [bx]` → `FF 27`、`call [bx]` → `FF 17`。`push`/`pop` 的裸写法仍红。
- **教训**：`D64`/`D16` 这类「默认宽度」形式在数据表里**有顺序依赖**——
  它比「必须宽度」的形式更容易先匹配，而发射阶段的硬失败又不回退。
  给同一助记符补窄位宽形式时，行序不是排版风格而是语义（INV-04
  「首匹配，行序即语义」），必须显式写进任务卡的设计方案。

## BUG-013 修复补记（TC-007，2026-11-18T06:32:43+08:00）

- **状态**：Fixed
- **修复**：`tools/insns.dat` 的 `push`/`pop` 各 2 行——`m64` 加 `B64`、
  `m16` 加 `D16`，行序不变。`bits 16` 下 `m64` 被 `B64` 挡掉，裸内存与
  `word` 都由 `m16` 接手（`D16` 补 16 位宽度，不发 `0x66`）；`bits 64`
  下裸内存仍由 `m64` 的 `D64` 先接走，只有显式 `word` 才落到 `m16` 并发
  `0x66`。C 源码与生成器零改动。
- **否决的「拆成两行」写法**：原计划拆成「`m16`+`D16`+`B16`」与
  「`m16`+`B64`」两行，被生成器直接拒绝——
  `form of 'push' with operand list 'm16' duplicates line 1761 (ambiguous:
  identical signature and immediate)`。**重复行检查只看「操作数签名 +
  立即数码」，不看 `B16`/`B64`/`D16`/`D64`**，同一助记符不能有两条同类型
  词的行。这反过来逼出了更短的解：用模式门控分工，不拆行。
- **验证**：`bits 16` 的 `push [bx]`=`FF 37`、`pop [bx]`=`8F 07`、
  `push [0x1234]`=`FF 36 34 12`、`push es:[bx]`=`26 FF 37`；
  `bits 64` 七条基线字节零变化；NASM 3.02 对拍 26/27 逐字节相同
  （唯一不同是 `push word 0x1234`——宽度前缀不允许修饰立即数，属既有
  刻意规则）；`test_lang_asm` 6822 项、Golden `lang_push_pop_16`。
- **教训（新增）**：`insns.dat` 的「同签名多行」只能靠**类型词或立即数
  后缀**区分，不能靠模式标志（`B16`/`B64`/`D16`/`D64`）区分——
  后者的组合要写在**同一行**的 GPR 标志位上。判断「要不要拆行」时先查
  `gen_insn_tables.py` 的重复行检查，别先改数据再撞。

## BUG-014 64 位模式仍接受段寄存器 `push`/`pop`（`push es` 编出 `06`）

- **日期**：2026-11-18T06:32:43+08:00
- **类别**：编码（数据表 `FIXED` 行缺模式限定；生成器 `FIXED` 语法不支持）
- **现象**：`bits 64` 下 `push es`/`pop es`/`push cs`/`pop ss`/`push ds`/
  `pop ds` 全部编出单字节（`06`/`07`/`0E`/`17`/`1E`/`1F`），而 NASM 3.02
  对六条全部报 `instruction not supported in 64-bit mode`。64 位模式只剩
  `push fs`/`push gs`（`0F A0`/`0F A8`）与 `pop fs`/`pop gs` 合法，而这两个
  段寄存器 tatum 尚未支持。
- **触发条件**：`bits 64` + `push`/`pop` + `es`/`cs`/`ss`/`ds`。
- **根因**：`tools/insns.dat` 的六行是 `FIXED.06`/`FIXED.07`/…，无模式限定；
  而 `FIXED` 规格的编码串只认 `o16`/`o32`/`m64` 三个前缀
  （`ENC_FIXED_RE`），没有 `B16`/`B64` 这类模式限定，所以「只在 16 位
  可用」这个事实在当前数据层表达不出来。`bits 32` 落地后这三条还要在
  32 位模式放行，届时 `B16` 也不够用，得改成「仅 64 位禁用」。
- **修复**：已修复（2026-11-18，TC-014 / ADR-0014，提交 `3d2ef0e`）。按候选 2
  落地，限定词定名 `FIXED.n64.*`：`ENC_FIXED_RE` 的前缀组加 `n64`，
  `InsnForm` 增 `n64` 字段，七行改成 `FIXED.n64.06`/`.07`/`.0E`/`.16`/
  `.17`/`.1E`/`.1F`（补上原文漏记的 `push ss`），`emit_insn_form` 在
  `only64` 旁报 `instruction '%s' is not available in 64-bit mode`。
  判据是 `bits == 64` 而不是「列出 16 与 32」——`bits 32`（G4）落地后
  七条天然放行，不必再改这里。
- **验证**：`bits 64` 七条全部报错；`bits 16` 仍是 `06`/`07`/`0E`/`16`/
  `17`/`1E`/`1F`（`test_lang_asm` 逐条断言）；`push fs`/`push gs` 仍报
  `undefined symbol`，属另一条（`fs`/`gs` 未登记为寄存器）。
- **验证（改前）**：`bits 64` + 上述六条 → tatum 编出单字节、NASM 报错；
  实测（2026-11-18，`temp/build-v2`，commit `cdb4c16` 之后）。
- **教训**：`FIXED` 规格是唯一没有模式门控能力的编码类——凡「某模式
  下非法」的单字节指令都会被它静默放行。补 `bits 16` 的段寄存器写法时
  只验证了 16 位侧，没回头验证 64 位侧，是这次漏检的直接原因。

## BUG-015 NASM 3.02 的两个编码缺陷：`smsw` 漏发 `0x66`、描述符族 64 位形式丢 `REX.W`

- **日期**：2026-11-18T07:10:30+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，`nasm -v` 报
  `NASM version 3.02 compiled on Jun 28 2026`）——**不是本仓代码缺陷**。
  登记它的理由是：对拍基线自身不可靠，会让后续判定站错边。
- **现象**（除标注外均为 `bits 64`）：
  1. `smsw ax` 编出 `0F 01 E0`。该串在 64 位下是 `smsw eax`（iced 解码
     可证），即源码写 16 位、产物换成 32 位目的；`smsw ax`/`smsw eax`/
     `smsw rax` 三条**编出完全相同的三个字节**。同一缺陷在 `bits 32` 下
     同样存在（`smsw ax` → `0F 01 E0`，即 `smsw eax`）。
  2. `sldt rax` 编出 `0F 00 C0`（无 `REX.W`），iced 解码为 `sldt eax`；
     `smsw rax` 同理编出 `0F 01 E0`（`smsw eax`）。两条都是**静默降级**，
     不是报错。
  3. 同族的 16 位形式反而是对的：`sldt ax` = `66 0F 00 C0`、`str ax` =
     `66 0F 00 C8`（16/32/64 三种位宽都对）——说明缺陷是**局部**的，不是
     「整族都不发 `66`」。
  4. 内存形式也正确：`smsw word [rax]` 与 `smsw [rax]` 都是 `0F 01 20`
     （SDM：SMSW 的 m16 与操作数大小无关，永远不编 32/64 位宽度）。
  5. 以上全部**无告警**，`-w+all` 也 exit 0；而 `lmsw rax`、
     `smsw dword [rax]` 会报 error（`invalid combination of opcode and
     operands` / `invalid operand sizes for instruction`），可见校验只在
     部分路径上。
- **触发条件 / 复现**：
  ```
  printf 'bits 64\nsmsw ax\nsmsw eax\nsmsw rax\nsldt rax\n' > n.asm
  nasm -w+all -f bin -o n.bin n.asm && od -An -tx1 -v n.bin
  # 0f 01 e0 0f 01 e0 0f 01 e0 0f 00 c0
  ```
  逐条对照（`bits 64`；NASM 与 tatum 均本机实测，字节由 iced-x86 1.22.0
  按 64 位解码判定）：

  | 源码 | NASM 3.02 | iced 解码 | tatum | 判定 |
  | --- | --- | --- | --- | --- |
  | `sldt ax` | `66 0F 00 C0` | `sldt ax` | 同 | 一致 |
  | `smsw ax` | `0F 01 E0` | `smsw eax` | `66 0F 01 E0`（`smsw ax`） | NASM 错 |
  | `smsw eax` | `0F 01 E0` | `smsw eax` | 同 | 一致 |
  | `sldt rax` | `0F 00 C0` | `sldt eax` | `48 0F 00 C0`（`sldt rax`） | NASM 错 |
  | `smsw rax` | `0F 01 E0` | `smsw eax` | `48 0F 01 E0`（`smsw rax`） | NASM 错 |
  | `smsw word [rax]` | `0F 01 20` | `smsw word [rax]` | 同 | 一致 |
  | `lldt rax` | `0F 00 D0` | `lldt ax` | 报错 | 口径差异（见下） |
- **根因**：第三方实现，未读 NASM 源码定位。从字节看，`0F 01 /4`（`smsw`）
  与 `0F 00`（`sldt`/`str`）的编码路径都没有按「操作数宽度 ≠ 模式默认
  宽度」发 `0x66`，也没有为 64 位目的置 `REX.W`；而 `sldt`/`str` 的
  16 位形式有 `66`，说明两条路径的实现不一致。历史线索：NASM 邮件列表
  2003 年已有「`SMSW eax` 与 `SMSW ax` 编码是否相同」的争论，结论是靠
  `0x66` 区分——与当前行为对照，可见这是长期漏检而非新回归。
- **修复**：**不修**（第三方工具，本仓无权也无必要）。处置方式是把 S-02
  钉死在「仅作对拍，不作标准」：
  - 本项目按 SDM + iced-x86 判定实现。ADR-0011 决策 3 已把 `smsw ax`
    发 `66`、`smsw rax` 保留 `REX.W` 写成**刻意偏离**，记入
    `docs/syntax-v0.1.md` §9.7（TC-008 已 Done）；本轮补记 `sldt rax`
    也属同一条偏离。
  - `docs/reference/sources.md` 的 S-02 行与 §3「关键结论摘录」各加一条
    指针，避免后来者再按 NASM 行为「修正」tatum。
- **附带观察（不判缺陷，只记口径差异）**：`lldt rax`/`ltr rax`/`verr rax`/
  `verw rax` NASM 全部接受，并编成 r/m16 形式（`lldt rax` = `0F 00 D0`，
  iced 解码 `lldt ax`）。SDM 里这四条没有 r/m64 形式，tatum 选择报
  `'lldt' requires a 16-bit register`。这是**严格性差异**，不是缺陷；
  不要因为「NASM 能编」就去放宽。
- **验证**：NASM 3.02（本机 `~/AppData/Local/Programs/NASM`）在
  `bits 16`/`bits 32`/`bits 64` 三种位宽下逐条实测；字节差一律用
  iced-x86 1.22.0 按对应位宽解码判责；tatum 侧字节取自
  `temp/build-v2/bin/Debug/tatum.exe --frontend lang`（TC-008 收口后，
  `b85f771`）。复现脚本留在 `temp/nasmbug/`（gitignored）。
- **教训**：
  1. **对拍出现字节差，先判责再动代码**。判责手段是「按对应位宽解码
     回读 + SDM 编码表」，不是「哪边看着合理就信哪边」。本轮 NASM 是
     错的一方——照它的字节改，等于把「写 16 位实际写 32 位」抄进本仓。
  2. NASM 的缺陷是**局部**的（`sldt`/`str` 的 16 位形式对、内存形式
     全对），不能因一处不可信就否定整批对拍；正确做法是给每个差异标
     「谁错、依据什么」，写进偏离清单，而不是笼统地说「NASM 不可靠」。
  3. 验收判据里不能出现「与 NASM 一致」这种措辞，只能是「与 SDM 一致、
     且解码回读能还原源码写法」。S-02 的可信度写的是「高（仅作对拍，
     不作标准）」，本条就是那句话的具体兑现。

## BUG-016 16 位模式下合法的 disp16（0x8000–0xFFFF）被拒，逼出会算错地址的绕法

- **日期**：2026-11-18T09:20:00+08:00
- **类别**：本仓代码缺陷（`src/lang_asm.c` 的 16 位内存操作数分析）
- **现象**：`bits 16` 下内存操作数的 16 位位移按**有符号**校验，导致
  `0x8000`–`0xFFFF` 一律报 `displacement 59510 out of range for disp16`。
  这些值在 16 位模式完全合法——disp16 是 16 位数，`0xE876` 与 `-0x178A`
  是同一串字节 `76 E8`。
  ```
  printf 'bits 16\norg 0xE000\nmov al, cs:[si+M7]\nM7:\n' > t.tasm
  tatum --no-config --frontend lang -f bin -o t.bin t.tasm
  # error: displacement 59510 out of range for disp16
  ```
  NASM 3.02 对同一源码编出 `2E 8A 84 76 E8`（disp16 = `0xE876`），不报错；
  SDM 的 ModRM 表里 disp16 是无符号 16 位字段，没有「必须 ≤ 0x7FFF」之说。
- **根因**：`lang_asm.c` 的 16 位分支用 `value_fits(v, 16, true)`
  （`signed_only=true`，合法域 `[-0x8000, 0x7FFF]`）。32 位分支用
  `value_fits(v, 32, true)` 是同一类问题，只是当前没有触发样本。
- **危害不止报错**：这个限制会**逼出错误的绕法**。IBM 5150 BIOS 移植里，
  表寻址写成 `cs:[SI+OFFSET M7]`（`M7` 在 `F000:E876`），因为 tatum 拒收
  `0xE876`，移植脚本改成 `cs:[SI+M7-0xE000]` —— 编出来的位移是 `0x0876`，
  **比正确地址少 `0xE000`**，而汇编器一声不响。6 处受影响（`INT 10h` 的
  模式表 `M5`/`M6`/`M7`、中断向量遍历 `M1`/`K7X`、`V1`），全部落在关键
  路径。发现途径是 `tools/bios-port/verify_rom.py` 的语义级对拍（它把
  `cs:[di-1776h]` 与 `cs:[di+876h]` 判为不等），逐条 zip 的字节比对反而
  看不出来。
- **修复**：16 位位移的合法域改为「有符号或无符号 16 位」，即
  `[-0x8000, 0xFFFF]`（`disp_fits()`，只用于「整个字段原样写入」的位置；
  disp8 与立即数仍走 `value_fits(..., true)`，因为它们要按符号扩展语义
  判宽）。**32 位的同类问题不在本次修**：`bits 32` 在 tatum 里尚未实现
  （`error: 32-bit output is not implemented yet`），没有样本可验证，推迟到
  G4 与 32 位后端一起做（TC-011 的偏离项已记录）。
- **验证**：`test_lang_asm` 增正负例（`cs:[si+0xE876]` 出 `76 E8`、
  `[di-0x1776]` 出 `8A E8`、`0x10000` 仍报错）；`nasm_diff` 增三条对拍；
  BIOS 移植去掉 `-0xE000` 后重新生成并跑 `verify_rom.py`（语义差异降到 0）。
- **教训**：
  1. **「拒绝合法输入」会诱导出错误的绕法**，而绕法一旦固化进产物就不再
     报错。范围校验先问「单位是位数还是数值符号」，不要默认 signed。
  2. 只有语义级比对能定位这类问题：字节级只能报「同长异写」，`89`/`8B`
     那种方向位噪声会把 6 处地址错完全淹掉。

## BUG-016 修复补记（TC-011，2026-11-18T09:26:27+08:00）

- **状态**：Fixed（提交 `98d7ebb`）
- **修复**：`src/lang_asm.c` 在 `value_fits` 之后新增
  `disp_fits(v, bits) = value_fits(v, bits, true) || value_fits(v, bits,
  false)`，16 位位移校查处改用它。**不动 `value_fits` 本身**——`disp8` 要
  按符号扩展、立即数要按值域定编码宽度，两者的「signed」是语义而不是疏忽。
  32 位的同类放宽**未做**：`bits 32` 在 tatum 里尚未实现（G4），改完没有
  任何用例能验证。
- **否决的写法**：在表达式层把超范围值折算成有符号（`v - 0x10000`）——
  会连带改变 `dw 0xE876`、`mov ax, 0xE876` 这类**数据**的求值结果，破坏
  「立即数保持无符号」的既有行为，影响面远大于本缺陷。
- **验证**：`test_lang_asm` 红 `1 of 6973 checks failed` → 绿 6974 项；
  `nasm_diff_8086` 292 例（`mismatch` 0）；`iced_check_8086` 通过；
  `ctest -C Debug|Release` 均 231/231；IBM 5150 BIOS 删掉 `-0xE000` 绕法后
  重跑 `tools/bios-port/verify_rom.py`，**语义差异 0 组**。
- **教训（新增）**：
  1. 差异判据不要留人为容差。漂移（原始偏移 − 产物偏移）随地址**单调
     不减**，落在两个对齐点之间的地址其漂移必在两点之间——用区间判定
     既严格又可审计；`--tolerance` 那种旋钮一加上就会掩盖真问题。
  2. **数据区会把漂移表带歪**：两侧各自把数据表当指令解码后会「恰好对齐」
     出 7、22 这种离谱漂移，建表前必须凭清单的 `db`/`dw`/`resb` 行剔除。


## BUG-017 `PROC FAR` 里的裸 `RET n` 被编成近返回（`C2` 而非 `CA`）

- **日期**：2026-11-18T09:21:47+08:00
- **类别**：移植侧缺陷（`tools/bios-port/masm2tatum.py`），不是 tatum 编码器的问题
- **现象**：IBM 5150 BIOS 里三处 `RET 2 / THROW AWAY FLAGS` 在原始 ROM 中是
  `CA 02 00`（`retf 2`），翻译后编成 `C2 02 00`（`ret 2`）。栈上少弹了一个
  CS，中断处理返回即炸。
  ```
  # 原始 ROM          tatum 产物
  CA 02 00            C2 02 00        ; KEYBOARD_IO / DISKETTE_IO / CASSETTE_IO 三处
  ```
- **根因**：MASM 的 `RET` 是**近返回还是远返回由所在过程的 `FAR`/`NEAR` 属性
  决定**，源码本身看不出来。tatum 没有过程概念，翻译器又是逐行直译，于是
  `RET 2` 落到默认的近返回形式 `C2`。
- **修复**：`masm2tatum.py` 第二趟发射时维护 `proc_far` 栈（`PROC` 入栈、
  `ENDP` 出栈，依据 `PROC FAR` 的 `FAR` 关键字），栈顶为真时把 `ret` 改写成
  `retf`。修完后源码里「`PROC FAR` 内的裸 `RET`」共 3 处，与原始 ROM 的
  3 个 `CA` 字节一一对应，没有遗漏也没有多改。
- **验证**：`verify_rom.py` 的结构差异从 26 段降到 8 段（另 15 段在数据区），
  剩余 8 段 = 6 个 1981 汇编器插入的 `nop` + 2 个 `xlat` 等价替换。
- **教训**：
  1. **汇编器的默认值可能来自上下文，而不是助记符本身**。`RET`、`CALL`、
     `MOV` 的字面形都在源码里，但宽度/远近由 `PROC`/`ASSUME`/字段类型隐式
     决定。逐行直译的老汇编源码，必须先找齐这些「上下文默认值」。
  2. 差异是「一个字节的 opcode 变化」（`C2`/`CA`）时，字节级比对只会报
     「同长异写」，语义级对拍才能点出 `ret` 与 `retf` 的区别。

## BUG-018 段超越写在无内存操作数的指令上，被当成标签定义

- **日期**：2026-11-18T09:21:47+08:00
- **类别**：本仓代码缺陷（`lang` 前端语句识别）
- **现象**：`cs: xlatb` 编出 `D7`，**段前缀静默丢失**（NASM 3.02 编 `2E D7`）；
  换成自带内存操作数的指令（`cs: lodsb`）则直接报错，而且报的是不相干的
  `duplicate symbol 'cs'`：
  ```
  bits 16
      cs: xlatb
      cs: lodsb
  # error: duplicate symbol 'cs'（第 3 行），note: previous definition ... （第 2 行）
  ```
- **根因**：`<段>:` 只在「后面跟着内存操作数」时被识别成段超越；后跟
  `xlatb`/`lodsb` 这类**无操作数**指令时，前半句被当成 `cs` 标签定义
  （`cs:` 定义了一个叫 `cs` 的标签，`xlatb` 是标签后的第一条语句），
  段前缀因此消失。`xlatb` 之所以不报 `duplicate symbol` 只是因为源码里只
  写了一次 `cs:`。
- **危害**：`2E D7` 与 `D7` 差一个 CS 段超越，`XLAT` 会去读 DS 而不是 CS。
  IBM 5150 BIOS 的 `XLAT CS:K11`/`XLAT CS:K9` 正好用这个写法，移植脚本只能
  改写成语义等价但多 1 字节的 `mov al, cs:[bx]`（`2E 8A 07`）。
- **状态**：未修。属前端语句识别，改动落在 `lang_lex/lang_asm` 的「标签 vs
  段前缀」判定，需要单独开卡（黄区）。当前影响被移植侧的等价替换兜住，
  ROM 语义不受影响。
- **追记（2026-11-18T09:52 复核，订正上文的对照数据）**：
  1. **`cs: xlatb` 不是任何一家的合法写法**。NASM 3.02 对它报
     `instruction expected, found ':'`；上文说的 `2E D7` 是 NASM 对
     **`cs xlatb`**（无冒号的前缀词形式）的输出，被错挂到带冒号的写法上了。
     MASM 的写法是 `XLAT CS:表名`——段超越挂在**可选的表操作数**上，
     1981 年的汇编器据此编出 `2E D7`，原始 ROM 的这两个字节可证。
     另两点实测：NASM 也接受**方括号内**的 `mov al, [cs:bx]`（`2E 8A 07`，
     tatum 按 ADR-0009 §3 刻意拒绝）；前缀词可以**独占一行**（`cs` 换行
     `xlatb`），字节与 `cs xlatb` 完全相同（`2E D7`），风险在于孤立前缀会
     粘到后面任意字节上，而不是「不同义」。
     三种写法对照：
     ```
                  NASM 3.02              MASM (1981)          tatum
     xlatb        D7                     XLAT → D7            D7
     cs xlatb     2E D7                  （不支持前缀语句）   报错 unsupported instruction 'cs'
     cs: xlatb    报错 instruction       不适用               静默编 D7（cs: 当标签定义）
                  expected, found ':'
     XLAT CS:表   语法不同               2E D7                报错（xlat 期望 0 操作数）
     mov al,cs:[bx] 2E 8A 07             等价                2E 8A 07
     ```
  2. 因此缺陷性质应记为「**非法输入被静默接受**」，而不是「不支持某种
     写法」：`<标识符>:` 在语句开头无条件当标签定义，**不校验名字是否与
     寄存器/关键字冲突**（`ax:`/`bx:`/`cs:`/`ds:` 四例 NASM 全部拒绝，
     tatum 全部接受、不报错、不产生字节）。更糟的是这个 `cs` 标签**永远
     无法被引用**——操作数位置的 `cs` 仍解析为段寄存器（`jmp cs` 报
     `must be an immediate operand`，`[cs]` 报地址寄存器非法）。
  3. 「无内存操作数的指令没有段超越表达方式」是**另一个问题**（能力缺口，
     不是本条）：NASM 走前缀词，MASM 走文档操作数。tatum 的段超越契约是
     「写在方括号外、紧跟内存操作数」，且 §9.7 与 ADR-0009 §3 已**刻意
     否决**前缀语句 `es mov ax, [bx]`——所以这条路属既定设计，不是漏实现；
     要扩展须另开 ADR。
  4. 建议拆成两件事：**(a) 缺陷，可直接开卡**——标签定义处拒绝寄存器名与
     关键字，报「标签名不能是寄存器」；**(b) 能力，需 ADR**——为 `xlat`/
     串指令提供段超越，形态在「MASM 式文档操作数」与「NASM 式前缀词」
     之间选，后者要推翻 ADR-0009 §3 的否决。

- **追记（2026-11-18T10:20 处置，问题 (b) 已解决、问题 (a) 仍开放）**：
  - **(b) 能力缺口已消**：ADR-0013 + TC-012 落定「段前缀词」——
    `es`/`cs`/`ss`/`ds` 作语句首词、与 `rep`/`lock` 同层，可作用于
    `xlat`/`xlatb`、`lods*`、`movs*`、`cmps*`（源操作数）。`cs xlatb` 现在
    编 `2E D7`，与 NASM 的 `cs xlatb`、MASM 的 `XLAT CS:表` 三方一致；
    `stos*`/`scas*` 因 ES 段不可超越而报错（刻意比 NASM 严）。上一段说的
    「要推翻 ADR-0009 §3 的否决」实测不必：ADR-0009 §3 否的是**跨语句**
    前缀（`#repeat` 展开后「下一条」不可判定），同语句前缀词有 `rep`
    /`lock` 在先，不冲突。ADR-0013 因此只**收窄** ADR-0009 §2(1) 的适用
    范围，并把对 `es mov ax, [bx]` 的否决理由改写为「同一件事不给两种
    写法」（原理由已被 `rep`/`lock` 的先例推翻）。
  - **(a) 缺陷仍开放**：`cs:`/`ax:`/`mov:` 这类带冒号的非法标签定义依旧
    静默通过，`cs: xlatb` 仍然编出 `D7`（丢前缀）。修法：标签定义处校验
    名字，命中寄存器/关键字/助记符即报错。**未修的原因是它属另一类改动
    （语句识别），按「一张卡一个模块一类改动」分开走**，开卡后补。
  - 对 IBM 5150 移植的影响：翻译器可把 `XLAT CS:表` 直译成 `cs xlatb`，
    去掉 `mov al, cs:[bx]` 兜底，产物那两处与原始 ROM 的 `2E D7` 逐字节
    对齐（详见 TC-013）。
- **追记（2026-11-18T11:55 处置，问题 (a) 已解决）**：ADR-0015 + TC-015 在标签
  定义处加了校验（提交 `3d2ef0e`）。拒绝集合比上一段建议的更窄——判据是
  「这个名字在**操作数位置**会不会被优先解释成别的东西」，只有三个来源：
  寄存器表命中（`ax`/`al`/`rax`/`es`/`cs`/`ss`/`ds`/`xmm0`/`st` …）、宽度词
  命中（`byte`/`word`/`dword`/`qword`/`tword`）、字面量 `st`。诊断两条：
  `label name 'cs' is a register` 与 `label name 'byte' is a size specifier`。
  实测推翻了上一段「命中助记符即拒」的建议：把 30 余个保留词逐个定义成标签
  再 `jmp` 回引，`mov:`/`org:`/`bits:`/`cpu:`/`align:`/`section:`/`db`–`dq`/
  `resb:`/`far:`/`near:`/`short:`/`strict:`/`rel:`/`rep:`/`lock:` **全部**
  编出 `90 EB FD`——标签可达，与操作数位置毫无冲突；局部 `.ax:`/`.cs:` 同样
  可达（`90 90 EB FD`，NASM 3.02 一致）。拒绝它们只会造出比 NASM 更严、且
  无人受益的差异，故一律放行。
  现在 `cs: xlatb` 报 `label name 'cs' is a register`，不再静默编出 `D7`；
  `cs xlatb`（`2E D7`）与段超越 `mov ax, cs:[si]`（`2E 8B 04`）零变化。

## BUG-019 `bits 64` 下 `mov r16, sreg` 少发 `66`、`mov r32, sreg` 被编成写段寄存器

- **日期**：2026-11-18T12:35:00+08:00
- **类别**：编码（`mov r/m16, sreg` 与 `mov sreg, r/m16` 的模式与位宽解析）
- **发现**：TC-017 实测 `bits 64` + `mov ax, fs` 时与 NASM 不一致，追查发现
  `es`/`cs`/`ss`/`ds` 同样中招——**与 fs/gs 无关，是既有缺陷**。
- **现象**（`bits 64`，NASM 3.02 对照）：

  | 源码 | tatum | NASM | 差异 |
  | --- | --- | --- | --- |
  | `mov ax, es` | `8C C0` | `66 8C C0` | 少 `66`：64 位模式默认 32 位操作数，`8C C0` 实为 `mov eax, es` |
  | `mov ax, fs` | `8C E0` | `66 8C E0` | 同上 |
  | `mov eax, es` | `8E C0` | `8C C0` | **方向错**：编成了 `mov es, eax`（写段寄存器而非读） |
  | `mov es, ax` | `8E C0` | `8E C0` | 一致 |
  | `mov es, eax` | `8E C0` | `8E C0` | 一致 |

- **根因（初判，待确认）**：`tools/insns.dat` 只有两行——
  `mov r16/m16,sreg GPR.N66.NONE:8C/s` 与 `mov sreg,r16/m16 GPR.N66.NONE:8E/r`。
  `r16/m16` 只覆盖 16 位寄存器，`mov eax, es`（gpr32）没有对应形式；
  而它在 64 位模式下**没有报错**，反而落到 `8E` 行产出写段寄存器的字节，
  说明匹配阶段对该组合有回退路径需要一并查。`N66` 的语义是「不发 66」，
  在 16 位模式下正确（`mov ax, es` = `8C C0`），但在 64 位模式下这条
  形式**需要** `66`——同一个标志在两种模式下含义相反。
- **影响**：`bits 64` 里 `mov r16, sreg` 静默编成 32 位读、`mov r32, sreg`
  静默编成写段寄存器。两者都不会报错，属静默错码。16 位模式不受影响
  （`mov ax, es` = `8C C0`，TC-017 之前与之后都正确）。
- **修复**：未修复。候选：
  1. 新增 `mov r32/m32, sreg`（`8C/s`，无 `66`）与 `mov r64, sreg`
     （`8C/s` + REX.W）两行，`N66` 只保留给 16 位行；
  2. 给 `r16/m16` 类型词按 `bits` 拆成 `B16`/`B64` 两组形式（`bits 16`
     不发 `66`、`bits 64` 发 `66`），与 `push imm` 的既有做法一致。
  倾向 2：一行一个模式，符合 `guide-add-instruction.md` 第 48 条。
- **验证**：`bits 64` + 上表五个写法，实测（2026-11-18，`temp/build-v2`）。
  该缺陷与 TC-016/TC-017 无关：本次未触碰 `mov r16/m16, sreg` 与
  `mov sreg, r16/m16` 两行数据、`no66` 的发射逻辑与 `r16/m16` 类型词，
  是在 TC-017 对照 NASM 时连带发现的。

## BUG-019 修复补记（TC-018，2026-11-18T21:10:00+08:00）

> append-only：上文不改写，本条只订正与补完。两条候选都未采用，实际修法
> 在第三条里——上文「倾向 2」的结论被 ADR-0018 §5 否决。

- **订正上文现象表（两处）**：
  1. 「`mov eax, es` → `8E C0`，**方向错**：编成了 `mov es, eax`」**是测量
     假象，不是缺陷**。复现脚本复用同一个输出文件，`mov eax, es` 编译失败
     （`rc != 0`）时 `t.bin` 保留了上一例 `mov es, eax` 的 `8E C0`，看起来像
     「编出了写段寄存器的字节」。逐例独立目录重测后确认它实际报
     `operand 2 of 'mov' must be a 16/32/64-bit general register`。
     **教训**：探针必须每例独立目录（或先删输出文件），否则失败例会继承
     前例字节——这与 `--frontend lang` 漏写那次是同一类陷阱。
  2. 补两条上文漏记的现象（同为 `bits 64`）：
     `mov word [rax], es` tatum 与 NASM 3.02 **都**给 `8C 00`（两实现同错，
     应为 `66 8C 00`）；`mov rax, es` NASM 给 `8C C0`，缺 `REX.W`
     （BUG-015 家族的 NASM 侧缺陷，判据按 SDM 取 `48 8C C0`）。
- **根因（已确认，ADR-0018 §1.3）**：`emit_gpr_form` 的 `0x66` 判据本身
  已经是模式感知的 `width == 2 && !no66 && a->bits != 16`——「`bits 16`
  不发 `66`」已由 `a->bits != 16` 守卫承担。`N66` 在 `8C` 行是**重复抑制**：
  `bits 16` 多余、`bits 64` 有害；而在 `8E` 行正确且必要（只取低 16 位，
  位宽不改变编码）。**同一标志在两条行上正确取值相反**才是真根因。
  上文猜的「匹配阶段有回退路径」不存在。
  判据另用 iced-x86 交叉确认：`8C C0` = `MOV_rm32_Sreg`（288）、
  `66 8C C0` = `MOV_rm16_Sreg`（287）、`48 8C C0` = `MOV_rm64_Sreg`（289）。
- **修复（ADR-0018 D1）**：`8C` 行删 `N66` → `mov r16/m16,sreg
  GPR.NONE:8C/s`；`8E` 行保留 `N66`，并在 `insns.dat` 注释与 ADR 里写明
  「两行含义相反，改前先读 ADR-0018，不要统一清理掉」。**未改
  `src/lang_asm.c`**，类型词与形式数不变（75 / 2213 / 1042）。
  - `bits 16` 零变化（守卫接管）：`mov ax, es` 仍 `8C C0`、
    `mov word [bx], es` 仍 `8C 07`。
  - `bits 64`：`mov ax, es` = `66 8C C0`、`mov ax, fs` = `66 8C E0`、
    `mov word [rax], es` = `66 8C 00`。
  - **连带行为变化**：裸内存 `mov [rax], es` 由 `8C 00` 变 `66 8C 00`。
    新行为与全仓惯例一致（`mov [rax], ax` = `66 89 00`——裸内存宽度取
    类型词的 `m16`）；旧 `8C 00` 是 `N66` 掩盖宽度推导的巧合结果。
  - **未修完**：`mov eax, es` / `mov rax, es` / `mov es, eax` /
    `mov es, rax` 仍报错（ADR-0018 D3/D4 经用户决定推迟，判据冻结在
    TC-018「推迟项」表，后续开卡直接取用）。
- **验证**（2026-11-18，`temp/build-v2`）：`test_lang_asm` **7280** 项全过
  （新增 22 条断言）；`nasm_diff_8086` 303 例 0 mismatch；
  `iced_check_8086` 276 例核对 0 mismatch；ctest Debug **232/232**、
  Release **232/232**；四道文档门禁全绿。
- **状态**：静默错码部分**已修复**；缺形式部分**已推迟**（ADR-0018 D3/D4）。
  跟踪：TC-018、ADR-0018。

## BUG-020 `jcxz` 在 32/64 位模式编成别的助记符（静默错码）

- **类别**：代码缺陷（编码错误，静默）
- **日期**：2026-11-19T00:40:00+08:00
- **现象**：`jcxz` 的数据行是 `BR.sjmp:E3`，不带任何地址尺寸信息。
  `E3` 数哪个计数寄存器**由地址尺寸决定**，于是：
  | 模式 | tatum | NASM 3.02 | `E3` 在该模式的真身 |
  | --- | --- | --- | --- |
  | `bits 16` | `E3` | `E3` | JCXZ（对） |
  | `bits 32` | `E3` | `67 E3` | **JECXZ**（错） |
  | `bits 64` | `E3` | 报错 | **JRCXZ**（错） |
  `jecxz`/`jrcxz` 两个助记符则完全不存在（`unsupported instruction`）。
- **触发条件**：任何非 16 位模式下的 `jcxz`。
- **根因**：`BR.sjmp` 只表达「只有 rel8 形式、不参与松弛」，没有表达
  「计数寄存器宽度固定」的字段；ADR-0021/ADR-0023 的地址尺寸判据都以
  「有内存操作数」为前提（`mem_addr_bits`），无操作数的分支指令推不出。
  16 位模式恰是默认值，所以一直没暴露。
- **修复**（TC-024 / ADR-0024 §7.1）：`ENC_BR_RE` 加可选限定
  `BR.A16|A32|A64.sjmp:<opc>`，`InsnForm.ia`（0 = 随模式）在
  `emit_branch_form` 里按 `ia != mode_addr_bits(a)` 发 `0x67`；
  `ia == 16` 在 `bits 64` 拒绝、`ia == 64` 在非 64 位拒绝。数据行：
  `jcxz` 加 `A16`，新增 `jecxz`（`A32`，i386）与 `jrcxz`（`A64`）。
  `loop`/`loope`/`loopne` 不带限定——它们恒数默认尺寸的寄存器。
- **验证**：12 组合（4 助记符 × 3 模式）与 NASM 3.02 逐字节一致，
  其中 `bits 64` 的 `jcxz` 与 `bits 16/32` 的 `jrcxz` 两侧都报错；
  `test_lang_asm` 新增 7 条断言；`bits 16` 的 `jcxz` 字节不变。
- **教训**：「只有 rel8 的分支」不等于「模式无关的编码」。地址尺寸与
  操作数尺寸是两套默认值，凡是**名字里带寄存器**的隐式操作数
  （`jcxz`/`jecxz`/`jrcxz`、`movs`/`cmps` 那类隐式 DS:SI），
  都要单独判「宽度从哪来」。

## BUG-021 助记符的唯一形式被模式门控排除时，静默零字节输出

- **类别**：代码缺陷（诊断缺失 + 零字节输出，静默）
- **日期**：2026-11-19T00:55:00+08:00
- **现象**：
  | 写法 | 修复前 | 应为 |
  | --- | --- | --- |
  | `bits 32` + `les ax, [bx]` | rc=0，输出只有 `67` | 报错 |
  | `bits 64` + `les ax, [rax]` | rc=0，输出为空 | 报错 |
  即语句既没编出指令，也没报错，`rc` 还是 0。
- **触发条件**：某助记符的**全部**形式都被模式门控（`B16`/`B32`/`B64`/
  `n64`）在匹配阶段排除，且源码操作数个数与形式相同。
- **根因**：`enc_insn_db` 在所有形式落空后调
  `expect_nops(a, d->mn, ol->n, INSN_FORMS[d->first_form].nops, ...)`；
  该函数在 `got == want` 时直接返回 `true`（它的职责只是报「操作数个数
  不对」）。同一坑此前只在**装饰符**路径被发现并加了守卫（源码里那段
  注释即为此），模式门控路径没覆盖。
- **修复**（TC-024）：匹配循环记 `mode_skip`，在 `best_pos < 0` 且
  `same_nops` 时报 `instruction '%s' is not available in %d-bit mode`。
- **验证**：`bits 32`/`bits 64` 的 `les`/`lds` 现在都报错；
  `bits 64` 的 `pusha` 文案不变（FIXED 的 `n64` 仍走发射阶段）；
  `test_lang_asm` 新增 2 条断言，其余 7764 项全过。
- **教训**：「兜底报错函数返回值」不能当作「编码成功」用——`expect_nops`
  在个数对得上时返回 `true` 是设计使然，任何新的 `continue` 路径都要
  自问「全被跳过时谁负责报错」。

## BUG-022 `invlpg` 只判 80286，在 286 上静默编出 386 指令

- **类别**：代码缺陷（能力门控缺失，静默）
- **日期**：2026-11-18T00:00:00+08:00
- **现象**：
  | 写法 | 修复前 | 应为 |
  | --- | --- | --- |
  | `bits 16` + `cpu 286` + `invlpg [bx]` | rc=0，输出 `0F 01 3F` | 报 `requires i386` |
- **触发条件**：`invlpg`（`0F 01 /7`）是 80386 引入的指令，经手写编码器
  `enc_desc_mem()` 发射，而该函数入口只判了 `CPU_FEAT_I286`。
- **根因**：`enc_desc_mem()` 同时服务 `sgdt`/`sidt`/`lgdt`/`lidt`
  （80286）与 `invlpg`（80386），门控写死成两者共同的 `I286`。同批的
  `enc_desc_rm()` 没有这个问题（它服务的 12 条都是 80286）。
- **修复**（TC-027）：`enc_desc_mem()` 增加 `CpuFeat feat` 参数（0 = 无
  额外要求），五个调用点里只有 `invlpg` 传 `CPU_FEAT_I386`。仍**先**判
  `I286`：8086 上要保留「`0F` 前缀根本不存在」这条更准确的文案。
- **验证**：`cpu 8086` 报 `requires 80286 or later (0F-prefixed opcodes
  do not exist on the 8086)`、`cpu 286` 报 `requires i386`、`cpu 386`
  起正常；`test_lang_asm` 新增 2 条断言，其余 7938 项全过。
- **教训**：「同一族共用两个 80286 指令」不等于「能力要求也相同」。
  手写编码器的入口判据是按**函数**写的，而函数是按**编码形状**划分的
  ——形状相同、引入层级不同的指令（这次的 `0F 01 /7`）必须按调用点
  传参，不能沿用函数名上的那一档。

## BUG-023 `8C` 的内存形式接受 `dword`/`qword` 标注，但内存侧恒写 2 字节

- **类别**：代码缺陷（语法误导，静默）
- **日期**：2026-11-20T14:22:00+08:00
- **现象**（`bits 64`，tatum `--frontend lang -f bin`）：
  | 写法 | tatum（修前） | 硬件实测写入 | iced `memory_size` | MASM |
  | --- | --- | --- | --- | --- |
  | `mov word [rax], es` | `66 8C 00` | 2 字节 | 2 | `8C 00` |
  | `mov dword [rax], es` | `8C 00` | **2 字节** | 2 | `A2022` |
  | `mov qword [rax], es` | `48 8C 00` | **2 字节** | 2 | `A2022` |
- **触发条件**：`8C` 的目的操作数是**带显式宽度的内存**。寄存器目的
  （`mov eax, es` = `8C C0`、`mov rax, es` = `48 8C C0`）没有这个问题。
- **根因**：TC-067 依 ADR-0018 D3 的「写出宽度**就是**操作数尺寸」新增了
  `r32/m32,sreg` 与 `r64/m64,sreg` 两行。该结论对**寄存器目的**成立，
  对**内存目的**不成立：`8C` 的内存操作数在 SDM 里恒为 `m16`，`0x66` 与
  `REX.W` 只改寄存器侧的位宽，内存写入宽度始终 2 字节。于是
  `mov dword [rax], es` 接受了标注却忽略它——写的不是 4 字节。
- **修复**：**已修复（2026-11-20，TC-068 / ADR-0018 补记）**。内存形式由
  `r32/m32` / `r64/m64` 收回 `r32/m16` / `r64/m16`（与 `8E` 侧同构），
  显式 `dword` / `qword` 内存标注改报
  `operand 1 of 'mov' must be a 2-byte memory operand (explicit size is 4 bytes)`；
  寄存器目的三条字节零变化。解码侧 `8C 00` / `48 8C 00` 成为 tatum 汇编
  不出的编码，反汇编整条退 `db`。
- **验证**：`python tools/probes/masm_probe.py es` 对照三家；
  硬件探针 `temp/masm/hwprobe/`（`ml64` 发原始字节 + C 侧填 `0xFF` 读回）：
  `8C 00` / `66 8C 00` / `48 8C 00` 三种前缀**都只写 2 字节**，
  而 `8C C0` / `48 8C C0` 写 32/64 位、`66 8C C0` 只写 16 位。
  单测 `test_lang_asm` 8546 全通过、`test_lang_disasm` 1494 全通过。
- **教训**：**放宽可接受写法，前提是写法声称的语义真的生效**。原先的
  「宁宽勿窄」措辞（TC-067 日志）把「多收几种写法」当成收益，而这里多收
  的两种写法是**谎报宽度**——比拒收更危险，因为它不报错、还编出了字节。
- **追加教训（2026-11-20 复查）**：本条最初的判据来自 iced 的 `memory_size`，
  而 ADR-0018 §1.2 当年恰好看漏了同一个字段、只读了 `Code` 名（`MOV_rm32_Sreg`），
  据此断言「`8C 00` 写 4 字节」。**同一份取证里 iced 的两处输出互相矛盾，
  当年只取了一处。** 解码器可以当第二意见，不能当判据；行为事实用硬件探针，
  形式声明用手册（ADR-0054 §9 的 0.5 条把层级写死）。

## BUG-024 复用同一 CASE 的两条 pipeline 用例共享中间 `.pp` 路径，`ctest -j` 下互抢

- **类别**：测试缺陷（用例间不隔离，只在并行下暴露）
- **日期**：2026-11-22T12:30:00+08:00
- **现象**：`ctest -j 6` 跑全量时 `golden_number_overflow_error` 偶发失败，
  报的是 `preproc stage failed (rc=1); the case must preprocess cleanly`
  加 `error[IO004]: cannot write output file
  'build/tests/golden/number_overflow_warn.pp'`——**与它要断言的
  `AS023` 毫无关系**。串行跑、或单独跑这一条，永远不复现。
- **触发条件**：两条用例用 `-DCASE=` 指向**同一份源文件**，且都交给
  `run_pipeline.cmake` / `run_pipeline_fail.cmake` 驱动；两个脚本都用
  `get_filename_component(_name "${CASE}" NAME_WE)` 推导中间文件路径，
  于是 `_pp` 落在同一个 `<NAME_WE>.pp` 上。`--number-overflow` 的正/负两路
  正是这个形状（ADR-0068 D7 要求同一份源同时钉住 warn 档与默认档）。
- **根因**：中间产物路径只由 CASE 决定，不由**用例**决定。TC-102 引入
  负向那条时只改了 `ARGS2` 与 `EXPECT_RC`，没人注意两条用例共用了输出路径。
- **修复**（TC-103 附带；缺陷由 TC-102 引入、在 TC-103 的并行验证中发现）：
  两个驱动脚本加可选 `STEM`（默认仍是 `NAME_WE`），
  负向用例传 `-DSTEM=number_overflow_error`。其余用例行为零变化。
- **验证**：`ctest --test-dir build -C Debug` → 269/269；
  `-C Release` → 269/269；`-R "golden_number_overflow" -j 8` 连跑 20 轮
  全通过（修复前在 `-j 6` 全量里实测复现过 1 次，串行从不复现）。
- **教训**：**并行的测试用例之间，任何写盘路径都必须是「用例名」的函数，
  不能是「输入文件名」的函数。** 同一份输入被多条用例复用时（正/负两路、
  不同档位、不同前端），这是必然踩到的坑；串行门禁会把这类缺陷一直藏着，
  直到某天开了 `-j` 才以「flaky」的面目出现。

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
  源文件只有 3 行，错误在**第 3 行**。默认前端（ADR-0072 之后默认就是
  `asm`）报 6；`--frontend=lang` 报 3（正确）。
- **触发条件**：`--frontend=asm` 或 `-a`，且 lang 阶段产生任何诊断。
  pp 阶段自己的 `PP…` 诊断不受影响。语料里凡是脚本按 `--frontend=asm`
  聚合错误的场合都会看到偏移（这也是 `temp/nasm_err_lines.py` 当初改成
  「先 `-E` 落 `.pp`、再 `--frontend=lang` 编 `.pp`」两段走的原因）。
- **根因（已定位）**：`run_pipeline()`（`src/preproc.c`）把
  `pp_opt.emit_line_markers` 恒置 1（ADR-0071 D4），于是中间流是「一行
  `%line 源行 "文件"` + 一行语句」的形态；lang 侧把标记收进
  `LangSrcMap`（ADR-0063 D4）只供**清单/符号表**用
  （`src/lang_asm.c:9128` 附近），**诊断路径不查这张表**，直接把语句在
  中间流里的行号（`pp_line`）当源行打印。理论上应为
  `src_line`/`file`/`chain`。
- **影响**：位置信息错（行号约等于 2×源行，文件字段恰好是源文件名，
  更迷惑），不影响产物字节与退出码。
- **修复**：**已修（TC-131 / ADR-0095，2026-11-25）**。比原判断多一层：
  位置表只由 `lang_exec` 在**执行** `%line` 时建，而 parse 在 exec 之前，
  所以「只让诊断出口查表」修不到 `PA…`。落地做法：diag 的 `report()` 加
  线程局部位置重映射钩子（400+ 调用点零改动）＋ 建表前移到 parse 之前
  （按行扫记号）＋ 标记解析收成 `lang_srcmark_parse()` 一处。`in_macro`
  为真时列号置 0（主位置落在调用行，与 NASM 3.02 的主位置一致）；两条
  gap 另记（`LX…`、NASM 的「定义处」附注）。验证：新增 10 例
  （`TestDiagSourceMap`），Debug/Release CTest 各 280/280、三判据不变。
  原判断保留在下面，作为「只查表不够」的教训。
- **原判断**：正确做法是在诊断出口按 `lang_srcmap_find(a->srcmap,
  line)` 映射一次（`file`/`line`/`chain` 三者都要换），并把映射放进
  `Asm` 可访问的位置；这会同时影响 `AS…`/`LX…` 全部诊断与
  `--show-suppressed` 的统计文案，需要单独一张卡与全量 golden 复核。
- **验证**：`temp/syn/ln3.asm`（3 行，第 3 行 `mov [eax], 1`）两前端对比，
  见「现象」段。
- **教训**：**中间产物带位置标记，就必须在所有出口消费它，不能只给清单用。**
  「清单行号对得上」曾让这条缺陷看起来像已修——实际只有清单查表。

## BUG-026 中文 Windows 控制台按 GBK 解释 UTF-8 输出，中文全成乱码

- **日期**：2026-11-28T00:06:46+08:00
- **现象**：真终端里在 `tatum-dbg` 的 raw 行编辑器中输入 `; 中文注释 abc`，
  屏幕上显示乱码；手输中文与整行粘贴都一样。清单注解 `; 占 N 字节`
  （TC-146 新增）在终端里同样是乱码，重定向到文件再打开则正常。
- **触发条件**：Windows 控制台代码页不是 UTF-8（中文系统默认 936），且
  有非 ASCII 文本被写到**控制台**。重定向到文件/管道时不触发。
- **根因**：程序内部一切文本都是 UTF-8 字节（`05-high-level-design.md`
  §7.3、清单「UTF-8」），而控制台把字节按**它自己的代码页**解释。
  `中` 的 `E4 B8 AD` 按 GBK 解码即为 `涓` 加半个字，成串即乱码。
  输入侧没有问题：raw 模式读 `ReadConsoleInputW`，拿到的是 UTF-16 码元，
  与代码页无关；`le_apply` 把码点编成 UTF-8 存进缓冲区，缓冲区的字节是
  对的——乱码只出在**回显的解码**这一步。实测 `chcp` = 936、注册表 `ACP`
  = 936，可直接复现。
- **影响**：中文（以及任何非 ASCII）在终端上不可读；`tatum-dbg` 的宽度表
  再准也无从体现（乱码的显示宽度与真实字符无关）。产物字节、退出码与
  管道输出都不受影响。
- **修复**：**已修（TC-147，2026-11-28）**。新增 `src/console.{c,h}`：
  进程启动时（两个 `main` 的首行，早于任何输出）把 Windows 控制台的输出
  代码页切到 65001；`stdin` 是控制台时连输入代码页一起切（`fgets` 回退
  路径要按 UTF-8 收字节）。判据是 `GetConsoleMode()` 成功——重定向的流
  一个字节都不碰；改动过就 `atexit` 恢复，因为代码页是**控制台**的状态、
  跨进程共享。POSIX 空实现（终端就是字节流，编码由 locale 决定）。
- **验证**：`test_console` 3 项（性质断言：调用前后代码页要么不变、要么
  正好是 `CP_UTF8`；返回值与实际状态一致；重复调用恒 `false`）；
  `unit_tests.py` 417 条、全部 Golden 与对拍逐字节不变（stdout 全走管道，
  本改动在那里是空操作）；Debug/Release CTest 各 283 项。真终端人工：
  手输与粘贴 `; 中文注释 abc` 逐字正确，退出后 `chcp` 仍为 936。
- **教训**：**「我们写的是什么编码」与「终端按什么编码读」是两件事。**
  之前所有编码相关的检查（Golden、往返、对拍）都在管道里跑，管道没有
  代码页，于是「中文能正确显示」这条用户侧能力一直没有判据；真终端回执
  才发现。以后凡是只能靠屏幕才看得见的性质（颜色、宽度、代码页），
  都要在卡的验收里单列一条人工项，别指望 CTest 覆盖。

## BUG-027 折行整行重绘时旧行残留，屏幕重复显示同一行内容

- **日期**：2026-11-28T15:52:26+08:00
- **现象**：真终端（Windows pwsh）在 `tatum-dbg` 的 A 模式拉窄窗口后
  打超长行 `mov ax, 111111111111111111111`，屏幕重复出现 3 行完全相同的
  内容；用户回执贴出三行。
- **触发条件**：raw 行编辑路径 + 折行（显示列超过 `term_cols`）+ 窗口
  变窄或重绘后行数变少。管道环境（`isatty` 假）不触发。
- **根因**：`le_render()` 从 `st->cur_row` 回到起点后，只在**本次新内容
  覆盖到的每一行**写 `\x1b[K` 清行尾；当新内容比旧内容短、或列宽变化
  导致折行数减少时，旧画面多出来的那些行完全没有清除，成为残影。
  另一个放大因素：`le_read_line()` 只在进入时取一次 `term_cols_now()`，
  同一行编辑期间窗口变化不会重取，`layout()` / `seg_end()` 仍按旧列宽
  排版，与终端实际折行位置不一致。
- **影响**：仅屏幕显示——内容重复、光标错位，容易误以为输入被重复
  提交。`st->buf` 与产物字节、退出码均不受影响。
- **修复**：**已修（TC-150，2026-11-28）**。`le_render()` 在回到旧画面
  首行后按上次 `st->rows` 逐行 `ESC[K` 清完，再回到首行画新内容；
  单行画面不发额外序列。`le_read_line()` 改为每轮重绘前重取终端列宽
  （不放在 `le_render()` 内，以免单测被宿主终端宽度污染）。
- **验证**：机器侧新增 `render_clears_stale_rows_when_shorter`：断言
  旧 2 行 → 新 1 行的完整字节流，并锁定单行 → 单行序列不变；绿阶段
  `test_lineedit` 115 项全绿。**真终端回执通过**（2026-11-28，用户按
  同一序列复测「无残影」；沿用 Windows pwsh 环境，版本未提供）。
- **教训**：**整行重绘必须先按旧画面清除，再画新画面**——只清新内容
  覆盖的区域，在内容变短时必然留残影。这类问题在管道/Golden 里完全
  看不见，只能靠真终端人工项覆盖。

## BUG-028 Windows raw 路径收不到括号粘贴标记，多行粘贴逐行提交

- **日期**：2026-11-28T15:52:26+08:00
- **现象**：真终端（Windows pwsh）复制 3 行汇编粘进 `tatum-dbg` 的
  A 模式，三行被逐行提交，停在第三行、前两行已执行。
- **触发条件**：Windows raw 行编辑 + 多行粘贴。POSIX 分支不受影响
  （终端会发 `ESC[200~` / `ESC[201~`）。
- **根因**：`le_read_key()` 的 Windows 分支只在收到**字面** `ESC[200~`
  时置 `g_paste`，之后把 `VK_RETURN` 转成 `\n` 而非提交。但 Windows
  `ReadConsoleInputW` 收不到 conhost 的括号粘贴标记——粘贴内容以逐字符
  `KEY_EVENT` 送达，换行是普通 `VK_RETURN`，`g_paste` 恒假，于是每行
  立即触发 `LE_KEY_ENTER`。这不是匹配器写错，而是**终端→应用**的协议
  在该平台不可用。
- **影响**：多行粘贴的可用性（会被拆成多条语句提交）；不改输出字节
  与退出码。清单原写「不逐行提交」是 POSIX 口径，对 Windows 不成立。
- **修复**：**已修（TC-152 / ADR-0108，2026-11-28）**，且是**有条件**的修复：
  `le_term_init()` 在输入句柄上再试 `ENABLE_VIRTUAL_TERMINAL_INPUT`，成功则
  改读 `ReadFile` 的 VT 字节流、与 POSIX 共用同一份 ESC/UTF-8/括号粘贴解析器
  （`le_read_key_stream()`）；设置失败仍退回 `ReadConsoleInputW`，那条路径
  的现象按平台限制保留。不是「设了标志就好」——标记只存在于 VT 字节流里。
  另修掉共享解析器里非 ASCII 码点多移一位的老缺陷（BUG-029）。
- **验证**：机器侧已绿——`tests/unit/test_lineedit.c` 注入
  `ESC[200~…\r\n…ESC[201~`，断言粘贴内的 `\r`/`\n` 是行边界键、退出后的
  `\r` 恢复 ENTER（`stream_bracketed_paste_keeps_lines`、
  `stream_paste_line_boundaries`），Debug/Release 全量 CTest 通过。
- **真终端回执（2026-11-28T23:17，Windows Terminal + pwsh，版本未提供）**：
  TC-152 落地后同一操作（`A` 模式粘 `mov ax, 1` / `mov bx, 2` /
  `add ax, bx`）**不再逐行提交**，用户回执「工作正常」——逐行执行这一
  现象消失，VT 路径确认生效。TC-153 落地后同一序列为「第一行进缓冲、
  其余排队，三次 Enter 逐行原样汇编」，用户再次回执「工作正常」。
  **主路径关闭**；同一时段**老 conhost 粘 3 行也排队**（2026-11-28T23:22
  用户回执），说明该终端同样接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`——原先
  「conhost 无括号标记、只能逐行提交」的判断**作废**；native 回退路径保留，
  但本轮没有实测终端触发它。未单独回执项：Linux xterm（待环境）、粘贴
  含空行与 `Ctrl-C` 丢弃剩余行的边界行为。
- **教训**：括号粘贴是终端主动发给应用的协议，应用不能单方面开启。
  跨平台验收必须按平台分列，不能把 POSIX 的行为写成通用承诺。

## BUG-029 行编辑字节解析器把非 ASCII 码点多移 6 位，中文落成非法 UTF-8

- **日期**：2026-11-28T20:40:40+08:00
- **现象**：POSIX 真终端在 `tatum-dbg` 里敲中文（或粘贴含中文的行），
  缓冲区落进 4 字节非法 UTF-8，回显乱码、列宽与光标错位，提交给汇编器
  的也是非法字节。`中`（U+4E2D）解出来是 `0x4000E2D`。
- **触发条件**：raw 行编辑的**字节路径**上任何非 ASCII 输入——POSIX 一直
  如此；Windows 从 TC-152 起 VT 路径也走这份解码（native 路径用 UTF-16
  码元，不受影响）。
- **根因**：`le_read_key()` 的 UTF-8 组装先按首字节取有效位并左移
  （2 字节 `<<6`、3 字节 `<<12`、4 字节 `<<18`），紧随其后的循环又为每个
  续字节左移 6 位，相当于整串多移了一个位宽。`utf8_encode()` 再把越界
  码点编成 4 字节，于是 `中` 的 3 字节序列变成 4 字节垃圾。
- **修复**：**已修（TC-152 / ADR-0108，2026-11-28）**。首字节只取有效位
  （`&0x1F` / `&0x0F` / `&0x07`），移位交给续字节循环；改动落在抽出来的
  共享解析器 `le_read_key_stream()` 里，只此一处。
- **验证**：`tests/unit/test_lineedit.c` 新增
  `stream_utf8_two_three_four_bytes`，用 é(2 字节) / 中(3 字节) /
  😀(4 字节) 三档断言 `LeKey.cp` 逐一还原；Debug/Release 全量 CTest 通过。
- **教训**：ADR-0104 落地以来，行编辑的按键用例全是 `le_apply` 的**合成键**，
  平台层「字节 → 码点」这一跳没有一条断言，错位因此一直静默——POSIX 真终端
  中文输入从未被机器侧覆盖，只能靠人工回执。抽共享实现时顺手补上三档宽度的
  表驱动断言，成本几分钟，收益是这类错位再不会静默。

## BUG-030 粘贴超过 256 行时后半截被并成一行、且抢在已排队行之前提交

- **日期**：2026-11-29T00:48:12+08:00
- **现象**：向 `tatum-dbg` 的 `A` 模式粘贴 300 行源码，第一行不是粘贴的
  第 1 行，而是第 257～300 行用空格连成的一大坨；按回车提交它之后，才
  轮到第 1～256 行逐条浮出。全程没有任何提示。
- **触发条件**：单次粘贴超过 `LE_PEND_MAX`（256 行）——`pend_push()` 失败
  之后的那一段。
- **根因**：ADR-0109 §2.4 把「队满」的收尾定成「换行落空格、内容不丢」，
  并在 `PASTE_END` 里加了 `if (!pend_overflow && pend_n > 0)` 跳过队首回填。
  两处叠加的后果与定案相反：①尾段被空格连成一行，作为汇编语句没有意义；
  ②尾段留在缓冲区里，于是**第一个被提交**，先入队的那 256 行反倒在它之后，
  顺序整个颠倒；③`pend_total` 只数真正入队的行，提示停在 `256/256`，
  用户得不到「被截断」的任何信号。单测里那句「队满时不做队首回填，避免
  打乱顺序」把因果写反了，所以红灯从未亮过。
- **影响**：超限粘贴的内容既错序又变形，且不可解释；饱和前的行为不受影响。
- **修复**：**已修（TC-156 / ADR-0111，2026-11-29）**。队满时**整行丢弃**
  （`pend_dropped` 计数，不再落空格）；`PASTE_END` 一律回填队首，顺序与
  粘贴一致；`tatum-dbg` 在 `le_read_line` 返回后取一次计数，发一条
  `warning[DB011]` 说明丢了多少行；`Ctrl-C` / EOF 出口清零计数、不报警告。
- **验证**：`tests/unit/test_lineedit.c` 改写队满用例
  （`paste_queue_cap_drops_rest_keeps_order`）——断言队满后缓冲区为空、
  计数递增、`PASTE_END` 回填队首、提示为 `1/256`；新增
  `paste_queue_dropped_cleared_by_cancel` 断言取消/EOF 后读回 0。
  改前旧断言 `CHECK_STR(buf, "y ")` / `"y "` 在改后必红（`""` / `"x"`），
  即本条缺陷的机器侧证据。Debug/Release 全量 CTest 通过。
- **教训**：「内容不丢」不等于「行为正确」——一条退化路径只要改变了
  内容归属或顺序，就必须有断言把顺序本身钉住，否则定案文字会与实际
  行为长期背离而没有人发现。


## BUG-031 内存缺显式尺寸被报成「必须是通用寄存器」（SSE 形态）

- **现象**：`bits 64` 下 `cvtsi2sd xmm0, [eax]` 与 `cvtsi2ss xmm0, [eax]`
  报 `error[AS105]: operand 2 of 'cvtsi2sd' must be a 32-bit general register`，
  而同族 VEX 形态 `vcvtsi2sd xmm0, xmm1, [eax]` 报的是
  `error[AS119]: operand size required ... (add dword or qword)`。
  两条指令都收内存操作数（`m32!`/`m64!`），按提示改不出来——用户被引向
  「换成寄存器」，真正要补的只是宽度词。
- **根因**：`enc_insn_db()` 全部形式落空时按「失配位置最靠后」挑一条报，
  判定是 `if (pos > best_pos)`（严格大于）。`cvtsi2sd` 的行序是
  `r32`/`r64`/`m32!`/`m64!`，前两条对内存操作数在 pos 1 报
  `MATCH_KIND`（只收寄存器），后两条在同一位报 `MATCH_NEED_SIZE`；
  同位置平局时行序在前的 `r32` 胜出，诊断遂变成类型错误。
- **修复**：在平局处加一条规则——`tag == MATCH_NEED_SIZE`、
  `best_tag == MATCH_KIND` 且失配操作数是内存时，让 `NEED_SIZE` 胜出
  （ADR-0120 D1 / TC-168）。不改行序（INV-04）、不按助记符特判（INV-03）、
  不改诊断码集。
- **验证**：`tests/unit/test_lang_asm.c` 三条新断言（两条缺尺寸、一条
  寄存器写错仍报类型错误）先红后绿（`3 of 9058 checks failed` →
  `9058 checks passed`）；双侧邻居场景实测未变（`mov [rax], cr0`、
  `addsd xmm0, eax`、`paddd xmm0, eax`、`setz [rax]`）；Debug/Release
  全量 CTest 各 284/284。审计报告两条候选的诊断文本随之刷新，
  分类计数 944/334/599 不变。
- **教训**：诊断优先级规则一旦建立在「行序」上，数据行的书写顺序就会
  偷偷决定用户看到的错误信息；同族不同形态（SSE 与 VEX）报两种话，
  往往不是语义差异，而是候选集差异——查这类问题的入口是行序，不是文案。

## BUG-032 x87 的 WAIT（`0x9B`）排在地址尺寸前缀之后

- **现象**：`bits 64` 下 `fstsw word [eax]` 编出 `67 9B DD 38`，NASM 3.02
  编出 `9B 67 DD 38`——两侧都成功但字节不同，属矩阵里最危险的 `diff` 类；
  既有用例全用 `[rax]`/`[bx]`（不触发 `0x67`），所以长期没被抓到。
- **根因**：`encode_insn()` 先发语句级前缀组（`rep`/`lock` → 段超越 →
  `0x67`），再把 `dispatch_insn()` 产出的指令体拼上去；而
  `emit_x87_form()` 把 WAIT 的 `0x9B` 当作**指令体首字节**写进临时缓冲，
  于是 `0x67` 落到了 FWAIT 之前。`9B` 是独立的 FWAIT 指令，不是可被前缀
  修饰的操作码，必须排在所有前缀之前。
- **修复**：拼装前剥离指令体首字节 `0x9B`，先发它、再发前缀组、最后拼余下
  字节；`body_shift` 减去被剥离的字节数，使指令体内记录的重定位偏移与 RIP
  回填项整体平移（ADR-0122 D3）。无前缀时两种写法字节相同，行为不变。
- **验证**：`fstsw word [eax]`=`9B 67 DD 38`、`fstcw [eax]`=`9B 67 D9 38`
  与 NASM 逐字节相同；`fstsw word [rax]`/`fstsw ax`/`finit`/`fwait` 等
  无前缀形式字节不变；语法矩阵 x87 八条全 `same`，全量 270 条不符 0；
  `test_lang_asm` 9112 项、`test_lang_disasm` 1688 项通过。
- **教训**：前缀顺序的问题只在「WAIT + 地址尺寸前缀」同时出现时显形，
  按单条指令铺用例抓不到，得按**前缀组合**铺。另一个坑：`SBuf.data` 是
  `char *`，判首字节必须转 `unsigned char`——`tmp.data[0] == 0x9B` 在
  MSVC 的 `char` 有符号下恒假，首版修补静默失效，靠临时插桩才看出
  `tmp0=FFFFFF9B`。

## BUG-033 NASM 3.02 的两处地址尺寸缺陷：16 位 `movdir64b` 编错基址、32 位 `enqcmd` 被拒

- **日期**：2026-11-30T12:11:18+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，`nasm -v` 报
  `NASM version 3.02 compiled on Jun 28 2026`）——**不是本仓代码缺陷**。
  登记理由同 BUG-015：对拍基线自身不可靠，会让后续判责站错边。
- **现象**：
  1. `bits 16` 的 `movdir64b eax, [bx]`，NASM 编出
     `67 66 0F 38 F8 07`（exit 0、无告警）。`67` 把地址尺寸切到 32 位后，
     ModRM `07` 按 32 位寻址解码为 `[edi]`（iced-x86 1.22.0 回读即
     `movdir64b eax,[edi]`），与源码的 `[bx]` 不符。同模式
     `movdir64b ax, [bx]` 反而正确（`66 0F 38 F8 07`），可见缺陷只在
     「目的 r32 + 源为 16 位地址」这一配对，NASM 既未报错也未做一致性
     校验。
  2. `bits 32` 的 `enqcmd eax, [ebx]` 与 `enqcmds eax, [ebx]`，NASM
     直接报 `error: invalid 16-bit effective address`（exit 1）并拒绝；
     同模式 `enqcmd ax, [bx]` 正常（`67 F2 0F 38 F8 07`）。SDM 的
     ENQCMD 条目写明寄存器宽度由地址尺寸决定（CS.D=1 时 32 位），
     iced-x86 1.22.0 在 32 位模式下也把 `F2 0F 38 F8 03` 解成
     `enqcmd eax,[ebx]`——即该形式应被接受。
  3. 两处的共同点是「把地址尺寸与操作数宽度当成了一件事」：一处按目的
     寄存器发了 `0x67` 却没核对基址，一处把合法的 r32 写法误判成 16 位
     有效地址。
- **触发条件 / 复现**：
  ```
  printf 'bits 16\nmovdir64b eax, [bx]\n' > a.asm
  nasm -f bin -o a.bin a.asm && od -An -tx1 -v a.bin
  # 67 66 0f 38 f8 07    ← 67 后按 32 位寻址，实际是 [edi]

  printf 'bits 32\nenqcmd eax, [ebx]\n' > b.asm
  nasm -f bin -o b.bin b.asm
  # error: invalid 16-bit effective address
  ```
  逐条对照（本机实测；字节差按对应位宽用 iced-x86 1.22.0 回读判责）：

  | 源码 | NASM 3.02 | iced 回读 | tatum | 判定 |
  | --- | --- | --- | --- | --- |
  | `bits 16` `movdir64b eax, [bx]` | `67 66 0F 38 F8 07` | `[edi]` | 报 `AS258` | NASM 错 |
  | `bits 16` `movdir64b ax, [bx]` | `66 0F 38 F8 07` | `[bx]` | 同 | 一致 |
  | `bits 32` `enqcmd eax, [ebx]` | 报错拒绝 | `enqcmd eax,[ebx]`（32 位解码） | `66 0F 38 F8 03` | NASM 错（误拒） |
  | `bits 32` `enqcmd ax, [bx]` | `67 F2 0F 38 F8 07` | 16 位寻址 `[bx]` | 同 | 一致 |
- **根因**：第三方实现，未读 NASM 源码定位。从行为看，第 1 处按目的
  寄存器（r32）选了地址尺寸并发出 `0x67`，但内存操作数仍按源码里的
  16 位基址求值，没有「同一指令内地址尺寸必须一致」的校验；第 2 处
  在 32 位模式下对 r32 形式误用了 16 位有效地址路径，导致本应合法的
  `enqcmd r32, m512` 被拒。
- **修复**：**不修**（第三方工具）。处置方式是把两处钉进「仅作对拍，
  不作标准」：
  - 本项目按 SDM + iced-x86 判定。TC-174 / ADR-0126 对
    `movdir64b eax, [bx]` 报 `AS258`（目的寄存器选择的 32 位地址尺寸
    与内存的 16 位地址不一致），不产出 `[edi]`；`bits 32` 的
    `enqcmd eax, [ebx]` 正常编出 `66 0F 38 F8 03`。
  - `nasm_syntax_matrix` 只收 NASM 确实正确的 19 条组合；上述两处
    写法不入 `same` 判据，细节由 `test_lang_asm` 的负例与反汇编往返
    用例锁定。
  - `docs/reference/sources.md` S-02 行与 §3 结论表补指针。
- **验证**：NASM 3.02（本机 `~/AppData/Local/Programs/NASM`）在
  `bits 16`/`bits 32`/`bits 64` 下逐条实测；字节差用 iced-x86 1.22.0
  按对应位宽解码判责。tatum 侧：`test_lang_asm` 9258→**9327**、
  `test_lang_disasm` 1789→**1969**，`nasm_syntax_matrix` 306→**325**
  （19 条全 `same`），`nasm_diff` 306 / `iced_check` 276 零 mismatch。
- **教训**：
  1. **地址尺寸、操作数宽度、`0x67` 是三个要一起校验的量**。只看目的
     寄存器（第 1 处）或只看源码字面宽度（第 2 处）都会把不一致悄悄
     放过去；正确做法是像 `AS258` 那样，在发射前把每个内存操作数的
     `mem_addr_bits()` 与指令级 `ia` 对齐。
  2. 对拍矩阵只收「NASM 确实正确」的组合；已知 NASM 缺陷的写法单列
     为负例，并在条目里写清「谁错、依据什么」，不能为了全绿而放宽
     本仓的校验。

## BUG-034 pre-commit 在 Windows 选中 `python3` 应用执行别名，三道文档门禁静默失败

- **日期**：2026-11-30T12:24:00+08:00
- **类别**：环境 / 工具链（`.githooks/pre-commit` + Windows `python3.exe`
  应用执行别名）——不是本仓产品代码缺陷，但会让提交门禁误红且无诊断。
- **现象**：`git commit` 被拒绝，钩子只打印
  `✗ check_docs`、`✗ gen_test_docs --check`、`✗ doc_version --check`，
  随后是「提交被拒绝」，**没有任何脚本输出**。把同样三条命令换成
  `python tests/check_docs.py` 等在 PowerShell 手动执行，全部通过。
- **根因**：钩子按 `python3`、`python`、`py` 的顺序取第一个
  `command -v` 能找到的解释器，但不校验它是否真的可执行。本机 PATH 中
  `python3.exe` 指向 `%LOCALAPPDATA%\Microsoft\WindowsApps\python3.exe`
  （应用执行别名）；在 Git sh 的非交互调用下该存根直接以非零退出且不
  输出。`run_check()` 捕获到的 `out` 为空，于是三道门禁都表现为
  「✗ + 空输出」。`command -v` 只判存在，不判可用。
- **修复**：未改仓库脚本（避免在同一提交里混入门禁改动）。提交时把
  临时目录中的 `python3.exe`（复制自 `py.exe` 启动器）前置到 `PATH`，
  三道门禁即全部通过；`8bfcca1` 与 `139012a` 均由此完成。建议把钩子的
  解释器选择改为逐个候选执行 `-c "import sys"` 验证可用，或至少把
  `python` 放在 `python3` 之前，并在失败时输出解释器路径与退出码。
- **验证**：`Get-Command python3 -All` 显示来源为
  `%LOCALAPPDATA%\Microsoft\WindowsApps\python3.exe`；前置 shim 后钩子
  依次打印 `✓ check_docs`、`✓ gen_test_docs --check`、
  `✓ doc_version --check`。真实解释器
  `%LOCALAPPDATA%\Programs\Python\Python315\python.exe` 手动执行通过。
- **教训**：
  1. **解释器发现也是门禁的一部分**：`command -v` 成功不等于命令可
     执行；Windows 的应用执行别名是典型反例。
  2. 门禁失败时必须输出被捕获的 `out`、解释器路径与退出码；当前
     `out` 为空时现场只剩「✗」，无法区分「检查未通过」与「根本没跑
     起来」。
  3. 这类修复应单独成提交并附最小复现，不应与业务/文档改动混在同一
     提交里。

## BUG-034 修复补记（2026-11-30T12:32:43+08:00）

- **修复**：`.githooks/pre-commit` 的解释器选择改为 `python` → `python3`
  → `py`，并对每个候选执行 `-c 'import sys'` 验证可用后才采用；
  `run_check()` 失败时附带解释器名与退出码，输出为空时打印解释器路径。
  检查内容与退出码语义未变，未用 `--no-verify`。
- **验证**：在 Git sh（`C:\Program Files\Git\bin\sh.exe`）中逐个探测：
  `python` → Python 3.15（可用）、`python3` → WindowsApps 别名（失败）、
  `py` → 可用。直接执行更新后的钩子得到 `✓ check_docs` /
  `✓ gen_test_docs --check` / `✓ doc_version --check`，rc=0，未使用
  临时 shim。
- **备注**：用户在 pwsh 中直接运行 `python`（非全路径）正常，与此一致；
  问题只在旧钩子优先选中了 `python3` 别名。

## BUG-035 文档中心的站外链接全部 404（AGENTS.md、源码、任务卡等）

- **日期**：2026-11-30T12:42:16+08:00
- **类别**：站点/工具（`website/.vitepress/config.mts` +
  `website/scripts/prepare-docs.mjs`）
- **现象**：文档中心首页的 `AGENTS.md`、`.ai/README.md`、`tests/*.py`、
  `tools/*` 等链接点击后 404；右上角「在 GitHub 上编辑此页」也指向
  不存在的 `main` 分支。
- **触发条件**：访问由 VitePress 构建的文档中心（`srcDir` 是
  `website/.docs/`，只镜像 `docs/`）。
- **根因**：源文档用 `../AGENTS.md`、`../../tests/...` 这类相对路径指向
  仓库内 `docs/` 之外；`prepare-docs.mjs` 只复制并修补文本，没有改写这些
  链接，构建产物里它们仍是相对路径，而镜像站没有对应页面。`config.mts`
  的 `ignoreDeadLinks` 又把这类链接排除在死链检查外，于是构建为绿、
  链接为 404。`editLink` 另把分支硬编码成 `main`，远端默认分支实为
  `master`。
- **修复**：`prepare-docs.mjs` 在镜像层把目标落在 `docs/` 之外的链接、
  以及 `docs/` 内无入口页的目录链接，改写为
  `https://github.com/hexminds/tatum/{blob|tree}/master/<仓库相对路径>`；
  源文档保持相对路径不变。`config.mts` 删除 `ignoreDeadLinks`，让真实
  死链在构建期失败；`editLink` 改用 `repoBranch = 'master'`。
- **验证**：`node scripts/prepare-docs.mjs` 报告 `站外链接改写 24 处`；
  对 `website/.docs/**/*.md` 复跑审计，`docs/` 之外残留链接 0 条；
  `npm run docs:build` 通过（11.71s），生成的 `index.html` 中
  `AGENTS.md` 指向 `blob/master/AGENTS.md`、`superpowers/` 指向
  `tree/master/docs/superpowers`，`edit/master/docs` 出现于编辑链接。
- **教训**：用 `ignoreDeadLinks` 压掉告警会让「构建绿」与「链接可达」
  脱钩；镜像站对站外引用必须在镜像层改写，而不是只屏蔽检查。

## BUG-036 VitePress 构建在 ADR-0125 的行内 `{{...}}` 上失败

- **日期**：2026-11-30T12:42:16+08:00
- **类别**：站点/工具（`website/.vitepress/config.mts`）
- **现象**：`npm run docs:build` 在
  `adr/0125-cpu-feat-128-bit-mask.md` 处失败，报
  `Error parsing JavaScript expression: Expected number in radix 16`。
- **触发条件**：文档行内代码包含 C 初始化器字面量
  `` `{{0x...ull, 0x...ull}}` ``（ADR-0125 第 73/85/91/136 行附近）。
- **根因**：VitePress 只给围栏代码块加 `v-pre`，行内 `<code>` 仍参与
  Vue 模板编译；`{{...}}` 被当成插值表达式，`0x...` 不是合法 JS 数字。
- **修复**：在 `markdown.config` 中包装 `code_inline` 渲染规则，给行内
  `<code>` 补 `v-pre`，关闭 Vue 对行内代码的编译。
- **验证**：重新构建通过；生成的
  `adr/0125-cpu-feat-128-bit-mask.html` 保留字面量
  `{{0x...ull, 0x...ull}}`，无表达式解析错误。
- **教训**：文档里的 `{{` 在围栏代码块里安全、在行内代码里不安全；
  新增此类写法必须过一次站点构建，不能只跑 Markdown 文本检查。

## BUG-037 AVX-512ER 标量 sd 形式的元组写成 T4（应为 T8）

- **日期**：2026-11-30T15:59:23+08:00
- **类别**：指令数据行（`tools/insns.dat` 的 `vrcp28sd`/`vrsqrt28sd`）
- **现象**：`vrcp28sd xmm0, xmm1, [rax+8]` 在 tatum 下编出
  `62 F2 F5 08 CB 40 02`，NASM 3.02 与 iced-x86 为 `... 40 01`；
  `[rax+64]` 在 tatum 下为 `... 40 10`，NASM 为 `... 40 08`。
  `vrsqrt28sd` 同理（`CD`）。同族 `vrcp28ss`/`vrsqrt28ss` 的 `T4` 正确。
- **触发条件**：汇编这两条指令的任何 `disp8` 内存操作数（`--syntax nasm`
  与默认方言相同）。
- **根因**：两条数据行的元组写成 `.T4`，但形式是 64 位标量
  （`xmm/m64`），Tuple1 Scalar 的 `disp8×N` 中 N=8；应写 `.T8`。
  此前矩阵与单测没有覆盖这两条指令的 `disp8` 比例，缺陷未暴露。
- **修复**：两行 `.T4` → `.T8`，重新生成 `src/lang_insn_tables.h`；
  矩阵与单测各补 `[rax+8]`（→`01`）与 `[rax+64]`（→`08`）回归。
- **验证**：修正后 tatum 与 NASM 3.02 逐字节相同，iced-x86 回读同名；
  `nasm_syntax_matrix` 与 `test_lang_asm` 覆盖。
- **教训**：标量 `sd` 族一律 `T8`、`ss` 族 `T4`；只看字节长度发现不了，
  必须用「元素字节的非整数倍位移」实测（`+4`/`+8` 与 `+64` 两个点
  同时看），否则 `disp8` 差异会被相同长度掩盖。

## BUG-038 NASM 3.02 漏登记 vcvt{s,d}2usi 与 vcvtt{s,d}2usi 的 {er}/{sae} 装饰符
- **日期**：2026-11-30T17:10:00+08:00
- **类别**：第三方工具（NASM 3.02 的装饰符表）——不是本项目缺陷，但会让对拍矩阵无法覆盖装饰符写法。
- **现象**：`vcvtsd2usi rax, xmm0, {rn-sae}` 与 `vcvttsd2usi eax, xmm0, {sae}` 在 NASM 3.02 下分别报
  `error: {{rn-sae}} is not an expected decorator` 与 `error: {{sae}} is not an expected decorator`；
  同一助记符不带装饰符的写法可以正常汇编。
- **触发条件**：用 NASM 3.02 汇编 AVX-512 无符号转换的嵌入式舍入/SAE 形式（`vcvt*2usi` / `vcvtt*2usi` 共 8 个助记符）。
- **根因**：NASM 的装饰符表未给这 8 个助记符登记 ER/SAE；同族有符号的 `vcvtss2si`/`vcvtsd2si` 可以带装饰符。
  第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。判责以 SDM + iced-x86 为准：把 EVEX P2 的 `b` 位置 1 后，iced-x86 1.22 对操作码 `79`
  解码出 `{rne-sae}`、对 `78` 解码出 `{sae}`；NASM 生成的裸字节本身与 tatum 一致。
  `nasm_syntax_matrix` 只收无装饰符写法；装饰符字节由 `test_lang_asm` 单测钉住
  （`62 F1 FF 18 79 C0`、`62 F1 7F 18 78 C0` 等），`docs/reference/sources.md` 的 NASM 条目补指针。
- **验证**：NASM 3.02 逐条实测（本机 `~/AppData/Local/Programs/NASM`）；iced-x86 1.22.0 回读；
  tatum 侧 `test_lang_asm` 9652 checks、`test_lang_disasm` 2513 checks、`nasm_syntax_matrix` 439 条
  （417 条逐字节相同、与 EXPECT 不符 0）。
- **教训**：
  1. 装饰符合法性以 SDM / iced-x86 为准，NASM 的装饰符表不是规格。
  2. 第三方工具拒绝某个写法时先分清是「语法层漏登记」还是「字节层不一致」；本例字节一致，只是装饰符解析拒绝。
  3. 矩阵判据只收双方都能编的写法，装饰符形态用单测兜住，不能为了让用例变绿而放弃覆盖。

## BUG-039 文档门禁的需求编号正则只认两位，FR-100～FR-103 从未被覆盖校验
- **日期**：2026-11-30T18:20:00+08:00
- **类别**：工具/门禁（`tests/check_docs.py`）
- **现象**：`check_docs.py` 报 `107 requirements traced`，而 `03-requirements.md`
  实际有 103 条 FR + 8 条 NFR（111 条）。FR-100～FR-103 既不计入「已定义」，
  文件里对它们的引用也不进入 ID 引用校验；追踪覆盖门禁对这 4 条静默放行。
- **触发条件**：需求编号进入三位数（FR-100 起）后运行 `tests/check_docs.py`。
- **根因**：`REQ_ROW_RE` 与 `REF_RE` 的 FR/NFR 分支写成 `\d{2}`，只匹配
  两位编号；`07-traceability.md` 的 111 行本身齐全，所以没有报错，只是
  覆盖口径少算了 4 条。
- **修复/处置**：两处改为 `\d{2,}`（仍要求至少两位），并在
  `03-requirements.md` 修正过期的「74 条 FR + 6 条 NFR」与
  「971 个助记符 / 1984 个形式」表述；`00-index.md` 的「66 条 FR + 6 条 NFR」
  同步改为 103/8。
- **验证**：`python tests/check_docs.py` 报
  `199 docs, 3872 id refs, 111 requirements traced, 132 ADRs`；FR-100～FR-103
  在 ADR-0071/0072/0073 与 status/log 中的引用全部通过定义校验；
  `doc_version.py --check` 与 `gen_test_docs.py --check` 通过。
- **教训**：
  1. 编号正则要用「至少 N 位」而不是「恰好 N 位」，否则跨位数时静默漏检。
  2. 门禁统计数字与人工口径（103+8=111）对不上时，先查门禁而不是先信数字。
  3. 受控文档里的运行数字一旦写成具体值就会过期；能用「一千多个」这类
     量级表述时不要写死。

## BUG-040 NASM 3.02 对 AVX512-FP16 标量与 16 位广播误用 4 字节 disp8 刻度
- **日期**：2026-11-30T21:40:00+08:00
- **类别**：第三方工具（NASM 3.02 的 EVEX 元组表）——不是本项目缺陷，但会让
  FP16 的对拍矩阵在非零位移上出现字节差。
- **现象**：`vaddph zmm1, zmm2, word [rax+2]{1to32}` 在 NASM 3.02 下编成
  `62 F5 6C 58 58 88 02 00 00 00`（disp32），`word [rax+4]{1to32}` 编成
  `62 F5 6C 58 58 48 01`；`vmaxsh xmm1, xmm2, word [rax+2]` 同样退成 disp32，
  `[rax+4]` 则是 disp8=01。按 SDM 的 Tuple1 Scalar / 16 位广播（N=2），
  `+2` 应为 disp8=01、`+4` 应为 disp8=02。
- **触发条件**：NASM 3.02 汇编 AVX512-FP16 的 `vmaxsh`/`vminsh`/`vsqrtsh`
  标量形式，以及全部 `*ph` 的 `m16bcst` 广播形式，且位移非零。
- **根因**：NASM 的 EVEX 元组表把这几个形式按 4 字节元素压缩（等价于 T4），
  SDM/iced-x86 是 2 字节（T2）。同族的 `vaddsh`/`vsubsh`/`vmulsh`/`vdivsh`
  在 NASM 下刻度正确（+2→01、+4→02），说明是表项局部错误而非全局规则。
  第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。tatum 按 SDM 用 `.T2` 编码：`+2`→`48 01`、
  `+4`→`48 02`；iced-x86 1.22 对 tatum 产出的两种字节都解码出正确地址
  （`word [rax+2]` / `word [rax+4]`，广播为 `word bcst`）。矩阵对两条非零
  位移用例显式登记 `diff:`（`avx10-vaddph-bcst-disp2`、`avx10-vmaxsh-disp4`），
  NASM 修好后标签会失败并提示更新；其余 FP16 用例避开非零位移或用寄存器形式。
- **验证**：NASM 3.02 逐条实测（本机 `~/AppData/Local/Programs/NASM`，
  bits 64）；iced-x86 1.22.0 回读 tatum 字节；`nasm_syntax_matrix` 471 条
  （447 条逐字节相同、2 条登记 diff、与 EXPECT 不符 0）。
- **教训**：
  1. 元组刻度不能只看「一侧能编」；元素宽度必须回到 SDM 的 tuple 类型。
  2. 同一族内出现「有的助记符对、有的错」时，优先怀疑对拍工具的局部表项，
     再用第二条基线（iced-x86）判责，而不是改自己的实现去迁就。
  3. 已知字节差要显式登记 `diff:` 并写明「谁对、为什么」，不能沉在细节里。

## BUG-041 NASM 3.02 的 AVX512-FP16 转换表缺口（128 位广播 / 无符号 ER）
- **日期**：2026-11-30T23:10:00+08:00
- **类别**：第三方工具（NASM 3.02 的 AVX512-FP16 转换指令表）——不是本项目
  缺陷，但会让 FP16 转换的对拍矩阵出现「NASM 拒绝、tatum 接受」的单侧用例。
- **现象**：以下 10 个形式 NASM 3.02 报错，SDM 与 iced-x86 1.22 都支持：
  1. `vcvtph2pd xmm0, word [rax]{1to2}`
  2. `vcvtph2qq xmm0, word [rax]{1to2}`
  3. `vcvtph2uqq xmm0, word [rax]{1to2}`
  4. `vcvttph2qq xmm0, word [rax]{1to2}`
  5. `vcvttph2uqq xmm0, word [rax]{1to2}`
  6. `vcvtuqq2ph xmm0, qword [rax]{1to2}`
  7. `vcvtuqq2ph xmm0, qword [rax]{1to4}`
  8. `vcvtuqq2ph xmm0, qword [rax]{1to8}`
  9. `vcvtudq2ph ymm0, zmm1, {rn-sae}`
  10. `vcvtuqq2ph xmm0, zmm1, {rn-sae}`
- **触发条件**：NASM 3.02 汇编上述 128 位 `m16bcst` 广播（前 5 条）、
  `vcvtuqq2ph` 的全部广播宽度（6–8）、以及两条无符号转换的 512 位 ER
  （9–10）。普通寄存器形式、其余宽度与其余助记符均正常。
- **根因**：NASM 3.02 的 FP16 转换表对 128 位广播与无符号变体的
  `{er}` 登记不完整；同族的有符号版本（如 `vcvtqq2ph`）在相同写法下
  正常。第三方工具缺陷，未读 NASM 源码定位。
- **修复/处置**：不改 NASM。tatum 按 SDM/iced 编出：
  - 前 5 条 128 位广播 `62 F5 7D 18 xx 00`（`5A/7B/79/7A/78`），
  - `vcvtuqq2ph` 三档广播 `62 F5 FF 18/38/58 7A 00`，
  - 两条 ER `62 F5 7F 18 7A C1` 与 `62 F5 FF 18 7A C1`。
  矩阵把这 10 条排除在 `same` 判据之外（按 BUG-038 先例，注释写明
  由单测按 iced 字节覆盖）；单测的表驱动用例逐条断言上述字节。
- **验证**：NASM 3.02 逐条实测；iced-x86 1.22 编码器给出期望字节；
  `nasm_syntax_matrix --filter avx10-vcvt` 85 条逐字节相同、0 条不符；
  全量矩阵 652 条 0 条不符；`test_lang_asm` 10284 条通过、
  `test_lang_disasm` 4013 条通过。
- **教训**：
  1. 同一族里「有符号全过、无符号个别拒」时，先按 iced/SDM 判责，
     不要为了矩阵全绿删掉合法形式。
  2. 128 位广播是 NASM FP16 转换表的薄弱区，后续补转换族时要先探
     L0 广播，而不是只测 L2。
  3. NASM 的缺陷用例不应登记为 `gap:`（那是 tatum 缺口），应排除出
     `same` 并保留单测字节断言。

## BUG-042 NASM 3.02 对 AVX10.2 的 16 位标量/广播同样误用 4 字节 disp8 刻度
- **日期**：2026-11-30T23:55:00+08:00
- **类别**：第三方工具（NASM 3.02 的 AVX10.2 表）——BUG-040 的同源缺陷，
  不是本项目缺陷。
- **现象**：下列写法 NASM 3.02 编出的 disp8 比 SDM 元组规则大 1 位
  （按 4 字节元素压缩），或直接退回 disp32：
  1. `vaddbf16 zmm0, zmm1, [rax+0x08]{1to32}` → `62 F5 75 58 58 40 02`
     （SDM 应为 `... 40 04`，`T2`）
  2. `vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}` → `62 F5 75 58 58 40 10`
     （SDM 应为 `... 40 20`）
  3. `vaddbf16 xmm0, xmm1, [rax+0x40]{1to8}` → `62 F5 75 18 58 40 10`
     （SDM 应为 `... 40 20`）
  4. `vcomisbf16 xmm0, [rax+0x02]` → `62 F5 7D 08 2F 80 02 00 00 00`
     （`T2` 下 0x02 可压成 disp8=01；NASM 按 4 字节刻度判定不可压）
  5. `vminmaxsh`/`vminmaxph`/`vcomxsh` 的 `m16` 与 `m16bcst` 同样受影响。
- **触发条件**：AVX10.2 中元素宽度为 16 位的标量内存操作数与
  `m16bcst` 广播；寄存器形式与 32/64 位元素不受影响。
- **根因**：与 BUG-040 相同——NASM 在 disp8 压缩时对 `b16`/`m16` 取了
  4 字节元组刻度。NASM 手册的 AVX10.2 操作数模板本身写的是 `b16`，
  说明其意图仍是 16 位广播，压缩表项与操作数表不一致。
- **处置**：不改 NASM。tatum 数据行对 `m16bcst` 与 `m16` 一律写 `.T2`
  （ADR-0138 D2），即 `disp8 = 位移/2`；矩阵对 16 位广播/标量只用零位移，
  避免把 NASM 的刻度错误混进 `same` 判据；单测显式断言 tatum 的 `T2`
  字节（`vaddbf16 zmm0, zmm1, [rax+0x40]{1to32}`=`... 40 20`、
  `vcomisbf16 xmm0, [rax+0x02]`=`... 40 01`）。
- **验证**：NASM 3.02 逐条实测；`iced-x86` 1.22 对 AVX10.2 全部字节为
  `(bad)`，判责依据是 SDM 的 Tuple1 Scalar（16 位元素 N=2）与 BUG-040
  的既有结论，不是「NASM 能编就对」。`test_lang_asm` 11006 条通过；
  `test_lang_disasm` 4854 条通过；全量矩阵 774 条中 750 条逐字节相同、
  0 条与 EXPECT 不符。
- **教训**：
  1. 第三方工具的同一缺陷会在新指令族复现；补新族时要先探 16 位
     标量/广播的 disp8，而不是假定只有 FP16 中招。
  2. 没有第二基线（iced 不识别 AVX10.2）时，判责要回到 SDM 的元组类型，
     并引用同源 BUG，不能拿 NASM 字节当标准。
  3. 单测可以断言 SDM 字节，矩阵则应避开未定的非零位移，二者分工要写清。

## BUG-043 `bits 32`/`16` 下 VEX/EVEX/XOP 形式接受 64 位通用寄存器
- **日期**：2026-12-01T00:00:00+08:00
- **类别**：本项目缺陷（编码器匹配层）。
- **现象**：`bits 32` 下下列写法被接受并编出带 REX.W 的形式，而 NASM 3.02
  一律拒绝（`instruction not supported in 32-bit mode`）：
  1. `andn rax, rbx, rcx` → `C4 E2 E0 F2 C1`（VEX）
  2. `vcvtss2si rax, xmm0` → `C4 E1 FA 2D C0`（VEX）
  3. `blcfill rax, rbx` → `8F E9 F8 01 CB`（XOP）
  4. `llwpcb rax` → `8F E9 F8 12 C0`（XOP）
  `bits 16` 同样接受 `blcfill rax, rbx`。
- **触发条件**：非 64 位模式下，形式匹配到 `kind=0/6/11` 且操作数里含
  64 位通用寄存器。legacy/GPR（AS185）、SSE（AS105/AS234）、MOFFS 等
  路径已有自己的模式判定，不受影响。
- **根因**：`dispatch_insn` 选行时只比较操作数类型与宽度，没有检查
  `a->bits`；VEX/EVEX/XOP 的发射路径也不像 legacy 那样补模式判定。
  `f->w` 不能作为判据——`m64` 内存形式在 32 位模式合法。
- **修复**：在匹配成功分支、发射之前，对 `kind=0/6/11` 遍历操作数；
  若为 `OP_REG` 的通用寄存器且宽度为 8、当前模式不是 64，就在该操作数
  位置报 `AS185`（与 legacy 同文案）。SSE 的 `umonitor rax` 仍走原路径，
  保留更具体的 AS234。
- **验证**：新增 5 条 `bits 32`/`bits 16` 负例（VEX/XOP）与 4 条正例
  （`andn eax,...`、`llwpcb eax`、`movsd xmm0, qword [eax]`、
  `fld qword [eax]`，字节与 NASM 3.02 一致）；`test_lang_asm` 12050 条、
  Debug/Release 全量 CTest、矩阵 1091 条、审计 1187/91/599 均通过；
  合法输入字节与反汇编不变。
- **教训**：
  1. 模式门应放在「匹配成功后的统一入口」，按 kind 各补一份迟早会漏；
     但要避开已有更具体诊断的路径，先确认各发射器的既有判定。
  2. 判据看操作数是不是 `OP_REG` 的 GPR，而不是 `f->w`：64 位数据宽度
     可以由 `m64` 内存合法表达，`bits 32` 也能编。
  3. 补新编码种类（如 XOP）时，应同时问一句「它继承的共用路径缺哪些
     模式判定」，否则新形式会复制旧缺口。

## BUG-044 NASM 3.02 的 Key Locker 门控与操作数宽度校验有误

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，`nasm -v` 报
  `NASM version 3.02 compiled on Jun 28 2026`）——**不是本仓代码缺陷**。
  登记理由同 BUG-015：对拍基线自身不可靠，会让后续判定站错边。
- **现象**（均为 `bits 64`，`-f bin` 实测）：
  1. **不校验显式宽度前缀**。`aesenc128kl xmm0, oword [rax]`、
     `aesenc128kl xmm0, dword [rax]` 与不写宽度前缀的 `[rax]` 编出同一串
     `F3 0F 38 DC 00`；`aesencwide128kl oword [rax]` 与
     `aesencwide128kl qword [rax]` 同样都编成 `F3 0F 38 D8 00`。
     该操作数是 384 位的 Key Locker 句柄（SDM 记作 `m384`），
     `dword`/`qword`/`oword` 都不是合法宽度，NASM 只是静默忽略。
  2. **CPU 层级错误**。`cpu nehalem` 下 `encodekey128 eax, ebx` 报
     `no instruction for this cpu level`，但 `cpu ivybridge` 下同样源码被接受、
     编出 `F3 0F 38 FA C3`。Key Locker 是 Tiger Lake 才引入的扩展
     （`CPUID.07H:ECX[23]`），Ivy Bridge 不可能支持。
- **判责依据**：SDM Vol.2A 的 `AESENC128KL`/`AESENCWIDE128KL` 条目把操作数
  明确写成 `m384`，CPUID 列是 `AESKLE`（`CPUID.19H:EBX[0]`）、
  `WIDE_KL`（`CPUID.19H:EBX[2]`），且 `ENCODEKEY*` 的 `#UD` 条件包含
  `KL` 位。宽度与能力两处都与 NASM 的行为不符，不是本仓实现有问题。
- **本仓口径**（ADR-0158）：
  1. 类型词 `m384` 的 `mem_w=48`，显式宽度不等于 48 报 `AS235`
     （`aesenc128kl xmm0, qword [rax]` → `48-byte memory operand`）。
  2. 能力按 SDM 分级：`loadiwkey` 用 `kl`，`encodekey*`/`aes*kl` 用
     `kl+aeskle`，四个 `wide` 形式再加 `widekl`；型号只挂
     `tigerlake`/`alderlake`/`raptorlake`。**不跟随 NASM 的 cpu 层级。**
- **验证**：NASM 3.02 逐条实测（上列字节与报错原文）；`test_lang_asm`
  12350 条、矩阵 1166 条（1142 条逐字节相同、不符 0）均通过。
- **教训**：
  1. 「NASM 接受了」不等于「写法合法」：新族的显式宽度与 CPU 层级都要
     单独对照 SDM，不能把 NASM 的宽容当标准。
  2. 同一次取证里对 NASM 的质疑必须逐条复核。AMX 批次初稿曾把
     `tileloadd tmm0, [rsp+rbx]` 的 `C4 E2 7B 4B 04 1C` 误判为「缺 disp32」，
     复核 SIB 表 2-2 与 iced-x86（同一串解为 `tileloadd tmm0,[rsp+rbx]`、
     长度 6）后确认 **NASM 正确**：带 SIB 时 base=100 就是 RSP，无基址的
     特例是 base=101。该误判已在 ADR-0159 §2 与 §4 撤回，未作为缺陷登记。
  3. 判责顺序固定为「SDM 原文 → 第二种解码器 → 实测字节」，三者不一致时
     先怀疑自己的读法。

## BUG-045 NASM 3.02 的 AMX-FP8/AMX-TF32/AMX-TRANSPOSE 缺少 LONG/PROT 元数据

- **日期**：2026-12-01T00:00:00+08:00
- **类别**：环境 / 外部工具（S-02 NASM 3.02，`nasm -v` 报
  `NASM version 3.02 compiled on Jun 28 2026`）——**不是本仓代码缺陷**。
- **现象**（`-f bin` 实测）：`bits 16` 与 `bits 32` 下，下列 AMX 指令被接受，
  且编出的字节与 `bits 64` 完全相同：
  1. `tmmultf32ps tmm0, tmm1, tmm2` → `C4 E2 69 48 C1`；
  2. `tdpbf8ps tmm0, tmm1, tmm2` → `C4 E5 68 FD C1`；
  3. `ttransposed tmm0, tmm1` → `C4 E2 7A 5F C1`。
  同族的 `tcmmimfp16ps`/`tcmmrlfp16ps`、`tdpfp16ps`、`tdpbf16ps`、
  `tileloaddrs` 在 `bits 16`/`bits 32` 下均被正确拒绝
  （`instruction not supported in ... mode`）。
- **判责依据**：SDM Vol.2A 的 AMX 章节规定这些指令只在 64 位模式合法
  （`tmm` 寄存器只存在于 64 位模式）；NASM 手册 F.1.102 中
  `TCMMIMFP16PS`/`TCMMRLFP16PS` 带 `LONG,PROT,X86_64`，而
  `TMMULTF32PS`、`TDPBF8PS`、`TTRANSPOSED` 缺少 `LONG`/`PROT`，
  NASM 只是忠实执行了自己不完整的元数据。
- **本仓口径**（ADR-0159、ADR-0160）：AMX 全部形式带 `B64`，`bits 16`/`bits 32`
  一律拒绝；不跟随 NASM 的接受范围。
- **验证**：NASM 3.02 逐条实测（上列字节与报错原文）；`ndisasm -b 64` 对
  `bits 64` 字节原样解回。
- **教训**：
  1. NASM 的 `LONG` 元数据在同一族内也可能不一致；新模式族要逐条核对
     `bits 16`/`bits 32`，不能只抽一条代表。
  2. 「NASM 接受了」不等于「模式合法」；AMX 的模式判据以 SDM 为准。
