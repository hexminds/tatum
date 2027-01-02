---
title: 构建、发布与运维
doc_id: OPS
version: 0.82
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-02
category: quality
source_of_truth: true
---

# 构建、发布与运维

> Tatum 是本地离线工具：没有服务端、没有遥测、没有运行时数据。本文件因此只覆盖**构建、产物、发布、回滚、环境限制**五件事。

## 1. 环境要求与分平台配置

各平台的工具版本与依赖要求分别列在对应小节：Windows 见 §1.1，Linux 见 §1.2，macOS 见 §1.3；跨平台的执行环境差异与对拍依赖处置见 §1.4/§1.5。

**路径约定**：下文 `~` 表示当前用户主目录（Windows 为 `%USERPROFILE%`），`<repo>` 表示仓库根目录。具体用户名、端口、代理地址是开发者本机配置，**不入库**；命令里的 `~` 与 `$USER` 在运行时展开。

### 1.1 Windows

| 项 | 要求 |
| --- | --- |
| 操作系统 | Windows 10+ |
| C 编译器 | MSVC 2019+（验证用 Visual Studio 18 2026） |
| CMake | ≥ 3.21（VS 安装器组件或独立安装包） |
| Build 生成器 | Ninja（单配置预设；`python tools/build.py` 在未加入 PATH 时自动定位 VS 自带副本） |
| Python | 3.10+（python.org 安装或 `py` launcher）；生成器与检查脚本仅标准库 |
| iced-x86 | 仅 `iced_check_8086` 需要，1.22.0（§1.5） |
| NASM | 可选，仅对拍用例；按 3.02 口径判定，缺失时相关用例 SKIP 77（§1.5） |
| Node.js | 可选，`lexer_dfa_diff` 与 `web_demo_smoke` 需要；缺失时相关用例 SKIP 77 |

**配置步骤**

1. **编译器与 CMake**：安装 Visual Studio 2019+（验证用 VS 18 2026）并勾选「Desktop development with C++」；CMake 可用 VS 安装器自带组件，或独立安装包，确认 `cmake --version` ≥ 3.21。
2. **Python**：安装 python.org 的 3.10+，勾选「Add Python to PATH」；也可只用 `py` launcher（`py -3 --version`）。CMake 在**配置时**探测解释器，需要指定时用 `-DPython3_EXECUTABLE=<python.exe 绝对路径>`（见 §1.5）。
3. **NASM**：从 `https://www.nasm.us` 取 3.02 的 win64 zip，解压到 `~\tools\nasm-3.02`，把该目录加进用户 PATH（系统属性 → 环境变量，或 PowerShell）：
   ```powershell
   [Environment]::SetEnvironmentVariable('Path', "$env:Path;$env:USERPROFILE\tools\nasm-3.02", 'User')
   ```
   重开终端后 `nasm -v` 应为 `NASM version 3.02`。`ci` 工作流的 `build-test` 作业按作业安装同一个 3.02 win64 zip（SHA-256 固定）并把它前置到 `PATH`，因此 Windows 单元以 3.02 为对拍基线，而不是 runner 镜像自带的 NASM（版本过旧，且无法把输出目标文件写进目录名含非 ASCII 字符的临时目录）。
4. **iced-x86**：Windows 无 PEP 668 限制，用户级安装即可：
   ```powershell
   py -3 -m pip install --user iced-x86==1.22.0
   py -3 -c "import iced_x86; print(iced_x86.__file__)"
   ```
   PATH 里有 `python` 时也可用 `python -m pip`，但必须与 CMake 探测到的解释器是同一个（见 §1.5）。
5. **Node.js（可选）**：装 LTS 并确认 `node --version`；缺失时 `lexer_dfa_diff` SKIP 77。

> PowerShell 与 Git Bash 的 PATH 不一定一致。若 ctest 里对拍用例 SKIP，先在**同一个终端**执行 `nasm -v` 与 `py -3 -c "import iced_x86"`，确认工具对 ctest 可见。

> **Windows 上的验证 shell**：`tools/build.py`、`tools/verify.py`、`ctest` 与各套件运行器一律从 **PowerShell** 启动，不要放在 Git Bash（MSYS2）父会话里跑。Git Bash 父会话下 git-for-windows 的 `sh.exe` 在 msys 共享内存初始化阶段失败——`sh.exe: *** fatal error - NtCreateDirectoryObject(\BaseNamedObjects\msys-...): 0xC0000022`，随后 `fatal: Could not read from remote repository`——凡是内部调用 `git` 的用例全部失败（`git` 套件掉到 1/8）；同一条命令从 PowerShell 启动则通过。这是会话环境坑（嵌套 MSYS2 命名对象命名空间冲突），不是代码缺陷：见到 `0xC0000022` / `NtCreateDirectoryObject` 签名先换 PowerShell 重跑，再谈代码诊断；验证记录要写明启动 shell。跨仓出处：matum `docs/process/build-environment-requirements.md` §3。

### 1.2 Linux

| 项 | 要求 |
| --- | --- |
| 操作系统 | Linux（验证用 Ubuntu 26.04.1） |
| C 编译器 | GCC 9+（验证用 GCC 15.2.0）或 Clang 10+ |
| CMake | ≥ 3.21（发行版包管理器） |
| Python | 3.10+（验证用 3.14.4）；生成器与检查脚本仅标准库，CTest 解释器由 CMakeCache 锁定（§1.5） |
| iced-x86 | 仅 `iced_check_8086` 需要，1.22.0；PEP 668 环境需放行（§1.5） |
| NASM | 可选，仅对拍用例；按 3.02 口径判定，缺失时相关用例 SKIP 77（§1.5） |
| Node.js | 可选，`lexer_dfa_diff` 与 `web_demo_smoke` 需要；缺失时相关用例 SKIP 77 |

**配置步骤**

1. **编译器与 CMake**：GCC 9+（验证用 GCC 15.2.0）或 Clang 10+，CMake ≥ 3.21，均走发行版包管理器。GCC 14+ 把 `-Wimplicit-function-declaration` 等升级为 error，本项目已适配（见 §3 的严格 C11 条目）。
2. **Python**：用系统 3.10+（验证用 3.14.4）。脚本仅用标准库，唯一例外是 `iced_check_8086` 需要 iced-x86（§1.5）。CTest 的解释器由 CMakeCache 的 `Python3_EXECUTABLE` 绝对路径锁定，**与调用 `ctest` 时 shell 的 `python3` 版本无关**；换解释器用 `cmake -S . -B <tree> -DPython3_EXECUTABLE=$(command -v python3)` 重配并重建。
3. **NASM**：优先用发行版包；若版本不是 3.02 而对拍标签不符，从 `https://www.nasm.us` 取 3.02 二进制或源码构建，放到 `~/tools/nasm-3.02/bin`，并在 `~/.bashrc` 末尾加：
   ```sh
   export PATH="$HOME/tools/nasm-3.02/bin:$PATH"
   ```
   `nasm_unimplemented_gen` 还要 NASM 源码的 `x86/insns.dat`，默认位置 `~/github/netwide-assembler/nasm/x86/insns.dat`；换位置时用 `--nasm-insns` 指定，缺失时该用例 SKIP 77。
