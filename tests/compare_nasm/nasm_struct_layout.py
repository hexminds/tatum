#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""Layout cross-check for native `#struct` (ADR-0276 / TC-458).

The native dialect describes a record layout with `#struct`, NASM with `struc`,
and MASM with `STRUCT`. This script writes the same layout in all three spellings
and compares offsets field by field:

* **Native**: assembled with `tatum --syntax=tatum`; output bytes are the field
  offsets and struct sizes;
* **NASM**: `struc`/`endstruc` (NASM struc applies **no** padding, matching native
  `packed`), output bytes must be identical to native;
* **MASM**: `STRUCT`/`ENDS` (MASM aligns members naturally, matching native default
  layout). MASM asserts offsets and sizes with `.err`, so ml64 exits non-zero on mismatch.

Every case checks the three legs against the same expected bytes:
* `native` output bytes must equal `expect`;
* `nasm` output bytes must equal `expect` (if NASM is unavailable the script SKIPs);
* all `masm` source assertions must pass (the MASM leg skips without `ML64_EXE`).

Usage::

    python tests/compare_nasm/nasm_struct_layout.py --tatum <path/to/tatum> \\
        [--nasm <path/to/nasm>] [--verbose]

Environment variables: `NASM_EXE` / `ML64_EXE` override external tool lookup (repo convention).

Exit codes: 0 all legs match expectations; 1 a mismatch occurred; 77 NASM not found
(recorded as SKIP by CTest).
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

# Cases: (name, native source, NASM source or None, MASM source or None, expected hex bytes)
#
# Expected bytes follow field order: each field offset first, then the struct size.
# packed expectations match NASM struc; natural-alignment expectations match MASM
# (NASM struc never pads, so those cases have no NASM leg — this is the divergence
# between the two external dialects recorded in ADR-0276, which chose the C/MASM side).
CASES = [
    (
        'packed-byte-dword',
        '#struct packed P { a: byte, b: dword }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.__size__\n',
        'struc P\n'
        '.a resb 1\n'
        '.b resd 1\n'
        'endstruc\n'
        'db P.a\n'
        'db P.b\n'
        'db P_size\n',
        None,
        '000105',
    ),
    (
        'packed-mixed-widths',
        '#struct packed P { a: byte, b: word, c: dword, d: qword }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.c\n'
        'db P.d\n'
        'db P.__size__\n',
        'struc P\n'
        '.a resb 1\n'
        '.b resw 1\n'
        '.c resd 1\n'
        '.d resq 1\n'
        'endstruc\n'
        'db P.a\n'
        'db P.b\n'
        'db P.c\n'
        'db P.d\n'
        'db P_size\n',
        None,
        '000103070f',
    ),
    (
        'packed-tword',
        '#struct packed P { a: tword, b: byte }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.__size__\n',
        'struc P\n'
        '.a rest 1\n'
        '.b resb 1\n'
        'endstruc\n'
        'db P.a\n'
        'db P.b\n'
        'db P_size\n',
        None,
        '000a0b',
    ),
    (
        'packed-oword',
        '#struct packed P { a: oword, b: byte }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.__size__\n',
        'struc P\n'
        '.a reso 1\n'
        '.b resb 1\n'
        'endstruc\n'
        'db P.a\n'
        'db P.b\n'
        'db P_size\n',
        None,
        '001011',
    ),
    (
        'natural-align-byte-dword-word',
        '#struct P { a: byte, b: dword, c: word }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.c\n'
        'db P.__size__\n',
        None,
        '.386\n'
        '.model flat\n'
        'P STRUCT\n'
        '  a BYTE ?\n'
        '  b DWORD ?\n'
        '  c WORD ?\n'
        'P ENDS\n'
        'IF OFFSET P.b NE 4\n'
        '.err <"P.b offset mismatch">\n'
        'ENDIF\n'
        'IF OFFSET P.c NE 8\n'
        '.err <"P.c offset mismatch">\n'
        'ENDIF\n'
        'IF LENGTHOF P NE 12\n'
        '.err <"P length mismatch">\n'
        'ENDIF\n',
        '0004080c',
    ),
    (
        'natural-align-byte-qword',
        '#struct P { a: byte, b: qword }\n'
        'db P.a\n'
        'db P.b\n'
        'db P.__size__\n',
        None,
        '.386\n'
        '.model flat\n'
        'P STRUCT\n'
        '  a BYTE ?\n'
        '  b QWORD ?\n'
        'P ENDS\n'
        'IF OFFSET P.b NE 8\n'
        '.err <"P.b offset mismatch">\n'
        'ENDIF\n'
        'IF LENGTHOF P NE 16\n'
        '.err <"P length mismatch">\n'
        'ENDIF\n',
        '000810',
    ),
]


