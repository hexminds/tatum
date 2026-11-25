# P9：ELF64 目标文件输出 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 实现 `-f elf64` 目标文件输出：产出可被 GNU ld / lld 链接的标准 ELF64 ET_REL 文件，flat binary 输出逐字节不变。

**Architecture:** 第二趟汇编产出中间表示（节缓冲 + 符号表 + 重定位表，新模块 `src/lang_obj`），`bin`/`elf64` 两个 writer 消费同一 IR；表达式求值升级为"常量值 + 符号引用集"，重定位收集点全部在 `lang_asm.c` 内的各写值处。两趟期间地址计算按格式区分：elf64 下符号值 = 节内偏移。

**Tech Stack:** C（现有 tatum_core 静态库）、CMake/CTest（Visual Studio 18 2026）、MSYS2 readelf/objdump 与 clang64 ld.lld 仅用于人工交叉核对与链接冒烟，不进入构建。无第三方依赖。

**Spec:** `docs/design-object-files.md`（已定稿，本计划第 1 任务补充 4 条已确认决策）；`docs/syntax-v0.1.md` 第 9 节（实施后同步更新）。

## Global Constraints

- 语言行为以 `docs/design-object-files.md` 与 `docs/syntax-v0.1.md` 为准；本计划不与二者冲突。
- 不引入第三方依赖；ELF 输出全部手写小端序列化（可移植）。
- flat binary 的 199 项既有测试必须逐字节不回归（bin writer 的字节 = 现状输出）。
- 每个任务完成后构建 + 相关测试 + 全量 ctest；不通过不得进入下一任务（AGENTS.md 第 6 节）。
- 每任务独立提交；提交信息用中文，风格与仓库现状一致（如 "P9: 新增 lang_obj 中间表示与 bin writer"）。
- 构建/测试命令（cmake/ctest 不在 PATH，用 VS 自带路径）：
  - `"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config Debug`
  - `"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe" --test-dir build -C Debug --output-on-failure`
- 交叉核对工具路径（仅人工步骤）：NASM `C:/Users/marcv/github/netwide-assembler/nasm/build/Release/nasm.exe`；readelf `C:/Users/marcv/Tools/msys64/usr/bin/readelf.exe`；ld.lld `C:/Users/marcv/Tools/msys64/clang64/bin/ld.lld.exe -m elf_x86_64`。
- 工作分支 `exp/elf64`；git 操作后务必 `git status` 核对（历史教训：一次 checkout 曾清空工作区，restore 无损恢复）。

---

## 文件结构

- 新建 `src/lang_obj.h` / `src/lang_obj.c`：目标对象中间表示（节/符号/重定位）+ `bin`/`elf64` 两个 writer + ELF64 磁盘结构声明与常量。
- 新建 `tests/unit/test_lang_obj.c`：IR 构建、两个 writer 字节级 golden、elf64 全错误路径（用与 `test_lang_asm.c` 相同的 lex→parse→exec→assemble 全链路 harness）。
- 新建 `tests/manual/check_elf64_cross.py`：Tatum vs NASM 交叉核对脚本（readelf 输出归一化对比，不进 CTest）。
- 新建 golden 用例：`tests/golden/cases/lang_elf64_basic.tasm`、`tests/golden/expected/lang_elf64_basic.hex`、`tests/golden/fail_cases/lang_elf64_org.tasm`、`tests/golden/fail_cases/lang_elf64_cross_diff.tasm`、`tests/golden/fail_cases/lang_elf64_imm_sym.tasm`。
- 修改 `src/lang_asm.h` / `src/lang_asm.c`：签名改为产出 `LangObj`；`global`/`extern`/节属性解析；引用感知表达式求值；各写值处重定位收集；按格式区分地址计算。
- 修改 `src/lang_run.c`、`src/cli.c`、`include/tatum/tatum.h`：`-f/--format` 选项与接线。
- 修改 `src/CMakeLists.txt`、`tests/unit/CMakeLists.txt`、`tests/golden/CMakeLists.txt`。
- 修改文档：`docs/design-object-files.md`（决策补充）、`docs/syntax-v0.1.md`（§9.3/9.4/9.5/9.6/9.7）、`docs/05-high-level-design.md`、`docs/development-plan.md`、`docs/testing.md`。

---

### Task 1: 设计文档补充已确认决策

**Files:**
- Modify: `docs/design-object-files.md`（§2 决策表后追加、§5 两条澄清）

**Interfaces:**
- Consumes: 无
- Produces: 设计文档 D7–D10 与两条澄清，后续任务的实现依据

- [ ] **Step 1: 在 §2 决策表追加 4 行（2026-11-10 用户已确认）**

在表格末尾（`| D6 | ... |` 之后）追加：

```markdown
| D7 | 非 mov 指令立即数引用符号 | elf64 下报错（初版只支持表 B 形态：db 系列、mov r64/r32、分支、内存操作数、`$`） | 范围最小、语义明确；后续阶段扩展 |
| D8 | 基址/变址寄存器 + 符号位移 | elf64 下 `[rbx+sym]` 等报错（只支持纯符号地址 `[sym+off]` 与 `[abs sym]`） | 初版只覆盖表 B 形态 |
| D9 | `常量 − sym` 语义 | 加数 = 常量部分，链接结果 = S + addend（符号恒以正号参与；`-sym`、`5 - sym` 均如此）。与 NASM 行为一致，便于交叉核对 | 重定位公式只有 S + A |
| D10 | nobits 节内数据 | db/dw/dd/dq/float/double 与指令在 nobits 节中报错 `cannot emit data in nobits section '<name>'`（resb 与 align 填充除外） | NASM/GAS 同款行为，防静默丢失数据 |
```

- [ ] **Step 2: 在 §5 追加两条澄清**

```markdown
- 符号表分组（对"用户符号按出现序"的澄清）：NULL → 各节 SECTION 符号
  → 用户 LOCAL 符号按出现序 → 用户 GLOBAL 符号按出现序。
  sh_info = 首个 GLOBAL 符号下标（ELF 要求 LOCAL 符号连续在前，
  NASM 同款分组）。
- `.rela.<name>` 仅在该节存在重定位项时输出（NASM 同款）；
  节布局序列中"紧随对应节"指相对顺序。
```

- [ ] **Step 3: 提交**

```bash
git add docs/design-object-files.md
git commit -m "P9: 设计文档补充 D7-D10 决策与符号表分组澄清"
```

---

### Task 2: lang_obj 模块（中间表示 + bin writer）

**Files:**
- Create: `src/lang_obj.h`、`src/lang_obj.c`、`tests/unit/test_lang_obj.c`
- Modify: `src/CMakeLists.txt`（tatum_core 源列表追加 `lang_obj.c`）、`tests/unit/CMakeLists.txt`（foreach 列表追加 `test_lang_obj`）

**Interfaces:**
- Consumes: `strutil.h`（SBuf）
- Produces（后续任务全部依赖，签名不得再变）：
  - `typedef enum { LANG_FMT_BIN = 0, LANG_FMT_ELF64 = 1 } LangAsmFormat;`
  - `typedef enum { LANG_SEC_PROGBITS = 0, LANG_SEC_NOBITS = 1 } LangSecType;`
  - 重定位常量 `LANG_R_X86_64_8=14`、`LANG_R_X86_64_16=12`、`LANG_R_X86_64_32=10`、`LANG_R_X86_64_32S=11`、`LANG_R_X86_64_64=1`、`LANG_R_X86_64_PC32=2`、`LANG_R_X86_64_PLT32=4`（System V ABI 数值）
  - `LangObjReloc {uint32_t offset; uint32_t type; int64_t addend; uint32_t sym;}`
  - `LangObjSection {char *name; LangSecType type; uint32_t flags; uint64_t align; uint64_t size; SBuf bytes; LangObjReloc *relocs; size_t n_relocs, cap_relocs;}`
  - `LangObjSym {char *name; int section; uint64_t offset; bool global; bool section_sym;}`（`section == -1` 表示 UNDEF/extern）
  - `LangObj {LangObjSection *secs; size_t n_secs, cap_secs; LangObjSym *syms; size_t n_syms, cap_syms;}`（`syms[0]` 恒为 NULL 符号）
  - `void lang_obj_init(LangObj *obj);` / `void lang_obj_free(LangObj *obj);`
  - `int lang_obj_add_section(LangObj *obj, const char *name);`（返回节下标）
  - `void lang_obj_add_sym(LangObj *obj, const char *name, int section, uint64_t offset, bool global, bool section_sym);`
  - `void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type, int64_t addend, uint32_t sym);`
  - `void lang_obj_write_bin(const LangObj *obj, SBuf *out);`
  - ELF64 磁盘结构（供 writer 与测试共用）：`Elf64Ehdr`（16+48 字节）、`Elf64Shdr`（64 字节）、`Elf64Sym`（24 字节）、`Elf64Rela`（24 字节）与常量 `SHT_NULL=0/SHT_PROGBITS=1/SHT_SYMTAB=2/SHT_STRTAB=3/SHT_RELA=4/SHT_NOBITS=8`、`SHF_WRITE=0x1/SHF_ALLOC=0x2/SHF_EXECINSTR=0x4`、`STB_LOCAL=0/STB_GLOBAL=1`、`STT_NOTYPE=0/STT_SECTION=3`、`ET_REL=1/EM_X86_64=62`、`ELFCLASS64=2/ELFDATA2LSB=1/EV_CURRENT=1`

- [ ] **Step 1: 写失败测试**

`tests/unit/test_lang_obj.c`：

```c
/* 目标对象中间表示与 bin/elf64 writer 单元测试。
 * 直接构建 IR 或经 lex -> parse -> exec -> assemble 全链路。 */

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *file, int line,
                       int col, const char *message) {
    (void)user; (void)level; (void)file; (void)line; (void)col; (void)message;
}

static void run_tests(void);

int main(void) {
    memset(&g_diag, 0, sizeof g_diag);
    g_diag.sink = quiet_sink;
    diag_bind(&g_diag);
    run_tests();
    if (g_failures) {
        fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("%d checks passed\n", g_checks);
    return 0;
}

static void test_bin_writer_concat(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int s0 = lang_obj_add_section(&obj, ".text");
    int s1 = lang_obj_add_section(&obj, ".data");
    CHECK_I64(s0, 0);
    CHECK_I64(s1, 1);
    sbuf_putn(&obj.secs[s0].bytes, "\x90\x90", 2);
    sbuf_putn(&obj.secs[s1].bytes, "\x41\x42", 2);

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 4);
    CHECK(memcmp(out.data, "\x90\x90\x41\x42", 4) == 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_bin_writer_empty(void) {
    LangObj obj;
    lang_obj_init(&obj);
    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 0);
    sbuf_free(&out);
    lang_obj_free(&obj); /* 空对象释放不崩溃 */
    CHECK(1);
}

static void run_tests(void) {
    test_bin_writer_concat();
    test_bin_writer_empty();
}
```

- [ ] **Step 2: 确认测试编译失败**

构建命令见 Global Constraints。预期：`test_lang_obj` 目标不存在（CMake 尚未注册）→ 先在 `tests/unit/CMakeLists.txt` 的 foreach 列表加 `test_lang_obj`、`src/CMakeLists.txt` 加 `lang_obj.c` 后再构建，失败于 `lang_obj.h` 找不到。

- [ ] **Step 3: 实现 `src/lang_obj.h`**

```c
#ifndef TATUM_LANG_OBJ_H
#define TATUM_LANG_OBJ_H

/* 目标对象中间表示与输出 writer（docs/design-object-files.md）。
 *
 * lang_asm 第二趟产出本模块的 IR（节缓冲 + 符号表 + 重定位表），
 * bin/elf64 两个 writer 消费同一 IR；后续格式（COFF/Mach-O）只增
 * writer。ELF64 磁盘结构在此声明，供 writer 与单元测试共用。 */

#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 输出格式 */
typedef enum { LANG_FMT_BIN = 0, LANG_FMT_ELF64 = 1 } LangAsmFormat;

/* 节类型（sh_type 映射） */
typedef enum { LANG_SEC_PROGBITS = 0, LANG_SEC_NOBITS = 1 } LangSecType;

/* ELF64 x86-64 重定位类型（System V ABI） */
enum {
    LANG_R_X86_64_64    = 1,
    LANG_R_X86_64_PC32  = 2,
    LANG_R_X86_64_PLT32 = 4,
    LANG_R_X86_64_32    = 10,
    LANG_R_X86_64_32S   = 11,
    LANG_R_X86_64_16    = 12,
    LANG_R_X86_64_8     = 14,
};

/* 重定位项：offset 为被重定位字段在节内的起始偏移；sym 为 LangObj.syms
 * 下标（恒 >= 1）。 */
typedef struct {
    uint32_t offset;
    uint32_t type; /* LANG_R_X86_64_* */
    int64_t  addend;
    uint32_t sym;
} LangObjReloc;

/* 节：bytes 为文件字节（nobits 节不含 resb/align 的填充，size 仍含）；
 * flags 为 SHF_* 位；align 为 sh_addralign（2 的幂，>= 1）。 */
typedef struct {
    char          *name; /* 拥有所有权 */
    LangSecType    type;
    uint32_t       flags;
    uint64_t       align;
    uint64_t       size;
    SBuf           bytes;
    LangObjReloc  *relocs;
    size_t         n_relocs, cap_relocs;
} LangObjSection;

/* 符号：section == -1 表示 UNDEF（extern）；offset 为节内偏移；
 * section_sym 为节符号（STT_SECTION，名同节名）。 */
typedef struct {
    char    *name; /* 拥有所有权 */
    int      section;
    uint64_t offset;
    bool     global;
    bool     section_sym;
} LangObjSym;

typedef struct {
    LangObjSection *secs;
    size_t          n_secs, cap_secs;
    LangObjSym     *syms; /* syms[0] 为 NULL 符号 */
    size_t          n_syms, cap_syms;
} LangObj;

void lang_obj_init(LangObj *obj);
void lang_obj_free(LangObj *obj);

/* 追加节并返回其下标；name 会被复制。 */
int lang_obj_add_section(LangObj *obj, const char *name);

/* 追加符号；name 会被复制。 */
void lang_obj_add_sym(LangObj *obj, const char *name, int section,
                      uint64_t offset, bool global, bool section_sym);

/* 向节的符号追加重定位项。 */
void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type,
                        int64_t addend, uint32_t sym);

/* flat binary：节按首次出现顺序拼接字节（与既有输出一致）。 */
void lang_obj_write_bin(const LangObj *obj, SBuf *out);

/* ================================================================
 * ELF64 磁盘结构（小端；writer 逐字段写出，不依赖宿主布局）
 * ================================================================ */

enum {
    ELF64_SHT_NULL     = 0,
    ELF64_SHT_PROGBITS = 1,
    ELF64_SHT_SYMTAB   = 2,
    ELF64_SHT_STRTAB   = 3,
    ELF64_SHT_RELA     = 4,
    ELF64_SHT_NOBITS   = 8,
    ELF64_SHF_WRITE    = 0x1,
    ELF64_SHF_ALLOC    = 0x2,
    ELF64_SHF_EXECINSTR = 0x4,
    ELF64_STB_LOCAL    = 0,
    ELF64_STB_GLOBAL   = 1,
    ELF64_STT_NOTYPE   = 0,
    ELF64_STT_SECTION  = 3,
    ELF64_ET_REL       = 1,
    ELF64_EM_X86_64    = 62,
    ELF64_EV_CURRENT   = 1,
    ELF64_ELFCLASS64   = 2,
    ELF64_ELFDATA2LSB  = 1,
};

typedef struct {
    unsigned char e_ident[16];
    uint16_t      e_type;
    uint16_t      e_machine;
    uint32_t      e_version;
    uint64_t      e_entry;
    uint64_t      e_phoff;
    uint64_t      e_shoff;
    uint32_t      e_flags;
    uint16_t      e_ehsize;
    uint16_t      e_phentsize;
    uint16_t      e_phnum;
    uint16_t      e_shentsize;
    uint16_t      e_shnum;
    uint16_t      e_shstrndx;
} Elf64Ehdr; /* 64 字节 */

typedef struct {
    uint32_t sh_name;
    uint32_t sh_type;
    uint64_t sh_flags;
    uint64_t sh_addr;
    uint64_t sh_offset;
    uint64_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint64_t sh_addralign;
    uint64_t sh_entsize;
} Elf64Shdr; /* 64 字节 */

typedef struct {
    uint32_t      st_name;
    unsigned char st_info;
    unsigned char st_other;
    uint16_t      st_shndx;
    uint64_t      st_value;
    uint64_t      st_size;
} Elf64Sym; /* 24 字节 */

typedef struct {
    uint64_t r_offset;
    uint64_t r_info; /* sym << 32 | type */
    int64_t  r_addend;
} Elf64Rela; /* 24 字节 */

#endif /* TATUM_LANG_OBJ_H */
```

- [ ] **Step 4: 实现 `src/lang_obj.c`（本任务只含 IR 与 bin writer）**

```c
#include "lang_obj.h"

#include "diag.h"

#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        diag_oom();
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        diag_oom();
    }
    return r;
}

void lang_obj_init(LangObj *obj) {
    memset(obj, 0, sizeof *obj);
}

void lang_obj_free(LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        LangObjSection *s = &obj->secs[i];
        free(s->name);
        sbuf_free(&s->bytes);
        free(s->relocs);
    }
    free(obj->secs);
    for (size_t i = 0; i < obj->n_syms; i++) {
        free(obj->syms[i].name);
    }
    free(obj->syms);
    memset(obj, 0, sizeof *obj);
}

int lang_obj_add_section(LangObj *obj, const char *name) {
    if (obj->n_secs == obj->cap_secs) {
        size_t ncap = obj->cap_secs ? obj->cap_secs * 2 : 8;
        obj->secs = (LangObjSection *)xrealloc(obj->secs,
                                               ncap * sizeof *obj->secs);
        obj->cap_secs = ncap;
    }
    LangObjSection *s = &obj->secs[obj->n_secs];
    memset(s, 0, sizeof *s);
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->type = LANG_SEC_PROGBITS;
    s->flags = ELF64_SHF_ALLOC;
    s->align = 1;
    sbuf_init(&s->bytes);
    return (int)obj->n_secs++;
}

void lang_obj_add_sym(LangObj *obj, const char *name, int section,
                      uint64_t offset, bool global, bool section_sym) {
    if (obj->n_syms == obj->cap_syms) {
        size_t ncap = obj->cap_syms ? obj->cap_syms * 2 : 8;
        obj->syms = (LangObjSym *)xrealloc(obj->syms, ncap * sizeof *obj->syms);
        obj->cap_syms = ncap;
    }
    LangObjSym *s = &obj->syms[obj->n_syms];
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->section = section;
    s->offset = offset;
    s->global = global;
    s->section_sym = section_sym;
    obj->n_syms++;
}

void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type,
                        int64_t addend, uint32_t sym) {
    LangObjSection *s = &obj->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 4;
        s->relocs = (LangObjReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    LangObjReloc *r = &s->relocs[s->n_relocs++];
    r->offset = offset;
    r->type = type;
    r->addend = addend;
    r->sym = sym;
}

void lang_obj_write_bin(const LangObj *obj, SBuf *out) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->bytes.len > 0) {
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
    }
}
```

