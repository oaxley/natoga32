# MPU instruction set

This page is the reference for the MPU instruction set: registers, the 64-bit encoding, the assembly syntax of `n32mpu` and the cycle cost of each instruction.
The emulator (`core/console/src/core/mpu/`) and the assembler (`tools/n32mpu`) both follow it.

The behaviour of the chip (clock, memories, numbers) is in [MPU](README.md), and the CPU registers, start and stop, errors and DMA in [CPU interface](cpu-interface.md).
This page only adds what an instruction does and how it is written.

## Overview

| Feature | Summary |
|---------|---------|
| Word | One instruction = one 64-bit word in P memory, little-endian |
| Formats | R (registers + two parallel moves) and L (registers + a 32-bit immediate, no parallel move) |
| Registers | 64 numbered registers (`f`, `i`, `r`, `n`, `m`, `in`, `out`), plus `sr`, `pc`, `lc`, `la` and the system stack |
| Parallel moves | At most one X move and one Y move, on a 1-cycle float, conversion or integer operation |
| Cycles | 1 for every instruction, except `fdiv` 6, `frcp` 4, `fsqrt` 6, `frsqrt` 8, `fsin` / `fcos` 2 |
| Illegal | Unknown opcode, a reserved field not 0, a wrong register class, a double write, a broken flow rule: error 3 |

## Registers

Every register an instruction names has a 6-bit number.

| Numbers | Registers | Width | Read by the MPU | Written by the MPU |
|---------|-----------|-------|-----------------|--------------------|
| 0 to 15 | `f0` to `f15` | 32 | yes | yes |
| 16 to 23 | `i0` to `i7` | 32 | yes | yes |
| 24 to 31 | `r0` to `r7` | 16 | yes | yes |
| 32 to 39 | `n0` to `n7` | 16 | yes | yes |
| 40 to 47 | `m0` to `m7` | 16 | yes | yes |
| 48 to 55 | `in0` to `in7` | 32 | yes | no: error 3 |
| 56 to 63 | `out0` to `out7` | 32 | no: error 3 | yes |

- A 16-bit register read as 32 bits is zero-extended. A 32-bit value written to a 16-bit register keeps its low 16 bits.
- `sr`, `pc`, `lc` and `la` have no number: no instruction reads or writes them by name.
- `sr` holds the flags: bit 0 N, bit 1 Z, bit 2 U, bit 16 NV, bit 17 DZ, bit 18 OF. Bits 16 to 18 are placed as in `MPU_STATUS`.

**Classes.** Each operand of an instruction has a class: `F` (`f0` to `f15`), `I` (`i0` to `i7`), `R` (`r0` to `r7`), `D` (a data register: `F` or `I`), or `A` (any of the 64).
A register outside the class of its operand is an illegal instruction.

## Encoding

Bit 63 is the most significant bit of the word. A P word is stored little-endian: the DMA writes byte 0 = bits 7 to 0.

### Format R

| Bits | 63 to 56 | 55 to 50 | 49 to 44 | 43 to 38 | 37 to 32 | 31 to 16 | 15 to 0 |
|------|----------|----------|----------|----------|----------|----------|---------|
| Field | opcode | `d` | `a` | `b` | 0 | X move | Y move |

- `d`, `a`, `b` are register numbers. For the conversions, `b` holds the number of fraction bits `n`.
- A field the instruction does not use must be 0.
- The move fields of an instruction that takes no parallel move must be 0.

### Format L

| Bits | 63 to 56 | 55 to 50 | 49 to 44 | 43 to 32 | 31 to 0 |
|------|----------|----------|----------|----------|---------|
| Field | opcode | `d` | `a` | `aux` | `imm` |

- `imm` is a 32-bit immediate: a value, a float's binary32 bits, a P address, an X or Y address, or a loop count.
- `aux` is a 12-bit P address: the end of a `do` loop.
- An L instruction takes no parallel move: its 32 bits of immediate leave no room for one.

### Move field

The X move field (bits 31 to 16) always reaches X memory, and the Y move field (bits 15 to 0) always reaches Y memory.

