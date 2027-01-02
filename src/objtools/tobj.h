/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* tobj.h — the lossless object model behind `tatum-objdump` / `tatum-objcopy`
 * (ADR-0314 D3, TC-537).
 *
 * `Tobj` is a read model: every field the reporters need is decoded into it,
 * and everything the decoder does not understand is either preserved verbatim
 * (`raw` slices, load-command blobs, OMF record list) or rejected loudly by
 * the loader. Nothing here knows how to *write* a file — the M2+ rewriters
 * build their output from this model plus the preserved raw slices.
 *
 * The model deliberately does not touch `LangObj` / `lang_obj_*`: those are
 * the assembler's *output* writers and carry no comments, debug payloads or
 * unknown section types, which is exactly what an inspector must show
 * (ADR-0314 D3, rejected alternative "extend `LangObj` + `lang_obj_*`").
 *
 * Values are stored host-endian and widened to 64 bits. Raw byte order,
 * field width and on-disk offsets stay reachable (`raw`, `raw_flags`,
 * `file_offset`) so a reporter can print them and a rewriter can preserve
 * them byte-for-byte.
 */

#ifndef TATUM_TOBJ_H
#define TATUM_TOBJ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Container formats the loaders understand. `TOBJ_FMT_BIN` is the flat
 * escape hatch: no headers, one synthetic section, no symbols. */
typedef enum {
    TOBJ_FMT_NONE = 0,
    TOBJ_FMT_ELF,
    TOBJ_FMT_COFF,  /* COFF object and PE/COFF image (both share the section table) */
    TOBJ_FMT_MACHO, /* MH_OBJECT, MH_EXECUTE, ... */
    TOBJ_FMT_OMF,   /* Intel/Microsoft OMF 8086/386 object module */
    TOBJ_FMT_BIN
} TobjFormat;

/* Normalized section flags (format-specific bits stay in `raw_flags`). */
enum {
    TOBJ_SEC_CODE = 0x0001u,
    TOBJ_SEC_DATA = 0x0002u,
    TOBJ_SEC_BSS = 0x0004u,
    TOBJ_SEC_RODATA = 0x0008u,
    TOBJ_SEC_DEBUG = 0x0010u,
    TOBJ_SEC_TLS = 0x0020u,
    TOBJ_SEC_DISCARD = 0x0040u,
    TOBJ_SEC_INFO = 0x0080u
};

/* Normalized section indices (values follow ELF's reserved range so that
 * every format can reuse them). */
enum {
    TOBJ_SHN_UNDEF = 0,
    TOBJ_SHN_ABS = 0xfff1u,
    TOBJ_SHN_COMMON = 0xfff2u,
    TOBJ_SHN_XINDEX = 0xffffu
};

/* Normalized symbol binding / type / visibility. */
enum { TOBJ_BIND_LOCAL = 0, TOBJ_BIND_GLOBAL, TOBJ_BIND_WEAK, TOBJ_BIND_UNKNOWN };
enum {
    TOBJ_TYPE_NOTYPE = 0,
    TOBJ_TYPE_OBJECT,
    TOBJ_TYPE_FUNC,
    TOBJ_TYPE_SECTION,
    TOBJ_TYPE_FILE,
    TOBJ_TYPE_DEBUG,
    TOBJ_TYPE_UNKNOWN
};
enum { TOBJ_VIS_DEFAULT = 0, TOBJ_VIS_HIDDEN, TOBJ_VIS_PROTECTED, TOBJ_VIS_INTERNAL };

/* Normalized machine classes. Unknown machines keep `raw_machine`. */
enum {
    TOBJ_CPU_UNKNOWN = 0,
    TOBJ_CPU_I8086,
    TOBJ_CPU_I386,
    TOBJ_CPU_X86_64,
    TOBJ_CPU_ARM,
    TOBJ_CPU_ARM64
};