- [ ] **Step 5: 构建并运行新测试**

```bash
"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config Debug
"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe" --test-dir build -C Debug --output-on-failure -R test_lang_obj
```

预期：`test_lang_obj` 全部 checks 通过。

- [ ] **Step 6: 提交**

```bash
git add src/lang_obj.h src/lang_obj.c src/CMakeLists.txt tests/unit/CMakeLists.txt tests/unit/test_lang_obj.c
git commit -m "P9: 新增 lang_obj 中间表示与 bin writer"
```

---

### Task 3: lang_asm 产出 IR（签名改造，bin 字节恒等）

**Files:**
- Modify: `src/lang_asm.h`、`src/lang_asm.c`（签名、Asm 状态、符号出现序收集、finalize）、`src/lang_run.c`、`tests/unit/test_lang_asm.c`

**Interfaces:**
- Consumes: Task 2 的 `LangObj`/`LangAsmFormat`/`lang_obj_*`
- Produces:
  - `lang_asm.h`：`LangAsmOptions { int branch_relax; LangAsmFormat format; }`（`opt == NULL` 等价于全零：bin + auto 松弛）；`bool lang_asm_assemble(const char *file, const LangIr *ir, const LangAsmOptions *opt, LangObj *obj);`（obj 由调用方 `lang_obj_init` 后传入，成功时由调用方 `lang_obj_free`）
  - `lang_asm.c` 内部：`Asm.sym_order`（`LangObjSym` 数组，第一趟按定义/声明顺序收集）、`Asm.format`、`asm_finalize_obj`、`asm_init` 增加 format 参数
  - **本任务一次性声明 P9 全部 Section 字段与 `AsmReloc` 结构**（Tasks 5/7 只实现行为、不再改结构声明；finalize 代码一次成型）：
    - `typedef struct { uint32_t offset; uint32_t type; int64_t addend; char *name; int sec_idx; } AsmReloc;`（`sec_idx == -1` 为普通/外部符号；`>= 0` 为第 sec_idx 节的 SECTION 符号）
    - `Section` 追加：`LangSecType type; uint32_t flags; uint64_t attr_align; uint64_t max_align; bool attrs_declared; AsmReloc *relocs; size_t n_relocs, cap_relocs;`
    - `sec_ensure` 新节初始化：`type = LANG_SEC_PROGBITS; flags = ELF64_SHF_ALLOC; attr_align = 1; max_align = 1; attrs_declared = false; relocs = NULL; n_relocs = cap_relocs = 0;`（Task 5 会把 flags/type 初始化改为经 `sec_default_attrs` 以支持隐式 `.text` 默认 exec+alloc）
    - `asm_dispose` 释放每节 `relocs` 数组与其中 `name`
    - `asm_reloc_sym_index(const LangObj *obj, const AsmReloc *r, const Asm *a)`（Task 7 去掉 `a` 参数）

- [ ] **Step 1: 修改 `src/lang_asm.h`**

```c
#include "lang_obj.h"

typedef struct {
    /* 分支位移策略：0 = 自动松弛到最短形式（默认）；1 = 固定 near。 */
    int          branch_relax;
    /* 输出格式：LANG_FMT_BIN（默认）或 LANG_FMT_ELF64。 */
    LangAsmFormat format;
} LangAsmOptions;

/* 汇编 ir，产出目标对象中间表示 obj（obj 由调用方初始化；成功时由
 * 调用方用 lang_obj_free 释放，失败时 obj 保持为空状态）。
 * opt 为 NULL 时按默认选项（bin、自动松弛）处理。
 * flat binary 字节经 lang_obj_write_bin 得到，与既有输出逐字节一致。 */
bool lang_asm_assemble(const char *file, const LangIr *ir,
                       const LangAsmOptions *opt, LangObj *obj);
```

- [ ] **Step 2: 更新调用方与测试助手（编译失败驱动）**

`src/lang_run.c`（替换第 78–89 行的 else 分支）：

```c
    } else if (ok) {
        /* 默认：汇编为目标对象，按格式写出（bin / elf64） */
        LangObj obj;
        lang_obj_init(&obj);
        LangAsmOptions aopt;
        aopt.branch_relax = (opt && opt->branch_relax == TATUM_BRANCH_RELAX_NONE)
                                ? 1
                                : 0;
        aopt.format = LANG_FMT_BIN; /* Task 10 起由 opt->format 驱动 */
        ok = lang_asm_assemble(name, &ir, &aopt, &obj);
        if (ok) {
            SBuf bin;
            sbuf_init(&bin);
            lang_obj_write_bin(&obj, &bin);
            ok = outfile_write_binary(output, bin.data ? bin.data : "",
                                      bin.len);
            sbuf_free(&bin);
        }
        lang_obj_free(&obj);
    }
```

（`lang_run.c` 顶部加 `#include "lang_obj.h"`。）

`tests/unit/test_lang_asm.c` 的 `asm_src_opt`（第 34–67 行）替换为：

```c
static bool asm_src_opt(const char *src, const LangAsmOptions *aopt,
                        SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    LangObj        obj;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, &opt, &ir);
    if (ok) {
        lang_obj_init(&obj);
        ok = lang_asm_assemble("<test>", &ir, aopt, &obj);
        if (ok) {
            lang_obj_write_bin(&obj, out);
        }
        lang_obj_free(&obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}
```

（文件头加 `#include "lang_obj.h"`。）

- [ ] **Step 3: 修改 `lang_asm.c` 的 Asm 状态与初始化**

`Asm` 结构（第 52–81 行）追加两个字段（`AsmReloc` 与 Section 的全部 P9 字段按本任务 Interfaces 声明，此处一并完成；`asm_reloc_sym_index` 在本任务实现）：

```c
    LangAsmFormat format;      /* 输出格式（elf64 下地址/求值行为不同） */

    /* 第一趟按定义/声明顺序收集的符号（finalize 时映射为 LangObj.syms） */
    LangObjSym   *sym_order;
    size_t        n_sym_order, cap_sym_order;
```

`asm_init`（第 3714 行）签名改为 `static void asm_init(Asm *a, const char *file, int *branch_near, LangAsmFormat format)`，函数体内追加：

```c
    a->format = format;
    a->sym_order = NULL;
    a->n_sym_order = 0;
    a->cap_sym_order = 0;
```

`asm_dispose`（第 3742 行）追加：

```c
    for (size_t k = 0; k < a->n_sym_order; k++) {
        free(a->sym_order[k].name);
    }
    free(a->sym_order);
    a->sym_order = NULL;
    a->n_sym_order = a->cap_sym_order = 0;
```

`relax_step`（第 3873 行）内 `asm_init(&a, file, branch_near);` 改为 `asm_init(&a, file, branch_near, format);`——`relax_step` 签名加 `LangAsmFormat format` 参数。

- [ ] **Step 4: 收集符号出现序（`asm_labels`）**

`asm_labels`（第 157–214 行）中两处 `lang_symtab_define` 成功后（普通标签 `a->pass == 1` 块内，第 171–176 行；局部标签第 197–206 行），追加：

```c
            /* 记录符号出现序（elf64 符号表顺序用；bin 模式无害） */
            {
                LangObjSym *rec = asm_sym_order_append(a);
                rec->section = sec;
                rec->offset = a->secs[sec].size;
                rec->global = false;
                rec->section_sym = false;
                /* name 由 asm_sym_order_append 复制 */
            }
```

并新增辅助函数（放在 `set_last_label` 附近）：

```c
/* 向符号出现序追加一项并复制 name；返回新表项。 */
static LangObjSym *asm_sym_order_append(Asm *a, const char *name) {
    if (a->n_sym_order == a->cap_sym_order) {
        size_t ncap = a->cap_sym_order ? a->cap_sym_order * 2 : 8;
        a->sym_order = (LangObjSym *)xrealloc(a->sym_order,
                                              ncap * sizeof *a->sym_order);
        a->cap_sym_order = ncap;
    }
    LangObjSym *rec = &a->sym_order[a->n_sym_order++];
    memset(rec, 0, sizeof *rec);
    rec->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(rec->name, name);
    return rec;
}
```

（两处调用：普通标签 `asm_sym_order_append(a, name)`；局部标签 `asm_sym_order_append(a, full)`。）

- [ ] **Step 5: 新增 `asm_finalize_obj` 并替换输出拼接**

```c
/* 把汇编状态转换为目标对象 IR。
 * 符号表顺序：NULL → 节符号（按节序）→ 用户 LOCAL 符号（按出现序）
 * → 用户 GLOBAL 符号（按出现序）。 */
static void asm_finalize_obj(Asm *a, LangObj *obj) {
    for (size_t k = 0; k < a->n_secs; k++) {
        Section  *s = &a->secs[k];
        int       idx = lang_obj_add_section(obj, s->name);
        LangObjSection *os = &obj->secs[(size_t)idx];
        os->type = s->type;
        os->flags = s->flags;
        os->align = s->attr_align > s->max_align ? s->attr_align
                                                 : s->max_align;
        os->size = s->size;
        os->bytes = s->bytes;
        sbuf_init(&s->bytes); /* 所有权移交，asm_dispose 不再释放内容 */
        /* 重定位（Task 7 起非空；此处循环体为空） */
        for (size_t r = 0; r < s->n_relocs; r++) {
            lang_obj_add_reloc(obj, idx, s->relocs[r].offset,
                               s->relocs[r].type, s->relocs[r].addend,
                               asm_reloc_sym_index(obj, &s->relocs[r], a));
        }
    }
    lang_obj_add_sym(obj, "", -1, 0, false, false); /* NULL 符号 */
    for (size_t k = 0; k < a->n_secs; k++) {
        lang_obj_add_sym(obj, a->secs[k].name, (int)k, 0, false, true);
    }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t k = 0; k < a->n_sym_order; k++) {
            LangObjSym *rec = &a->sym_order[k];
            if ((pass == 0) == rec->global) { /* pass0=LOCAL, pass1=GLOBAL */
                continue;
            }
            lang_obj_add_sym(obj, rec->name, rec->section, rec->offset,
                             rec->global, false);
        }
    }
}
```

其中重定位符号下标解析（Task 7 前循环体为空，但签名先就位）：

```c
/* 重定位项 -> 最终符号下标：sec_idx >= 0 时为节符号（下标 1+sec_idx），
 * 否则按名线性查找（初版重定位数小，线性扫描足够）。 */
static uint32_t asm_reloc_sym_index(const LangObj *obj, const AsmReloc *r,
                                    const Asm *a) {
    if (r->sec_idx >= 0) {
        return (uint32_t)(1 + r->sec_idx);
    }
    for (size_t k = 0; k < obj->n_syms; k++) {
        if (strcmp(obj->syms[k].name, r->name) == 0) {
            return (uint32_t)k;
        }
    }
    return 0; /* 不可达：名字必然来自定义/声明表 */
}
```

（`AsmReloc` 结构体在 Task 7 才引入；本任务先以注释占位该循环体——见 Step 6 说明，最终形态在 Task 7 提交前不引入该结构体，循环体直接空。）

`lang_asm_assemble` 末尾（第 3958–3964 行）替换为：

```c
    if (ok) {
        asm_finalize_obj(&a, obj);
    }
```

`asm_init` 的最终调用处（第 3940 行）改为 `asm_init(&a, file, relax ? branch_near : NULL, opt ? opt->format : LANG_FMT_BIN);`，`relax_step` 调用处（第 3932 行）相应传 format。

- [ ] **Step 5b: `assign_file_off` 按格式区分（本步骤与 Step 6 同属 Task 3 交付）**

```c
/* 分配段输出偏移：bin 按首次出现顺序拼接；elf64 节偏移从 0 开始
 * （地址由链接器决定，符号值 = 节内偏移）。 */
static void assign_file_off(Asm *a) {
    uint64_t off = 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        a->secs[k].file_off = (a->format == LANG_FMT_ELF64) ? 0 : off;
        off += a->secs[k].size;
    }
}
```

（设计 §4；`$` 的加数与非首节符号值据此为节内偏移。Task 7 的回归测试 `test_dollar_reloc_second_section` 锁定该行为。）

- [ ] **Step 6: 全量回归——bin 字节恒等**

```bash
"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config Debug
"/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe" --test-dir build -C Debug --output-on-failure
```

预期：全部通过（此刻共 200 个用例：199 旧 + 1 新 test_lang_obj），flat binary 字节与改造前逐字节一致（由既有 golden/单元测试锁定）。

- [ ] **Step 7: 提交**

```bash
git add src/lang_asm.h src/lang_asm.c src/lang_run.c tests/unit/test_lang_asm.c
git commit -m "P9: lang_asm 产出目标对象 IR，bin writer 消费（字节恒等）"
```

---

### Task 4: global/extern 语句与第一趟末校验

**Files:**
- Modify: `src/lang_asm.c`、`tests/unit/test_lang_obj.c`（新增 harness 与用例）

**Interfaces:**
- Consumes: Task 3 的 `Asm.sym_order`/`format`
- Produces: `asm_global_extern`（语句分发入口）、`decl_find`、`asm_validate_decls`、错误信息（测试断言依据，不得再改）：
  - `'global' requires elf64 output` / `'extern' requires elf64 output`
  - `%s requires a list of symbol names`（global/extern 共用，%s 为规范小写名）
  - `symbol '%s' is declared both global and extern`
  - `global symbol '%s' is not defined`
  - `extern symbol '%s' is also defined in this file`

- [ ] **Step 1: 写失败测试（test_lang_obj.c 增加 harness 与用例）**

**注意：本文件在 Task 2 已含 `main`、`run_tests` 前向声明、头文件 include 与 `g_diag`/`quiet_sink`——本任务只做追加：把下面的函数追加到 `run_tests` 定义之前、并扩展 `run_tests` 调用列表；不得重复 include、重复定义 `main`/`quiet_sink`/`g_diag`。**

```c
/* ---------- 全链路 harness：lex -> parse -> exec -> assemble ---------- */

/* 汇编源码为 LangObj；aopt 为 NULL 时默认 bin。 */
static bool asm_obj_opt(const char *src, const LangAsmOptions *aopt,
                        LangObj *obj) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    lang_obj_init(obj);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, &opt, &ir);
    if (ok) {
        ok = lang_asm_assemble("<test>", &ir, aopt, obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_obj(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    return asm_obj_opt(src, &aopt, obj);
}

static bool asm_obj_elf64(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF64;
    return asm_obj_opt(src, &aopt, obj);
}

static void elf64_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_elf64(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void elf64_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_elf64(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

/* 按名查找符号；未找到返回 NULL。 */
static const LangObjSym *find_sym(const LangObj *obj, const char *name) {
    for (size_t i = 0; i < obj->n_syms; i++) {
        if (strcmp(obj->syms[i].name, name) == 0) {
            return &obj->syms[i];
        }
    }
    return NULL;
}

/* ---------- global/extern ---------- */

static void test_global_extern_basic(void) {
    LangObj obj;
    elf64_ok("global main\n"
             "extern ext\n"
             "section .text\n"
             "main: nop\n",
             &obj);
    const LangObjSym *m = find_sym(&obj, "main");
    CHECK(m != NULL);
    CHECK(m->global);
    CHECK(!m->section_sym);
    CHECK_I64(m->section, 0);
    CHECK_I64(m->offset, 0);
    const LangObjSym *e = find_sym(&obj, "ext");
    CHECK(e != NULL);
    CHECK(e->global);
    CHECK_I64(e->section, -1); /* SHN_UNDEF */
    lang_obj_free(&obj);
}

static void test_global_extern_errors(void) {
    /* bin 模式一律报错 */
    LangObj obj;
    bool ok = asm_obj("global x\nx: nop\n", &obj);
    CHECK(!ok);
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
    ok = asm_obj("extern x\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);

    /* global 未定义 */
    elf64_fail("global x\n");
    /* extern 与定义冲突 */
    elf64_fail("extern x\nx: nop\n");
    /* global 与 extern 冲突 */
    elf64_fail("global x\nextern x\n");
    /* 声明引用顺序无关：extern 可后置 */
    LangObj obj2;
    elf64_ok("dq 0\n"
             "extern ext\n",
             &obj2);
    lang_obj_free(&obj2);
    /* 重复声明幂等 */
    LangObj obj3;
    elf64_ok("global x\nglobal x\nextern e\nextern e\nx: nop\n", &obj3);
    CHECK_I64(obj3.n_syms, 4); /* NULL + 节符号 + x + e */
    lang_obj_free(&obj3);
    /* 局部标签归属 */
    LangObj obj4;
    elf64_ok("base:\n.l1: nop\nglobal .l1\n", &obj4);
    const LangObjSym *l = find_sym(&obj4, "base.l1");
    CHECK(l != NULL);
    CHECK(l->global);
    lang_obj_free(&obj4);
}

static void run_tests(void) {
    test_bin_writer_concat();
    test_bin_writer_empty();
    test_global_extern_basic();
    test_global_extern_errors();
}
```

- [ ] **Step 2: 确认测试失败**

构建并运行 `ctest -R test_lang_obj`。预期失败：`global`/`extern` 被当作指令报 `unsupported instruction`。

- [ ] **Step 3: 实现 `decl_find` 与 Asm 状态**

`Asm` 结构追加：

