# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""在真实 CPU 上执行两种 `vmovq [rax], xmm0` 编码，判断语义是否相同。

tatum 用 C4 E1 F9 7E /r（VEX.128.66.0F.W1 7E，SDM 只登记给 r64 目的），
NASM 用 C5 F9 D6 /r（VEX.128.66.0F.WIG D6）。本脚本把两种字节序列都跑
一遍，看是否把 xmm0 写进目标内存。
"""
import ctypes
import sys

k32 = ctypes.windll.kernel32
k32.VirtualAlloc.restype = ctypes.c_void_p
k32.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t,
                             ctypes.c_ulong, ctypes.c_ulong]
MEM_COMMIT_RESERVE = 0x3000
PAGE_EXECUTE_READWRITE = 0x40


def build(store_bytes):
    code = bytearray()
    code += bytes.fromhex('48 89 C8')        # mov rax, rcx
    code += bytes.fromhex('66 48 0F 6E C2')  # movq xmm0, rdx
    code += bytes.fromhex(store_bytes)       # vmovq [rax], xmm0
    code += bytes.fromhex('C3')              # ret
    return bytes(code)


def run(store_bytes, label):
    code = build(store_bytes)
    buf = k32.VirtualAlloc(None, 4096, MEM_COMMIT_RESERVE,
                           PAGE_EXECUTE_READWRITE)
    if not buf:
        print('VirtualAlloc failed')
        return 1
    ctypes.memmove(buf, code, len(code))
    target = (ctypes.c_uint64 * 1)(0xA5A5A5A5A5A5A5A5)
    fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint64)(buf)
    try:
        fn(ctypes.addressof(target), 0x1122334455667788)
    except OSError as e:  # noqa: BLE001
        print('%s: 执行异常 %s' % (label, e))
        return 1
    got = target[0]
    ok = got == 0x1122334455667788
    print('%s bytes=%s -> mem=0x%016X %s'
          % (label, store_bytes, got, 'STORE ok' if ok else 'NOT stored'))
    return 0 if ok else 1


if __name__ == '__main__':
    rc1 = run('C4 E1 F9 7E 00', 'tatum ')
    rc2 = run('C5 F9 D6 00', 'nasm  ')
    sys.exit(0 if rc1 == 0 and rc2 == 0 else 1)