typedef struct {
    uint64_t offset; /* byte offset inside the owning section */
    uint32_t type;   /* raw format-specific relocation/fixup type */
    uint32_t sym;    /* symbol table index, TOBJ_SYM_NONE when absent */
    int64_t addend;
    bool has_addend;
    uint32_t macho_raw_word1; /* packed Mach-O r_info word for lossless emit */
    bool has_macho_raw;
} TobjReloc;

#define TOBJ_SYM_NONE 0xffffffffu

typedef struct {
    char *name;
    uint32_t type;  /* raw format-specific section type */
    uint32_t flags; /* TOBJ_SEC_* union */
    uint32_t raw_flags;
    uint64_t addr; /* virtual address (0 when the format has none) */
    uint64_t size;
    uint64_t offset; /* file offset of the payload; meaningless for NOBITS */
    uint64_t addralign;
    uint64_t entsize;
    uint32_t link;
    uint32_t info;
    uint8_t *data; /* NULL for NOBITS / SHT_NOBITS-like sections */
    size_t data_len;
    TobjReloc *relocs;
    size_t n_relocs;
    uint32_t coff_vsize;       /* COFF/PE raw VirtualSize */
    uint32_t coff_linenum_off; /* COFF/PE PointerToLinenumbers */
    uint16_t coff_n_linenum;   /* COFF/PE NumberOfLinenumbers */
    char macho_segname[17];    /* Mach-O owning segment name */
    uint32_t macho_align_pow;  /* Mach-O align exponent (section alignment = 2^p) */
    uint32_t macho_reloff;     /* Mach-O original file offset of relocs */
    uint32_t macho_reserved1;  /* Mach-O section reserved1 */
    uint32_t macho_reserved2;  /* Mach-O section reserved2 */
    uint32_t macho_reserved3;  /* Mach-O section reserved3 (64-bit only) */
} TobjSection;

typedef struct {
    char *name;
    uint64_t value;
    uint64_t size;
    uint32_t shndx;    /* normalized section index, TOBJ_SHN_UNDEF/ABS/COMMON */
    uint8_t bind;      /* TOBJ_BIND_* */
    uint8_t type;      /* TOBJ_TYPE_* */
    uint8_t vis;       /* TOBJ_VIS_* */
    uint8_t other;     /* raw st_other / n_desc / OMF attributes */
    uint32_t raw_type; /* raw format-specific n_type / storage class */
    uint8_t table;     /* 0 = static table (symtab), 1 = dynamic table (dynsym) */
} TobjSymbol;

/* Program header (ELF). */
typedef struct {
    uint32_t type;
    uint32_t flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} TobjPhdr;

/* Mach-O segment plus its section count (sections live in `Tobj.secs`). */
typedef struct {
    char *name;
    uint64_t vmaddr, vmsize, fileoff, filesize;
    uint32_t maxprot, initprot, nsects, flags;
} TobjSegment;

/* Mach-O load command, preserved verbatim so `-p` can dump unknown ones. */
typedef struct {
    uint32_t cmd;
    uint32_t cmdsize;
    const uint8_t *raw;
} TobjLoadCmd;

/* OMF record skeleton, in file order (ADR-0314 D3: OMF keeps a record list). */
typedef struct {
    uint8_t type;
    uint32_t offset; /* offset of the record's first byte (the type byte) */
    uint32_t len;    /* payload length after the type byte, checksum excluded */
} TobjOmfRec;

/* PE directory entry (data directory / COFF debug table). */
typedef struct {
    uint32_t tag; /* IMAGE_DIRECTORY_ENTRY_* or 0 for the raw table */
    uint64_t addr;
    uint64_t size;
} TobjDir;