```c
    /* global/extern 声明（第一趟收集；校验在第一趟末） */
    struct {
        char *name; /* 拥有所有权 */
        int   line, col;
    } *global_decls, *extern_decls;
    size_t n_globals, cap_globals;
    size_t n_externs, cap_externs;
```

`asm_init` 初始化四个字段为 NULL/0；`asm_dispose` 释放名字与数组。

辅助函数：

```c
/* 在声明数组中查找（线性；声明数小）。 */
static bool decl_find(const struct {
                          char *name;
                          int line, col;
                      } *decls,
                      size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(decls[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}
```

（为可读性把声明项定义为具名结构 `DeclEntry {char *name; int line, col;}`，Asm 中 `DeclEntry *global_decls, *extern_decls;`。）

- [ ] **Step 4: 实现 `asm_global_extern`**

```c
/* global/extern 语句：逗号分隔的符号名列表（.name 先归属当前归属基）。
 * 第一趟收集声明；第二趟为空操作（语法已在第一趟校验）。 */
static bool asm_global_extern(Asm *a, const LangIrStmt *s, size_t body,
                              bool is_global) {
    const char *dir = is_global ? "global" : "extern";

    if (a->format != LANG_FMT_ELF64) {
        diag_error_at(a->file, s->line, s->col, "'%s' requires elf64 output",
                      dir);
        return false;
    }
    if (a->pass == 2) {
        return true;
    }
    if (body >= s->n) {
        diag_error_at(a->file, s->line, s->col,
                      "%s requires a list of symbol names", dir);
        return false;
    }
    LangTok *merged = NULL;
    size_t   m = 0;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m)) {
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    bool   ok = split_operands(a, merged, m, 0, s->line, s->col, &slices,
                               &count);
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *t = &merged[slices[k].start];
        if (slices[k].len != 1 || t->kind != LANG_TOK_IDENT) {
            diag_error_at(a->file, t->line, t->col,
                          "%s requires a list of symbol names", dir);
            ok = false;
            break;
        }
        DeclEntry *arr = is_global ? a->global_decls : a->extern_decls;
        size_t    *np = is_global ? &a->n_globals : &a->n_externs;
        size_t    *cap = is_global ? &a->cap_globals : &a->cap_externs;
        if (decl_find(arr, *np, t->text)) {
            continue; /* 重复声明幂等 */
        }
        if (*np == *cap) {
            size_t ncap = *cap ? *cap * 2 : 8;
            arr = (DeclEntry *)xrealloc(arr, ncap * sizeof *arr);
            *cap = ncap;
            if (is_global) {
                a->global_decls = arr;
            } else {
                a->extern_decls = arr;
            }
        }
        arr[*np].name = (char *)xmalloc(strlen(t->text) + 1);
        strcpy(arr[*np].name, t->text);
        arr[*np].line = t->line;
        arr[*np].col = t->col;
        (*np)++;
        if (!is_global) {
            /* extern 即进符号表（SHN_UNDEF），即使从未被引用 */
            LangObjSym *rec = asm_sym_order_append(a, t->text);
            rec->section = -1;
            rec->global = true;
        }
    }
    free(slices);
    lang_toklist_free(merged, m);
    return ok;
}
```

- [ ] **Step 5: 实现第一趟末校验并在语句分发处接线**

```c
/* 第一趟末校验 global/extern 与定义的一致性（设计 3.1 规则 1-3）。 */
static bool asm_validate_decls(Asm *a) {
    for (size_t i = 0; i < a->n_globals; i++) {
        const char *name = a->global_decls[i].name;
        if (decl_find(a->extern_decls, a->n_externs, name)) {
            diag_error_at(a->file, a->global_decls[i].line,
                          a->global_decls[i].col,
                          "symbol '%s' is declared both global and extern",
                          name);
            return false;
        }
        if (!lang_symtab_find(&a->syms, name)) {
            diag_error_at(a->file, a->global_decls[i].line,
                          a->global_decls[i].col,
                          "global symbol '%s' is not defined", name);
            return false;
        }
    }
    for (size_t i = 0; i < a->n_externs; i++) {
        const char *name = a->extern_decls[i].name;
        if (lang_symtab_find(&a->syms, name)) {
            diag_error_at(a->file, a->extern_decls[i].line,
                          a->extern_decls[i].col,
                          "extern symbol '%s' is also defined in this file",
                          name);
            return false;
        }
    }
    return true;
}
```

`asm_stmt`（第 3785 行 is_data_directive 之前）追加两个分发分支：

```c
    if (strcasecmp(head->text, "global") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, true);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "extern") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, false);
        a->seen_stmt = true;
        return ok2;
    }
```

`lang_asm_assemble` 中 pass 1 之后（第 3946 行 `if (ok) {` 块内、`assign_file_off` 之前）插入：

```c
        ok = asm_validate_decls(&a);
```

并把 global 集合应用到 sym_order（校验通过后）：

```c
    if (ok) {
        /* global 声明应用到出现序符号 */
        for (size_t i = 0; i < a.n_globals; i++) {
            for (size_t k = 0; k < a.n_sym_order; k++) {
                if (strcmp(a.sym_order[k].name, a.global_decls[i].name) == 0) {
                    a.sym_order[k].global = true;
                    break;
                }
            }
        }
        assign_file_off(&a);
        ...
```

- [ ] **Step 6: 构建并运行测试**

`cmake --build build --config Debug` 后：

```bash
ctest -R "test_lang_obj|test_lang_asm" --output-on-failure
```

预期：`test_lang_obj` 全部通过；`test_lang_asm` 不回归。随后全量 ctest。

- [ ] **Step 7: 提交**

```bash
git add src/lang_asm.c tests/unit/test_lang_obj.c
git commit -m "P9: 新增 global/extern 语句与第一趟末一致性校验"
```

---

### Task 5: 节属性（section name(...)）与 nobits 行为

**Files:**
- Modify: `src/lang_asm.c`、`tests/unit/test_lang_obj.c`

**Interfaces:**
- Consumes: Task 3 的 finalize 通路（Section 属性字段）、Task 4 的 harness
- Produces: `Section` 新增字段 `LangSecType type; uint32_t flags; uint64_t attr_align; uint64_t max_align; bool attrs_declared;`、`sec_default_attrs`、错误信息：
  - `section attributes require elf64 output`
  - `unterminated section attribute list`
  - `unknown section attribute '%s'`
  - `duplicate section attribute '%s'`
  - `section type attributes 'progbits' and 'nobits' are mutually exclusive`
  - `section align must be a positive power of two`
  - `section '%s' attributes already declared`
  - `unexpected token after section attributes`
  - `cannot emit data in nobits section '%s'`（D10）

- [ ] **Step 1: 写失败测试**

```c
/* ---------- 节属性与 nobits ---------- */

static void test_section_attrs(void) {
    /* 默认属性（D5） */
    LangObj obj;
    elf64_ok("section .text\nnop\n"
             "section .data\ndb 1\n"
             "section .bss\nresb 8\n"
             "section .rodata\ndb 2\n",
             &obj);
    CHECK_I64(obj.n_secs, 4);
    CHECK(obj.secs[0].type == LANG_SEC_PROGBITS);
    CHECK_I64(obj.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
    CHECK_I64(obj.secs[1].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
    CHECK(obj.secs[2].type == LANG_SEC_NOBITS);
    CHECK_I64(obj.secs[2].flags, ELF64_SHF_ALLOC | ELF64_SHF_WRITE);
    CHECK_I64(obj.secs[2].size, 8);
    CHECK_I64(obj.secs[2].bytes.len, 0); /* nobits：resb 不写字节 */
    CHECK_I64(obj.secs[3].flags, ELF64_SHF_ALLOC);

    /* 显式属性独立覆盖默认 */
    LangObj obj2;
    elf64_ok("section .text(exec, write, align=16)\n"
             "section .bss(progbits)\nresb 4\n"
             "section .data(nobits, exec)\n",
             &obj2);
    CHECK_I64(obj2.secs[0].flags,
              ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR | ELF64_SHF_WRITE);
    CHECK_I64(obj2.secs[0].align, 16);
    CHECK(obj2.secs[1].type == LANG_SEC_PROGBITS);
    CHECK_I64(obj2.secs[1].bytes.len, 4); /* progbits：resb 写零 */
    CHECK_I64(obj2.secs[1].bytes.data[0], 0);
    CHECK(obj2.secs[2].type == LANG_SEC_NOBITS);
    CHECK_I64(obj2.secs[2].flags,
              ELF64_SHF_ALLOC | ELF64_SHF_WRITE | ELF64_SHF_EXECINSTR);

    /* 节内 align 计入 sh_addralign */
    LangObj obj3;
    elf64_ok("section .text\nalign 64\nnop\n", &obj3);
    CHECK_I64(obj3.secs[0].align, 64);

    /* 隐式默认节即 .text */
    LangObj obj4;
    elf64_ok("nop\n", &obj4);
    CHECK_I64(obj4.n_secs, 1);
    CHECK_STR(obj4.secs[0].name, ".text");
    CHECK_I64(obj4.secs[0].flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);

    /* 属性只在首次出现时声明；重开不带属性 = 纯切换 */
    LangObj obj5;
    elf64_ok("section .text\ndb 1\nsection .data\ndb 2\nsection .text\ndb 3\n",
             &obj5);
    CHECK_I64(obj5.n_secs, 2);
    CHECK_I64(obj5.secs[0].bytes.len, 2);
    lang_obj_free(&obj);
    lang_obj_free(&obj2);
    lang_obj_free(&obj3);
    lang_obj_free(&obj4);
    lang_obj_free(&obj5);
}

static void test_section_attr_errors(void) {
    /* bin 模式报错 */
    LangObj obj;
    bool ok = asm_obj("section .text(exec)\nnop\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);

    /* 重开已有节再写属性 */
    elf64_fail("section .text\nsection .text(exec)\n");
    /* 未知属性 */
    elf64_fail("section .text(frobnicate)\n");
    /* 重复属性 */
    elf64_fail("section .text(exec, exec)\n");
    /* progbits/nobits 互斥 */
    elf64_fail("section .text(progbits, nobits)\n");
    /* align 非 2 的幂 */
    elf64_fail("section .text(align=3)\n");
    elf64_fail("section .text(align=0)\n");
    /* 属性表未闭合 */
    elf64_fail("section .text(exec\n");
    /* 属性后有多余记号 */
    elf64_fail("section .text(exec) nop\n");
    /* D10：nobits 节内数据报错 */
    elf64_fail("section .bss\ndb 1\n");
    elf64_fail("section .bss\nnop\n");
}

static void run_tests(void) {
    ...
    test_section_attrs();
    test_section_attr_errors();
}
```

- [ ] **Step 2: 确认测试失败**

预期：`section .text(exec)` 报 `unexpected token after section name`；`test_section_attrs` 断言失败。

- [ ] **Step 3: 扩展 Section 与 Asm**

Section 的 P9 字段与 `AsmReloc` 已在 Task 3 声明——**确认存在即可，不再追加字段**。本任务只改 `sec_ensure`（第 116–134 行）的新节初始化：**仅在 elf64 模式**经 `sec_default_attrs` 计算（D5 规则 3：隐式默认节 `.text` 必须带 exec+alloc；bin 模式保持 Task 3 的硬编码 PROGBITS/ALLOC/1，flat binary 行为不变）：

```c
    if (a->format == LANG_FMT_ELF64) {
        LangSecType stype;
        uint32_t    sflags;
        uint64_t    salign;
        sec_default_attrs(name, &stype, &sflags, &salign);
        s->type = stype;
        s->flags = sflags;
        s->attr_align = salign;
    }
    s->max_align = 1;
    s->attrs_declared = false;
```

（`sec_default_attrs` 在本任务 Step 4 定义；`sec_ensure` 位于 `sec_default_attrs` 之前时用前置声明。`asm_section` 的 `idx < 0` 分支仍按解析结果覆盖 `type/flags/attr_align`，行为一致。）

- [ ] **Step 4: 实现 `sec_default_attrs` 与属性解析**

```c
/* 公认默认属性（D5）：.text→exec+alloc、.data→write+alloc、
 * .bss→nobits+write+alloc；其余 alloc/progbits/noexec/nowrite/align=1。 */
static void sec_default_attrs(const char *name, LangSecType *type,
                              uint32_t *flags, uint64_t *align) {
    *type = LANG_SEC_PROGBITS;
    *flags = ELF64_SHF_ALLOC;
    *align = 1;
    if (strcmp(name, ".text") == 0) {
        *flags |= ELF64_SHF_EXECINSTR;
    } else if (strcmp(name, ".data") == 0) {
        *flags |= ELF64_SHF_WRITE;
    } else if (strcmp(name, ".bss") == 0) {
        *type = LANG_SEC_NOBITS;
        *flags |= ELF64_SHF_WRITE;
    }
}

/* 解析单个属性切片：exec/write/alloc/progbits/nobits 或 align=N。 */
static bool parse_sec_attr(Asm *a, const LangTok *v, size_t n,
                           LangSecType *type, uint32_t *flags, uint64_t *align,
                           bool *seen_type, bool *seen_align, bool *seen_exec,
                           bool *seen_write, bool *seen_alloc, int line,
                           int col) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const char *t = v[0].text;
        if (strcasecmp(t, "exec") == 0) {
            if (*seen_exec) {
                goto dup;
            }
            *seen_exec = true;
            *flags |= ELF64_SHF_EXECINSTR;
            return true;
        }
        if (strcasecmp(t, "write") == 0) {
            if (*seen_write) {
                goto dup;
            }
            *seen_write = true;
            *flags |= ELF64_SHF_WRITE;
            return true;
        }
        if (strcasecmp(t, "alloc") == 0) {
            if (*seen_alloc) {
                goto dup;
            }
            *seen_alloc = true;
            *flags |= ELF64_SHF_ALLOC;
            return true;
        }
        if (strcasecmp(t, "progbits") == 0 || strcasecmp(t, "nobits") == 0) {
            if (*seen_type) {
                diag_error_at(a->file, line, col,
                              "section type attributes 'progbits' and "
                              "'nobits' are mutually exclusive");
                return false;
            }
            *seen_type = true;
            *type = strcasecmp(t, "progbits") == 0 ? LANG_SEC_PROGBITS
                                                   : LANG_SEC_NOBITS;
            return true;
        }
        diag_error_at(a->file, line, col, "unknown section attribute '%s'",
                      v[0].text);
        return false;
    }
    if (n == 3 && v[0].kind == LANG_TOK_IDENT &&
        strcasecmp(v[0].text, "align") == 0 && is_punct(&v[1], "=") &&
        v[2].kind == LANG_TOK_NUMBER) {
        if (*seen_align) {
            goto dup;
        }
        int64_t av;
        if (!lang_parse_int(v[2].text, &av) || av <= 0 || (av & (av - 1)) != 0) {
            diag_error_at(a->file, line, col,
                          "section align must be a positive power of two");
            return false;
        }
        *seen_align = true;
        *align = (uint64_t)av;
        return true;
    }
    diag_error_at(a->file, line, col, "unknown section attribute");
    return false;
dup:
    diag_error_at(a->file, line, col, "duplicate section attribute '%s'",
                  v[0].text);
    return false;
}
```

- [ ] **Step 5: 重写 `asm_section`**

```c
static bool asm_section(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    char           namebuf[256];
    const char    *name = NULL;

    if (body < n && v[body].kind == LANG_TOK_IDENT) {
        name = v[body].text;
        body++;
    } else if (body + 1 < n && is_punct(&v[body], ".") &&
               v[body + 1].kind == LANG_TOK_IDENT) {
        snprintf(namebuf, sizeof namebuf, ".%s", v[body + 1].text);
        name = namebuf;
        body += 2;
    } else {
        diag_error_at(a->file, s->line, s->col, "section requires a name");
        return false;
    }

    LangSecType atype;
    uint32_t    aflags;
    uint64_t    aalign;
    sec_default_attrs(name, &atype, &aflags, &aalign);
    bool has_attrs = body < n && is_punct(&v[body], "(");
    if (has_attrs) {
        if (a->format != LANG_FMT_ELF64) {
            diag_error_at(a->file, s->line, s->col,
                          "section attributes require elf64 output");
            return false;
        }
        size_t close = body + 1;
        int    depth = 1;
        for (; close < n; close++) {
            if (is_punct(&v[close], "(")) {
                depth++;
            } else if (is_punct(&v[close], ")")) {
                if (--depth == 0) {
                    break;
                }
            }
        }
        if (close == n) {
            diag_error_at(a->file, s->line, s->col,
                          "unterminated section attribute list");
            return false;
        }
        Slice *slices = NULL;
        size_t count = 0;
        if (!split_operands(a, v, close, body + 1, s->line, s->col, &slices,
                            &count)) {
            return false;
        }
        bool seen_type = false, seen_align = false;
        bool seen_exec = false, seen_write = false, seen_alloc = false;
        bool ok = true;
        for (size_t k = 0; ok && k < count; k++) {
            ok = parse_sec_attr(a, v + slices[k].start, slices[k].len, &atype,
                                &aflags, &aalign, &seen_type, &seen_align,
                                &seen_exec, &seen_write, &seen_alloc, s->line,
                                s->col);
        }
        free(slices);
        if (!ok) {
            return false;
        }
        if (close + 1 != n) {
            diag_error_at(a->file, v[close + 1].line, v[close + 1].col,
                          "unexpected token after section attributes");
            return false;
        }
    } else if (body != n) {
        diag_error_at(a->file, v[body].line, v[body].col,
                      "unexpected token after section name");
        return false;
    }

    int idx = sec_find(a, name);
    if (idx < 0) {
        idx = sec_ensure(a, name);
        if (a->format == LANG_FMT_ELF64) {
            /* 节属性（含默认）只在 elf64 模式存在；bin 模式保持
             * Task 3 的 PROGBITS/ALLOC/1 初始化（flat binary 行为不变） */
            a->secs[idx].type = atype;
            a->secs[idx].flags = aflags;
            a->secs[idx].attr_align = aalign;
        }
        a->secs[idx].attrs_declared = has_attrs;
    } else if (has_attrs && a->pass == 1) {
        /* 只在第一趟报错：第二趟重开同一 Asm 实例时，创建节的首次
         * 声明也会命中 idx >= 0 */
        diag_error_at(a->file, s->line, s->col,
                      "section '%s' attributes already declared", name);
        return false;
    }
    a->cur = idx;
    return true;
}
```

