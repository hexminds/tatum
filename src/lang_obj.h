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
typedef enum {
    LANG_FMT_BIN = 0,
    LANG_FMT_ELF64 = 1,
    LANG_FMT_WIN64 = 2,   /* COFF AMD64，仅 bits 64（ADR-0045） */
    LANG_FMT_MACHO64 = 3, /* Mach-O x86-64，仅 bits 64（ADR-0047） */
    LANG_FMT_ELF32 = 4,   /* ELF32 i386，仅 bits 32（ADR-0048） */
    LANG_FMT_WIN32 = 5,   /* COFF i386，仅 bits 32（ADR-0048） */
    LANG_FMT_MACHO32 = 6, /* Mach-O i386，仅 bits 32（ADR-0048） */
    LANG_FMT_OMF = 7      /* OMF 目标文件，bits 16/32（ADR-0223、ADR-0224） */
} LangAsmFormat;

/* 重定位类型是**内部规范**，取值沿用 ELF64 x86-64 的编号（发射点不必为
 * 每个格式各写一份）。写 COFF 时由 writer 映射成 IMAGE_REL_AMD64_*
 * （ADR-0045 D3）：`64`→ADDR64、`32`/`32S`→ADDR32、`PC32`/`PLT32`→REL32；
 * `8`/`16` 在 COFF 里无对应类型，由发射阶段直接报错。 */

/* 节类型（sh_type 映射） */
typedef enum { LANG_SEC_PROGBITS = 0, LANG_SEC_NOBITS = 1 } LangSecType;

/* ELF64 x86-64 重定位类型（System V ABI）。
 * `GOTPC32`/`GOTPCREL` 对应 NASM 的 `wrt ..gotpc`（ADR-0090）；`GOT32`/
 * `GOT64`/`GOTOFF64` 对应 `..got`/`..gotoff`（ADR-0092）。ELF32 复用同一
 * 编号的 `GOT32`，其余由 writer 映射；`LANG_R_ELF32_PLT32`/
 * `LANG_R_ELF32_GOTOFF` 是只给 ELF32 用的 staging 编号（避免与 ELF64 的
 * 4/9 冲突），不会流到 ELF64 writer。 */
enum {
    LANG_R_X86_64_64       = 1,
    LANG_R_X86_64_PC32     = 2,
    LANG_R_X86_64_GOT32    = 3,
    LANG_R_X86_64_PLT32    = 4,
    LANG_R_X86_64_GOTPCREL = 9,
    LANG_R_X86_64_32    = 10,
    LANG_R_X86_64_32S   = 11,
    LANG_R_X86_64_16    = 12,
    LANG_R_X86_64_8     = 14,
    LANG_R_X86_64_GOTOFF64 = 25,
    LANG_R_X86_64_GOTPC32  = 26,
    LANG_R_X86_64_GOT64    = 27,
    LANG_R_ELF32_PLT32     = 1004,
    LANG_R_ELF32_GOTOFF    = 1009,
    /* ADR-0102 D3：CodeView 调试字段专用，writer 按机器写成 COFF
     * SECTION/SECREL（NASM 3.02 在 win32/win64 都用 0x0a/0x0b）。 */
    LANG_R_COFF_SECTION    = 1010,
    LANG_R_COFF_SECREL     = 1011,
    /* ADR-0223 D7：16 位 OMF 的段基址修正（`SEG sym`）；只有 OMF writer
     * 接受，字段宽度固定 16 位。 */
    LANG_R_SEG16           = 1012,
    /* ADR-0229：OMF 远指针（`jmp/call far <sym>`）。FAR16 为 16:16
     * 指针（2 字节偏移 + 2 字节选择子），FAR32 为 48 位指针（4+2）；
     * 只有 OMF writer 接受，分别写成 LOC=3 / LOC=11 的单条修正。 */
    LANG_R_FAR16           = 1013,
    LANG_R_FAR32           = 1014,
    /* ADR-0230：32 位 OMF 的段基址修正（`SEG sym` 的 4 字节字段），
     * 写成 LOC=13；16 位字段仍用 LANG_R_SEG16。 */
    LANG_R_SEG32           = 1015,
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
    bool           align_declared; /* 显式写过 `align=`（ADR-0082 D4：
                                    * nasm bin 首节只有显式对齐才抬 org） */
    uint8_t        bits;           /* 节位宽 16/32（ADR-0224）：OMF writer
                                    * 据此选 SEGDEF 的 P 位与记录宽度 */
    uint64_t       size;
    SBuf           bytes;
    LangObjReloc  *relocs;
    size_t         n_relocs, cap_relocs;
} LangObjSection;

