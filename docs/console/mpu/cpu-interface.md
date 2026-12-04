# MPU: CPU interface

This page describes how the CPU drives the MPU: its registers, start, halt, stop, signal and wait, the error codes, the event `HW_MPU`, DMA channel 2 and reset.

## Registers

Page 0 of I/O slot 3, at `0x0800_6000`. Page 1 is empty: every access faults.
Registers are 32-bit words, `lw` and `sw` only. U and M both reach page 0.

| Offset | Register | Access | Reset | Content |
|--------|----------|--------|-------|---------|
| `0x000` | `MPU_ID` | load | `0x0004_0100` | Device code 4, version 1.0 |
| `0x004` | `MPU_CTRL` | load, store | 0 | Store: bit 0 start, bit 1 stop, bit 2 clear the signal, bit 3 ring the doorbell. Bits 4 to 31 reserved, 0. Reads 0 |
| `0x008` | `MPU_STATUS` | load | 0 | See below |
| `0x00C` | `MPU_PC` | load, store | 0 | Start address, 0 to 4,095. Reads the value written, not the live `pc` |
| `0x010` | `MPU_ERROR_PC` | load | 0 | Address of the instruction that stopped the run with an error |
| `0x014` | `MPU_CYCLES` | load | 0 | Cycles of the current run since its start, or of the last run |
| `0x020` to `0x03C` | `MPU_IN0` to `MPU_IN7` | load, store | 0 | Mailbox to the MPU: `in0` to `in7` |
| `0x040` to `0x05C` | `MPU_OUT0` to `MPU_OUT7` | load | 0 | Mailbox from the MPU: `out0` to `out7` |
| `0x018`, `0x01C`, `0x060` to `0xFFF` | reserved | | | Access fault |

`MPU_STATUS`:

