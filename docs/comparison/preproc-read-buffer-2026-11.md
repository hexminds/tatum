---
title: Line-by-line versus Ring-Stream Read-In in the Preprocessor
doc_id: COMPARE-PP-READ
version: 0.5
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# Line-by-Line versus Ring-Stream Read-In in the Preprocessor (2026-11-25)

> This report is a one-off benchmark for TC-132 / ADR-0096 and **is not part of the CTest gate**: timings depend on the machine, disk cache and process startup cost, so absolute values are not a contract. The contract is "the same source produces byte-identical output under `N=0` and any legal `N>0`", guarded by `TestReadBuffer` in `tests/unit_tests.py`.

## 1. Purpose and Scope

`--read-buffer <N>` (config key `read-buffer`) uses the original `fgets` line path when `N=0`, and the ring-buffer path when `N>0`, doubling capacity when a read block fills up without hitting a newline. The benchmark answers two questions: does switching read-in strategy produce an observable throughput change? How should the block size be chosen?

- Binary: `build/bin/Release/tatum.exe` (MSVC Release, Windows).
- Script: `python tools/bench/preproc_read.py --tatum <exe> --corpus <dir> --rounds 7`.
- Each group runs one warm-up round, then times 7 rounds and takes the median; each round runs `tatum --no-config -E --read-buffer=<N> -o <tmp> <file>` over the same file set.
- Real corpus: `tests/corpus/libjpeg-turbo-simd` (91 `.asm` files), with `-I simd/nasm`, `-I simd/i386|` `x86_64` and `-D__i386__|-D__x86_64__` supplied per `tools/e2e/corpus_diff.py`; 71 of them preprocess standalone, while 20 are skipped for lacking external definitions such as `RGB_*` (consistent with the existing 71/71 corpus criterion).

## 2. Results

| Corpus | Buffer N | Median (s) | Relative to N=0 |
| --- | ---: | ---: | ---: |
| Synthetic: 20k short lines | 0 | 0.027 | 1.000 |
| Synthetic: 20k short lines | 64 | 0.027 | 0.993 |
| Synthetic: 20k short lines | 4096 | 0.027 | 0.972 |
| Synthetic: 20k short lines | 65536 | 0.026 | 0.940 |
| Synthetic: single 10 KB line | 0 | 0.016 | 1.000 |
| Synthetic: single 10 KB line | 64 | 0.016 | 0.973 |
| Synthetic: single 10 KB line | 4096 | 0.017 | 1.057 |
| Synthetic: single 10 KB line | 65536 | 0.017 | 1.068 |
| Real corpus: 71 files | 0 | 1.542 | 1.000 |
| Real corpus: 71 files | 64 | 1.557 | 1.009 |
| Real corpus: 71 files | 4096 | 1.524 | 0.988 |
| Real corpus: 71 files | 65536 | 1.560 | 1.011 |

## 3. Conclusions

1. **Throughput differences fall within noise**. On the real corpus the three block sizes range from `-1.2% … +1.1%` relative to `N=0`; the largest spread in the synthetic cases is about `6%` (short lines: `N=65536` slightly faster; long lines: `N=65536` slightly slower). Nothing supports "stream mode is generally faster".
2. **Keeping `N=0` as the default is reasonable**: zero risk, zero behavior change, and essentially on par with stream mode on this machine. Users can choose `N` themselves based on line length and file size.
3. **The benefit is capability, not speed**: the block size is configurable, the grow-when-full behavior is explicit, and each recursive `%include` holds its own buffer. The cost is an extra path in the read-in layer, which must be guarded long term by the dual-mode identity test.
4. **Memory shapes differ**: the line path is a 4096-byte stack buffer plus a growable `SBuf`; the ring path is a heap block on the order of `2 × max(N, longest logical line)` (linearized after growth), with one per `%include` source file. With many long lines, prefer a small `N`.

## 4. Reproduction

```sh
python tools/bench/preproc_read.py \
  --tatum build/bin/Release/tatum.exe \
  --corpus tests/corpus/libjpeg-turbo-simd \
  --rounds 7
```

Re-run before citing the numbers on another machine; this report's conclusions apply only to the environment and corpus above.