4. **iced-x86**：Ubuntu 26.04 起 pip 受 PEP 668 保护，`--user` 也会被拒，需显式放行（只写 `~/.local/lib/python3.14/site-packages`，不动系统目录）：
   ```sh
   python3 -m pip install --user --break-system-packages iced-x86==1.22.0
   python3 -c "import iced_x86; print(iced_x86.__file__)"
   ```
   无 PEP 668 的发行版去掉 `--break-system-packages` 即可。
5. **Node.js（可选）**：发行版包或 nvm 安装；缺失时 `lexer_dfa_diff` SKIP 77。

### 1.3 macOS

| 项 | 要求 |
| --- | --- |
| 操作系统 | macOS |
| C 编译器 | Clang 10+（Xcode Command Line Tools） |
| CMake | ≥ 3.21（Homebrew 或官网包） |
| Python | 3.10+（Homebrew 或 python.org）；生成器与检查脚本仅标准库 |
| iced-x86 | 仅 `iced_check_8086` 需要，1.22.0；Homebrew Python 受 PEP 668 保护（§1.5） |
| NASM | 可选，仅对拍用例；按 3.02 口径判定，缺失时相关用例 SKIP 77（§1.5） |
| Node.js | 可选，`lexer_dfa_diff` 与 `web_demo_smoke` 需要；缺失时相关用例 SKIP 77 |

**配置步骤**

1. **编译器与 CMake**：安装 Xcode Command Line Tools（`xcode-select--install`）提供 Clang；CMake 用 Homebrew（`brew install cmake`）或官网包。
2. **Python**：Homebrew 或 python.org 的 3.10+。Homebrew Python 同样受 PEP 668 保护，iced-x86 安装按 §1.5 的 `--break-system-packages` 或 venv 方案。
3. **NASM**：`brew install nasm`；若版本不是 3.02 而对拍标签不符，从 `https://www.nasm.us` 取 3.02 源码构建到 `~/tools/nasm-3.02/bin`，并在 `~/.zshrc` 加 `export PATH="$HOME/tools/nasm-3.02/bin:$PATH"`。
4. **Node.js（可选）**：`brew install node`；缺失时 `lexer_dfa_diff` SKIP 77。

### 1.4 非交互 shell 与 AI 工具的 PATH 差异（三平台通用）

`nasm`/`node` 靠 PATH 发现，`python3` 则由 PATH 顺序决定版本。非交互 shell **不读** `~/.bashrc`（其首部 `case $- in *i*) ;; *) return;; esac` 守卫早退），登录终端里由它设置的 PATH 增量不生效；AI 工具进程还会在 PATH 前部注入自有 Node/Python/shim，遮蔽系统版本。因此「终端里能跑、AI 工具里 command not found」不是项目缺陷。处置三选一，按场景取：

1. **复现登录终端环境**（Linux/macOS，需在 PATH 里放系统目录）：
   ```sh
   env -i HOME=~ USER="$(id -un)" LOGNAME="$(id -un)" SHELL=/bin/bash TERM=xterm \
     PATH='/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/games:/usr/local/games:/snap/bin' \
     bash -ic 'cd <repo> && <cmd>'
   ```
   `env -i` 去掉注入，`bash -ic` 的 `-i` 越过 `.bashrc` 守卫。Windows 在 PowerShell 里直接设 `$env:Path`，或用 `py -3` / 完整路径调用。
2. **显式给 PATH**：脚本里 `export PATH="$HOME/tools/nasm-3.02/bin:$PATH"` 后再调用 ctest；不要指望 `source ~/.bashrc`（交互守卫会早退）。
3. **对齐 shim**：测试前 `unset PYTHONPATH`（`python tools/build.py` 已固化）；具体注入变量见 §3 的 safe-delete 条目。

### 1.5 对拍依赖的统一解决

下表把「找不到 / 版本不对 / SKIP」三类问题一次说清。CTest 对缺失依赖按 SKIP 77 处理：**SKIP 既不算通过也不算失败**，不能据此声称「全量通过与 Windows 同口径」（AGENTS.md §2.2）。

| 问题 | 根因 | 统一解决 |
| --- | --- | --- |
| `nasm` command not found，对拍用例 SKIP | PATH 未含 NASM 目录；或非交互 shell 不读 `~/.bashrc`、宿主注入 PATH 遮蔽 | 按 §1.1/§1.2/§1.3 安装并把目录加进 PATH；按 §1.4 对齐执行环境；验证 `nasm -v` |
| `python3 --version` 与登录终端不同，或被注入 shim 拦截 | PATH 顺序不同；CTest 解释器另由 CMakeCache 锁定 | 用 `cmake -S . -B <tree> -DPython3_EXECUTABLE=<python路径>` 重配并重建；测试前 `unset PYTHONPATH` |
| `iced_check_8086` SKIP：`No module named iced_x86` | 包没装，或装到了 CTest 锁定的解释器之外的解释器 | Windows：`py -3 -m pip install --user iced-x86==1.22.0`；Linux/macOS：加 `--break-system-packages` 或用 venv；再用**该解释器** `python -c "import iced_x86"` 验证 |
| `nasm_unimplemented_gen` SKIP | 缺 NASM 源码 `x86/insns.dat` | 放到 `~/github/netwide-assembler/nasm/x86/insns.dat`，或运行脚本时加 `--nasm-insns <路径>` |
| AI 工具里失败/SKIP，登录终端手工全绿 | 执行环境差异（PATH / 解释器 / 注入 shim），非项目缺陷 | 先在普通终端复跑同一命令；全绿则按 §1.4 对齐环境，**不要为「让 AI 环境通过」改判据、放宽 Golden 或删用例**（AGENTS.md §8） |

## 2. 构建

首次配置（在仓库根目录）：

```sh
cmake --preset debug     # Debug   → build/debug/   (Ninja 单配置)
cmake --preset release   # Release → build/release/ (Ninja 单配置)
```

**Git 提交钩子（Windows / Linux / macOS）**：首次执行 `cmake` 配置时，在存在 `.git`（兼容普通克隆与 `git worktree`）、未设置 `CI` 环境变量且本地 `core.hooksPath` 尚未配置的情况下，会自动设置 `core.hooksPath = .githooks`；已有自定义配置会被保留，可用 `-DTATUM_INSTALL_GIT_HOOKS=OFF` 关闭。若仅修改文档而不运行 CMake，可在克隆时执行 `git clone -c core.hooksPath=.githooks <url>`，或在仓库根目录运行 `python tools/setup_hooks.py`（支持 `--check` 校验与 `--force` 覆盖）。

**全平台单配置预设**：跨仓标准（与 `matum` 的 `CMakePresets.json` 对齐）统一使用 **Ninja** 单配置生成器，每种配置各自独立目录——`debug` → `build/debug/`、`release` → `build/release/`（均已登记 `.gitignore`）。配置用 `cmake --preset <name>`，构建用 `cmake --build --preset <name>`，跑测试用 `ctest --test-dir build/<name>`——`-C <Config>` / `--config <Config>` 是多配置生成器的概念，在 Ninja 下**无效**。两配置都已在 Ubuntu 26.04.1 / GCC 15.2.0 上实测全绿（TC-292，2026-12-05）。`CMakePresets.json` 使用预设 schema 版本 3（ADR-0275），要求 CMake 3.21 及以上；较新的 CMake 版本继续兼容该 schema。

