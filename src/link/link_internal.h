/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LINK_INTERNAL_H
#define TATUM_LINK_INTERNAL_H

/* tatum-link 内部接口（ADR-0219 / TC-308）。
 *
 * 首批只处理 COFF AMD64 目标文件与 PE32+ 可执行文件。模块边界：
 *   link_coff.c   目标文件读取 → LinkImage
 *   link_merge.c  节合并、符号登记与查找
 *   link_import.c DLL 导出表读取、导入表与跳转桩
 *   link_pe.c     PE32+ 布局与磁盘写出
 *   link_main.c   命令行与阶段编排
 *
 * 诊断统一走 diag_*_c，码段 LK001–LK011；文件级错误传输入路径，工具级
 * 错误传 "tatum-link"。 */

#include "compat.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 内部重定位类型。前六项与 COFF AMD64 的 IMAGE_REL_AMD64_* 一一对应；
 * 后五项供 ELF64 使用（ADR-0220）。 */
typedef enum {
    LINK_R_ADDR64 = 0,
    LINK_R_ADDR32,
    LINK_R_ADDR32NB,
    LINK_R_REL32,
    LINK_R_SECTION,
    LINK_R_SECREL,
    LINK_R_PC32,   /* S + A - P */
    LINK_R_PLT32,  /* S + A - P；导入时 S 指向 .plt 桩 */
    LINK_R_ABS32S, /* 符号扩展的 32 位绝对地址 */
    LINK_R_ABS16,
    LINK_R_ABS8,
    LINK_R_PC16,     /* 16 位 PC 相对：S + A - (P + 2)（OMF，ADR-0223） */
    LINK_R_SEG16,    /* 16 位段基址：目标节 rva / 16 + A（OMF，ADR-0223 D7） */
    LINK_R_FAR16,    /* 16:16 远指针：偏移 + 段落号（OMF，ADR-0229） */
    LINK_R_FAR32,    /* 48 位远指针：偏移写 VA、选择子写 0（OMF，ADR-0229） */
    LINK_R_SEG32,    /* 32 位模块的选择子半条：只校验目标，字段写 0 */
    LINK_R_BASE32,   /* 32 位段基址（LOC=13）：PE32 平坦模型写 4 字节 0
                      * （OMF，ADR-0230） */
    LINK_R_GOTPCREL, /* ELF64 GOTPCREL/GOTPCRELX/REX_GOTPCRELX (ADR-0270 Slice D) */
    LINK_R_GOTPC32,  /* ELF64 GOTPC32: GOT + A - P */
    LINK_R_GOTOFF64, /* ELF64 GOTOFF64: S + A - GOT */
    LINK_R_TPOFF32   /* ELF64 local-exec TLS: (S + A) - TLS block end (ADR-0283 D6) */
} LinkRelocKind;

/* OMF FIXUPP 的 frame（ADR-0223 D9）：target 取目标自身的 frame（组内
 * 目标取组基址，否则取节基址）；group/section 取显式 frame。 */
typedef enum { LINK_FRAME_TARGET = 0, LINK_FRAME_GROUP = 1, LINK_FRAME_SECTION = 2 } LinkFrameKind;

typedef struct {
    LinkRelocKind kind;
    uint32_t offset; /* 所属输出节内偏移 */
    int64_t addend;
    char *sym;      /* 符号名（拥有所有权）；SECTION/SECREL 时为 NULL */
    int target_sec; /* SECTION/SECREL 的目标输出节 */
    LinkFrameKind frame_kind;
    int frame_sec; /* LINK_FRAME_SECTION 的节 */
    int frame_grp; /* LINK_FRAME_GROUP 的组 */
} LinkReloc;

typedef struct {
    char *name; /* 拥有所有权；输出节名最多 8 字节 */
    uint32_t flags;
    uint32_t align;
    bool bss;
    bool debug;    /* .debug_* 非可分配节（ADR-0247 D4），仅 -g 时写出 */
    uint8_t *data; /* 拥有所有权；bss 为 NULL */
    size_t size;
    uint32_t rva;
    uint32_t file_off;
    uint32_t raw_size;
    /* Linker-script address model (ADR-0279 D4): valid when img->script_mode.
     * claimed records whether any input claimed this output section as
     * PROGBITS (1) or NOBITS (2), to reject mixing with LK032. */
    uint64_t vma;
    uint64_t lma;
    uint8_t claimed;
    LinkReloc *relocs;
    size_t n_relocs;
    size_t cap_relocs;
} LinkOutSection;