- [ ] **Step 6: nobits 行为（resb/align/数据）**

（注：`sec_ensure` 的默认属性初始化同样只应在 elf64 模式应用；bin 模式沿用 Task 3 的硬编码初始化。asm_res/asm_align/check_nobits_write 的 `type != LANG_SEC_NOBITS` 条件由此自动成为 elf64 专属，无需再加格式判断。）

`asm_res`（第 3434 行）：

```c
    } else if (total > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, 0, total);
    }
```

`asm_align`：`int sec = sec_current(a);` 之后追加 max_align 记录，填充写出加 nobits 判断：

```c
    int      sec = sec_current(a);
    if (n > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)n;
    }
    ...
    if (a->pass == 1) {
        a->secs[sec].size += pad;
    } else if (pad > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, (unsigned char)fill, pad);
    }
```

新增 D10 检查并在三个产字节处接线：

```c
/* nobits 节不允许产生文件字节（D10；resb/align 填充除外，已特殊处理）。 */
static bool check_nobits_write(Asm *a, int line, int col) {
    if (a->pass == 2 && a->secs[a->cur].type == LANG_SEC_NOBITS) {
        diag_error_at(a->file, line, col,
                      "cannot emit data in nobits section '%s'",
                      a->secs[a->cur].name);
        return false;
    }
    return true;
}
```

- `asm_data` 开头（`int sec = sec_current(a);` 后）：`if (!check_nobits_write(a, s->line, s->col)) { free(slices); return false; }`
- `asm_float_data` 同样位置加同一检查。
- `asm_stmt` 指令分支（第 3835 行 `int sec = sec_current(a);` 后）：`if (!check_nobits_write(a, s->line, s->col)) { return false; }`

- [ ] **Step 7: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期：`test_lang_obj` 新用例通过，全量不回归。

- [ ] **Step 8: 提交**

```bash
git add src/lang_asm.c tests/unit/test_lang_obj.c
git commit -m "P9: 新增节属性语法（section name(...)）与 nobits 节行为"
```

---

### Task 6: ELF64 writer

> **实施记录（2026-11-10，审查通过）：** 下方草稿代码/测试算术存在 4 处计划 bug，实现时按本任务"布局规则"块修正（实现见 commit 298d8c2）：(1) strtab 不得为 NULL 符号重复追加空名；(2) shstrtab 尾缀 `.symtab\0.strtab\0.shstrtab\0` = 26 字节（草稿 29 误）；(3) rela 节名经 `sbuf_puts(".rela")+节名+putc('\0')` 拼接；(4) 手构 golden 的 sh_info = 首个 GLOBAL 下标 = 2（草稿断言 3 误）。Step 5 的 CLI readelf 检查时序有误（`-f` 在 Task 10、重定位在 Task 7），实施时以 harness 版验证替代，端到端在 Task 10/11 复验。**布局规则块为权威，代码与测试均以规则为准。**

**Files:**
- Modify: `src/lang_obj.h`（声明 `lang_obj_write_elf64`）、`src/lang_obj.c`（实现）、`tests/unit/test_lang_obj.c`

**Interfaces:**
- Consumes: Task 2 的 IR 与 ELF 结构、Task 5 的节属性
- Produces: `bool lang_obj_write_elf64(const LangObj *obj, SBuf *out);`（当前实现不失败，保留失败通道）

**布局规则（golden 依据，实现与测试共用）：**

1. 节下标：用户节 1..n_secs（含空节与 nobits 节，全部输出）；`.rela.<name>` 紧随对应节，仅 `n_relocs > 0` 时输出；`.symtab` = 1+n_secs+n_rela；`.strtab`、`.shstrtab` 紧随其后；`e_shstrndx` = 最后一个。
2. 文件偏移：ELF header 64 字节起；用户节数据按序排放，`sh_offset = align_up(cur, sh_addralign)`（`sh_addralign = max(属性 align, 节内 align 最大值)`，PROGBITS 且有内容时前进 `bytes.len`；NOBITS 不前进；`size == 0` 的节 `sh_offset = 0`）；`.rela.*`、`.symtab` 按 8 对齐；`.strtab`/`.shstrtab` 1 对齐；`e_shoff = align_up(cur, 8)`。
3. ehdr：`e_ident = {0x7F,'E','L','F',2,1,1,0,0..}`，`e_type=ET_REL`，`e_machine=EM_X86_64`，`e_version=1`，`e_entry=0`，`e_phoff=0`，`e_flags=0`，`e_ehsize=64`，`e_phentsize=0`，`e_phnum=0`，`e_shentsize=64`。
4. symtab：`st_name` 指向 strtab（`"\0"` + 符号名依次追加，不去重）；`st_info = (global?1:0)<<4 | (section_sym?3:0)`；`st_other=0`；`st_shndx = section+1`（UNDEF 为 0）；`st_value = offset`；`st_size = 0`。`sh_info = 首个 GLOBAL 符号下标`（无 GLOBAL 时 = n_syms）。`sh_link = strtab 下标`，`sh_entsize = 24`。
5. rela：`r_offset = 节内偏移`，`r_info = (uint64_t)sym << 32 | type`，`r_addend`。`sh_link = symtab 下标`，`sh_info = 目标节下标`，`sh_entsize = 24`，`sh_type = SHT_RELA`。
6. shstrtab：`"\0"` + 按节下标顺序的全部节名（NULL 节为空名；rela 节名为 `.rela.<name>`）。
7. shdr：`sh_addr = 0`；`sh_type` 映射 `PROGBITS→1/NOBITS→8`；`sh_flags` 即 `LangObjSection.flags`；`sh_addralign`：strtab/shstrtab 为 1、其余为各自值；NULL 节全零。

- [ ] **Step 1: 写失败测试（结构性解析断言 + 手构 IR 全字节 golden）**

`test_lang_obj.c` 追加小端读取助手与解析助手：

```c
static uint16_t rd_u16(const unsigned char *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t rd_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static uint64_t rd_u64(const unsigned char *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | p[i];
    }
    return v;
}

/* 从 ELF 映像读取第 i 个节头。 */
static Elf64Shdr read_shdr(const unsigned char *img, uint64_t shoff, int i) {
    Elf64Shdr h;
    const unsigned char *p = img + shoff + (uint64_t)i * 64;
    h.sh_name = rd_u32(p + 0);
    h.sh_type = rd_u32(p + 4);
    h.sh_flags = rd_u64(p + 8);
    h.sh_addr = rd_u64(p + 16);
    h.sh_offset = rd_u64(p + 24);
    h.sh_size = rd_u64(p + 32);
    h.sh_link = rd_u32(p + 40);
    h.sh_info = rd_u32(p + 44);
    h.sh_addralign = rd_u64(p + 48);
    h.sh_entsize = rd_u64(p + 56);
    return h;
}

static void test_elf64_writer_minimal(void) {
    LangObj obj;
    elf64_ok("nop\n", &obj); /* 单节 .text，1 字节 0x90，无符号无重定位 */
    SBuf out;
    sbuf_init(&out);
    lang_obj_write_elf64(&obj, &out);
    const unsigned char *p = (const unsigned char *)out.data;

    /* ehdr */
    CHECK_I64(out.len, 480); /* 64 + 1 + 24*2 + 7 + 33 + 5*64 对齐后 */
    CHECK(p[0] == 0x7F && p[1] == 'E' && p[2] == 'L' && p[3] == 'F');
    CHECK_I64(p[4], 2); /* ELFCLASS64 */
    CHECK_I64(p[5], 1); /* LSB */
    CHECK_I64(p[6], 1); /* EV_CURRENT */
    CHECK_I64(rd_u16(p + 16), ELF64_ET_REL);
    CHECK_I64(rd_u16(p + 18), ELF64_EM_X86_64);
    CHECK_I64(rd_u64(p + 24), 0); /* e_entry */
    CHECK_I64(rd_u64(p + 32), 0); /* e_phoff */
    CHECK_I64(rd_u64(p + 40), 160); /* e_shoff：64+1=65 → symtab@72+48=120
                                     * → strtab 7B → shstrtab 33B → 160 */
    CHECK_I64(rd_u16(p + 52), 64); /* e_ehsize */
    CHECK_I64(rd_u16(p + 58), 64); /* e_shentsize */
    CHECK_I64(rd_u16(p + 60), 5); /* e_shnum */
    CHECK_I64(rd_u16(p + 62), 4); /* e_shstrndx */

    Elf64Shdr h1 = read_shdr(p, 160, 1); /* .text */
    CHECK_I64(h1.sh_type, ELF64_SHT_PROGBITS);
    CHECK_I64(h1.sh_flags, ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR);
    CHECK_I64(h1.sh_offset, 64);
    CHECK_I64(h1.sh_size, 1);
    CHECK_I64(h1.sh_addralign, 1);
    CHECK_I64(p[64], 0x90);

    Elf64Shdr h2 = read_shdr(p, 160, 2); /* .symtab */
    CHECK_I64(h2.sh_type, ELF64_SHT_SYMTAB);
    CHECK_I64(h2.sh_offset, 72);
    CHECK_I64(h2.sh_size, 48); /* 2 项 */
    CHECK_I64(h2.sh_link, 3); /* strtab */
    CHECK_I64(h2.sh_info, 2); /* 无 GLOBAL：= n_syms */
    CHECK_I64(h2.sh_entsize, 24);
    /* 符号 [1] = .text 节符号 */
    const unsigned char *sym1 = p + 72 + 24;
    CHECK_I64(rd_u32(sym1), 1); /* st_name：strtab 中 ".text" */
    CHECK_I64(sym1[4], 3); /* STB_LOCAL|STT_SECTION */
    CHECK_I64(rd_u16(sym1 + 6), 1); /* st_shndx */
    CHECK_I64(rd_u64(sym1 + 8), 0); /* st_value */

    Elf64Shdr h4 = read_shdr(p, 160, 4); /* .shstrtab */
    CHECK_I64(h4.sh_type, ELF64_SHT_STRTAB);
    /* shstrtab 内容：\0.text\0.symtab\0.strtab\0.shstrtab\0 */
    const unsigned char *shstr = p + h4.sh_offset;
    CHECK_STR((const char *)shstr + 1, ".text");
    CHECK_STR((const char *)shstr + 7, ".symtab");
    CHECK_STR((const char *)shstr + 15, ".strtab");
    CHECK_STR((const char *)shstr + 23, ".shstrtab");
    /* 节头 sh_name 指向正确偏移 */
    CHECK_I64(h1.sh_name, 1);
    CHECK_I64(h2.sh_name, 7);
    CHECK_I64(read_shdr(p, 160, 3).sh_name, 15);
    CHECK_I64(h4.sh_name, 23);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_elf64_writer_handbuilt_golden(void) {
    /* 手构 IR：一节 3 字节 + 一条 R_X86_64_64 重定位 + 用户符号，
     * 对最终字节做全量 golden（布局确定，可精确断言）。 */
    LangObj obj;
    lang_obj_init(&obj);
    int s0 = lang_obj_add_section(&obj, ".text");
    obj.secs[s0].size = 3;
    sbuf_putn(&obj.secs[s0].bytes, "\x00\x00\x00", 3);
    lang_obj_add_reloc(&obj, s0, 0, LANG_R_X86_64_64, 0, 2);
    lang_obj_add_sym(&obj, "", -1, 0, false, false);
    lang_obj_add_sym(&obj, ".text", 0, 0, false, true);
    lang_obj_add_sym(&obj, "foo", 0, 0, true, false); /* GLOBAL */

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_elf64(&obj, &out);
    /* 布局：64 | .text 3B | .rela.text@72(24B) | .symtab@96(3×24=72B) |
     * strtab 11B("\0.text\0foo\0") | shstrtab 44B | 6×64 shdr |
     * shoff = align8(64+3+24+72+11+44=218) = 224 → 总长 608 */
    CHECK_I64(out.len, 608);
    const unsigned char *p = (const unsigned char *)out.data;
    CHECK_I64(rd_u64(p + 40), 224); /* e_shoff */
    CHECK_I64(rd_u16(p + 60), 6); /* e_shnum */
    CHECK_I64(rd_u16(p + 62), 5); /* e_shstrndx */

    Elf64Shdr hr = read_shdr(p, 224, 2); /* .rela.text */
    CHECK_I64(hr.sh_type, ELF64_SHT_RELA);
    CHECK_I64(hr.sh_offset, 72);
    CHECK_I64(hr.sh_size, 24);
    CHECK_I64(hr.sh_link, 3); /* symtab */
    CHECK_I64(hr.sh_info, 1); /* 目标节 .text */
    CHECK_I64(rd_u64(p + 72), 0); /* r_offset */
    CHECK_I64(rd_u64(p + 80), ((uint64_t)2 << 32) | LANG_R_X86_64_64);
    CHECK_I64((int64_t)rd_u64(p + 88), 0); /* r_addend */

    Elf64Shdr hs = read_shdr(p, 224, 3); /* .symtab */
    CHECK_I64(hs.sh_info, 3); /* 首个 GLOBAL 下标（NULL+节符号+foo） */
    /* foo：st_name=5（strtab "\0.text\0foo\0"），GLOBAL|NOTYPE，shndx=1 */
    const unsigned char *sym2 = p + hs.sh_offset + 2 * 24;
    CHECK_I64(rd_u32(sym2), 7);
    CHECK_I64(sym2[4], (ELF64_STB_GLOBAL << 4) | ELF64_STT_NOTYPE);
    CHECK_I64(rd_u16(sym2 + 6), 1);
    sbuf_free(&out);
    lang_obj_free(&obj);
}
```

（`run_tests` 中追加两个新用例。）

- [ ] **Step 2: 确认测试失败**

预期：`lang_obj_write_elf64` 未定义（链接失败）。

- [ ] **Step 3: 实现 `lang_obj_write_elf64`**

`lang_obj.h` 追加声明：

```c
/* ELF64 ET_REL 目标文件（docs/design-object-files.md 第 5 节）。
 * 节布局：NULL → 用户节按首现顺序 → .rela.<name> 紧随对应节 →
 * .symtab → .strtab → .shstrtab。失败经 diag 上报并返回 false
 * （当前实现不会失败；保留失败通道）。 */
bool lang_obj_write_elf64(const LangObj *obj, SBuf *out);
```

`lang_obj.c` 追加（小端写出助手 + 布局实现）：