构建目录为 `build/debug/` 与 `build/release/`（`.gitignore` 已忽略），一种配置一棵树——Ninja 为单配置生成器，Debug 与 Release 不再共用同一棵多配置树。产物扁平落在 `build/<config>/bin/`（输出目录为 `${CMAKE_BINARY_DIR}/bin`，无配置子目录）。**例外是三棵验证树**：`build-asan/`（ASan，ADR-0055）、`build-clang/` 与 `build-ubsan/`（clang-cl 基线与 UBSan，ADR-0067）——插桩或换编译器都会改变代码生成，不能与常规构建树共用缓存，见下面的专项段落。2026-11-20 之前曾按配置分树（`temp/build-v2`、`temp/build-rel`），那两棵只作历史留档、不再更新；跑测试时以 `build/debug`/`build/release` 为准（`tests/unit_tests.py` 的自动查找会枚举这些树，并最终取「最近链接」的那个二进制）。

日常构建与测试（推荐入口，并行度与环境清理已固化，见 TC-052）：

```sh
python tools/build.py                    # Debug 全量
python tools/build.py -c release         # Release 全量
python tools/build.py -t test_lang_asm   # 开发期定向构建（收口才全量）
python tools/build.py --docs-only        # 跑全部 8 道文档/镜像/索引/预算/架构门禁（不调 CMake）
python tools/build.py -c both --test     # 两配置构建 + 各自全量 ctest
```

`python tools/build.py -j <n>` 只设置 `cmake --build` 的并行度（默认 6）；ctest 从 2026-12-02 起默认带 `-j 16`，可用 `CTEST_PARALLEL_LEVEL=<n>` 覆盖。实测 Debug/Release 各 284/284、墙钟约 34 秒，0 失败。

`--docs-only` 这一档按顺序跑 **8** 道门禁：`check_docs`、`mirror_parity`、`gen_test_docs --check`、`doc_version --check`、`gen_ai_index --check`、`check_arch_docs`、`check_context_budget`、`check_context_budget --boot`。其中 `check_arch_docs` 负责让 `src/CMakeLists.txt` 与 `docs/high-level-design.md` 跟上 `src/**/*.c` 编译单元与可执行目标的变化（TC-456）。

CTest 里最慢的用例 `unit_python`（505 条黑盒用例）默认按分片并行跑：`TATUM_UNIT_PYTHON_JOBS` 缓存变量（默认 4，设为 1 回到串行）会作为 `--jobs N` 传给运行器。手工运行同理：`python tests/unit_tests.py --jobs 4 --tatum build/debug/bin/tatum.exe`。分片按用例序号切分、每片一个独立进程，因此用例集合与结论都与串行一致。

等价的手工命令（脚本内部执行的就是这些）：

```sh
cmake --build --preset debug
ctest --test-dir build/debug -j 16 --output-on-failure < /dev/null

cmake --build --preset release
ctest --test-dir build/release -j 16 --output-on-failure < /dev/null
```

产物：`build/<debug|release>/bin/tatum`（Windows 为 `tatum.exe`）、`tatum-dbg`（Windows 为 `tatum-dbg.exe`）与 `tatum-link`（Windows 为 `tatum-link.exe`，ADR-0219 / ADR-0220 / ADR-0221 / ADR-0222 / ADR-0223；按输入格式与位宽输出 PE32+/PE32、Linux ELF64/ELF32 ET_EXEC、macOS Mach-O 64/32 MH_EXECUTE 或 16 位 DOS MZ EXE/`.COM`，Linux/macOS 产物在非 Windows 宿主写出后带执行位）。两者都是单文件、静态链接、只依赖 C 运行库；`tatum-dbg` 是交互式前端（ADR-0052），可以按目标单独构建：

```sh
python tools/build.py -t tatum-dbg
```

构建规则（不可协商，原 `AGENTS.md` §7）：

1. 使用项目既定的构建系统与既有配置，不得擅自修改编译器选项、警告级别或降低语言标准。
2. Debug 与 Release 必须都能构建并跑通全套测试；Release 有独立的 `NDEBUG` 路径，Debug 全绿不代表 Release 全绿（`process/definition-of-done.md` §5）。
3. 新增源文件必须同步更新 `CMakeLists.txt` 与 `tests/test-cases.cmake`（涉及 CTest 用例时），否则等于没实现。
4. 修改公共头文件或模块接口后，必须确认所有依赖模块能编译。
5. 构建不得依赖开发者机器上的非必要环境配置；本机特有的代理、`PYTHONPATH`、CMake 安装位置与后台跑测试的 stdin 干扰见 §3。

**调试构建目录**：若 `build/` 的缓存来自其它路径（例如仓库搬过家），CMake 会报生成器或源码路径不符。正确做法是删掉 `build/CMakeCache.txt` 与 `build/CMakeFiles/` 后重新配置，不要手工改缓存里的路径。

**性能基线测量**：性能结论只按 `tools/bench/bench_assemble.py` 的端到端口径判定——Release 二进制、合成源、预热 1 次后取 min/med。脚本**不进 CTest**：计时断言在共享机器上必然抖动。口径与历史数值见 [`adr/0029-perf-reg-lookup.md`](./adr/0029-perf-reg-lookup.md) §4。

```sh
python tools/bench/bench_assemble.py --exe build/release/bin/tatum \
    --lines 200000 --profile int --reps 7
```

**压力基线（内存）**：T-02 的口径只按 `tools/bench/bench_memory.py` 判定——同一个 Release 二进制、同一份 `bench_assemble` 合成语料，峰值取内核维护的 `PeakWorkingSetSize`（`Popen` 后立刻 `OpenProcess`，`wait()` 再读，不轮询）。同样**不进 CTest**：峰值随 OS 版本、页大小与 CRT 变化，断言必然抖。数字写在 [`security-privacy.md`](./security-privacy.md) §2.1。

```sh
python tools/bench/bench_memory.py --exe build/release/bin/tatum --reps 3
```

两个使用约束：

1. **只在 Windows 上跑**。POSIX 下脚本明确拒绝并提示改用 `/usr/bin/time -v` 的 "Maximum resident set size"——它刻意不提供 `resource.RUSAGE_CHILDREN` 的替代路径，那个值是所有子进程的历史最大值，不是单次峰值，会给出**错**数。
2. **只在 Release 上取**。Debug 的断言与不优化会把基线整体抬高，ADR-0037/0038 的历史数字也都是 Release 口径。

**反汇编吞吐**：`tools/bench/bench_disasm.py`（同样**不入 CTest**）把 `--disasm` 的吞吐按四类输入分开量——自己汇编出来的真实字节、重复的已知指令、均匀随机字节、前缀密集字节。口径是**输入 MB / 秒**加**每条指令**两个视角：只看 MB/s 会被「平均指令长度」骗，随机字节里 86.6% 其实能解成合法指令（`design-disassembler.md` §8.3）。

```sh
python tools/bench/bench_disasm.py --exe build/release/bin/tatum --reps 5
```

反汇编**没有性能 NFR**，这张表是基线不是验收线；要优化先立需求。

**内存安全验证（ASan）**：可选的第二棵构建树 `build-asan/`（`.gitignore` 已忽略）。它用 `-DTATUM_SANITIZE=address` 打开 MSVC 的 AddressSanitizer，与常规 `build/debug/`、`build/release/` **不能共用**——插桩改变每个编译单元的代码生成。