/* 符号类型（内部枚举，取值与 ELF64 `STT_*` 对齐：0/1/2，见 ADR-0046
 * D4）。COFF 侧只有 `function` 有对应码（`Type = 0x0020`）；`object` 在
 * COFF 里无类型码，写 0——`IMAGE_SYM_TYPE_*` 那组是调试符号的基本类型，
 * 链接器不读。 */
typedef enum {
    LANG_SYM_NOTYPE = 0,
    LANG_SYM_OBJECT = 1,
    LANG_SYM_FUNC   = 2,
    LANG_SYM_IFUNC  = 10 /* STT_GNU_IFUNC，ADR-0093 */
} LangSymType;

/* 符号绑定（取值与 ELF `STB_*` 对齐，ADR-0093 D4）。 */
typedef enum {
    LANG_BIND_LOCAL  = 0,
    LANG_BIND_GLOBAL = 1,
    LANG_BIND_WEAK   = 2
} LangSymBind;

/* 符号可见性（取值与 ELF `STV_*` 对齐，ADR-0093 D4）。 */
typedef enum {
    LANG_VIS_DEFAULT   = 0,
    LANG_VIS_INTERNAL  = 1,
    LANG_VIS_HIDDEN    = 2,
    LANG_VIS_PROTECTED = 3
} LangSymVis;

/* 符号：section == -1 表示 UNDEF（extern）；offset 为节内偏移；
 * section_sym 为节符号（STT_SECTION，名同节名）；sym_type 由 `type`
 * 指令或 NASM `global sym:type` 声明，未声明为 NOTYPE。
 * bind/vis/private_extern 由 NASM 的 `weak`/`hidden`/… 与
 * `private_extern` 声明（ADR-0093）；`global` 布尔仍决定 LOCAL/非 LOCAL
 * 分组与 COFF StorageClass。 */
typedef struct {
    char        *name; /* 拥有所有权 */
    int          section;
    uint64_t     offset;
    bool         global;
    bool         section_sym;
    LangSymType  sym_type;
    LangSymBind  bind;
    LangSymVis   vis;
    bool         private_extern;
    /* OMF 公共符号（ADR-0223 D11）：`common name size[:align]` 声明。
     * section 仍为 -1（像外部符号），writer 写 COMDEF 而不是 EXTDEF；
     * 链接器在布局前把它分配进 `.common`。只有 16 位 OMF 会置位。 */
    bool         common;
    uint32_t     common_size;
    uint32_t     common_align;
} LangObjSym;

/* OMF 组（ADR-0223 D9）：组名 + 成员节下标（LangObj.section 下标）。
 * 组是节集合，不是输出节；只有 OMF writer 消费。组符号用
 * `LangObjSym.section == LANG_SEC_GROUP` 表示，`offset` 存组下标。 */
#define LANG_SEC_GROUP (-3)

typedef struct {
    char  *name; /* 拥有所有权 */
    int   *secs;
    size_t n_secs, cap_secs;
} LangObjGroup;

typedef struct {
    LangObjSection *secs;
    size_t          n_secs, cap_secs;
    LangObjSym     *syms; /* syms[0] 为 NULL 符号 */
    size_t          n_syms, cap_syms;
    LangObjGroup   *groups;
    size_t          n_groups, cap_groups;
    /* ADR-0082 D4：仅 `--syntax=nasm -f bin` 时由 lang_asm 置位。writer
     * 按节对齐写零填充；其余情况保持原有紧排。org_base 只参与对齐基准，
     * 不改变产物前缀（NASM 的 org 不写进文件）。 */
    bool            bin_section_align;
    uint64_t        org_base;
    /* ADR-0094 D1：`%pragma macho subsections_via_symbols` 生效时置位，
     * macho32/macho64 的 writer 把头 flags 写成
     * MACHO_MH_SUBSECTIONS_VIA_SYMBOLS。 */
    bool            macho_subsections_via_symbols;
    /* ADR-0102 D2：`-g` 时由 codeview  emitter 写入源文件名，COFF writer
     * 在符号表首部生成 `.file` + aux；非 win/无 -g 时为 NULL。 */
    char           *coff_debug_file;
} LangObj;

void lang_obj_init(LangObj *obj);
void lang_obj_free(LangObj *obj);

