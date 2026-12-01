# CSR registers

This page lists the control and status registers (CSRs) of the CPU, how a program reads and writes them, and which ones do something.

## Overview

A CSR has a number from 0 to 4095 (12 bits).
A program reads and writes the CSRs with the six CSR instructions: `csrrw`, `csrrs`, `csrrc`, `csrrwi`, `csrrsi`, `csrrci`.
n32asm also knows the short forms `csrr`, `csrw`, `csrs`, `csrc`, `csrwi`, `csrsi` and `csrci`.
It does not know the CSR names: write the number, for example `csrr t0, 0xC00`, or define it with `.equ`.

## Where the CSRs live

The CSRs are not in the memory map.
They are stored in the CPU, and only the six CSR instructions reach them.
No memory address reaches a CSR: a `lw` or a `sw` never changes one.
The host reads and writes CSRs through [`vc_getThreadCsr` and `vc_setCsr`](../libvc-api.md#memory-cpu-and-thread-inspection), which never raise a trap.

Each CSR is either **shared** or **per thread**:

- Shared CSRs (`mtvec`, `mie`, `mip`) have one value for the 8 threads.
  A thread that sets `mtvec` sets it for all of them.
- Per-thread CSRs (`mstatus`, `mepc`, `mcause`, `mtval`, `mscratch`) belong to the thread that runs the instruction.
  A trap writes them for the thread that trapped, and `mret` reads them for the thread that returns.
- Constant and computed CSRs never change, or their value comes from the CPU state (see the list).

The reset clears every CSR to 0, except `misa`, `mcounteren`, the identification CSRs (fixed values) and `mscratch` (the kernel stack top of the thread, see [Traps](traps.md#kernel-stacks)).

## Access rules

- In U, a CSR whose number has bits 9:8 not 0 is an illegal instruction (`mcause` 2), for a read or a write. This is every CSR of the list except `cycle`, `time`, `instret` and their high halves. This check comes first, before any effect.
- A CSR from `0xC00` to `0xFFF` (the two top bits are 1) is read-only.
- A CSR instruction that writes a read-only CSR raises an illegal instruction trap (`mcause` 2).
  Nothing is written, and `rd` is unchanged. See [Traps](traps.md).
- A CSR number that is not in the list below is an illegal instruction, for a read or a write.
  The trap happens before any effect, so `rd` is unchanged.
- `csrrw` and `csrrwi` always write.
  `csrrs`, `csrrc`, `csrrsi` and `csrrci` write only when `rs1` (or the 5-bit immediate) is not 0.
  So `csrr` (a `csrrs` with `rs1` = `zero`) can read a read-only CSR.
- `rd` receives the old value of the CSR.
- The 5-bit immediate of `csrrwi`, `csrrsi` and `csrrci` is in the `rs1` field.

## List of the CSRs

| Number | Name | Storage | Access | Notes |
|--------|------|---------|--------|-------|
| `0x300` | `mstatus` | Per thread | Read/write | Only bits 3 (MIE), 7 (MPIE), 12:11 (MPP) and 17 (MPRV) exist; the others read 0. MPP 1 or 2 is stored as 0 (U). Changed by a trap and `mret`, see [Traps](traps.md#trap-entry) |
| `0x301` | `misa` | Constant | Read-only in practice | Value `0x4090_1102`. Writes are ignored. See [misa](#misa) |
| `0x304` | `mie` | Shared | Read/write | Only bits 3, 7 and 11 exist; the others read 0. See [Interrupts](traps.md#interrupts) |
| `0x305` | `mtvec` | Shared | Read/write | Address of the trap handler, direct mode only: bits 1:0 read 0. 0 = no handler. See [Traps](traps.md#trap-entry) |
| `0x306` | `mcounteren` | Constant | Read/write | Always `0b111`: U may read `cycle`, `time`, `instret`. Writes are ignored |
| `0x30A` | `menvcfg` | Constant | Read/write | Always 0. Writes are ignored |
| `0x310` | `mstatush` | Constant | Read/write | Always 0. Writes are ignored |
| `0x31A` | `menvcfgh` | Constant | Read/write | Always 0. Writes are ignored |
| `0x340` | `mscratch` | Per thread | Read/write | Kernel stack top of the thread, written by the CPU at reset and `new.t`. See [Traps](traps.md#kernel-stacks) |
| `0x341` | `mepc` | Per thread | Read/write | Address of the instruction that trapped. Bits 1:0 read 0. `mret` resumes at `mepc` |
| `0x342` | `mcause` | Per thread | Read/write | Cause of the last trap |
| `0x343` | `mtval` | Per thread | Read/write | Value that goes with the cause (an address, or 0) |
| `0x344` | `mip` | Shared | Read/write | Bits 3, 7 and 11 are set by the interrupt sources only. A write is accepted and changes nothing |
| `0xC00` | `cycle` | Computed | Read-only | Global cycle counter, low 32 bits |
| `0xC01` | `time` | Computed | Read-only | Timebase, low 32 bits: `cycle` / 6 (3 MHz) |
| `0xC02` | `instret` | Computed | Read-only | Instructions completed by the current thread, low 32 bits |
| `0xC80` | `cycleh` | Computed | Read-only | Global cycle counter, high 32 bits |
| `0xC81` | `timeh` | Computed | Read-only | Timebase, high 32 bits: `cycle` / 6 (3 MHz) |
| `0xC82` | `instreth` | Computed | Read-only | Instructions completed by the current thread, high 32 bits |
| `0xF11` | `mvendorid` | Constant | Read-only | 0 (non-commercial implementation) |
| `0xF12` | `marchid` | Constant | Read-only | 0 |
| `0xF13` | `mimpid` | Constant | Read-only | 0 |
| `0xF14` | `mhartid` | Computed | Read-only | Id of the thread that runs the instruction (0 to 7). Same value as `id.t` |
| `0xF15` | `mconfigptr` | Constant | Read-only | 0: no configuration structure |

Any other number is an illegal instruction (see [Access rules](#access-rules)).
No device sets a `mip` bit in this version, so the CPU never takes an interrupt outside the tests.
The rules are in [Interrupts](traps.md#interrupts).

## misa

`misa` = `0x4090_1102`:

| Bits | Meaning |
|------|---------|
| 31:30 | 1: 32-bit |
| 1 (B) | Zba, Zbb and Zbs |
| 8 (I) | Base integer ISA |
| 12 (M) | Multiply and divide |
| 20 (U) | User mode |
| 23 (X) | Console extensions: the thread instructions (opcode `0x0B`) |

Zicond and `pack`/`packh` have no `misa` bit.

## Counters

The six counters are read-only and computed when they are read.

| Pair | Counter | Value |
|------|---------|-------|
| `cycle` / `cycleh` | Global | Every tick since the reset, idle ticks and trapped instructions included |
| `instret` / `instreth` | Per thread | Instructions completed by the thread that runs the read. A thread has its own value |
| `time` / `timeh` | Timebase | 3 MHz ticks since the reset: `cycle` / 6 (unsigned, floor). One frame is exactly 50,000 ticks. Never written, not even by the host |

Read a 64-bit value (`cycle` or `time`) with the usual sequence: read the high half, the low half, then the high half again, and start over if the high word changed.
The value read is the counter before the reading instruction is counted.
See [CPU](README.md#cycle-counters).

```asm
.equ CSR_CYCLE,   0xC00
.equ CSR_INSTRET, 0xC02

    csrr t0, CSR_CYCLE      # global cycle counter, low 32 bits
    csrr t1, CSR_INSTRET    # instructions completed by this thread
```

## See also

- [CPU](README.md)
- [Threads](threads.md)
- [Traps](traps.md)
- [Memory map](../memory-map.md)
- [Cartridge: console view](../cartridge/console-view.md)