def run(cmd, cwd, env):
    try:
        p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                           errors='replace', env=env, timeout=30)
    except subprocess.TimeoutExpired:
        return 99, 'TIMEOUT'
    return p.returncode, (p.stdout or '') + (p.stderr or '')


def first_error(text):
    for line in text.splitlines():
        if 'error' in line.lower():
            return line.strip()
    return (text.strip().splitlines() or [''])[0]


def read_bytes(path):
    if not os.path.isfile(path):
        return None
    with open(path, 'rb') as f:
        return f.read()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tatum', required=True)
    ap.add_argument('--nasm', default=None)
    ap.add_argument('--ml64', default=None)
    ap.add_argument('--filter', default=None)
    ap.add_argument('--verbose', action='store_true')
    a = ap.parse_args()

    nasm = a.nasm or os.environ.get('NASM_EXE') or shutil.which('nasm')
    if not nasm:
        print('SKIP: nasm not found (--nasm / NASM_EXE or PATH)')
        return 77
    ml64 = a.ml64 or os.environ.get('ML64_EXE')
    if not os.path.isfile(a.tatum):
        print('SKIP: tatum not found: %s' % a.tatum)
        return 77

    env = dict(os.environ)
    root = tempfile.mkdtemp(prefix='tatum-struct-layout-')
    failures = 0
    masm_skipped = 0
    try:
        for idx, (name, native_src, nasm_src, masm_src, expect) in enumerate(CASES):
            if a.filter and a.filter not in name:
                continue
            d = os.path.join(root, '%04d-%s' % (idx, name))
            os.makedirs(d, exist_ok=True)
            with open(os.path.join(d, 'a.ttm'), 'w', encoding='utf-8', newline='\n') as f:
                f.write(native_src)
            rc_t, out_t = run([a.tatum, '--no-config', '--syntax', 'tatum',
                               '-f', 'bin', '-o', 't.bin', 'a.ttm'], d, env)
            tb = read_bytes(os.path.join(d, 't.bin'))
            want = bytes.fromhex(expect)
            notes = []
            ok = True
            if rc_t != 0:
                ok = False
                notes.append('tatum: ' + first_error(out_t)[:70])
            elif tb != want:
                ok = False
                notes.append('native=%s want=%s' % (tb.hex() if tb else '-', want.hex()))
            if nasm_src is not None:
                with open(os.path.join(d, 'a.asm'), 'w', encoding='utf-8', newline='\n') as f:
                    f.write(nasm_src)
                rc_n, out_n = run([nasm, '-f', 'bin', '-o', 'n.bin', 'a.asm'], d, env)
                nb = read_bytes(os.path.join(d, 'n.bin'))
                if rc_n != 0:
                    ok = False
                    notes.append('nasm: ' + first_error(out_n)[:70])
                elif nb != want:
                    ok = False
                    notes.append('nasm=%s want=%s' % (nb.hex() if nb else '-', want.hex()))
            if masm_src is not None:
                if not ml64:
                    masm_skipped += 1
                    notes.append('masm: skipped (no ML64_EXE)')
                else:
                    with open(os.path.join(d, 'a.masm'), 'w',
                              encoding='utf-8', newline='\n') as f:
                        f.write(masm_src)
                    rc_m, out_m = run([ml64, '/c', '/nologo', '/Fo', 'm.obj', 'a.masm'], d, env)
                    if rc_m != 0:
                        ok = False
                        notes.append('masm: ' + first_error(out_m)[:70])
            if not ok:
                failures += 1
            status = 'ok' if ok else 'FAIL'
            print('%-4s %-32s %s' % (status, name, '; '.join(notes)))
            if a.verbose and ok:
                print('     expect=%s native=%s' % (want.hex(), tb.hex() if tb else '-'))
    finally:
        shutil.rmtree(root, ignore_errors=True)

    if masm_skipped:
        print('note: MASM leg skipped for %d case(s) (no ML64_EXE)' % masm_skipped)
    if failures:
        print('%d case(s) mismatched' % failures)
        return 1
    print('all cases matched')
    return 0


if __name__ == '__main__':
    sys.exit(main())