/* 追加节并返回其下标；name 会被复制。 */
int lang_obj_add_section(LangObj *obj, const char *name);

/* 追加符号并返回其下标（0 是 NULL 符号，调用方常用「建记录后置字段」
 * 的写法，如把 `type` 指令声明的类型写进 sym_type）。name 会被复制。 */
size_t lang_obj_add_sym(LangObj *obj, const char *name, int section,
                        uint64_t offset, bool global, bool section_sym);

/* 追加组并返回其下标（0 基）；name 会被复制。 */
int lang_obj_add_group(LangObj *obj, const char *name);

/* 把节下标加入组（去重）。 */
void lang_obj_group_add_sec(LangObj *obj, int group, int sec);

/* 设置 COFF `-g` 的 `.file` 源文件名；可重复调用，name 会被复制。 */
void lang_obj_set_debug_file(LangObj *obj, const char *name);

/* 向节的符号追加重定位项。 */
void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type,
                        int64_t addend, uint32_t sym);

/* flat binary：节按首次出现顺序拼接字节（与既有输出一致）。 */
void lang_obj_write_bin(const LangObj *obj, SBuf *out);

/* ELF64 ET_REL 目标文件（docs/design-object-files.md 第 5 节）。
 * 节布局：NULL → 用户节按首现顺序 → .rela.<name> 紧随对应节 →
 * .symtab → .strtab → .shstrtab。失败经 diag 上报并返回 false
 * （当前实现不会失败；保留失败通道）。 */
bool lang_obj_write_elf64(const LangObj *obj, SBuf *out);

/* ELF32 i386 ET_REL 目标文件（docs/design-object-files.md 第 9 节）。
 * 与 ELF64 同一套节序，但用 `.rel.<name>`（ELF32 的 REL 没有显式加数，
 * 加数由 writer 回填进被重定位的字段）。 */
bool lang_obj_write_elf32(const LangObj *obj, SBuf *out);

/* COFF AMD64 目标文件（win64，docs/design-object-files.md 第 7 节）。
 * 布局：文件头(20) → 节头表(40×N) → 节数据（按首现顺序紧接）→
 * 各节重定位（10 字节/项）→ 符号表（18 字节/项，含节符号的 aux）
 * → 字符串表（4 字节长度前缀）。不写 TimeDateStamp（ADR-0045 D5）；
 * `-g` 时首条写 `.file` + aux（ADR-0102 D2）。 */
bool lang_obj_write_win64(const LangObj *obj, SBuf *out);

/* Mach-O x86-64 目标文件（macho64，docs/design-object-files.md 第 8 节）。
 * 布局：头(32) → LC_SEGMENT_64(72+80×N) → LC_SYMTAB(24，无符号则省略)
 * → 节数据（按首现顺序，zerofill 不写）→ 各节重定位(8 字节/项) →
 * 符号表(16 字节/项) → 字符串表。加数不重写（ADR-0047 D5）。 */
bool lang_obj_write_macho64(const LangObj *obj, SBuf *out);

/* COFF i386 目标文件（win32，docs/design-object-files.md 第 9 节）。
 * 与 win64 同一套节头/符号/重定位结构（40/18/10 字节），只有 Machine
 * 与重定位类型不同；8/16 位重定位在发射阶段被拒（ADR-0048 D5）。 */
bool lang_obj_write_win32(const LangObj *obj, SBuf *out);

/* Mach-O i386 目标文件（macho32）。头 28 字节、LC_SEGMENT(56+68×N)、
 * nlist(12)；重定位全是 VANILLA(0)，靠 pcrel/length 区分（ADR-0048 D6）。 */
bool lang_obj_write_macho32(const LangObj *obj, SBuf *out);

/* 16 位 DOS OMF 目标文件（omf，ADR-0223）。
 * 记录：THEADR → LNAMES → SEGDEF* → PUBDEF → EXTDEF → LEDATA/FIXUPP* →
 * MODEND。只写 16 位偏移与 PC 相对修正；段基址修正在发射阶段被拒。 */
bool lang_obj_write_omf(const LangObj *obj, SBuf *out);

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
    ELF64_STB_WEAK     = 2,
    ELF64_STT_NOTYPE   = 0,
    ELF64_STT_OBJECT   = 1,
    ELF64_STT_FUNC     = 2,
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

