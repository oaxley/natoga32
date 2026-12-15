# DMA

This page describes the DMA: its channels, registers, checks, timing and end event.

## Overview

The DMA is the only block-copy engine of the console. It copies cartridge assets into RAM or VRAM, memory to and from the memory card and the MPU, and memory to memory.
It runs **alongside the CPU**: the thread that starts a copy goes on, or sleeps until the end event, and the other threads keep running.

| Feature | Summary |
|---------|---------|
| Channels | 4, independent, each tied to one kind of source |
| Rate | 4 bytes per cycle per channel, plus 4 cycles of setup |
| Start | A store to the control register, immediate only |
| Result | The source is read at the start, the destination is written at once at the end cycle |
| Rights | Those of the mode that started the copy, checked on the whole range before the start |
| Errors | Never a trap: an error code in the status register and the end event at once |
| End | The hardware event `HW_DMA0` to `HW_DMA3` |

The DMA never stops or slows the CPU, never writes device registers and never reads the cartridge by file offset.

The constants of this page (register offsets, bits, error codes) are in `sdk/n32hw.json`, see [n32hwgen](../tools/n32hwgen.md).

## Channels

| Channel | Name | Source | Destination |
|---------|------|--------|-------------|
| 0 | `DMA_CH_CART` | Cartridge asset: id and offset in the asset | Memory |
| 1 | `DMA_CH_CARD` | Memory, or the page buffer of the memory card | The page buffer, or memory |
| 2 | `DMA_CH_MPU` | Memory, or MPU memory | MPU memory, or memory |
| 3 | `DMA_CH_MEM` | Memory | Memory |