```c
/* ---------------- 小端写出 ---------------- */

static void put_u8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(v & 0xFF));
}
static void put_u16(SBuf *b, unsigned v) {
    put_u8(b, v);
    put_u8(b, v >> 8);
}
static void put_u32(SBuf *b, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        put_u8(b, (unsigned)(v >> (8 * i)));
    }
}
static void put_u64(SBuf *b, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        put_u8(b, (unsigned)(v >> (8 * i)));
    }
}

static uint64_t align_up(uint64_t v, uint64_t a) {
    return (v + a - 1) / a * a;
}

/* ---------------- ELF64 writer ---------------- */

bool lang_obj_write_elf64(const LangObj *obj, SBuf *out) {
    size_t n_secs = obj->n_secs;
    size_t n_rela = 0;
    size_t i;

    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs > 0) {
            n_rela++;
        }
    }
    size_t symtab_idx = 1 + n_secs + n_rela;
    size_t strtab_idx = symtab_idx + 1;
    size_t shstrtab_idx = strtab_idx + 1;
    size_t n_sh = shstrtab_idx + 1;

    /* 1. 布局：节数据偏移 */
    uint64_t *data_off = (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *data_off);
    uint64_t off = 64;
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        uint64_t a = s->align >= 1 ? s->align : 1;
        if (s->size > 0) {
            off = align_up(off, a);
            data_off[i] = off;
        } else {
            data_off[i] = 0;
        }
        if (s->type == LANG_SEC_PROGBITS) {
            off += s->bytes.len;
        }
    }
    /* .rela.* */
    uint64_t *rela_off = (uint64_t *)xmalloc((n_secs ? n_secs : 1) * sizeof *rela_off);
    for (i = 0; i < n_secs; i++) {
        if (obj->secs[i].n_relocs == 0) {
            continue;
        }
        off = align_up(off, 8);
        rela_off[i] = off;
        off += obj->secs[i].n_relocs * 24;
    }
    /* .symtab / .strtab / .shstrtab */
    uint64_t symtab_off = align_up(off, 8);
    off = symtab_off + obj->n_syms * 24;
    uint64_t strtab_off = off;
    /* strtab 大小：1 + Σ(strlen(name)+1) */
    uint64_t strtab_len = 1;
    for (i = 0; i < obj->n_syms; i++) {
        strtab_len += strlen(obj->syms[i].name) + 1;
    }
    off += strtab_len;
    uint64_t shstrtab_off = off;
    /* shstrtab 大小：1 + Σ(节名长度+1)，含 NULL 与 rela 节 */
    uint64_t shstrtab_len = 1;
    for (i = 0; i < n_secs; i++) {
        shstrtab_len += strlen(obj->secs[i].name) + 1;
        if (obj->secs[i].n_relocs > 0) {
            shstrtab_len += 6 + strlen(obj->secs[i].name) + 1; /* ".rela." */
        }
    }
    shstrtab_len += 8 + 1 + 8 + 1 + 10 + 1; /* .symtab .strtab .shstrtab */
    off += shstrtab_len;
    uint64_t shoff = align_up(off, 8);

    /* 2. 节名在 shstrtab 中的偏移（按 shstrtab 追加顺序扫描） */
    uint32_t *name_off = (uint32_t *)xmalloc(n_sh * sizeof *name_off);
    name_off[0] = 0;
    {
        uint32_t no = 1;
        size_t   r = 0;
        for (i = 0; i < n_secs; i++) {
            name_off[1 + i] = no;
            no += (uint32_t)strlen(obj->secs[i].name) + 1;
            if (obj->secs[i].n_relocs > 0) {
                name_off[1 + n_secs + r] = no;
                no += (uint32_t)(6 + strlen(obj->secs[i].name) + 1);
                r++;
            }
        }
        name_off[symtab_idx] = no;
        no += 8;
        name_off[strtab_idx] = no;
        no += 8;
        name_off[shstrtab_idx] = no;
    }

    /* 3. ELF header */
    put_u8(out, 0x7F);
    sbuf_puts(out, "ELF");
    put_u8(out, ELF64_ELFCLASS64);
    put_u8(out, ELF64_ELFDATA2LSB);
    put_u8(out, ELF64_EV_CURRENT);
    put_u8(out, 0); /* EI_OSABI */
    for (int k = 0; k < 8; k++) {
        put_u8(out, 0); /* EI_ABIVERSION + padding */
    }
    put_u16(out, ELF64_ET_REL);
    put_u16(out, ELF64_EM_X86_64);
    put_u32(out, 1); /* e_version */
    put_u64(out, 0); /* e_entry */
    put_u64(out, 0); /* e_phoff */
    put_u64(out, shoff);
    put_u32(out, 0); /* e_flags */
    put_u16(out, 64); /* e_ehsize */
    put_u16(out, 0); /* e_phentsize */
    put_u16(out, 0); /* e_phnum */
    put_u16(out, 64); /* e_shentsize */
    put_u16(out, (unsigned)n_sh);
    put_u16(out, (unsigned)shstrtab_idx);

    /* 4. 节数据 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_PROGBITS && s->size > 0) {
            while (out->len < data_off[i]) {
                put_u8(out, 0);
            }
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
    }
    /* .rela.* 数据 */
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->n_relocs == 0) {
            continue;
        }
        while (out->len < rela_off[i]) {
            put_u8(out, 0);
        }
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LangObjReloc *rel = &s->relocs[r];
            put_u64(out, rel->offset);
            put_u64(out, ((uint64_t)rel->sym << 32) | rel->type);
            put_u64(out, (uint64_t)rel->addend);
        }
    }
    /* .symtab */
    while (out->len < symtab_off) {
        put_u8(out, 0);
    }
    {
        uint32_t no = 0;
        for (i = 0; i < obj->n_syms; i++) {
            const LangObjSym *s = &obj->syms[i];
            put_u32(out, no);
            put_u8(out, (unsigned)((s->global ? ELF64_STB_GLOBAL
                                             : ELF64_STB_LOCAL)
                                       << 4) |
                            (s->section_sym ? ELF64_STT_SECTION
                                            : ELF64_STT_NOTYPE));
            put_u8(out, 0); /* st_other */
            put_u16(out, s->section < 0 ? 0 : (unsigned)(s->section + 1));
            put_u64(out, s->offset);
            put_u64(out, 0); /* st_size */
            no += (uint32_t)strlen(s->name) + 1;
        }
    }
    /* .strtab */
    sbuf_putc(out, '\0');
    for (i = 0; i < obj->n_syms; i++) {
        sbuf_puts(out, obj->syms[i].name);
        sbuf_putc(out, '\0');
    }
    /* .shstrtab */
    sbuf_putc(out, '\0');
    for (i = 0; i < n_secs; i++) {
        sbuf_puts(out, obj->secs[i].name);
        sbuf_putc(out, '\0');
        if (obj->secs[i].n_relocs > 0) {
            sbuf_puts(out, ".rela.");
            sbuf_puts(out, obj->secs[i].name);
            sbuf_putc(out, '\0');
        }
    }
    sbuf_puts(out, ".symtab\0.strtab\0.shstrtab\0");

    /* 5. 节头表 */
    while (out->len < shoff) {
        put_u8(out, 0);
    }
    /* [0] NULL */
    for (int k = 0; k < 64; k++) {
        put_u8(out, 0);
    }
    for (i = 0; i < n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        put_u32(out, name_off[1 + i]);
        put_u32(out, s->type == LANG_SEC_NOBITS ? ELF64_SHT_NOBITS
                                                : ELF64_SHT_PROGBITS);
        put_u64(out, s->flags);
        put_u64(out, 0); /* sh_addr */
        put_u64(out, data_off[i]);
        put_u64(out, s->size);
        put_u32(out, 0); /* sh_link */
        put_u32(out, 0); /* sh_info */
        put_u64(out, s->align >= 1 ? s->align : 1);
        put_u64(out, 0); /* sh_entsize */
    }
    {
        size_t r = 0;
        for (i = 0; i < n_secs; i++) {
            if (obj->secs[i].n_relocs == 0) {
                continue;
            }
            put_u32(out, name_off[1 + n_secs + r]);
            put_u32(out, ELF64_SHT_RELA);
            put_u64(out, 0); /* sh_flags */
            put_u64(out, 0); /* sh_addr */
            put_u64(out, rela_off[i]);
            put_u64(out, obj->secs[i].n_relocs * 24);
            put_u32(out, (uint32_t)symtab_idx);
            put_u32(out, (uint32_t)(1 + i));
            put_u64(out, 8);
            put_u64(out, 24);
            r++;
        }
    }
    /* .symtab shdr */
    {
        put_u32(out, name_off[symtab_idx]);
        put_u32(out, ELF64_SHT_SYMTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, symtab_off);
        put_u64(out, obj->n_syms * 24);
        put_u32(out, (uint32_t)strtab_idx);
        /* sh_info = 首个 GLOBAL 符号下标；无 GLOBAL 时 = n_syms */
        uint32_t first_global = (uint32_t)obj->n_syms;
        for (i = 0; i < obj->n_syms; i++) {
            if (obj->syms[i].global) {
                first_global = (uint32_t)i;
                break;
            }
        }
        put_u32(out, first_global);
        put_u64(out, 8);
        put_u64(out, 24);
    }
    /* .strtab / .shstrtab shdr */
    {
        put_u32(out, name_off[strtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, strtab_off);
        put_u64(out, strtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u64(out, 1);
        put_u64(out, 0);
    }
    {
        put_u32(out, name_off[shstrtab_idx]);
        put_u32(out, ELF64_SHT_STRTAB);
        put_u64(out, 0);
        put_u64(out, 0);
        put_u64(out, shstrtab_off);
        put_u64(out, shstrtab_len);
        put_u32(out, 0);
        put_u32(out, 0);
        put_u64(out, 1);
        put_u64(out, 0);
    }

    free(data_off);
    free(rela_off);
    free(name_off);
    return true;
}
```

实现注意：`.symtab` 符号表项中 `st_name` 偏移与写入符号名的顺序必须与 strtab 追加顺序一致（先按符号顺序计算 `no`，再按同序写 strtab——上码已保证）。

- [ ] **Step 4: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure -R test_lang_obj
```

预期：`test_lang_obj` 全部通过。

- [ ] **Step 5: readelf 交叉核对（人工步骤，必须执行）**

```bash
# 生成一个样例目标文件
build/bin/Debug/tatum.exe --frontend=lang --format=elf64 -o /tmp/sample.o \
  <(printf 'global _start\nextern ext\nsection .text\n_start: nop\ncall ext\nsection .data\ndq _start\n')
"C:/Users/marcv/Tools/msys64/usr/bin/readelf.exe" -h -S -s -r /tmp/sample.o
```

核对：`Type: REL`、`Machine: Advanced Micro Devices X86-64`、节名/类型/旗标/对齐正确、符号绑定与 shndx 正确、重定位类型/加数正确、无 readelf 报错或警告。

- [ ] **Step 6: 提交**

```bash
git add src/lang_obj.h src/lang_obj.c tests/unit/test_lang_obj.c
git commit -m "P9: 实现 ELF64 ET_REL writer（节/符号/重定位/字符串表）"
```

---

### Task 7: 数据伪指令与 `$` 的重定位

**Files:**
- Modify: `src/lang_asm.c`、`tests/unit/test_lang_obj.c`

**Interfaces:**
- Consumes: Task 6 的 writer（端到端 golden 用）、Task 3 的 reloc 存储位置
- Produces（后续任务复用）：
  - `typedef struct { uint32_t offset; uint32_t type; int64_t addend; char *name; int sec_idx; } AsmReloc;`（`sec_idx == -1` 为普通/外部符号；`>= 0` 为第 sec_idx 节的 SECTION 符号）
  - `Section` 追加 `AsmReloc *relocs; size_t n_relocs, cap_relocs;`
  - `static void reloc_add(Asm *a, int sec, uint32_t off, uint32_t type, const char *name, int sec_idx, int64_t addend);`
  - `typedef struct { char *name; int64_t coef; int64_t contrib; bool is_section; } SymRef;` 与 `typedef struct { int64_t value; SymRef refs[8]; int n_refs; } SymRefs;`
  - `static bool asm_eval_refs(Asm *a, const LangExpr *e, SymRefs *out);`
  - `static bool eval_write(Asm *a, const LangExpr *e, int64_t *field, bool *has_reloc, const char **name, int *sec_idx);`
  - `static uint32_t reloc_type_for_width(int w);`
  - `static bool emit_data_value(Asm *a, const LangExpr *e, int width, const char *dir, int line, int col);`
  - `static void asm_dispose_relocs`（在 asm_dispose 中释放）
  - `asm_finalize_obj` 中启用 Task 3 占位的重定位转换循环体
  - 错误信息：`symbol reference cannot be used with operator '%s'`、`sum of symbol references is not supported`、`symbol difference requires both symbols to be defined in the same section`、`too many symbol references in expression`、`unsupported symbol reference combination`、`symbol reference is not allowed in float/double initializers`

**语义（eval_write 契约，Task 8/9 复用）：**

- 求值模型：符号按 0 参与整数运算；`$` 引用当前节的 SECTION 符号，`contrib` 记录其位置偏移；`IDENT` 先查定义表再查 extern 声明（都没有才报 `undefined symbol`）。
- `field = value + Σ(coef × contrib)`（`IDENT` 的 contrib 恒 0）。
- 合并同名引用后：
  - 0 个符号 → 纯常量，`has_reloc=false`；
  - 1 个符号、coef = ±1 → 重定位（绝对类型加数 = field；PC 类型加数 = field − 4，由调用方决定）；
  - 1 个符号、coef = 0 → 纯常量（如 `sym − sym`）；
  - 1 个符号、|coef| > 1 → `unsupported symbol reference combination`；
  - 2 个符号、coef 为 (+1,−1)：两个都不是 extern/节符号且同节 → 纯常量（`asm_eval` 全量解析，唯一消解语境）；否则 `symbol difference requires both symbols to be defined in the same section`；
  - 2 个符号、其余组合 → `sum of symbol references is not supported`；
  - >2 个 → `too many symbol references in expression`。
- 运算符规则：`+`/`−` 传播引用（减法翻转 rhs 的 coef）；`* / % << >> & | ^ ~ ! == != < <= > >= && ||` 两侧含引用即报 `symbol reference cannot be used with operator '%s'`。

- [ ] **Step 1: 写失败测试**

```c
/* ---------- 数据伪指令与 $ 的重定位 ---------- */

static void test_data_relocs(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "dq ext+8\n"
             "dd ext\n"
             "db ext\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 3);
    const LangObjReloc *r0 = &obj.secs[0].relocs[0];
    CHECK_I64(r0->offset, 0);
    CHECK_I64(r0->type, LANG_R_X86_64_64);
    CHECK_I64(r0->addend, 8);
    CHECK((unsigned char)obj.secs[0].bytes.data[0] == 8);
    CHECK_I64(obj.syms[r0->sym].section, -1); /* extern */
    CHECK(obj.syms[r0->sym].global);

    const LangObjReloc *r1 = &obj.secs[0].relocs[1];
    CHECK_I64(r1->offset, 8);
    CHECK_I64(r1->type, LANG_R_X86_64_32);
    CHECK_I64(r1->addend, 0);
    CHECK_I64(obj.syms[r1->sym].section, -1);

    const LangObjReloc *r2 = &obj.secs[0].relocs[2];
    CHECK_I64(r2->offset, 12);
    CHECK_I64(r2->type, LANG_R_X86_64_8);
    CHECK_I64(r2->addend, 0);
    lang_obj_free(&obj);
}

static void test_dollar_reloc(void) {
    LangObj obj;
    elf64_ok("section .text\n"
             "db 0x90\n"
             "dq $\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    const LangObjReloc *r = &obj.secs[0].relocs[0];
    CHECK_I64(r->offset, 1);
    CHECK_I64(r->type, LANG_R_X86_64_64);
    CHECK_I64(r->addend, 1); /* `$` 的偏移值 */
    CHECK(obj.syms[r->sym].section_sym);
    CHECK_I64(obj.syms[r->sym].section, 0);
    /* 字段字节 = 偏移值 1 */
    CHECK_I64((unsigned char)obj.secs[0].bytes.data[1], 1);
    lang_obj_free(&obj);
}

static void test_same_section_diff(void) {
    LangObj obj;
    elf64_ok("section .text\n"
             "a: nop\n"
             "b: nop\n"
             "dq b - a\n",
             &obj);
    CHECK_I64(obj.secs[0].n_relocs, 0);
    /* 字段 = 1（同节差消解为常量） */
    CHECK_I64((unsigned char)obj.secs[0].bytes.data[2], 1);
    lang_obj_free(&obj);

    /* `$` 与同节标签之差同样消解 */
    LangObj obj2;
    elf64_ok("section .text\na: nop\ndq $ - a\n", &obj2);
    CHECK_I64(obj2.secs[0].n_relocs, 0);
    CHECK_I64((unsigned char)obj2.secs[0].bytes.data[1], 1);
    lang_obj_free(&obj2);
}

static void test_data_reloc_errors(void) {
    /* 跨节差 */
    elf64_fail("section .text\na: nop\nsection .data\ndq a - here\nhere: nop\n");
    /* extern 参与差 */
    elf64_fail("extern e\ndq a - e\na: nop\n");
    /* sym1 + sym2 */
    elf64_fail("a: nop\nb: nop\ndq a + b\n");
    /* 含符号乘除 */
    elf64_fail("extern e\ndq e * 2\n");
    /* float/double 含符号引用 */
    elf64_fail("extern e\nfloat e\n");
    elf64_fail("a: nop\nfloat a\n");
    /* 常量 − sym 按设计表字面：加数 = 常量部分 */
    LangObj obj;
    elf64_ok("extern e\ndq 5 - e\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].addend, 5);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_64);
    lang_obj_free(&obj);
}

static void run_tests(void) {
    ...
    test_data_relocs();
    test_dollar_reloc();
    test_same_section_diff();
    test_data_reloc_errors();
}
```

- [ ] **Step 2: 确认测试失败**

预期：extern 引用报 `undefined symbol 'ext'`（elf64 路径尚未接引用感知求值），各断言失败。

- [ ] **Step 3: 实现 `asm_eval_refs`**

放在 `asm_eval`（第 440 行）之后：

```c
/* 引用感知表达式求值（仅 elf64 使用；eval_write 的底层）。
 * 语义见本任务 Interfaces 的 eval_write 契约。 */
static bool asm_eval_refs(Asm *a, const LangExpr *e, SymRefs *out) {
    memset(out, 0, sizeof *out);
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!lang_parse_int(e->u.text, &out->value)) {
            diag_error_at(a->file, e->line, e->col,
                          "invalid integer literal '%s'", e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_FLOAT:
        diag_error_at(a->file, e->line, e->col,
                      "floating-point literal is only allowed in float/double "
                      "initializers");
        return false;

    case LANG_EXPR_STRING: {
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, &out->value);
    }

    case LANG_EXPR_CURRENT: {
        int      sec = sec_current(a);
        uint64_t off =
            (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        out->refs[0].is_section = true;
        out->refs[0].coef = 1;
        out->refs[0].contrib =
            (int64_t)(a->org_base + a->secs[sec].file_off + off);
        out->n_refs = 1;
        return true;
    }

    case LANG_EXPR_IDENT:
        if (!lang_symtab_find(&a->syms, e->u.text) &&
            !decl_find(a->extern_decls, a->n_externs, e->u.text)) {
            diag_error_at(a->file, e->line, e->col, "undefined symbol '%s'",
                          e->u.text);
            return false;
        }
        out->refs[0].name = e->u.text; /* 借用表达式原文 */
        out->refs[0].coef = 1;
        out->n_refs = 1;
        return true;

    case LANG_EXPR_CALL:
        diag_error_at(a->file, e->line, e->col,
                      "function calls are not supported in assembly operands");
        return false;

    case LANG_EXPR_UNARY: {
        if (!asm_eval_refs(a, e->u.unary.operand, out)) {
            return false;
        }
        const char *op = e->u.unary.op;
        if (strcmp(op, "+") == 0) {
            return true;
        }
        if (strcmp(op, "-") == 0) {
            out->value = (int64_t)(0u - (uint64_t)out->value);
            for (int i = 0; i < out->n_refs; i++) {
                out->refs[i].coef = -out->refs[i].coef;
            }
            return true;
        }
        if (out->n_refs > 0) {
            diag_error_at(a->file, e->line, e->col,
                          "symbol reference cannot be used with operator "
                          "'%s'",
                          op);
            return false;
        }
        return lang_eval_unary(op, out->value, &out->value);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        SymRefs     l, r;

        if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
            if (!asm_eval_refs(a, e->u.binary.lhs, &l)) {
                return false;
            }
            if (l.n_refs > 0) {
                diag_error_at(a->file, e->line, e->col,
                              "symbol reference cannot be used with operator "
                              "'%s'",
                              op);
                return false;
            }
            bool sc = strcmp(op, "&&") == 0 ? l.value == 0 : l.value != 0;
            if (sc) {
                out->value = strcmp(op, "&&") == 0 ? 0 : 1;
                return true;
            }
            if (!asm_eval_refs(a, e->u.binary.rhs, &r)) {
                return false;
            }
            if (r.n_refs > 0) {
                diag_error_at(a->file, e->line, e->col,
                              "symbol reference cannot be used with operator "
                              "'%s'",
                              op);
                return false;
            }
            out->value = r.value != 0 ? 1 : 0;
            return true;
        }

        if (!asm_eval_refs(a, e->u.binary.lhs, &l)) {
            return false;
        }
        if (!asm_eval_refs(a, e->u.binary.rhs, &r)) {
            return false;
        }
        if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0) {
            int64_t rv = r.value;
            if (strcmp(op, "-") == 0) {
                for (int i = 0; i < r.n_refs; i++) {
                    r.refs[i].coef = -r.refs[i].coef;
                }
                rv = (int64_t)(0u - (uint64_t)rv);
            }
            if (l.n_refs + r.n_refs > 8) {
                diag_error_at(a->file, e->line, e->col,
                              "too many symbol references in expression");
                return false;
            }
            out->value = (int64_t)((uint64_t)l.value + (uint64_t)rv);
            memcpy(out->refs, l.refs, (size_t)l.n_refs * sizeof l.refs[0]);
            memcpy(out->refs + l.n_refs, r.refs,
                   (size_t)r.n_refs * sizeof r.refs[0]);
            out->n_refs = l.n_refs + r.n_refs;
            return true;
        }
        if (l.n_refs > 0 || r.n_refs > 0) {
            diag_error_at(a->file, e->line, e->col,
                          "symbol reference cannot be used with operator "
                          "'%s'",
                          op);
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l.value,
                                r.value, &out->value);
    }
    }
    diag_error_at(a->file, e->line, e->col, "unsupported expression");
    return false;
}
```

- [ ] **Step 4: 实现 `eval_write` 与重定位记录**

```c
/* 合并同名引用（coef 求和），返回独立符号数。合并后 refs[0..*n-1]
 * 为各独立符号的累计 coef。 */
