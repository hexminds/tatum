# 跨 AI 接手要点（实战索引）

> **本文件不是事实源。** 决策看 `docs/adr/`（仅 Accepted）、契约看 `docs/`、授权看 `tracking/task-cards/`、每轮事实看 `.ai/sessions/`、缺陷看 `tracking/bug-log.md`。这里只收「其它 AI 接手时最容易踩、且权威文档里散落难找」的实操要点，每条给症状、判据与权威出处；出处用文档名与章节/关键词，不写行号（行号会漂移）。
>
> **同步规则**：每次开发完写交接时，把本轮新增的可复用陷阱按同一格式补进来；见 `docs/process/session-handoff.md` §4 模板与 `docs/process/ai-workflow.md` §5。`.workbuddy/` 是工具本机私有副本，不作事实源，也不从这里读取结论。

## 1. 开工、构建与环境

- 启动先量上下文：`python tools/check_context_budget.py --boot`；超 20,000 token
  先报告用户，不自行删文档瘦身。出处：`docs/process/ai-workflow.md` §2.1。
- 构建入口 `python tools/build.py -c release`（或 `-c debug|both --test`），Ninja 单配置树：
  `debug` → `build/debug/`、`release` → `build/release/`，产物在 `build/<config>/bin/`
  （单测在 `build/<config>/tests/unit/`）。跑测试用 `ctest --test-dir build/<config>`，
  **不要**加 `-C <Config>`——Ninja 下该参数无效（多配置生成器才需要）；交互式 shell 里
  ctest 需 `< /dev/null`（否则 tatum 继承终端 stdin 永久等待）。出处：`docs/operations.md` §1.6、TC-415。
- 宿主注入的大小写重复代理变量会让 MSBuild 复制环境块时报 `MSB6001`、
  全部 CL 调用失败。构建前用 Bash `env -u HTTPS_PROXY -u https_proxy -u
  HTTP_PROXY -u http_proxy -u ALL_PROXY -u all_proxy ...` 清除；只 unsets
  小写不够。出处：`docs/operations.md` §1.4、§3。