```sh
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DTATUM_SANITIZE=address
cmake --build build-asan --target tatum
python tests/fuzz/fuzz_smoke.py --tatum build-asan/bin/tatum.exe \
    --iterations 3000
```

长跑摘要必须看两档计数（`assemble=` / `disasm=`，ADR-0055 D8）：两边都为 0 说明出口没切过去，那次「零发现」不能算数。要单独验一条出口，用 `--disasm-share 1.0`（只反汇编）或 `0`（只汇编）。

**覆盖率引导 fuzz（libFuzzer）**：第四棵可选树，用 `-DTATUM_FUZZ=ON` 打开进程内 harness（ADR-0105 / TC-145）。它必须用 clang-cl + Ninja：CMake 对 MSVC 风格工具链默认走 `vs_link_exe`，那条路上 `-fsanitize=fuzzer` 到不了 clang 驱动（ADR-0105 §7.3）。**默认树与 CI 完全不受影响**——选项默认 `OFF`，该树里也只产 `fuzz_tatum` 一个目标（§7.4）。

```sh
cmake -S . -B temp/fuzz -G Ninja \
    -DCMAKE_C_COMPILER=<llvm>/bin/clang-cl.exe \
    -DCMAKE_MAKE_PROGRAM=<vs>/Ninja/ninja.exe \
    -DCMAKE_BUILD_TYPE=Release -DTATUM_FUZZ=ON
cmake --build temp/fuzz --target fuzz_tatum
ctest --test-dir temp/fuzz                   # 只有 fuzz_short（2 万轮，约 40 s）
```

长跑用手动命令（`-max_total_time` 单位是秒）：

```sh
temp/fuzz/tests/fuzz_tatum.exe -max_total_time=86400 -max_len=65536 \
    -dict=tests/fuzz/tatum.dict temp/fuzz/tests/fuzz/corpus
```

**它不是 ASan 树**（ADR-0105 §7.2：本机 LLVM 只有动态 ASan，与自带静态 CRT 的 libFuzzer 运行时混链会在 libFuzzer 内部假崩）。所以长出来的语料要拿回 ASan 树回放一遍：

```sh
for f in temp/fuzz/tests/fuzz/corpus/*; do
    build-asan/bin/tatum.exe --lang "$f" -o /dev/null 2>&1 | head -3
done
```

崩溃产物是构建目录下的 `crash-*`：先 `-minimize_crash=1` 最小化，再另开 BUG 卡定性——**不在 fuzz 用例里修**（ADR-0105 D8）。

**clang-cl 验证基线（含 UBSan）**：另有两棵可选树，`build-clang/`（原样跑同一套测试）与 `build-ubsan/`（加 `-DTATUM_SANITIZE=undefined`）。两者都是 ADR-0067 / TC-099 的产物，**只作验证**，发布口径仍是 MSVC 的 `build/`。

工具链：VS 只带 `clang-format`/`clang-tidy`，**没有编译器**，需另装 LLVM。本机登记在 `~/tools/llvm`（仓库外，不进工作树）：

| 项 | 值 |
| --- | --- |
| 包 | `clang+llvm-23.1.6-x86_64-pc-windows-msvc.tar.xz` |
| 字节数 | 901 284 676 |
| sha256 | `16af05919cf36958dfb4ddaa4fc4d9d4ff577f5daeb76bc112ea49cd8ced82b2`（与 GitHub 资产 `digest` 一致） |
| 下载 | 清华 TUNA 镜像 11.4 MB/s；GitHub 直连约 0.37 MB/s（镜像只是传输手段，校验和以官方为准） |

```sh
# Ninja 生成器下必须让 rc.exe 可见，否则配置卡在 try_compile 的 RC 步骤
export PATH="/c/Program Files (x86)/Windows Kits/10/bin/<ver>/x64:/c/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/<ver>/bin/Hostx64/x64:$PATH"

cmake -S . -B build-clang -G Ninja -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe
cmake --build build-clang && ctest --test-dir build-clang -j 4

cmake -S . -B build-ubsan -G Ninja -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe \
      -DTATUM_SANITIZE=undefined
cmake --build build-ubsan && ctest --test-dir build-ubsan -j 4
```

UBSan 是**陷阱模式**（`-fsanitize-trap=undefined`）：官方包的 `clang_rt.ubsan_standalone` 在 Windows 上链不上（按 `/MD` 构建、依赖 MSVC 私有的 `__coe_win` 且符号不随包发布），所以不链运行时，UB 命中即 `ud1` 非法指令、进程以 `0xC000001D` 终止。代价是**没有诊断文字**；陷阱进程直接终止，拿不到可反查的故障地址，需要源码行时改用下面的 report 模式。插桩是否生效可以数 `ud1`：插桩树有几百个、常规树为 0（`llvm-objdump -d … | grep -c ud1`）。

**UBSan 源码行定位（report 模式）**：第五棵可选树，用 `-DTATUM_SANITIZE=undefined-report`（ADR-0107 / TC-148）。同样只用 clang-cl + Ninja，编译期保留 `-fsanitize=undefined` 但不加 trap，链接期排除官方 `clang_rt.ubsan_standalone`，由 `tests/ubsan/ubsan_report.c` 自己实现 `__ubsan_handle_*`：

```sh
cmake -S . -B build-ubsan-report -G Ninja \
    -DCMAKE_C_COMPILER=~/tools/llvm/c/bin/clang-cl.exe \
    -DTATUM_SANITIZE=undefined-report
cmake --build build-ubsan-report --target ubsan_probe
./build-ubsan-report/ubsan_probe.exe
# stderr: runtime error: signed integer overflow at .../tests/ubsan/probe.c:12:11
```

`runtime error` 前缀与 UBSan 标准一致，`fuzz_smoke.py` 的判据无需改动即可识别；`abort()` 的退出码 `0xC0000409` 仍不属于契约集合 `{0,1,2}`。两棵树（`undefined` 与 `undefined-report`）用同一组插桩，只换命中时的行为，可并行保留：前者守「零运行时」，后者用于定位。handler 清单与实测数字见 ADR-0107 §8.1。

**Windows + clang-cl 注意**（TC-149 / ADR-0107 §8.2）：随 MSVC 工具链升级，本机 `clang_rt.ubsan_standalone` 引用了未随包发布的私有符号；fuzz 分支现在会自动编译 `tests/fuzz/win_sanitizer_shims.c`、链 `dbghelp` / `ntdll`，并以 `/FORCE:MULTIPLE` 让桩覆盖库里误报释放失败的两个函数。链接期出现两条 `duplicate symbol` 警告是预期行为，不是错误。桩只在 `TATUM_FUZZ=ON` 下生效，不进产品产物；Linux / macOS 的 fuzz 树未在本机验证。

三个坑（ADR-0055 §1 实测，2026-11-21）：