static int refs_merge(SymRefs *r) {
    int n = 0;
    for (int i = 0; i < r->n_refs; i++) {
        SymRef *x = &r->refs[i];
        bool    found = false;
        for (int k = 0; k < n; k++) {
            SymRef *y = &r->refs[k];
            bool    same = x->is_section == y->is_section &&
                        ((x->is_section) ||
                         strcmp(x->name ? x->name : "",
                                y->name ? y->name : "") == 0);
            if (same) {
                y->coef += x->coef;
                y->contrib += x->contrib;
                found = true;
                break;
            }
        }
        if (!found) {
            r->refs[n++] = *x;
        }
    }
    r->n_refs = n;
    return n;
}

/* 求值写入表达式（elf64 第二趟）。契约见本任务 Interfaces。 */
static bool eval_write(Asm *a, const LangExpr *e, int64_t *field,
                       bool *has_reloc, const char **name, int *sec_idx) {
    SymRefs r;
    if (!asm_eval_refs(a, e, &r)) {
        return false;
    }
    int n = refs_merge(&r);
    *field = r.value;
    *has_reloc = false;
    if (n == 0) {
        return true;
    }
    if (n > 2) {
        diag_error_at(a->file, e->line, e->col,
                      "too many symbol references in expression");
        return false;
    }
    if (n == 2) {
        int64_t c0 = r.refs[0].coef, c1 = r.refs[1].coef;
        if ((c0 == 1 && c1 == -1) || (c0 == -1 && c1 == 1)) {
            /* 唯一消解语境：同节标签差（含 `$` 与同节标签之差） */
            const LangSymbol *s0 = r.refs[0].is_section
                                       ? NULL
                                       : lang_symtab_find(&a->syms,
                                                          r.refs[0].name);
            const LangSymbol *s1 = r.refs[1].is_section
                                       ? NULL
                                       : lang_symtab_find(&a->syms,
                                                          r.refs[1].name);
            int sec0 = r.refs[0].is_section ? sec_current(a)
                                            : (s0 ? s0->section : -1);
            int sec1 = r.refs[1].is_section ? sec_current(a)
                                            : (s1 ? s1->section : -1);
            if (sec0 < 0 || sec1 < 0 || sec0 != sec1) {
                diag_error_at(
                    a->file, e->line, e->col,
                    "symbol difference requires both symbols to be defined "
                    "in the same section");
                return false;
            }
            *field = 0;
            if (!asm_eval(a, e, field)) { /* 全量解析（同节，必可求值） */
                return false;
            }
            return true;
        }
        diag_error_at(a->file, e->line, e->col,
                      "sum of symbol references is not supported");
        return false;
    }
    /* n == 1 */
    const SymRef *x = &r.refs[0];
    if (x->coef == 0) {
        return true; /* 如 sym - sym：消解为常量 */
    }
    if (x->coef != 1 && x->coef != -1) {
        diag_error_at(a->file, e->line, e->col,
                      "unsupported symbol reference combination");
        return false;
    }
    *field = r.value + x->coef * x->contrib;
    *has_reloc = true;
    *name = x->is_section ? a->secs[sec_current(a)].name : x->name;
    *sec_idx = x->is_section ? sec_current(a) : -1;
    return true;
}

/* 数据宽度 -> 绝对重定位类型（db/dw/dd/dq）。 */
static uint32_t reloc_type_for_width(int w) {
    switch (w) {
    case 1:
        return LANG_R_X86_64_8;
    case 2:
        return LANG_R_X86_64_16;
    case 4:
        return LANG_R_X86_64_32;
    default:
        return LANG_R_X86_64_64;
    }
}

/* 记录重定位（仅 elf64 第二趟）。offset 为字段在节内的起始偏移。 */
static void reloc_add(Asm *a, int sec, uint32_t off, uint32_t type,
                      const char *name, int sec_idx, int64_t addend) {
    Section *s = &a->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 8;
        s->relocs = (AsmReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    AsmReloc *r = &s->relocs[s->n_relocs++];
    r->offset = off;
    r->type = type;
    r->addend = addend;
    r->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(r->name, name);
    r->sec_idx = sec_idx;
}
```

- [ ] **Step 5: finalize 接线（Section.relocs 已在 Task 3 声明，确认即可）**

`asm_finalize_obj`（Task 3 已写入的转换循环）确认与下面一致：

```c
        for (size_t r = 0; r < s->n_relocs; r++) {
            uint32_t sym = asm_reloc_sym_index(obj, &s->relocs[r]);
            lang_obj_add_reloc(obj, idx, s->relocs[r].offset,
                               s->relocs[r].type, s->relocs[r].addend, sym);
        }
```

`asm_reloc_sym_index` 去掉 `Asm *a` 参数（`sec_idx >= 0` 时直接 `1 + sec_idx`，否则按名线性查找；名字必然命中）。

- [ ] **Step 6: 数据伪指令接线（`emit_data_value`）**

```c
/* 写出数据伪指令表达式操作数（db/dw/dd/dq）。
 * elf64：符号引用按宽度产生绝对重定位，字段写常量部分，加数 = 字段
 * 值，跳过值域检查；纯常量（含同节差消解）保持原值域检查。
 * bin：原路径（全量解析，行为不变）。 */
static bool emit_data_value(Asm *a, const LangExpr *e, int width,
                            const char *dir, int line, int col) {
    if (a->format == LANG_FMT_ELF64 && a->pass == 2 && expr_has_symbol(e)) {
        int64_t     field = 0;
        bool        has_reloc = false;
        const char *name = NULL;
        int         sec_idx = -1;
        if (!eval_write(a, e, &field, &has_reloc, &name, &sec_idx)) {
            return false;
        }
        Section *s = &a->secs[a->cur];
        if (has_reloc) {
            reloc_add(a, a->cur, (uint32_t)s->bytes.len,
                      reloc_type_for_width(width), name, sec_idx, field);
        } else if (!emit_value(a, field, width, dir, line, col)) {
            return false;
        } else {
            return true;
        }
        /* 写字段字节（带重定位的字段不做值域检查） */
        uint64_t u = (uint64_t)field;
        for (int k = 0; k < width; k++) {
            sbuf_putc(&s->bytes, (char)((u >> (8 * k)) & 0xFF));
        }
        return true;
    }
    int64_t val;
    return asm_eval(a, e, &val) && emit_value(a, val, width, dir, line, col);
}
```

`asm_data`（第 3365–3373 行）的非字符串操作数路径改为先解析表达式再调用：

```c
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)width;
            continue;
        }
        LangTok *merged = NULL;
        size_t   m = 0;
        if (!merge_local_refs(a, s->v + slices[k].start, slices[k].len,
                              &merged, &m)) {
            ok = false;
            break;
        }
        LangExpr *expr = NULL;
        bool      pe = lang_parse_expr_tokens(a->file, merged, m, &expr);
        lang_toklist_free(merged, m);
        if (!pe) {
            ok = false;
            break;
        }
        ok = emit_data_value(a, expr, width, dir, s->line, s->col);
        lang_expr_free(expr);
```

（`dir` 参数即 `asm_data` 的 canon 名。）

- [ ] **Step 7: float/double 报错接线**

`eval_float_bits` 开头（第 3524 行 `const LangExpr *lit = e;` 之前）：

```c
    if (a->format == LANG_FMT_ELF64 && expr_has_symbol(e)) {
        diag_error_at(a->file, e->line, e->col,
                      "symbol reference is not allowed in float/double "
                      "initializers");
        return false;
    }
```

- [ ] **Step 8: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期：`test_lang_obj` 全部通过；全量不回归（bin 路径未动）。

- [ ] **Step 9: 提交**

```bash
git add src/lang_asm.c tests/unit/test_lang_obj.c
git commit -m "P9: 数据伪指令与 $ 的重定位（引用感知表达式求值）"
```

---

### Task 8: 内存操作数（默认 RIP-relative、[abs]、PC32/32S）

> **实施记录（2026-11-10，审查通过）：** 测试草稿有 3 处算术笔误，实现时按本任务 Interfaces 的语义修正（commit 3ab3e5f）：(1) 三指令样例总长 22 字节（`[abs ext]` = 48 8B 04 25 + disp32 共 8 字节，SIB 必需）；(2) `[ext+8]` 的 disp 首字节在 10（断言 b[10]==8）；(3) bin 检查 `a: nop` 占第 0 字节，`mov rax,[abs a]` 的 8B/04/25 在 2..4。另新增 `test_mem_prefix_reloc` 覆盖 lock/rep 前缀偏移修正路径（AGENTS.md 测试规则要求）。**语义（Interfaces 块）为权威。**

**Files:**
- Modify: `src/lang_asm.c`、`tests/unit/test_lang_obj.c`

**Interfaces:**
- Consumes: Task 7 的 `eval_write`/`reloc_add`/`SymRefs`
- Produces: `parse_mem` 的 `abs` 分支与 elf64 默认 RIP-relative；`MemEnc` 追加 `bool has_reloc; const char *reloc_name; int reloc_sec_idx;`；`resolve_rip_fixes` 的 elf64 路径；错误信息：
  - `'abs' requires an address expression`
  - `registers are not allowed with 'abs'`
  - `symbol displacement with a base or index register is not supported`

**语义：** elf64 下 `[sym+off]`（无基址/变址、位移含符号）默认 RIP-relative；`[rel ...]`/`[abs ...]` 显式覆盖；`[abs sym+off]` → disp32 绝对 + `R_X86_64_32S`（加数 = 字段值）；RIP-relative → `R_X86_64_PC32`（加数 = 字段值 − 4）；带基址/变址 + 符号位移 → 报错（D8）；纯常量地址维持绝对（`[0x1000]` 不变）。bin 模式：默认绝对不变，`[abs ...]` 等价绝对（无操作），`[rel ...]` 行为不变。

- [ ] **Step 1: 写失败测试**

```c
/* ---------- 内存操作数 ---------- */

static void test_mem_default_rel(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "mov rax, [ext]\n"
             "mov rax, [ext+8]\n"
             "mov rax, [abs ext]\n",
             &obj);
    /* mov rax,[ext]：48 8B 05 + disp32(0) */
    CHECK_I64(obj.secs[0].bytes.len, 21);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    CHECK(b[0] == 0x48 && b[1] == 0x8B && b[2] == 0x05);
    /* [ext+8]：disp 字段 = 8 */
    CHECK(b[7] == 0x48 && b[8] == 0x8B && b[9] == 0x05);
    CHECK(b[13] == 8);
    /* [abs ext]：48 8B 04 25 + disp32(0) */
    CHECK(b[14] == 0x48 && b[15] == 0x8B && b[16] == 0x04 && b[17] == 0x25);

    CHECK_I64(obj.secs[0].n_relocs, 3);
    const LangObjReloc *r0 = &obj.secs[0].relocs[0];
    CHECK_I64(r0->offset, 3);
    CHECK_I64(r0->type, LANG_R_X86_64_PC32);
    CHECK_I64(r0->addend, -4);
    const LangObjReloc *r1 = &obj.secs[0].relocs[1];
    CHECK_I64(r1->offset, 10);
    CHECK_I64(r1->type, LANG_R_X86_64_PC32);
    CHECK_I64(r1->addend, 4); /* 字段 8 − 4 */
    const LangObjReloc *r2 = &obj.secs[0].relocs[2];
    CHECK_I64(r2->offset, 18);
    CHECK_I64(r2->type, LANG_R_X86_64_32S);
    CHECK_I64(r2->addend, 0);
    lang_obj_free(&obj);
}

static void test_mem_local_and_rel(void) {
    /* 本地标签同样产生重定位（不消解） */
    LangObj obj;
    elf64_ok("section .text\na: nop\nmov rax, [a]\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PC32);
    CHECK_I64(obj.secs[0].relocs[0].addend, -4);
    CHECK_I64(obj.secs[0].relocs[0].offset, 4);
    lang_obj_free(&obj);

    /* 显式 [rel ...] 在 elf64 等价；纯常量地址维持绝对 */
    LangObj obj2;
    elf64_ok("mov rax, [rel 0x1000]\n", &obj2);
    CHECK_I64(obj2.secs[0].n_relocs, 0);
    CHECK_I64(obj2.secs[0].bytes.len, 7); /* 48 8B 05 + disp */
    /* disp = 0x1000 − next(=7) = 0xFF9 */
    const unsigned char *b2 = (const unsigned char *)obj2.secs[0].bytes.data;
    CHECK(b2[3] == 0xF9 && b2[4] == 0x0F && b2[5] == 0x00 && b2[6] == 0x00);
    lang_obj_free(&obj2);

    /* bin 模式：默认绝对寻址不变（既有测试已覆盖；此处抽查 abs 无操作） */
    LangObj obj3;
    bool ok = asm_obj("a: nop\nmov rax, [abs a]\n", &obj3);
    CHECK(ok);
    /* mov rax,[abs a]：绝对 SIB disp32，a 的地址 = 0 */
    const unsigned char *b3 = (const unsigned char *)obj3.secs[0].bytes.data;
    CHECK(b3[1] == 0x8B && b3[2] == 0x04 && b3[3] == 0x25);
    lang_obj_free(&obj3);
}

static void test_mem_errors(void) {
    /* D8：基址/变址 + 符号位移 */
    elf64_fail("extern e\nmov rax, [rbx+e]\n");
    elf64_fail("extern e\nmov rax, [rax+rcx*4+e]\n");
    elf64_fail("a: nop\nmov rax, [rbx+a]\n");
    /* `$` 同理 */
    elf64_fail("mov rax, [rbx+$]\n");
    /* abs 语法错误 */
    elf64_fail("mov rax, [abs]\n");
    elf64_fail("mov rax, [abs rbx]\n");
}

static void run_tests(void) {
    ...
    test_mem_default_rel();
    test_mem_local_and_rel();
    test_mem_errors();
}
```

- [ ] **Step 2: 确认测试失败**

预期：elf64 下 `mov rax, [ext]` 仍按绝对寻址编码（默认 RIP-relative 未实现），字节与重定位断言失败；`[abs ...]` 报解析错误。

- [ ] **Step 3: parse_mem 的 abs 分支与默认 RIP-relative**

`parse_mem`（第 777 行）`rel` 分支之后、terms 切分之前插入 `abs` 分支（与 `rel` 对称）：

```c
    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "abs") == 0) {
        if (n == 1) {
            diag_error_at(a->file, v[0].line, v[0].col,
                          "'abs' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_at(a->file, v[k].line, v[k].col,
                              "registers are not allowed with 'abs'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!lang_parse_expr_tokens(a->file, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = false; /* 显式绝对 */
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(e);
        return true;
    }
```

terms 解析完成后（`op->disp_has_symbol = expr_has_symbol(e);` 之后、`free(dt)` 之前）追加默认 RIP-relative：

```c
    /* elf64：无基址/变址且位移含符号 → 默认 RIP-relative */
    if (a->format == LANG_FMT_ELF64 && !op->base && !op->index &&
        op->disp_has_symbol) {
        op->rip_rel = true;
    } else if (a->format == LANG_FMT_ELF64 && (op->base || op->index) &&
               op->disp_has_symbol) {
        /* D8：带寄存器的符号位移不支持 */
        diag_error_at(a->file, op->line, op->col,
                      "symbol displacement with a base or index register is "
                      "not supported");
        lang_expr_free(op->disp);
        op->disp = NULL;
        free(dt);
        free(terms);
        return false;
    }
```

（`abs`/`rel` 显式分支不受此逻辑影响，因为它们提前 return；默认分支仅对纯 terms 路径生效。）

- [ ] **Step 4: mem_analyze 与 MemEnc 扩展**

`MemEnc`（第 1233 行）追加：

```c
    bool        has_reloc;   /* elf64：disp 含符号引用（绝对 disp32） */
    const char *reloc_name;  /* 目标符号名（借用表达式原文） */
    int         reloc_sec_idx; /* -1 或节下标（SECTION 符号） */
```

`mem_analyze`（第 1250 行）disp 求值处改为：

```c
    if (m->disp) {
        if (a->format == LANG_FMT_ELF64 && pass2 && has_sym) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, m->disp, &field, &has_reloc, &name,
                            &sec_idx)) {
                return false;
            }
            v = field;
            if (has_reloc) {
                me->has_reloc = true;
                me->reloc_name = name;
                me->reloc_sec_idx = sec_idx;
            }
        } else if (!has_sym || pass2) {
            if (!asm_eval(a, m->disp, &v)) {
                return false;
            }
        }
    }
