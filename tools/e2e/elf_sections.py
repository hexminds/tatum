#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""读取 ELF 目标文件的可分配节内容，供逐字节对拍使用。

只关心 SHT_PROGBITS + SHF_ALLOC（即 .text/.rodata/.data/.bss 之外真正
占字节的那些节）；符号表、重定位、节头顺序不在比较范围内——那些由
NASM 自己生成，与预处理是否等价无关。
"""
import struct


def read_elf(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] != b'\x7fELF':
        raise ValueError('%s: not an ELF file' % path)
    is64 = data[4] == 2
    endian = '<' if data[5] == 1 else '>'
    if is64:
        shoff, = struct.unpack_from(endian + 'Q', data, 0x28)
        shentsize, shnum, shstrndx = struct.unpack_from(endian + 'HHH', data, 0x3A)
        fmt = endian + 'IIQQQQIIQQ'
    else:
        shoff, = struct.unpack_from(endian + 'I', data, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from(endian + 'HHH', data, 0x2E)
        fmt = endian + 'IIIIIIIIII'

    secs = []
    for i in range(shnum):
        f = struct.unpack_from(fmt, data, shoff + i * shentsize)
        secs.append(dict(name_off=f[0], type=f[1], flags=f[2], offset=f[4],
                         size=f[5]))
    strtab = secs[shstrndx]
    names = data[strtab['offset']:strtab['offset'] + strtab['size']]
    for s in secs:
        end = names.find(b'\0', s['name_off'])
        s['name'] = names[s['name_off']:end].decode('utf-8', 'replace')
    return secs, data


def alloc_sections(path):
    """返回 {节名: [字节块...]}（同名节可能是多个 chunk）与节名顺序。"""
    secs, data = read_elf(path)
    out = {}
    order = []
    for s in secs:
        if s['type'] != 1 or not (s['flags'] & 0x2):   # PROGBITS + ALLOC
            continue
        if s['name'] not in out:
            out[s['name']] = []
            order.append(s['name'])
        out[s['name']].append(data[s['offset']:s['offset'] + s['size']])
    return out, order