/* ================================================================
 * ELF32 i386 磁盘结构（小端；ADR-0048）
 *
 * 与 ELF64 的差别不只是字段变窄：ELF32 用 **REL**（8 字节，无显式
 * 加数），加数必须写进被重定位的字段里——writer 因此要先复制节字节、
 * 按 `addend` 回填，再写文件。
 * ================================================================ */

enum {
    ELF32_EM_386     = 3,
    ELF32_ELFCLASS32 = 1,
    ELF32_SHT_REL    = 9,
    ELF32_EHDR_LEN   = 52, /* sizeof(Elf32Ehdr) */
    ELF32_SHDR_LEN   = 40, /* sizeof(Elf32Shdr) */
};

/* i386 重定位类型（System V ABI，gABI 表 4.9）。`GOTPC` 承载 `wrt ..gotpc`
 * 的 32 位非 PC 相对语义（ADR-0090 D4）；`GOT32`/`PLT32`/`GOTOFF` 承载
 * `wrt ..got`/`..plt`/`..gotoff`（ADR-0092）。 */
enum {
    LANG_R_386_32     = 1,
    LANG_R_386_PC32   = 2,
    LANG_R_386_GOT32  = 3,
    LANG_R_386_PLT32  = 4,
    LANG_R_386_GOTOFF = 9,
    LANG_R_386_GOTPC  = 10,
    LANG_R_386_16     = 20,
    LANG_R_386_8      = 22,
};

typedef struct {
    unsigned char e_ident[16];
    uint16_t      e_type;
    uint16_t      e_machine;
    uint32_t      e_version;
    uint32_t      e_entry;
    uint32_t      e_phoff;
    uint32_t      e_shoff;
    uint32_t      e_flags;
    uint16_t      e_ehsize;
    uint16_t      e_phentsize;
    uint16_t      e_phnum;
    uint16_t      e_shentsize;
    uint16_t      e_shnum;
    uint16_t      e_shstrndx;
} Elf32Ehdr; /* 52 字节 */

typedef struct {
    uint32_t sh_name;
    uint32_t sh_type;
    uint32_t sh_flags;
    uint32_t sh_addr;
    uint32_t sh_offset;
    uint32_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint32_t sh_addralign;
    uint32_t sh_entsize;
} Elf32Shdr; /* 40 字节 */

typedef struct {
    uint32_t      st_name;
    uint32_t      st_value;
    uint32_t      st_size;
    unsigned char st_info;
    unsigned char st_other;
    uint16_t      st_shndx;
} Elf32Sym; /* 16 字节 */

typedef struct {
    uint32_t r_offset;
    uint32_t r_info; /* sym << 8 | type */
} Elf32Rel; /* 8 字节 */

/* ================================================================
 * COFF AMD64 磁盘结构（小端；PE/COFF 规范 §5，ADR-0045）
 * ================================================================ */

enum {
    COFF_MACHINE_AMD64   = 0x8664,
    COFF_MACHINE_I386    = 0x014C,
    COFF_FILE_HEADER_LEN = 20,
    COFF_SECTION_HDR_LEN = 40,
    COFF_SYM_LEN         = 18,
    COFF_RELOC_LEN       = 10,
    COFF_SYM_NAME_MAX    = 8,

    /* 节特征位（IMAGE_SCN_*） */
    COFF_SCN_CNT_CODE        = 0x00000020,
    COFF_SCN_CNT_INIT_DATA   = 0x00000040,
    COFF_SCN_CNT_UNINIT_DATA = 0x00000080,
    COFF_SCN_ALIGN_1BYTES    = 0x00100000,
    COFF_SCN_ALIGN_2BYTES    = 0x00200000,
    COFF_SCN_ALIGN_4BYTES    = 0x00300000,
    COFF_SCN_ALIGN_8BYTES    = 0x00400000,
    COFF_SCN_ALIGN_16BYTES   = 0x00500000,
    COFF_SCN_MEM_DISCARDABLE = 0x02000000u,  /* 调试节（ADR-0101 / TC-139） */
    COFF_SCN_ALIGN_32BYTES   = 0x00600000,
    COFF_SCN_ALIGN_64BYTES   = 0x00700000,
    COFF_SCN_ALIGN_128BYTES  = 0x00800000,
    COFF_SCN_ALIGN_256BYTES  = 0x00900000,
    COFF_SCN_ALIGN_512BYTES  = 0x00A00000,
    COFF_SCN_ALIGN_1024BYTES = 0x00B00000,
    COFF_SCN_ALIGN_2048BYTES = 0x00C00000,
    COFF_SCN_ALIGN_4096BYTES = 0x00D00000,
    COFF_SCN_ALIGN_8192BYTES = 0x00E00000,
    COFF_SCN_MEM_EXECUTE     = 0x20000000,
    COFF_SCN_MEM_READ        = 0x40000000,
    COFF_SCN_MEM_WRITE       = 0x80000000,

