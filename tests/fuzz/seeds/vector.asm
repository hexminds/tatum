bits 64
    vaddps xmm0, xmm1, xmm2
    vaddps ymm0, ymm1, ymm2
    vaddps zmm0{k1}{z}, zmm1, zmm2
    vfmadd132ps zmm0, zmm1, [rax]{1to16}
    aesenc xmm0, xmm1
    movdqa xmm0, [rax]
    prefetcht0 [rax]