1. ASan 运行时是**动态 DLL**（`clang_rt.asan{,_dbg}_dynamic-x86_64.dll`），位于 `VC/Tools/MSVC/<ver>/bin/Hostx64/x64`。缺了它进程以 **127 且无任何输出**退出——看着像「找不到 Tatum」，其实是找不到运行库。CTest 用例 `fuzz_smoke` 已由 CMake 自动注入该目录，手工跑才需要自己加 `PATH`。
2. ASan 与发布构建的**静态 CRT（`/MT`）可以共存**，不必改 `CMAKE_MSVC_RUNTIME_LIBRARY`。这是本机实测结论，推翻了「MSVC ASan 必须 `/MD`」的常见说法；换工具链须重跑该实测（ADR-0055 §6）。
3. `tools/bench/bench_assemble.py` 的计时**不得**在 ASan 树上取：插桩会让端到端慢 2–5 倍，那是验证成本，不是性能回归。

**Python 输出编码**（`PYTHONIOENCODING=utf-8`）：本仓的 Python 工具会打印中文消息，若 stdout 的编码无法表示这些字符，脚本会以 `UnicodeEncodeError: 'charmap' codec` 中止。Windows 上由控制台代码页决定（cp1252 代码页无法编码中文）；GitHub Actions 的 Windows runner 用的是 cp1252，这就是 `.github/workflows/ci.yml` 在工作流级设 `PYTHONIOENCODING: utf-8` 的原因。本地已由 `tools/env_config.py:sanitized_env()` 强制同一变量（`docs/process/environment-reproducibility.md` §1）；从代码页为西文的老 `cmd.exe` 手工跑工具时需自行设置。

**sanitizer 树动态链接**（`TATUM_STATIC_LINK=OFF`）：独立二进制（`tatum`、`tatum-dbg`、`tatum-link`、`tatum-ar`、`tatum-nm`）在非 MSVC、非 Apple 平台带 `-static` 链接。ASan/UBSan 需要动态加载器，静态链接的 sanitizer 运行时会在链接期报 `undefined reference to _DYNAMIC`——这正是 `sanitizers` CI 作业此前建不起来的原因。`TATUM_STATIC_LINK`（默认 `ON`）为这类树关掉静态链接；`.github/workflows/sanitizers.yml` 传 `OFF`。

**TinyCC 构建动态链接**（`TATUM_STATIC_LINK=OFF`）：在 Linux x86-64 上使用 TinyCC（`tcc 0.9.28rc`，`matum` `ADR-0070` / `TC-0289` 实测）构建 `tatum` 与 `tatum-link` 时需传 `-DTATUM_STATIC_LINK=OFF`。若保持默认 `ON`（`-static`），在 glibc 上会因 `tcc` 不附带静态 `libgcc` / `libgcc_eh` 而报 `unresolved reference to '_Unwind_Resume'` 等链接错误；传 `OFF` 时 `tatum` 与 `tatum-link` 109/109 全部编译并链接通过（其中两条 C11 告警已于 `TC-503` 修复：`src/link/link_ehframe.c` 补 `<stdlib.h>`，`src/lang_obj_macho.c` 补 `(const char *)body[i]`）。

## 3. 本机环境限制（实测）

以下问题不是项目缺陷，但会让验证结果失真。除**代理一条**（机器而异，只给排查方法与原理，具体端口/协议不得写进仓库——那是开发者本机配置）外，其余条目照抄「处理」列即可。

**Linux / GCC 严格 C11 构建**（TC-292 / BUG-052，2026-12-05 在 Ubuntu 26.04.1 + GCC 15.2.0 实测）：GCC 14+ 把 `-Wimplicit-function-declaration` 与 `-Wincompatible-pointer-types` 升级为 error，暴露 7 处被 MSVC 宽容遮蔽的缺陷，已全部修复：feature test macro 用 `_XOPEN_SOURCE=700`（推导出 `fileno` 与 `realpath` 声明）、`src_init_lines()` 两处调用加 `const char *const *` 显式转换、`tatum_core` 在非 MSVC 平台链 `m`、`test_lang_asm.c` 补 `<unistd.h>`、两处 `??)` 写成 `\?\?)` 避免 C trigraph（GCC 严格 C11 把 `??)` 替换为 `]`，MSVC 不实现 trigraph）。Windows 侧零变化。这 7 处都属于「同一份源码跨平台」问题，不是语言行为变更。

