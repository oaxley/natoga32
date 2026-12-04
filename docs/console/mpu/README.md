# MPU

This page describes the MPU, the maths coprocessor of the console: what it does, its memories and registers, its timing and its number rules.

The MPU is a second processor with its own program. It gives the game 32-bit IEEE floats, which the RISC-V CPU does not have.
It is a toolbox, not a library: it has no "rotate" or "transform" instruction. The game writes its own routines in MPU assembly and assembles them with [n32mpu](../../tools/n32mpu/README.md).

The model is the Motorola 56001 (X and Y data memories, parallel moves, hardware loops, modulo addressing) with the float arithmetic of the 96002.

## Overview

| Feature | Summary |
|---------|---------|
| Clock | The console clock: 300,000 MPU cycles per frame, in lockstep with the CPU |
| Numbers | IEEE 754 binary32, round to nearest even, fused multiply-add, flush to zero, one canonical NaN |
| Speed | 1 instruction per cycle, a multiply-add and two memory moves in one instruction |
| Memories | P (program) 4,096 instructions, X and Y 16,384 words each, all private to the MPU |
| Special functions | Divide, reciprocal, square root, 1 / √, sin and cos from a ROM table |
| Conversions | Float to and from the fixed-point formats of the CPU and the video chip (8.8, 4.12, 16.16, ...) |
| CPU interface | Registers in I/O slot 3: start address, start / stop, mailbox of 8 + 8 words, doorbell, status |
| Data | In and out through DMA channel 2 and the mailbox only |
| End | The hardware event `HW_MPU`. Errors stop the MPU with a code, never trap the CPU |

The pages:

| Page | Content |
|------|---------|
| [Instruction set](isa.md) | Registers, encoding, every instruction, cycle table, assembly syntax |
| [CPU interface](cpu-interface.md) | Registers seen by the CPU, start, halt, stop, signal, wait, errors, `HW_MPU`, DMA channel 2, reset |
| [Examples](examples.md) | Dot product, 3D point transform, affine matrix for the video chip, a resident routine, and the CPU side |

The constants (register offsets, bits, error codes, sizes) are in `sdk/n32hw.json`, see [n32hwgen](../../tools/n32hwgen.md).

## How a game uses it

The CPU calls routines:

1. The game loads an MPU program and its data into the MPU with DMA channel 2. A program is an `MPUC` asset of the cartridge.
2. It writes the parameters into the mailbox (`MPU_IN0` to `MPU_IN7`), the routine address into `MPU_PC`, and starts the MPU.
3. The MPU runs alongside the CPU. The thread sleeps on `HW_MPU` or keeps working.
4. The routine ends with `halt`, which raises `HW_MPU`. The game reads the results in the mailbox (`MPU_OUT0` to `MPU_OUT7`), or copies them out of X or Y with the DMA.