| Bits | 15 | 14 | 13 to 8 | 7 to 5 | 4 to 2 | 1 to 0 |
|------|----|----|---------|--------|--------|--------|
| Field | `v` | `s` | `reg` | `rk` | `mode` | 0 |

- `v` = 1: the move is present. With `v` = 0, the whole field must be 0.
- `s` = 0: load (memory to `reg`). `s` = 1: store (`reg` to memory).
- `reg` is a `D` register (0 to 23).
- `rk` is the address register `r0` to `r7`; it uses `nk` and `mk` of the same number.
- `mode`:

| `mode` | Syntax | Address used | Update of `rk` |
|--------|--------|--------------|----------------|
| 0 | `(rk)` | `rk` | none |
| 1 | `(rk)+` | `rk` | + 1 |
| 2 | `(rk)-` | `rk` | − 1 |
| 3 | `(rk)+nk` | `rk` | + `nk` |
| 4 | `(rk)-nk` | `rk` | − `nk` |
| 5 to 7 | | | illegal |

- When both move fields are present, the X move uses `r0` to `r3` and the Y move uses `r4` to `r7`. Anything else is illegal.
- A single move may use any of `r0` to `r7`.

### Addresses and modulo

- `rk`, `nk` and `mk` are 16-bit. A linear update (`mk` = 0) wraps modulo 2^16, so `nk` = `0xFFFF` steps by −1.
- An access to an address above 16,383 stops the run with error 5. An update alone never fails: `rk` may hold any value until it is used.
- **Modulo** (`mk` = M, 1 to 16,383): `base` = `rk` with its low ⌈log2 M⌉ bits cleared. The new value is `base + ((rk − base + step) mod M)`, the result of the mod taken in 0 to M − 1. For a step of at most M this is the 56001 wrap; a larger step stays defined by the same formula.

## Execution rules

- **Reads before writes.** Every register is read at the start of the instruction, every result is written at its end, moves included. So `fmac f0, f1, f2  x:(r0)+, f1  y:(r4)+, f2` multiplies the old `f1` and `f2`.
- **Double write.** Two writes to the same register in one instruction are illegal. The writes are: the destination `d` of the operation, the `reg` of each load move, and the `rk` of each move whose mode updates it. `fcmp`, `ftst` and `cmp` write `sr` only.
- **Store moves** store the value read at the start of the instruction.
- **pc.** After an instruction that does not jump, `pc` + 1. If that gives 4,096, the run stops with error 4 and `MPU_ERROR_PC` = 4,095.
- **Jump targets** above 4,095 stop the run with error 4 at the jump.

## Instructions

Cycle counts are in console cycles. "Moves" says whether the instruction takes parallel moves.

### Float ALU

Format R, 1 cycle, moves allowed. Every operand is `F`.

| Opcode | Syntax | Result |
|--------|--------|--------|
| `0x01` | `fadd d, a, b` | a + b |
| `0x02` | `fsub d, a, b` | a − b |
| `0x03` | `fmul d, a, b` | a × b |
| `0x04` | `fmac d, a, b` | d + a × b, one rounding |
| `0x05` | `fmsc d, a, b` | d − a × b, one rounding |
| `0x06` | `fneg d, a` | a with bit 31 flipped (bit operation) |
| `0x07` | `fabs d, a` | a with bit 31 cleared (bit operation) |
| `0x08` | `fmov d, a` | a (bit operation) |
| `0x09` | `fclr d` | +0 (bit operation) |
| `0x0A` | `fmin d, a, b` | the smaller; −0 < +0; NaN in: canonical NaN, NV |
| `0x0B` | `fmax d, a, b` | the larger; −0 < +0; NaN in: canonical NaN, NV |
| `0x0C` | `ffloor d, a` | ⌊a⌋ |
| `0x0D` | `ffrac d, a` | a − ⌊a⌋ |
| `0x0E` | `fcmp a, b` | flags: N = a < b, Z = a = b, U = unordered |
| `0x0F` | `ftst a` | flags of `fcmp a, +0` |