/* sec：>=0 已定义；-1 未定义；-2 绝对符号（off 即值）。common 为真时
 * sec 仍为 -1，大小/对齐在布局前由 link_omf 分配（ADR-0223 D11）。 */
typedef struct {
    char *name;
    int sec;
    uint64_t off;
    int bind; /* 0 局部、1 全局、2 弱 */
    int type; /* 0 未知、1 OBJECT、2 FUNC（ELF 导入用） */
    bool strong;
    bool used; /* 至少被一条重定位引用 */
    bool common;
    /* 未定义时先登记为边界符号候选（ADR-0245 D2）；真实定义到达时清除。 */
    bool synth;
    uint32_t common_size;
    uint32_t common_align;
} LinkSym;

typedef struct {
    char *dll;  /* 导入描述中的 DLL 名 */
    char *name; /* 导入函数名；按序号导入时为 NULL */
    uint32_t hint;
    bool by_ordinal;       /* true = 按序号导入（hint 存 16 位 ordinal） */
    bool data;             /* data import: no code thunk, symbol is the data slot (ADR-0283) */
    int sym_idx;           /* PE __imp_ data import target LinkSym index, -1 otherwise */
    uint32_t thunk_off;    /* .text 内的桩偏移 */
    uint32_t ilt_off;      /* .idata 内的 ILT 槽偏移 */
    uint32_t iat_off;      /* .idata 内的 IAT 槽偏移 */
    uint32_t hintname_off; /* .idata 内的 hint/name 偏移 */
    uint32_t dllname_off;  /* .idata 内的 DLL 名偏移（同组共享） */
    uint32_t desc_off;     /* .idata 内的描述符偏移（同组共享） */
} LinkImport;

/* OMF 组（ADR-0223 D9）：按组名合并，成员是输出节下标。 */
typedef struct {
    char *name;
    int *secs;
    size_t n_secs, cap_secs;
} LinkGroup;

/* reflect 元数据分块（ADR-0251）：每个输入对象追加 .tatum.symtab /
 * .tatum.strtab 时记下输出节内起点与所属输入对象编号（img->n_inputs），
 * link_tatum_merge() 按同一编号配对后修正每条记录的 name_off。 */
typedef struct {
    uint32_t base;  /* 输出节内起始偏移 */
    size_t len;     /* 本次追加的字节数 */
    unsigned input; /* 所属输入对象的编号 */
} LinkTatumChunk;

/* .symtab 符号（ADR-0247 D3）：-g 静态 ELF64 时按输入顺序登记，
 * 写出时局部在前、全局/弱在后。type 保留输入 ELF 的 STT_* 低 4 位。 */
typedef struct {
    char *name; /* 真实符号名（拥有所有权） */
    int sec;    /* >=0 输出节；-1 未定义；-2 绝对（off 即值） */
    uint64_t off;
    int bind; /* 0 局部、1 全局、2 弱 */
    int type; /* STT_NOTYPE=0、STT_OBJECT=1、STT_FUNC=2 等 */
    uint64_t size;
} LinkDbgSym;

/* Deferred COFF input (TC-468): a parsed input waiting for the flush that runs
 * COMDAT selection across all pending inputs before merging them in order. */
typedef struct {
    char *name; /* owned section name */
    uint32_t size;
    uint32_t flags;
    bool bss;
    bool dropped; /* pre-dropped, COMDAT loser, or associative drop */
    bool comdat;  /* IMAGE_SCN_LNK_COMDAT */
    /* Archive-member LARGEST replacement (BUG-073 boundary): the earlier copy
     * was already merged, so its leader symbol is redirected to this section. */
    bool replace_leader;
    uint8_t sel;    /* IMAGE_COMDAT_SELECT_* (0 when absent) */
    uint16_t assoc; /* 1-based associated section for sel 5 */
    char *leader;   /* owned COMDAT leader symbol name */
    uint8_t *bytes; /* owned raw bytes; NULL for bss or empty */
    int merged;     /* output section index, -1 when dropped */
    uint64_t base;  /* offset within the output section */
} CoffPendSec;