    /* 符号存储类（IMAGE_SYM_CLASS_*） */
    COFF_SYM_CLASS_EXTERNAL = 2,
    COFF_SYM_CLASS_STATIC   = 3,
    COFF_SYM_CLASS_DEBUG    = 103, /* `-g` 的 `.file`（ADR-0102 D2） */

    /* 符号 Type 字段：只有函数有码（`DTYPE_FUNCTION << 4`，ADR-0046 D4） */
    COFF_SYM_DTYPE_FUNCTION = 0x0020,

    /* AMD64 重定位类型（IMAGE_REL_AMD64_*） */
    COFF_REL_AMD64_ADDR64  = 0x0001,
    COFF_REL_AMD64_ADDR32  = 0x0002,
    COFF_REL_AMD64_ADDR32NB = 0x0003,
    COFF_REL_AMD64_REL32   = 0x0004,
    COFF_REL_AMD64_SECTION = 0x000A,
    COFF_REL_AMD64_SECREL  = 0x000B,
    /* NASM 3.02 的 win32 CodeView 调试字段也写 0x0a/0x0b（ADR-0102 D3）。 */
    COFF_REL_I386_SECTION  = 0x000A,
    COFF_REL_I386_SECREL   = 0x000B,

    /* i386 重定位类型（IMAGE_REL_I386_*）。只有 DIR32 / REL32 与内部
     * 类型对得上；16/8 位在 COFF i386 里没有可用类型（DIR16/REL16 存在
     * 但 NASM 与 PE 链接器都不接受对象文件使用），发射阶段即拒收。 */
    COFF_REL_I386_DIR32 = 0x0006,
    COFF_REL_I386_REL32 = 0x0014,
};

typedef struct {
    uint16_t Machine;
    uint16_t NumberOfSections;
    uint32_t TimeDateStamp; /* 恒 0：可复现（ADR-0045 D5） */
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    uint16_t SizeOfOptionalHeader; /* 恒 0 */
    uint16_t Characteristics;      /* 恒 0（对象文件） */
} CoffFileHeader; /* 20 字节 */

typedef struct {
    unsigned char Name[8]; /* 超过 8 字节写 "/<字符串表偏移>" */
    uint32_t VirtualSize;  /* 对象文件恒 0，与 NASM 一致 */
    uint32_t VirtualAddress;
    uint32_t SizeOfRawData; /* NOBITS 写节大小，PointerToRawData 为 0 */
    uint32_t PointerToRawData;
    uint32_t PointerToRelocations;
    uint32_t PointerToLinenumbers;
    uint16_t NumberOfRelocations;
    uint16_t NumberOfLinenumbers;
    uint32_t Characteristics;
} CoffSectionHeader; /* 40 字节 */

typedef struct {
    unsigned char Name[8];
    uint32_t Value;
    int16_t  SectionNumber; /* 1 基；0 = UNDEF；-2 = 调试 */
    uint16_t Type;
    uint8_t  StorageClass;
    uint8_t  NumberOfAuxSymbols;
} CoffSym; /* 18 字节 */

typedef struct {
    uint32_t VirtualAddress;
    uint32_t SymbolTableIndex;
    uint16_t Type;
} CoffReloc; /* 10 字节 */

/* ================================================================
 * Mach-O（macho64）磁盘结构与常量（ADR-0047）
 * ================================================================ */

enum {
    MACHO_MAGIC_64      = 0xFEEDFACFu,
    MACHO_MAGIC_32      = 0xFEEDFACEu,
    MACHO_CPU_TYPE_X86_64 = 0x01000007,
    MACHO_CPU_SUBTYPE_X86_64_ALL = 3,
    MACHO_CPU_TYPE_I386 = 7,
    MACHO_CPU_SUBTYPE_I386_ALL = 3,
    MACHO_FILETYPE_OBJECT = 1, /* MH_OBJECT */
    MACHO_MH_SUBSECTIONS_VIA_SYMBOLS = 0x2000, /* 头 flags（ADR-0094 D1） */

