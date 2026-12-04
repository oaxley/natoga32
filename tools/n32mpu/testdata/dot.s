; n32mpu sample: dot product of N pairs, X[vec_a] . Y[vec_b] -> out0, then halt.
; Assembled by the ctest n32mpu_sample, with its include file read back by n32asm.

        .equ    N, 4
        .global start, vec_a, vec_b

        .p
start:  li      r0, vec_a
        li      r4, vec_b
        fclr    f0
        move    x:(r0)+, f1     y:(r4)+, f2
        do      N - 1, loop_end
        fmac    f0, f1, f2      x:(r0)+, f1     y:(r4)+, f2
loop_end:
        fmac    f0, f1, f2
        mov     out0, f0
        halt

        .x
        .org    16
vec_a:  .float  1.0, 2.0, 3.0, 4.0

        .y
vec_b:  .float  0.5, 0.5, -0.5, 10.0