typedef struct {
    char *name; /* owned symbol name (NULL for aux slots) */
    uint32_t value;
    int16_t secnum;
    uint16_t type;
    uint8_t storage;
    bool primary; /* false for aux slots */
} CoffPendSym;

typedef struct {
    uint32_t vaddr;
    uint32_t symidx;
    uint16_t type;
} CoffPendReloc;

typedef struct {
    char *src; /* owned input name */
    bool is64;
    CoffPendSec *secs;
    uint16_t nsec;
    CoffPendSym *syms;
    uint32_t nsyms;
    CoffPendReloc **relocs; /* per section, NULL when none */
    size_t *nrelocs;
} CoffPending;

/* COFF COMDAT selection record (ADR-0270 Slice C / TC-447). */
typedef struct {
    char *name;
    uint8_t sel;
    uint32_t size;
    uint8_t *data;       /* owned copy of raw bytes for EXACT_MATCH; NULL for bss */
    CoffPendSec *winner; /* pending section supplying the kept copy (NULL after flush) */
} LinkComdat;

/* ELF64 GOT slot entry (ADR-0270 Slice D / TC-448). */
typedef struct {
    char *sym;
    uint32_t slot_off;
} LinkGotEntry;

/* Export table entry (ADR-0280 D1/D3/TC-464): PE DLL exports and the ELF64
 * --export filter. ordinal is 0 until link_export_finalize() assigns it. */
typedef struct {
    char *name;       /* exported name (owned) */
    char *internal;   /* internal symbol name (owned) */
    uint32_t ordinal; /* PE ordinal, 0 = unassigned */
} LinkExport;

/* Dynamic symbol exported by ELF64 -shared (ADR-0280 D4). */
typedef struct {
    char *name;        /* owned */
    uint32_t symidx;   /* index into .dynsym */
    uint32_t name_off; /* .dynstr offset, filled by link_elf_fixup() */
    int bind;          /* 0 local, 1 global, 2 weak (LinkSym convention) */
    int type;          /* 0 unknown, 1 OBJECT, 2 FUNC */
} LinkDynExport;

/* One .rela.dyn entry computed by link_elf_fixup() (ADR-0280 D4). */
typedef struct {
    uint64_t offset; /* r_offset: field VA */
    uint32_t type;   /* R_X86_64_RELATIVE(8) / R_X86_64_64(1) / GLOB_DAT(6) */
    uint32_t symidx; /* .dynsym index for type 1/6; 0 for RELATIVE */
    int64_t addend;
} LinkDynReloc;

/* PE -g CodeView inputs (TC-525 / BUG-091): one chunk per input .debug$S /
 * .debug$T section appended to an output section, and the length of the last
 * merged stream per output section. */
typedef struct {
    uint32_t sec;       /* output section index */
    uint32_t off;       /* chunk offset inside the output section */
    uint32_t size;      /* raw chunk length */
    uint32_t text_base; /* base of this input's .text chunk in merged .text */
} LinkCvChunk;

typedef struct {
    uint32_t sec;
    uint32_t len;
} LinkCvSecLen;