- 跑 Python 测试前 `unset PYTHONPATH`。症状不是断言失败，而是 `unit_python`
  日志混入 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED]` 后提前退出、
  没有 `Ran N tests` 汇总；合并临时文件到一个目录再删无效（守卫按整棵树计数）。
  这是环境限制，不改测试断言。出处：`docs/operations.md` §3、
  `tracking/development-log.md` 搜 `safe-delete`、`tracking/bug-log.md` BUG-002。
- 链接瞬态：`LNK1235`（`tatum_core.lib` COFF 符号表损坏）只定点删该 lib 与
  `build/src/tatum_core.dir/Debug/*.obj` 后重建；`LNK1209` 删该目标 `.pdb`
  与 `.tlog`；`LNK1168` 多半是活会话占着 `tatum-dbg.exe`。**别删整棵构建树。**
  出处：`docs/operations.md` §3。
- 并行 `cmake --build`（未显式限 `-j`）会让多个目标同时链接写同一静态库，复现上条
  `LNK1235`；删 lib 后加 `-j 1` 串行重建即可通过（`-- /m:1` 会被 CMake 当成项目名报错）。
  出处：TC-385、`SESSION-20261217-08.md`。
- 判断构建是否卡死：看 `build` 下近三分钟有没有新 `.exe`；生成/配置阶段超过 30 秒或 MSBuild 长时间无输出，先怀疑跑在沙箱里而不是机器慢。
- **Windows 上验证命令一律从 PowerShell 启动，别从 Git Bash 父会话跑**：Git Bash 父会话里 git-for-windows 的 `sh.exe` 会报 `sh.exe: *** fatal error - NtCreateDirectoryObject(\BaseNamedObjects\msys-...): 0xC0000022`，随后 `fatal: Could not read from remote repository`，凡是内部调 `git` 的用例全部失败（`git` 套件掉到 1/8）；换 PowerShell 重跑即绿。这是嵌套 MSYS2 命名对象冲突的会话环境坑，不是代码缺陷；见到该签名先换 shell，验证记录要写明启动 shell。出处：`docs/operations.md` §1.1、matum `docs/process/build-environment-requirements.md` §3。
- 外部工具走环境变量（`NASM_EXE`/`ML64_EXE`/`DUMPBIN_EXE`/`READELF`/`NASMDOC_PDF`/`BOCHS`），缺失时脚本按 SKIP 处理。文档与脚本禁止写含用户名的绝对路径；文档写 `~/...`，脚本用 `Path.home()` 或环境变量。出处：`docs/reference/sources.md` §1 第 5 条。
- MASM 探针三坑：Git Bash 需 `MSYS2_ARG_CONV_EXCL='*'`（否则 `/c` 被转成
  `C:/`）、诊断串是 UTF-16LE、取字节读 COFF 的 `.text$mn` 而不是 `/Fl` 清单。
  出处：`docs/reference/sources.md`、`docs/comparison/`。
- 改最低工具版本（如 CMake）时，`CMakeLists.txt` 只是源头，还要同步
  `technology-selection.md`、`operations.md`（三平台各一处）、
  `reference/sources.md`、`onboarding/environment.md`、`README.md`
  徽章与正文；ADR 索引与 status 的关键数字（文档数/ADR 数）也要跟。
  出处：ADR-0216、TC-305。
- On Windows SDK 10.0.26100.0, `<shellapi.h>` must follow `<windows.h>`: otherwise
  `STDAPICALLTYPE` / `DECLSPEC_IMPORT` are undefined and the whole tree fails to compile.
  `clang-format off` does **not** suppress include sorting here; keep `<windows.h>` in an
  earlier include block instead. Source: BUG-060, TC-406.

- 共享库已分层（TC-423）：`tatum_core` 拆成 `tatum_util`（叶子）/ `tatum_asm`（汇编流水线）/ `tatum_preproc`（文本预处理器），可执行文件各链所需的一层。文档与测试描述里若还写 `tatum_core` 就是过期陈述——`tests/check_docs.py` 只查文档门禁，查不到这种静默过期。单元测试目标与库的映射写在 `tests/unit/CMakeLists.txt` 的 `<test>:<lib>` 列表里，`tests/gen_test_docs.py` 认识这种冒号写法（取冒号前的名字）。出处：TC-423、`docs/operations.md` §2。
- `tests/unit_tests.py` 与同目录的 `tests/unit_tests/` 包同名时，Python 优先导入**包**（`import unit_tests` 命中 `tests/unit_tests/__init__.py`），所以薄入口里的 `from unit_tests import main` 拿到的是包内实现，不是那个薄入口文件。出处：TC-423。
- 远程 Ubuntu 主机 `ubuntu` 的 `/usr/local/nasm/bin` 由 `~/.bashrc` 追加到 PATH，仅交互 shell 生效（Ubuntu 默认 `.bashrc` 对非交互提前 `return`）：`ssh ubuntu 'which nasm'` 为空，需 `bash -ic 'which nasm; nasm -v'` 或显式路径。那台机上 `~/software/nasm-3.02*` 是用户自己的源码/构建目录，别动；临时构建只放 `/tmp/` 自建目录。出处：TC-425 会话 20261225-10。

- **macOS 11 主机的构建基线（系统工具链偏旧）**：系统 CMake 3.21 满足项目下限（≥ 3.21，`CMakePresets.json` schema 版本 3 与之一致，ADR-0275）；系统 Python 是 3.9.8（CMake 预设会钉它，脚本不得用 3.10+ 的 `pathlib` 参数，见 BUG-066），AppleClang 11 打开 `-Wpedantic/-Wmissing-field-initializers` 等告警（基线可达数百条，零告警是硬要求）。macOS 11+ 上 `/usr/lib/libSystem.B.dylib` 不在磁盘而只在共享缓存，Mach-O 静态 `MH_EXECUTE` 需要空 `LC_DYLD_INFO_ONLY`/`LC_DYSYMTAB`/`LC_SYMTAB` 与 `LC_LOAD_DYLIB libSystem` 才会被 dyld 接受，动态 `-l system` 依赖 SDK 的 `libSystem.B.tbd`。出处：TC-449–TC-453、ADR-0271/0272/0273、`docs/operations.md` §1.3。
- **macOS 上 `Path.write_text(..., newline="\n")` 在 Python 3.9 直接 TypeError**：写 LF-only UTF-8 文本统一用 `Path.write_bytes(text.encode("utf-8"))`；改生成器后既要 `python3.9 -m py_compile` 也要跑对应 `--check` 门禁。出处：BUG-066、TC-449。
- **Mach-O 对象写入器改段映射时先查不变量**：`LC_SEGMENT[_64]` 必须有 `filesize <= vmsize` 且 `sec_addr == sec_off - fileoff`；`fileoff` 自身要按最大节对齐上抬，而不是只对齐各节。`otool`/`ld -r` 的报错文案可作为判据。出处：BUG-067、ADR-0271。

- **Mach-O 可执行文件的 `__LINKEDIT` 有虚拟与文件两条推进线**：`__bss`（S_ZEROFILL）只进 `vmsize` 不进 `filesize`，所以段头 `vmaddr` 按 `data_off + data_vmsize`、`fileoff` 按 `data_off + data_filesize`（无 `__DATA` 时两者都取 `text_vmsize`）；把同一个偏移变量同时喂给 `vmaddr` 与 `fileoff` 只在无 zerofill 时碰巧正确，带 `.bss` 的镜像会被 macOS 内核以 SIGKILL 拒绝加载（exit 137）。判据：`otool -l` 的 `__LINKEDIT.vmaddr >= __DATA.vmaddr + __DATA.vmsize`。出处：BUG-074、TC-469、`docs/design-linker.md` §14。
- **macOS 上自编译 NASM 3.02 必须显式指定 Apple `ar`**：Homebrew 的 `/usr/local/bin/ar` 是 GNU ar，打出的 `libasm.a`/`libnasm.a` 会被 Apple `ld` 以 `building for macOS-x86_64 but attempting to link with file built for unknown-unsupported file format` 忽略，进而一片 `Undefined symbols`。配置时加 `AR=/usr/bin/ar RANLIB=/usr/bin/ranlib` 即可；产物放在 `temp/` 下，用 `TATUM_NASM=<path>` 并把它所在目录前置到 `PATH` 后重跑 `python tools/verify.py`（Python 侧走 `env_config`，`nasm_diff.py` 等直接 `shutil.which("nasm")`）。出处：`docs/process/environment-reproducibility.md` §环境表（nasm 3.02 基准）、`SESSION-20261228-15`。

- **macOS x86_64 dependency alignment for a parity run**: install NASM 3.02 into
  `~/tools/nasm-3.02/bin` (prefix PATH for the verify command) and copy its
  `x86/insns.dat` to `~/github/netwide-assembler/nasm/x86/insns.dat` so
  `nasm_unimplemented_gen` and the two COFF symbol-type differential cases pass instead of
  failing/SKIPping on Homebrew NASM 2.15.05. `iced-x86==1.22.0` cannot be used on Intel
  macOS because its `universal2` wheel is arm64-only (BUG-090); `tools/doctor.py` reports
  `WARN` and `iced_check_8086` stays SKIP 77. Source: `TC-518`, `TC-519`,
  `docs/operations.md` §1.3/§1.5, `docs/reference/nasm-bugs.md` BUG-090.
- **PowerShell 传给 `git commit -F -` 的提交信息会带 UTF-8 BOM，commit-msg 钩子会拒**：症状是钩子报 `commit subject must match <type>(<scope>): <ANCHOR> <subject>` 并把首字符打印成 `\ufeff`；用 here-string 管道时 PowerShell 用 UTF-8 带 BOM 编码输出。判据：报错里出现 `\ufeff`。修法：把提交信息写进文件再用 `[System.IO.File]::WriteAllText($p, $t, [System.Text.UTF8Encoding]::new($false))` 转成无 BOM，再用 `git commit -F <file>`；不要用 `--no-verify` 绕过。出处：SESSION-20261229-04（TC-464 提交轮）。

- **版本标识是构建时戳，不是运行时查 git**：`tatum --version` 输出
  `<tool> <X.Y.Z>[+g<rev12>][.dirty]`（ADR-0312），`src/version.c` 只读 CMake 生成的
  `build/<cfg>/generated/tatum_version.h`；`tools/build.py` 每次构建前按写时不变语义刷新，
  所以「改了代码没重新构建」看到的 `.dirty`/旧 rev 是正常的。`tools/version.py --check`
  只校 `CMakeLists.txt` 与 `CHANGELOG.md` 的声明版本及 HEAD tag，**不检查**工作树干净。
  出处：`docs/operations.md` §5、`docs/adr/0312-toolchain-version-identity.md`。
- **Windows 主机上 `tatum.exe` 从测试夹具写系统临时目录失败**：症状是每条用例报 `IO003: cannot open output file 't.bin'`，连 `-k` 的小集合也全红；把 `TEMP`/`TMP` 指到工作区内目录（如 `temp/`）后正常。这是本机对子进程写盘的限制，不是产品回归。出处：`SESSION-20270102-10.md`。
- **本机私有环境笔记**：仓库根存在 `.local/AGENTS.local.md` 时（gitignored，仅本机），按其指引**只在需要时**读对应主机篇（`ubuntu.md` / `silverfox.md`）；日常本地任务不要读，环境结论以 `docs/operations.md` 与本节为准。出处：`TC-535`。
- **clang-cl 第二基线（ADR-0067）**：VS 只带 `clang-format`/`clang-tidy`，编译器是另有安装的 `~/tools/llvm/c/bin/clang-cl.exe`；Ninja 下 `try_compile` 会卡在 `rc.exe`（把 Windows Kits `bin/<ver>/x64` 与 MSVC `bin/Hostx64/x64` 加进 `PATH`）。Windows 上没有可用的 UBSan 运行时，只能 trap 模式（`-fsanitize=undefined -fsanitize-trap=undefined`）：UB 落 `ud1`、退出码 `0xC000001D`、无诊断文字；验插桩数 `ud1` 不数 `ud2`。出处：ADR-0067、`docs/operations.md`。

## 2. 测试与门禁

- 运行数字（CTest 用例数、形式数、诊断码数等）只认 `docs/development-status.md` 并由命令实测；本文件与记忆里的旧数字一律不作基线。出处：`AGENTS.md` §6。
- **`tatum-link` executables carry no symbol table**: linked Mach-O images have an all-zero `LC_SYMTAB`, ELF images omit `SHT_SYMTAB`, and PE images set `NumberOfSymbols = 0`; only relocatable objects from `tatum -f <fmt>` (or images linked by an external toolchain such as clang) have symbol tables for `--disasm-symbols`. In COFF headers `PointerToSymbolTable` is at offset 8 and `NumberOfSymbols` at 12 (not 24); 18-byte records are followed immediately by the string table. For `ET_REL` ELF, `st_value` is relative to `st_shndx`, so resolve `sh_addr + st_value` rather than testing `st_value` against section VAs directly. Source: `TC-520`, `ADR-0305`, `src/disasm_symbols.c`.
- **PE import E2E tests must be self-contained off Windows**: `resolve_dll()` (`src/link/link_main.c:349`) searches `-L` paths and then `SystemRoot/System32`, which does not exist on macOS/Linux. A test that links `-l kernel32` fails with `LK006` on non-Windows hosts even when its runtime assertions are already guarded by `sys.platform == "win32"`. Synthesize a minimal `kernel32.dll` through `tatum-link -shared --def` (with one stub object, e.g. `ExitProcess=stub`) into the temp `-L` dir instead of skipping the structural checks. Source: `TC-518`, `tests/link/data_import_e2e.py`.
- 并行用例的写盘路径必须是**用例名**的函数，不能是输入文件名的函数：同一份源的正/负两路若共用中间 `.pp`，`ctest -j` 下互抢并报 `IO004`，看起来像语义 bug，串行永不复现。出处：`tracking/bug-log.md` BUG-024、`tracking/development-log.md` 搜 `BUG-024`。
- Golden 分两层：`run_case.cmake` 只跑前段比展开文本，`run_pipeline.cmake` 跑 preproc → lang 比字节。跨两段才成立的契约（如折叠后值域越界）必须端到端测；不要把「下游必然拒收的中间产物」钉成期望值。
- 自 ADR-0260 起没有 `--frontend`/`-a`/`--assemble`：`--syntax` 同时选方言与宏阶段（`tatum` 默认 `#` 卫生展开；`nasm` `%` 文本预处理；`masm`/`asm86` MASM 文本预处理），`-E` 停在展开阶段，`--no-preprocess` 直接汇编已展开输入。golden harness（`run_case.cmake`/`run_fail.cmake`）在用例未点名方言/模式时补 `--syntax=nasm -E`（`run_deps.cmake` 补 `--syntax=nasm`）；原生 tatum 用例须显式 `--syntax=tatum`。改 harness 补全规则时 `tests/gen_test_report.py` 的同一判据必须同步，否则报告里的命令与实际执行不一致。出处：ADR-0260、TC-411、`docs/design-frontends.md` §1、`docs/testing.md` §4.1。
- C 测试源码里 `//n` 会把整行注释掉（相邻字面量拼接），指令静默 0 字节时先 dump 测试实际源码再怀疑编码器。清单断言按节头定位，别写死「第 N 行」。
- `fuzz_smoke` 同时覆盖汇编与反汇编；判零发现前先看摘要里的 `assemble=` /`disasm=` 两档计数。determinism 口径是同一 seed **且同一版脚本**。出处：`docs/testing.md`、`docs/security-privacy.md` §2。
- `test_link_omf` 的 `Capture.errors` 跨用例累计、不会自动清零；新用例若断言“加载/布局无诊断”，开头必须 `cap->errors = 0`，否则会继承上一用例故意触发的错误计数，看起来像新用例回归。出处：TC-316、`test_link_omf.c`。
- 负例要真的会红：`nasm_err` 判据是「两侧都拒」，只看 NASM 返回码会把「NASM 拒、tatum 照编」判成通过（BUG-049）；补负例后要验证它能失败。出处：`docs/reference/nasm-bugs.md`、`tracking/development-log.md` 搜 BUG-049。
- 生成物只能重新生成再跑 `--check`，不得手改；审计报告重生成会打回 frontmatter 版本，`--bump` 后必须严格大于 HEAD 版本。受控文档改完统一升版，`check_docs` 的 ID 引用数等全部写完再取。出处：`AGENTS.md` §3、§8。
- 门禁不查快照数字漂移：新增诊断调用点/指令行/测试后，同一轮必须重测并刷新中英 `development-status.md` 的现状要点、指标表（诊断覆盖率、`insns.dat` 行/形式/助记符、单测检查项数、文档/ID/ADR 计数、Windows SKIP 列表），以及中文镜像文档缺失的段落（`doc_version` 只查英文源版本号；镜像 frontmatter 由 `mirror_parity` 查，正文段落仍不查）。计数来源：`check_docs` 首行、`gen_diag_codes.py --check`、`wc -l tools/insns.dat` 与生成表计数、各 `build-release/tests/unit/Release/test_*.exe` 末行。出处：TC-382、TC-383、`SESSION-20261217-06.md`。
- C 注释里写 `res*/alignb` 会在 `*/` 处提前闭合注释，报「文件范围内找到 `{`」一类级联语法错误；改注释后先看第一条错误，别从后面的行号倒推。出处：TC-297。
- Translating a status-bearing doc: translate narrative only, then diff the status
  column against the source-of-truth table (e.g. `traceability.md` vs
  `requirements.md`). `check_docs` checks ID coverage, not status equality, so a
  mismatch passes the gate silently. Move explanatory detail to another column
  rather than appending it to the status cell. Source: `requirements.md` §6.
- `lang_srcmap_build_early()` 是 `LX001`–`LX004` 的唯一源坐标重映射机制：词法诊断在主词法趟内发出，此时正式 srcmap 还没建；删早表会让 `%line` 带标记输入的错误行号退回中间流行号（`:2:1` → `:4:1`），`TestLexSourceMap` / `TestDiagSourceMap` / `TestLangIncludeAndDeps` 的相关用例会红。改 preproc→lang 交付方式时保留早表，或先在主词法趟内实现等价的增量建表并证明坐标逐字不变。出处：TC-388、`tracking/development-log.md`。
- `PP` 的输出出口有两个：`pp->out`（`FILE*`）非空时优先，`%use` 包加载靠临时重定向它来丢弃输出；为 NULL 时写 `pp->out_mem`（两段流水线的 `SBuf`）。新增写输出代码一律走 `pp_out_text`/`pp_out_putc`/`pp_out_printf`，直接 `fputs(pp->out)` 会在内存流水线里空指针或丢内容。出处：TC-388、`src/preproc.c`。
- After translating a doc, remove any stale fixup rule in
  `website/scripts/prepare-docs.mjs` that targets a phrase from the old language;
  it keeps warning "fixup target changed, skipping" on every site build. Source:
  SESSION-20261212-05.
- 红阶段断言字节要先判长度再 `memcmp`：长度不符时缓冲可能是 NULL，直接比较会崩溃而不是给出可读的 FAIL。出处：TC-298。
- 文档里的「非目标 / 未支持」陈述可能落后于实现：先查 `tools/insns.dat`、`tools/cpus.dat` 与矩阵里的对应 `tcNNN-*` 标签，再定性；确实要改 Accepted ADR 的实质结论时，新开 ADR 并给旧 ADR 加勘误注记，不原地重写。出处：ADR-0207、TC-293、`docs/process/change-control.md`。
- 依赖外部工具的新 CTest 用例不要按「工具在不在」条件注册：`gen_test_docs.py--check` 要求注册集合与 `test-cases.cmake` 双向一致，换台没装 Node/浏览器的机器就会报「写了说明但未注册」。做法是始终注册，缺依赖时命令退 77（脚本自检，或用 Python `-c` 占位）；只有整块用例都依赖某解释器时才在 `if(...)` 里注册。出处：TC-304、`docs/testing.md` §4.4。
- `gen_test_docs.py` 的 `foreach` 解析器不跨行：`foreach(t a b c\n d)` 会让循环内的 `add_test` 全部漏认，`--check` 报“写了说明但未注册”。把 `foreach` 的变量列表放在同一行即可，不用改脚本。出处：TC-309、`tests/gen_test_docs.py`。
- 文档索引漂移高发在 `check_docs.py` 的盲区：它只强制 `docs/` 根目录逐份登记与 `adr/` 索引覆盖，不查 `comparison/`、`process/` 等子目录的清单完整性，也不查索引自述与表格的一致性。审计任何子目录时按「实际文件集 vs 清单链接集」双向做差集最快；起草新 ADR 时必须同步登记 `adr/README.md`，否则门禁会因索引不覆盖而红。出处：ADR-0232 D5、TC-333、提交 `da1f544`。
- ADR 文件 frontmatter 与 `adr/README.md` 索引的 `status` 列会各自漂移：`ADR-0176` 文件 Proposed / 索引 Accepted，`ADR-0054` 两侧 Proposed 却已落地。判断某 ADR 是否有约束力前必须双向比对两处状态，并以文件 frontmatter 为准、索引为线索。出处：ADR-0232 D3、SESSION-20261212-03。
- Newly created `.c`/`.h` files are skipped by `python tools/format.py` until staged with `git add` (it scans tracked files), while `.githooks/pre-commit` runs `clang-format --check --staged` on all staged files; always `git add` new C/H files first, run `python tools/format.py`, and re-stage before `git commit`. Source: `AGENTS.md` §9, `docs/c-coding-style.md` §9.
- 中文镜像版本对齐门禁（TC-417）：`python tests/check_docs.py --mirror-parity`（CTest `mirror_parity`）
  比对 `docs/zh-Hans/` 镜像与英文源的 `version`/`last_reviewed`。改英文受控文档并升版后，
  镜像头没同步就判错；本轮不翻译镜像时，把该对路径（相对 `docs/`、正斜杠）加进
  `tests/zh_hans_mirror_baseline.txt`。镜像升版沿用英文值，逐字复制，绝不单独升版；
  镜像 `version` 高于英文源永远判错（即使在基线里）；缺镜像只是警告。
  出处：TC-417、`docs/process/document-versioning.md` §4。
- 新增 CTest 用例（`add_test`）后必须同步在 `tests/test-cases.cmake` 加一条
  `tatum_case_descr` 说明，否则 `test_docs_sync` 门禁（在 `gen_test_docs.py --check`
  之外多一层 `docs/test-cases.md` 对齐）会红；说明与注册集合双向一致，跑
  `python tests/gen_test_docs.py` 重新生成后再 `--check`。出处：TC-392、
  `tests/test-cases.cmake`。
- 快照贴近上限时，批次状态更新要「体积中性」：`docs/development-status.md` 逼近 24 KB
  上限（英文事实源，`check_context_budget.py` 判红）时别直接追加新行；把已在
  `development-log.md` 落账的旧历史行从快照里退役（快照只留当前有效事实），用腾出的
  空间放本轮新行，编辑前后各量一次 `(Get-Item).Length` 确认字节数不变。出处：TC-395、
  `tools/check_context_budget.py`。
- When an Accepted ADR changes a platform-boundary contract, audit tests written for the
  superseded implementation: a stale test can keep asserting the rejected behavior and leave
  the suite red (e.g. `test_console` still checked `GetConsoleOutputCP()` after ADR-0252 moved
  output to `_O_U8TEXT`). Read the ADR and the module header before changing the test. Source:
  ADR-0252 D3, TC-406, BUG-059.

- 计划类文档的 frontmatter `status:` 只能取 Accepted / Archived / Deprecated / Draft；想表达「已做完」写正文里的 "Status: Done."，别把 frontmatter 写成 `Done`——`check_docs` 会判非法值。出处：TC-423、`docs/plan/architecture-remediation-plan.md`。
- 英文受控文档升版后，其中文镜像立刻变成「落后」：`tests/check_docs.py --mirror-parity` 只接受登记在 `tests/zh_hans_mirror_baseline.txt` 里的落后项（路径相对 `docs/`、POSIX 写法）。翻译滞后是常态，改完英文源要么同步镜像、要么登记基线，否则门禁红。出处：TC-417、TC-423、`AGENTS.md` §1。
- 拆巨型单测程序时用「检查项总数守恒」当判据：拆分后各程序末行的 `N checks passed` 之和必须等于拆分前那一个程序的总数（TC-423：15205 = 628 + 231 + 531 + 13815）。只看「全绿」抓不到丢用例。出处：TC-423。
- `python tools/format.py` 只管 git 跟踪的 `src/**` 与 `include/tatum/**`，不要传 `tests/` 路径：它会对测试文件套用 `src` 的 `.clang-format`，把整份单测重排成数千行无关差异（门禁 `--check` 本就不看 tests）。误传后直接 `git checkout -- <test file>` 再重打本轮新增块。出处：TC-500 接手轮。
- 接手时验证已改完但尚未落盘的数据卡：可用「备份 `tools/cpus.dat` 与生成表 → 用 `git show HEAD:tools/cpus.dat` 覆盖并重生成 → 跑目标用例复现红相位 → 还原备份并核对 md5」补红相位证据，比开新 worktree 全量重编快。出处：TC-500 接手轮。
- **Windows 版 ASan 没有 LSan**：不做泄漏检测，「零发现」只覆盖越界 / UAF / 栈与全局溢出。出处：`docs/testing.md` §1.1、ADR-0055。
- **`tools/bench_memory.py` 仅 Windows**：峰值取 `PeakWorkingSetSize`，不能读 `RUSAGE_CHILDREN`（那是所有子进程的历史最大值）；前端内存约「源文本 ×19 + 约 10 MB 地板」。出处：`docs/design-frontends.md`。

## 3. 指令表与编码器

- 指令行为由 `tools/insns.dat` 驱动；第一层补码只加 `insns.dat` + `tools/xref_access.dat` 并重新生成，编码器源码零改动；反汇编因唯一源自动获得解码。候选不等于缺陷：先探针证伪，每条候选独立 ADR/TC。出处：`docs/guide-add-instruction.md`、`docs/design-insn-tables.md`、ADR-0115 D5。
- 生成器硬约束：同一助记符的形式必须相邻（`forms of 'x' must be consecutive`）；EVEX 行在非 EVEX 行之后；别名行紧跟原助记符的其它形式（否则用 `ASMONLY` 只进汇编索引）；新增 `[isa]` 键必须追加在 `[isa]` 段末，插中间会重排后续掩码。`$group` 按「成员 × 模板」交错展开，某成员要单独挂 EVEX 行只能把它从组里拆出。出处：`docs/design-insn-tables.md` 各批次节、ADR-0174/0175。
- `xref_access.dat` 按操作数个数拆档（如 `add:2` / `add:3`），不拆生成器直接报 `has 2 operand counts`。助记符自 ADR-0141 D4 起放行 `_`，别为绕过校验改名。
- `LstRec.sec` 初值必须 `-1`：`0` 是合法段号，首趟失败语句会按段 0 取段名而崩溃（Debug 崩、Release 不一定复现）。出处：ADR-0039。
- `insn_db_lookup()` 表查先于手写分派，同一助记符不能两处登记；表序即优先级，不做「多匹配取最短」。`Form`/`InsnForm` 新字段一律关键字传，新增 `kind` 分支必须 `elif`。
- 宽度与立即数：`imm8` 值域 `-128..255`，匹配/发射必须同源调用 `imm8_ext_fits(v, imm_target_width(...))`；`iz` 的 `sgn` 必须 false。`mem_w` 是操作数宽度，远指针用 `-2` + `F_MEM_MODE`；`N66` 表示任何宽度都不发 `66`（8C/8E 例外见 ADR-0018）；`N64` 旗标 ≠ `FIXED.n64`。
- `decl_w` 不是一律「立即数字段宽度」：GPR 的 `STK` 形式（`push imm`）里它是**操作数尺寸**（word→2、dword→4、qword→8，字段仍 imm32、无 REX.W，byte 只走 6A）；`strict` 仍是字段宽度。两者别混。出处：ADR-0214 D1/D3、`docs/design-insn-tables.md` 2026-12-10 节。
- `check_insn_tables.py` 会断言生成初始化器的固定前缀（`.no66 = %d, .op16 = …`）；新增旗标字段要像 `r2ok`/`opt2` 一样放进尾部条件初始化器，插在固定前缀中间会让门禁误报「生成器未更新」。
- 前缀与模式：`0x66` 唯一判据 `want_size_prefix()`；`0x67` 与段前缀在语句级发射，改发射点要连带改 `body_shift` / `resolve_rip_fixes`；地址尺寸由操作数决定，别照抄 `want_size_prefix`，否则 `mov rax,[rbx]` 多发 `0x67`。`0x9B`（WAIT）必须发在段超越与 `0x67` 之前，且 `SBuf.data` 是 `char *`，判首字节要转 `unsigned char`。
- APX/AVX-512 易混标志：`EVEX.b` 在 map4 是 ND（旧的「恒为 1」标志已撤），`aaa` bit2 才是 NF；`NFOK` 允许、`SEL` 只由显式装饰符选中、`NOOPT` 关闭 NASM 省略操作数规则（否则 `add rax, rbx` 静默补成三操作数）、`LIG` 防止 GPR 被推成 LL=0 误触 AVX-512VL 门控。反汇编只在 map4 解释 NF，`bcst` 判据要排除 `f->evexb`，`rnd` 同理。出处：`docs/design-insn-tables.md` 搜 `NOOPT` / `NFOK`，ADR-0170、0174、0175。
- `cpus.dat` 新键追加 `[isa]` 段末、型号行只在行尾追加，且必须在 `syntax` §9.3 登记；`check_doc_cpu_names.py` 会把该节反引号词当 CPU 名校验。
- `FIXED.m64.<bytes>` 一行同时给「仅长模式」门控与字面 REX.W 字节；反汇编对 FIXED 行按 rank 0 优先，补 `sysretq` 这类名字只需一行数据、C 零改动。若新行撤销了旧命名约定（如 TC-046 的「助记符名以 SDM 为准」），同一批必须改 `insns.dat` 注释、`syntax-v0.1` §9、`design-insn-tables` 与归档对比报告的旧说法，别留下两套口径。出处：TC-390 / PLAN-P28 §3 M1、ADR-0001。
- **3DNow! 的 imm8 是指令身份不是操作数**：`kind=10` + `InsnForm.suffix`，`0F 0F /r` 后的 imm8 排在 ModRM/SIB/disp **之后**，别改成 `+ib`。出处：ADR-0043、`docs/design-insn-tables.md`。
- **GFNI**：`affineqb`/`affineinvqb` 是 `0F3A CE/CF` 且 **VEX.W1**（W 是操作码的一部分）；`0F3A 6E/6F` 非法。出处：`docs/design-insn-tables.md`。
- **`vpcompress*` / `vpexpand*`**：压缩目的在 `ModRM.rm`（`/s`）、扩展目的在 reg（`/r`）；元组按元素尺寸取 T4/T8，不是 TFV。出处：`docs/design-insn-tables.md`。
- **`expect_nops()` 的返回值不是「编码成功」**：新加 `continue` 路径要问「全被跳过时谁报错」；`les`/`lds` 在 bits 32/64 会静默出 0 字节。出处：`src/lang_asm.c`。
- **标签名拒绝集（ADR-0015）**：`reg_lookup` 命中、`width_prefix` 命中、字面 `st` 不能当标签名；只判顶层裸名且两趟都判；不拒助记符/伪指令/`far`/`short`/`rep`/`lock`，局部 `.ax:` 豁免。出处：ADR-0015。
- **类型词与寄存器**：`gprW` 覆盖 16/32/64 且排 8 位（`F_NO_BYTE`）；`r32`/`r64` 没写 `gw`，放第一操作数会报「operand size required」。`regs.dat` 能力列填 isa 键（如 `x86-64`）不是 CPU 名；`tr0`/`cr1`/`cr5` 报 `undefined symbol` 是刻意的。出处：`tools/regs.dat`、`docs/design-insn-tables.md`。
- **改立即数码要同步五处**：`IMM_CODES`、`IMM_RANK`（须显式给秩）、`ENC_GPR_RE`、`imm_code_width`、发射 switch 与 `build_rex` 的 W 判据；`mov gpr64, imm` 三选一（`B8/o+idz` 零扩展 5 字节不发 REX.W / `C7/0+iz` 负数 7 / `B8/o+io` 10）。64 位操作配 32 位立即数须 `(int64_t)(int32_t)v == v`；有意偏离 NASM：`and rax, 0xFFFFFFFF` 报错。出处：`docs/design-insn-tables.md`。
- **能力门控按函数写、不按指令写**（`enc_desc_mem` 服务 `sgdt` 族与 `invlpg`，386 那条按调用点传 `feat`）；「整段操作码空间不存在」用映射级规则且 `br==0` 不能省；`FIXED` 行没有 `map`。写 `bits 64` 负例不要带 `cpu 386`，探针用 `cpu x86-64`。出处：ADR-0044、`docs/design-insn-tables.md`。
- **`0F 0D` 三条各挂来源**：`/0`=`amd3dnow`、`/1`=`prefetchw`、`/2`=`prefetchwt1`（只有 `knl`）；`cpu sse`/`haswell` 拒 `prefetchw` 是故意的收紧。出处：ADR-0044。

## 4. 反汇编与往返

- 唯一数据源是 `insns.dat`，**别另立解码表**；索引是「(形式, 桶) → 一条边」，一个形式可占多个桶（`/o` 八连操作码、分支短形式、x87 组号、3DNow! class 3），用链指针会让多桶插入互相覆盖。出处：`docs/design-disassembler.md`。
- 三个手写族在候选循环**之前**试：字符串 `A4`–`AF`、`in`/`out`、`0F 00`/`0F 01` 描述符组；它们不在 `insns.dat`，只查表会全退化成 `db`。
- 宽度三坑：`compute_widths` 必须看 `REX.W`；64 位地址模式位移是 disp32（符号扩展）；SSE 的 `F2`/`F3` 被形式 `pp` 吃掉后不能再按 rep/repne 写前缀。VEX/EVEX：store 判定排在组号校验前；`vx` 宽度由 `VEX.L` 推；`W` 严格相等；16 位 `C5`/`C4` 是 LDS/LES。`LL=11` 可能是 `{rz-sae}` 而非非法长度。
- 传统映射：`REX.W` 是形式的一部分（没有 WIG）；`FIXED` 行不接受未内嵌前缀；强制前缀按出现顺序比；`N66` 要进 `width_ok()`；`cr`/`dr`/`tr` 描述符 kind 是 12/13/14。第一趟有结果就不跑第二趟，否则 `66 90` 会被换成 `nop`。
- 全量往返脚本三处工程坑：子进程 `stdin=DEVNULL` + `timeout`（曾因等 stdin 卡死 30 分钟）；每次 `mkdtemp()` 独占目录（两条扫描并行会互踩写死的 `temp/rts*.bin`）；`db` 分解按失败判（否则能「凑」回字节等于没认出来）。不同版本的切词口径数字不能混比。
- 吞吐成本按「行」付，`lang_disasm_print_row()` 占 74–91%；别用 `/dev/null` 量吞吐（写设备慢约 1.4 倍）；`db` 行长度没有上界，字节列尾巴必须按块刷出，定长缓冲会栈溢出而 golden 不覆盖行长。出处：`docs/design-disassembler.md` §8.8。
- CLI 入口是 `--disasm --disasm-bits 64`，没有 `-b`（报 `CL011`）；`tatum-dbg` 没有 `--disasm`（报 `DB007` 属预期选项错误）。批处理着色/诊断用 `tatum`，交互式行编辑用 `tatum-dbg`。
- `push imm` 的尺寸文本分两层：`0x66` → 操作数尺寸词（`word`/`dword`，按 `c->opsz` 判，不能用立即数长度——`66 6A` 的 n=1）；值放得进 `int8` 且 `imm_short` 时还要 `strict` 钉住 68 字段。两者同时成立只写一次。出处：ADR-0215 D3、`render_imm()`。
- `src/lang_cpu_tables.h` **和** `src/lang_cpu_tables.c` 都是生成物（`tools/gen_cpu_tables.py`）——给 CPU 表加公共函数必须同时改生成器模板（hdr.append / src.append 两处）再重新生成，手改会被 `insn_tables_gen` 门禁判死。出处：TC-527。
- 解码器的门控真相是**并集**：`InsnDef.feat`（def 级，如 fma 组）∪ 命中形式 `InsnForm.feat`（形式级，如 avx512f）——EVEX FMA 的最小门控因此是 `AVX-512F, FMA` 而非单 `avx512f`；显示名来自 `CPU_FEAT_NAMES`（`AVX-512F`/`AVX`/`XOP`），不是 `cpus.dat` 键名。出处：TC-527、`lang_cpu_tables.c`。
- AVX-512 位移走 **disp8×N 压缩**：`[rax+rcx*4+64]{1to16}` 实际编码 disp8=0x10×4，解码渲染 `+0x40`；N 由 `InsnForm.tuple` 导出（`255` 特例为 `16<<vl`），解剖报告要标 `0x10 x4 = +0x40`。出处：TC-527、`lang_disasm_render.c`。
- tatum 原生方言**默认 bits 64**（`lang_asm_internal.h`），NASM 系方言默认 16（`preproc.c`）——「内联汇编一条指令」类工具（如 `--explain`）的缺省宽度按方言取，不能照抄 `--disasm-bits` 的 16。出处：TC-527、ADR-0310 D1。
- **EVEX 解码补充**：保留值按取反后判（编码器对 role 0 传 `vvvv=0`，解码回 0）；`tuple=255` 是 `.TFV`（`16 << LL`）不是 255 字节，且 `disp8_scale` 必须在 `decode_modrm()` **之前**设；`{1toN}` 的 N 取数据行 `BC<N>` 而不是按宽度比算；`vzx`/`mvzx`/`zmm` 的 flags 是 64 不是 1（只判 `& 1` 会掉进 GPR 分支）；寄存器形式与内存形式同编码（`vpmovdb xmm,zmm` 与 `m128,zmm`）必须按描述符裁决（`form_rm_ok()`）；`role 0` + 固定组号的单操作数形式（`vgatherpf0dps vsibz`）目的就是 rm 自己。出处：`docs/design-disassembler.md`。
- **重复前缀与 `, 1` 渲染**：`movs`/`stos`/`lods` 只认 `rep`，`cmps`/`scas` 必须 `repe`/`repne`（`rep cmpsb` 汇编器拒收）；`D0/D1` 的 `, 1` 编在操作码里，`ilen == 0` 时直接写 `1`。出处：`docs/design-disassembler.md`。

## 5. 对象格式与调试信息

- 格式限制唯一关口是 `reloc_add()` / `reloc_type_supported()`，别在各发射点
  自查（新增发射点必漏）。加数不重写：ELF `PC32`/`PLT32` 是 `field − 4`，
  COFF `REL32` 与 Mach-O `SIGNED`/`BRANCH` 字段里直接是 A。出处：
  `docs/design-object-files.md`、ADR-0041。
- ELF32 `Rel` 无显式加数，由 writer 回填被重定位字段；`.rel.<name>` 是独立节。COFF 节数据首尾相接不填充、`VirtualSize` 恒 0；win32/win64 共用 writer，改 64 位分支前先看 32 位分支。Mach-O 32 位绝对合法（与 64 位相反）。
- 两处对拍刻意差异不要「修」：Mach-O 节 addr/offset 按 align 上抬填零、节内重定位按 addr 升序；macho32 加数写 0。对拍用结构归约（节名、字段偏移、语义类型、目标），不整文件逐字节。出处：`docs/design-object-files.md` §8/§9。
- 调试信息（ADR-0102）：ELF `aranges` 的 `high_pc` 写常量、表头后补到 16（ELF32 也要）；COFF 无空首符号、`-g` 首条 `.file`；`SECTION`/`SECREL` 只这两类回填 addend；CodeView 子节 4 字节对齐。未链接 win 对象 `llvm-symbolizer` 出 `??:0:0` 不是 bug。
- `tatum-link` 的 ELF64 路径按输入前 4 字节分派；读端要处理两类“非符号”重定位：`STT_SECTION` 按“输出节基址 + 输入节基址 + 加数”换算，`SHN_ABS` 的 `sec` 是 `-2`（不能像未定义那样判 `sec<0` 就报 `LK005`）。`R_X86_64_16/8` 是绝对地址，超过 64K/256 会按 `LK008` 拒绝，测试要用 `SHN_ABS` 小常量。静态产物在 Windows 上不能运行，可用 Python 解析 ELF 头/程序头/节头核对 `ET_EXEC`、`PT_LOAD` 与重定位字节。出处：TC-309、ADR-0220。
- ELF 动态产物用立即绑定：`.got.plt` 前 3 槽保留，`.dynamic` 只写
  `DT_JMPREL/DT_PLTRELSZ/DT_PLTREL`，不写 `DT_RELA` 系列（没有 `.rela.dyn`）。
  非 Windows 写出后 `fopen` 不带执行位，需 `chmod 0755`。出处：ADR-0220 D3/D4、TC-309。
- 给 `Asm` 加字段必须同时写进 `asm_init()`：`relax_step()` 的 `Asm cur` 是**未清零的栈对象**，漏初始化会让 `n_*` 变成 `0xCCCC...`，表现为所有汇编（含 `-f bin`）`0xC0000005`。判据：调试器里新字段为 `0xCCCCCCCC`。出处：TC-313、`lang_asm_output.c`。
- OMF 组相关：组名/组内 `SEG` 的 FIXUPP target 写组（`0x55`），组内 16 位偏移 frame 写组（`0x14` + 组索引 + 段索引）；链接器 frame=target 必须按“目标所在组”解析基址，否则跨模块外部符号会静默错位。出处：ADR-0223 D9、`design-object-files.md` §10、`design-linker.md` §16。
- 读 OMF 测试字节时注意 `LNAMES` 首项是**空名**（下标 1 为空串），节名从下标 2 开始；手写夹具用错下标会得到 `.seg1` 之类的默认名。出处：TC-313、`omf_seg_name`。
- 重排输出节必须**物理重排** `LinkImage.secs` 并重映射所有节下标引用（符号 `sec`、重定位 `target_sec`/`frame_sec`、组成员；入口在重排后解析）。只改 RVA 分配顺序会让 `link_mz_build` 的镜像顺序与段基址脱节。出处：TC-314、ADR-0223 D10、`link_omf.c`。
- `LIDATA(0xA2)` 的 `Repeat Count`/`Block Count` 是**固定 2 字节**（不是变长索引）；`Block Count == 0` 时再跟 1 字节 `count` 和 `count` 字节字面数据。按变长索引解码会整条错位。出处：ADR-0223 D13、TC-317。
- 一个 LEDATA/LIDATA 记录之后必须**立即**跟属于它的 FIXUPP；块内切出多个数据记录时按子记录各自发修正，不能事后统一发。LIDATA 的 `last.len` 要登记**展开后**长度，否则紧随 FIXUPP 会误报越界。出处：TC-317、`lang_obj_omf.c`、`link_omf.c`。
- 新 `.c` 文件用到 `str_dup`/`str_dup_n` 必须显式 `#include "strutil.h"`。MSVC 旧警告级别下隐式声明只报 C4013，不阻断构建；返回 `int` 会把 64 位指针截断，症状是 `strcmp`/`strlen` 处 `0xC0000005`，而不是编译错误。判据：构建日志搜 `warning C4013` 或 `indirect level mismatch`。出处：TC-321、`.ai/sessions/SESSION-20261211-10.md`。
- Microsoft Library 的字典偏移是**成员头**起点（不是数据起点），第二个链接成员的成员序号是 **1 基**；符号到成员的映射不一定是「每个成员连续同名」——`app.obj` 只定义 `start`、库里 `other/msg` 时，第一链接成员偏移是 `[app, lib, lib]`，第二链接成员序号是 `[1,2,2]`。写测试断前先用 Python 解析出实况，别按直觉排。出处：ADR-0226、`link_lib.c`、`tests/link/ar_e2e.py`。
- `tatum-ar` 的归档字段固定 `0`、成员顺序即命令行顺序，两次 `r` 必须逐字节相同；成员名 >15 字节走 `//` 长名表并用 `/偏移` 引用，15 字节仍可直写（字段 16 字节，读取器会裁尾随空格）。出处：ADR-0226 D3、`tests/unit/test_ar_lib.c`。
- 归档合并/删除的成员所有权：同名替换必须**先** `ar_member_free` 旧项再整体赋值；删除压缩数组时只 free 被删项，`keep < i` 的搬移会在尾部留下重复指针副本，超出 n 的槽不能再 free。出处：TC-322、`ar_main.c`。
- 合并前要对既有归档每一条成员重跑 `ar_omf_scan`（外部 `lib.exe` 的 far `COMDEF` 会报 `AR002`）；命令行内同名 basename 必须在合并前单独判 `AR005`——`ar_lib_build` 的查重发生在替换之后，名字已唯一，覆盖不到。出处：ADR-0227 D3、TC-322。
- 改写既有归档（`r` 合并、`d` 删除）必须先写同目录 `<archive>.tmp` 再 `outfile_commit`：直接覆盖时写到一半失败会毁掉用户唯一副本。出处：ADR-0227 D5。
- 链接器的 `LK005` 是**未定义符号**，`LK029` 是静态库打不开或归档损坏；归档删掉成员后 `-l` 报的是 `LK005` 而不是 `LK029`。出处：TC-322、`diag_codes.def`、`tests/link/ar_e2e.py`。
- 写 COFF 归档单测时**复用文件内 builder**（`ar_put_hdr` / `build_coff64_obj` / `build_short_import`），别手写归档头：一次红灯就是手写字段 `" /      "` 与 `ar_put_hdr` 产出的 `"/"` 名字域不一致导致 `link_lib_load_mem` 失败——是夹具假阴性，不是链接器缺陷。压测红灯先证夹具字节正确，再判产品缺陷。出处：TC-380、`tests/unit/test_link_pe.c`。
- 多函数 SEH 不需要产品代码：`link_pe.c` 的 Exception Directory 就是 `.pdata` 的 RVA + size（`opt + dd + 8*3`），N 条 RUNTIME_FUNCTION 只需 N 个 ADDR32NB 重定位，链接器按节大小自动覆盖；测试断言 size == 12×N 并逐字段核对即可。出处：TC-380、`link_pe.c:429-431`。
- `tatum-link` 新 CLI 选项的校验放进 `link_main.c` 按格式的校验块（非法组合 `LK009` + exit 2），布局期地址溢出才是 `LK008`（exit 1）：`--lma-base` 只在静态 ELF 生效，校验时动态性看 `libs.n > 0`（`-l` 导入在更后解析）；`LinkImage` 默认 `lma_base = image_base`、`has_lma = false` 保证缺省输出逐字节不变；溢出判断用无符号 `image_base > limit - image_end`，直接写 `base + end` 会回绕成 0。出处：TC-382、ADR-0240、`link_elf_out.c`。
- `tatum-link --subsystem` 的名称→PE 子系统码是一张 `link_main.c` 内静态表（`console` 3 / `windows` 2 / `efi_application` 10 / `efi_boot_service_driver` 11 / `efi_runtime_driver` 12，ADR-0299）；`link_pe_build` 已按参数写 `opt+68`，加值不用改 `link_pe.c`。零导入 PE32+/PE32（不传 `-l`）本就无 `.idata` 且导入/IAT 目录为 0，`--reloc` 显式给 `ADDR64`→`DIR64` 并清 `RELOCS_STRIPPED`，不随子系统自动开；结构断言放全宿主的 `tests/link/uefi_e2e.py`，别塞进 Windows-only 的 `pe64_e2e`。出处：TC-499、ADR-0299。
- 链接器要合成「被引用但未定义」的符号时，必须在**导入解析之前**把它们从候选里排除：`link_elf_imports_resolve` / `link_imports_resolve` 在布局前遍历 `sec == -1 && used` 并直接报 `LK005`，布局函数根本不会执行（症状：在布局入口加日志也看不到，只看到加载期的符号登记）。格式门控用 `img->coff`（COFF→PE）与 `!elf_dynamic`（静态 ELF），OMF/Mach-O 保持原错误。出处：TC-391、ADR-0245、`link_import.c`。
- **flat binary 里多个输入节各自按自身对齐拼接，不是首尾相接**：`--oformat=binary` 的输出中，同一输出节（如 `.text`）的多个输入节各按节对齐（`.text`=16）就位——`boot.o`/`kern.o` 各一条 `ret` 时镜像是 `C3`@16 与 `C3`@32（中间 15 字节零），不是相邻的 `C3 C3`。写逐字节夹具前先按「输出节顺序 + 每输入节对齐」手推，再用 Debug/Release 两个构建带字节核对；`.bss` 只占内存不写文件，`_end` 仍按内存 VMA 计。出处：ADR-0246 D3、TC-396、`tests/link/bin_e2e.py`。
- 含内部点号的节名在 `asm_section()` 记号层拼名并校验（ADR-0274 / TC-454）：tatum 切成 `.`/`text`/`.`/`boot`，masm 切成 `.text`/`.`/`boot`，nasm 已把点号留在标识符里；词法器还会把 `..boot` 整体扫成单个 `IDENT`，所以校验必须覆盖以 `..` 开头的标识符，否则 `.text..boot` 会错报 AS153 而不是 AS295。COFF 长名写出器发 `<Zeros=0><Offset>`（不是 `/<offset>`，但 `objfmt_coff_name()` 两种都解），字符串表首 4 字节是表长，名字在 `strtab + offset`；`tatum-link` 的 PE 输出会按 `coff_canon()` 规范化自定义 COFF 节名。出处：ADR-0274、`src/lang_asm_directive.c`、`src/lang_obj_coff.c`、`src/link/link_coff.c`。

- **读取容器格式按规范结构体逐字段核对偏移**：Mach-O `segment_command_64` 的 `initprot` 在 +60、`nsects` 在 +64（32 位 +44/+48，段头 72/56 字节），读错会把 `flags` 当 `nsects=0`，探测静默回落 flat。PE 的 `SizeOfRawData` 按 `FileAlignment` 补齐（7 字节 `.text` 常写 512），解码长度须用 `VirtualSize` 截断；COFF 对象 `VirtualSize` 为 0 才用 raw size。非 x86 机器（ARM/IA64/AArch64）不识别、回落 flat。出处：TC-517、`src/disasm_container.c`。

- **DWARF 的 `.debug_line` 文件表只有一条 `file_names` 表项**（ADR-0099 D2）：CU `DW_AT_name` 与表项都取首个产出字节的 `.text` 语句所辖 `%line` 标记的文件名，无标记时回退输入路径；多文件标记仍共用这一条（首个产出字节的语句决定）。行号与文件名共用 `lang_ir_debug_line()` / `lang_ir_debug_file()` 的 `lang_srcmap_find()` 判据，别在 `dwarf.c` 里重扫 `%line` 文本。CodeView 路径仍用输入路径。出处：ADR-0099 D3、`BUG-094`、`TC-533`、`src/dwarf.c`。
- **格式判据统一走 `lang_fmt_is_obj(f)`**（`f != LANG_FMT_BIN`），32 位用 `lang_fmt_is_obj32()`，名字用 `lang_fmt_name()`；别写 `== LANG_FMT_ELF64`。出处：`src/lang_obj.h`。
- **ELF32 结构体与重定位**：`Ehdr` 52、`Shdr` 40、`Elf32_Sym` 16（`name/value/size` u32 + `info/other` u8 + `shndx` u16）、`Rel` 8（`r_info = sym<<8 | type`）；`.rel.<name>` 是独立节（`sh_link`=symtab、`sh_info`=目标节、`entsize` 8、`addralign` 4）；类型映射 `R_386_32`(1) / `PC32`(2) / `16`(20) / `8`(22)。出处：ADR-0048、`docs/design-object-files.md`。
- **Mach-O 32/64 结构体尺寸**：头 28/32（32 位无 `reserved`），`LC_SEGMENT[_64]` 56+68N / 72+80N，`nlist` 12 / 16；macho32 重定位全是 `GENERIC_RELOC_VANILLA`(0)，语义靠 `pcrel`/`length`。macho32 加数写 0、本地目标 `extern=0` 编码不同，对拍须屏蔽重定位字段并比节字节（flags 掩 `0x300`）。出处：ADR-0048、`docs/design-object-files.md` §9。
- **`type <name> <kind>`** 是独立指令（`function`/`object`），不是 `global foo:function` 后缀；可前置、可作用于本地与 extern。`function` → `STT_FUNC` / COFF `0x20`，`object` → `STT_OBJECT` / COFF `0`；`st_size` 恒 0；`split_operands` 只按逗号切。出处：ADR-0046。
- **结构对拍脚本**：`tests/compare_nasm/` 的 `coff_struct.py`、`macho_struct.py`、`obj32_struct.py`，缺 NASM 返 77；`CASES` 支持「NASM 侧另一份源」（tatum 写 `[g]`、NASM 写 `[rel g]`）。重定位归约为 `(节名, 字段偏移, 语义类型, 目标)`，不比 `align`、节文件偏移、Mach-O `addr` 与 COFF 节 flags。出处：`docs/design-object-files.md` §8/§9。

## 6. 诊断

- 码是必需契约：新增调用点必须带码，`diag_codes_check` 按覆盖率判红；接口名是 `diag_error_c_at`（码在前、位置在后），不是 `diag_error_at_c`。填完码先看生成器的分母有没有变（写错接口名时分母从 586 掉到 394）。
- **复用已有码加新调用点也会漂移**：`docs/diagnostics.md` 的覆盖率计数随调用点变，哪怕码数不变——新增一个带码调用点（无新码）就会让 `diag_codes_check` 判红。此时重跑 `python tests/gen_diag_codes.py` 重新生成 `docs/diagnostics.md`，并把该生成物补进任务卡白名单（「无新诊断码」≠「不改 `docs/diagnostics.md`」）。出处：TC-398（`AS185`/`AS279` 复用致 1577→1579）。
- 前缀按模块划分（`CL`/`IO`/`LX`/`PA`/`EX`/`PP`/`AS`/`SY`/`OB`/`DS`/`DB`）。码族按**修复动作**划分：同义同修复合并，动作不同拆码（ADR-0056 D8）。
- `warning`/`note` 可按码或前缀抑制，三来源并集且只做加法；`error` 不可抑制。被抑制的诊断原地丢弃，`Diag.suppressed` 单独计数；汇总行绕过抑制表。
- 出口侧诊断不共用 `diag.c` 渲染器：`disasm_sink` 与 `dbg_sink` 各自实现。DS 坐标用 `line` 承载字节偏移，空位置写 `-1` 不能写 `0`（偏移 0 合法）。`tatum-dbg` 的 `main()` 顶部就 `diag_init` + `diag_bind`，否则参数错误会被渲染成 `tatum:` 前缀。裸 `fprintf(stderr, ...)` 只允许在 `*_sink` 内。
- 新增 AS 码先 `grep -n 'DIAG_CODE(AS' src/diag_codes.def` 找**实际最大号**，不要按文档里最后出现的号推断：编号必须连续，重复码会让 `gen_diag_codes.py` 直接报「码重复」。本轮 `AS270` 已被 `{rex2}` 占用，MASM 码实际取到 `AS282`。出处：`docs/diagnostics.md`、ADR-0217 D5。
- 改诊断文本前查文本级消费者：`diff_lexer_dfa.py` 的 `C_ERR_RE` 与 `tests/golden/run_fail.cmake` 的 `EXPECT_ERRORS` 都认特定格式，放宽等于关掉无码回归探测点。出处：`docs/testing.md` 与 ADR-0056/0057/0058。
- **`too many errors (limit N), stopping`** 由 `diag.c:report_limit` 发出，归 `CL016`（`--max-errors` 触发，属选项生效）。出处：`docs/diagnostics.md`。
- **抑制实现坑**：C 侧判级别要查生成表 `src/diag_codes_table.h`（`{码,级别}`，`diag_codes_check` 第 6 条验）；校验函数必须放 `src/diag_suppress.h` 的 `static inline`——`test_config` 只编 `config.c` 不链核心库，放 `diag.c` 会 `LNK2019`。抑制来源三处并集：`TATUM_SUPPRESS` → 配置 `"suppress"` → `--suppress`；只做加法，没有 `--unsuppress`（要绕开配置用 `--no-config`）；指定 error 码报 `CL017` 退 2；生效表在 `--show-config actual` 的 `suppress` 键回显。出处：ADR-0057。
- **`--show-suppressed`**：末尾 `tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12`；计数按**命中的码**不按用户写的规格（`--suppress PP` 也要看到具体码），顺序=首次命中，上限 32 个不同码 → `+N more codes`；汇总行走 `emit()` 绕过抑制表（否则 `--suppress CL` 会把自查关掉）；槽位按值嵌进 `Diag`，只做 CLI 开关不进配置/环境变量。出处：ADR-0059。
- **DS 汇总判据**：`--disasm` 的 `DS001`–`DS005` 全 warning、默认开、按类只报首条；被抑制的类不进汇总——看 `diag_warning_count()` 的增量，不要另起计数器。`tatum-dbg` 的 `DB001`–`DB008` 全 error，所以不可抑制。裸 `fprintf(stderr, …)` 门禁按花括号配平 + 函数名后缀判，只允许在 `*_sink` 体内。出处：ADR-0058、`docs/diagnostics.md`。
- **覆盖率口径**：除 `diag_*` 直接调用，还按结构特征识别「形参含 `const char *code` 且函数体出现 `diag_*_c` 的静态出口」的调用点；`TatumDiagSink` 带 `code` 参数，sink 实现点含 `tests/unit/nasm_macros/`（通配 `tests/unit/*.c` 会漏）。出处：TC-075、`src/diag.c`。

## 7. 前端与 tatum-dbg

- 三个前端 `preproc`（默认只展开）/ `lang`（只汇编）/ `asm`（两段都做），没有隐式切换；`-E` 是取展开文本的显式入口。`-o` 一条命令只承载一种产物；无 `-o` 派生到 cwd（stdin 报 `CL021`），`-o -` 与没给 `-o` 必须分开。出处：ADR-0071/0072、`docs/syntax-v0.1.md`。
- 注释字符方言相关：tatum 下 `;` 是同行语句分隔符、`;;` 才是注释；仅 nasm 方言下 `;` 是行注释。lang 前端没有注释语义，golden 说明注释一律用 `;;`。
- 文本全部借用 `LangPool`（`const char *`），释放顺序 IR → module → pool；`lang_toklist_free` 只 free 数组，它同时服务四处释放，改它等于改四处语义。对象文件符号名仍自有。出处：`tracking/development-log.md` 搜 LangPool。
- `%assign` 只存数值（`'ab'` 折成 25185），要字符串宏用 `%define`；`trunc(...)` 必须占满整个操作数，不进表达式解析器；`#expr` 只活在宏层，不进汇编操作数；`syntax` 没有 `equ`，常量用 `#const`。出处：ADR-0051/0061、`docs/syntax-v0.1.md`。
- `-l` 两个前端都收但内容不同：lang 出汇编清单（含地址/字节/symbols/xref），preproc 只出预处理清单。`-l` 与 `--emit-asm`/`--dump-tokens`/`-M` 互斥；旧的 `--list requires --frontend=lang` 契约已删除。
- `%line` 由 lang 认，尾随宏名由内向外、数量不限，`%rep` 帧写 `@<n>`；要看源行号必须 `--line-markers`。xref 去重键是（名字, 行, 列），宏体内引用只到行不带列。出处：ADR-0062/0063/0064。
- `tatum-dbg` 会话 = 前导行 + 语句文本，每提交一行整段重汇编、出错行回滚；跨行前向引用不可用（同一行内可以），别当 bug 修。逐语句字节走 `LangAsmSpans`，bytes 是副本；借 `LangObj` 节缓冲会拿到悬垂指针。提示符只在终端输出；诊断是 `<dbg>:<会话序号>:<列>`。出处：ADR-0052、`docs/reference/tatum-dbg.md`。
- NASM 方括号伪指令的配对由 `lang_parser.c` 的 `parse_raw` 分组深度负责：缺失 `]` 报 `PA011`，汇编层只处理已配对后的残留/空括号/未识别（`AS277`）。加新括号语法先看这两层，别只在 `lang_asm.c` 里补。出处：ADR-0208、TC-294。
- `[absolute]` 的标签按 `equ` 常量处理（ADR-0209 D6）：对象格式里没有 `*ABS*` 符号，`global`/`type` 指向它会报 `AS162`/`AS164`；数值用法与 bin 产物逐字节相同。改绝对空间先看 `define_label`、`asm_res`、`asm_align_ex` 与 `asm_body` 的发射拦截四处，它们分属不同文件。
- `op_size` 一类寄存器元数据只能来自 `REGS[]`：x87 `st(i)` 在 `lang_asm_parse.c` 本地解析、不在表里，MMX `mm0`–`mm7` 与掩码寄存器共享编码域所以 `width = 0`；两者都返回 0，别按“80/64 位”写期望值。要真实位宽先改 `tools/regs.dat` 并确认不会破坏 `reg_class` 的零宽判类。出处：ADR-0250 §D1/§9、TC-403。
- `[list]` 只有方括号形式（裸写 `list` 在 NASM 里是标签）；可见性在 `asm_stmt` 执行前采样到 `LstRec.listed`，所以 `[list -]` 行可见、`[list +]` 行隐藏。改清单过滤先看 `asm_stmt` 与 `render_listing` 两处，别在 `asm_list` 里改渲染。出处：ADR-0210、TC-298。
- `[warning]` 的类别名会被词法拆成 `number` `-` `overflow`，必须把剩余记号拼接后再比；覆盖字段是 -1/0/1/2 四态，不能写成 bool。出处：ADR-0211。
- `[map]` 的文本在输出层 `render_map`，写文件在 `lang_run.c`，汇编器不碰文件系统。`[map]`/`[list]`/`[warning]` 不置 `seen_stmt`，否则其后的 `org` 会被 `AS142` 拒收。出处：ADR-0212、TC-300。
- `docs/plan/roadmap.md` §12 的「在办 / 待实施」是快照，会落后于任务卡：引用前先查 `tracking/task-cards/` 的 `status` 与 `development-status.md`，发现漂移按 AGENTS §10 先报告再同步。出处：TC-295。
- roadmap 清理要区分「状态词」与「卡元数据」：P19/P20 已按 status 与审计报告改为已完成，但 TC-163 仍是 `Confirmed` 且清单未勾——这类卡不要顺手改 Done，先登记偏离等人工确认。出处：TC-296。
- MASM 简化段的引导点（`.MODEL`/`.DATA?`）：`scan_ident` 要**先吞一个前导 `.` 再把 `.` 排除出标识符正文**。让 `.` 留在字符集里会把 `.DATA?` 合成一个记号（`?` 分支失效）；只让 `@` 进字符集而不管 `.` 则 `.MODEL` 变零长度记号原地打转，表现为 `IO001 out of memory`。出处：TC-307、ADR-0218。
- `.MODEL` 的预定义 `@code/@data/@stack/DGROUP` 必须在**第一趟**就作为常量可见（值可先占位 0）。解析器用「EQU 是否存在」区分立即数与裸数据符号；等到第二趟前才建立会让第一趟把 `mov bx, DGROUP` 估成内存操作数（4 字节），第二趟发 3 字节，段长与产物对不上。出处：TC-307。
- tiny 的 `.DATA?` 与 `.DATA/.CODE` 都复用 `_TEXT`，不能靠 `Section.masm_role` 判定「只允许未初始化数据」；需要独立的当前上下文标志（`Asm.masm_bss`），并在每个简化段伪指令处复位。出处：TC-307。
- MASM 结构成员访问当内存操作数时是**记号改写**，不是表达式求值：`parse_operand` 先把 `symbol[reg]` 与 `(type PTR [mem]).field` 改写成 `[ ... + offset ]` 记号序列，`parse_mem_flat` 再拆 base/index/disp。`type.field`/`var.field` 才走 `LANG_EXPR_MEMBER` 求值。加新 MASM 内存语法先看 `lang_asm_parse.c:parse_operand` 与 `lang_asm_mem.c:parse_mem`，别急着加 `LANG_EXPR_*` 节点（四处 switch 白改）。另：词法把 `.field` 合成单个 IDENT `.y`，模式匹配要同时收 `IDENT ".name"` 与 `PUNCT "."`+IDENT。出处：TC-379、ADR-0239。
- 给 lexer DFA 加新字符类时要同时改 `tools/gen_lexer_dfa.py` 的 `VALID_CLASSES`、`VALID_KINDS` 与 **`SPECIFIC`**：漏进 `SPECIFIC` 会被归入 `other` 并报 unexpected character（`colon` 即如此）；C 侧另补 `lang_tok_kind_name` 的 `case` 让 `--dump-tokens` 打出 `SCOPE`。出处：TC-385、`tools/gen_lexer_dfa.py`。
- `lang` 的 `LANG_STMT_RAW` 零替换切片别名（ADR-0038）只保证自带子模块 AST 存活：`#import` 的 `ImportMod` 在 `lang_exec` 返回时释放，切片条件必须加 `ex->n_imports == 0`，否则 `--emit-asm`/汇编阶段读已释放 AST 崩溃（0xC0000005）。出处：TC-385、`src/lang_exec.c`、`SESSION-20261217-08.md`。
- 区间运算符 `..` 与 `..` 前缀标识符在词法层冲突：`..` 后紧跟标识符起始字符（字母 / `_` / `@` / `?` / >= 0x80 字节）时两者被**整体扫成一个 IDENT**，区间运算符随之消失（`#for (i in 0..n)` 报 `PA004`）。空格要写在 `..` **后面**：`0 .. n`、`0.. n`、`0..(n)` 可用，`0 ..n`、`n..m`、`(0..n)` 不可用。这条 `..` 前缀规则是承重设计——NASM 的 `wrt ..gotpc` / `..gotoff` / `..got` / `..plt` / `..sym` 与预处理器产出的 `..@N.name` 都靠它成词，改它要连带重生成词法 DFA 与 `--dump-tokens` Golden。出处：ADR-0261 D1.2、`docs/syntax-v0.1.md` §2.4 / §5.2.1。
- 宏层的编译期字符串只认**双引号**：`"abc"` 是 `LVAL_STR`（`+` 拼接、`==`/`!=` 逐字节比较、`str()`/`hex()`/`strlen()`/`substr()` 操作），单引号与反引号字符串报 `EX020`，字符串进数值上下文或与整数混用报 `EX074`。`#ident` / `#sym` 的部件只能是标识符或非负整数（否则 `EX073`），`#ident` 只能在 `#macro` 体内（否则 `EX072`），合成名超 255 字节报 `EX076`；`#ident` 的拼写是 `..@<宏展开序号>.<部件>`，序号按宏展开计、**不按 `#for` 迭代计**（同一展开内两个同部件调用得到同名）。出处：ADR-0261 D1 / D2、`docs/syntax-v0.1.md` §4.2.1 / §4.8。
- 命名空间导出规则落地时要按既有层次判可用位置：`alias::NAME` 在普通语句里只替换导出 `#const`，`db alias::expr(...)` 报 `EX063 unknown exported constant`；导出 `#expr` 只能用于宏层（`#const v = alias::expr(...)`），导出 `#macro` 可作顶层调用语句。导入文件的 `equ` 归属其文件，导入者不能当跨文件符号引用。出处：TC-385、`docs/syntax-v0.1.md` §4.7/§8.2。
- 给外部做内存装配嵌入接口时别直接包 `lang_run_image`：它把 `lopt`/`aopt` 硬编码为默认 tatum 方言且不走文本预处理；`LangAsmSpan.line` 是中间行号（listing 用 `src_line_of` 查 `LangSrcMap`），NASM `align=` 的 `bin_section_align` 还会在 `lang_obj_write_bin` 里插节间零填充使 `addr - org` 不等于 `bytes` 下标。宽内存 `ExecCpu` 也别直接套旧 `exec_reg_get/set`（GPR/IP 按 16 位截断）或保留 `& 0xFFFF` 索引掩码。出处：ADR-0281、TC-475、`src/lang_run.c`、`src/lang_asm_output.c`、`src/exec.c`。
- 跨仓 L2 公共 API 交接单（如 `tatum-playground` WASM C11 嵌入接口）即使标 P1 也不能跳过 ADR 直接写实现；先查历史 `SESSION` 是否记录 owner 曾「暂时不动」暂缓该单，owner 明确解除后再做 triage：起草 `Proposed` ADR + `Draft` 任务卡（设计五要素齐全且任务卡 ≤ 24 KiB）+ 向对方 `.ai/inbox/` 写五段式回执说明阻塞在 owner 批准，来单备份到 `temp/` 后移出本仓 `.ai/inbox/`。出处：AGENTS §4–§5、`SESSION-20261228-06` 第 4 项、`ADR-0281` 轮交接。
- **数据伪指令越界是错不是截断**：`db` `-128..255`、`dw` `-32768..65535`、`dd` `-2147483648..4294967295`、`dq` 不查（字面量超 64 位报 `AS010`）；越界报 `AS023` 拒收（NASM 是警告后截断），刻意为之（FR-72）。显式截断写 `& 0xFF` 或 `trunc(expr)`；`trunc` 必须占满整个操作数（`trunc(ch)+1` 报 `AS239`），只是 `asm_data()` 剥的外壳、不进表达式解析器。`%define ch 'ab'` 后 `db ch` 写 2 字节。出处：`docs/syntax-v0.1.md` §9.7、ADR-0051、ADR-0061。
- **`%line` 展开链**：尾随字段由内向外、数量不限；`%rep` 帧写 `"@<n>"`，上限 8、超出写 `"..."`；`LangSrcMark.in_macro` 不能由「链非空」推——顶层 `%rep` 的链只有 `@n`，列号有效。xref 每组先映射再按 `(行, 列)` 重排（无列按列 0）。出处：ADR-0064、ADR-0062。
- **清单来源状态与 marker 解耦**：`set_output_src()` 每条语句无条件更新、不去重；marker 读来源状态再按「文件+行+整条链」去重——`%rep` 同一行两轮在清单里必须是两行。预处理清单列 `%5d` 行号 + 两空格 + 展开后原样，行尾 `; <链>`，文件切换打 `; file <路径>`（`%include` 后行号从 1 重来），空行不进清单；表头在源文件 == 输入名时省略 `(source ...)`。`-l` 与 `--emit-asm`/`--dump-tokens`/`-M` 互斥（`CL006`），`-l -` 与默认 stdout 冲突（`CL010`）。出处：ADR-0070、ADR-0071。
- **`-E` / `-M` 归一化顺序**：`-E` 先把前端置 `preproc` 再判与汇编前端冲突（否则默认会汇编的前端自己撞自己）；`-M` 在「`-M` 与 asm 互斥」之前先按未显式点名前端回落 `preproc`；`-M` 与汇编前端互斥 `CL007`；`asm` 模式下只有一个 `Diag`，`--max-errors` 也约束预处理阶段。出处：ADR-0071、ADR-0072。
- **给 `LangAsmOptions` 加字段先 grep 所有构造点**：逐字段赋值的调用点（`lang_run_stream`）没有 `memset`，新字段会带栈垃圾（症状如 `mov al, bl` 段错误）。出处：TC-061、ADR-0052。

## 8. 取证与外部参考

- 证据层级（ADR-0054）：硬件实测 > 手册 > 参考实现 > 解码器；别拿 iced 字段当硬件行为，也别把任何一家汇编器的行为当本仓设计标准。
- XED（S-09）与 MASM（S-11）是旁证，不进三判据：XED 只借结构不搬数据；MASM 不作字节基线、不收语法，且**缺某形式不构成该形式不存在的证据**（它拒 `movsx ax, bx`，而 SDM/NASM/实测字节三方一致）。两家对三操作数 ND 的字段分配相反但都合法，不能拿任一家的分配当规范。
- AMD 手册（S-10）：Intel 起源看 S-01，AMD 起源（3DNow!、SSE4a、XOP/TBM/LWP、
  `clzero`、`monitorx`/`mwaitx`、`rdpru`、`prefetchw`）看 S-10；AVX-512/APX/
  AVX10 只认 S-01。3DNow! 参考在 Vol 5 而非 Vol 3。出处：`docs/reference/sources.md`。
- NASM 3.02 逐字节对拍是 P16 判据；剩余差异全是有意偏离。`%pragma macho` 会改产物（头 flags `0x2000` 并关闭跳转短形择优），不能只当语法。出处：ADR-0074、0094、`docs/reference/nasm-bugs.md`。
- `-O` 三档（ADR-0213）：改立即数选择前先看 `InsnForm.opt2` 与 `insn_imm_selectable()` 的档位判据，别在 C 里按助记符特判；`-O0` 的 `jcc` 比 `-O1` 短是 NASM 的已知非单调，不要当 bug「修」。出处：ADR-0213 §2/§3、`design-insn-tables.md`「优化模型」。
- 外部汇编器的接受/拒绝要按**值域**采样。`bits 64` 的 `push dword 5` 在 NASM 3.02 报错，但 `push dword 0x7fffffff` / `push dword sym` 接受（NASM 把操作数尺寸检查挂在短形式之后）。只测一个值会把缺陷误读成规则；判责先补短/长两值，再看 SDM。出处：BUG-055、ADR-0214 §2.3/D4。

- PE32+ 里零尺寸节会让 Windows 加载器报 `ERROR_BAD_EXE_FORMAT`（193，「不是有效的 Win32 应用程序」）；空 `.rdata/.data/.bss` 模型可以保留，但写出时必须跳过。判据：`dumpbin /headers` 能解析仍可能不加载，先用 `CreateProcess`/直接运行确认。出处：TC-308、`design-linker.md` §4/§8。
- PE 导入的 ILT/IAT 槽存 hint/name 的 **RVA**，不是 VA；写成 `image_base + rva` 会被加载器当作超大 RVA 拒绝。描述符里的字段同样是 RVA；只有跳转桩的 `FF 25` 位移按 VA 计算。出处：TC-308、`design-linker.md` §5。
- COFF 长名字有两种写法：前 4 字节为零 + 偏移，或本仓/NASM 的 `/偏移`。读入端两种都要接受，否则 `ExitProcess` 一类符号会被截断成 `Exit` 或读错字符串表。出处：`link_coff.c`、TC-308。
- `tatum-link` 的端到端测试只能在 Windows 宿主运行；非 Windows 以 77 跳过，SKIP 不计通过。诊断覆盖门禁 `gen_diag_codes.py` 的源码扫描已扩到 `src/**/*.c`，新增子目录源码时不再漏扫。出处：TC-308、`testing.md` §1.1。

- Mach-O 的 `LC_LOAD_DYLINKER` 是 `dylinker_command`，命令头只有
  12 字节（cmd/cmdsize/name offset）；按 `LC_LOAD_DYLIB` 的 24 字节算
  会让实际写入与 `cmdsize`/`sizeofcmds` 差 12 字节，结构解析随即
  错位并报「truncated load command」。出处：TC-310、`link_macho_out.c`。
- `ncmds` 必须与实际发射的 `LC_SEGMENT_64` 个数一致；没有 `__DATA` 时不能固定按 4 个段计数，否则解析器会多走一条命令。出处：TC-310。
- Mach-O 的 pcrel 重定位字段值是 `A`，语义为 `S + A - (P + 4)`；读取时先把字段归一化为 `A - 4`，再复用通用 `S + A - P`。本地 `r_extern=0` 的低 24 位是 1 基节号，加数还要加输入节在输出节内的基址。出处：TC-310、`design-object-files.md` §8。
- `/usr/lib/libSystem.B.dylib` 通过 `N_INDR`/reexport 暴露大量符号；只按 `N_SECT` 扫描会找不到 `_exit` 一类导入。`N_INDR` 首批按函数处理；`LC_DYSYMTAB` 外部定义区间不能作为唯一来源。出处：TC-310。
- ad-hoc 签名的 `codeLimit` 必须等于签名数据起始文件偏移；页哈希只覆盖 `[0, codeLimit)`，签名自身不计入；签名数据与 `LC_CODE_SIGNATURE` 的 `dataoff` 需 16 字节对齐，SuperBlob 尾部可补零。出处：TC-310、`design-linker.md` §14。

- NASM 3.02 的 ELF64 TLS 口径（2026-12-29 实测）：`section .tdata`/`.tbss` 自动带 `SHF_TLS`
  （`0x403`，`.tdata` PROGBITS、`.tbss` NOBITS），TLS 节内定义的符号 `st_info = 0x16`
  （GLOBAL|STT_TLS）；`..gottpoff` 产出 `R_X86_64_GOTTPOFF`（22，加数 -4）；NASM 3.02 **没有**
  `..tpoff`（报 `symbol '..tpoff' not defined`），local-exec 在 tatum 里是扩展（ADR-0283 D5）。
- 32 位 ELF 用 `SHT_REL`（8 字节项）而不是 `SHT_RELA`：加数在目标字段里，读取时先从合并后的节数据按宽度读出，再走 `S + A - P`；按 64 位 RELA 解析会把 `r_info` 当加数并错位。i386 的 `r_info = sym << 8 | type`。出处：TC-311、ADR-0222 D3、`design-linker.md` §15。
- 同一个 `FF 25` 在 PE32 与 PE64 语义不同：PE32 是 `jmp dword ptr [abs32]`（6 字节，位移是 IAT 的绝对 VA），PE64 是 `jmp qword ptr [rip+disp32]`。ILT/IAT 槽宽也从 8 变 4，终止项同步；照抄 64 位槽宽会让 PE32 导入表整体错位。出处：TC-311、`link_import.c`。
- Mach-O 32 用 `MH_MAGIC(0xFEEDFACE)`、`LC_SEGMENT`（56 字节命令 +
  68 字节节头）与 12 字节 `nlist`；重定位仍是通用 `VANILLA(0)`，由
  `pcrel`/`length` 决定绝对 32/16/8 或 PC32。按 64 位 `LC_SEGMENT_64`
  解析会读错 `nsects` 并越界。出处：TC-311、`design-linker.md` §15。
- ELF32 动态必须生成 `.rel.plt` + `DT_PLTREL=DT_REL(17)` + `R_386_JMP_SLOT(7)`，`.dynsym` 16 字节、`.dynamic` 8 字节、GOT 槽 4 字节；库搜索要按 ELF class 过滤，否则 32 位链接会先命中 `/lib/x86_64-linux-gnu` 的 64 位库并在 `LK014` 失败。出处：TC-311。
- 位宽由 `LinkImage.bits` 首次读入决定；后续输入不一致报 `LK023`。不要用“基址是否超过 32 位”推断位宽，也不要把 32 位对象零扩展后走 64 位布局。出处：ADR-0222 D1、`link_coff.c`/`link_elf.c`/`link_macho.c`。

- OMF 的 SEGDEF 名字/类、PUBDEF group/segment、FIXUPP frame/target datum 等索引字段是**变长**的：`<0x80` 一字节，否则 `0x80|高7位` + 低8位。按固定 2 字节读写会让整条记录错位，且 checksum 仍可能碰巧通过。出处：ADR-0223、`lang_obj_omf.c`、`design-linker.md` §16。
- FIXUPP 的 `FixDat` 低 2 位 `P` 决定后面是否跟 2 字节目标位移：16 位绝对段目标用 `0x54`（P=1，无位移），近 `call`/`jmp` 的 PC 相对段目标用 `0x50`（P=0，带目标位移），外部目标用 `0x56`。写 `0x50` 却不写位移会让 reader 把下一条记录当位移。出处：TC-312、`design-linker.md` §16。
- `.COM` 的绝对 16 位地址要加 `0x100`（装载前缀），PC 相对不加（装填偏移相互抵消）；`.COM` 只允许一个输出段，否则 `LK028`。出处：ADR-0223 D3、`link_omf.c`/`link_mz.c`。
- 写 MZ 时 `out->len` 已包含 0x200 头，按 `s->rva` 填充会把镜像提前 0x200 字节，头里的 `e_cblp`/`e_cp` 与实际文件尾不一致；填充基准必须是 `MZ_HEADER_SIZE + s->rva`。出处：TC-312、`link_mz.c`。
- 单元测试直接构造 `LangObj` 时 `syms[0]` 不一定是保留的 NULL；OMF writer 若假设 0 是哨兵会把 0 号符号的重定位判非法。遍历符号从 0 开始并跳过空名，重定位目标只拒绝越界与空名。出处：TC-312、`lang_obj_omf.c`。
- `SEG` 的 `eval_write` 重定位提示是出参，只有两个能表达段基址的发射点（`mov r16` 与 `dw`）传非 NULL；其余 5 处必须传 NULL，否则普通表达式可能被误判为段重定位。非 OMF 由提示为空走 `AS282`。出处：TC-312、`lang_asm_eval.c`。
- MZ 重定位表项的 `e_seg` 是**被修正字所在节**的段号，不是目标段号；目标段号写在被修正字段里（链接器回填 `rva/16`）。写成目标段号会让 DOS 改错位置，且结构 Golden 仍可能通过。出处：TC-312、`design-linker.md` §16、`link_mz.c`。
- MZ 头不再是固定 0x200：重定位表超出 512 字节时 `e_cparhdr` 按 paragraph 扩展。镜像填充基准必须用 `header_paragraphs*16 + rva`，同时 `e_cblp`/`e_cp` 按扩展后的文件长度重算。出处：TC-312。
- `.COM` 文件**不能**带 0x100 零前缀：DOS 自己把文件整体装到 `PSP:0x100`。链接器只需让绝对 16 位值 `+0x100`，文件 = 段数据。带前缀会把代码推到 0x200、入口仍 0x100，表现为先执行前缀零字节、AH=09 打印乱码。DOSBox 实测发现。出处：TC-312、ADR-0223 D4、`link_mz.c`。

- **OMF `COMDEF` 记录类型是 `0xB0`**，不是记忆里的 `0x8E`；COMDEF 与 EXTDEF 共用外部索引空间，序号固定“先全部 EXTDEF、后全部 COMDEF”，与记录出现顺序无关。`FIXUPP` 引用公共符号仍用外部目标（16 位 `0x56`）。判据：target 序号大于 EXTDEF 数时要到 COMDEF 名单里找。出处：ADR-0223 D11、`link_omf.c`、TC-315。
- **COMDEF 的 communal length 是 `size/align`，alignment 是字节对齐**：
  NASM `common buf 16:2` → `length=8, align=2`；`data type 0x61` 表示
  near，NASM `:0` 会写 `0x62`（far/无对齐），本仓链接侧报 `LK025`。
  不要按“length 就是 size”解码。出处：ADR-0223 D11、TC-315。
- **唯一组时公共符号的 frame 由组成员身份自动决定**：`.common` 加入唯一组后，公共符号引用仍是外部目标 + `FRAME=5`，链接器 frame=target 分支因 `target_sec` 在组内而取组基址；不要为此改 FIXUPP 或 writer。判据：组成员数比 GRPDEF 多 1、16 位偏移 = `.common.rva + 节内偏移 - 组基址`、`SEG` = 组基址/16。出处：ADR-0223 D12、`link_omf.c`、TC-316。
- **给 `LangObjSym` 加字段后必须在 `lang_obj_add_sym` 里显式清零**：它用 realloc 扩容，新槽不归零；漏清零会让新字段是垃圾，例如把普通外部符号误判成 common。出处：`lang_obj.c`、TC-315。
- **每棵配置树里的 `build/<config>/bin/tatum.exe` 可能不是本次链接的产物**：
  验证要用本次构建对应的那一棵（单测在 `build/<config>/tests/unit/`），
  否则会看到已修好的解析错误（如 `PA006`）复现。出处：`operations.md`
  §1.6、TC-315、TC-415。

- **16 位可运行夹具必须保证 call/ret 配对**：`call`（近）只压 IP，必须配 `ret`；只有 `call far` 才配 `retf`。错配时 `retf` 从栈上取到垃圾 CS，DOS 下直接跑飞/卡死，而结构 Golden 仍可能全绿。出处：`tracking/bug-log.md` BUG-053、`tests/link/fixtures/omf16_common*.asm`。

- **Microsoft Library 的字典偏移是“成员头起点”（不是数据起点）**：`!<arch>\n` 后每个成员是 60 字节头 + 数据，两个 `/` 链接成员里的偏移都指向成员头。llvm-lib 实测：第二链接成员（小端）为 `成员数 + 成员偏移 + 符号数 + 16 位 1 基索引 + 符号名`，第一（大端）为 `符号项数 + 成员偏移 + 符号名`。按数据起点解析会整体偏 60 字节。出处：ADR-0223 D14、`link_lib.c`、TC-318。

- **只有一个 `/` 链接成员时不能靠“第几个”判第一/第二**：库可能只带一个字典。先按第二（小端）结构做无诊断探测（成员数与符号索引、偏移都能落到真实成员头、名字恰好读完），失败再按第一（大端）解析；直接按出现次数 1 当第一会把小端字典解成垃圾并报 `LK029`。出处：ADR-0223 D14、`link_lib.c`、TC-318。

- **库按需拉取只对 `sec == -1 && !common` 的符号触发**，且成员 `loaded` 只置一次、外层循环到“整轮无新成员”才停：公共符号是定义（不拉库）、被拉成员引入的新未定义符号要在下一轮继续解析。判据：未引用成员的 `.data` 不进入镜像、`img.n_inputs` 只增加被拉成员数。出处：ADR-0223 D14、`link_lib.c`、TC-318。

- **NASM `-f obj` 的 use32 由 section 属性决定，不是 `bits 32`**：只有 `section ... use32` 才把 SEGDEF 的 ACBP 置 P 位（实测 `0x29`），仅 `[bits 32]` 时 SEGDEF 仍是 `0x28` 且仍按 16 位编码立即数/偏移。现象是“源文件写了 bits 32，产物的 P 位却是 0”。出处：ADR-0224、`tests/link/omf32_writer.py`、TC-319。

- **NASM 的 OMF 段名会去掉前导点**（`.text` → `text`），而 `tatum` 保留源名：语义对拍或互操作时必须先归一化段名，否则会把“节集合不同”误判成编码缺陷。出处：ADR-0224 D9、`tests/link/omf32_writer.py`、TC-319。

- **32 位 OMF 的记录宽度按“该记录涉及的最大值”整条选择**：段长 ≤ `0xFFFF` 用 `0x98`、否则 `0x99`；同段公共符号全 ≤ `0xFFFF` 用 `0x90`、否则整条 `0x91`；数据块偏移同理 `0xA0/0xA1`、`0xA2/0xA3`。FIXUPP 的记录类型跟节位宽（use32 → `0x9D` + 4 字节目标位移），`LOC=9` 才是 32 位字段；在 16 位段里用 `dd sym` 仍是 `0x9C` + `LOC=9`。逐项混写会产生同一记录内宽度不一致的非法产物。出处：ADR-0224 D3–D6、`src/lang_obj_omf.c`、TC-319。

- **32 位 OMF 的 `LOC=9` 自相对修正与 frame 无关**：NASM 对外部
  `call` 写显式节 frame（`fixdat` 高 3 位为 0），若链接器要求
  `FRAME=TARGET` 会把合法产物判 `LK026`。判据是 M 位：`M=0` 忽略
  frame 只算 `S - (P + 4)`，`M=1` 才要求 `FRAME=TARGET`。出处：
  ADR-0225 D5、`src/link/link_omf.c`、`tests/link/omf32_link.py`、TC-320。

- **`resolve_dll()` 只对无后缀名字搜索 `-L`/System32/当前目录**：带 `.dll` 后缀的名字被当作直接路径，找不到就 `LK006`。OMF 模式按后缀区分导入与静态库，必须先把无路径的 `.dll` 后缀剥掉再交给 `resolve_dll()`，否则 `-l kernel32.dll` 会失败。出处：ADR-0225 D7、`src/link/link_main.c`、TC-320。

- **同模块 16/32 混位宽 OMF 很难由 `tatum -f omf` 源文件直接造出**：`bits` 伪指令会同时更新当前节，切换后再看前一节可能已被改成 use32。测 `LK025` 混位宽时用手写 OMF 记录（或 NASM 的 `use16`/`use32` 节），不要依赖 tatum 源码夹具。出处：ADR-0225 D2、`tests/link/omf32_link.py`、TC-320。

- **NASM 的可重定位远调用不写 `LOC=3/11`**：`call far sym` 在 NASM 3.02 里是 `LOC=9`/`LOC=1` + `LOC=2` 两条，偏移字段＝符号偏移 + 加数；对拍时把单条 `LOC=11/3` 归一成「偏移 + 选择子（位置 + 宽度）」再比。出处：ADR-0229 D7、`tests/link/omf32_writer.py`、TC-324。

- **16 位 `LOC=3` 的选择子字段必须进 MZ 重定位表**：只回填 `frame/16` 而不加表项，DOS 装入后不会把装入段加到选择子上。表项位置是远指针起点 + 2。出处：ADR-0229 D5、`src/link/link_mz.c`、TC-324。

- **32 位 `M=1` 的显式 frame 只对外部目标放宽**：NASM 远调用的偏移半用显式段 frame，段内目标用显式 frame 仍应报 `LK026`；按「是否外部」而不是按 LOC 一刀切。出处：ADR-0229 D4、`src/link/link_omf.c`、TC-324。

- **跨对象逐字节比较 OMF 夹具时需要 `align=16`**：tatum 段默认 paragraph 对齐、NASM 默认 byte，不写 `align=16` 时第二段起点差 2 字节，看起来像远指针回填错。出处：ADR-0224 D9 的登记偏离、`tests/link/omf32_link.py`、TC-324。

- **MASM 的 `<...>` 字面量绝不能再做文本宏展开**：`a TEXTEQU <ab>` 后写 `CATSTR <a>, <b>` 期望 `ab`，若对 `<>` 内文本也展开会得到 `abcd`。判据：切分实参时同时记「是否带 `<>`」，只展开裸实参。出处：ADR-0231 D3、`src/preproc_masm.c` 的 `MasmArgs.quoted` / `args_expand()`、TC-328。

- **tatum 词法把 `?` 当数字前缀**（`??1_x` → `LX003 invalid numeric literal`），所以预处理器生成的唯一名不能用 MASM 原生的 `??0001` 形态；用 `@@L<n>_<名>` 一类不带 `?` 的名字。`masm_rewrite_anon()` 只改写裸 `@@`，不会误伤。出处：ADR-0231 B2/B3、`src/preproc_masm.c` 的 `LOCAL` 分支、TC-327/TC-328。

- 改 `src/exec.c`（离线执行引擎）时的两个事实（TC-418 起 16/32/64 位共用一个核）：
  16 位模式**不解析前缀**（`0x66`/`0x67` 整条拒绝，`0x40..0x4F` 是 INC/DEC）；32/64 位才吞
  `0x66`/REX，`0x67`/`0xF0`/`0xF2`/`0xF3` 一律 `EXEC_ERR_UNSUPPORTED`。另一处已知行为：
  只有 `bits == 16` 在取指前检查 `halted`（旧宽路径不查，统一后按原样保留）。做行为保持重构时，
  用临时差分程序随机生成各宽度码流，逐步比对旧/新实现的 `ExecCpu` 全字段与 64 KiB 内存——
  本轮就是这样查出了 BUG-064（宽路径 8 位 `MOV`/`C6` 写内存按操作数宽度多写并清零相邻字节）。
  出处：TC-418、`tracking/bug-log.md` BUG-064、`src/exec.c`。
- **加方言分支要同时改 `exec_line` 的活动区与非活动区**：非活动区若只判 `pp_active()`，MASM 的 `ELSE`/`ENDIF` 会被当成普通行透传；两个条件必须是 `!pp_active() || (pp->masm && !masm_active())`。出处：ADR-0231 D3、`src/preproc.c`、TC-328。

- **代入把整行消成空时不能落回原文**：`exec_line` 的空行分支要加 `!pp->line_changed`，否则被宏展开吃掉的行走「空行」路径又把原文本写回去。出处：ADR-0231 D3、`src/preproc.c`、TC-328。

- **`word_end()` 不认 `.` 开头的伪指令**：`.ERR`/`.ERRNZ` 一类要在取语句头前特判 `p[0] == '.'` 并从 `p + 1` 取词，否则整行落到汇编层报 `AS282`。出处：ADR-0231 D3、`src/preproc_masm.c` 的 `masm_line()`、TC-328。

- **Translated tables must be checked for skipped sections, not just token
  counts**: a section-level bullet/heading diff found five missing APX sections
  and a duplicated three-bullet block at a part boundary in `design-insn-tables.md`
  even when the token multiset could still be repaired. Compare heading lists
  and per-section bullet counts before installing a large translation.
  Source: `.ai/sessions/SESSION-20261212-06.md`.

- **Do not translate AUTOGEN regions inside English source documents**:
  `tests/check_lexer_dfa.py` regenerates the `AUTOGEN:lexer-dfa` block and
  requires a byte-for-byte match. Translating it in `docs/syntax-v0.1.md`
  breaks the gate; regenerate with `python tools/gen_lexer_dfa.py` instead.
  Such generated blocks are exempt from translation, like `diagnostics.md`
  and `test-cases.md`. Source: `tools/gen_lexer_dfa.py`,
  `tests/check_lexer_dfa.py`.

- **Quote frontmatter titles containing a colon**: VitePress parses YAML plain
  scalars strictly, so `title: Foo (bar: baz)` fails the build with
  "incomplete explicit mapping pair". Use `title: "Foo (bar: baz)"`.
  Source: `docs/design-linker.md`, `website/.vitepress/config.mts`.

- **Generated documents must be translated in their generator**: `docs/context-map.md`
  is fully emitted by `tools/gen_context_map.py`, and `--check` compares the
  file byte-for-byte, so editing the `.md` is always reverted or rejected.
  Translate `PREAMBLE`/`TRAILER`/table headers in the script, then regenerate.
  Source: `tools/gen_context_map.py`, `tools/check_context_budget.py`.

- **English source inflates byte ceilings calibrated on Chinese**: the same
  content runs ~13% longer, so `docs/development-status.md` went from 20 KB to
  24 KB. Raise the cap in `tools/check_context_budget.py` and update every
  place quoting the number (`development-status.md` P0 block, `docs/index.md`,
  `docs/process/ai-workflow.md`, the `gen_context_map.py` preamble).
  Source: `tools/check_context_budget.py` `RULES`, ADR-0234.

- **Generated pages still need a `category`**: the sidebar builder aborts the
  whole site build when a mirrored document lacks a legal `category`, so any
  new template in a generator must carry `category:` in its frontmatter.
  Source: `website/.vitepress/config.mts`, `tools/gen_context_map.py`.

- **`docs/zh-Hans/` is tracked source, not build output**: `prepare-docs.mjs`
  only copies it to the gitignored `website/.docs/zh-Hans/`, so bulk reference
  scans must not skip it. Skipping it left 70 files / 444 stale names behind.
  Source: `website/scripts/prepare-docs.mjs`, ADR-0234.

- **Bilingual versions always mirror the English source — never bump the
  mirror**: when a `docs/zh-Hans/` document is edited, copy the English source's
  `version:` **and** `last_reviewed:` verbatim; the mirror never increments its
  own version (it is exempt from `doc_version.py`). funnyddq's 2026-12-13
  instruction also lifts ADR-0233 D2's freeze on `docs/adr/`.
  Source: `tests/doc_version.py` `EXEMPT_DIRS`, `docs/process/document-versioning.md` §4, ADR-0233 D2.

- **Preserve physical line breaks when translating wrapped ADR bodies**: merging
  Chinese continuation lines (ADR-0158/0159) into one English sentence leaves the
  structure-parity check short by tens of lines even when the prose is complete.
  Compare per-line shape (blank/heading/fence/bullet/table/text) against the mirror
  before indexing, then split the English to match. Source: `SESSION-20261214-03.md`.

- **Per-line shape can differ even when a block's total line count matches**: an
  auto-rewrapper that only fixes blocks of unequal length skips a block where one
  bullet has one extra continuation line and a later bullet has one fewer (ADR-0168).
  Compare each line's shape against the mirror, not just the block total; fix the
  internal item split by hand. Source: `SESSION-20261214-04.md`.

- **Numbered lists and heading+bullet blocks break naive rewrappers**: in the
  ADR-0170–0179 batch, a rewrapper that counts `- ` items but not `1. ` items left
  three lists miscounted, and a blank line inserted between a `**Dx — …**` heading
  and its bullets split one mirror block into two (49 vs 48 blocks). Before
  indexing, compare both the bullet shape (`- ` *and* `\d+. `) and the block
  boundaries (a heading followed without a blank line is one block) against the
  mirror; rejoin or split by hand. Source: `SESSION-20261214-05.md`.

- **The mirror is inconsistent about "heading on its own line"**: in ADR-0180–0186 the
  `**Dx — …**` bold heading sits on its own line and the body starts on the next, while
  ADR-0187–0189 put heading and body on one line (and ADR-0188 D1 alone reverts to a
  standalone heading). A fixed splitter/joiner therefore flips item counts per file.
  Read the mirror's block and item split first, then make the English match that file's
  actual shape — the item count, not a style rule, is what the parity check enforces.
  Source: `SESSION-20261214-06.md`.

- **Dump the mirror's block skeleton before writing**: print block index, line count and
  item counts per block, then translate block by block. Line counts can be repaired by a
  reflow tool, but block and item boundaries cannot — a `> ` blockquote counts one item
  per physical line, and a `  - ` sub-bullet (indented) stays inside its parent item.
  Source: `SESSION-20261214-07.md`.

- **Strip the YAML quotes when copying a title into an index**: `title: "…"` is only for
  the front matter; the ADR README and digest rows carry the bare text, so strip the
  surrounding quotes or the tables render the quotes literally.
  Source: `SESSION-20261214-07.md`.

- **Front-matter key order varies between ADRs**: `0203`–`0206` put `adr_id` before
  `title` while the rest put `title` first. Copy the mirror's key order when rewriting
  the block; `check_docs` only reads the values and will not flag a reordering.
  Source: `SESSION-20261214-08.md`.

- **Inline code spans are markup, not prose**: the mirror writes `reject`, `+id` and
  `tatum` bare in several places. Wrapping them in backticks "for consistency" leaves the
  block shapes identical but the per-file backtick count different (0200/0205/0208), which
  the batch's parity check flags. Translate the text, copy the markup.
  Source: `SESSION-20261214-08.md`.

- **`Path.write_text` on Windows rewrites LF as CRLF**: a Python helper that reads and
  rewrites an index (README/digest) with `write_text(text)` emits CRLF under the default
  `newline=None`, and `* text=auto eol=lf` then warns CRLF→LF on every later git command.
  Write `"\n".join(...)` through `write_bytes`, or pass `newline="\n"`.
  Source: `SESSION-20261214-08.md`, `.gitattributes`.

- **A batch can span two digest volumes**: the range boundary (0200/0201) splits the rows
  between `digests/0151-0200.md` and `digests/0201-0232.md`, so both volumes need the
  title sync and a version bump, not just the one named by the batch's last number.
  Source: `SESSION-20261214-08.md`.

- **Do not invent one house section layout for a batch**: `0200`/`0201`/`0207`–`0209` use
  `- **Status**` plus numbered sections, `0202` uses `## 2. Decision` with `### Dx` and an
  "Approach:" lead-in, and `0203`–`0206` use `## Status` / `## Decision` / `## Negative
  consequences` / `## Grounds`. Read each mirror's heading set before translating.
  Source: `SESSION-20261214-08.md`.

- **Block parity beats prose rhythm**: a faithful English rendering of a 4-line Chinese
  paragraph usually comes out 5 lines, which shifts every later block. Re-wrap to the
  mirror's physical line count and accept long single lines; check with a block-level
  comparer, not only the whole-file line count. Source: `SESSION-20261215-01.md`.

- **Backtick parity is per block, and trimming a wrap moves code spans**: when a paragraph
  is re-wrapped, a span can migrate to another line or vanish. Compare per-block backtick
  and `**` totals (not per file) and restore the span the mirror had. Source:
  `SESSION-20261215-01.md`.

- **The file-writing tool emits CRLF on Windows**: writing `docs/adr/*.md` here (rather than
  through Python `write_bytes`) produces CRLF and trips `* text=auto eol=lf`. Normalize the
  batch to LF by byte replacement before the gates and before committing. Source:
  `SESSION-20261215-01.md`, `.gitattributes`.

- **A leading `-` turns a prose paragraph into a bullet and slips past the block check**:
  `0227` D6 is one plain paragraph in the mirror; adding a dash kept the block's line count
  identical while flipping the per-line shape. Run the per-line shape comparer as well as
  the block comparer. Source: `SESSION-20261215-02.md`.

- **Keep tokens bare where the mirror writes them bare**: `0223` D12 leaves `FIXUPP`
  unquoted and `0225`'s background leaves `SEGDEF` unquoted; "improving" the English with
  backticks breaks per-block backtick parity. Match the mirror, not house style. Source:
  `SESSION-20261215-02.md`.

- **One file can mix two decision layouts**: `0223` keeps D1–D6 in the old bullet style and
  appends D7–D14 as "added 2026-12-11" sections with bold lead-ins. Read the whole mirror
  before settling on a style, and check where the long paragraph blocks sit. Source:
  `SESSION-20261215-02.md`.

- **An ADR without a mirror needs a snapshot baseline**: `0235` never got a
  `docs/zh-Hans/adr/` mirror, so the usual mirror comparison silently compares the file with
  itself. Copy the pre-translation body to a temp path first and diff against that copy.
  Source: `SESSION-20261215-03.md`.

- **Front-matter titles carry no inline code**: the mirror writes `title: … LOC=13 …` bare
  while the `# ADR-0NNN` heading uses backticks; adding them in the front matter adds a span
  to block 1. Keep the YAML title plain and quote it only for the colon. Source:
  `SESSION-20261215-03.md`.

- **An early ADR may be "already English"**: `0068`/`0127` predate the batch series and had
  been translated in substance, leaving only seven Chinese tokens (option labels, glosses).
  Scan candidate files with a CJK regex on every line before treating one as untranslated —
  a `diff` against the mirror says "differs" either way. Source: `SESSION-20261215-04.md`.

- **Chinese numeral option labels render as `A`–`D`**: `甲`/`乙`/`丙`/`丁` follow the
  `0100-warning-error-policy` precedent `- **A: …**`, with `丙′` → `C′`; the status line's
  `chose "丙"` must use the same letter or the two disagree. Source: `SESSION-20261215-04.md`.

- **A partial translation can carry surplus backticks**: `0068` wrapped `--number-overflow`
  in the front-matter title and `error`/`warn` in the status line where the mirror writes
  them bare, so it read 544 vs 538. The block checker localizes this in one pass; strip to the
  mirror but leave the heading's spans alone. Source: `SESSION-20261215-04.md`.

- **Each index carries titles in its own language**: `docs/adr/README.md` uses the English
  front-matter title, `docs/zh-Hans/adr/README.md` the Chinese one from the same-named mirror.
  Never copy an English title into the Chinese index — batches that did left rows `0068` and
  `0110`–`0233` English there, and the fix is to re-read each mirror's `title:`, not to
  translate anything by hand. Source: `SESSION-20261215-05.md`.

- **Mirror titles are the only source for a Chinese index row**: 233 rows were restored
  verbatim from `docs/zh-Hans/adr/*.md` front matter and verified `==` one by one; the earlier
  truncated `…` rows in `0001`–`0109` were replaced with the full titles in the same pass.
  Source: `SESSION-20261215-05.md`.

- **64 位模式下裸 `iret` 编 `CF` 是 SDM 语义，不是缺陷**：SDM Vol.2 IRET/IRETD/IRETQ 明言 64 位模式默认操作数为 32 位、REX.W 才升为 64 位（`iretq`=`48 CF`）；NASM 3.02 `BITS 64` 的 `iret` 也编 `CF`（与 tatum 逐字节一致），iced 解码 64 位 `CF`→`iretd`；ml64 的裸 `iret` 编 `66 CF`（16 位）。64 位中断返回必须显式写 `iretq`，别把 `iret` 改成 `48 CF`（会同时破坏 NASM 基线与 SDM 默认操作数大小语义）。出处：TC-378、SDM Vol.2、`SESSION-20261217-03.md`。

- **跨仓回归不要往对方工作树写**：对 `matum` 做下游实测时若对方有并发 WIP，用 `git archive HEAD` 导出到本仓 `temp/` 再跑，既零写入又得到稳定基线；注意对方 `.gitignore` 可能忽略测试夹具（matum 的 `*.asm` 让 `tests/x64_os/boot/*.asm`、`kernel/isr.asm` 不随归档导出，`x64_os/build_image` 会假红），先从工作树补拷再判「夹具缺失，非产品缺陷」。出处：`SESSION-20261217-04.md`。

- **GNU/SVR4 与 Microsoft Library 共用 `!<arch>\n` 容器，靠 `/` 成员个数判别**：1 个 `/` = GNU（单符号索引），2 个 = MS（双链接成员）。长名表终止符两种都要认：MS/旧版为 NUL，GNU 为 `name/\n`；漏掉后者会让链接器把相邻长名拼成一个成员名或报 LK029。`tatum-ar` 用 `ArKind` 决定写出布局，空归档按解析时的 `gnu` 标志保留风格。出处：TC-394 / ADR-0248、`SESSION-20261218-01.md`。

- **无头冒烟不要依赖外链资源完成 `load`**：`docs/web/index.html` 引用 Google Fonts，`waitReady()` 若要求 `document.readyState === 'complete'`，断网/代理/并行负载下会 20 秒超时假失败；用 `--host-resolver-rules=MAP * ~NOTFOUND` 阻断外链，就绪只看页面自身脚本与 DOM。出处：TC-399、`SESSION-20261218-05.md`。

- **lang 前端上下文内建常量用 `__UPPER__` 而非 `@` 前缀**：默认 tatum 方言的 `is_id_start` 不含 `@`（只在 NASM/MASM 方言合法），写 `@file` 会直接 `LX004 unexpected character`；`__FILE__`/`__LINE__` 与 preproc 内建宏同名同义，新常量 `__ARCH__`/`__ENDIAN__`/`__ABI__` 自然同族。出处：ADR-0250 §7、TC-400、`SESSION-20261219-01.md`。

- **lang 表达式内建在原始语句里不会被求值**：`db op_size(eax)` 会原样渲染成记号，查询函数必须放在 `#const`/`#if` 等表达式位置；且 `#if` 条件必须写 `#if (expr) {`，裸标识符后跟 `{` 会报 `PA004 expected '('`。出处：TC-400、`SESSION-20261219-01.md`。Tier B/C 名字是例外：它们在汇编求值器（`lang_asm_eval.c`）里解析，可用于数据/指令操作数与 `#assert`。

- **改 `Asm` 结构体字段必须同时改 `asm_init`**：`asm_init` 不 memset，只逐个字段赋值；漏掉新字段会拿到栈上垃圾（MSVC Debug 为 `0xCC`），表现为开关恒真或位置为负。`lang_asm_internal.h` 与 `lang_asm_output.c` 必须成对改。出处：`docs/design-assembler-passes.md`、TC-401、`SESSION-20261219-03.md`。

- **`#assert` 求值发生在第二趟之后，不在语句分派里**：`asm_stmt_inner` 对断言节点只记零字节，条件由 `asm_eval_asserts` 逐条求值；断言内 `$`/`$$` 用第一趟记录的 `assert_sec`/`assert_off`，不要依赖当时的 `a->cur`。字符串值（`__SECTION__`、`section_of`）只走断言求值器的 `==`/`!=`，普通 `asm_eval` 的 `LANG_EXPR_IDENT`/`CALL` 分支对它们报 `EX070`。出处：ADR-0250 D3/D4、TC-401。

- **`.tatum.*` 元数据节要在 ELF64 读取器里先拿节名才能保留独立节**：`link_sec_is_first` 只认名字，而 ELF64 读取器原先只在 `--section-first` 或 `-g` 时才解析 `shstrtab`，不放开的话 `.tatum.symtab` 会被 `elf_canon` 折进 `.rodata` 并丢掉合并。已改为无条件解析（`link_elf.c`）；COFF 侧靠 `link_sec_is_first` 覆盖 `coff_canon`，无需改 `link_coff.c`。出处：ADR-0251 D6、TC-402。

- **跨对象 `name_off` 调整按输入对象编号配对，不按节名全局猜**：`link_section_append` 用 `img->n_inputs` 记每个 `.tatum.symtab`/`.tatum.strtab` 分块的 `{base,len,input}`，`link_tatum_merge` 按同一 `input` 配对并加上该对象 strtab 在合并后节里的基址；记录不去重。`link_tatum_merge` 必须在布局函数里、`link_synth_resolve` 之前调用（后者在没有边界符号引用时提前返回，放它内部会漏跑）。出处：ADR-0251 D6、TC-402。

- **PE 节头名只有 8 字节，`.tatum.symtab` 与 `.tatum.strtab` 都截断成 `.tatum.s`**：PE 侧别按节名区分这两节，按固定节序（`.text → .tatum.symtab → .tatum.strtab → .data`）或边界符号定位；ELF 的节名完整保留。出处：TC-402、`pe64_e2e.py`。

- **两趟指令的字符串表要在第二趟按第一趟同序补写**：`reflect` 第一趟只累计 `.tatum.strtab` 大小（名字驻留表给偏移），第二趟只有在 `bytes.len == name_off`（即该名字首次出现）时才追加 NUL 结尾字符串，否则去重项会重复追加或偏移错位。分支松弛每轮重建 `Asm`，驻留名字靠 `lang_pool_intern` 去重，不需要跨轮状态。出处：ADR-0251 D1、TC-402。

- **方言隔离会影响老测试夹具**：ADR-0260 后 `#` 元指令与 `%` 宏不能混用。原先把 `NAME equ N` 与 `#import` 写在同一个文件的 `#import` 测试，在 `--syntax=nasm` 下 `#` 不再合法；这类夹具改用原生 `tatum` 语法（`#const`/`extern`/`type`，需要对象文件时加 `-f elf64`）并显式 `--syntax=tatum`。`--syntax=nasm` 下 `#` 报 `LX004 unexpected character '#'`；`--syntax=tatum` 下 `%define` 报 `AS165`（消息指向 `#` 或 `--syntax=nasm`）。出处：TC-411、`docs/design-frontends.md` §1、`docs/macro-system.md` §1。
- **`-E` 在默认方言下不再等于 `%` 预处理**：`tatum -E` 输出的是 `#` 卫生展开后的纯汇编文本，`%define` 在 `tatum` 下直接 `AS165`；想只看 `%` 展开必须写 `tatum --syntax=nasm -E`。`learn/03` 与旧手册里的 `tatum --no-config -E -` 示例都因此需要 `--syntax=nasm`。`--line-markers` 也只作用于文本预处理方言的 `-E` 输出，回喂时用 `--no-preprocess`。出处：TC-411、`docs/design-frontends.md` §1、`docs/guide-user-manual.md` 第 10 章。
- **移除选项的错误码以现有分派为准**：`--frontend=lang`/`--assemble` 走未识别选项 `CL011`（rc 2），`-a` 走 `CL011 invalid option -- 'a'`；原生 `-D` 非法名/值走 `CL002`（rc 1）。ADR-0260 文本里引用的 `CL002`/`CL001` 与实现分派不一致时，不得改实现去迁就文案，也別默默改 Accepted ADR：先记录到任务卡「偏离项」并按现有语义落盘。出处：TC-411、`docs/design-frontends.md` §2、`src/diag_codes.def`。
- **跑最终门禁前先 `tools/format.py`**：本轮的 `cli_run.c`/`lang_exec.c`/`lang_lexer.h`/`preproc.c` 曾因手工 patch 不符合 `.clang-format` 导致 `format.py --check` 失败；在最终构建/ctest 前先跑 `python tools/format.py`，格式变了要重建再跑 ctest（pre-commit 只查暂存文件）。修改/生成文档后记得 `gen_context_map.py` 重生成 `docs/context-map.md`，`doc_version` 会要求它单独升版。出处：TC-411、`docs/operations.md` §2、AGENTS.md §9。

- **`theme.c` 与 `lang_exec_*.c` 只依赖 `lang_vocab.h`，不要再包含 `lang_asm.h`**：寄存器/助记符词汇（`reg_lookup`、`lang_is_*`、`lang_reg_*` 及别名表）在叶模块 `src/lang_vocab.{h,c}`；`lang_asm.h` 只做再导出，`lang_asm_names.c` 只剩语句前缀表与校验。改名字表找 `lang_vocab.c`，改前缀合法性找 `lang_asm_names.c`。出处：TC-419、`docs/high-level-design.md` §1。

- **`tatum-nm` 的编译单元清单受 `nm_e2e` 断言约束**：目标只链 `link_elf.c` + `link_image.c`（共享对象镜像原语与小端读写），不链 `link_merge.c`（合并策略）与 `link_pe.c`（PE 写出）。改 `tatum-nm` 依赖或移动 `link_rd*/link_wr*/link_sym_add` 等原语时，改 `src/link/link_image.c` 并同步 `tests/nm/nm_e2e.py` 的构建图断言。出处：TC-420、`src/CMakeLists.txt`、`docs/high-level-design.md` §1。

- **共享字节序/OMF 解码原语只在 `src/objfmt/objfmt.{h,c}`**：`link_image.c` 的 `link_rd*`/`link_wr*` 只是转调 `objfmt_rd*`/`objfmt_wr*`；`ar_omf.c`/`link_omf.c` 的 OMF 变长索引与 COMDEF communal 长度解码都返回 `OBJFMT_OK`/`OBJFMT_TRUNCATED`/`OBJFMT_INVALID`，由调用方保留各自的诊断码与文案（`AR002`/`LK024`），共享层不引入 diag。`lang_obj_*` 写小端走 `objfmt_put_u8/16/32/64`，新文件加入 `tatum_core` 即可，单测经 `tatum_core` 自动可见。出处：TC-421、`docs/high-level-design.md` §1。

- **改这六个入口只动对应 unit 的静态助手**：`asm86_stmt`（`lang_asm_directive.c`，按方言族分发）、`link_main_run`（`link/link_main.c`，`LinkCli` + 每格式一个 runner）、`cli_parse_args`（`cli_args.c`，短/长选项族 + 收尾校验）、`parse_operand`（`lang_asm_parse.c`，前缀/内存/寄存器/远指针/立即数）、`parse_mem_flat`（`lang_asm_mem.c`，切项/寄存器项/收尾）、`emit_gpr_form`（`lang_asm_encode.c`，宽度/movabs/前缀操作码/立即数）。助手用 `1 = 已完成 / 0 = 不匹配 / -1 = 已报错` 三态返回；改分派顺序等价于改方言优先级，属 L2。出处：TC-422、`docs/high-level-design.md` §1。

- For KEX W+X rejection, inspect original COFF section flags before canonicalisation in the reader. The KEX-only guard preserves existing output modes. See TC-425 and design-linker.md section 23.

- Tatum COFF names can use /decimal string-table offsets in symbol and section records. Bound both this form and the zero-prefix offset form before reading names. See TC-426 and ADR-0265.

- **Linux CI 的 NASM 必须钉 3.02，不能用 apt 包**：ubuntu-latest 的 apt NASM 是 3.01，会让 `nasm_syntax_matrix`/`nasm_macro_matrix`/`nasm_corpus_syntax`/`win64_coff_struct`/`obj32_struct` 五个差分用例假红（3.01 拒收 AVX10 与 COFF 特殊符号类型）。判据：先 `nasm -v`，不是 3.02 就按 `docs/operations.md` §1.2 从官方源码包构建 3.02；不要改 EXPECT 标签或加 SKIP。出处：TC-427、`.github/workflows/ci.yml`。

- **Reproduce GCC 15 warnings on the remote Ubuntu host**: MSVC and clang do not emit GCC's `-Wformat-truncation`/`-Wtype-limits`/`-Woverflow`/`-Wuninitialized`, and the GCC set differs between Debug (`-O0`) and Release (`-O3` + NDEBUG) — the Release-only `-Wuninitialized` / `-Wmaybe-uninitialized` pair is invisible in Debug. Recipe: `git archive --format=tar -o t.tar HEAD`, `scp` it to `ubuntu:/tmp/`, extract into a self-made `/tmp/` directory (never `rm -rf` on the remote — the harness blocks delete-like commands; use a fresh build directory name), then configure `cmake -S . -B build/gcc15 -DCMAKE_C_COMPILER=gcc` once per `CMAKE_BUILD_TYPE` and count `grep -c "warning:"` in the build log. The remote checkout `~/src/hexminds/tatum` lags behind `master`, so sync the tree instead of trusting it. Source: TC-455.

- **Byte literals crossing a `char` parameter**: GCC 15 `-Woverflow` fires on `sbuf_putc(sb, 0x90)`, and the obvious fix `(char)0x90` trips MSVC C4310 ("cast truncates constant value") instead. The form that is warning-free on both toolchains is a named `unsigned char` constant: `const unsigned char b = 0x90; sbuf_putc(sb, (char)b);`. Source: TC-455.

- **`Tok` fields must be initialized in `push_tok()`**: the lexer token struct carries `def_line` (the macro-definition line used by `__?LINE?__`) and `push_tok()` leaves it unset, so a token that `tag_def_line()` never tagged read stack garbage as a line number. When adding a field to `Tok`, set it in `push_tok()` — the preprocessor's "not a macro body" value is `0`. Source: TC-455.

- **Parallel shards of the Python black-box suite must not sweep shared temp files**: `tests/unit_tests.py --jobs N` splits the case list by index and runs one child process per shard; the golden class's `setUpClass`/`tearDownClass` sweep of `tests/golden/_temp_*` would delete a sibling shard's in-flight temporary file, so shard workers disable the sweep (module flag `SWEEP_ENABLED`). A shard worker also needs the **absolute** `tatum` path (its cwd is its own scratch directory, so a relative path does not resolve) and its own scratch cwd so relative-path products cannot collide. Source: TC-456.

- **A CTest case can get faster without changing its name**: `unit_python` (505 black-box cases) went from 22.7 s to 10.1 s inside `ctest -j 16` by running 4 shards (`TATUM_UNIT_PYTHON_JOBS` in `tests/CMakeLists.txt`), while the case name, the `tests/test-cases.cmake` description and the Golden files stayed untouched — `gen_test_docs.py --check` therefore keeps passing. Source: TC-456.

- **Executor gap audits must not treat `case 0x0F:` as one switch**: `src/exec.c` dispatches 0x0F opcodes through `if (cc == ...)` arms scattered across ~1100 lines; a text diff against `tools/insns.dat` can miss an existing arm and produce a false "unsupported" premise in an ADR (as happened for `SHLD`/`SHRD`, already implemented under `ADR-0289` at `src/exec.c:1961`). Verify each alleged gap with `grep -n 'cc == 0x'` before drafting. Source: `ADR-0325` §1 / `TC-565` decision (a).
- **Intel SDM Vol. 2B leaves `SHLD`/`SHRD` `count > operand size` fully undefined**: `DEST` and `CF, OF, SF, ZF, AF, PF` are all undefined (SHLD pp. 4-611–4-612, SHRD pp. 4-614–4-615), so any deterministic `CF` there is a project convention, not an SDM requirement; do not file a defect on flag differences in that region. The project convention is `ADR-0289` §4 rule 4 (`CF = 0`). Source: `ADR-0325` §2 D1 / `TC-565`.

## 9. 本文件维护

- **加什么**：本轮踩过、下一轮大概率再踩、且不是决策事实的操作陷阱。格式为「触发场景 → 症状 → 判据/排查顺序 → 权威出处」，一条不超过三行。
- **不加什么**：运行数字、当前 HEAD/提交号、任务状态、个人路径与本机取值；这些分别属于 `docs/development-status.md`、`.ai/sessions/` 与工具本机记忆。
- 与权威出处冲突时以权威为准，先把冲突记进交接记录等人工决策，不要在这里自行「统一」。本文件只做索引，重复叙述不替代 `docs/` 的契约。

- **Chinese-locale MSVC + Ninja header dependency miss (`TC-439`/`TC-440`)**: When adding or reordering struct fields in headers (`include/tatum/tatum.h`, `src/lang_asm_internal.h`, `src/pragma.h`, `src/cli_internal.h`), Ninja's `/showIncludes` parser on Chinese-locale MSVC can fail to recompile unaffected `.c` files, causing silent struct-layout mismatch segfaults (`0xc0000005` in `test_lang_asm_data` / `test_diag`). After editing any struct layout in a shared header, touch dependent `.c` files (`Get-ChildItem -Recurse src/*.c, tests/unit/*.c | ForEach-Object { $_.LastWriteTime = Get-Date }`) before rebuilding Debug and Release. Source: `TC-439`, `TC-440`.- **Windows runner 的 stdout 编码是 cp1252**：CI 里任何 `print` 中文消息的 Python 脚本在 `windows-latest` cell 都会抛 `UnicodeEncodeError: 'charmap' codec`；症状是同一批用例在 Ubuntu/macOS 全绿、只有 Windows 两个 cell 红（实测 17/329）。判据：失败 traceback 若同为 `UnicodeEncodeError` 就是环境而非语义问题；修法是在工作流层设 `PYTHONIOENCODING=utf-8`（与 `tools/env_config.py:sanitized_env()` 同一口径），别去改那 15 个脚本的文案。出处：TC-459、`.github/workflows/ci.yml`、`docs/process/environment-reproducibility.md` §1。

- **Windows runner 镜像自带旧 NASM**：`windows-latest` 的 PATH 里有 Strawberry Perl 的 `C:\Strawberry\c\bin\nasm.EXE`，脚本用 `shutil.which("nasm")` 发现它且不判版本；旧 NASM 无法把输出目标文件写进**目录名含非 ASCII 字符**的临时目录，于是 5 个对拍用例在 Windows 单元全红。判据：失败信息是 `unable to open output file ... theirs.obj` 就不是语义差异；修法是在工作流里装 3.02 win64 zip（SHA-256 固定）并前置到 PATH，别去改脚本的发现逻辑。出处：TC-459、`.github/workflows/ci.yml`、`docs/operations.md` §1.3。

- **GitHub Actions 消费上限会让所有作业「0 步骤秒败」**：症状是所有作业 `conclusion: failure` 且 `steps` 为空、1–8 秒内结束、`gh run view --log-failed` 只报 `log not found`；换工作流 `workflow_dispatch` 也一样，说明不是工作流的问题。真正的文案在 check-run 注解里（`gh api repos/<owner>/<repo>/commits/<sha>/check-runs` 的 `output` 为空，要用 `gh api repos/<owner>/<repo>/check-runs/<id>/annotations` 取）："The job was not started because recent account payments have failed or your spending limit needs to be increased"。判据：0 步骤 + 无日志 + 注解是账单文案 → 账号级阻塞，需要 owner 在组织 *Billing & plans* 提高 Actions 消费上限，别改工作流也别改代码。出处：TC-459、`.github/workflows/ci.yml`。

- **远端 Ubuntu 没有 clang，但 GCC 15.2 的 ASan 一样能当 ASan 见证**：CI 的 sanitizer 作业要 clang + 组织额度才能跑；本地复现改用远端 `ubuntu`：`cmake -S . -B <tree> -G Ninja -DCMAKE_BUILD_TYPE=Debug -DTATUM_STATIC_LINK=OFF -DCMAKE_C_FLAGS="-fsanitize=address -fno-omit-frame-pointer -g"`，再 `ASAN_OPTIONS=detect_leaks=0 ctest --test-dir <tree> --output-on-failure -R '^test_'`——`-R '^test_'` 正是 CI 作业的范围（**37** 例），全量是 **329** 例。三个 ASan 缺陷（`BUG-070`/`071`/`072`）都是这样复现的：GCC 报的位置与 Clang 完全一致。注意 `-static` 与 ASan 互斥，ASan 树必须带 `-DTATUM_STATIC_LINK=OFF`。出处：TC-460、`.github/workflows/sanitizers.yml`、`src/CMakeLists.txt`。

- **`-static` 与 ASan 互斥**：ASan 运行时要动态加载器，静态链接的 ASan 目标在链接期报 `undefined reference to _DYNAMIC`；本仓 `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` 五个独立二进制在非 MSVC、非 Apple 平台默认加 `-static`。判据：`grep 'LINK_FLAGS.*-static' build.ninja` 看链接行；sanitizer 树用 `-DTATUM_STATIC_LINK=OFF` 关掉，别在 `src/CMakeLists.txt` 里正则匹配 `CMAKE_C_FLAGS` 去猜是不是 sanitizer 构建。出处：TC-459、`src/CMakeLists.txt`、`docs/high-level-design.md`。

- **新增任务卡后必须重跑 `python tools/gen_ai_index.py`**：`tracking/task-cards/INDEX.md` 与 `.ai/sessions/INDEX.md` 是生成物，新增或删除卡片后不重跑，pre-commit 钩子的 `gen_ai_index --check` 就会以「现有 N 行，应为 N+1 行」判红。出处：TC-459、`docs/process/dev-test-playbook.md` §3。

- **Long-lived agent shell cannot find `cl.exe` or `node`/`nasm` on PATH on Windows**: Git Bash strips
  environment variables whose names contain parentheses (`ProgramFiles(x86)`), and a long-running
  desktop agent process inherits an old PATH snapshot taken before User PATH updates (so `Launch-VsDevShell.ps1`
  fails to locate `vswhere.exe` or `build.py` loses `node`/`nasm`). Do **not** edit the tri-repo unified
  `tools/env_config.py` or create `.tatum.local.json` for this: spawn a child process whose environment sets
  `ProgramFiles`/`ProgramFiles(x86)` explicitly and whose `PATH` is the live registry Machine+User `Path`
  expanded with `ExpandEnvironmentStringsW` (plus `PYTHONIOENCODING=utf-8`). Verified `doctor.py` = 13 OK / 0 WARN
  and full Debug/Release green. Source: TC-458 takeover (`SESSION-20261228-06.md`), `environment-reproducibility.md`.

- **`git commit` from a Python subprocess fails with `cannot spawn .githooks/pre-commit`**: on Windows the
  tri-repo registry `PATH` has `Git\cmd` but not `Git\usr\bin`, so `git` cannot find `sh.exe` to run the
  `#!/bin/sh` hooks. Do not bypass hooks or edit global git config: append the directory of `sh.exe`
  (from `cygpath -w $(which sh)` in the Bash session) to the child process `PATH` just for the `git commit`
  call. This runs both `pre-commit` and `commit-msg` normally. Source: TC-458 commit (`990d19c3`), `SESSION-20261228-07.md`.

- **Parallel CTest transient `IO004 cannot write output file` on a single Golden case**: when one Golden
  (e.g. `golden_cli_replace_existing` on `replace_existing.out`) fails `IO004` under `-j 16` after an
  interrupted run, re-run that case solo first before suspecting product code — no other CTest case writes
  that path. Here it passed solo and then passed both full Debug and Release runs. Source: `SESSION-20261228-06.md`.

- **改内部结构体（`Section`/`LangObjSection`/`LinkImage`/`LinkComdat`）后必须整树重编，增量 Ninja 可能留下不一致目标文件**：
  在 `src/lang_asm_internal.h` 新增字段后直接增量构建，测试会出现与改动完全无关的字节错值（本例：`dw t` 取到 0x10、`dw $` 报 `AS023` 且值是指针量级），而源码逻辑正确。在 `src/link/link_internal.h` 的 `LinkImage` 加字段后增量构建，只有 `link_coff.c.obj` 被重编而 `link_image.c.obj` 仍是旧布局：`link_sym_find` 返回 0 后写 `img->syms[si].used` 崩溃（访问 0x21，即 `syms` 被读成 NULL），`test_link_bin` 的 ELF 用例也报与改动无关的字节/布局错值。判据：同一份源码用全新构建树（`rm -rf build/debug` / `rm -rf build/release`，或 `--asan` 树）跑同一用例结果正确，即可判定为陈旧目标文件而非产品缺陷。出处：TC-462、TC-468 实施轮。

- **在 `docs/syntax-v0.1.md` §9.3 新增反引号词要同步 `tests/check_doc_cpu_names.py` 的 `NOT_NAMES`**：
  该门禁把 `### 9.3` 到下一个 `###` 之间所有反引号记号当成 cpu/isa 名，不认识就判红（`'AS299' is not an isa or cpu name`）。新增属性名、选择名、COFF 字段名与相关诊断码时把它们加入 `NOT_NAMES` 的分类注释里；不要改扫描范围或放宽比较。出处：TC-462（`comdat=/leader=/assoc=`）。

- **改动共享内部结构体后，先清理构建树再信测试结果（TC-475 复现）**：本轮 `LangAsmSpan` 增 `sec_off`、`Src` 增 `track_line_off`、`ExecCpu` 增 `mem_size`/写日志后，增量 Ninja 只重编了部分对象；`test_link_coff`/`test_link_elf`/`test_lang_asm_symbol` 等与改动无关的用例出现 `0 != 1`、字段错位与 0xC0000409 崩溃。判据：`rm -rf build/debug build/release` 后 `python tools/verify.py --force` 全绿（本机 Debug/Release 各 337/337）。出处：TC-475 实施轮。

- **MASM/ASM86 的 `org` 在 bin 输出里会填零到该地址**：`tatum --syntax=masm|asm86 -f bin` 对 `bits 16 / org 0x100 / mov ax,5` 产出 0x103 字节（前 0x100 个 0，代码从偏移 0x100 起），与 tatum/nasm 方言（3 字节）不同；给嵌入 API 写“字节与 CLI 逐字节一致”的夹具时按方言实际口径断言，并把 `spans[].byte_offset` 钉在 0x100。出处：TC-475、`ADR-0082 D4` 方言 gap 填充分支。

- **VS 升到 2026 (v18) 后 `vswhere.exe` 可能缺失，`Launch-VsDevShell.ps1` 与 `tools/build.py` 的 MSVC 自动发现双双失效**：判据是 `C:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe` 不存在、注册表 `ProgramFiles(x86)` 读出空值，而 VS 实例本体在 `C:\Program Files\Microsoft Visual Studio\18\<edition>`。不要为此修 `tools/env_config.py` 或创建 `.tatum.local.json`：在跑 `python tools/verify.py` 的同一会话里先 `Import-Module <vs>\Common7\Tools\Microsoft.VisualStudio.DevShell.dll; Enter-VsDevShell -VsInstallPath <vs> -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'`（给 `-VsInstallPath` 时 `Enter-VsDevShell` 不走 vswhere），看到 `cl.exe` 后直接跑 verify。出处：SESSION-20261228-21（记账收口轮）。

- **历史任务卡 frontmatter 有三代键名与多代证据形态，批量脚本不能只认 `card_id:` / `## Actual Changes`**：键名有 `id:`（TC-163 等）、`card_id:`、`task_id:`（TC-445 等）；交付证据有英文 `## Actual Changes`、中文 `## 实际改动`、`## 实际改动 / 偏离项`、`## 验收结果`，或全部验收框 `- [x]` 勾完，或交付提交正文 + `tracking/development-log.md` 记录。判据：批量前先按 `(?:card_id|task_id|id):` 抽 ID 并同时查这几种证据标题，否则会误判为「无证据」。出处：SESSION-20261228-22（全量卡片状态审计轮）。

- **提交标题出现卡号不等于交付，交付提交也可能不写卡号**：建卡/收口 docs 提交同样会带卡号；反之 TC-263..TC-269 的拆分提交只写范围（`TC-262～TC-266`）、`aeb7dd0b` 一个提交同时交付 TC-445..448。判定必须多源（卡内证据段 + 验收框 + `development-log.md` + 仓库产物），找不到锚点时用交付内容特征词（如 `lang_disasm_decode`、`vpsllvq`）在 `git log` 反查后再取日期。`git log --format='%h %ad %s' --date=short` 的列序是「哈希 日期 主题」，正则别把日期写在哈希前。出处：SESSION-20261228-22。

- **PowerShell 批量重写卡文件的坑（行尾与尾部空行）**：`Set-Content -Encoding utf8NoBOM` 会写出 CRLF，`.gitattributes`（`eol=lf`）会告警；改用 `[System.IO.File]::ReadAllText` → `-split "`\n"` → `[System.IO.File]::WriteAllText(path, text, [System.Text.UTF8Encoding]::new($false))`，且**不要无条件在末尾补 `\n`**（会给原本无尾换行的文件多出一个空行，diff 从 +450 变 +664）。改完用 `git diff --numstat` 逐文件核对应为 `2 1` 或 `1 1`。出处：SESSION-20261228-22。

- **`docs/development-status.md` 已逼近 24 KB 上限（约 24,553 / 24,576 字节）**：任何新行只要增加超过约 20 字节就会让 `check_context_budget` 判红（该门禁把「里程碑状态快照（按需查）」限在 24 KB）。给 status 加内容时同时压缩旧文案或把已交付历史细节移入 `development-log.md`，不要改 `tools/check_context_budget.py` 的上限；改完用 `[System.Text.Encoding]::UTF8.GetByteCount` 量实际字节数。出处：SESSION-20261229-01（ADR-0280 / TC-464 接受轮）。

- **`check_docs`/`mirror_parity` 对「英文源升版而 zh-Hans 镜像未升版」的文档会判红（除非该路径在 `tests/zh_hans_mirror_baseline.txt` 基线中）**：改英文受控文档（`guide-user-manual.md`、`reference/tatum-link.md`、`reference/toolchain-capabilities.md` 等）升版时，若它的 zh-Hans 镜像不在基线中，必须同步更新镜像内容并让 `version`/`last_reviewed` 与英文源一致；只升英文会在 `verify.py --gates-only` 的 `check_docs` 与 `check_mirror_parity` 两项同时失败。出处：SESSION-20261229-03（TC-464）。

- **新增 `src/link/*.c` 模块后 `check_arch_docs` 要求登记进 `docs/high-level-design.md` 的模块清单**：只在 `src/CMakeLists.txt` 加文件不够，`check_arch_docs` 会报 `src/link/link_export.c is not documented in docs/high-level-design.md`；把文件名写进 HLD 的 `link` 条目并同步升版即可。出处：SESSION-20261229-03（TC-464）。

- **`tests/gen_diag_codes.py` 有僵尸码检查：新增诊断码必须先有调用点再生成**：只往 `src/diag_codes.def` 加一行（无 `diag_error_c` 调用）时生成器报 `FAIL 僵尸码（无任何调用点使用）` 并拒绝写出表与 `docs/diagnostics.md`；先把代码里的调用点写完，再跑 `python tests/gen_diag_codes.py`（`--check` 应报 `OK N 个码 / 覆盖率 X/X`）。出处：SESSION-20261229-03（TC-464 的 LK034/LK035）。

- **共享内部结构体（如 `LinkImage`）加字段后若只增量构建了单个目标，其它测试二进制是旧布局**：本次只 `python tools/build.py -t tatum-link` 后跑 ctest，6 个 link 单元测试失败/崩（rc=3 或 SEGFAULT），`python tools/build.py` 还显示 `ninja: no work to do`；`Remove-Item -Recurse -Force build\debug` 后重建，15/15 全绿。判据与处理同 TC-475 清理构建树条目：改共享内部结构体后一律清树重建再信测试结果。出处：SESSION-20261229-03（TC-464）。

- **给 `src/link/` 新增编译单元后，除了 `src/CMakeLists.txt`，还要同步 `tests/unit/CMakeLists.txt` 的 `TATUM_LINK_TEST_SOURCES`**：链接器单元测试直接把 `src/link/*.c` 编进每个 `test_link_*` 可执行文件；只加进 `tatum-link` 目标时，`link_elf_out.c` 引用新符号（如 `link_ehframe_merge`）会让所有 `test_link_*` 在链接阶段报 `LNK2019`/`undefined reference`，而 `tatum-link.exe` 本身构建成功。判据：构建日志里只有 `tests/unit/test_link_*.exe` 失败且报新符号未定义。出处：SESSION-20261229-05（TC-465 的 `link_ehframe.c`）。

- **`nm_print_symbols` 会原地压缩调用方的 `NmSym` 数组，调用方不能事后按 `syms[i].name` 逐个释放**：`-u`/`-g` 过滤把命中的项前移覆盖前面的槽位后，数组尾部仍保留旧指针，调用方若再遍历 `syms[i].name` 释放就会重复释放（OMF 读取器用 `str_dup_n` 分配名字，实测 `tatum-nm -u` 在 Debug 构建下退出码 3、stdout 因缓冲丢失为空，stderr 出现与程序无关的噪声，根因是 MSVC 调试堆 abort）。判据：默认模式正常、只有过滤模式崩溃且符号名由读取器自己分配；修复方式是把分配的名字登记到独立的 `owned` 指针数组统一释放。出处：TC-466 Slice D（`src/nm/nm_omf.c`）。

- **`docs/syntax-v0.1.md` §9.3 内不要给非 CPU/ISA 标识符加反引号**：`doc_cpu_names` 门禁把 `### 9.3` 到下一个 `###` 之间所有反引号单记号当 cpu/isa 名比对 `tools/cpus.dat`，新写的 `SHF_TLS`/`STT_TLS`/`R_X86_64_TPOFF32`/`AS256`/`AS020`/`0x403` 等会直接判红；除了把词加入 `tests/check_doc_cpu_names.py` 的 `NOT_NAMES`（该文件可能不在任务卡白名单内），也可以在该节内用无反引号写法避免误判。出处：TC-466（§9.3 TLS 条目）。

- **BSD `__.SYMDEF SORTED` 没有尾部偏移数组**：标准 FreeBSD/LLVM 布局是 `u32 ranlib 字节数` → 按符号名排序的 `(strx u32, member_header_off u32)` 项 → `u32 字符串表字节数` → NUL 结尾字符串；ADR 文字里的「member-header offset array terminated by 0」应理解为 ranlib 项自带成员头偏移，而不是在末尾再写一个 0。`tatum-ar` 读写均按标准布局，并用真实 BSD 归档/LLVM ArchiveWriter 行为核对。出处：TC-466 Slice C。

- **生成器结构体加字段后，`tests/check_insn_tables.py` 的合成 128 位掩码用例硬编码旧行格式**：给 `CpuDef` 增 `vendor` 并让 `ISA_DEFS` 输出第四字段后，`insn_tables_gen` 报 `128-bit mask source lacks '{"zzfeat115", ..., 64},'`；该用例在临时目录追加合成 `[isa]` 行并比对生成源码字面量，需把期望更新为 `..., 64, 0},`（ISA 级 vendor 恒为 0）。出处：TC-477 实施轮（`tests/check_insn_tables.py` 的白名单偏离记在卡内）。

- **`ExecCpu.gpr[]` 只有 16 个槽位（AX..DI + R8..R15），而 `EXEC_R8..EXEC_R15` 枚举值是 14..21**：`exec.h` 的 `exec_reg_index` 编号空间把 CS..FLAGS 排在 8..13，测试里写 `g_cpu.gpr[EXEC_R11]` 会越界写（Debug 下直接崩溃且无 FAIL 输出）；R8–R15 在 `gpr` 中固定为 `gpr[8..15]`，测试直接用常量下标或经 `exec_reg_set`。出处：TC-478 Slice B 实施轮（`tests/unit/test_exec.c`）。

- **`exec_step` 的写回调只在 `old_byte != new_byte` 时投递**：测试用写回调验证 `inject_irq`/`set_state` 重入时，若目标内存与待写值相同（如 EAX=0 写已为 0 的地址、压栈返回 IP 的低/高字节含 0），回调不会触发，相关 `reentrant_*_rc` 保持 0 而被误判为未拒绝；夹具需保证写入值每个字节都非零/与旧值不同，并显式断言回调次数。出处：TC-478 Slice C/D 实施轮（`tests/unit/test_tatum_embed.c`）。

- **IVT 帧投递的写回调按「首次触达顺序」而非地址升序到达**：`ivt_deliver` 依次写 FLAGS（`SP-2`）、CS（`SP-4`）、IP（`SP-6`），所以回调地址顺序是 `SP-2, SP-1, SP-4, SP-5, SP-6, SP-7`；且压栈的 IP/CS 常含 0x00 字节，若栈槽原值为 0，这些字节因 `old == new` 被抑制（6 字节只剩 4 次回调）。要断言 6 字节帧，先把栈槽填 `0xFF` 再断言回调次数与顺序。出处：TC-479 Slice C 实施轮（`tests/unit/test_exec.c`、`tests/unit/test_tatum_embed.c`）。

- **16 位移位计数按 5 位掩码（`& 0x1F`），CL=16 并不等于 0**：`shl ax, cl` 在 CL=16 时执行 16 次移位（结果 0、CF=原 bit0），掩码为 0 的无操作要测 CL=32（或 `imm8` 为 32）；64 位操作数才用 6 位掩码。设计卡示例若写「CL=16 掩码为 0」按 SDM/ADR 规则修正测试取值。出处：TC-479 Slice A 实施轮（`tests/unit/test_exec.c`）。

- **`EXEC_ERR_FAULT` 是唯一提交状态的非常规结果**：`exec_step_core` 的 `done:` 对它单独走 `commit_step_writes` 并清 `step_err`/`step_data_bytes`/`step_port_accesses` 后直接返回，不递增 `insn_count`/`cycle_count`，也不回滚；只有段式 16 位模式的两处 profile 门控 `#UD` 会进入该路径，其它非 OK 结果仍必须 `memcmp` 全零变化。出处：TC-479 Slice C 实施轮（`src/exec.c`、`docs/design-execution-engine.md` §2.7）。

- **`EXEC_STEP_WRITE_CAP` 只有 256 字节，经典 `rep stosw` 清 80×25 VGA 文本缓冲要写 4,000 字节**：给 Phase 5 设计 string/REP 指令时若沿用旧容量，`mem_put` 会在第 257 字节触发容量守卫并整步回滚，真实模式 VGA 演示无法执行；ADR-0287 D4 因此把上限提到 4096（`ExecCpu` 内部增长约 60 KiB，`TatumEmbedCpu` 仍不透明、公共 ABI 不变），超出 4,096 字节的单指令仍按既有 `EXEC_ERR_UNSUPPORTED` 回滚。出处：SESSION-20261229-16（ADR-0287 起草轮）。

- **TDD 红阶段可能是编译失败而非断言失败**：当切片要新增枚举值或公共宏（如 `EXEC_ERR_DIVIDE`/`TATUM_EMBED_EXEC_DIVIDE`）且测试先引用它时，`test_exec`/`test_tatum_embed` 在编译期就红，没有检查项计数可记；卡与交接里如实写「构建失败」即可，不要为了凑数字先加常量再假装红。出处：TC-480 Slice A 实施轮。

- **`ExecCpu` 约 60 KiB 且 `step_writes` 残留上一步数据**：`EXEC_STEP_WRITE_CAP` 提到 4096 后不要在测试里同时开多个 `ExecCpu` 栈副本（会压爆栈），部分写失败后的回滚断言也只比对应字段，不要对整份 `ExecCpu` 做 `memcmp`（`step_writes` 尾部旧数据不保证被清零）。出处：TC-480 Slice C 实施轮（`tests/unit/test_exec.c`）。

- **字符串指令的地址寄存器推进：MOVS 同时推进 SI 与 DI**：`exec_string` 里 DI 只在 `kind == 0 || 1 || 2 || 4`（MOVS/CMPS/STOS/SCAS）推进，漏掉 `kind == 0` 时 MOVS 源端前进而目的端原地覆盖；LODS（`kind == 3`）只推进 SI。另外 DF=1 时「先写再减」：目标地址是减之前的 DI。出处：TC-480 Slice C 实施轮。

- **`86`/`87` XCHG 是内存小端交换，测试期望别写成直觉字节序**：`87 0F`（xchg cx, [bx]）在内存里存 `0F` 处 `12 34` 时，CX 得到 `0x3412`。`98`/`99`（CBW/CWD/CWDE/CDQ/CDQE/CQO）按 `md.width` 选宽度，`66 98` 是 16 位 CBW 而非 32 位；`48 90` 仍是 NOP，`41 90`/`49 90` 才是 `xchg r8d/r8, eax/rax`。出处：TC-480 Slice A 实施轮（`tests/unit/test_exec.c`）。

- **`LAHF`/`SAHF` 的操作码极易记反：`9F` 是 `LAHF`、`9E` 是 `SAHF`**：写 Phase 6 测试与 ADR 前先用 NASM 3.02 实测（`lahf` → `9f`、`sahf` → `9e`），不要凭记忆写 `9E=LAHF`。`LAHF` 把 `SF:ZF:0:AF:0:PF:1:CF` 写入 `AH`，`SAHF` 只从 `AH[7,6,4,2,0]` 载入 `SF`/`ZF`/`AF`/`PF`/`CF`。出处：TC-481 / ADR-0288 起草轮。

- **16 位模式下 `0x0F` 转义分支目前只放行 `CPUID`，其余全部拒收**：`src/exec.c` 的 `case 0x0F` 在 `md.bits == 16` 时先于 Jcc 区间检查直接返回 `EXEC_ERR_UNSUPPORTED`；要支持 `0F AF`/`0F B6`/`B7`/`BE`/`BF` 必须收窄该拒绝，同时保持 `0F 05`（仅 64 位）与 `0F 80..8F`（仅 32/64 位）的既有模式限制。出处：TC-481 / ADR-0288 起草轮。

- **按指令 CPU profile 门控复用 `i80186`/`i386` 既有键，不要按 `i286` 门控 186 指令**：`tools/cpus.dat` 里 `i80186` 是 `i286`/`i386` 的父级（`CPU_FEAT_I80186` = bit 43），`PUSHA`/`POPA`/`PUSH imm`/`ENTER`/`LEAVE`/`IMUL imm` 在 80186 已存在；门控键必须与 `tools/insns.dat` 的汇编期要求一致（`60/61/68/6A/69/6B/C8/C9` → `i80186`，`0F AF/B6/B7/BE/BF` → `i386`，`9E/9F/D7` 无额外键）。`PUSHA`/`POPA` 在 64 位模式非法（`insns.dat` 标 `n64`，NASM 报 instruction not supported in 64-bit mode），应返回 `EXEC_ERR_UNSUPPORTED`。出处：TC-481 / ADR-0288 起草轮。

- **64 位模式下 `md.width` 默认是 4，栈类指令要用 `md.stack_w` 作操作宽度**：`exec_step_core` 的前缀解析在 64 位模式无 `REX.W` 时把 `md.width` 设为 4（普通指令的 32 位默认操作数宽度），而 `ENTER`/`LEAVE`/`PUSH`/`POP`/`CALL`/`RET` 的默认操作数是 64 位，等于 `md.stack_w`（8，带 `66` 为 2）。写 `ENTER`/`LEAVE` 时若用 `md.width` 读写 `BP`，64 位模式会把帧指针/栈指针截成 32 位（表现为 `BP` 变成 `0x00000000FFFFFFF0`）。出处：TC-481 Slice B 实施轮。

- **`tatum_embed` 的写回调只对「值确实改变」的字节触发**：公开层在提交单步写日志时比较新旧字节，相同值不发事件。因此对全零内存执行 16 位 `PUSHA`（8 个 2 字节槽 = 16 字节）只产生 9 次回调（8 个低字节 + 原始 `SP` 的 2 个字节）。写公开层测试期望时先按值变化过滤，不要照搬 `test_exec` 的写字节总数。出处：TC-481 Slice C 实施轮（`tests/unit/test_tatum_embed.c`）。

- **`setup_seg(0x10100, ...)` 的 16 位初始 `IP` 是 `0x0100` 而不是 0**：`exec_init_mem` 把 `org` 低 16 位写入 `ip`；段式测试里 `CS=0x1000` 配合 `org=0x10100` 时，指令后 `ip` 期望应为 `0x0102`（不是 2），中断帧里的故障 `IP` 也是 `0x0100`。出处：TC-481 Slice A 实施轮（`tests/unit/test_exec.c`）。

- **`bswap` 只有 32/64 位形式，16 位操作数尺寸应拒收**：`tools/insns.dat:2141-2142` 只有 `gpr32`/`gpr64` 行；`bits 16` 下 `bswap eax` 编为 `66 0f c8`（`md.width == 4`），而 `bswap ax` 在 `bits 16` 与 `bits 32` 下都被 tatum/NASM 拒绝（`AS105: operand 1 of 'bswap' must be a 32-bit general register`）。执行器对 `md.width == 2` 的 `0F C8+rd` 返回 `EXEC_ERR_UNSUPPORTED`，不要做成 32 位交换。出处：TC-482 / ADR-0289 起草轮。

- **`BT`/`BTS`/`BTR`/`BTC` 的内存寄存器位偏移是位串寻址，不是取模**：内存操作数 + 寄存器位偏移时，字地址位移 = 有符号偏移算术右移 `log2(操作数位数)`（16/32/64 位分别为 4/5/6）再乘 `md.width`，位索引才是 `off & (位数-1)`（如 32 位下 `ECX = -1` 读 `EA-4` 的 bit 31）；只有寄存器目的操作数与立即数形式才把位索引直接取模。实现时复制解码后的 `ModRM` 只改 `addr` 并保留 `seg`，再走 `rm_get`/`rm_put`。出处：TC-482 / ADR-0289 起草轮（SDM Vol.1 §3.1.2.5）。

- **`CMOVcc` 的汇编期门控键是 `i686` 而非 `i586`**：`tools/insns.dat:2885` 把 `$cmovcc` 标为 `i686`；`tools/cpus.dat:190-191` 的 `pentium`（`i586`）不含 `i686`，`pentium-pro` 才含。按 `--cpu pentium` 演示时 `CMOVcc` 应 `#UD`，`--cpu pentium-pro` 才放行。出处：TC-482 / ADR-0289 起草轮。

- **引擎全局约定：64 位模式下的 32 位目的写入保留高 32 位**：`reg_set`/`op_set` 只按 `width_mask(4)` 改写低 32 位（`tests/unit/test_exec.c:2450` 注释 "upper bits kept"），与真实 x86 的零扩展不同。新增指令（如 Phase 7 的 `CMOVcc`/`BSF`/`BSR`/`SHLD`/`SHRD`/`BSWAP`/`XADD`/`CMPXCHG`）直接沿用该约定，不要在某一相里悄悄改成零扩展。出处：TC-482 / ADR-0289 起草轮。

- **`0F` 新指令臂必须放在 16 位拒绝之前**：`src/exec.c:2531-2534` 的 `if (md.bits == 16) { r = EXEC_ERR_UNSUPPORTED; goto done; }` 位于 `CPUID`/`IMUL`/`MOVZX`/`MOVSX`/`SYSCALL` 之后、`Jcc rel32` 之前；Phase 6 的 5 个新 `0F` 形式靠加在它前面才在 16 位模式解码。Phase 7 的 `SETcc`/`CMOVcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG`/`BSWAP` 同理，且 `GATE_FEAT` 放在第二个操作码字节取指之后、`DECODE_RM()` 之前。出处：TC-482 / ADR-0289 起草轮。

- **`pentium` 配置的实际特性闭包含 `i686`（经由 `cx8` 父级链），修正上文「pentium 不含 i686」的说法**：`tools/cpus.dat:190` 的 `pentium` 行列出 `i586,x87,cx8`，而 `cx8` 的父级是 `i686`，生成表 `src/lang_cpu_tables.c:36` 的掩码为 `0x2BF`（含 bit5 = `i686`），所以执行器与汇编器在 `pentium` 配置下都放行 `CMOVcc`。写「i586 无 i686」门控用例前先查 `src/lang_cpu_tables.c` 里该模型的掩码，或改用纯 `i586,x87` 的 `k5`（掩码 `0x9F`）作边界；要改 `cpus.dat` 属数据修正，另行建卡。出处：TC-482 Slice 门控实施轮。

- **`SHLD`/`SHRD` 的 imm8 与 CL 操作码是两对，极易记混**：`0F A4` = `SHLD imm8`、`0F A5` = `SHLD CL`、`0F AC` = `SHRD imm8`、`0F AD` = `SHRD CL`。写 16 位 `shrd ax, bx, 17` 时汇编结果是 `0F AC D8 11`（imm8），不是 `0F AD`；`0F AD D8` 只表示 CL 形式。出处：TC-482 Slice B 实施轮（tatum 实测字节核对）。

- **内存 `XADD`/`CMPXCHG` 的周期计数包含读与写的数据字节**：`step_data_bytes` 同时累加 `rm_get` 与 `rm_put` 的宽度，所以 `xadd [bx], cx`（16 位）周期为 `1 + 2 + 2 = 5`、`xadd [ebx], ecx`（32 位）为 `1 + 4 + 4 = 9`；`cmpxchg` 相等为 `1 + 2w`，不等（无写入）为 `1 + w`。写测试期望时先按是否触发写回算数据字节，不要按「一次访问」记。出处：TC-482 Slice C 实施轮（`tests/unit/test_exec.c`）。

- **32/64 位内存操作数测试不要照搬 16 位 ModRM 字节**：16 位的 `rm=4` 是 `[SI]`（无 SIB），同一 ModRM 字节 `0F 45 0C` 在 32 位模式下表示 `[ESP]` 并要求再取 1 字节 SIB，测试会得到 `EXEC_ERR_TRUNCATED` 而非预期执行；32 位 `[ESI]` 要写 `0F 45 0E`。出处：TC-482 门控测试实施轮。

- **测试里把 `ExecCpu.flags` 设为 `0xFFFF` 后断言「只剩算术位」会失败**：`add_flags_carry`/`sub_flags_carry` 只改 `CF/PF/AF/ZF/SF/OF`，`IF`/`TF`/`DF`/保留位保持原值（`0xFFFF` 执行 `add` 后得 `0xF72E` 而非仅 `PF`）。期望要么从 0 起设标志，要么显式按 `0xFFFF & ~(六个算术位) | 期望位` 计算。出处：TC-482 Slice C 实施轮。

- **`0F 90` 等 Phase 7 操作码不再是「白名单外」负例字节**：`tests/unit/test_exec.c` 的 `failure_keeps_state` 原用 `{0x0F, 0x90}` 测未支持指令，`SETcc` 落地后它变成缺 ModRM 的 `EXEC_ERR_TRUNCATED`；负例夹具改用仍不在白名单的 `{0x0F, 0x0B}`（UD2）。后续每落地一批 `0F` 指令都要扫一遍旧负例字节。出处：TC-482 Slice A 实施轮。

- **`LOCK` (`F0`) is rejected by the executor but accepted by the assembler**: the 32/64-bit prefix loop returns `EXEC_ERR_UNSUPPORTED` for `0x67 || 0xF0` (`src/exec.c:1481-1484`), and the 16-bit prefix loop does not parse `F0` at all (it becomes opcode `0xF0` → `default:` unsupported); meanwhile the assembler accepts `lock` via `lock_allowed_mnemonic` + memory-first-operand (`src/lang_asm_names.c:118-148`, `AS169`/`AS170`). When adding locked forms, mirror that mnemonic list and require `rm.mod != 3`. Source: `ADR-0290` D2 / `TC-483` scoping.
- **The `0F C7` group cannot use the Phase 6/7 gate-before-ModRM precedence**: `/1` (`CMPXCHG8B`/`CMPXCHG16B`), `/6` (`RDRAND`) and `/7` (`RDSEED`) are distinguished by the ModRM reg field, so the arm must fetch the ModRM byte first, select the form, run `GATE_FEAT`, then decode SIB/displacement; a missing ModRM byte is `EXEC_ERR_TRUNCATED` on every profile (`ADR-0290` D4.2).
- **`CMPXCHG16B` is 64-bit only and `66` does not select it**: tatum/NASM reject `cmpxchg16b` in `bits 16`/`bits 32` (`AS234` / "instruction not supported in 32-bit mode"); `0F C7 /1` is `CMPXCHG16B` only with `md.width == 8` (64-bit `REX.W`), while `66 0F C7 /1` remains `CMPXCHG8B` (operand-size prefix ignored). Source: `ADR-0290` D3 / `TC-483` scoping (verified 2026-12-29).
- **`bits 16` legacy-SSE rows (`SSE.66`/`SSE.NP`) emit the wrong `66` byte in tatum (`BUG-078`)**: in `bits 16`, `rdrand ax` assembles to `66 0f c7 f0` (NASM: `0f c7 f0`) and `rdrand eax` to `0f c7 f0` (NASM: `66 0f c7 f0`); `movbe` shows the same inversion. `emit_legacy_modrm()` writes the forced `pp` prefix unconditionally (`src/lang_asm_encode_legacy.c:646-654`). Use NASM-verified bytes for 16-bit fixtures of these rows and do not trust tatum `bits 16` assembly of SSE rows. Source: `BUG-078`, `ADR-0290` D6.
- **Profile boundaries for `cx8`/`rdrand`/`rdseed` in `tools/cpus.dat`**: `pentium` lists `cx8` (so `CMPXCHG8B` is allowed there), `k5` (`i586,x87`) lacks `cx8`, `486dx` lacks `cx8`, `sandybridge` has `xsave` but not `rdrand`, `ivybridge` adds `rdrand` but not `rdseed`, `haswell` lacks `rdseed`, `broadwell` adds `rdseed`. Pick gate boundary tests from these rows (`tools/cpus.dat:185-230`), not from generation names. Source: `ADR-0290` D5 / `TC-483` scoping.

- **Locked vs unlocked instruction `IP` differs by the `F0` byte**: `phase8_lock_pair` compares registers, flags, `insn_count`/`cycle_count`, write log and memory, but not `IP` (locked form is 1 byte longer; repeated `F0` is 2 bytes longer). Source: `TC-483` Slice A implementation.
- **`CMPXCHG8B`/`CMPXCHG16B` replacement order is `ECX:EBX`/`RCX:RBX` with the low half at the lower address**: memory low dword/qword = `EBX`/`RBX`, high = `ECX`/`RCX`; test `want` arrays must put `EBX`/`RBX` bytes first. `CMPXCHG8B` in 64-bit mode writes 32-bit halves via `reg_set(..., 4, ...)` and keeps upper 32 bits of `RDX:RAX`. Source: `TC-483` Slice B implementation.
- **`RDRAND`/`RDSEED` instruction lengths and value inputs**: `0F C7 F0/F8` is 3 bytes (`IP = 0x103` in 32-bit) and 64-bit `48 0F C7 F0/F8` is 4 bytes (`IP = 0x104`); `snap_ip` is the instruction start, `insn_count`/`cycle_count` are the pre-step counters, so two consecutive `RDRAND`s use different `(snap_ip, insn_count, cycle_count)`. Source: `TC-483` Slice C implementation.
- **Public `tatum_embed_cpu_reg_set` masks to the mode width**: in 16-bit mode only the low 16 bits are stored, so 16-bit fixtures of `CMPXCHG8B` must use zero upper halves for `EDX:EAX` (e.g. `EAX = 0x00003344`) instead of 32-bit values; remember the public write callback also suppresses unchanged bytes. Source: `TC-483` embed test implementation.

- **`F3 90` 既是 `PAUSE` 也是 Phase 5 的「REP 非字符串」负例字节**：`src/exec.c:1595-1612` 的 REP 检查只放行 `A4..AF`，`F3 90` 因此返回 `EXEC_ERR_UNSUPPORTED`，且 `tests/unit/test_exec.c:4243`/`:4262` 用它作负例；实现 Phase 9 `PAUSE` 时只对 `op == 0x90 && md.rep == 1 && !md.rex_b` 放宽，`F2 90` 与 `F3 41..4F 90`（`REX.B` 置位即 `XCHG r8..r15, rAX`）保持不支持，并把这两个旧夹具换成 `{0xF3, 0xC3}`。出处：`ADR-0291` D2 / `TC-484` 起草轮。
- **`0F 0B`（`UD2`）被两处旧夹具当作「白名单外」样本**：`tests/unit/test_exec.c:218`（`failure_keeps_state` 期望 `EXEC_ERR_UNSUPPORTED`）与 `:2806`（段式 16 位 `#UD` 投递测试用 `8086` 配置期望 `EXEC_ERR_UNSUPPORTED`）；实现 `UD2` 后前者变成 `EXEC_ERR_UD`、后者因 `i386` 门控失败触发向量 6 变成 `EXEC_ERR_FAULT`，必须换成仍不在白名单的操作码（如 `{0x0F, 0x04}`）。出处：`ADR-0291` D6 / `TC-484` 起草轮。
- **`tools/cpus.dat` 把 `fxsr` 建模为 `sse` 的子级，只有 `pentium2`/`athlon` 显式列出**：`tools/cpus.dat:100` 的 `fxsr` 父级是 `sse`，因此 `pentium3`/`pentium4`/`core2`/`sandybridge`/`haswell`/`broadwell`/`skylake` 等列出 `sse`/`sse2` 的配置**不含** `fxsr`；汇编器在 `[cpu pentium4]` 下对 `fxsave` 报 `AS083`（"requires FXSR, which is not enabled by cpu 'pentium4'"）。执行器 `FXSAVE`/`FXRSTOR` 门控 `CPU_FEAT_FXSR` 必须与汇编器一致（INV-01），写门控期望时用 `pentium2`/`athlon` 作放行边界、`pentium4`/`sandybridge` 作 `#UD` 边界；要修 `cpus.dat` 属独立数据卡。出处：`ADR-0291` D5 规则 4 / `TC-484` 起草轮（2026-12-29 实测）。
- **`pentium` 配置闭包含 `i686`（经 `cx8` 父级链），`k5` 才是纯 i586 边界**：`tools/cpus.dat:190` 的 `pentium` 列 `i586,x87,cx8`，`cx8` 父级是 `i686`，所以 `RDPMC`/`SYSENTER`/`SYSEXIT`（键 `i686`）在 `pentium` 上放行；要测 i586 不含 i686 的边界用 `k5`（`i586,x87`）。`sandybridge` 列 `avx,xsave`，经 `avx→abm→movbe→popcnt→rdtscp→sse42→...→sse2` 闭包同时含 `rdtscp`/`sse2`，故 Phase 9 的 `RDTSCP`/`PAUSE`/`XGETBV` 均放行，但 `FXSAVE` 仍 `#UD`（无 `fxsr`）。出处：`ADR-0291` D5 规则 3 / `TC-484` 起草轮。
- **`0F 01` 与 `0F AE` 组不能沿用 Phase 6/7 的「先门控再取 ModRM」顺序**：`0F 01 D0`（`XGETBV`）、`0F 01 D1`（`XSETBV`）、`0F 01 F9`（`RDTSCP`）与 `0F AE /0`（`FXSAVE`）、`/1`（`FXRSTOR`）的形式选择都在 ModRM reg 字段，且同组还混有非 Phase 9 指令（`SGDT`/`INVLPG`、`LFENCE`/`CLFLUSH`/`LDMXCSR`）；必须先取 ModRM 字节（缺失在任意配置下都是 `EXEC_ERR_TRUNCATED`），按精确 `(reg, rm)` 或 `/reg` 识别形式，其他形式在任何门控前返回 `EXEC_ERR_UNSUPPORTED`，识别后才 `GATE_FEAT`。与 ADR-0290 D4.2 同一偏离。出处：`ADR-0291` D3.4/D4.1 / `TC-484` 起草轮。
- **NASM 接受 `lock pause`/`lock rdtsc`，tatum 报 `AS169`**：NASM 3.02 对 `lock pause` 产出 `f0 f3 90`、对 `lock rdtsc` 产出 `f0 0f 31`；tatum `lock_allowed_mnemonic`（`src/lang_asm_names.c:118-131`）不含 Phase 9 助记符，报 `AS169`。执行器 `lock_opcode_allowed`/`lock_0f_allowed` 同样不含这些操作码，`F0` 形式返回 `EXEC_ERR_UNSUPPORTED`，以 tatum 为契约。出处：`ADR-0291` §4 / `TC-484` 起草轮（2026-12-29 实测）。
- **`ud2 eax, ebx` 在 NASM 与 tatum 都能汇编成 `0f 0b c3`**：`tools/insns.dat:2584` 有 `ud2 gprW,gprmW GPR.0F:0B/r i386` 这一行，但硬件与执行器都把 `0F 0B` 当两字节 `UD2`；执行器实现 `UD2` 时不要为它取 ModRM，否则会把后面的指令字节吞掉。出处：`ADR-0291` D2 规则 5 / `TC-484` 起草轮。
- **`FXSAVE` 的确定性映像字段偏移在 32 位与 64 位布局下相同**：`FCW` 在偏移 0（`0x037F`）、`FTW` 在偏移 4（abridged，空状态 `0xFF`）、`MXCSR` 在偏移 24（`0x1F80`）、`MXCSR_MASK` 在偏移 28（`0xFFFF`）；`REX.W` 的 `FXSAVE64` 只改变 `FIP`/`FDP` 字段布局（均为 0），所以两种形式产出同一 512 字节。512 字节写入落在 4096 字节写日志容量内，周期按 `1 + 512 = 513` 计。出处：`ADR-0291` D4 / `TC-484` 起草轮（SDM Vol.1 §10.5）。
- **Mach-O object `nlist_64.n_value` includes the input section's `addr`, not a section-relative offset**: for symbol `_sym` in `n_sect = k`, its section offset is `n_value - sect[k-1].addr`; the linked image's symbol value is `image_base + out_sect.addr + offset`. `tatum -g -f macho64` also emits `__debug_*` sections under `__DWARF`, so Mach-O object section numbers are not just `__text`/`__data`. Source: `TC-521` / `ADR-0306` E2E red-phase diagnosis.
- **`otool -tV` and `tatum --disasm --disasm-symbols` only label code-section symbols**: a data symbol such as `gval` legitimately appears in `LC_SYMTAB` (in `__DATA,__data`) but not in either disassembly label stream; restrict label-comparison assertions to symbols whose `n_value` falls inside `__TEXT,__text`. Source: `TC-521` macOS verification.
- **`ADR-0282` D8's Mach-O `-g` rejection (`LK009`) was about DWARF passthrough, not native `LC_SYMTAB`**: widening `-g` to static Mach-O (`ADR-0306`) requires syncing `tests/link/debug_passthrough_e2e.py` `check_negatives()` (format-gate message `"--emit-symtab is only valid for ELF, PE or static Mach-O output"` + OMF / dynamic-Mach-O `LK009` cases), and regenerating `docs/diagnostics.md` for reused `LK022` call sites even when no new diagnostic codes are added. Source: `ADR-0306` §5 / `TC-521`.

- **Mach-O `n_desc` library ordinal lives in the high byte (little-endian)**: `n_desc = (ordinal & 0xFF) << 8` means the two bytes are `0x00, ordinal`; writing `(ord << 8)` into the low byte truncates to `0x0000`. Use `put_byte(0)` then `put_byte(ordinal & 0xFF)`. Source: `TC-522` / `ADR-0307` implementation.
- **Keep `iundefsym = 0` when `nundefsym == 0` so static Mach-O `-g` bytes stay identical to `ADR-0306`**: `macho_symtab_e2e.check_symbols` asserts `LC_DYSYMTAB[4:]` is all zero; setting `iundefsym = nlocalsym + nextdefsym` unconditionally changes static `-g` output. Source: `TC-522` / `ADR-0307` D3.
- **Dynamic Mach-O `-g` reuses the existing layout path**: `compute_layout()` already offsets `symoff` by `bind_size`, `build_signature()` hashes up to `sig_off`, and `make_bind()` already resolves `needed[]` ordinals; the slice only needed the `-l` gate in `link_main.c` (`fmt != FMT_MACHO`) plus trailing `N_UNDF|N_EXT` import entries and `LC_DYSYMTAB` `iundefsym`/`nundefsym` in `link_macho_out.c`. Source: `TC-522` / `ADR-0307`.
- **On this macOS 11.7.11 host `python tools/verify.py --force` needs NASM 3.02 ahead of `/usr/local/bin/nasm`**: the Homebrew symlink is NASM 2.15.05, which fails `win64_coff_struct`/`obj32_struct` (`COFF format does not support any special symbol types`) and the NASM matrices; prepend `/Users/funnyddq/Tools/nasm-3.02/bin` to `PATH`. `web_demo_smoke` also SKIPs when no Chrome/Edge is found (`TATUM_DEMO_BROWSER` unset), so a default run shows 5 expected SKIPs rather than the 4 in older handoffs. Source: `TC-522` verification.

- **PE export directory labels in `--disasm-symbols` need `AddressOfNameOrdinals` as an unbiased EAT index, not an ordinal**: `AddressOfNameOrdinals[k]` directly indexes `AddressOfFunctions` (`Base` is not subtracted, `Base=1` in `tatum-link` DLLs yields index 0 for the first export). Source: `TC-523` / `ADR-0308`, `src/disasm_symbols.c` `collect_pe_exports()`.
- **Filter PE exports by `va_in_code` plus an explicit forwarder range check**: forwarder exports point inside `[export_rva, export_rva + export_size)` (the export directory itself, `.edata`/`.rdata`) and data exports point at `.data`; only `image_base + function_rva` inside a decoded code section may become a label. Source: `TC-523` / `ADR-0308` D1.
- **Build DLL fixtures for `--disasm-symbols` tests with `tatum-link -shared --export <sym>` or `--def` (`name=internal`, alias shares one RVA; forwarders are rejected as `LK034`)**; `tatum-link` DLLs carry no COFF symbol table, so the export directory is the only label source. Source: `TC-523` tests/disasm/symbol_labels.py.
- **Aliased labels at one VA form a contiguous run**: `disasm_symbols_collect()` sorts by `(va, name)`, so two names sharing an address print two adjacent label rows before the instruction; assertions must allow a label run, not a single label. Source: `TC-523` / `ADR-0308`.
- **CodeView 8 record `len:u16` excludes the length field itself**: in `src/codeview.c` `sym_record_end()` writes `total - 2`, so the next record starts at `q + len + 2`; an `S_LABEL32` (`0x1105`) record is `len(2) + kind(2) + offset(4, SECREL) + segment(2, SECTION) + flags(1, u8) + NUL name` with the name at record offset 11 and total size `>= 12` (canonical NASM/LLVM order, `BUG-092` `Fixed` by `TC-526`). Subsections `{kind:u32, size:u32, payload}` start 4-byte aligned (`align4(pos + 8 + size)`), signature `4` at section offset 0. Source: `TC-524` / `ADR-0309`, `src/disasm_symbols.c` `collect_cv_symbols()`.
- **Clamp `.debug$S` to `VirtualSize` when reading a linked PE image**: `tatum-link -g` emits virtual size `0xdc` but raw size `0x200` (zero padding); parsing raw size treats the padding as zero subsections or record bytes. Use `min(VirtualSize, SizeOfRawData)` (fallback raw size when virtual size is 0). Source: `TC-524` / `ADR-0309` D1.
- **After `tatum-link -g`, `S_LABEL32` `offset` is the section-relative SECREL value and `segment` is the 1-based final PE section number**: `link_pe.c` writes `LINK_R_SECTION` as `pe_section_number(img, ts)` and `LINK_R_SECREL` as `target_off + addend`; label VA = `image_base + section[segment-1].VirtualAddress + offset`. Source: `TC-524` / `ADR-0309` D1, `src/link/link_pe.c:415-427`.
- **Multi-object `-g` COFF links concatenate `.debug$S`/`.debug$T` verbatim (`BUG-091`, `Open`)**: `link_coff.c` appends same-named debug sections raw, so a second object's section starts with another signature `4` (parsed as kind 4) and its `S_LABEL32` records are unreachable; `--disasm-symbols` shows only the first object's labels. Test single-object `-g` PE fixtures for `ADR-0309`, and fix `link_coff.c` (subsection/record-level CodeView merge) separately. Source: `TC-524` probe 2027-01-02.
- **`link_codeview_merge()` is single-flush in practice, with a defensive prefix re-merge path**: `link_coff_flush()` merges all pending COFF inputs in one pass, then `link_codeview_merge()` consumes the recorded `LinkCvChunk`s and clears the list. The `link_cv_seclen_*` bookkeeping keeps the length of an already-merged stream prefix and re-merges it as stream 0 if a later flush records new chunks (e.g. archive members), but that path is unreachable today: `LK009` rejects `-g` together with `-l`, and archives passed as positional inputs are not COFF. Test multi-object `-g` with positional objects only. Source: `TC-525`.
- **CodeView 8 merge invariants (`src/link/link_codeview.c`)**: `.debug$S` output = one signature + canonical `f3` STRTAB (union, `00` + NUL names) + `f4` FILECHKMS (24-byte entries, `NameIndex` remapped to merged STRTAB offsets, byte-wise dedup) + `f2` LINES (first input's 12-byte header with merged `.text` size, one block per input, pair offsets rebased by the input's `.text` chunk base; non-first inputs' LINES-header relocations are dropped) + `f1` SYMBOLS (records concatenated in input order). `.debug$T` = one signature + records with byte-identical duplicates dropped. Every kept relocation is remapped through a byte-origin map; any unmappable relocation or malformed stream leaves the section untouched (fail-soft). Source: `TC-525` / `BUG-091` `Fixed`.
- **Spec `S_LABEL32` (0x1105) layout is `offset(u32 SECREL)@4 + segment(u16 SECTION)@8 + flags(u8)@10 + name@11`** — NASM 3.02 `output/codeview.c` writes it in this order and LLVM `SymbolRecordMapping.cpp` consumes it (`LabelSym`: `CodeOffset`, `Segment`, `Flags`, `Name`). Tatum's writer and the ADR-0309 decoder both emit/read this layout since `TC-526` (`BUG-092` `Fixed`); NASM-produced `.debug$S` streams now decode. Source: `TC-525` probe / `TC-526` fix.
- **`S_LABEL32` SECREL/SECTION fields hold 0 in the COFF object and are relocation-filled at link time** (`ADR-0101` measured nreloc=4): `put_addr_field`/`put_u16_field` emit 0 and register SECREL/SECTION relocations, so object-level unit tests must not assert link-time values — discriminate on the layout (e.g. the name position) instead. Source: `TC-526` red-phase diagnosis.
- **Multi-object `-g` probe recipe**: two sources (`_start`/`helper` then `third`), `tatum -f win64 -g` each, `tatum-link -g -e _start a.obj b.obj`; second `.text` chunk is 16-byte aligned (base `0x10`), merged STRTAB holds both source paths in input order (FILECHKMS `NameIndex` order is deterministic, not sorted), second object's line pairs are rebased by `0x10`. `tatum-ar r` can build a COFF archive, but `-g` + `-l` is `LK009`-blocked, so archives cannot exercise the multi-flush path. Source: `TC-525`.
- **`Asm` is not zero-initialized by `asm_init()` (`src/lang_asm_output.c`)**: any new field on the `Asm` struct must be explicitly initialized in `asm_init` or a non-audit run using the field crashes (TC-531 added `Asm.audit` and set it to NULL there; `golden_asm_pipeline` caught it immediately). Source: `TC-531` implementation.
- **`src/lang_cpu_tables.c` is a generated artifact too**: the header comment says generated, and `tools/gen_cpu_tables.py` emits both `.h` and `.c` bodies — hand edits to the `.c` get silently overwritten by the next `python tools/gen_cpu_tables.py` (which hooks/verify run). Put new accessors (`cpu_model_count()`/`cpu_model_at()`, `cpu_feat_name_at()`) in the generator template. Source: `TC-531` build failure (`undefined _cpu_model_count` after regeneration).
- **`tatum_asm` is linked into the `tatum` executable, so `tatum_asm` code cannot call `tatum`-layer diagnostics**: `lang_asm_encode.c` needs the audit collector, so the collector/aggregation/render live in `src/isa_audit.c` (`tatum_asm`) while the CLI driver that emits `CL03x` diagnostics lives in `src/isa_audit_cmd.c` (`tatum`). Keep the split when adding new CLI drivers that the encoder must call into. Source: `TC-531` linker failure (`undefined _isa_audit_*`).
- **Local macOS host pre-existing CTest failures (not regressions)**: `nasm_syntax_matrix`, `nasm_macro_matrix`, `win64_coff_struct`, `obj32_struct` fail because `/usr/local/bin/nasm` is 2.15.05 (COFF writer lacks special symbol types); `unit_python` fails under Release because `python` is 3.9.8 (needs 3.10+). Verify against a clean tree (`git stash`) before calling a failure a regression. Source: `TC-531` full verification.
- **Reaching the macOS host (`silverfox`) from Windows**: the `~/.ssh/config` entry `Host silverfox` pins `HostName 192.168.0.104`, which on the Windows machine is its own Ethernet address (ping 0 ms, port 22 refused); `silverfox.local` resolves via mDNS to the current Mac address (`192.168.0.103` in TC-533, DHCP may change it). The macOS source trees live under `~/src/hexminds/` (`tatum`, `matum`, ...). The existing `~/src/hexminds/tatum` checkout can lag behind `master`, so package the current tree to `/tmp/<dir>` and use a fresh `/tmp` build dir; pyenv (`~/.pyenv/versions/3.10.22`) is initialized only from the login shell profile `~/.bash_profile`, so a non-login `ssh` command sees the system 3.9.8 `python3` even though 3.10 is configured — either run the command through `bash -lc` (loads `~/.bash_profile`) or pass `-DPython3_EXECUTABLE=$HOME/.pyenv/versions/3.10.22/bin/python3` (Homebrew `/usr/local/opt/python@3.10/bin/python3.10` is the same 3.10.22). CMake caches the 3.9.8 path, so re-running configure in the old build dir keeps the wrong interpreter and leaves `unit_python`/docs/generator tests failing. Source: `TC-533` macOS verification.

- **`MOV r/m,Sreg` (`0x8C`) memory vs register destination width is not one rule**: `ADR-0018` §1.4 hardware rows show memory destinations always write 2 bytes (`8C 00`/`66 8C 00`/`48 8C 00`), while register destinations are written at operand size and zero-extended (`8C C0` → 32-bit write, `48 8C C0` → 64-bit write, `66 8C C0` → 16-bit preserve-upper). `ADR-0286` D3 rule 3 wrongly generalized the memory rule to registers and unit tests codified it (`BUG-098`, fixed by `TC-566` / `ADR-0326` D1); treat the convention and its test as suspect together. Source: `TC-566` audit.
- **Segment-load arms in `src/exec.c` must map and raise their own PM/LM exceptions**: in the `done:` tail, a raw `EXEC_ERR_GP` returned while `exec_i_lm_active(cpu)` triggers a second `exec_i_pm_raise_exc(cpu, 13, true, 0u, ...)` whose error code is 0, losing the selector. `0x8E`, `LFS`/`LGS`/`LSS` and `POP FS`/`GS` therefore call `exec_i_pm_err_to_vec(r)` + `exec_i_pm_raise_exc(c, vec, true, sel, snap_ip, &ip, r)` directly (error code = selector). Source: `ADR-0326` D1/D2 / `TC-566`.
- **`setup_pm32_flat` / `setup_lm64_flat` install a non-default IDT at `0x2000`**: `exec_i_pm_raise_exc` then attempts real delivery and fails/returns `EXEC_ERR_TRIPLE_FAULT` if no gate exists. Tests that want the fallback error (`EXEC_ERR_GP`/`NP`/`SS`/`UD` with full rollback) must reset `g_cpu.idtr.base = 0; g_cpu.idtr.limit = 0x03FFu;`; tests that want delivered frames install a gate with `put_idt_gate32`/`put_idt_gate64` and check `EXEC_ERR_FAULT` + `ip` + `last_error_code`. Source: `TC-566` test design.
- **`docs/zh-Hans/technology-selection.md` is a version-synced mirror whose body lags the English source**: any English `docs/technology-selection.md` bump must bump the zh-Hans `version:` too or `check_docs`/`mirror_parity` fail (`mirror version mismatch, not in baseline`). Source: `TC-566` docs gates.
- **Test fixture constant `EXEC_MEM_SIZE` is `0x10000` (64 KiB) in `tests/unit/test_exec.c`**: stack fixtures use `0x5FF8`/`0x6000`, GDT `0x1000`, IDT `0x2000`, TSS `0x5000`, scratch around `0x7000`; memory-range tests set the base register to `EXEC_MEM_SIZE - 2` so a 4-byte read crosses the end. Source: `TC-566` tests.
