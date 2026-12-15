# Memory card device

This page describes the memory card device as a program sees it: its registers, the page buffer, the commands, the error codes, the CRC unit, the card changes, the reset and the timing.

## Overview

The device is the slot of the memory card. It reads and writes the card image one 4 KiB block at a time, through a 4 KiB **page buffer** that only DMA channel 1 reaches.
A command runs alongside the CPU and ends with the event `HW_MEMCARD`.

| Feature | Summary |
|---------|---------|
| Slot | I/O slot 4, at `0x0800_8000`. `MC_ID` in page 0, the other registers in page 1 (M only) |
| Unit | One 4 KiB block. Block numbers are 16-bit |
| Page buffer | 4 KiB, not in the memory map: DMA channel 1 copies between it and memory |
| Commands | READ, WRITE, FLUSH (run alongside the CPU), ACK (immediate) |
| CRC unit | A running CRC-32 over the block of each READ and WRITE, at no extra cycle |
| Errors | Never a trap: an error code in `MC_STATUS` and `HW_MEMCARD` at once |
| End | The hardware event `HW_MEMCARD` = `0x8000_0040` |
| Card changes | Queued by the host, applied at a frame boundary, never in the middle of a command |

The device never looks inside the image: the [format](format.md) is the business of the boot ROM and of `n32card`.

The constants of this page (register offsets, bits, commands, error codes, durations) are in `sdk/n32hw.json`, see [n32hwgen](../../tools/n32hwgen.md).

## Registers

Registers are 32-bit words, `lw` and `sw` only. Any other size, an offset with no register or a store to a read-only register raise an access fault.

Page 0 of slot 4, at `0x0800_8000`, U and M:

| Offset | Register | Access | Content |
|--------|----------|--------|---------|
| `0x000` | `MC_ID` | load | `MC_ID_VALUE` = `0x0005_0100`: device code 5, version 1.0 |

Page 1 of slot 4, at `0x0800_9000`, **M only**: an access in U raises an access fault.