typedef struct {
    LinkOutSection *secs;
    size_t n_secs, cap_secs;
    LinkComdat *comdats;
    size_t n_comdats, cap_comdats;
    /* Deferred COFF inputs (TC-468); merged and freed by link_coff_flush(). */
    CoffPending *pending_coff;
    size_t n_pending_coff, cap_pending_coff;
    LinkGotEntry *got_entries;
    size_t n_got_entries, cap_got_entries;
    LinkSym *syms;
    size_t n_syms, cap_syms;
    LinkGroup *groups;
    size_t n_groups, cap_groups;
    LinkImport *imports;
    size_t n_imports, cap_imports;
    /* 目标位宽：0 未定、32、64（ADR-0222 D1）。首个输入定宽。 */
    unsigned bits;
    uint64_t image_base;
    /* ELF 静态输出的物理加载地址（VMA/LMA 分离，ADR-0240 D2）；has_lma 为假时
     * PT_LOAD 的 p_paddr 等于 p_vaddr。 */
    uint64_t lma_base;
    bool has_lma;
    uint32_t entry_rva;
    uint64_t entry_vma; /* full 64-bit entry address in script mode */
    /* 16 位 OMF 的入口：输出节下标与该节内偏移（ADR-0223）。 */
    int entry_sec;
    uint32_t entry_off;
    uint32_t size_of_image;
    uint32_t size_of_headers;
    unsigned n_inputs; /* 已读入的目标文件数，用于局部符号唯一名 */
    /* 输入含 COFF（PE 目标）；边界符号只在该格式合成（ADR-0245 D5）。 */
    bool coff;
    bool kex; /* Validate original COFF section permissions for static KEX. */
    /* 导入目录在 .idata 内的位置；无导入时为 0。 */
    uint32_t import_dir_off;
    uint32_t import_dir_size;
    uint32_t iat_off;
    uint32_t iat_size;
    /* ELF64 动态链接（TC-309）：DT_NEEDED 的库名，按首次使用顺序。 */
    char **needed;
    size_t n_needed, cap_needed;
    /* --section-first（ADR-0246 D4）：保留原名并置前的节名（binary 专用）。 */
    char **section_first;
    size_t n_section_first;
    /* -g/--emit-symtab（ADR-0247）：静态 ELF64 时写出 .debug_* 与
     * .symtab/.strtab；其他格式/位宽/动态链接均被校验拒绝。 */
    bool emit_debug;
    LinkDbgSym *dbg_syms;
    size_t n_dbg_syms, cap_dbg_syms;
    /* Mach-O 链接（TC-310）：dyld 立即绑定 opcodes 与 ad-hoc 签名位置。 */
    uint8_t *bind_data;
    size_t bind_size;
    uint32_t sig_off;
    uint32_t sig_size;
    /* reflect 元数据合并（ADR-0251）：按输入对象分块的节范围。 */
    LinkTatumChunk *tatum_symtab_chunks;
    size_t n_tatum_symtab_chunks, cap_tatum_symtab_chunks;
    LinkTatumChunk *tatum_strtab_chunks;
    size_t n_tatum_strtab_chunks, cap_tatum_strtab_chunks;
    bool tatum_merged;
    /* Declarative linker script and --keep-section (ADR-0279 / TC-463). */
    struct LinkScript *script;
    char **keep_section;
    size_t n_keep_section;
    bool script_mode;
    /* P30 Batch 3B (ADR-0280 / TC-464): PE ASLR / DLL exports and ELF64
     * PIE / -shared. */
    bool pe_shared;    /* -shared on PE: DLL with .edata, implies pe_reloc */
    bool pe_reloc;     /* --reloc (or -shared): emit .reloc and clear RELOCS_STRIPPED */
    bool elf_shared;   /* -shared on ELF64: ET_DYN with exported .dynsym */
    bool elf_pie;      /* -pie on ELF64: ET_DYN non-preemptible executable */
    char *soname;      /* ELF DT_SONAME (owned; NULL = omitted) */
    char *pe_dll_name; /* PE export directory DLL name (owned) */
    LinkExport *exports;
    size_t n_exports, cap_exports;
    bool exports_finalized; /* PE ordinal assignment + symbol check done */
    LinkDynExport *dyn_exports;
    size_t n_dyn_exports, cap_dyn_exports;
    LinkDynReloc *dyn_relocs; /* computed .rela.dyn entries (count + fill) */
    size_t n_dyn_relocs;
    size_t n_rela_relative; /* leading R_X86_64_RELATIVE entries (DT_RELACOUNT) */
    LinkCvChunk *cv_chunks;
    size_t n_cv_chunks, cap_cv_chunks;
    LinkCvSecLen *cv_lens;
    size_t n_cv_lens, cap_cv_lens;
} LinkImage;

/* Parsed linker script AST (opaque outside link_script.c). */
typedef struct LinkScript LinkScript;

/* 一个已加载 DLL 的导出名集合。 */
typedef struct {
    char *path;
    char *name;
    char **exports;
    size_t n_exports, cap_exports;
} LinkDll;

/* 一个已加载 ELF64 动态库（ET_DYN）的导出名集合。
 * types[i]：1 = OBJECT、2 = FUNC（其他按函数处理）。 */
typedef struct {
    char *path;
    char *name; /* SONAME，缺失时用文件名 */
    char **exports;
    int *types;
    size_t n_exports, cap_exports;
} LinkElfLib;

void link_image_init(LinkImage *img, uint64_t image_base);
void link_image_free(LinkImage *img);

