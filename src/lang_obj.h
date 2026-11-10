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

/* ELF64 ET_REL 目标文件（docs/design-object-files.md 第 5 节）。
 * 节布局：NULL → 用户节按首现顺序 → .rela.<name> 紧随对应节 →
 * .symtab → .strtab → .shstrtab。失败经 diag 上报并返回 false
 * （当前实现不会失败；保留失败通道）。 */
bool lang_obj_write_elf64(const LangObj *obj, SBuf *out);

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
