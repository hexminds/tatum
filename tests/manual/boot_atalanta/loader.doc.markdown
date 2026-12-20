# loader.ttm API

## BOOT_INFO_ADDR (`const`, 14:2)

Boot information block (E820 map + entry count) passed to the kernel.

- Type: int64
- License: MIT
- Copyright: 2025 Hexminds
- Todo: Extend to include ACPI RSDP pointer.

## PE_STAGE_ADDR (`const`, 19:2)

Physical load address of the raw PE64 kernel image.

- Type: int64

## KERNEL_BASE (`const`, 24:2)

Preferred kernel image base used when mapping sections.

- Type: int64

## PML4_ADDR (`const`, 29:2)

Base of the four-level page tables (PML4/PDPT/PD).

- Type: int64

## loader_start (`label`, 50:1)

Stage-2 loader entry, loaded at 0x7E00 by the MBR.

- Type: address
- Author: Hexminds
- Version: 1.0.0
- Commit: 9f3a1c2
- Tag: v0.3.0
- Branch: main
- CI: github-actions
- Repo: github.com/hexminds/atalanta
- URL: docs.hexminds.dev/boot
- Issue: #7
- PR: #12
- Job: build-linux
- Note: Probes E820, enables A20, and transitions to 64-bit long mode.

## pm32_entry (`label`, 117:1)

32-bit protected-mode entry after the GDT switch.

- Type: address

## lm64_entry (`label`, 181:1)

64-bit long-mode entry; maps the PE64 kernel and calls kernel_main.

- Type: address
- Clobber: rax rbx rcx rdx rsi rdi r8-r15