/* 节与符号（link_merge.c）。 */
int link_section_find_or_add(LinkImage *img, const char *name, uint32_t flags, uint32_t align,
                             bool bss);
bool link_section_append(LinkImage *img, int sec, const void *data, size_t len, size_t align);
int link_sym_find(const LinkImage *img, const char *name);
/* TC-525 / BUG-091: CodeView merge bookkeeping for PE -g COFF links. */
void link_cv_chunk_add(LinkImage *img, int sec, uint32_t off, uint32_t size, uint32_t text_base);
bool link_cv_seclen_get(const LinkImage *img, uint32_t sec, uint32_t *len);
void link_cv_seclen_set(LinkImage *img, uint32_t sec, uint32_t len);
void link_codeview_merge(LinkImage *img);

bool link_reloc_add(LinkImage *img, int sec, LinkRelocKind kind, uint32_t off, int64_t addend,
                    const char *sym, int target_sec);
int link_sym_add(LinkImage *img, const char *name, int sec, uint64_t off, int bind, bool strong);
/* 边界符号解析（ADR-0245 D4）：布局完成后、应用重定位前调用。 */
void link_synth_resolve(LinkImage *img);
/* reflect 元数据合并（ADR-0251 D6）：把每个输入对象的 .tatum.strtab 基址加到
 * 该对象 .tatum.symtab 记录的 name_off 上；须在布局完成后、重定位前调用。 */
bool link_tatum_merge(LinkImage *img);
/* OMF 公共符号（ADR-0223 D11）：未定义状态合并 size/align；已定义则忽略。 */
int link_sym_add_common(LinkImage *img, const char *name, uint32_t size, uint32_t align);
char *link_sym_local_name(unsigned obj_index, unsigned raw_index);
/* --section-first（ADR-0246 D4）：判断节名是否在保留置前列表中。 */
bool link_sec_is_first(const LinkImage *img, const char *name);
/* .symtab 符号登记（ADR-0247 D3）：仅在 img->emit_debug 时调用。 */
int link_dbg_sym_add(LinkImage *img, const char *name, int sec, uint64_t off, int bind, int type,
                     uint64_t size);

/* OMF 组（link_merge.c，ADR-0223 D9）。 */
int link_group_find_or_add(LinkImage *img, const char *name);
bool link_group_add_sec(LinkImage *img, int grp, int sec);
int link_group_of_sec(const LinkImage *img, int sec);
uint32_t link_group_base(const LinkImage *img, int grp);
bool link_image_add_needed(LinkImage *img, const char *name);

/* COFF 读取（link_coff.c）。 */
bool link_coff_load_file(const char *path, LinkImage *img);
bool link_coff_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img);
/* Merge all queued COFF inputs (COMDAT selection then per-input merge). */
bool link_coff_flush(LinkImage *img);

/* DLL 导出表（link_import.c）。 */
bool link_dll_load_file(const char *path, const char *name, LinkDll *out);
bool link_dll_load_mem(const char *name, const uint8_t *data, size_t len, LinkDll *out);
void link_dll_free(LinkDll *dll);
bool link_dll_has(const LinkDll *dll, const char *sym);

/* 把仍未被定义的引用符号解析为导入：生成 IAT 槽与 .text 桩。
 * 返回 false 表示有符号无法解析（已报 LK005）。 */
bool link_add_import(LinkImage *img, LinkSym *s, const char *dll_name, const char *export_name);
bool link_add_import_ordinal(LinkImage *img, LinkSym *s, const char *dll_name, uint16_t ordinal);
bool link_imports_resolve(LinkImage *img, LinkDll *dlls, size_t n_dlls);

/* 布局：分配各节 RVA/文件偏移，构造 .idata 的尺寸与偏移，
 * 解析入口地址。返回 false 表示入口缺失（LK010）。 */
bool link_layout(LinkImage *img, const char *entry);

/* 布局后修补导入表与桩位移。 */
bool link_import_fixup(LinkImage *img);

/* 16/32 位 OMF 读取、布局与重定位（link_omf.c，ADR-0223/ADR-0225）。 */
bool link_omf_load_file(const char *path, LinkImage *img);
bool link_omf_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img);
bool link_omf_sniff_bits(const char *path, unsigned *bits);
bool link_omf_layout(LinkImage *img, const char *entry, bool com);
bool link_omf_relocs_apply(LinkImage *img, bool com);
/* 32 位 OMF → PE32：布局前把剩余公共符号按对齐分配进 .bss（ADR-0225 D6）。 */
bool link_omf32_alloc_commons(LinkImage *img, const char *file);