A game that wants a resident program starts a routine that never halts: it loops on `wait` and answers each doorbell with `signal`.
See [CPU interface](cpu-interface.md) and [Examples](examples.md#resident-routine).

The MPU does not:

- read or write RAM, Video RAM or device registers: it reaches only its own memories;
- trap the CPU, or take interrupts: it has no privilege modes;
- touch the audio;
- start by itself: at reset it is stopped, and nothing starts it but a store to `MPU_CTRL`.

## Memories

Three separate memories (Harvard), word-addressed. They are not in the RISC-V address space.

| Memory | Size | Word | Words | MPU addresses | DMA channel 2 offset |
|--------|------|------|-------|---------------|----------------------|
| P (program) | 32 KiB | 64 bits, one instruction | 4,096 | 0 to 4,095 | `0x0_0000` to `0x0_7FFF` |
| X (data) | 64 KiB | 32 bits | 16,384 | 0 to 16,383 | `0x1_0000` to `0x1_FFFF` |
| Y (data) | 64 KiB | 32 bits | 16,384 | 0 to 16,383 | `0x2_0000` to `0x2_FFFF` |
| Sin table (ROM) | 1,025 floats | 32 bits | | not addressable, read by `fsin` and `fcos` | |

- A program cannot read or write P. Only the DMA writes it.
- One instruction can read or write X and Y together, one move on each.
- A data word is raw 32 bits: a float, an integer, or two 16-bit fixed-point values.
- Words are little-endian when the DMA sees them as bytes.
- The memories hold the working set, not the scene: big data (vertex lists, body states) streams in and out with the DMA.

## Registers

| Register | Count | Width | Use |
|----------|-------|-------|-----|
| `f0` to `f15` | 16 | 32 | Float operands; also raw bits (fixed-point results, packed pairs) |
| `i0` to `i7` | 8 | 32 | Integers: counters, integer maths, loop counts |
| `r0` to `r7` | 8 | 16 | Address registers: a word address in X or Y |
| `n0` to `n7` | 8 | 16 | Offsets: the step of `(rk)+nk` and `(rk)-nk` |
| `m0` to `m7` | 8 | 16 | Modifiers: 0 = linear, M = a modulo buffer of M words |
| `in0` to `in7` | 8 | 32 | Mailbox from the CPU, read-only for the MPU |
| `out0` to `out7` | 8 | 32 | Mailbox to the CPU, write-only for the MPU |
| `sr` | 1 | 32 | Flags N, Z, U for the branches; sticky NV, DZ, OF |
| `pc` | 1 | 12 | Instruction address |
| `lc`, `la` | 1 each | 32, 12 | Loop count and loop end |
| System stack | 16 entries | | Return addresses (`jsr`) and saved loops (`do`), not addressable |

The numbers, classes and encodings are in [Instruction set: registers](isa.md#registers).

## Timing

- The MPU runs one cycle for every console cycle, whatever the CPU does: running, Idle, or every thread asleep. When the console skips idle time, the MPU runs the skipped cycles and its event still comes at its exact cycle.
- It does not run while the host pauses the console.
- Every instruction takes 1 cycle, except `fsin` and `fcos` (2), `frcp` (4), `fdiv` and `fsqrt` (6), `frsqrt` (8). See the [cycle table](isa.md#cycle-table).
- A hardware loop pass costs no cycle: a 1,000-pass loop of one `fmac` takes 1,001 cycles.
- In one console cycle, the DMA ends first, then the CPU instruction, then the MPU instruction. So the MPU sees a CPU store (`MPU_PC`, `MPU_INn`, doorbell) and a DMA end in the same cycle.
- The CPU runs at the same speed whether the MPU runs or not. The cycles of a routine depend only on its code and data.

Order of magnitude: the [3D point transform](examples.md#3d-point-transform) takes 25 cycles a point, so about 12,000 points a frame for the MPU alone.

## Numbers

Every result is defined bit for bit: the same on every host and every run.

- **Format**: IEEE 754 binary32, round to nearest even, for every operation.
- **Fused multiply-add**: `fmac` and `fmsc` round once.
- **Flush to zero**: a subnormal input is read as a zero of the same sign, and a subnormal result is written as a zero of the same sign. A result is flushed when its value rounded to binary32 (with an unbounded exponent) is below 2^−126. A result that rounds up to 2^−126 is kept.
- **NaN and infinity** pass through and never stop the MPU. Every NaN result is the canonical NaN `0x7FC0_0000`.
- **Bit operations**: `fmov`, `fneg`, `fabs`, `fclr`, `fpack`, the moves, `mov` and `li` never flush, never change a NaN and never set a flag. `fneg` flips bit 31, `fabs` clears it. So an `f` register that holds packed fixed-point data is safe with them.
- **`fmin`, `fmax`**: −0 is less than +0. A NaN input gives the canonical NaN and sets NV.
- **Compares**: after `fcmp` with a NaN, U is set and the ordered branches (`jlt`, `jge`, `jle`, `jgt`) are not taken.
- **Conversions to fixed point** round to nearest even and clamp. A clamp or a NaN input sets NV; a NaN gives 0.

The sticky flags of `sr`, cleared at each start and copied into `MPU_STATUS` when the run ends:

| Flag | Bit | Set by |
|------|-----|--------|
| NV, invalid | 16 | 0 × ∞, ∞ − ∞, √ or 1 / √ of a negative number, any NaN input to a float operation, a conversion that clamps or gets a NaN |
| DZ, divide by zero | 17 | x / 0 with x ≠ 0, `frcp` and `frsqrt` of ±0 |
| OF, overflow | 18 | A finite result rounded to ∞ |

### Sin and cos

The ROM holds `T[k]` = sin(k × π / 2048) as binary32, for k = 0 to 1,024: a quarter wave in 1,024 steps, plus its end point.
The values are correctly rounded and fixed; the emulator never calls the host `sin`.

`fsin d, a` computes, each step rounded to binary32:

1. If a is NaN or ±∞: the canonical NaN, and NV is set.
2. t = a × (1 / 2π), with the constant rounded to binary32. u = t − ⌊t⌋, so 0 ≤ u < 1; if the rounding gives u = 1, u = 0.
3. p = u × 4,096 (exact), i = ⌊p⌋ (0 to 4,095), f = p − i.
4. Quadrant q = i >> 10, index j = i & 1,023.
5. q = 0: d = T[j+1] − T[j], v = fma(f, d, T[j]). q = 1: d = T[1,023 − j] − T[1,024 − j], v = fma(f, d, T[1,024 − j]). q = 2: −(the q = 0 result). q = 3: −(the q = 1 result).
6. The result is v.

`fcos a` is the same, with step 2 done in turns: t = a × (1 / 2π), then u = (t + 0.25) − ⌊t + 0.25⌋, the sum rounded.
Between two table points the result is a straight line: the error is about 1 × 10^−6, enough for transforms.
A game that needs more writes its own polynomial with `fmac`.

## See also

- [Instruction set](isa.md)
- [CPU interface](cpu-interface.md)
- [Examples](examples.md)
- [n32mpu](../../tools/n32mpu/README.md)
- [DMA](../dma.md)
- [Memory map](../memory-map.md)
- [Console](../README.md)