| Offset | Register | Access | Content |
|--------|----------|--------|---------|
| `0x000` | `MC_STATUS` | load | Bit 0 `MC_STATUS_PRESENT`: a card is in the slot. Bit 1 `MC_STATUS_BUSY`: a command runs. Bit 2 `MC_STATUS_CHANGED`: the card changed, ACK to clear. Bit 3 `MC_STATUS_WP`: the card is write-protected. Bits 8-15: error code of the last command |
| `0x004` | `MC_COMMAND` | load, store | Store: a command, see [Commands](#commands). Reads 0 |
| `0x008` | `MC_BLOCK` | load, store | Block number of the next READ or WRITE, bits 0-15. A store with a bit set in 16-31 raises a store access fault |
| `0x00C` | `MC_BLOCKS` | load | Number of blocks of the card (4,096 to 32,768), 0 with no card |
| `0x010` | `MC_LENGTH` | load, store | Bytes of the block counted by the CRC unit, 1 to 4,096. A store of 0 or more than 4,096 raises a store access fault |
| `0x014` | `MC_CRC` | load, store | Running CRC-32, see [CRC unit](#crc-unit) |
| `0x018` to `0xFFF` | none | | Access fault |

- The mode is the effective mode: a thread in M with `MPRV` = 1 and `MPP` = U is refused page 1.
- A store to `MC_STATUS` or `MC_BLOCKS` raises a store access fault.
- `MC_BLOCK`, `MC_LENGTH` and `MC_CRC` can be written while a command runs: the command uses the block number taken at its start. The CRC unit updates `MC_CRC` at the end of the command, over any value written in the meantime.

## Page buffer and DMA channel 1

The page buffer is 4,096 bytes. It is not in the memory map: only [DMA channel 1](../dma.md#channel-1-the-memory-card) reaches it, at device offsets 0 to 4,095.

- READ fills it with a block of the card. WRITE copies it to a block of the card.
- It keeps its content between commands and copies. A reset clears it to 0. Inserting or removing a card does not change it.
- The buffer is there with or without a card: a copy on channel 1 never fails for a missing card.
- When a channel-1 copy into the buffer and a READ end on the same cycle, the copy lands first, then the READ overwrites the whole buffer.

## Commands

A `sw` to `MC_COMMAND`:

| Value | Command | Action | Duration |
|-------|---------|--------|----------|
| 1 | `MC_CMD_READ` | Card block `MC_BLOCK` → page buffer | `MC_READ_CYCLES` = 10,000 (0.56 ms) |
| 2 | `MC_CMD_WRITE` | Page buffer → card block `MC_BLOCK` | `MC_WRITE_CYCLES` = 40,000 (2.2 ms) |
| 3 | `MC_CMD_FLUSH` | Ask the host to write the card image to its file | `MC_FLUSH_CYCLES` = 1,000 |
| 4 | `MC_CMD_ACK` | Clear the changed bit and the error code | Immediate: no busy, no event, never fails |

### Start

READ, WRITE and FLUSH start in the store itself:

1. If a command runs, the store is **ignored**: nothing changes, no error code, no event. The running command goes on. ACK is accepted while busy.
2. The checks of [Errors](#errors) run in order. On the first failure, nothing changes on the card or in the buffer, busy stays 0, the error code is set and `HW_MEMCARD` is raised at once. The store does not trap.
3. On success: busy = 1, error code = 0, the device records `MC_BLOCK`, and a WRITE takes a copy of the page buffer now: a later copy into the buffer does not change the block being written. The end cycle is the cycle counter after the store, plus the duration.

### End

At the end cycle, before the instruction of that cycle, after the DMA ends of that cycle:

1. READ: the whole block is copied into the page buffer at once. WRITE: the copy taken at the start is written on the card at once. FLUSH: on a writable card, a flush request is raised for the host; on a write-protected card, nothing.
2. READ and WRITE update the CRC unit.
3. busy = 0, and `HW_MEMCARD` is raised.

A block is written whole or not at all: the block is the unit the [crash-safe write order](format.md#crash-safe-write-order) relies on.

The host writes the image to its file after the frame in which the FLUSH ended, see [vchost: memory card](../../host/vchost.md#memory-card).

## Errors

In this order, the first failure wins. The code is in `MC_STATUS` bits 8-15:

| # | Check | Code |
|---|-------|------|
| 1 | The value is 1, 2, 3 or 4 | 4 `MC_DEV_ERR_COMMAND` |
| 2 | A card is present | 1 `MC_DEV_ERR_NO_CARD` |
| 3 | READ, WRITE: `MC_BLOCK` < `MC_BLOCKS` | 2 `MC_DEV_ERR_BLOCK` |
| 4 | READ, WRITE: the changed bit is 0 | 5 `MC_DEV_ERR_CHANGED` |
| 5 | WRITE: the card is not write-protected | 3 `MC_DEV_ERR_WP` |

- The command value 0 and the values above 4 give code 4.
- FLUSH is accepted with the changed bit set.
- FLUSH on a write-protected card is accepted: it runs its 1,000 cycles and raises `HW_MEMCARD`, and the host writes nothing.
- An error code stays until the next command that starts, or an ACK.

The `MC_DEV_ERR_*` codes are the device's. The boot ROM has its own error codes for the game, see [Boot ROM syscalls](../../rom/syscalls.md).

**Why check 4.** A card change can be applied at any frame boundary, so between any two instructions of the program. With check 4, the device refuses every READ and WRITE from the change until the ACK, so a block meant for one card never reaches another.

## CRC unit

The device computes the CRC-32 of the blocks it moves, so the CRC of a file costs no CPU time.
It is the PNG / zlib CRC-32 in its running form: `crc(crc(0, a), b) = crc(0, a ‖ b)`.

| Event | `MC_CRC` becomes |
|-------|------------------|
| End of a READ | `crc(MC_CRC, buffer[0 .. MC_LENGTH))`, over the block just loaded |
| End of a WRITE | `crc(MC_CRC, copy[0 .. MC_LENGTH))`, over the bytes taken at the start |
| FLUSH, ACK, a refused command | No change |

To get the CRC of a file: write 0 to `MC_CRC` before its first block, write the bytes of the file in each block to `MC_LENGTH` (4,096, and the rest for the last block), then read `MC_CRC` after the last block.

## Card changes

The host inserts, removes or replaces the card with the [libvc calls](../libvc-api.md#memory-card). A call only **queues** the change:

- The device applies it at the next frame boundary of a frame that ran: after the input latch, before `HW_VBLANK`. So a thread woken by `HW_VBLANK` sees the new card.
- If a command runs at that boundary, the change waits for the first frame boundary after the command ends: **a command is never cut**.
- A change still queued at a reset is applied by the reset.
- Applying a change sets `MC_STATUS_PRESENT`, `MC_STATUS_WP` and `MC_BLOCKS` to the new card's values (0 with no card), and sets the changed bit.
- Only the last insert or remove queued before the boundary counts. An insert with a card in the slot replaces it in one step: the old card leaves, the new one goes in, and the changed bit is set once.
- The card that left the slot goes back to the host, see `vc_takeRemovedMemcard`.

Write-protect is a property of the inserted card, given by the host at insert time.
The device refuses (at the host call) an image whose size is not 16, 32, 64 or 128 MiB. It never checks the header.

## Reset

- A queued card change is applied first.
- busy = 0, error code = 0, `MC_BLOCK` = 0, `MC_LENGTH` = 4,096, `MC_CRC` = 0, page buffer = 0.
- A command in progress is **dropped**: a WRITE in progress does not reach the card (the block keeps its old content), a FLUSH in progress asks for nothing.
- The changed bit is 1 if a card is present, 0 otherwise, so the boot ROM mounts the card.
- The card image is not touched: it is not console memory. A removed card not yet taken by the host stays available.

## HW_MEMCARD

`HW_MEMCARD` = `0x8000_0040` is raised at the end of a READ, WRITE or FLUSH, and at once for a refused command. ACK and an ignored start raise nothing.

It is a one-time event whose "done" condition is **busy = 0**: `sleep.t` on `HW_MEMCARD` while no command runs does not sleep, it acts as `yield.t`.
As for the DMA, wait in a loop on the busy bit, then read the error code. See [Instructions: sleep.t](../cpu/instructions.md#sleept).

```asm
.include "n32hw.inc"

.equ MC_PAGE1, IO_BASE + IO_SLOT_MEMCARD * IO_SLOT_SIZE + IO_PAGE_SIZE

    # read block a1 into the page buffer (M only)
    li    s0, MC_PAGE1
    sw    a1, MC_BLOCK(s0)
    li    t0, MC_CMD_READ
    sw    t0, MC_COMMAND(s0)
wait:
    lw    t0, MC_STATUS(s0)
    andi  t1, t0, MC_STATUS_BUSY
    beqz  t1, done
    li    a0, HW_MEMCARD
    sleep.t a0, zero
    j     wait
done:
    srli  t0, t0, MC_STATUS_ERROR_SHIFT     # error code, 0 = read
    andi  t0, t0, 0xFF
```

## Timing

| Item | Cycles |
|------|--------|
| READ | 10,000 |
| WRITE | 40,000 |
| FLUSH | 1,000 |
| DMA of a 4 KiB block (channel 1) | 1,028 |
| One frame | 300,000 |

A save rewrites its data blocks plus about 4 bookkeeping blocks (header, FAT, directory, header). The device time, without the DMA copies and the CPU time of the code:

| Action | Commands | Device cycles | About |
|--------|----------|---------------|-------|
| 4 KiB settings | 5 writes | 200,000 | 0.7 frame |
| 64 KiB save | 20 writes | 800,000 | 2.7 frames |
| 1 MiB replay | 260 writes | 10,400,000 | 35 frames |
| Mount a 128 MiB card | 33 reads (header, 16 FAT, 16 directory) | 330,000 | 1.1 frames |

The commands run alongside the CPU: the other threads keep running.

## See also

- [Memory card](README.md)
- [Memory card format](format.md)
- [DMA](../dma.md)
- [Memory map](../memory-map.md)
- [libvc C API](../libvc-api.md#memory-card)
- [vchost](../../host/vchost.md#memory-card)
- [n32card](../../tools/n32card.md)
