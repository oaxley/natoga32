# MPU: examples

This page gives complete MPU routines and the CPU code that calls them: a dot product, a 3D point transform, an affine matrix for the video chip and a resident routine.

Each MPU routine assembles with `n32mpu`, and the cycle counts and results below come from running it in the emulator.
The instructions are in [Instruction set](isa.md), the registers the CPU uses in [CPU interface](cpu-interface.md).

## Dot product

The sum of `N` products `X[vec_a + k] × Y[vec_b + k]`, into `out0`.
This is `tools/n32mpu/testdata/dot.s`, the sample that the tests assemble.

```asm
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
```

- The `move` before the loop loads the first pair. Each `fmac` then multiplies the pair it has and loads the next one in the same cycle: the moves read the old `f1` and `f2` before they are replaced.
- The last `fmac` is out of the loop, so the loop does not read past the vectors.
- Result: `out0` = 40.0, in 11 cycles. With `N` pairs the routine takes `N` + 7 cycles: a loop pass costs no cycle.

## 3D point transform

Each point (x, y, z) in X is rotated and moved by a 3 × 4 matrix in Y, then projected: sx = X × focal / Z, sy = Y × focal / Z.
The screen coordinates are written back into X in 16.16, ready for the CPU.
`in0` holds the number of points.

```asm
        .global xform, focal, points, screen, matrix

        .p
xform:  li      r0, points          ; X: x, y, z of each point
        li      r1, screen          ; X: sx, sy of each point, 16.16
        li      r4, matrix          ; Y: the 12 floats of the matrix
        li      m4, 12              ; modulo 12: after a point, r4 is back on m00
        move    y:focal, f0
        mov     i0, in0
        do      i0, next
        move    x:(r0)+, f1                        ; x
        move    x:(r0)+, f2     y:(r4)+, f4        ; y, m00
        move    x:(r0)+, f3     y:(r4)+, f5        ; z, m01
        fmul    f8, f1, f4      y:(r4)+, f6        ; X = m00 x        f6 = m02
        fmac    f8, f2, f5      y:(r4)+, f7        ;   + m01 y        f7 = tx
        fmac    f8, f3, f6      y:(r4)+, f4        ;   + m02 z        f4 = m10
        fadd    f8, f8, f7      y:(r4)+, f5        ;   + tx           f5 = m11
        fmul    f9, f1, f4      y:(r4)+, f6        ; Y = m10 x        f6 = m12
        fmac    f9, f2, f5      y:(r4)+, f7        ;   + m11 y        f7 = ty
        fmac    f9, f3, f6      y:(r4)+, f4        ;   + m12 z        f4 = m20
        fadd    f9, f9, f7      y:(r4)+, f5        ;   + ty           f5 = m21
        fmul    f10, f1, f4     y:(r4)+, f6        ; Z = m20 x        f6 = m22
        fmac    f10, f2, f5     y:(r4)+, f7        ;   + m21 y        f7 = tz
        fmac    f10, f3, f6                        ;   + m22 z
        fadd    f10, f10, f7                       ;   + tz
        frcp    f11, f10                           ; 1 / Z (4 cycles)
        fmul    f11, f11, f0                       ; focal / Z
        fmul    f8, f8, f11
        fmul    f9, f9, f11
        fcvt.x32 f8, f8, 16                        ; sx in 16.16
        fcvt.x32 f9, f9, 16     f8, x:(r1)+        ; sy in 16.16, store sx
        move    f9, x:(r1)+                        ; store sy
next:   halt

        .x
points: .space  3 * 64              ; up to 64 points
screen: .space  2 * 64

        .y
matrix: .float  1.0, 0.0, 0.0, 0.0  ; m00 m01 m02 tx: a multiple of 16 for the modulo
        .float  0.0, 1.0, 0.0, 0.0  ; m10 m11 m12 ty
        .float  0.0, 0.0, 1.0, 5.0  ; m20 m21 m22 tz
focal:  .float  256.0
```

- `m4` = 12 makes Y a ring of 12 words from `matrix`: after the 12th load, `r4` is back on `m00` with no instruction to reset it. A modulo buffer of 12 words starts at a multiple of 16 (the power of two at or above 12), so `matrix` is at 0.
- The matrix loads run in the moves of the multiplies: a point takes 22 instructions and 25 cycles, `frcp` included.
- The store of `sx` rides on the conversion of `sy`: the move stores `f8` as it was when the instruction started, already converted by the instruction before.
- With the matrix above and focal 256, the points (0, 0, 0), (1, 2, 0) and (−1, 0.5, 3) give (0, 0), (51.2, 102.4) and (−32, 16). The three points take 83 cycles: 7 to set up, 25 a point, 1 for `halt`.
- 64 points take about 1,600 cycles, half of one percent of a frame.

### The CPU side

The CPU copies the points into X with DMA channel 2, runs the routine, then copies the screen coordinates back.
`point.inc` is the file that `n32mpu -inc point.inc` wrote: it gives `xform`, `points_DMA` and `screen_DMA`.

