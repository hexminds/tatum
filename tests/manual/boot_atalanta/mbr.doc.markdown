# mbr.ttm API

## start (`label`, 24:1)

First-stage bootloader entry, loaded at 0x7C00 by the BIOS.

- Type: address
- Author: Hexminds
- Version: 1.0.0
- Since: 2024-06
- Commit: 9f3a1c2
- Branch: main
- Repo: github.com/hexminds/atalanta
- Workflow: ci.yml
- Note: Runs in 16-bit real mode; the boot drive number arrives in DL.

## read_lba (`label`, 69:1)

Read CX sectors from LBA (SI) into ES:DI via BIOS CHS int 0x13.

- Type: address
- CI: local-make
- Warning: CX must not exceed a single track (18 sectors).
- Clobber: ax bx cx dx si di
- Note: Floppy geometry is 80 cylinders, 2 heads, 18 sectors per track.

## disk_err (`label`, 107:1)

Disk-read failure handler: prints '!' to the debug port and halts.

- Type: address

## boot_drive (`label`, 119:1)

Saved BIOS boot drive number (DL).

- Type: address

## kernel_sectors (`label`, 129:1)

Kernel sector count, patched at offset 0x1FC by tools/build_os.py.

- Type: address
- Deprecated: Never hand-edit; the build driver overwrites it from kernel size.