For `fcmp` and `ftst`, `d` is 0, and `ftst` also has `b` = 0. The number rules (flush to zero, canonical NaN, sticky flags) are in [MPU: numbers](README.md#numbers).

### Conversions

Format R, 1 cycle, moves allowed. `d` and `a` are `F`. For the `fcvt` forms, `n` is in the `b` field.

| Opcode | Syntax | `n` | Result |
|--------|--------|-----|--------|
| `0x10` | `fcvt.x32 d, a, n` | 0 to 31 | round(a × 2^n) to 32-bit signed, clamped; clamp or NaN sets NV, NaN gives 0 |
| `0x11` | `fcvt.x16 d, a, n` | 0 to 15 | round(a × 2^n) to 16-bit signed, clamped, sign-extended |
| `0x12` | `fpack d, a, b` | | (a & `0xFFFF`) \| (b << 16); `b` is `F` |
| `0x13` | `fcvt.f32 d, a, n` | 0 to 31 | a as 32-bit signed with n fraction bits, to float, rounded |
| `0x14` | `fcvt.f16 d, a, n` | 0 to 15 | low 16 bits of a, signed, n fraction bits, to float |
| `0x15` | `fcvt.f16h d, a, n` | 0 to 15 | high 16 bits of a, signed, n fraction bits, to float |

An `n` out of its range is illegal.

### Special functions

Format R, no moves. Every operand is `F`.

| Opcode | Syntax | Cycles | Result |
|--------|--------|--------|--------|
| `0x18` | `fdiv d, a, b` | 6 | a / b |
| `0x19` | `frcp d, a` | 4 | 1 / a |
| `0x1A` | `fsqrt d, a` | 6 | √a |
| `0x1B` | `frsqrt d, a` | 8 | round(1 / round(√a)) |
| `0x1C` | `fsin d, a` | 2 | sine of a, from the table |
| `0x1D` | `fcos d, a` | 2 | cosine of a, from the table |

The result is written at the end of the last cycle. The table method is in [MPU: sin and cos](README.md#sin-and-cos).

### Integer unit

Register forms: format R, 1 cycle, moves allowed. Immediate forms: format L, 1 cycle, no moves.

| Register | Immediate | Syntax | Result |
|----------|-----------|--------|--------|
| `0x20` | `0x30` | `add d, a, b` | a + b |
| `0x21` | `0x31` | `sub d, a, b` | a − b |
| `0x22` | `0x32` | `and d, a, b` | a & b |
| `0x23` | `0x33` | `or d, a, b` | a \| b |
| `0x24` | `0x34` | `xor d, a, b` | a ^ b |
| `0x25` | `0x35` | `sll d, a, b` | a << (b & 31) |
| `0x26` | `0x36` | `srl d, a, b` | a >> (b & 31), zero fill |
| `0x27` | `0x37` | `sra d, a, b` | a >> (b & 31), sign fill |
| `0x28` | `0x38` | `mul d, a, b` | low 32 bits of a × b |
| `0x29` | `0x39` | `cmp a, b` | flags: N = a < b (signed), Z = a = b, U cleared |

- `d` and `a` are `I`. In the register form `b` is `I`; in the immediate form `b` is `imm` and the `b` field is gone.
- The assembler picks the form: `add i0, i0, i1` is `0x20`, `add i0, i0, 1` is `0x30`.

| Opcode | Format | Syntax | Moves | Result |
|--------|--------|--------|-------|--------|
| `0x2A` | R | `mov d, a` | allowed | raw bits of a into d; both `A` |
| `0x3A` | L | `li d, imm` | no | imm into d; `d` is `A` |

A float immediate (`li f0, 1.5`) is its binary32 bits.

### Moves

| Opcode | Format | Syntax | Cycles | Effect |
|--------|--------|--------|--------|--------|
| `0x40` | R | `move <X move> <Y move>` | 1 | the move fields alone, at least one present; `d`, `a`, `b` are 0 |
| `0x41` | L | `move x:addr, d` | 1 | load X[addr] |
| `0x42` | L | `move d, x:addr` | 1 | store X[addr] |
| `0x43` | L | `move y:addr, d` | 1 | load Y[addr] |
| `0x44` | L | `move d, y:addr` | 1 | store Y[addr] |

For `0x41` to `0x44`, `d` is `D`, `addr` is in `imm`, and an `addr` above 16,383 is error 5.

### Flow and control

Format L, no moves, 1 cycle.

| Opcode | Syntax | Fields | Effect |
|--------|--------|--------|--------|
| `0x50` | `nop` | | nothing |
| `0x51` | `halt` | | ends the run with code 0 |
| `0x52` | `signal` | | sets the signal flag, raises `HW_MPU`, goes on |
| `0x53` | `wait` | | waits for the doorbell |
| `0x54` | `jmp addr` | `imm` = addr | jump |
| `0x55` | `jmp rk` | `a` = `R` | jump to the value of rk |
| `0x56` | `jcc addr` | `d` = condition, `imm` = addr | jump if the condition holds |
| `0x57` | `jsr addr` | `imm` = addr | push `pc` + 1, jump |
| `0x58` | `rts` | | pop the return address, jump to it |
| `0x59` | `do count, end` | `imm` = count, `aux` = end | hardware loop, count from `imm` |
| `0x5A` | `do ik, end` | `a` = `I`, `aux` = end | hardware loop, count from ik |
| `0x5B` | `enddo` | | leave the current loop |
| `0x5C` | `rep count` | `imm` = count | repeat the next instruction |
| `0x5D` | `rep ik` | `a` = `I` | repeat the next instruction, count from ik |

**Conditions** of `jcc` (`d` field):

| `d` | Syntax | Taken when |
|-----|--------|------------|
| 0 | `jeq` | Z |
| 1 | `jne` | not Z (also when unordered) |
| 2 | `jlt` | N and not U |
| 3 | `jge` | not N and not U |
| 4 | `jle` | (N or Z) and not U |
| 5 | `jgt` | not N, not Z, not U |
| 6 | `jun` | U |
| 7 | `jor` | not U |
| 8 to 63 | | illegal |

**System stack.** 16 entries. Each entry is a call (pushed by `jsr`) or a loop (pushed by `do`).

- A 17th push stops the run with error 6. A pop from the empty stack stops it with error 7.
- `rts` with a loop entry on top, or `enddo` with a call entry on top, is illegal.

**`do`.** `end` is the address of the first instruction after the body; the body is `pc` + 1 to `end` − 1.

- `end` ≤ `pc` + 1 (an empty body) is illegal.
- The count is a 32-bit unsigned value. Count 0: `pc` = `end`, nothing is pushed.
- Count 1 or more: the outer `la` and `lc` and the body start are pushed as one loop entry, then `la` = `end`, `lc` = count.
- When the instruction at `la` − 1 ends without jumping, `lc` − 1. If `lc` is still above 0, `pc` = body start, in the same cycle: a pass costs 0 cycles. Else the entry is popped (`la`, `lc` restored) and `pc` = `la`.
- `enddo` pops the loop entry and restores `la` and `lc`; `pc` + 1. To leave a loop early, run `enddo` then a jump.
- A jump out of a body without `enddo` leaves the loop entry on the stack.

**`rep`.** The next instruction runs count times, then `pc` moves past it. Count 0 skips it.

- `rep` saves `lc` in a hidden register, counts the passes in `lc`, and restores `lc` after the last pass. A stop between two passes leaves `lc` = passes left.
- Cost: 1 cycle, plus the cycles of each pass.

**Flow rules.** The following are illegal and stop the run with error 3 when the instruction runs:

- after `rep`: any instruction from `0x51` to `0x5D` (only `nop` and non-flow instructions repeat);
- as the last instruction of a `do` body: `jmp`, `jcc`, `jsr`, `rts`, `do`, `rep`, `enddo`.

## Cycle table

| Instructions | Cycles |
|--------------|--------|
| Float ALU, conversions, integer unit, `mov`, `li`, moves | 1 |
| `nop`, `halt`, `signal`, jumps, `jsr`, `rts`, `enddo` | 1 |
| `do` (set up, any count) | 1; each pass 0 |
| `rep` | 1 + the cycles of each pass |
| `wait` | 1 when the doorbell is rung; else 1 per cycle until it is |
| `fsin`, `fcos` | 2 |
| `frcp` | 4 |
| `fdiv`, `fsqrt` | 6 |
| `frsqrt` | 8 |

## Assembly syntax

`n32mpu` shares the front end of `n32asm` (`n32asmlib`): comments, numbers, expressions, macros, `.include`, `.define`, `.equ`, `.if`, `.dup` and `.for` behave as in `n32asm`.

- Comments start with `;` or `#`. `##` pastes tokens in macros. So immediates have **no `#` prefix**.
- Mnemonics and register names are case-insensitive. Register names, `x` and `y` cannot be used as symbol names.
- Operands are separated by commas. An instruction with parallel moves writes them after its operands, separated by spaces: each move is `source, destination`.
- An immediate or an address is an expression (`do N * 2, end`, `jmp loop`).
- A float literal (`1.5`, `-0.25`, `3e-4`) is accepted by `li` to an `f` register and by `.float`. It is a single literal, not an expression.

```asm
        fmac  f0, f1, f2    x:(r0)+, f1    y:(r4)+, f2
        fmsc  f4, f5, f6    f4, y:(r5)+n5
        move  x:(r1)-, i2   i3, y:(r6)
        move  x:table+4, f0
        li    f3, 0.5
        fcvt.x16 f3, f3, 8
        jlt   too_small
        do    i0, loop_end
```

### Sections and directives

| Directive | Effect |
|-----------|--------|
| `.p` | assemble into P memory (instructions only); the default |
| `.x` / `.y` | assemble into X or Y memory (data only) |
| `.org addr` | set the word address in the current section |
| `.word v, ...` | 32-bit words (X and Y) |
| `.float v, ...` | binary32 words from float literals (X and Y) |
| `.space n` | n words of zeros (X and Y) |
| `.global name, ...` | write the labels to the `-inc` file |

Each section starts at word address 0.
A label takes the word address of the next instruction (P) or word (X, Y).
Labels of P, X and Y share one namespace.

## Encoding examples

These words are also the first entries of the encoding vectors that the Go and C++ tests share (`tests/data/mpu_encoding_vectors.txt`).

| Instruction | Word |
|-------------|------|
| `nop` | `0x5000_0000_0000_0000` |
| `halt` | `0x5100_0000_0000_0000` |
| `signal` | `0x5200_0000_0000_0000` |
| `wait` | `0x5300_0000_0000_0000` |
| `fadd f0, f1, f2` | `0x0100_1080_0000_0000` |
| `fmac f0, f1, f2  x:(r0)+, f1  y:(r4)+, f2` | `0x0400_1080_8104_8284` |
| `fmsc f4, f5, f6  f4, y:(r5)+n5` | `0x0510_5180_0000_C4AC` |
| `fcvt.x16 f3, f3, 8` | `0x110C_3200_0000_0000` |
| `add i0, i0, i1` | `0x2041_0440_0000_0000` |
| `add i0, i0, 1` | `0x3041_0000_0000_0001` |
| `mov out0, f0` | `0x2AE0_0000_0000_0000` |
| `li f0, 1.0` | `0x3A00_0000_3F80_0000` |
| `li f0, -0.5` | `0x3A00_0000_BF00_0000` |
| `li r0, -1` | `0x3A60_0000_FFFF_FFFF` |
| `move f5, x:(r1)-n1` | `0x4000_0000_C530_0000` |
| `move x:100, i2` | `0x4148_0000_0000_0064` |
| `jmp r2` | `0x5501_A000_0000_0000` |
| `jlt 0x20` | `0x5608_0000_0000_0020` |
| `jsr 0x100` | `0x5700_0000_0000_0100` |
| `rts` | `0x5800_0000_0000_0000` |
| `do 100, end` (`end` = 13) | `0x5900_000D_0000_0064` |
| `do i3, end` (`end` = 13) | `0x5A01_300D_0000_0000` |
| `rep 8` | `0x5C00_0000_0000_0008` |

The all-zero word has opcode `0x00`: it is illegal, so a start into cleared P memory stops at once with error 3.

## See also

- [MPU](README.md)
- [CPU interface](cpu-interface.md)
- [Examples](examples.md)
- [n32mpu](../../tools/n32mpu/README.md)