typedef struct {
    TobjFormat fmt;
    int bits; /* 16 / 32 / 64 */
    int cpu;  /* TOBJ_CPU_* */
    bool big_endian;
    uint32_t raw_machine;
    uint32_t file_flags;
    uint64_t entry;

    TobjSection *secs;
    size_t n_secs;
    TobjSymbol *syms;
    size_t n_syms;

    /* ELF */
    TobjPhdr *phdrs;
    size_t n_phdrs;
    uint16_t elf_type;
    uint8_t elf_osabi;
    uint8_t elf_abiversion;
    uint32_t elf_shstrndx;

    /* Mach-O */
    TobjSegment *segs;
    size_t n_segs;
    TobjLoadCmd *cmds;
    size_t n_cmds;
    uint32_t macho_cpusubtype;
    uint32_t macho_filetype;
    uint32_t macho_flags;
    uint8_t *macho_symtab_raw; /* raw nlist / nlist_64 table bytes */
    uint32_t macho_symtab_n;   /* number of nlist entries */
    uint8_t *macho_strtab_raw; /* raw LC_SYMTAB string table bytes */
    uint32_t macho_strtab_len;
    bool macho_modified; /* true when structural edits require repacking */
    bool omf_modified;   /* true when edits were requested on an OMF input */

    /* COFF / PE */
    uint32_t coff_timestamp;
    uint32_t coff_nsyms;
    uint32_t coff_symoff;
    bool is_pe_image;
    uint32_t pe_magic;
    uint64_t image_base;
    uint32_t pe_subsystem;
    uint32_t pe_dll_chars;
    uint32_t pe_align_section;
    uint32_t pe_align_file;
    uint32_t pe_os_version[2];
    uint32_t pe_image_version[2];
    uint32_t pe_subsys_version[2];
    TobjDir dirs[16];
    size_t n_dirs;
    uint8_t *coff_symtab_raw; /* raw 18-byte records including aux entries */
    uint32_t coff_symtab_n;
    uint8_t *coff_strtab_raw; /* raw string table including 4-byte length prefix */
    uint32_t coff_strtab_len;
    uint8_t *pe_dos_stub; /* bytes [0 .. e_lfanew) for PE images */
    size_t pe_dos_stub_len;
    uint8_t *pe_opt_raw; /* exact Optional Header bytes for PE images */
    uint16_t pe_opt_len;

    /* OMF */
    char *omf_module; /* THEADR/LNAMES module name */
    TobjOmfRec *omf_recs;
    size_t n_omf_recs;

    /* Provenance: bytes are borrowed from the caller's buffer. */
    const uint8_t *raw;
    size_t raw_len;
    const char *member; /* archive member name, NULL for a plain file */
    uint64_t member_offset;
} Tobj;

/* Diagnostics produced by the loaders. The tool maps `code` to its own
 * prefix (OD); the loader only fills the stable suffix. */
typedef struct {
    char code[6]; /* "007" etc., without the two-letter prefix */
    char message[200];
} TobjError;

void tobj_init(Tobj *o);
void tobj_free(Tobj *o);

/* Format / machine spelling used by `-f` and diagnostics. */
const char *tobj_format_name(const Tobj *o);
const char *tobj_cpu_name(const Tobj *o);
const char *tobj_bind_name(uint8_t bind);
const char *tobj_symtype_name(uint8_t type);
const char *tobj_vis_name(uint8_t vis);

/* Section lookup; returns NULL when out of range. */
const TobjSection *tobj_section(const Tobj *o, uint32_t idx);
const char *tobj_section_name(const Tobj *o, uint32_t idx);
bool tobj_section_is_code(const Tobj *o, uint32_t idx);

/* Symbol lookup; NULL when out of range. */
const TobjSymbol *tobj_symbol(const Tobj *o, uint32_t idx);

/* Human-readable relocation/fixup type. Returns a static string when the
 * table knows the type, otherwise formats "<fmt> type 0x<hex>" into `buf`. */
const char *tobj_reloc_name(const Tobj *o, uint32_t type, char *buf, size_t cap);

/* Detect the container format from the leading bytes (ADR-0314 D2: the
 * command line stays GNU-compatible, so detection is content-based). */
TobjFormat tobj_detect(const uint8_t *data, size_t len);

#endif /* TATUM_TOBJ_H */
