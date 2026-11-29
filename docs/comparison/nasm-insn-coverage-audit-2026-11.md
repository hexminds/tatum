---
title: NASM 3.02 指令覆盖审计（2026-11-30）
doc_id: COMPARE-INSN-COVERAGE-AUDIT
version: 0.1
status: Draft
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# NASM 3.02 指令覆盖审计

## 判据与语料

- 判据：ADR-0115 D1–D5；实施：TC-163。
- 语料来源：nasmdoc.pdf（NASM version 3.02 compiled on Jun 28 2026）
- 附录 F 机器指令条目：4404（唯一助记符 1877）
- TEMPLATE_VERSION=1
- template-sha256=8c4b2b350a3d78f6

## 统计

| 分类 | 条数 |
| --- | ---: |
| 两侧都成功（非缺口） | 758 |
| 候选缺口 | 520 |
| 未定（模板未覆盖） | 599 |

## 候选缺口（NASM 接受、tatum 拒绝）

| 源码（`bits 64`） | tatum 诊断 |
| --- | --- |
| `aadd [eax], eax` | 2:1: error[AS121]: unsupported instruction 'aadd' |
| `aand [eax], eax` | 2:1: error[AS121]: unsupported instruction 'aand' |
| `aesdec128kl xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'aesdec128kl' |
| `aesdec256kl xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'aesdec256kl' |
| `aesdecwide128kl [eax]` | 2:1: error[AS121]: unsupported instruction 'aesdecwide128kl' |
| `aesdecwide256kl [eax]` | 2:1: error[AS121]: unsupported instruction 'aesdecwide256kl' |
| `aesenc128kl xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'aesenc128kl' |
| `aesenc256kl xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'aesenc256kl' |
| `aesencwide128kl [eax]` | 2:1: error[AS121]: unsupported instruction 'aesencwide128kl' |
| `aesencwide256kl [eax]` | 2:1: error[AS121]: unsupported instruction 'aesencwide256kl' |
| `aor [eax], eax` | 2:1: error[AS121]: unsupported instruction 'aor' |
| `axor [eax], eax` | 2:1: error[AS121]: unsupported instruction 'axor' |
| `blcfill eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blcfill' |
| `blci eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blci' |
| `blcic eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blcic' |
| `blcmsk eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blcmsk' |
| `blcs eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blcs' |
| `blsfill eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blsfill' |
| `blsic eax, ebx` | 2:1: error[AS121]: unsupported instruction 'blsic' |
| `bswap ax` | 2:7: error[AS105]: operand 1 of 'bswap' must be a 32-bit general register |
| `cldemote [eax]` | 2:1: error[AS121]: unsupported instruction 'cldemote' |
| `cmpeqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpeqpd' |
| `cmpeqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpeqps' |
| `cmpeqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpeqsd' |
| `cmpeqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpeqss' |
| `cmplepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmplepd' |
| `cmpleps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpleps' |
| `cmplesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmplesd' |
| `cmpless xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpless' |
| `cmpltpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpltpd' |
| `cmpltps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpltps' |
| `cmpltsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpltsd' |
| `cmpltss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpltss' |
| `cmpneqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpneqpd' |
| `cmpneqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpneqps' |
| `cmpneqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpneqsd' |
| `cmpneqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpneqss' |
| `cmpnlepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnlepd' |
| `cmpnleps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnleps' |
| `cmpnlesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnlesd' |
| `cmpnless xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnless' |
| `cmpnltpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnltpd' |
| `cmpnltps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnltps' |
| `cmpnltsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnltsd' |
| `cmpnltss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpnltss' |
| `cmpordpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpordpd' |
| `cmpordps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpordps' |
| `cmpordsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpordsd' |
| `cmpordss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpordss' |
| `cmpunordpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpunordpd' |
| `cmpunordps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpunordps' |
| `cmpunordsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpunordsd' |
| `cmpunordss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'cmpunordss' |
| `cvtsi2sd xmm0, [eax]` | 2:16: error[AS105]: operand 2 of 'cvtsi2sd' must be a 32-bit general register |
| `cvtsi2ss xmm0, [eax]` | 2:16: error[AS105]: operand 2 of 'cvtsi2ss' must be a 32-bit general register |
| `db` | 2:1: error[AS127]: db requires at least one operand |
| `dd` | 2:1: error[AS127]: dd requires at least one operand |
| `do` | 2:1: error[AS121]: unsupported instruction 'do' |
| `dq` | 2:1: error[AS127]: dq requires at least one operand |
| `dt` | 2:1: error[AS121]: unsupported instruction 'dt' |
| `dw` | 2:1: error[AS127]: dw requires at least one operand |
| `dy` | 2:1: error[AS121]: unsupported instruction 'dy' |
| `dz` | 2:1: error[AS121]: unsupported instruction 'dz' |
| `encodekey128 eax, ebx` | 2:1: error[AS121]: unsupported instruction 'encodekey128' |
| `encodekey256 eax, ebx` | 2:1: error[AS121]: unsupported instruction 'encodekey256' |
| `enqcmd eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'enqcmd' |
| `enqcmds eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'enqcmds' |
| `fadd` | 2:1: error[AS081]: instruction 'fadd' expects 2 operands, got 0 |
| `fbld [eax]` | 2:1: error[AS121]: unsupported instruction 'fbld' |
| `fbstp [eax]` | 2:1: error[AS121]: unsupported instruction 'fbstp' |
| `fcmovb` | 2:1: error[AS081]: instruction 'fcmovb' expects 2 operands, got 0 |
| `fcmovbe` | 2:1: error[AS081]: instruction 'fcmovbe' expects 2 operands, got 0 |
| `fcmove` | 2:1: error[AS081]: instruction 'fcmove' expects 2 operands, got 0 |
| `fcmovnb` | 2:1: error[AS081]: instruction 'fcmovnb' expects 2 operands, got 0 |
| `fcmovnbe` | 2:1: error[AS081]: instruction 'fcmovnbe' expects 2 operands, got 0 |
| `fcmovne` | 2:1: error[AS081]: instruction 'fcmovne' expects 2 operands, got 0 |
| `fcmovnu` | 2:1: error[AS081]: instruction 'fcmovnu' expects 2 operands, got 0 |
| `fcmovu` | 2:1: error[AS081]: instruction 'fcmovu' expects 2 operands, got 0 |
| `fcomi` | 2:1: error[AS081]: instruction 'fcomi' expects 2 operands, got 0 |
| `fcomip` | 2:1: error[AS081]: instruction 'fcomip' expects 2 operands, got 0 |
| `fdiv` | 2:1: error[AS081]: instruction 'fdiv' expects 2 operands, got 0 |
| `fdivr` | 2:1: error[AS081]: instruction 'fdivr' expects 2 operands, got 0 |
| `ffree` | 2:1: error[AS081]: instruction 'ffree' expects 1 operand, got 0 |
| `fiadd [eax]` | 2:7: error[AS119]: operand size required for 'fiadd' (add word) |
| `ficom [eax]` | 2:1: error[AS121]: unsupported instruction 'ficom' |
| `fst` | 2:1: error[AS081]: instruction 'fst' expects 1 operand, got 0 |
| `fstcw [eax]` | 2:1: error[AS121]: unsupported instruction 'fstcw' |
| `fstp` | 2:1: error[AS081]: instruction 'fstp' expects 1 operand, got 0 |
| `fsub` | 2:1: error[AS081]: instruction 'fsub' expects 2 operands, got 0 |
| `fsubr` | 2:1: error[AS081]: instruction 'fsubr' expects 2 operands, got 0 |
| `fucomi` | 2:1: error[AS081]: instruction 'fucomi' expects 2 operands, got 0 |
| `fucomip` | 2:1: error[AS081]: instruction 'fucomip' expects 2 operands, got 0 |
| `hint_nop21 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop21' |
| `hint_nop22 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop22' |
| `hint_nop23 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop23' |
| `hint_nop24 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop24' |
| `hint_nop25 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop25' |
| `hint_nop26 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop26' |
| `hint_nop27 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop27' |
| `hint_nop28 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop28' |
| `hint_nop29 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop29' |
| `hint_nop30 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop30' |
| `hint_nop31 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop31' |
| `hint_nop32 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop32' |
| `hint_nop33 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop33' |
| `hint_nop34 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop34' |
| `hint_nop35 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop35' |
| `hint_nop36 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop36' |
| `hint_nop37 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop37' |
| `hint_nop38 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop38' |
| `hint_nop39 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop39' |
| `hint_nop40 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop40' |
| `hint_nop41 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop41' |
| `hint_nop42 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop42' |
| `hint_nop43 ax` | 2:1: error[AS121]: unsupported instruction 'hint_nop43' |
| `jmpe ax` | 2:1: error[AS121]: unsupported instruction 'jmpe' |
| `ldtilecfg [eax]` | 2:1: error[AS121]: unsupported instruction 'ldtilecfg' |
| `lea eax, 1` | 2:10: error[AS103]: operand 2 of 'lea' must be a memory operand |
| `lkgs ax` | 2:1: error[AS121]: unsupported instruction 'lkgs' |
| `llwpcb eax` | 2:1: error[AS121]: unsupported instruction 'llwpcb' |
| `loadiwkey xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'loadiwkey' |
| `movabs eax, 1` | 2:8: error[AS105]: operand 1 of 'movabs' must be a 64-bit general register |
| `movdir64b eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'movdir64b' |
| `movdiri [eax], eax` | 2:1: error[AS121]: unsupported instruction 'movdiri' |
| `movrs eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'movrs' |
| `movsx ax, bx` | 2:11: error[AS105]: operand 2 of 'movsx' must be a 8-bit general register |
| `movsxb eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'movsxb' |
| `movsxd eax, ebx` | 2:8: error[AS105]: operand 1 of 'movsxd' must be a 64-bit general register |
| `movsxw ax, bx` | 2:1: error[AS121]: unsupported instruction 'movsxw' |
| `movzx ax, bx` | 2:11: error[AS105]: operand 2 of 'movzx' must be a 8-bit general register |
| `movzxb eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'movzxb' |
| `movzxw ax, bx` | 2:1: error[AS121]: unsupported instruction 'movzxw' |
| `o16` | 2:1: error[AS121]: unsupported instruction 'o16' |
| `o32` | 2:1: error[AS121]: unsupported instruction 'o32' |
| `org` | 2:1: error[AS143]: org requires an expression |
| `pclmulhqhqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'pclmulhqhqdq' |
| `pclmulhqlqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'pclmulhqlqdq' |
| `pclmullqhqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'pclmullqhqdq' |
| `pclmullqlqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'pclmullqlqdq' |
| `pcmpgtq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'pcmpgtq' |
| `pop2 rax, rbx` | 2:1: error[AS121]: unsupported instruction 'pop2' |
| `pop2p rax, rbx` | 2:1: error[AS121]: unsupported instruction 'pop2p' |
| `popp rax` | 2:1: error[AS121]: unsupported instruction 'popp' |
| `prefetchit0 [eax]` | 2:1: error[AS121]: unsupported instruction 'prefetchit0' |
| `prefetchit1 [eax]` | 2:1: error[AS121]: unsupported instruction 'prefetchit1' |
| `prefetchrst2 [eax]` | 2:1: error[AS121]: unsupported instruction 'prefetchrst2' |
| `ptwrite eax` | 2:1: error[AS121]: unsupported instruction 'ptwrite' |
| `push2 rax, rbx` | 2:1: error[AS121]: unsupported instruction 'push2' |
| `push2p rax, rbx` | 2:1: error[AS121]: unsupported instruction 'push2p' |
| `pushp rax` | 2:1: error[AS121]: unsupported instruction 'pushp' |
| `rcpps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'rcpps' |
| `rcpss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'rcpss' |
| `rdpid eax` | 2:1: error[AS121]: unsupported instruction 'rdpid' |
| `rsqrtps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'rsqrtps' |
| `rsqrtss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'rsqrtss' |
| `salx eax, ebx` | 2:1: error[AS121]: unsupported instruction 'salx' |
| `senduipi rax` | 2:1: error[AS121]: unsupported instruction 'senduipi' |
| `slwpcb eax` | 2:1: error[AS121]: unsupported instruction 'slwpcb' |
| `sttilecfg [eax]` | 2:1: error[AS121]: unsupported instruction 'sttilecfg' |
| `t1mskc eax, ebx` | 2:1: error[AS121]: unsupported instruction 't1mskc' |
| `tpause eax` | 2:1: error[AS121]: unsupported instruction 'tpause' |
| `tzmsk eax, ebx` | 2:1: error[AS121]: unsupported instruction 'tzmsk' |
| `umonitor eax` | 2:1: error[AS121]: unsupported instruction 'umonitor' |
| `umwait eax` | 2:1: error[AS121]: unsupported instruction 'umwait' |
| `urdmsr rax, rbx` | 2:1: error[AS121]: unsupported instruction 'urdmsr' |
| `uwrmsr rax, rbx` | 2:1: error[AS121]: unsupported instruction 'uwrmsr' |
| `vaddph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vaddph' |
| `vaddsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vaddsh' |
| `vbcstnebf162ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vbcstnebf162ps' |
| `vbcstnebf16ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vbcstnebf16ps' |
| `vbcstnesh2ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vbcstnesh2ps' |
| `vbitrev xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vbitrev' |
| `vcmpeq_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_ospd' |
| `vcmpeq_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_ossd' |
| `vcmpeq_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_uqpd' |
| `vcmpeq_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_uqsd' |
| `vcmpeq_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_uspd' |
| `vcmpeq_usps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_usps' |
| `vcmpeq_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_ussd' |
| `vcmpeq_usss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeq_usss' |
| `vcmpeqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeqpd' |
| `vcmpeqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpeqsd' |
| `vcmpfalse_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_oqpd' |
| `vcmpfalse_oqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_oqps' |
| `vcmpfalse_oqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_oqsd' |
| `vcmpfalse_oqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_oqss' |
| `vcmpfalse_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_ospd' |
| `vcmpfalse_osps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_osps' |
| `vcmpfalse_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_ossd' |
| `vcmpfalse_osss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalse_osss' |
| `vcmpfalsepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalsepd' |
| `vcmpfalseps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalseps' |
| `vcmpfalsesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalsesd' |
| `vcmpfalsess xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpfalsess' |
| `vcmpge_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_oqpd' |
| `vcmpge_oqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_oqps' |
| `vcmpge_oqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_oqsd' |
| `vcmpge_oqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_oqss' |
| `vcmpge_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_ospd' |
| `vcmpge_osps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_osps' |
| `vcmpge_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_ossd' |
| `vcmpge_osss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpge_osss' |
| `vcmpgepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgepd' |
| `vcmpgeps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgeps' |
| `vcmpgesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgesd' |
| `vcmpgess xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgess' |
| `vcmpgt_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgt_oqpd' |
| `vcmpgt_oqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgt_oqps' |
| `vcmpgt_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgt_ospd' |
| `vcmpgt_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgt_ossd' |
| `vcmpgtpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgtpd' |
| `vcmpgtps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgtps' |
| `vcmpgtsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgtsd' |
| `vcmpgtss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpgtss' |
| `vcmple_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_oqpd' |
| `vcmple_oqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_oqps' |
| `vcmple_oqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_oqsd' |
| `vcmple_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_ospd' |
| `vcmple_osps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_osps' |
| `vcmple_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_ossd' |
| `vcmple_osss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmple_osss' |
| `vcmplepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplepd' |
| `vcmpleps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpleps' |
| `vcmplesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplesd' |
| `vcmpless xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpless' |
| `vcmplt_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_oqpd' |
| `vcmplt_oqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_oqsd' |
| `vcmplt_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_ospd' |
| `vcmplt_osps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_osps' |
| `vcmplt_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_ossd' |
| `vcmplt_osss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmplt_osss' |
| `vcmpltpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpltpd' |
| `vcmpltps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpltps' |
| `vcmpltsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpltsd' |
| `vcmpltss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpltss' |
| `vcmpneq_oqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_oqpd' |
| `vcmpneq_oqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_oqps' |
| `vcmpneq_oqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_oqsd' |
| `vcmpneq_oqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_oqss' |
| `vcmpneq_ospd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_ospd' |
| `vcmpneq_osps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_osps' |
| `vcmpneq_ossd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_ossd' |
| `vcmpneq_osss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_osss' |
| `vcmpneq_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_uqpd' |
| `vcmpneq_uqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_uqps' |
| `vcmpneq_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_uqsd' |
| `vcmpneq_uqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_uqss' |
| `vcmpneq_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_uspd' |
| `vcmpneq_usps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_usps' |
| `vcmpneq_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneq_ussd' |
| `vcmpneqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneqpd' |
| `vcmpneqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneqps' |
| `vcmpneqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneqsd' |
| `vcmpneqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpneqss' |
| `vcmpnge_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_uqpd' |
| `vcmpnge_uqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_uqps' |
| `vcmpnge_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_uqsd' |
| `vcmpnge_uqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_uqss' |
| `vcmpnge_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_uspd' |
| `vcmpnge_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnge_ussd' |
| `vcmpngepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngepd' |
| `vcmpngesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngesd' |
| `vcmpngt_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_uqpd' |
| `vcmpngt_uqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_uqps' |
| `vcmpngt_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_uqsd' |
| `vcmpngt_uqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_uqss' |
| `vcmpngt_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_uspd' |
| `vcmpngt_usps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_usps' |
| `vcmpngt_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_ussd' |
| `vcmpngt_usss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngt_usss' |
| `vcmpngtpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngtpd' |
| `vcmpngtps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngtps' |
| `vcmpngtsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngtsd' |
| `vcmpngtss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpngtss' |
| `vcmpnle_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_uqpd' |
| `vcmpnle_uqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_uqps' |
| `vcmpnle_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_uqsd' |
| `vcmpnle_uqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_uqss' |
| `vcmpnle_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_uspd' |
| `vcmpnle_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnle_ussd' |
| `vcmpnlepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlepd' |
| `vcmpnlesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlesd' |
| `vcmpnlt_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_uqpd' |
| `vcmpnlt_uqps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_uqps' |
| `vcmpnlt_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_uqsd' |
| `vcmpnlt_uqss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_uqss' |
| `vcmpnlt_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_uspd' |
| `vcmpnlt_ussd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnlt_ussd' |
| `vcmpnltpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnltpd' |
| `vcmpnltps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnltps' |
| `vcmpnltsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpnltsd' |
| `vcmpord_qpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_qpd' |
| `vcmpord_qsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_qsd' |
| `vcmpord_spd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_spd' |
| `vcmpord_sps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_sps' |
| `vcmpord_ssd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_ssd' |
| `vcmpord_sss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpord_sss' |
| `vcmpordpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpordpd' |
| `vcmpordsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpordsd' |
| `vcmptrue_uqpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptrue_uqpd' |
| `vcmptrue_uqsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptrue_uqsd' |
| `vcmptrue_uspd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptrue_uspd' |
| `vcmptrue_usps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptrue_usps' |
| `vcmptruepd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptruepd' |
| `vcmptruesd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmptruesd' |
| `vcmpunord_qpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_qpd' |
| `vcmpunord_qps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_qps' |
| `vcmpunord_qsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_qsd' |
| `vcmpunord_qss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_qss' |
| `vcmpunord_spd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_spd' |
| `vcmpunord_sps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_sps' |
| `vcmpunord_ssd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunord_ssd' |
| `vcmpunordpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunordpd' |
| `vcmpunordps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunordps' |
| `vcmpunordsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunordsd' |
| `vcmpunordss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcmpunordss' |
| `vcomisbf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcomisbf16' |
| `vcomish xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcomish' |
| `vcomxsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcomxsd' |
| `vcomxsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcomxsh' |
| `vcomxss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcomxss' |
| `vcvtbf162ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtbf162ibs' |
| `vcvtbf162iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtbf162iubs' |
| `vcvtdq2ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtdq2ph' |
| `vcvthf82ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvthf82ph' |
| `vcvtne2ps2bf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtne2ps2bf16' |
| `vcvtneebf162ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vcvtneebf162ps' |
| `vcvtneeph2ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vcvtneeph2ps' |
| `vcvtneobf162ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vcvtneobf162ps' |
| `vcvtneoph2ps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vcvtneoph2ps' |
| `vcvtneps2bf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtneps2bf16' |
| `vcvtpd2ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtpd2ph' |
| `vcvtph2bf8 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2bf8' |
| `vcvtph2bf8s xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2bf8s' |
| `vcvtph2dq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2dq' |
| `vcvtph2hf8 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2hf8' |
| `vcvtph2hf8s xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2hf8s' |
| `vcvtph2ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2ibs' |
| `vcvtph2iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2iubs' |
| `vcvtph2pd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2pd' |
| `vcvtph2psx xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2psx' |
| `vcvtph2qq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2qq' |
| `vcvtph2udq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2udq' |
| `vcvtph2uqq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2uqq' |
| `vcvtph2uw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2uw' |
| `vcvtph2w xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtph2w' |
| `vcvtps2ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtps2ibs' |
| `vcvtps2iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtps2iubs' |
| `vcvtps2udq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvtps2udq' |
| `vcvtsd2usi eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvtsd2usi' |
| `vcvtsi2sd xmm0, [eax]` | 2:17: error[AS119]: operand size required for 'vcvtsi2sd' (add dword or qword) |
| `vcvtsi2ss xmm0, [eax]` | 2:17: error[AS119]: operand size required for 'vcvtsi2ss' (add dword or qword) |
| `vcvtss2usi eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvtss2usi' |
| `vcvttbf162ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttbf162ibs' |
| `vcvttbf162iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttbf162iubs' |
| `vcvttpd2dqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttpd2dqs' |
| `vcvttpd2qqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttpd2qqs' |
| `vcvttpd2udqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttpd2udqs' |
| `vcvttpd2uqqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttpd2uqqs' |
| `vcvttph2ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttph2ibs' |
| `vcvttph2iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttph2iubs' |
| `vcvttps2dqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2dqs' |
| `vcvttps2ibs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2ibs' |
| `vcvttps2iubs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2iubs' |
| `vcvttps2qqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2qqs' |
| `vcvttps2udq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2udq' |
| `vcvttps2udqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2udqs' |
| `vcvttps2uqqs xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vcvttps2uqqs' |
| `vcvttsd2sis eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttsd2sis' |
| `vcvttsd2usi eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttsd2usi' |
| `vcvttsd2usis eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttsd2usis' |
| `vcvttss2sis eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttss2sis' |
| `vcvttss2usi eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttss2usi' |
| `vcvttss2usis eax, [ebx]` | 2:1: error[AS121]: unsupported instruction 'vcvttss2usis' |
| `vdpbf16ps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vdpbf16ps' |
| `vfcmulcsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfcmulcsh' |
| `vfixupimmpd zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vfixupimmpd' |
| `vfixupimmps zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vfixupimmps' |
| `vfmadd132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd132ph' |
| `vfmadd132sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd132sh' |
| `vfmadd213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd213ph' |
| `vfmadd213sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd213sh' |
| `vfmadd231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd231ph' |
| `vfmadd231sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmadd231sh' |
| `vfmaddsub132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmaddsub132ph' |
| `vfmaddsub213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmaddsub213ph' |
| `vfmaddsub231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmaddsub231ph' |
| `vfmsub132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub132ph' |
| `vfmsub132sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub132sh' |
| `vfmsub213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub213ph' |
| `vfmsub213sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub213sh' |
| `vfmsub231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub231ph' |
| `vfmsub231sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsub231sh' |
| `vfmsubadd132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsubadd132ph' |
| `vfmsubadd213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsubadd213ph' |
| `vfmsubadd231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmsubadd231ph' |
| `vfmulcph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmulcph' |
| `vfmulcsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfmulcsh' |
| `vfnmadd132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd132ph' |
| `vfnmadd132sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd132sh' |
| `vfnmadd213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd213ph' |
| `vfnmadd213sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd213sh' |
| `vfnmadd231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd231ph' |
| `vfnmadd231sh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmadd231sh' |
| `vfnmsub132ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmsub132ph' |
| `vfnmsub213ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmsub213ph' |
| `vfnmsub231ph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfnmsub231ph' |
| `vfrczpd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfrczpd' |
| `vfrczps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfrczps' |
| `vfrczsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfrczsd' |
| `vfrczss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vfrczss' |
| `vgetexpbf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vgetexpbf16' |
| `vgetmantbf16 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vgetmantbf16' |
| `vinsertf32x4 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinsertf32x4' |
| `vinsertf32x8 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinsertf32x8' |
| `vinsertf64x4 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinsertf64x4' |
| `vinserti32x4 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinserti32x4' |
| `vinserti32x8 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinserti32x8' |
| `vinserti64x2 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinserti64x2' |
| `vinserti64x4 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vinserti64x4' |
| `vldmxcsr [eax]` | 2:1: error[AS121]: unsupported instruction 'vldmxcsr' |
| `vmaskmovdqu xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmaskmovdqu' |
| `vmaxph xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmaxph' |
| `vmaxsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmaxsh' |
| `vmovd xmm0, xmm1` | 2:13: error[AS105]: operand 2 of 'vmovd' must be a 32-bit general register or a memory operand |
| `vmovdqu8 xmm0, xmm1` | 2:16: error[AS103]: operand 2 of 'vmovdqu8' must be a memory operand |
| `vmovhlps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmovhlps' |
| `vmovhpd xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vmovhpd' |
| `vmovhps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vmovhps' |
| `vmovlhps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmovlhps' |
| `vmovlpd xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vmovlpd' |
| `vmovlps xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vmovlps' |
| `vmovntdqa xmm0, [eax]` | 2:1: error[AS121]: unsupported instruction 'vmovntdqa' |
| `vmovw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vmovw' |
| `vpalignr zmm0, [eax], 1` | 2:10: error[AS108]: operand 1 of 'vpalignr' must be a xmm register |
| `vpandnq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpandnq' |
| `vpandq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpandq' |
| `vpclmulhqhqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpclmulhqhqdq' |
| `vpclmulhqlqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpclmulhqlqdq' |
| `vpclmullqhqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpclmullqhqdq' |
| `vpclmullqlqdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpclmullqlqdq' |
| `vpcmpgtq xmm0, xmm1` | 2:10: error[AS110]: operand 1 of 'vpcmpgtq' must be a mask register |
| `vpcompressb xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpcompressb' |
| `vpcompressw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpcompressw' |
| `vpdpbusd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpdpbusd' |
| `vpdpbusds xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpdpbusds' |
| `vpdpwssd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpdpwssd' |
| `vpdpwssds xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpdpwssds' |
| `vpermw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpermw' |
| `vpexpandb xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpexpandb' |
| `vpexpandw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpexpandw' |
| `vphaddbd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddbd' |
| `vphaddbq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddbq' |
| `vphaddbw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddbw' |
| `vphadddq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphadddq' |
| `vphaddubd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddubd' |
| `vphaddubq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddubq' |
| `vphaddubw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddubw' |
| `vphaddudq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddudq' |
| `vphadduwd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphadduwd' |
| `vphadduwq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphadduwq' |
| `vphaddwd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddwd' |
| `vphaddwq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphaddwq' |
| `vphsubbw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphsubbw' |
| `vphsubdq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphsubdq' |
| `vphsubwd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vphsubwd' |
| `vpopcntb xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpopcntb' |
| `vpopcntd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpopcntd' |
| `vpopcntq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpopcntq' |
| `vpopcntw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpopcntw' |
| `vporq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vporq' |
| `vprotb xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vprotb' |
| `vprotd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vprotd' |
| `vprotq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vprotq' |
| `vprotw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vprotw' |
| `vpshab xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshab' |
| `vpshad xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshad' |
| `vpshaq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshaq' |
| `vpshaw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshaw' |
| `vpshlb xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshlb' |
| `vpshld xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshld' |
| `vpshldd zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshldd' |
| `vpshldq zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshldq' |
| `vpshldvd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshldvd' |
| `vpshldvq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshldvq' |
| `vpshldvw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshldvw' |
| `vpshldw zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshldw' |
| `vpshlq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshlq' |
| `vpshlw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshlw' |
| `vpshrdd zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshrdd' |
| `vpshrdq zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshrdq' |
| `vpshrdvd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshrdvd' |
| `vpshrdvq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshrdvq' |
| `vpshrdvw xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpshrdvw' |
| `vpshrdw zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vpshrdw' |
| `vpsraq xmm0, xmm1` | 2:14: error[AS096]: instruction requires an 8-bit immediate operand |
| `vpxorq xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vpxorq' |
| `vrcp14sd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrcp14sd' |
| `vrcp14ss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrcp14ss' |
| `vrcpbf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrcpbf16' |
| `vrcpps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrcpps' |
| `vrcpss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrcpss' |
| `vreducebf16 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vreducebf16' |
| `vrndscalebf16 zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vrndscalebf16' |
| `vrndscaleph zmm0, [eax], 1` | 2:1: error[AS121]: unsupported instruction 'vrndscaleph' |
| `vrsqrt14sd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrsqrt14sd' |
| `vrsqrt14ss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrsqrt14ss' |
| `vrsqrtbf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrsqrtbf16' |
| `vrsqrtps xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrsqrtps' |
| `vrsqrtss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vrsqrtss' |
| `vsha512msg2 ymm0, ymm1` | 2:1: error[AS121]: unsupported instruction 'vsha512msg2' |
| `vsqrtbf16 xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vsqrtbf16' |
| `vstmxcsr [eax]` | 2:1: error[AS121]: unsupported instruction 'vstmxcsr' |
| `vucomxsd xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vucomxsd' |
| `vucomxsh xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vucomxsh' |
| `vucomxss xmm0, xmm1` | 2:1: error[AS121]: unsupported instruction 'vucomxss' |
| `xrstors64 [eax]` | 2:1: error[AS121]: unsupported instruction 'xrstors64' |
| `xsavec64 [eax]` | 2:1: error[AS121]: unsupported instruction 'xsavec64' |
| `xsaveopt64 [eax]` | 2:1: error[AS121]: unsupported instruction 'xsaveopt64' |
| `xsaves64 [eax]` | 2:1: error[AS121]: unsupported instruction 'xsaves64' |