/* MZ EXE / .COM 写出（link_mz.c）。 */
bool link_mz_build(const LinkImage *img, bool com, SBuf *out);
bool link_mz_write_file(const LinkImage *img, bool com, const char *path);

/* 平二进制输出（ADR-0246）：布局与写出（link_bin.c）。 */
bool link_bin_layout(LinkImage *img, const char *entry);
bool link_bin_build(const LinkImage *img, SBuf *out);
bool link_bin_write_file(const LinkImage *img, const char *path);

typedef struct {
    uint64_t offset, vaddr, file_size, mem_size;
    uint32_t flags;
} LinkKexSegment;

typedef struct {
    LinkKexSegment segments[3];
    size_t count;
    uint64_t entry;
} LinkKexLayout;

bool link_kex_layout(LinkImage *img, const char *entry, LinkKexLayout *layout);
bool link_kex_write_file(const LinkImage *img, const LinkKexLayout *layout, const char *path);

/* Microsoft Library 归档（link_lib.c，ADR-0223 D14）：只读，成员为
 * 16 位 OMF。hdr_off 是成员头在文件内的起点（字典偏移即此值）。 */
typedef struct {
    char *name;
    const uint8_t *data;
    size_t len;
    size_t hdr_off;
    bool loaded;
} LinkLibMember;

typedef struct {
    char *path;
    uint8_t *buf;
    size_t size;
    LinkLibMember *members;
    size_t n_members, cap_members;
    char **syms;
    int *sym_member;
    size_t n_syms, cap_syms;
} LinkLib;

bool link_lib_load_file(const char *path, LinkLib *out);
bool link_lib_load_mem(const char *name, const uint8_t *data, size_t len, LinkLib *out);
void link_lib_free(LinkLib *lib);
/* 反复扫描各库符号表，按未定义符号拉取成员直到不动点（ADR-0223 D14）。 */
bool link_lib_resolve_omf(LinkImage *img, LinkLib *libs, size_t n_libs);
bool link_lib_resolve_coff(LinkImage *img, LinkLib *libs, size_t n_libs);
/* ELF64 静态归档按需拉取（ADR-0248 D5）。 */
bool link_lib_resolve_elf(LinkImage *img, LinkLib *libs, size_t n_libs);

/* 应用重定位（link_merge.c 或 link_pe.c）。 */
bool link_relocs_apply(LinkImage *img);

/* ELF64 读取（link_elf.c）。 */
bool link_elf_load_file(const char *path, LinkImage *img);
bool link_elf_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img);

/* ELF64 动态库导出表（link_elf_dyn.c）。 */
bool link_elf_lib_load_file(const char *path, const char *name, LinkElfLib *out);
bool link_elf_lib_load_mem(const char *name, const uint8_t *data, size_t len, LinkElfLib *out);
void link_elf_lib_free(LinkElfLib *lib);
bool link_elf_lib_has(const LinkElfLib *lib, const char *sym, int *type);

/* 把 ELF64 未定义引用解析为 PLT 导入，并建好动态节的大小。 */
bool link_elf_imports_resolve(LinkImage *img, LinkElfLib *libs, size_t n_libs);

/* ELF64 ET_EXEC 布局、重定位、写出（link_elf_out.c）。 */
bool link_elf_layout(LinkImage *img, const char *entry, const char *interp);
bool link_elf_fixup(LinkImage *img);
bool link_elf_relocs_apply(LinkImage *img);
bool link_elf_build(const LinkImage *img, SBuf *out);
bool link_elf_write_file(const LinkImage *img, const char *path);

/* Mach-O 64 动态库（TC-310）。types[i]：1 = OBJECT、2 = FUNC、3 = TLS。 */
typedef struct {
    char *path;
    char *name; /* LC_LOAD_DYLIB 中使用的安装名或路径 */
    char **exports;
    int *types;
    size_t n_exports, cap_exports;
} LinkMachLib;