```

无基址分支的值域检查（第 1274 行）与 disp32 检查（第 1308 行）加 `!me->has_reloc` 条件：

```c
        if (pass2 || !has_sym) { → 改为 if (!me->has_reloc && (pass2 || !has_sym)) {
        ...
        if (dl == 4 && (!has_sym || pass2) && !value_fits(...)) → 改为
        if (dl == 4 && !me->has_reloc && (!has_sym || pass2) && ...)
```

（两处均跳过带重定位字段的值域检查。）

- [ ] **Step 5: emit_modrm 记录绝对 disp32 重定位**

`emit_modrm` 非 rip_rel 分支（第 1439 行 `put_le(b, me->disp, me->disp_len);` 之后）：

```c
    put_le(b, me->disp, me->disp_len);
    if (me->has_reloc) {
        /* [abs sym]：disp32 绝对 → R_X86_64_32S，加数 = 字段值 */
        uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len + b->len -
                                  me->disp_len);
        reloc_add(a, a->cur, off, LANG_R_X86_64_32S, me->reloc_name,
                  me->reloc_sec_idx, (int64_t)me->disp);
    }
    return true;
```

- [ ] **Step 6: resolve_rip_fixes 的 elf64 路径**

`resolve_rip_fixes`（第 1445 行）主循环改为：

```c
    for (size_t i = 0; i < a->n_rip_fixes; i++) {
        RipFix *fx = &a->rip_fixes[i];
        int64_t disp;
        uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len +
                                  (size_t)pfx_len + fx->off);
        if (a->format == LANG_FMT_ELF64 && expr_has_symbol(fx->expr)) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, fx->expr, &field, &has_reloc, &name,
                            &sec_idx)) {
                return false;
            }
            if (has_reloc) {
                /* 字段写用户位移；加数 = 字段值 − 4 */
                reloc_add(a, a->cur, off, LANG_R_X86_64_PC32, name, sec_idx,
                          field - 4);
                disp = field;
            } else {
                /* 纯常量 / 同节差消解：与旧路径一致按位移写出 */
                uint64_t insn_addr = a->org_base +
                                     a->secs[a->cur].file_off +
                                     a->secs[a->cur].bytes.len;
                int64_t next = (int64_t)insn_addr + (int64_t)b->len;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_at(a->file, fx->line, fx->col,
                                  "RIP-relative displacement out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, fx->expr, &target)) {
                return false;
            }
            uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                                 a->secs[a->cur].bytes.len;
            int64_t next = (int64_t)insn_addr + (int64_t)b->len;
            disp = target - next;
            if (!value_fits(disp, 32, true)) {
                diag_error_at(a->file, fx->line, fx->col,
                              "RIP-relative displacement out of range");
                return false;
            }
        }
        size_t off2 = (size_t)pfx_len + fx->off;
        for (int k = 0; k < 4; k++) {
            b->data[off2 + (size_t)k] =
                (char)(((uint32_t)disp >> (8 * k)) & 0xFF);
        }
    }
```

- [ ] **Step 7: encode_insn 的前缀偏移修正**

`encode_insn`（第 3247 行 `SBuf tmp; sbuf_init(&tmp);` 之后）记录该指令重定位起点；前缀写出后统一 +1：

```c
    SBuf tmp;
    sbuf_init(&tmp);
    Section *cur_sec = &a->secs[a->cur];
    size_t   reloc_base = cur_sec->n_relocs;
    if (ok) {
        ok = dispatch_insn(a, head->text, head->line, head->col, &ol, &tmp);
    }
    if (ok && pfx != PFX_NONE) {
        put8(b, prefix_byte(pfx));
        /* 指令体内记录的重定位偏移加前缀字节数 */
        for (size_t k = reloc_base; k < cur_sec->n_relocs; k++) {
            cur_sec->relocs[k].offset += 1;
        }
    }
```

- [ ] **Step 8: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期：`test_lang_obj` 全部通过；全量不回归。

- [ ] **Step 9: 提交**

```bash
git add src/lang_asm.c tests/unit/test_lang_obj.c
git commit -m "P9: 内存操作数重定位（默认 RIP-relative、[abs]、PC32/32S）"
```

---

### Task 9: 指令立即数与分支重定位（mov r64/r32、PLT32、extern 固定 near）

> **实施记录（2026-11-10，审查通过）：** 3 处计划缺陷按语义修正（commit 07ab026）：(1) mov r64 覆写条件补 `ol->ops[0].kind == OP_REG` 守卫（草稿对 `mov [mem], e` 解引用 NULL reg；语义要求走 D7 报错）；(2) `mov [qword 0], e` 为语法错误（`unexpected token '0'`）永不触达 D7——保留原文并另补 `mov qword [0], e` 真实覆盖；(3) `add rax, byte e` 为语法错误（`size prefix requires a memory operand`）——imm8 覆盖由 `in al, e`（enc_in_out）与 `pshufd xmm0, xmm1, e`（sse_imm8_operand）承担。**语义（Interfaces 块）为权威。**

**Files:**
- Modify: `src/lang_asm.c`、`tests/unit/test_lang_obj.c`

**Interfaces:**
- Consumes: Task 7/8 的 `eval_write`/`reloc_add`、`emit_gpr_form`/`emit_branch_form`/`relax_step`
- Produces:
  - `static bool expr_refs_extern(Asm *a, const LangExpr *e);`
  - `relax_step` 增加 `LangAsmFormat format` 参数（Task 3 已改签名，本任务实现 extern→near）
  - 错误信息：
    - `symbol reference is not allowed in the immediate operand of '%s'`
    - `symbol reference is not allowed in an 8-bit immediate`

**语义：** `mov r64, sym` → 强制 movabs（REX.W+B8+rd+imm64）+ `R_X86_64_64`（加数 = 字段值，两趟长度一致 10 字节；`strict` 与符号引用组合报错走 imm 检查）；`mov r32, sym`（B8/o+id）→ `R_X86_64_32`；`movabs r64, sym`（B8/o+io）→ `R_X86_64_64`；其余指令的立即数引用符号 → 报错（D7）；imm8（sse_imm8_operand、in/out 端口）引用符号 → 报错。直接分支 near（rel32）目标引用符号 → `R_X86_64_PLT32`（加数 = 字段值 − 4，本地标签同样产生）；short（rel8）本地标签照旧直接编码无重定位；extern 目标在松弛阶段强制 near。

- [ ] **Step 1: 写失败测试**

```c
/* ---------- 指令立即数与分支 ---------- */

static void test_mov_imm_relocs(void) {
    LangObj obj;
    elf64_ok("extern ext\n"
             "section .text\n"
             "mov rax, ext\n"
             "mov eax, ext\n"
             "movabs r8, ext\n"
             "call ext\n",
             &obj);
    const unsigned char *b = (const unsigned char *)obj.secs[0].bytes.data;
    /* mov rax, ext：48 B8 + 8B */
    CHECK_I64(obj.secs[0].bytes.len, 10 + 5 + 10 + 5);
    CHECK(b[0] == 0x48 && b[1] == 0xB8);
    /* mov eax, ext：B8 + 4B */
    CHECK(b[10] == 0xB8);
    /* movabs r8, ext：49 B8 + 8B */
    CHECK(b[15] == 0x49 && b[16] == 0xB8);
    /* call ext：E8 + 4B */
    CHECK(b[25] == 0xE8);

    CHECK_I64(obj.secs[0].n_relocs, 4);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[0].offset, 2);
    CHECK_I64(obj.secs[0].relocs[0].addend, 0);
    CHECK_I64(obj.secs[0].relocs[1].type, LANG_R_X86_64_32);
    CHECK_I64(obj.secs[0].relocs[1].offset, 11);
    CHECK_I64(obj.secs[0].relocs[2].type, LANG_R_X86_64_64);
    CHECK_I64(obj.secs[0].relocs[2].offset, 17); /* 49 B8 后 imm64 起于 17 */
    CHECK_I64(obj.secs[0].relocs[3].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[3].offset, 26);
    CHECK_I64(obj.secs[0].relocs[3].addend, -4);
    lang_obj_free(&obj);
}

static void test_branch_relocs(void) {
    /* near 本地标签同样产生 PLT32（不消解） */
    LangObj obj;
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF64;
    aopt.branch_relax = 1; /* 固定 near */
    bool ok = asm_obj_opt("section .text\na: jmp a\n", &aopt, &obj);
    CHECK(ok);
    CHECK_I64(obj.secs[0].n_relocs, 1);
    CHECK_I64(obj.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    CHECK_I64(obj.secs[0].relocs[0].offset, 1);
    CHECK_I64(obj.secs[0].relocs[0].addend, -4);
    lang_obj_free(&obj);

    /* extern 目标自动固定 near（自动松弛下） */
    LangObj obj2;
    elf64_ok("extern ext\njmp ext\n", &obj2);
    CHECK_I64(obj2.secs[0].bytes.len, 5); /* E9 rel32，非 EB rel8 */
    CHECK_I64(obj2.secs[0].n_relocs, 1);
    CHECK_I64(obj2.secs[0].relocs[0].type, LANG_R_X86_64_PLT32);
    lang_obj_free(&obj2);

    /* 本地短分支：直接编码，无重定位 */
    LangObj obj3;
    elf64_ok("a: nop\njmp a\n", &obj3);
    CHECK_I64(obj3.secs[0].bytes.len, 3);
    CHECK_I64(obj3.secs[0].n_relocs, 0);
    lang_obj_free(&obj3);
}

static void test_imm_reloc_errors(void) {
    elf64_fail("extern e\nadd rax, e\n");
    elf64_fail("extern e\npush e\n");
    elf64_fail("extern e\ncmp rax, e\n");
    elf64_fail("extern e\nmov [qword 0], e\n");
    elf64_fail("extern e\nint e\n");          /* imm8 */
    elf64_fail("extern e\nadd rax, byte e\n"); /* imm8 */
    elf64_fail("extern e\nmov rax, strict dword e\n"); /* strict + 符号 */
    /* 常量立即数不受影响 */
    LangObj obj;
    elf64_ok("add rax, 5\npush 7\n", &obj);
    CHECK_I64(obj.secs[0].n_relocs, 0);
    lang_obj_free(&obj);
}

static void run_tests(void) {
    ...
    test_mov_imm_relocs();
    test_branch_relocs();
    test_imm_reloc_errors();
}
```

- [ ] **Step 2: 确认测试失败**

预期：`add rax, ext` 报 `undefined symbol`（而非 D7 报错）；`mov rax, ext` 编码为 C7 形式或报错；分支松弛阶段 extern 报 `undefined symbol`。

- [ ] **Step 3: emit_gpr_form 的 mov 覆写与立即数重定位**

`emit_gpr_form`（第 2453 行）的 mov r64 覆写**必须插在宽度检查之后、前缀/操作码/ModRM 发射之前**（即第 2483 行宽度报错块之后、第 2485 行 `int reg_field = 0;` 之前——此时 `imm_idx` 已在函数开头算出、`width` 已定；插在 `if (f->imm)` 内会因 C7 形式的前缀/操作码/ModRM 已写出而失效）：

```c
    /* elf64：mov r64, sym 强制 movabs（REX.W+B8+rd+imm64），
     * 不用 C7 imm32sx；两趟长度一致（10 字节）。 */
    if (a->format == LANG_FMT_ELF64 && f->imm == 7 && width == 8 &&
        strcasecmp(d->mn, "mov") == 0 && !ol->ops[imm_idx].strict &&
        ol->ops[imm_idx].kind == OP_IMM &&
        expr_has_symbol(ol->ops[imm_idx].imm)) {
        const RegDef *r = ol->ops[0].reg;
        put8(b, (unsigned)(0x48 | ((r->code & 8) ? 1 : 0)));
        put8(b, (unsigned)(0xB8 | (r->code & 7)));
        if (a->pass == 2) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[imm_idx].imm, &field, &has_reloc,
                            &name, &sec_idx)) {
                return false;
            }
            if (has_reloc) {
                reloc_add(a, a->cur,
                          (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                          LANG_R_X86_64_64, name, sec_idx, field);
            }
            put_le(b, (uint64_t)field, 8);
        } else {
            put_le(b, 0, 8);
        }
        return true;
    }
```

（注意 `imm_idx` 在 `f->imm` 非零时由函数开头算出；此处 `f->imm == 7` 保证 `imm_idx >= 0`。）

imm 写出段（第 2535 行）改为先处理符号引用：

```c
    if (f->imm) {
        const Operand *iop = &ol->ops[imm_idx];
        bool sym_imm = a->format == LANG_FMT_ELF64 && iop->kind == OP_IMM &&
                       expr_has_symbol(iop->imm);
        if (sym_imm) {
            bool is_mov = strcasecmp(d->mn, "mov") == 0 ||
                          strcasecmp(d->mn, "movabs") == 0;
            bool allowed = is_mov && ((width == 8 && f->imm == 8) ||
                                      (width == 4 && f->imm == 5));
            if (!allowed) {
                diag_error_at(a->file, iop->line, iop->col,
                              "symbol reference is not allowed in the "
                              "immediate operand of '%s'",
                              d->mn);
                return false;
            }
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, iop->imm, &field, &has_reloc, &name,
                            &sec_idx)) {
                return false;
            }
            int len = width == 8 ? 8 : 4;
            if (has_reloc) {
                reloc_add(a, a->cur,
                          (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                          width == 8 ? LANG_R_X86_64_64 : LANG_R_X86_64_32,
                          name, sec_idx, field);
            }
            put_le(b, (uint64_t)field, (unsigned)len);
            return true;
        }
        int64_t v;
        ...（原实现不变）...
```

（pass 1：`eval_write` 不会执行——`a->pass == 2` 时才走到求值。pass 1 的 `sym_imm` 分支需要先写占位字节：在 `sym_imm` 分支内，`eval_write` 仅 pass 2 调用；pass 1 直接 `put_le(b, 0, len)`。为两趟长度一致，写成：

```c
            int len = width == 8 ? 8 : 4;
            if (a->pass == 2) {
                ... eval_write + reloc ...
                put_le(b, (uint64_t)field, (unsigned)len);
            } else {
                put_le(b, 0, (unsigned)len);
            }
            return true;
```

——mov r64 覆写分支已按此模式处理。）

- [ ] **Step 4: imm8 报错接线**

`sse_imm8_operand`（第 1695 行）开头：

```c
    if (a->format == LANG_FMT_ELF64 && imm->kind == OP_IMM &&
        expr_has_symbol(imm->imm)) {
        diag_error_at(a->file, imm->line, imm->col,
                      "symbol reference is not allowed in an 8-bit immediate");
        return false;
    }
```

`enc_in_out` 的 imm8 端口分支（第 1752 行 `if (port->kind == OP_IMM) {` 内）同款检查。

- [ ] **Step 5: emit_branch_form 的 PLT32**

`emit_branch_form`（第 2615 行）disp 计算改为：

```c
    int64_t disp = 0;
    if (a->pass == 2) {
        bool has_sym = expr_has_symbol(ol->ops[0].imm);
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        if (a->format == LANG_FMT_ELF64 && rel == 4 && has_sym) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[0].imm, &field, &has_reloc, &name,
                            &sec_idx)) {
                return false;
            }
            if (has_reloc) {
                disp = field;
                reloc_add(a, a->cur,
                          (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                          LANG_R_X86_64_PLT32, name, sec_idx, field - 4);
            } else {
                int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_at(a->file, line, col,
                                  "branch target out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, ol->ops[0].imm, &target)) {
                return false;
            }
            int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
            disp = target - next;
            if (!value_fits(disp, rel == 1 ? 8 : 32, true)) {
                diag_error_at(a->file, line, col, "branch target out of range");
                return false;
            }
        }
    }
    put_le(b, (uint64_t)disp, rel);
```

（rel8 短分支走 else 路径：目标必为本地标签/`$`（extern 已强制 near），全量解析、无重定位。）

- [ ] **Step 6: relax_step 的 extern 强制 near**

新增：

```c
/* 表达式是否引用 extern（符号不在定义表；非法符号由正式趟报错）。 */
static bool expr_refs_extern(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT:
        return lang_symtab_find(&a->syms, e->u.text) == NULL;
    case LANG_EXPR_UNARY:
        return expr_refs_extern(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_refs_extern(a, e->u.binary.lhs) ||
               expr_refs_extern(a, e->u.binary.rhs);
    default:
        return false;
    }
}
```

`relax_step` 主循环（第 3890 行 `if (branch_near[rec->stmt]) { continue; }` 之后）插入：

```c
        /* elf64：extern 目标固定 near（链接期才知距离） */
        if (a.format == LANG_FMT_ELF64 && expr_refs_extern(&a, rec->target)) {
            branch_near[rec->stmt] = 1;
            *changed = true;
            continue;
        }
```

（`relax_step` 的 Asm 实例已在其 pass 1 中处理 extern 声明，`a.extern_decls` 已有内容；但 `expr_refs_extern` 仅按"定义表未命中"判断，extern 集合不必再查。）

- [ ] **Step 7: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期：`test_lang_obj` 全部通过；全量不回归。

- [ ] **Step 8: 提交**

```bash
git add src/lang_asm.c tests/unit/test_lang_obj.c
git commit -m "P9: 指令立即数与分支重定位（mov r64/r32、PLT32、extern 固定 near）"
```

---

### Task 10: CLI `-f/--format` 与接线、golden 用例

**Files:**
- Modify: `src/cli.c`、`include/tatum/tatum.h`、`src/lang_run.c`、`tests/golden/CMakeLists.txt`
- Create: `tests/golden/cases/lang_elf64_basic.tasm`、`tests/golden/expected/lang_elf64_basic.hex`、`tests/golden/fail_cases/lang_elf64_org.tasm`、`tests/golden/fail_cases/lang_elf64_imm_sym.tasm`、`tests/golden/fail_cases/lang_elf64_cross_diff.tasm`

**Interfaces:**
- Consumes: Task 3 的 `LangAsmOptions.format`、Task 6 的 writer
- Produces: `TATUM_FORMAT_BIN 0` / `TATUM_FORMAT_ELF64 1` 宏与 `TatumOptions.format`；CLI 校验规则（`--format=elf64` 要求 `--frontend=lang`；与 `--emit-asm` 互斥）；`-f/--format` 为纯 CLI 选项，不进配置文件（设计文档 §6 未列配置键）

- [ ] **Step 1: 修改 `include/tatum/tatum.h`**

`TATUM_FRONTEND_LANG` 宏之后追加：

```c
/* 输出格式（TatumOptions.format / -f/--format）。仅 lang 前端有效。 */
#define TATUM_FORMAT_BIN   0
#define TATUM_FORMAT_ELF64 1
```

`TatumOptions` 末尾（`emit_asm` 之后）追加：

```c
    int format;                      /* TATUM_FORMAT_BIN（默认）或
                                      * TATUM_FORMAT_ELF64（仅 lang 前端） */