    MACHO_HEADER_LEN      = 32,
    MACHO_HEADER_LEN_32   = 28, /* 32 位头没有 reserved 字段 */
    MACHO_LC_SEGMENT      = 0x01,
    MACHO_LC_SEGMENT_64   = 0x19,
    MACHO_LC_SYMTAB       = 0x02,
    MACHO_SEGMENT_CMD_LEN = 72, /* 不含节头 */
    MACHO_SEGMENT_CMD_LEN_32 = 56,
    MACHO_SECTION_LEN     = 80,
    MACHO_SECTION_LEN_32  = 68,
    MACHO_SYMTAB_CMD_LEN  = 24,
    MACHO_NLIST_LEN       = 16,
    MACHO_NLIST_LEN_32    = 12,
    MACHO_RELOC_LEN       = 8,
    MACHO_NAME_MAX        = 16, /* 段名/节名各 16 字节（含 NUL） */

    /* 节类型（低字节）与属性位 */
    MACHO_S_REGULAR             = 0x00,
    MACHO_S_ZEROFILL            = 0x01,
    MACHO_S_ATTR_LOC_RELOC      = 0x00000100,
    MACHO_S_ATTR_EXT_RELOC      = 0x00000200,
    MACHO_S_ATTR_SOME_INSTRUCTIONS = 0x00000400,
    MACHO_S_ATTR_DEBUG          = 0x02000000u, /* __DWARF 调试节（ADR-0101） */
    MACHO_S_ATTR_PURE_INSTRUCTIONS = 0x80000000u,

    /* nlist_64.n_type */
    MACHO_N_UNDF = 0x00,
    MACHO_N_SECT = 0x0E,
    MACHO_N_EXT  = 0x01,
    MACHO_N_PEXT = 0x10, /* private extern（ADR-0093；仅已定义符号发射） */

    /* 重定位类型（X86_64_RELOC_*） */
    MACHO_X86_64_RELOC_UNSIGNED = 0,
    MACHO_X86_64_RELOC_SIGNED   = 1,
    MACHO_X86_64_RELOC_BRANCH   = 2,
    /* i386 只有一种类型，pcrel/length 携带全部语义 */
    MACHO_GENERIC_RELOC_VANILLA = 0,

    /* 重定位 length 字段（log2 字节数） */
    MACHO_RELOC_LEN_1 = 0,
    MACHO_RELOC_LEN_2 = 1,
    MACHO_RELOC_LEN_4 = 2,
    MACHO_RELOC_LEN_8 = 3,
};

typedef struct {
    uint32_t magic;
    int32_t  cputype;
    int32_t  cpusubtype;
    uint32_t filetype;
    uint32_t ncmds;
    uint32_t sizeofcmds;
    uint32_t flags;
    uint32_t reserved;
} MachoHeader; /* 32 字节 */

typedef struct {
    uint32_t cmd;
    uint32_t cmdsize;
    char     segname[MACHO_NAME_MAX];
    uint64_t vmaddr;
    uint64_t vmsize;
    uint64_t fileoff;
    uint64_t filesize;
    int32_t  maxprot;
    int32_t  initprot;
    uint32_t nsects;
    uint32_t flags;
} MachoSegment64; /* 72 字节，节头紧随其后 */

typedef struct {
    char     sectname[MACHO_NAME_MAX];
    char     segname[MACHO_NAME_MAX];
    uint64_t addr;
    uint64_t size;
    uint32_t offset;
    uint32_t align; /* log2 */
    uint32_t reloff;
    uint32_t nreloc;
    uint32_t flags;
    uint32_t reserved1;
    uint32_t reserved2;
    uint32_t reserved3;
} MachoSection64; /* 80 字节 */

typedef struct {
    uint32_t cmd;
    uint32_t cmdsize;
    uint32_t symoff;
    uint32_t nsyms;
    uint32_t stroff;
    uint32_t strsize;
} MachoSymtabCommand; /* 24 字节 */

typedef struct {
    uint32_t n_strx;
    uint8_t  n_type;
    uint8_t  n_sect;
    uint16_t n_desc;
    uint64_t n_value;
} MachoNlist64; /* 16 字节 */

typedef struct {
    int32_t  r_address;
    uint32_t r_info; /* symnum:24 | pcrel:1 | length:2 | extern:1 | type:4 */
} MachoReloc; /* 8 字节 */

#endif /* TATUM_LANG_OBJ_H */