/* Mach-O 64 MH_OBJECT 读取（link_macho.c）。 */
bool link_macho_load_file(const char *path, LinkImage *img);
bool link_macho_load_mem(const char *name, const uint8_t *data, size_t len, LinkImage *img);

/* Mach-O 动态库导出与导入桩（link_macho_dyn.c）。 */
bool link_macho_lib_load_file(const char *path, const char *name, LinkMachLib *out);
bool link_macho_lib_load_mem(const char *name, const uint8_t *data, size_t len, LinkMachLib *out);
void link_macho_lib_free(LinkMachLib *lib);
bool link_macho_lib_has(const LinkMachLib *lib, const char *sym, int *type);
bool link_macho_imports_resolve(LinkImage *img, LinkMachLib *libs, size_t n_libs);

/* Mach-O MH_EXECUTE 布局、重定位、绑定与写出（link_macho_out.c）。 */
bool link_macho_layout(LinkImage *img, const char *entry);
bool link_macho_fixup(LinkImage *img);
bool link_macho_relocs_apply(LinkImage *img);
bool link_macho_build(const LinkImage *img, SBuf *out);
bool link_macho_write_file(const LinkImage *img, const char *path);

/* SHA-256（link_sha256.c）。 */
void link_sha256(const uint8_t *data, size_t len, uint8_t out[32]);

/* PE32+ writer (link_pe.c). subsystem: 2=windows, 3=console, 10..12=EFI
 * (PE Format specification, ADR-0299). */
bool link_pe_build(const LinkImage *img, uint16_t subsystem, SBuf *out);
bool link_pe_write_file(const LinkImage *img, uint16_t subsystem, const char *path);

/* 小端读写工具（供各模块与单测共用）。 */
uint16_t link_rd16(const uint8_t *p);
uint32_t link_rd32(const uint8_t *p);
uint64_t link_rd64(const uint8_t *p);
void link_wr16(uint8_t *p, uint16_t v);
void link_wr32(uint8_t *p, uint32_t v);
void link_wr64(uint8_t *p, uint64_t v);
uint32_t link_align_up(uint32_t v, uint32_t a);

/* Declarative linker script subset (ADR-0279 / TC-463). */
bool link_script_parse_mem(const char *path, const char *text, LinkScript **out);
bool link_script_load(const char *path, LinkImage *img);
void link_script_attach(LinkImage *img, LinkScript *s);
void link_script_free(LinkScript *s);
const char *link_script_entry(const LinkScript *s);
bool link_script_has_entry(const LinkScript *s);
size_t link_script_outsec_count(const LinkScript *s);
const char *link_script_outsec_name(const LinkScript *s, size_t idx);
bool link_script_eval(const LinkScript *s, const char *expr, uint64_t dot, uint64_t *out);
bool link_keep_section_add(LinkImage *img, const char *name);
bool link_keep_validate_stems(const LinkImage *img);
bool link_keep_stem(const char *name, char *out, size_t cap);
bool link_keep_boundary_name(const LinkImage *img, const char *name);
bool link_sec_keep_name(const LinkImage *img, const char *name);
int link_script_route(const LinkImage *img, const char *in_name, const char *canon);
bool link_script_claim(LinkImage *img, int out_idx, uint32_t flags, uint32_t align, bool bss);
bool link_script_precreate(LinkImage *img);
bool link_script_layout(LinkImage *img, const char *entry);
uint64_t link_sec_vma(const LinkImage *img, int sec);
uint64_t link_sec_lma(const LinkImage *img, int sec);
uint64_t link_sym_vma(const LinkImage *img, const LinkSym *sym);
void link_script_synth_resolve(LinkImage *img);
bool link_elf_build_script(const LinkImage *img, SBuf *out);
bool link_script_bin_layout(LinkImage *img, const char *entry);
bool link_script_bin_build(const LinkImage *img, SBuf *out);

/* Export table and PE export directory (ADR-0280 D1/D3, link_export.c). */
bool link_export_add(LinkImage *img, const char *name, const char *internal, uint32_t ordinal);
bool link_export_load_def(LinkImage *img, const char *path);
bool link_export_finalize(LinkImage *img);
bool link_pe_edata_build(LinkImage *img);
bool link_export_is_named(const LinkImage *img, const char *name);
bool link_export_name_in_list(const LinkImage *img, const char *name);

#endif /* TATUM_LINK_INTERNAL_H */