```

- [ ] **Step 2: 修改 `src/cli.c`**

`OPTIONS` 表（第 16 行）追加 `{"format", 'f', true},`；`cli_main` 局部变量区（`int frontend = ...;` 附近）追加 `int format = TATUM_FORMAT_BIN;`；switch 的 `case 'f':` 分支（`case 'o':` 之前或之后均可）：

```c
        case 'f':
            if (strcmp(r.arg, "bin") == 0) {
                format = TATUM_FORMAT_BIN;
            } else if (strcmp(r.arg, "elf64") == 0) {
                format = TATUM_FORMAT_ELF64;
            } else {
                fprintf(stderr,
                        "tatum: invalid format '%s' "
                        "(expected 'bin' or 'elf64')\n", r.arg);
                usage(stderr);
                rc = 2;
                goto done;
            }
            break;
```

前端校验区（第 526 行 `--emit-asm` 校验附近）追加：

```c
    if (format == TATUM_FORMAT_ELF64 && frontend != TATUM_FRONTEND_LANG) {
        fprintf(stderr, "tatum: --format=elf64 requires --frontend=lang\n");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (format == TATUM_FORMAT_ELF64 && emit_asm) {
        fprintf(stderr,
                "tatum: --format=elf64 and --emit-asm are mutually "
                "exclusive\n");
        usage(stderr);
        rc = 2;
        goto done;
    }
```

`TatumOptions opt` 填充区（`opt.emit_asm = ...;` 之后）追加 `opt.format = format;`。

`usage()` 在 `--emit-asm` 说明之后追加：

```c
        "  -f, --format <bin|elf64>   lang frontend output format"
        " (default: bin)\n"
        "                           elf64 produces a linkable ELF64 ET_REL"
        " object file\n"
```

- [ ] **Step 3: 修改 `src/lang_run.c`**

Task 3 的 `aopt.format = LANG_FMT_BIN;` 改为：

```c
        aopt.format = (opt && opt->format == TATUM_FORMAT_ELF64)
                          ? LANG_FMT_ELF64
                          : LANG_FMT_BIN;
```

写出一段改为按格式选择 writer：

```c
        ok = lang_asm_assemble(name, &ir, &aopt, &obj);
        if (ok) {
            SBuf out;
            sbuf_init(&out);
            if (aopt.format == LANG_FMT_ELF64) {
                ok = lang_obj_write_elf64(&obj, &out);
            } else {
                lang_obj_write_bin(&obj, &out);
            }
            if (ok) {
                ok = outfile_write_binary(output, out.data ? out.data : "",
                                          out.len);
            }
            sbuf_free(&out);
        }
```

- [ ] **Step 4: golden 用例与 fail 用例**

`tests/golden/cases/lang_elf64_basic.tasm`：

```asm
// ELF64 端到端：节属性、global/extern、数据/立即数/内存/分支重定位
section .text(exec)
global _start
extern puts

_start:
    mov rax, [puts]
    call puts
    mov rax, _start
    dq _start, puts

section .data(write)
msg: db 0x41

section .bss(nobits)
buf: resb 16
```

`tests/golden/CMakeLists.txt`（lang 区，`golden_lang_facilities` 之后）追加：

```cmake
add_test(NAME golden_lang_elf64_basic
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_elf64_basic.tasm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_elf64_basic.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_elf64_basic.o
        -DHEX=1
        "-DARGS=--frontend=lang;--format=elf64")

add_test(NAME golden_lang_elf64_org
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_org.tasm
        "-DARGS=--frontend=lang;--format=elf64")
set_tests_properties(golden_lang_elf64_org PROPERTIES
    PASS_REGULAR_EXPRESSION "org requires flat binary output")

add_test(NAME golden_lang_elf64_imm_sym
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_imm_sym.tasm
        "-DARGS=--frontend=lang;--format=elf64")
set_tests_properties(golden_lang_elf64_imm_sym PROPERTIES
    PASS_REGULAR_EXPRESSION
        "symbol reference is not allowed in the immediate operand")

add_test(NAME golden_lang_elf64_cross_diff
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_cross_diff.tasm
        "-DARGS=--frontend=lang;--format=elf64")
set_tests_properties(golden_lang_elf64_cross_diff PROPERTIES
    PASS_REGULAR_EXPRESSION
        "symbol difference requires both symbols to be defined in the same section")
```

（对照既有 `golden_lang_align_invalid` 的注册形式。）

fail 用例内容：

`tests/golden/fail_cases/lang_elf64_org.tasm`：

```asm
org 0x100
nop
```

`tests/golden/fail_cases/lang_elf64_imm_sym.tasm`：

```asm
extern ext
section .text
add rax, ext
```

`tests/golden/fail_cases/lang_elf64_cross_diff.tasm`：

```asm
section .text
a: nop
section .data
dq a - here
here: nop
```

- [ ] **Step 5: 生成 HEX golden 期望文件并交叉核对（必须执行）**

```bash
# 1. 生成实际输出
build/bin/Debug/tatum.exe --frontend=lang --format=elf64 \
  -o tests/golden/expected/tmp.elf tests/golden/cases/lang_elf64_basic.tasm
# 2. readelf 核对（节/符号/重定位语义正确、无警告）
"C:/Users/marcv/Tools/msys64/usr/bin/readelf.exe" -S -s -r tests/golden/expected/tmp.elf
# 3. 转为 HEX 文本（与既有 .hex 格式一致：小写十六进制、空白任意）
python -c "print(open('tests/golden/expected/tmp.elf','rb').read().hex())" \
  > tests/golden/expected/lang_elf64_basic.hex
rm tests/golden/expected/tmp.elf
```

- [ ] **Step 6: org 报错接线检查**

`asm_org` 尚未加 elf64 检查——本任务补上（`asm_org` 第 3644 行开头）：

```c
    if (a->format == LANG_FMT_ELF64) {
        diag_error_at(a->file, s->line, s->col,
                      "org requires flat binary output");
        return false;
    }
```

（放在 `a->pass == 2` 短路之前，两趟行为一致。）

- [ ] **Step 7: 构建并运行测试**

```bash
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期：新增 4 个 golden 用例通过；全量（此时 204 个）不回归。

- [ ] **Step 8: 提交**

```bash
git add src/cli.c src/lang_run.c src/lang_asm.c include/tatum/tatum.h \
    tests/golden/CMakeLists.txt tests/golden/cases/lang_elf64_basic.tasm \
    tests/golden/expected/lang_elf64_basic.hex \
    tests/golden/fail_cases/lang_elf64_org.tasm \
    tests/golden/fail_cases/lang_elf64_imm_sym.tasm \
    tests/golden/fail_cases/lang_elf64_cross_diff.tasm
git commit -m "P9: 新增 -f/--format CLI 选项与 ELF64 端到端 golden 用例"
```

---

### Task 11: 文档同步、交叉核对与链接冒烟、全量回归

**Files:**
- Modify: `docs/syntax-v0.1.md`、`docs/05-high-level-design.md`、`docs/development-plan.md`、`docs/testing.md`
- Create: `tests/manual/check_elf64_cross.py`

**Interfaces:** 无新增代码接口。

- [ ] **Step 1: 编写交叉核对脚本 `tests/manual/check_elf64_cross.py`**

```python
#!/usr/bin/env python3
"""tatum vs NASM ELF64 交叉核对（人工步骤，不进 CTest）。

对等价源码分别用 tatum -f elf64 与 NASM -f elf64（default rel）汇编，
再用 MSYS2 readelf 对比节（名/类型/旗标/对齐）、符号（名/绑定/shndx/
值）与重定位（偏移/类型/目标符号/加数）的语义一致性。

用法:
    python tests/manual/check_elf64_cross.py <case.asm>
"""
import re
import subprocess
import sys
import tempfile

TATUM = "build/bin/Debug/tatum.exe"
NASM = "C:/Users/marcv/github/netwide-assembler/nasm/build/Release/nasm.exe"
READELF = "C:/Users/marcv/Tools/msys64/usr/bin/readelf.exe"


def norm(lines):
    """把 readelf -S/-s/-r 输出归一化为可比较的行集合：
    剔除地址列，保留节名/类型/旗标/对齐、符号名/绑定/节/值、重定位
    偏移/类型/目标符号/加数。"""
    out = []
    for ln in lines:
        ln = ln.rstrip()
        # 节表行：跳过地址（0x… 第 3 列）与文件偏移，保留关键列
        m = re.match(r"\s*\[\s*\d+\]\s+(\S+)\s+(\S+)\s+0x[0-9a-f]+\s+"
                     r"0x[0-9a-f]+\s+(\S+)\s+.*", ln)
        if m:
            name, typ, size = m.groups()
            out.append(f"sec {name} {typ} {size}")
            continue
        # 符号表行
        m = re.match(r"\s*(\d+):\s+0x[0-9a-f]+\s+(\d+)\s+(\S+)\s+"
                     r"(\S+)\s+(\S+)\s+(\S+)\s+.*", ln)
        if m:
            num, size, typ, bind, vis, ndx = m.groups()
            out.append(f"sym {typ} {bind} {ndx} {size}")
            continue
        # 重定位行（readelf -r 格式因版本略有差异；按关键列归一）
        m = re.match(r"\s*0x[0-9a-f]+\s+\S+\s+(\S+)\s+(\S+)\s+"
                     r"([+-]?\S+)\s*", ln)
        if m:
            off, typ, add = m.groups()
            out.append(f"rel {typ} {add}")
            continue
        out.append(ln)
    return out


def main():
    src = open(sys.argv[1], encoding="utf-8").read()
    # NASM 侧写 default rel（本汇编器 elf64 默认 RIP-relative）
    nasm_src = "default rel\n" + src
    with tempfile.TemporaryDirectory() as d:
        to = d + "/t.o"
        no = d + "/n.o"
        subprocess.run([TATUM, "--frontend=lang", "--format=elf64",
                        "-o", to, sys.argv[1]], check=True)
        with open(d + "/n.asm", "w", encoding="utf-8") as f:
            f.write(nasm_src)
        subprocess.run([NASM, "-f", "elf64", "-o", no, d + "/n.asm"],
                       check=True)
        for obj in (to, no):
            for args in (["-S"], ["-s"], ["-r"]):
                r = subprocess.run([READELF, *args, obj],
                                   capture_output=True, text=True)
                print(f"===== readelf {' '.join(args)} {obj} =====")
                print("\n".join(norm(r.stdout.splitlines())))
                if r.returncode != 0:
                    print(r.stderr)
                    return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 2: 运行交叉核对（必须执行，结果记录在提交信息/会话报告中）**

用覆盖全部重定位形态的样例（数据 8/16/32/64、mov r64/r32、PLT32、PC32、32S、`$`）执行 `python tests/manual/check_elf64_cross.py`，逐项比对归一化输出；不一致项必须查明原因（预期已知差异：节顺序/布局、`$` 的行差异、符号表分组顺序在 NASM 侧为局部→全局——与本实现一致）。

- [ ] **Step 3: 链接冒烟（必须执行）**

```bash
# 用 ld.lld 链接 tatum 产出的目标文件（Windows 无法运行 ELF 可执行，
# 验收 = 成功产出 ET_EXEC 且无错误）
build/bin/Debug/tatum.exe --frontend=lang --format=elf64 -o /tmp/link_t.o \
  tests/golden/cases/lang_elf64_basic.tasm
"C:/Users/marcv/Tools/msys64/clang64/bin/ld.lld.exe" -m elf_x86_64 \
  -o /tmp/link_t /tmp/link_t.o
"C:/Users/marcv/Tools/msys64/usr/bin/readelf.exe" -h /tmp/link_t
```

预期：链接无错误、无未解析符号；`readelf -h` 显示 ET_EXEC。（`puts` 为 extern 未定义 → 链接失败属预期时，改用无 extern 引用的样例验证链接通过；`puts` 用例验证重定位语义经 `readelf -r` 核对即可。）

- [ ] **Step 4: 文档同步（AGENTS.md 第 9 节清单）**

`docs/syntax-v0.1.md`：

- §9.3 末尾追加节属性语法与默认规则（D3/D5）：`section name(exec, write, alloc, progbits|nobits, align=N)`；括号属性只在节首次出现时声明，重开时再写报错 `section '<name>' attributes already declared`；默认属性表；`-f bin` 下写属性报错 `section attributes require elf64 output`。
- §9.3 的 org 段补 elf64 边界：`-f elf64` 下 `org` 报错 `org requires flat binary output`；符号值在 elf64 下为节内偏移。
- §9.4 追加 global/extern 与重定位规则：语法 `global name[, ...]` / `extern name[, ...]`；声明与引用顺序无关；校验规则 1–5；elf64 下符号引用产生重定位（本地标签不消解），唯一消解语境是同节标签差（含 `$`）；重定位类型表（设计表 B）；`常量 − sym` 的 S+addend 语义（D9）；寻址默认（elf64 内存操作数默认 RIP-relative，`[rel ...]`/`[abs ...]` 显式覆盖；flat binary 保持绝对寻址）；bin 模式 global/extern 报错。
- §9.5 追加 CLI：`-f, --format <bin|elf64>`（默认 bin；`--format=elf64` 要求 `--frontend=lang`，与 `--emit-asm` 互斥）。
- §9.6 内存操作数段（第 759 行附近）补 `[abs expr]` 与 elf64 默认 RIP-relative 说明。
- §9.7 追加本期限制：跨节差、extern 参与的差、sym1+sym2、非 mov 指令立即数引用符号（D7）、基址/变址 + 符号位移（D8）、nobits 节内数据（D10）、`float`/`double` 与 imm8 含符号引用、无 GOT/PLT 生成、st_size 恒 0、字符串表不去重。

`docs/05-high-level-design.md`：模块列表追加 `lang_obj`（输出生成：目标对象中间表示与 bin/elf64 writer）；`lang_asm → {...}` 依赖行补 `lang_obj`；数据流描述补 `-f elf64` 路径。

`docs/development-plan.md`：第 10 节 P9 条目从"展望"改写为"已实施（2026-11-10，exp/elf64 分支）：ELF64 ET_REL、global/extern、节属性、重定位；COFF/Mach-O 与符号 `type` 指令留待后续"。

`docs/testing.md`：测试规模数字同步（204 个用例）；测试目录组织补 `test_lang_obj` 与 `tests/manual/check_elf64_cross.py` 说明。

- [ ] **Step 5: 全量回归 + Release 构建**

```bash
cmake --build build --config Debug
cmake --build build --config Release
ctest --test-dir build -C Debug --output-on-failure
ctest --test-dir build -C Release --output-on-failure
```

预期：Debug/Release 全量通过，无新增编译警告。

- [ ] **Step 6: 提交**

```bash
git add docs/syntax-v0.1.md docs/05-high-level-design.md docs/development-plan.md \
    docs/testing.md tests/manual/check_elf64_cross.py
git commit -m "P9: 文档同步与 NASM/readelf 交叉核对脚本"
```

- [ ] **Step 7: 收尾检查**

```bash
git status
git log --oneline -12
```

确认：工作区干净（交叉核对临时文件未入库）；无无关文件变更；设计文档、实现、测试三者一致。

---

## Self-Review

**1. Spec coverage（对照 `docs/design-object-files.md`）：**

- §1 范围/验收：ELF64 ET_REL（Task 6）✓；交叉核对（Task 11）✓；链接冒烟（Task 11）✓；flat binary 不回归（Task 3/7/8/9/10 全量回归）✓；不纳入项未实现 ✓。
- D2 语法（global/extern/section 名字保留）✓ Task 4/5；D3 括号参数表 ✓ Task 5；D4 org 报错 ✓ Task 10 Step 6；D5 默认节属性 ✓ Task 5；D6 双 writer 架构 ✓ Task 2/3/6。
- §3.1：前置 global ✓；extern 顺序无关 ✓；校验 1–5 ✓（Task 4）；SHN_UNDEF 进符号表 ✓；binding/type ✓（finalize + writer）；flat 下报错 ✓。
- §3.2：属性集与互斥 ✓；重开报错 ✓；公认默认 ✓；隐式默认节 ✓；resb/align 的 nobits 行为 ✓；sh_addralign ✓；flat 下报错 ✓。
- §3.3 表 A：纯常量/同节差 ✓；sym±const ✓；`$` ✓；跨节差报错 ✓；sym1+sym2/ext1−ext2/乘除报错 ✓。表 B：db 系列 ✓；mov r64/r32 ✓；call/jmp/jcc ✓；[sym+off] ✓；[abs sym] ✓；`$` ✓。本地标签不消解 ✓；带重定位字段不查值域 ✓；float/imm8 报错 ✓；PC 公式 addend=字段−4 ✓；rel8 短分支照旧 ✓；默认 RIP-relative ✓。
- §4：format 区分地址计算 ✓（assign_file_off、org_base=0 由 org 报错保证）；中间表示 ✓；lang_obj 模块 ✓；解析位置不动 parser/IR ✓；重定位收集点全在 lang_asm.c ✓。
- §5：header ✓；节布局 ✓；属性映射 ✓；符号表顺序（含本计划 Task 1 澄清的分组）✓；st_value/st_size=0/st_other ✓；nobits 不写字节 ✓；字符串表不去重 ✓。
- §6 CLI：`-f/--format` ✓；`--format=elf64` 要求 lang ✓；与 `--emit-asm` 互斥 ✓。测试组成：单元（test_lang_obj）✓；交叉核对 ✓；链接冒烟 ✓；CTest golden + 全量回归 ✓。文档同步清单 ✓（Task 11）。
- 用户新增决策 D7/D8/D9/D10 ✓（Task 1 + 对应实现/测试）。

**2. Placeholder scan：** 各任务步骤含具体代码/命令/断言值；HEX golden 期望文件为运行时生成 + readelf 核对后提交（程序化生成，非占位）；无 TBD/TODO。

**3. Type consistency：** `lang_asm_assemble(file, ir, opt, obj)` 在 Task 3 定义后各任务一致使用；`LangAsmOptions {branch_relax, format}` 全计划一致；`eval_write(field, has_reloc, name, sec_idx)` 签名在 Task 7/8/9 一致；`reloc_add(a, sec, off, type, name, sec_idx, addend)` 一致；`AsmReloc.sec_idx` 语义（-1 = 普通符号）在 finalize 与各调用点一致；`LANG_R_X86_64_*` 数值与 System V ABI 一致（8=14、16=12、32=10、32S=11、64=1、PC32=2、PLT32=4）；ELF 布局公式在 Task 6 测试断言与实现中一致。