Channel 1 copies between memory and the 4 KiB page buffer of the memory card, in either direction, see [Channel 1: the memory card](#channel-1-the-memory-card). It is M only: a thread in U gets code 10.
Channel 2 copies between memory and the MPU memories P, X and Y, in either direction, see [Channel 2: the MPU](#channel-2-the-mpu).

**Memory** is the RAM zones of the [memory map](memory-map.md): the game sections, the heap, the stacks, Video RAM, Audio RAM, and in M the ROM RAM and Card RAM.
The rights of the zone apply:

- in U, `.text` and `.rodata` are sources only, and the only stack is the stack of the thread that starts the copy;
- the ROM is never a destination, and a source in M only;
- the cartridge zones (CH, CW), the I/O region, the stack guards and the unmapped gaps are never a source or a destination, in any mode.

## Registers

Page 0 of slot 1, at `0x0800_2000`. Page 1 is empty. Registers are 32-bit words, `lw` and `sw` only.

| Offset | Register | Access | Content |
|--------|----------|--------|---------|
| `0x000` | `DMA_ID` | load | `0x0002_0100` |
| `0x020 + n × 0x20` | channel `n` group | | See below |

Channel group, offsets from `0x020 + n × 0x20`:

| Offset | Register | Access | Content |
|--------|----------|--------|---------|
| `+0x00` | `DMA_SRC` | load, store | Channel 0: asset id. Channels 1 and 2: memory address (memory to device), else 0. Channel 3: source address |
| `+0x04` | `DMA_SRC_OFFSET` | load, store | Channel 0: offset in the asset. Channels 1 and 2: offset in the device memory. Channel 3: must be 0 |
| `+0x08` | `DMA_DST` | load, store | Destination address |
| `+0x0C` | `DMA_LEN` | load, store | Length in bytes, 1 to 2^32 − 1 |
| `+0x10` | `DMA_CTL` | load, store | Bit 0: start (write 1, reads 0). Bit 1: direction, channels 1 and 2 only (1 = memory to device). Bits 2-31 reserved, 0 |
| `+0x14` | `DMA_STATUS` | load | Bit 0: busy. Bits 8-15: error code of the last start |
| `+0x18`, `+0x1C` | reserved | | Access fault |

- A store to `DMA_ID` or `DMA_STATUS` raises a store access fault. Any other size, a reserved offset or page 1 raise an access fault.
- `SRC`, `SRC_OFFSET`, `DST` and `LEN` keep their value after a copy, so the same copy can start again. They can be written while the channel is busy: the copy uses the values taken at its start.
- A store to `DMA_CTL` with bit 0 = 0 starts nothing and checks nothing. There is no "stop".

## Start

A `sw` of a value with bit 0 set to `DMA_CTL` starts the channel. In the same store, the channel:

1. records the mode used for the rights: the thread's mode, or MPP when the thread is in M with `MPRV` = 1;
2. takes a copy of its registers;
3. runs the checks below. On the first failure, nothing is copied and the status holds the error code. The store itself does not trap. Busy stays 0 and `HW_DMAn` is raised at once, except for code 1: the copy already running goes on, the status reads busy 1 with code 1 until it ends, and no event is raised (the event comes at the end of the running copy);
4. on success: busy = 1, error code = 0, the whole source is read now, and the end cycle is set.

## Checks and error codes

In this order, the first failure wins:

| # | Check | Code |
|---|-------|------|
| 1 | The channel is not busy. A refused start leaves the running copy alone and raises no event | 1 |
| 1b | Channel 1: the thread is in M | 10 |
| 2 | Reserved `CTL` bits 0, direction 0 on channels 0 and 3, `SRC_OFFSET` 0 on channel 3, the unused memory register 0 on channels 1 and 2 | 7 |
| 3 | Channels 1 and 2: the device is present | 8 |
| 4 | `LEN` is not 0 | 2 |
| 5 | Channel 0: the cartridge is valid and the asset id is in the index | 5 |
| 6 | Channel 0: `SRC_OFFSET + LEN` is not past the end of the asset | 6 |
| 7 | Every byte of the source range is memory the mode may read | 3 |
| 8 | Every byte of the destination range is memory the mode may write | 4 |
| 9 | Channels 1 and 2: the device range is allowed, see below | 9 |

| Code | Name | Meaning |
|------|------|---------|
| 8 | `DMA_ERR_NO_DEVICE` | The device of channel 1 or 2 is missing. The console always has both, so a program never sees it |
| 9 | `DMA_ERR_DEVICE_RANGE` | Channel 1: `SRC_OFFSET + LEN` is past 4,096, the end of the page buffer. Channel 2: the MPU range is not inside one MPU memory, or is P as a source |
| 10 | `DMA_ERR_MODE` | Channel 1 started by a thread in U |

Check 1b looks at the mode of the thread, not at the effective mode: a thread in M with `MPRV` = 1 and `MPP` = U may start channel 1, and its memory side is then checked with the rights of U.

A range never wraps past `0xFFFF_FFFF`. It may run from one allowed zone into the next one, but one refused byte refuses the whole copy.
The checks are done once, at the start: a copy that started can never reach a refused zone.

## Channel 1: the memory card

Channel 1 copies between memory and the 4 KiB page buffer of the [memory card device](memory-card/device.md#page-buffer-and-dma-channel-1). `DMA_CTL` bit 1 gives the direction.

| Bit 1 | Direction | `DMA_SRC` | `DMA_SRC_OFFSET` | `DMA_DST` |
|-------|-----------|-----------|------------------|-----------|
| 1 | memory to page buffer | memory address | buffer offset | 0 |
| 0 | page buffer to memory | 0 | buffer offset | memory address |

- **M only**: a start by a thread in U fails with code 10 (check 1b).
- The buffer range `[DMA_SRC_OFFSET, DMA_SRC_OFFSET + DMA_LEN)` must end at or before 4,096, else code 9.
- The unused register must be 0, else code 7.
- The memory side follows the usual rights of the recorded mode (checks 7 and 8). In M, the ROM RAM and Card RAM are memory too.
- A missing card does not refuse a copy: the buffer is there with or without a card.
- The timing is the same as for the other channels: a 4 KiB block takes 1,028 cycles. From the buffer: the buffer is read at the start cycle. To the buffer: the bytes are written at the end cycle, before a memory card command that ends on the same cycle.

## Channel 2: the MPU

Channel 2 copies between memory and the [MPU](mpu/README.md) memories. `DMA_CTL` bit 1 gives the direction.

| Bit 1 | Direction | `DMA_SRC` | `DMA_SRC_OFFSET` | `DMA_DST` |
|-------|-----------|-----------|------------------|-----------|
| 1 | memory to MPU | memory address | MPU offset | 0 |
| 0 | MPU to memory | 0 | MPU offset | memory address |

The unused register must be 0, else the start fails with code 7.

| MPU memory | Offsets | Destination | Source |
|------------|---------|-------------|--------|
| P (program) | `0x0_0000` to `0x0_7FFF` | yes | no |
| X (data) | `0x1_0000` to `0x1_FFFF` | yes | yes |
| Y (data) | `0x2_0000` to `0x2_FFFF` | yes | yes |

- The MPU range `[DMA_SRC_OFFSET, DMA_SRC_OFFSET + DMA_LEN)` must lie inside one memory, else code 9.
- Any alignment and length. The bytes are little-endian in the words.
- The memory side follows the usual rights (checks 7 and 8). The timing is the same as for the other channels.
- A copy is allowed while the MPU runs. To the MPU: the bytes are written at the end cycle, before the MPU instruction of that cycle. From the MPU: the source is read at the start cycle.

See [MPU: CPU interface](mpu/cpu-interface.md#dma-channel-2).

## Timing

| Item | Value |
|------|-------|
| Rate | 4 bytes per cycle, per channel |
| Setup | 4 cycles |
| Duration | `4 + ceil(LEN / 4)` cycles, any alignment |
| End cycle | Cycle counter after the starting `sw`, plus the duration |

| Copy | Cycles | Part of a frame |
|------|--------|-----------------|
| 64 KiB | 16,388 | 5.5 % |
| 1 MiB | 262,148 | 0.87 |
| 6 MiB | 1,572,868 | 5.2 frames |

The 4 channels run together at full rate and never slow the CPU: a program takes the same number of cycles with or without copies running.
When every thread sleeps, the console skips the idle time but stops at each end cycle.

## End

At the end cycle, before the instruction of that cycle:

1. the whole destination is written at once with the bytes read at the start;
2. busy = 0, error code = 0;
3. `HW_DMAn` is raised: the threads sleeping on it wake, and an Idle CPU resumes.

- Until the end, the destination keeps its old content. Do not read it before the end event.
- A store to the source after the start does not change the copy. Overlapping ranges give the `memmove` result.
- Two channels that end at the same cycle are written in channel order 0, 1, 2, 3.
- A reset drops a copy in progress: its destination is not written.

## Waiting for a copy

Threads are cooperative: no other thread runs between a `lw` of the status and the start, so no lock is needed.
A wake-up on `HW_DMAn` does not always mean that your copy ended: `wake.t` or `vc_triggerEvent` can use the same waitkey.
So wait in a loop on the busy bit, as below, and read the error code once busy is 0.
A start refused with code 1 is only visible right after its store: read the status before the running copy ends.

```asm
.include "n32hw.inc"

.equ DMA0_SRC,        DMA_CH_BASE + DMA_SRC
.equ DMA0_SRC_OFFSET, DMA_CH_BASE + DMA_SRC_OFFSET
.equ DMA0_DST,        DMA_CH_BASE + DMA_DST
.equ DMA0_LEN,        DMA_CH_BASE + DMA_LEN
.equ DMA0_CTL,        DMA_CH_BASE + DMA_CTL
.equ DMA0_STATUS,     DMA_CH_BASE + DMA_STATUS

    li    s0, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE
    # wait for channel 0 to be free
wait_free:
    lw    t0, DMA0_STATUS(s0)
    andi  t0, t0, DMA_STATUS_BUSY
    beqz  t0, start
    li    a0, HW_DMA0
    sleep.t a0, zero
    j     wait_free
    # copy a4 bytes of asset a1, from offset a2, to address a3
start:
    sw    a1, DMA0_SRC(s0)
    sw    a2, DMA0_SRC_OFFSET(s0)
    sw    a3, DMA0_DST(s0)
    sw    a4, DMA0_LEN(s0)
    li    t0, DMA_CTL_START
    sw    t0, DMA0_CTL(s0)
    # wait for the end: a wake-up does not mean this copy ended, so test busy again
wait_end:
    lw    t0, DMA0_STATUS(s0)
    andi  t1, t0, DMA_STATUS_BUSY
    beqz  t1, done
    li    a0, HW_DMA0
    sleep.t a0, zero
    j     wait_end
done:
    srli  t0, t0, DMA_STATUS_ERROR_SHIFT    # error code of the start, 0 = copied
```

A hardware event is not kept: raised while no thread waits for it, it is lost.
So `sleep.t` on `HW_DMAn` when channel `n` is not busy (the copy already ended, or was refused) does not sleep: it acts as `yield.t`, and the thread goes on at its next turn.
This holds with a duration in `rs2` too. See [Instructions: sleep.t](cpu/instructions.md#sleept).

## See also

- [Memory map](memory-map.md)
- [Cartridge](cartridge/README.md)
- [Memory card device](memory-card/device.md)
- [Threads](cpu/threads.md)
- [Instructions](cpu/instructions.md)
- [MPU](mpu/README.md)
- [Console](README.md)