| 现象 | 根因 | 处理 |
| --- | --- | --- |
| `No CMAKE_C_COMPILER could be found`，但 `cl.exe` 存在 | 宿主同时注入 `HTTPS_PROXY` 与 `https_proxy`，MSBuild 往大小写不敏感的字典插两次，抛 `MSB6001`，cl 一次都没启动 | 构建前 `unset https_proxy http_proxy` |
| `unit_python` 报 `SystemExit: 1`，或输出里出现 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED] {"count":50,"threshold":50,...}` | 注入的 `PYTHONPATH` 指向 safe-delete shim，拦下测试删临时文件；**闸门按「本轮累计删除数」计**，一轮全量要删 150–200 个，所以前 50 个能过、第 51 个开始报错——看起来像「random 失败」其实是环境 | 跑 Python 测试前 `unset PYTHONPATH`（`python tools/build.py` 已固化）；**别用「把临时文件放进一个目录再删」绕过**，闸会递归数目录内文件 |
| stderr 出现 `[safe-delete][SAFE_DELETE_BULK_CONFIRM_REQUIRED] {"count":50,"threshold":50,"scope":"turn"}`，进程随即 `SystemExit(1)` | 除路径拦截外，shim 还有一道**批量删除闸**（`safe-delete-bulk-guard.cjs`）：默认阈值 50，按「本回合被删路径下**整棵树**的文件数」累计，交互会话里是弹窗确认，无人应答即 fail-closed。触发条件是 `CODEBUDDY_SAFE_DELETE_BULK_STATE_DIR` 与 `CODEBUDDY_TOOL_CALL_ID` 存在——即命令由 Agent 工具调用派生；**普通终端不注入这两个变量，闸根本不存在** | 跑 Python 测试前 `unset PYTHONPATH`（`python tools/build.py` 已固化）。一次全量 `unit_python` 要删约 150~200 个临时产物（83 正常 + 69 错误 golden 用例各一个），必然越过 50，所以**别无他法**：要干净的全量结果就在普通终端或 CI 跑 `ctest`。**「把临时产物塞进一个目录再删目录」绕不过**：guard 的 `countTarget()` 会 `opendir` 递归数目录内的文件，删 200 个文件与删一个装着 200 个文件的目录是同一个计数，反而多出目录本身的遍历开销 |
| 测试残留 `tests/golden/_temp_*.tmp` | 上一条被拦截的清理留下的 | 手动删除；确认 `git status` 干净 |
| `cmake` / `ctest` 报 command not found | 未装独立 CMake，只在 VS 安装目录里有一份 | 用完整路径调用：`"<VS>/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/{cmake,ctest}.exe"`；注意单元测试的**构建目标名与 ctest 名相同**（如 `test_lang_asm`），不是 `unit_lang_asm` |
| 改一行数据表也要构建近一小时，看着像卡死：`lang_asm.c` 单次编译约 3 分钟，每个单测可执行文件重链接 1–3 分钟 | 生成表只被 `lang_asm.c` 包含，但 16 个单测可执行文件与 `tatum` 都链 `tatum_core`，全部要重链接；MSBuild **默认串行**链接各项目。**主因是串行化，不是杀软**：16 个目标 × 每条约 3 分钟 ≈ 48 分钟，加编译 3 分钟 ≈ 51 分钟，与实测 54 分 51 秒吻合；6 路并行的上界 `ceil(16/6) × 3 + 3` ≈ 12 分钟，与实测 12 分 29 秒吻合 | 用 `python tools/build.py`（并行度与 `unset` 清理已固化，TC-052）：`-t test_lang_asm` 开发期定向、无参数全量、`-c release`/`-c both`、`--test` 顺带跑 ctest（默认 `-j 16`，`CTEST_PARALLEL_LEVEL` 可覆盖）。手工等价做法仍是 ① `export CMAKE_BUILD_PARALLEL_LEVEL=6`（CMake 转成 MSBuild 的并行度）；② 开发期 `--target test_lang_asm`（或 `--target tatum`），收口才全量 + `ctest`。判断"是不是真卡死"看产物时间戳：`find build -name '*.exe' -newermt '-3 minutes'` 有新增就是在推进 |
| 想确认 Defender 排除有没有生效，`Get-MpPreference \| Select ExclusionPath` 只回 `N/A: Must be an administrator to view exclusions`（注册表 `HKLM\SOFTWARE\Microsoft\Windows Defender\Exclusions\Paths` 同样拒绝访问） | 排除列表的读取需要管理员权限，与是否配置无关 | 非管理员会话无法核实，**也不要据此推断"排除没生效"**。构建耗时能否改善只看并行度与定向目标：上一条的耗时分解已说明 4.4 倍几乎全部来自并行化，杀软扫描是每条链接内的常量开销。要核对排除需另开管理员终端 |
| `MSB6003`（`link.write.1.tlog` 访问被拒绝）、`C1090 PDB API 调用失败 错误代码 5`、`LNK1209 程序数据库与上一个链接不同` | 杀软/索引器瞬时锁住刚写的 PDB 与 tlog；构建被中断后残留的半写状态 | 三者都**重跑同一目标**即可；`LNK1209` 要先删该目标的 `.pdb` 与 `<proj>.dir/*/*.tlog` 再单目标重建——**不要删整棵构建树**（重编 3 分钟的 TU 不值得） |
| 后台跑 `ctest` 整个挂住，某 `tatum` 进程 CPU 0、十几分钟无输出 | `tests/unit_tests.py` 会执行 `tatum --no-config -` 读 stdin，后台管道不回 EOF | 后台/非交互跑必须重定向：`ctest ... < /dev/null` |
| 退出 `tatum-dbg` 之后 shell 里**敲字不回显**、换行也不正常 | 交互式前端在终端里会关掉行规程（`ICANON`/`ECHO`，Windows 是 `ENABLE_LINE_INPUT`/`ENABLE_ECHO_INPUT`）来自己做行编辑与实时高亮（ADR-0104）。正常退出、`Ctrl-D`、读错误三条路径都会还原终端并 `atexit` 兜底，所以这条只应出现在进程被强杀（任务管理器、崩溃、断开的 SSH）时 | POSIX 敲 `stty sane`，Windows 敲 `reset`（或关掉这个终端窗口重开）。判断是不是它：`stty -a` 里 `icanon`/`echo` 前有 `-`。**不要**因此把交互式前端退回行模式——那是 `--color=never` 之外的第二个判据，ADR-0104 D1 已否决 |
| 终端里 `tatum` / `tatum-dbg` 的输出**没有颜色**（或重定向后日志里出现 `ESC` 转义） | 颜色默认 `auto`：按 stdout/stderr **分别**判定——不是终端、`NO_COLOR` 非空、`TERM=dumb`、Windows 控制台未启用 VT 都会关闭；反过来 `--color=always` 与 `CLICOLOR_FORCE` 会让管道里也带 SGR | 先 `--color=always` 确认配色本身生效；再查 `NO_COLOR` / `CLICOLOR_FORCE` / `TERM` 三个环境变量。Windows 上若看到 `warning[CL024]`（`tatum`）或 `warning[DB010]`（`tatum-dbg`），说明控制台拒绝 `ENABLE_VIRTUAL_TERMINAL_PROCESSING`（老 conhost），只能换终端或保持单色。主题文件写错是 `error[CL013]` / `error[DB009]`（带 `文件:行号`），不是这一条 |
| 终端里手输的中文或含中文的输出（清单注解 `; 占 N 字节`、`tatum-dbg` 的源码回显）显示成乱码，`中` 变成 `涓` 一类 | 程序内部一律 UTF-8 字节；中文 Windows 的控制台代码页默认 **936（GBK）**，同一串字节按 GBK 解释就成了乱码。输入侧现在有两路：VT 字节路径按控制台的**输入**代码页交付字节（同一次启动切换把它定在 65001，所以到手就是 UTF-8），native 键事件路径读 `ReadConsoleInputW` 的 UTF-16 码元、与代码页无关——乱码只出在**回显的解码**这一步 | `tatum` / `tatum-dbg` 启动时把控制台的输出（以及输入，若 `stdin` 是控制台）代码页切到 65001，退出时 `atexit` 恢复（TC-147）。仍乱码时按序排查：① `chcp` 看当前是不是 936；② 进程是否被强杀（强杀不会恢复，重开终端即可）；③ 只看重定向出来的文件时用 UTF-8 打开，别用 GBK 编辑器——那些字节本来就是 UTF-8 |
| 往 `tatum-dbg` 里粘贴多行汇编，被**逐行提交**、前几行已经执行 | 括号粘贴标记（`ESC[200~`）只从 VT 输入字节流到达应用（ADR-0108）。Windows 上 `ENABLE_VIRTUAL_TERMINAL_INPUT` 设置失败的终端会退回 `ReadConsoleInputW` 键事件路径，标记根本不到达，换行就是普通 `VK_RETURN`（BUG-028） | 先用 Windows Terminal 等支持 VT 输入的终端；仍逐行提交说明当前终端不支持，只能逐行粘贴，或把代码写成文件用 `tatum -f <fmt> in.asm` 汇编。**没有「粘贴模式」开关**，也不要靠按键计时或剪贴板猜测——那会误判正常快速输入 |
| `git push` 报 `Recv failure: Connection was reset`，或卡约 80 秒后 TLS EOF | 机器上经 socks/HTTP 代理访问 GitHub 时：① Git for Windows 默认的 schannel 后端在 TLS renegotiation 后可能被对端 reset；② 代理主机写成 `localhost` 时先解析成 `::1`，而代理只监听 IPv4 | **代理属开发者本机配置，不入库**（端口、协议因机器而异）。排查顺序：先 `git config --get-regexp 'proxy|sslBackend'` 确认取值与本机客户端一致；再试 `git -c http.sslBackend=openssl`，正常则写成本仓 repo-local 配置；代理地址用 `127.0.0.1` 避开 `::1`；socks 用 `socks5h` 让 DNS 在代理侧解析。repo-local 配置新克隆不会带过去，需重设 |
| `git push` 报 `Permission denied (publickey)`，但登录终端推得动 | 用 `env -i` 清空环境复现终端时，把 `SSH_AUTH_SOCK` 一起清掉了，agent 里的登录密钥对 Git 不可见；SSH 登录与 commit 签名是两条独立路径 | 复现环境时保留或显式传入 `$SSH_AUTH_SOCK`；先 `ssh-add -l` 确认 agent 里有登录密钥，必要时用 `GIT_SSH_COMMAND` 指定 SSH 配置。不要因此去改签名配置 |
| `git commit` 签名失败，或签名在 GitHub 显示 Unverified | 仓库级 `gpg.format` / `user.signingkey` / `commit.gpgsign` 会覆盖全局 `.gitconfig`；这版 Git 的 OpenPGP 格式名是 `openpgp`（不是 `gpg`）。GPG 每次调用都要写 `~/.gnupg` 锁文件，只读挂载会报 `can't allocate lock`；本地 `%G?=U` 表示签名有效但未标记信任，不是失败 | 用 `git config --show-origin --get gpg.format` / `user.signingkey` / `commit.gpgsign` 查生效来源；要让全局 GPG 指纹生效就删掉仓库级覆盖，只保留需要的 `commit.gpgsign`。GitHub 是否 Verified 取决于对应公钥是否登记到账号，与本地 `%G?` 无关 |

AI 工具/非交互 shell 与登录终端的 PATH、Python 解释器差异，以及对拍依赖（NASM / iced-x86 / Node）的安装与 SKIP 处置，统一见 §1.4/§1.5；本节只记本项目自身之外的**工具链与环境噪声**。

登记见 `tracking/bug-log.md` 的 BUG-001～BUG-003。

## 4. 运行

```sh
build/release/bin/tatum --help
build/release/bin/tatum -f elf64 -o out.o in.asm
build/release/bin/tatum --show-config default

# 交互式汇编前端（命令参考见 reference/tatum-dbg.md）
build/release/bin/tatum-dbg
build/release/bin/tatum-dbg -b 64

# 反汇编一个 flat binary（P12，ADR-0053）
build/release/bin/tatum --disasm out.bin
build/release/bin/tatum --disasm out.bin --disasm-bits 16 --base 0x100

# 反汇编容器可执行文件（Mach-O / ELF / PE 自动识别，ADR-0304）
build/release/bin/tatum --disasm --color=never build/release/bin/tatum-link

# Mach-O 镜像的可选原生符号表与标签（ADR-0305 / ADR-0306 / ADR-0307）
build/release/bin/tatum -g -f macho64 -o app.o app.asm
build/release/bin/tatum-link -g -e _start -o app app.o
build/release/bin/tatum-link -g -l system -e _start -o dyn_app app_dyn.o
build/release/bin/tatum --disasm --disasm-symbols --color=never app

# PE DLL 的具名导出作为反汇编标签（ADR-0308）
build/release/bin/tatum -f win64 -o lib.obj lib.asm
build/release/bin/tatum-link -shared --export addone -o lib.dll lib.obj
build/release/bin/tatum --disasm --disasm-symbols --color=never lib.dll

# PE CodeView S_LABEL32 记录作为反汇编标签（ADR-0309，搭配 -l DLL 导入 ADR-0315）
build/release/bin/tatum -g -f win64 -o dbg.obj dbg.asm
build/release/bin/tatum-link -g -e _start -l kernel32 -o dbg.exe dbg.obj
build/release/bin/tatum --disasm --disasm-symbols --color=never dbg.exe

# 16 位 DOS：OMF 对象 → MZ EXE（默认）或 .COM（ADR-0223）
build/release/bin/tatum -f omf --syntax nasm -o app.obj app.asm
build/release/bin/tatum-link -o app.exe app.obj
build/release/bin/tatum-link -o app.com app.obj

# 组（GRPDEF/DGROUP，ADR-0223 D9）：组员在最终节序中必须连续
build/release/bin/tatum -f omf --syntax nasm -o grp.obj \
    tests/link/fixtures/omf16_group.asm
build/release/bin/tatum -f omf --syntax nasm -o grp_lib.obj \
    tests/link/fixtures/omf16_group_lib.asm
build/release/bin/tatum-link -o grp.exe grp.obj grp_lib.obj

# 公共符号（COMDEF，ADR-0223 D11）：链接进 .common（唯一组时并入 DGROUP，D12）
build/release/bin/tatum -f omf --syntax nasm -o common.obj \
    tests/link/fixtures/omf16_common.asm
build/release/bin/tatum -f omf --syntax nasm -o common_lib.obj \
    tests/link/fixtures/omf16_common_lib.asm
build/release/bin/tatum-link -e start -o common.exe common.obj common_lib.obj

# 归档（tatum-ar，ADR-0226/0227）：OMF 对象 → Microsoft Library，供 -l 拉取
build/release/bin/tatum-ar r app.lib app.obj lib.obj  # 不存在则创建
build/release/bin/tatum-ar r app.lib new.obj  # 已存在则合并：同名原位替换、新成员追加
build/release/bin/tatum-ar d app.lib lib.obj  # 删除成员（可删空，余两个链接成员）
build/release/bin/tatum-ar t app.lib          # 每行一个成员名
build/release/bin/tatum-ar x app.lib lib.obj  # 提取到当前目录
build/release/bin/tatum-link -e start -o app.exe -l app.lib app.obj
```

选项语义、stdout/stderr 分流与退出码属公开契约（INV-07），以 `keywords.md`、`reference/tatum-dbg.md` 与 CLI Golden 为准。`tatum-dbg` 的标准和输入管道等价于脚本模式：提示符只在标准输入与标准输出都是终端时输出。

## 5. 发布

当前**无 CI 发布流水线**。发布即「在目标平台构建并通过完整 ctest 后分发」。打包与安装走 CMake 安装器（`install()` + CPack），命令见下：

1. 确认 `master` 全绿（Debug + Release，全量 ctest）。
2. 确认 `git status` 干净，生成物与 `--check` 一致。
3. 记录发布提交哈希与构建平台、编译器版本到 `../../tracking/development-log.md`。
4. 分发 `build/release/bin/tatum`、`build/release/bin/tatum-dbg`、`build/release/bin/tatum-link` 与 `build/release/bin/tatum-ar`——或用 `cpack` 产出的归档。

安装器命令（CMake `install()` + CPack，无第三方工具）：

```sh
cmake --install build/release --prefix <prefix>          # Release 树（单配置，全平台）
cd build/release && cpack                                # tatum-<版本>-<平台>.tar.gz / .zip
```

`cmake --install` 把四个工具装进 `<prefix>/bin/`；`cpack` 用同一套 install 规则产出自包含的 `TGZ`/`ZIP` 归档。

版本号变更按 `technology-selection.md` §6，属 L2 变更。

### 5.1 文档中心发布（hexminds.com）

文档中心 <https://tatum.hexminds.com> **统一发布到 hexminds.com** 的 `/var/www/tatum/`，由 nginx 以子域名提供。**GitHub Actions 不是发布依赖**：`.github/workflows/docs-deploy.yml` 只保留手动触发作为备用，Actions 的账单/限额问题不影响发布，也不作为发布成功与否的判据。

在干净工作区、`master` 已推送的前提下：

1. 构建站点：

   ```sh
   cd website
   npm ci
   npm run docs:build
   ```

2. 本地校验：`python tools/docs/check_doc_links.py --site --docs website/.docs` 通过，且 `website/.vitepress/dist/index.html` 存在。

3. 备份线上旧版（保留一份用于回滚）：

   ```sh
   ssh <deploy-user>@hexminds.com \
     "rm -rf /var/www/tatum.old && cp -a /var/www/tatum /var/www/tatum.old"
   ```

4. 上传新构建：

   ```sh
   rsync -az --delete website/.vitepress/dist/ \
     <deploy-user>@hexminds.com:/var/www/tatum/
   ```

5. 属性恢复（按服务器实际账号，当前为 `deploy:deploy`）：

   ```sh
   ssh <deploy-user>@hexminds.com "chown -R deploy:deploy /var/www/tatum"
   ```

6. 线上校验：

   ```sh
   curl -I https://tatum.hexminds.com/
   curl -I https://tatum.hexminds.com/guide-user-manual.html
   ```

   并比较本地与线上 `index.html` 的 SHA-256；两者一致、关键页面返回 200 才算发布成功。

7. 回滚：确认 `/var/www/tatum.old` 可用后，把它换回 `/var/www/tatum`，或按上一个发布提交重新构建后再走 1–6。

约束：

- 主机、账号、密钥、指纹不入库；使用现有部署账号与 SSH agent。
- 发布前确认 `git status` 干净；发布后把提交哈希、时间与校验结果写进 `development-status.md` 或当轮交接记录。
- 不再以 Actions 运行结果判断发布状态；以线上哈希与 HTTP 200 为准。

## 6. 回滚

- **代码回滚**：新提交做反向修改，不用 `reset --hard`（`branching-strategy.md` §6）。
- **构建产物回滚**：按发布记录中的提交哈希重新构建，不做二进制缓存。
- **文档回滚**：同样走新提交；`Deprecated` 状态用于保留而非删除历史。

## 7. 监控与诊断

无服务端、无监控指标。诊断依赖：

- 退出码：`0` 成功，非 `0` 为错误（`1` 有错误诊断、`2` 致命：用法错误或内存分配失败；具体口径见 `keywords.md` §7 与 §7.3）。
- stderr：诊断必须带源位置（INV-06）、且恒带稳定码，形如`文件:行:列: error[AS014]: 消息`——码是必需契约，不存在无码形态（ADR-0056 D9，码表见 `diagnostics.md`）；无文件上下文的用法错误为 `tatum: error[CL005]: 消息`。
- 抑制：`--suppress <码|前缀>`（或环境变量 `TATUM_SUPPRESS`、配置文件 `"suppress"` 键）可关掉 `warning` 与 `note`，三来源取并集；`error` 不可抑制，指定 error 码直接 `error[CL017]` 退 2。抑制是原地丢弃（不输出、不计数），生效表见 `--show-config actual`（ADR-0057）。
- `--show-config actual`：排查配置合并结果。
- `--dump-tokens`：排查词法层问题。
- `--disasm <file>`：把输入反汇编成`地址  字节  文本` 三列。默认（既未给 `--disasm-bits`、`--base`，也未给 `--disasm-flat`）按魔数自动识别 Mach-O（32/64）、ELF（32/64）与 PE/COFF（x86/x64）容器：解码位宽取自容器类别，各可执行代码节（`__TEXT,__text`、`SHF_EXECINSTR`、`IMAGE_SCN_CNT_CODE`/`IMAGE_SCN_MEM_EXECUTE`）按其虚拟地址解码；畸形、截断或非 x86 容器回落到 flat 解码。`--disasm-flat` 让以容器魔数开头的裸二进制强制走 flat 解码（它要求同时给 `--disasm`，否则报 `CL006`）；显式给 `--disasm-bits <16|32|64>`（缺省 16）或 `--base <addr>`（缺省 0，影响分支目标与地址列）同样选择 flat 模式并逐字节保持旧的 flat 契约。它只读输入、不写产物，因此与 `-o`/`--list`/`--emit-asm`/ `--dump-tokens`/`--show-config` 互斥；认不出的字节按 `db 0xXX` 原样列出，不静默跳过。64 位 RIP 相对寻址在行尾标 `; rip-rel`（源语言没有对应写法，该条不满足往返判据）。`tatum-dbg` 的 `U` 命令与它共用同一个渲染函数。`--disasm-symbols`（可选，须同时给 `--disasm`，否则报 `CL006`；ADR-0305 / `TC-520`）从容器的 Mach-O `LC_SYMTAB`、ELF `SHT_SYMTAB`/`SHT_DYNSYM` 或 PE/COFF 符号表读取符号，PE32/PE32+ 镜像另读取导出目录（`.edata`）的具名导出（ADR-0308 / `TC-523`）与 `.debug$S` 节的 CodeView `S_LABEL32` 记录（ADR-0309 / `TC-524`），在对应地址的指令行前加纯文本 `ADDR  NAME:` 标签行；默认输出不变、flat 模式不输出标签、畸形符号表、导出目录或 `.debug$S` 数据静默忽略、指令操作数仍为数值。覆盖范围（传统映射、VEX、EVEX 三批均已实现）见 `design-disassembler.md` §7。
- 反汇编诊断（`DS001`–`DS005`，ADR-0058）：`--disasm` 认不出字节时在 stderr 说明原因——未知操作码 / 指令截断 / 只有前缀 / 「是合法 x86 但 Tatum 写不出来」，运行末尾再补一条汇总（多少字节留作数据、各类各多少条）。默认开、按类只报首条，坐标是**输入文件 + 字节偏移**（`s.bin:+0x1A:`）；`--suppressDS` 可整体关闭，`--suppress DS001` 只关某一类（被抑制的类不进汇总）。**`--disasm` 读配置文件**（与批处理一致），因此 `tatum.jsonc` 非法时会报 `CL013` 退 2 而不是照常输出——要用它绕开配置，写 `--no-config`。
- 抑制统计（`--show-suppressed`，ADR-0059）：打开后运行末尾补一条 `tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12`，说明这次丢弃了多少条、分别是什么码。被抑制的诊断**仍然丢弃**（不输出、不计数、不影响退出码），这条统计只是自查通道，且**绕过抑制表**——写了 `--suppress CL` 也照发。批处理与 `--disasm` 两条出口都生效。按文件抑制**不做**：Tatum 一次只编一个文件，`--suppress` 本来就是单文件粒度（ADR-0059 D1）。
- 交互前端诊断（`DB001`–`DB008`，ADR-0058 D6）：`tatum-dbg` 的工具级消息（启动参数、命令参数、地址越界、写文件失败、未知命令）渲染成 `tatum-dbg: error[DB00x]: …`，语句本身的错仍是 `<dbg>:<会话语句序号>: error[ASxxx]: …`。**退出码不由诊断驱动**：会话里出过错仍退 0，只有启动参数错才退 2；交互会话不设错误上限（连打多条错命令不会被「too many errors」闸住）。码表与查码见 [`diagnostics.md`](./diagnostics.md)。

## 8. 备份与容灾

副本有两处：本地 git 仓库 + 工作区，以及远端 `origin`（`https://github.com/hexminds/tatum.git`）。**只提交不推送等于仍然只有一份**——2026-11-21 曾积压 13 个提交未推，这正是当时记录的「最大的运维风险」；现在口径是**收口即推送**：一个批次（或一张卡）提交完就 `git push`，不要攒。

并发开发的注意事项：`master` 与实验分支（如 `exp/modern-macro`）各自跟踪远端同名分支，推送前用 `git status -sb` 确认 `ahead` 数量与当前分支。