```asm
.include "n32hw.inc"
.include "point.inc"

.equ DMA2_SRC,        DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_SRC
.equ DMA2_SRC_OFFSET, DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_SRC_OFFSET
.equ DMA2_DST,        DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_DST
.equ DMA2_LEN,        DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_LEN
.equ DMA2_CTL,        DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_CTL
.equ DMA2_STATUS,     DMA_CH_BASE + DMA_CH_MPU * DMA_CH_SIZE + DMA_STATUS

.text
    # a0 = address of the points in RAM (3 floats each), a1 = number of points (1 to 64)
    # a2 = address of the screen coordinates in RAM (2 words of 16.16 each)
    li    s0, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE
    li    s1, IO_BASE + IO_SLOT_MPU * IO_SLOT_SIZE
    # 1. RAM -> X[points]: channel 2, memory to device
    sw    a0, DMA2_SRC(s0)
    li    t0, points_DMA
    sw    t0, DMA2_SRC_OFFSET(s0)
    sw    zero, DMA2_DST(s0)
    slli  t1, a1, 1
    add   t1, t1, a1
    slli  t1, t1, 2                 # 12 bytes per point
    sw    t1, DMA2_LEN(s0)
    li    t0, DMA_CTL_START | DMA_CTL_DIR
    sw    t0, DMA2_CTL(s0)
wait_in:
    lw    t0, DMA2_STATUS(s0)
    andi  t0, t0, DMA_STATUS_BUSY
    beqz  t0, run
    li    t2, HW_DMA0 + DMA_CH_MPU
    sleep.t t2, zero
    j     wait_in
    # 2. start the routine with the count in in0
run:
    sw    a1, MPU_IN0(s1)
    li    t0, xform
    sw    t0, MPU_PC(s1)
    li    t0, MPU_CTRL_START
    sw    t0, MPU_CTRL(s1)
wait_mpu:
    lw    t0, MPU_STATUS(s1)
    andi  t0, t0, MPU_STATUS_RUNNING
    beqz  t0, out
    li    t2, HW_MPU
    sleep.t t2, zero
    j     wait_mpu
    # 3. X[screen] -> RAM: channel 2, device to memory
out:
    lw    t0, MPU_STATUS(s1)
    srli  t0, t0, MPU_STATUS_ERROR_SHIFT
    andi  t0, t0, 0xFF              # error code of the run, 0 = halt
    bnez  t0, failed
    sw    zero, DMA2_SRC(s0)
    li    t0, screen_DMA
    sw    t0, DMA2_SRC_OFFSET(s0)
    sw    a2, DMA2_DST(s0)
    slli  t1, a1, 3                 # 8 bytes per point
    sw    t1, DMA2_LEN(s0)
    li    t0, DMA_CTL_START
    sw    t0, DMA2_CTL(s0)
failed:
    ret
```

- The DMA error codes are not tested here, to keep the example short: read them as in [DMA: waiting for a copy](../dma.md#waiting-for-a-copy).
- The last copy is left running: wait on `HW_DMA2` before reading the screen coordinates.
- To load the program itself, copy each section of the `MPUC` asset with channel 2, P included. See [Chunks: MPUC](../cartridge/chunks.md#mpuc).

## Affine matrix for the video chip

The video chip maps the screen to the texture with a matrix of four signed 16-bit values in 8.8 or 4.12 (see [Video chip: matrices](../video.md#matrices)).
To rotate by θ and zoom by z, it needs pa = pd = cos θ / z, pb = sin θ / z, pc = −sin θ / z.
This routine takes θ and z in 16.16 in `in0` and `in1`, and returns the matrix as two packed words in 8.8.

```asm
        .global affine

        .p
affine: mov     f0, in0
        mov     f1, in1
        fcvt.f32 f0, f0, 16         ; angle, 16.16 to float
        fcvt.f32 f1, f1, 16         ; zoom, 16.16 to float
        frcp    f1, f1              ; 1 / zoom: the chip maps the screen to the texture
        fcos    f2, f0
        fsin    f3, f0
        fmul    f2, f2, f1          ; cos / zoom
        fmul    f3, f3, f1          ; sin / zoom
        fneg    f4, f3
        fcvt.x16 f2, f2, 8          ; pa = pd, 8.8
        fcvt.x16 f3, f3, 8          ; pb
        fcvt.x16 f4, f4, 8          ; pc
        fpack   f5, f2, f3          ; pa | pb << 16
        fpack   f6, f4, f2          ; pc | pd << 16
        mov     out0, f5
        mov     out1, f6
        halt
```

- `out0` and `out1` are the two words of the matrix, in the order of the table: store them at `table + n × 8` and `table + n × 8 + 4`.
- For θ = 30° (0.5236 in 16.16) and z = 2: `out0` = `0x0040_006F`, `out1` = `0x006F_FFC0`, that is pa = pd = 0.434, pb = 0.25, pc = −0.25. 23 cycles.
- For 4.12, convert with 12 fraction bits instead of 8. A value out of the range clamps and sets NV.

## Resident routine

A routine that never halts: it waits for the doorbell, computes, signals and waits again.
Each command here computes `out0` = √(in0² + in1²), in floats.

```asm
        .global serve

        .p
serve:  wait                    ; until the CPU rings the doorbell
        mov     f0, in0
        mov     f1, in1
        fmul    f2, f0, f0
        fmac    f2, f1, f1
        fsqrt   f2, f2          ; 6 cycles
        mov     out0, f2
        signal                  ; HW_MPU, the MPU goes on
        jmp     serve
```

The CPU starts it once at `serve`. Then, for each command:

1. write `MPU_IN0` and `MPU_IN1`;
2. store `MPU_CTRL_DOORBELL | MPU_CTRL_CLEAR_SIGNAL` to `MPU_CTRL`: it clears the last signal, then rings;
3. sleep on `HW_MPU` in a loop until `MPU_STATUS_SIGNAL` is set;
4. read `MPU_OUT0`.

A command takes 14 cycles from the doorbell to the signal. With in0 = 3 and in1 = 4, `out0` = 5.0.
To end the resident routine, store `MPU_CTRL_STOP`: the run ends with code 8.

## See also

- [MPU](README.md)
- [Instruction set](isa.md)
- [CPU interface](cpu-interface.md)
- [n32mpu](../../tools/n32mpu/README.md)
- [DMA](../dma.md)
- [Video chip](../video.md)