## 未定（两侧均失败，模板未覆盖该形态）

- `aaa`
- `aad`
- `aam`
- `aas`
- `aeskeygenassist`
- `andnb`
- `andnd`
- `andnq`
- `andnw`
- `arpl`
- `bb0_reset`
- `bb1_reset`
- `blendpd`
- `blendps`
- `bndcl`
- `bndcn`
- `bndcu`
- `bndldx`
- `bndmk`
- `bndmov`
- `bndstx`
- `bound`
- `cmppd`
- `cmpps`
- `cmpss`
- `cmpxchg486`
- `cpu_read`
- `cpu_write`
- `cvtpd2pi`
- `cvtps2pi`
- `cvttpd2pi`
- `cvttps2pi`
- `daa`
- `das`
- `dmint`
- `dppd`
- `dpps`
- `dword`
- `endstruc`
- `enter`
- `enterd`
- `enterq`
- `enterw`
- `equ`
- `extractps`
- `gf2p8affineqb`
- `hint_nop`
- `hreset`
- `ibts`
- `incbin`
- `insertps`
- `int`
- `into`
- `invept`
- `invpcid`
- `invvpid`
- `jcxz`
- `jecxz`
- `jmpabs`
- `jrcxz`
- `kandn`
- `kmov`
- `kmovb`
- `kmovd`
- `kmovq`
- `kmovw`
- `knot`
- `knotb`
- `knotd`
- `knotq`
- `knotw`
- `kor`
- `korb`
- `kord`
- `korq`
- `kortest`
- `kortestb`
- `kortestd`
- `kortestq`
- `kortestw`
- `korw`
- `kshiftl`
- `kshiftlb`
- `kshiftld`
- `kshiftlq`
- `kshiftlw`
- `kunpck`
- `kunpckbw`
- `kunpckd`
- `kunpckdq`
- `kunpckq`
- `kunpckw`
- `kunpckwd`
- `kxnor`
- `kxnorb`
- `kxnord`
- `kxnorq`
- `kxnorw`
- `kxor`
- `kxorb`
- `kxord`
- `kxorq`
- `kxorw`
- `lds`
- `leaved`
- `les`
- `loopnz`
- `loopz`
- `lwpins`
- `lwpval`
- `maskmovq`
- `monitorw`
- `movb`
- `movdq2q`
- `movmskpd`
- `movmskps`
- `movntdq`
- `movntpd`
- `movntps`
- `movntq`
- `movntsd`
- `movntss`
- `movq2dq`
- `movw`
- `movzxd`
- `mpsadbw`
- `nobnd`
- `notb`
- `notd`
- `notq`
- `notw`
- `o64`
- `orb`
- `ord`
- `orq`
- `ortest`
- `ortestb`
- `ortestd`
- `ortestq`
- `ortestw`
- `orw`
- `out`
- `palignr`
- `pblendw`
- `pclmulqdq`
- `pcmpestri`
- `pcmpestrm`
- `pcmpistri`
- `pcmpistrm`
- `pextrb`
- `pextrd`
- `pextrq`
- `pextrw`
- `pf2iw`
- `pfnacc`
- `pfpnacc`
- `pfrcpv`
- `pfrsqrtv`
- `pi2fw`
- `pinsrb`
- `pinsrd`
- `pinsrq`
- `pinsrw`
- `pmovmskb`
- `popa`
- `popad`
- `popaw`
- `popfd`
- `pshufw`
- `psubsiw`
- `pswapd`
- `pusha`
- `pushad`
- `pushaw`
- `pushfd`
- `rdm`
- `rdshr`
- `resb`
- `resd`
- `reso`
- `resq`
- `rest`
- `resw`
- `resy`
- `resz`
- `retd`
- `retnd`
- `roundpd`
- `roundps`
- `roundsd`
- `roundss`
- `rsdc`
- `rsldt`
- `rsts`
- `salc`
- `sha1rnds4`
- `shiftlb`
- `shld`
- `shrd`
- `shufpd`
- `shufps`
- `smint`
- `smintold`
- `svdc`
- `svldt`
- `svts`
- `t2rpntlvwz0`
- `t2rpntlvwz0rs`
- `t2rpntlvwz0t1`
- `t2rpntlvwz1`
- `t2rpntlvwz1rs`
- `t2rpntlvwz1t1`
- `tcmmimfp16ps`
- `tcmmrlfp16ps`
- `tconjtfp16`
- `tcvtrowd2ps`
- `tcvtrowps2phh`
- `tcvtrowps2phl`
- `tdpbf16ps`
- `tdpbf8ps`
- `tdpbhf8ps`
- `tdpbssd`
- `tdpbsud`
- `tdpbusd`
- `tdpbuud`
- `tdpfp16ps`
- `tdphbf8ps`
- `tdphf8ps`
- `tileloadd`
- `tileloaddrs`
- `tileloaddrst1`
- `tileloaddt1`
- `tilemovrow`
- `tilestored`
- `tilezero`
- `times`
- `tmmultf32ps`
- `ttcmmimfp16ps`
- `ttcmmrlfp16ps`
- `ttdpbf16ps`
- `ttdpfp16ps`
- `ttmmultf32ps`
- `ttransposed`
- `tword`
- `umov`
- `unpck`
- `unpckbw`
- `unpckd`
- `unpckdq`
- `unpckq`
- `unpckw`
- `unpckwd`
- `v4fmaddps`
- `v4fmaddss`
- `v4fnmaddps`
- `v4fnmaddss`
- `vaddbf16`
- `vblendpd`
- `vblendps`
- `vblendvpd`
- `vblendvps`
- `vbroadcastf128`
- `vbroadcastsd`
- `vcmpbf16`
- `vcmpph`
- `vcmpps`
- `vcmpsh`
- `vcvt2ph2bf8`
- `vcvt2ph2bf8s`
- `vcvt2ph2hf8`
- `vcvt2ph2hf8s`
- `vcvt2ps2phx`
- `vcvtbiasph2bf8`
- `vcvtbiasph2bf8s`
- `vcvtbiasph2hf8`
- `vcvtbiasph2hf8s`
- `vcvtps2ph`
- `vdivbf16`
- `vdppd`
- `vdpphps`
- `vdpps`
- `vextractf128`
- `vextractps`
- `vfixupimmsd`
- `vfixupimmss`
- `vfmadd123pd`
- `vfmadd123ps`
- `vfmadd123sd`
- `vfmadd123ss`
- `vfmadd132bf16`
- `vfmadd132pd`
- `vfmadd132ps`
- `vfmadd132sd`
- `vfmadd132ss`
- `vfmadd213bf16`
- `vfmadd213pd`
- `vfmadd213ps`
- `vfmadd213sd`
- `vfmadd213ss`
- `vfmadd231bf16`
- `vfmadd231pd`
- `vfmadd231ps`
- `vfmadd231sd`
- `vfmadd231ss`
- `vfmadd312pd`
- `vfmadd312ps`
- `vfmadd312sd`
- `vfmadd312ss`
- `vfmadd321pd`
- `vfmadd321ps`
- `vfmadd321sd`
- `vfmadd321ss`
- `vfmaddpd`
- `vfmaddps`
- `vfmaddsd`
- `vfmaddss`
- `vfmaddsub123pd`
- `vfmaddsub123ps`
- `vfmaddsub132pd`
- `vfmaddsub132ps`
- `vfmaddsub213pd`
- `vfmaddsub213ps`
- `vfmaddsub231pd`
- `vfmaddsub231ps`
- `vfmaddsub312pd`
- `vfmaddsub312ps`
- `vfmaddsub321pd`
- `vfmaddsub321ps`
- `vfmaddsubpd`
- `vfmaddsubps`
- `vfmsub123pd`
- `vfmsub123ps`
- `vfmsub123sd`
- `vfmsub123ss`
- `vfmsub132bf16`
- `vfmsub132pd`
- `vfmsub132ps`
- `vfmsub132sd`
- `vfmsub132ss`
- `vfmsub213bf16`
- `vfmsub213pd`
- `vfmsub213ps`
- `vfmsub213sd`
- `vfmsub213ss`
- `vfmsub231bf16`
- `vfmsub231pd`
- `vfmsub231ps`
- `vfmsub231sd`
- `vfmsub231ss`
- `vfmsub312pd`
- `vfmsub312ps`
- `vfmsub312sd`
- `vfmsub312ss`
- `vfmsub321ps`
- `vfmsub321sd`
- `vfmsub321ss`
- `vfmsubaddpd`
- `vfmsubaddps`
- `vfmsubpd`
- `vfmsubps`
- `vfmsubsd`
- `vfmsubss`
- `vfnmadd123sd`
- `vfnmadd123ss`
- `vfnmadd132bf16`
- `vfnmadd132sd`
- `vfnmadd132ss`
- `vfnmadd213bf16`
- `vfnmadd213sd`
- `vfnmadd213ss`
- `vfnmadd231bf16`
- `vfnmadd231sd`
- `vfnmadd231ss`
- `vfnmadd312sd`
- `vfnmadd312ss`
- `vfnmadd321sd`
- `vfnmadd321ss`
- `vfnmaddpd`
- `vfnmaddps`
- `vfnmaddsd`
- `vfnmaddss`
- `vfnmsub123sd`
- `vfnmsub123ss`
- `vfnmsub132bf16`
- `vfnmsub132sd`
- `vfnmsub132ss`
- `vfnmsub213bf16`
- `vfnmsub213sd`
- `vfnmsub213ss`
- `vfnmsub231bf16`
- `vfnmsub231pd`
- `vfnmsub231ps`
- `vfnmsub231sd`
- `vfnmsub231ss`
- `vfnmsub312sd`
- `vfnmsub312ss`
- `vfnmsub321pd`
- `vfnmsub321ps`
- `vfnmsub321sd`
- `vfnmsub321ss`
- `vfnmsubpd`
- `vfnmsubps`
- `vfnmsubsd`
- `vfnmsubss`
- `vfpclassbf16`
- `vfpclasspd`
- `vfpclassps`
- `vfpclasssd`
- `vfpclassss`
- `vgatherdpd`
- `vgatherdps`
- `vgatherpf0dpd`
- `vgatherpf0dps`
- `vgatherpf0qpd`
- `vgatherpf0qps`
- `vgatherpf1dpd`
- `vgatherpf1dps`
- `vgatherpf1qpd`
- `vgatherpf1qps`
- `vgatherqpd`
- `vgatherqps`
- `vgetexpsd`
- `vgetexpss`
- `vgetmantsd`
- `vgetmantss`
- `vinsertf128`
- `vinsertps`
- `vldqqu`
- `vmaskmovpd`
- `vmaskmovps`
- `vmaxbf16`
- `vminbf16`
- `vminmaxbf16`
- `vminmaxpd`
- `vminmaxph`
- `vminmaxps`
- `vminmaxsd`
- `vminmaxsh`
- `vminmaxss`
- `vmovntdq`
- `vmovntpd`
- `vmovntps`
- `vmpsadbw`
- `vmulbf16`
- `vp4dpwssd`
- `vp4dpwssds`
- `vpblendmb`
- `vpblendmd`
- `vpblendmq`
- `vpblendmw`
- `vpblendvb`
- `vpblendw`
- `vpbroadcastmb2q`
- `vpbroadcastmw2d`
- `vpcmov`
- `vpcmpb`
- `vpcmpd`
- `vpcmpestri`
- `vpcmpestrm`
- `vpcmpgeub`
- `vpcmpgeud`
- `vpcmpgeuq`
- `vpcmpgeuw`
- `vpcmpgew`
- `vpcmpgtub`
- `vpcmpgtud`
- `vpcmpgtuq`
- `vpcmpgtuw`
- `vpcmpistri`
- `vpcmpistrm`
- `vpcmpleb`
- `vpcmpled`
- `vpcmpleq`
- `vpcmpleub`
- `vpcmpleud`
- `vpcmpleuq`
- `vpcmpleuw`
- `vpcmplew`
- `vpcmpltb`
- `vpcmpltd`
- `vpcmpnleb`
- `vpcmpnled`
- `vpcmpnleq`
- `vpcmpnleub`
- `vpcmpnleud`
- `vpcmpnleuq`
- `vpcmpnleuw`
- `vpcmpnlew`
- `vpcmpnltb`
- `vpcmpnltd`
- `vpcmpnltq`
- `vpcmpnltub`
- `vpcmpnltud`
- `vpcmpnltuq`
- `vpcmpnltuw`
- `vpcmpnltw`
- `vpcmpq`
- `vpcmpub`
- `vpcmpud`
- `vpcmpuq`
- `vpcomb`
- `vpcomd`
- `vpcomq`
- `vpcomub`
- `vpcomud`
- `vpcomuq`
- `vpcomuw`
- `vpcomw`
- `vpdpbssd`
- `vpdpbssds`
- `vpdpbsud`
- `vpdpbsuds`
- `vpdpbuud`
- `vpdpbuuds`
- `vpdpwsud`
- `vpdpwsuds`
- `vpdpwusd`
- `vpdpwusds`
- `vpdpwuud`
- `vpdpwuuds`
- `vpermt2b`
- `vpermt2d`
- `vpermt2pd`
- `vpermt2ps`
- `vpermt2q`
- `vpermt2w`
- `vpextrb`
- `vpextrd`
- `vpextrq`
- `vpextrw`
- `vpgatherdd`
- `vpgatherdq`
- `vpgatherqd`
- `vpgatherqq`
- `vpinsrb`
- `vpinsrd`
- `vpinsrq`
- `vpinsrw`
- `vpmacsdd`
- `vpmacsdqh`
- `vpmacsdql`
- `vpmacssdd`
- `vpmacssdqh`
- `vpmacssdql`
- `vpmacsswd`
- `vpmacssww`
- `vpmacswd`
- `vpmacsww`
- `vpmadcsswd`
- `vpmadcswd`
- `vpmadd52huq`
- `vpmadd52luq`
- `vpmovd2m`
- `vpmovm2b`
- `vpmovm2d`
- `vpmovm2q`
- `vpmovm2w`
- `vpmovmskb`
- `vpmovq2m`
- `vpmovw2m`
- `vpperm`
- `vpshufbitqmb`
- `vpternlogd`
- `vpternlogq`
- `vrangesd`
- `vrangess`
- `vreducesd`
- `vreducess`
- `vrndscalesd`
- `vrndscalesh`
- `vrndscaless`
- `vroundpd`
- `vroundps`
- `vroundsd`
- `vroundss`
- `vscalefbf16`
- `vsha512msg1`
- `vsha512rnds2`
- `vsm3msg1`
- `vsm3msg2`
- `vsm3rnds2`
- `vsm4key4`
- `vsm4rnds4`
- `vsubbf16`
- `wrshr`
- `wrssq`
- `wrussq`
- `xabort`
- `xbegin`
- `xbts`
- `xnor`
- `xnorb`
- `xnord`
- `xnorq`
- `xnorw`
- `xorb`
- `xord`
- `xorq`
- `xorw`

## 已支持（仅计数，不逐条列）

共 758 条助记符在试探模板下两侧都成功，包括由 tatum 手写分派族支持的 `in`/`sgdt`/`lgdt` 一类名字差集假阳性。

## 口径边界

- 候选只表示「手册列出、本机 NASM 接受、tatum 拒绝」，不是缺陷判定。
- 已登记偏离需人工对照 ADR-0074 §4.2 后逐条标注；本脚本不自动定性。
- 补登记须另开 ADR/TC 并定逐字节判据；本审计不改任何产物。