| Bits | Name | Content |
|------|------|---------|
| 0 | `MPU_STATUS_RUNNING` | A run is in progress |
| 1 | `MPU_STATUS_WAITING` | The MPU is in `wait`, the doorbell is not rung |
| 2 | `MPU_STATUS_SIGNAL` | A `signal` is pending |
| 3 | `MPU_STATUS_DOORBELL` | The doorbell is rung and not yet taken by a `wait` |
| 8 to 15 | error code | Code of the last run, or of a refused start, see [Errors](#errors) |
| 16, 17, 18 | `MPU_STATUS_NV`, `_DZ`, `_OF` | Sticky float flags of the last run |

- A store to `MPU_ID`, `MPU_STATUS`, `MPU_ERROR_PC`, `MPU_CYCLES` or `MPU_OUTn` raises a store access fault (cause 7). Any other size, a reserved offset or page 1 raise an access fault.
- `MPU_PC` and `MPU_INn` can be written while the MPU runs: that is how a resident routine gets its commands. The MPU instruction of the same cycle sees the new value.
- One `MPU_CTRL` store with several bits acts in this order: clear the signal, stop, start, ring the doorbell.
- The MPU is one device shared by every thread. Threads are cooperative, so testing `running` and starting need no lock. Which thread owns the MPU is a rule of the game.

## Start

A `sw` to `MPU_CTRL` with bit 0 set starts the MPU. The start is checked in this order; on the first failure it is refused:
nothing runs, the error code is set, `HW_MPU` is raised, and the store itself does not trap.

| # | Check | Code |
|---|-------|------|
| 1 | The MPU is not running. The run in progress goes on | 1 |
| 2 | The reserved bits of `MPU_CTRL` are 0 | 2 |
| 3 | `MPU_PC` ≤ 4,095 | 4 |

On success:

- running = 1; the error code, the signal, the doorbell, `MPU_ERROR_PC`, `MPU_CYCLES`, the flags of `sr` are 0;
- the system stack is empty, `lc` and `la` are 0, and `pc` = `MPU_PC`;
- the first instruction runs at the next cycle.

The registers `f`, `i`, `r`, `n`, `m` and `out` keep their values from the last run: a routine sets what it uses.

## Halt

`halt` ends the run with code 0: running = 0, the sticky flags are copied into `MPU_STATUS`, and `HW_MPU` is raised at the end of that cycle.

## Stop

A `sw` to `MPU_CTRL` with bit 1 set stops a run. It ends before the MPU instruction of that cycle, with code 8, and raises `HW_MPU`.
If the MPU is not running, nothing happens.

| The MPU was | `MPU_ERROR_PC` | Also |
|-------------|----------------|------|
| between two instructions | the instruction that would have run next | |
| in a multi-cycle instruction (`fdiv`, ...) | that instruction | its result is not written |
| in a `rep` | the repeated instruction | the passes done are kept, `lc` = the passes left |
| in `wait` | the `wait` | waiting = 0 |

A stopped run cannot go on: the next start begins at `MPU_PC` with an empty system stack.

## Signal and wait

**`signal`** sets the signal flag and raises `HW_MPU`. The MPU goes on.
The CPU clears the flag with `MPU_CTRL` bit 2.

**`wait`** checks the doorbell:

- rung: it clears it and goes on, in 1 cycle;
- not rung: the MPU waits (waiting = 1) and takes no instruction until a store of `MPU_CTRL` bit 3 rings it. At the next cycle the `wait` clears it and the MPU goes on.

`MPU_CYCLES` keeps counting while the MPU waits.
A doorbell rung before the `wait` is kept, so the CPU and the MPU can meet in either order.

## HW_MPU

`HW_MPU` = `0x8000_0030`. It is raised:

- at a `halt`;
- at an error;
- at a stop;
- at a refused start;
- at a `signal`.

A thread that sleeps on `HW_MPU` with `sleep.t` does not sleep when the MPU is not running or a signal is pending: `sleep.t` acts as `yield.t`.
So a thread never loses the wake-up, even if the routine ended before it went to sleep.

A wake-up on `HW_MPU` does not always mean that your routine ended: `wake.t` or the host can use the same waitkey.
Wait in a loop on the status, as for the [DMA](../dma.md#waiting-for-a-copy).

```asm
.include "n32hw.inc"
.include "routines.inc"            # written by n32mpu -inc

    li    s1, IO_BASE + IO_SLOT_MPU * IO_SLOT_SIZE
    sw    a1, MPU_IN0(s1)           # parameters
    li    t0, transform             # P label: its word address
    sw    t0, MPU_PC(s1)
    li    t0, MPU_CTRL_START
    sw    t0, MPU_CTRL(s1)
wait_mpu:
    lw    t0, MPU_STATUS(s1)
    andi  t1, t0, MPU_STATUS_RUNNING
    beqz  t1, done
    li    a0, HW_MPU
    sleep.t a0, zero                # acts as yield.t if the routine already ended
    j     wait_mpu
done:
    srli  t0, t0, MPU_STATUS_ERROR_SHIFT
    andi  t0, t0, 0xFF              # error code, 0 = halt
    lw    a0, MPU_OUT0(s1)          # result
```

## Errors

An error ends the run: running = 0, the error code is set, `MPU_ERROR_PC` = the address of the faulting instruction, and `HW_MPU` is raised.
The CPU is never trapped.

| Code | Name | Meaning |
|------|------|---------|
| 0 | `MPU_ERR_OK` | Success: `halt` |
| 1 | `MPU_ERR_BUSY` | Start while running: refused, the run in progress goes on |
| 2 | `MPU_ERR_CTRL` | A reserved `MPU_CTRL` bit is set: start refused |
| 3 | `MPU_ERR_ILLEGAL` | Illegal instruction: unknown encoding, double write, broken rule (see [Instruction set](isa.md)) |
| 4 | `MPU_ERR_PC` | Bad PC: start address above 4,095, `pc` past 4,095, or a jump past 4,095 |
| 5 | `MPU_ERR_ADDRESS` | X or Y address above 16,383 |
| 6 | `MPU_ERR_OVERFLOW` | System stack overflow: a 17th entry |
| 7 | `MPU_ERR_UNDERFLOW` | System stack underflow: `rts` or `enddo` with nothing to pop |
| 8 | `MPU_ERR_STOPPED` | Stopped by the CPU |

A refused start (codes 1, 2, 4) sets only the error code: `MPU_ERROR_PC`, `MPU_CYCLES` and the flags keep their values.
With code 1, the status shows code 1 until the running routine ends and writes its own code.

## DMA channel 2

[DMA](../dma.md) channel 2 (`DMA_CH_MPU`) copies between memory and the MPU memories.
The MPU side is an offset in the device space below, in `DMA_SRC_OFFSET`, in both directions.

| Memory | Device offsets | As a destination | As a source |
|--------|----------------|------------------|-------------|
| P | `0x0_0000` to `0x0_7FFF` | yes | no |
| X | `0x1_0000` to `0x1_FFFF` | yes | yes |
| Y | `0x2_0000` to `0x2_FFFF` | yes | yes |

| `DMA_CTL` bit 1 | Direction | `DMA_SRC` | `DMA_SRC_OFFSET` | `DMA_DST` |
|-----------------|-----------|-----------|------------------|-----------|
| 1 | memory to MPU | memory address | MPU offset | 0, else code 7 |
| 0 | MPU to memory | 0, else code 7 | MPU offset | memory address |

- `[DMA_SRC_OFFSET, DMA_SRC_OFFSET + DMA_LEN)` must lie inside one memory, else the start fails with code 9. P is never a source: a copy out of P fails with code 9.
- Any alignment and any length. The bytes are little-endian in the words; a P word is 8 bytes.
- A copy is allowed while the MPU runs. Memory to MPU: the bytes are written at the end cycle, before the MPU instruction of that cycle. MPU to memory: the source is read at the start cycle, after the MPU instruction of the cycle before.
- So the MPU can work on one half of X while the DMA fills the other half.
- The `n32mpu -inc` file gives the offset of each X and Y label as `NAME_DMA`.

## Rights

- A game drives the MPU from U through page 0. M reaches it too.
- The MPU reaches only its own memories, so it cannot get round the memory protection. Data enters and leaves it through the DMA, with the rights of the thread that starts the copy, and through the mailbox.

## Reset

A console reset stops the MPU and drops a run in progress, without an event.
Every register is 0 except `MPU_ID`. P, X and Y are cleared, the system stack is empty, and the doorbell and the signal are cleared.
An all-zero P word is illegal, so a start into cleared P stops at once with code 3.
The sin table is ROM and does not change.

## See also

- [MPU](README.md)
- [Instruction set](isa.md)
- [Examples](examples.md)
- [DMA](../dma.md)
- [Instructions: sleep.t](../cpu/instructions.md#sleept)
- [Memory map](../memory-map.md)
