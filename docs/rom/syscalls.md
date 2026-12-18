# Boot ROM syscalls

This page describes the calls a game makes to the boot ROM with `ecall`: the calling convention, the numbers, the errors, `sys_info`, `load_module` and `load_mpuc`.

## Overview

After the game starts, the ROM runs only inside a trap.
A game calls it with `ecall` in U mode. The CPU takes trap 8 and jumps to the ROM trap handler, which runs the call in M and returns to the game with `mret`.
See [Traps: ecall](../console/cpu/traps.md#ecall) for the CPU side, and [Boot ROM: trap handler](README.md#trap-handler) for the handler.

The numbers, the error codes and the `sys_info` offsets are in `sdk/include/n32sys.inc`:

```asm
.include "n32sys.inc"
```

Pass `-I sdk/include` to `n32asm`.

## Calling convention

| Register | Role |
|----------|------|
| `a7` | Call number |
| `a0` to `a6` | Arguments. No call uses more than one today |
| `a0` | Result: 0 or more = success, less than 0 = an error of the call |

- Every other register is preserved, including `t0` to `t6`. The handler saves `x1` to `x31` on the kernel stack of the thread and restores them, except `a0`.
- The game resumes at the instruction after the `ecall`.
- `ecall` from M (cause 11) is a ROM bug: it goes to the crash screen with the name `UNKNOWN`.

Example:

```asm
.include "n32sys.inc"

    li   a0, ASSET_ENEMY_AI     # asset id, from assets.inc
    li   a7, SYS_NR_LOAD_MPUC
    ecall
    bltz a0, load_failed        # a0 = 0, or LD_ERR_*
```

## Numbers

| Number | Name | Arguments | Result |
|--------|------|-----------|--------|
| `0x000` | [`sys_info`](#sys_info-0x000) | `a0` = pointer to a 64-byte struct | 0 |
| `0x001` to `0x00F` | free | | `BAD SYSCALL` |
| `0x010` | [`load_module`](#load_module-0x010) | `a0` = asset id | 0, or an `LD_ERR_*` code |
| `0x011` | [`load_mpuc`](#load_mpuc-0x011) | `a0` = asset id | 0, or an `LD_ERR_*` code |
| `0x012` and more | free | | `BAD SYSCALL` |
| `0x100` | [`mc_info`](../console/memory-card/syscalls.md#mc_info-0x100) | `a0` = pointer to a 64-byte struct | 0, or `MC_ERR_*` |
| `0x101` | [`mc_save`](../console/memory-card/syscalls.md#mc_save-0x101) | `a0` = name, `a1` = type, `a2` = buffer, `a3` = length | 0, or `MC_ERR_*` |
| `0x102` | [`mc_load`](../console/memory-card/syscalls.md#mc_load-0x102) | `a0` = name, `a1` = buffer, `a2` = max length, `a3` = `src` | The size, or `MC_ERR_*` |
| `0x103` | [`mc_delete`](../console/memory-card/syscalls.md#mc_delete-0x103) | `a0` = name | 0, or `MC_ERR_*` |
| `0x104` | [`mc_list`](../console/memory-card/syscalls.md#mc_list-0x104) | `a0` = index, `a1` = pointer to a 64-byte entry, `a2` = `src` | 0, or `MC_ERR_*` |
| `0x105` | [`mc_create`](../console/memory-card/syscalls.md#mc_create-0x105) | `a0` = name, `a1` = type | A handle (0 to 3), or `MC_ERR_*` |
| `0x106` | [`mc_write`](../console/memory-card/syscalls.md#mc_write-0x106) | `a0` = handle, `a1` = buffer, `a2` = length | The length, or `MC_ERR_*` |
| `0x107` | [`mc_open`](../console/memory-card/syscalls.md#mc_open-0x107) | `a0` = name, `a1` = `src` | A handle (0 to 3), or `MC_ERR_*` |
| `0x108` | [`mc_read`](../console/memory-card/syscalls.md#mc_read-0x108) | `a0` = handle, `a1` = offset, `a2` = buffer, `a3` = length | The bytes read, or `MC_ERR_*` |
| `0x109` | [`mc_close`](../console/memory-card/syscalls.md#mc_close-0x109) | `a0` = handle | 0, or `MC_ERR_*` |
| `0x10A` to `0x1FF` | free | | `BAD SYSCALL` |

| Name in `n32sys.inc` | Value |
|----------------------|-------|
| `SYS_NR_INFO` | `0x000` |
| `SYS_NR_LOAD_MODULE` | `0x010` |
| `SYS_NR_LOAD_MPUC` | `0x011` |
| `SYS_NR_MC_INFO` to `SYS_NR_MC_CLOSE` | `0x100` to `0x109` |

### Dispatch

`a7` is read this way:

| Bits | Content |
|------|---------|
| 0 to 7 | Index in the group |
| 8 to 11 | Group: 0 = system and cartridge, 1 = memory card |
| 12 to 31 | Must be 0 |

The ROM has a table with the number of groups, then for each group its number of calls and the list of its routines.
The ROM header field `+0x10` points to this table. Games cannot read it: U cannot read the ROM.

| Group | Calls | Content |
|-------|-------|---------|
| 0 | 18 (`0x000` to `0x011`) | `sys_info` at 0, `load_module` at `0x10`, `load_mpuc` at `0x11`. The other 15 slots are empty |
| 1 | 10 (`0x100` to `0x109`) | `mc_info`, `mc_save`, `mc_load`, `mc_delete`, `mc_list`, `mc_create`, `mc_write`, `mc_open`, `mc_read`, `mc_close` |

The call is a `BAD SYSCALL` when bits 12 to 31 are not 0, the group is 2 or more, the index is not below the number of calls of the group, or the slot is empty.

### Reserved numbers

The numbers `0x10A` and above in group 1 are free. See [memory card syscalls](../console/memory-card/syscalls.md).

## Fatal errors

Some errors are not returned: they stop the console with the [crash screen](README.md#crash-screen).
The screen shows the address of the game's `ecall` as `PC`, and the game's `ra` and `sp`.

| Error | Screen | Cause number shown | `ADDR` |
|-------|--------|--------------------|--------|
| Unknown number | `BAD SYSCALL` | The call number (`a7`), in decimal | `a0` of the call |
| A game pointer that the game cannot read or write | `LOAD FAULT` or `STORE FAULT` | 5 or 7 | The faulting address |
| A game pointer that is not a multiple of 4 | `MISALIGNED STORE` | 6 | The pointer |
| A DMA start of the ROM that is refused during a call | `DMA REFUSED` | The DMA error code | `a0` of the call (the asset id for `load_module` and `load_mpuc`) |
| A game buffer of a memory card call that the DMA refuses | `DMA REFUSED` | The DMA error code | The address of the block that was refused (`buffer + k * 4096`), not the start of the buffer |

A game that calls a number the ROM does not have is broken. Check the ROM with `sys_info` first.

### Game pointers

The ROM accesses every game pointer with the rights of the game:
around each access it sets `mstatus.MPP` to U and `mstatus.MPRV` to 1, then clears MPRV right after.
There is no range check in software: the memory rights do the check.
A pointer into the ROM RAM, into `.text` (for a store), into a stack guard or into a zone the game cannot reach faults in M, and the ROM shows the crash screen.
See [Traps: access faults](../console/cpu/traps.md#access-faults).

## sys_info (0x000)

`sys_info` writes a 64-byte struct at the address in `a0`, and returns 0.
Each word is written with the rights of the game: `a0` must be a multiple of 4.

| Offset | Size | Name in `n32sys.inc` | Content |
|--------|------|----------------------|---------|
| `+0x00` | 2 | `SYS_INFO_VER_MAJOR` | ROM version major (1) |
| `+0x02` | 2 | `SYS_INFO_VER_MINOR` | ROM version minor (0) |
| `+0x04` | 4 | `SYS_INFO_FEATURES` | Features, see below |
| `+0x08` | 32 | `SYS_INFO_NAME` | Casual name of the ROM, padded with zeros, from the [ROM header](README.md#rom-header) |
| `+0x28` | 4 | `SYS_INFO_MAX_SYS` | Highest system and cartridge call number: `0x011` |
| `+0x2C` | 4 | `SYS_INFO_MAX_MC` | Highest memory card call number: `0x109` |
| `+0x30` | 16 | `SYS_INFO_RESERVED` | 0 |

`SYS_INFO_SIZE` is 64.

| Feature bit | Mask in `n32sys.inc` | Meaning | This ROM |
|-------------|----------------------|---------|----------|
| 0 | `SYS_FEAT_MODULES` (`0x1`) | `load_module` is available | 1 |
| 1 | `SYS_FEAT_MPUC` (`0x2`) | `load_mpuc` is available | 1 |
| 2 | `SYS_FEAT_MC` (`0x4`) | Memory card calls are available | 1 |

The other bits are 0.
`SYS_FEAT_*` are masks, not bit numbers: test with `andi t0, t0, SYS_FEAT_MPUC`.

Example:

```asm
.include "n32sys.inc"

.bss
info:   .space SYS_INFO_SIZE

.text
    la   a0, info
    li   a7, SYS_NR_INFO
    ecall
    la   t0, info
    lw   t1, SYS_INFO_FEATURES(t0)
    andi t1, t1, SYS_FEAT_MPUC
    beqz t1, no_mpuc
```

## load_module (0x010)

`load_module` copies a code module, an asset of type `CODE`, into the section windows of the game. `a0` is the asset id.
It returns 0 when the copy is done, or an error code. On an error nothing is copied: every check runs before the first copy.

A module is assembled at the overlay starts of the game, so loading one replaces the previous one.
The asset format is in [Chunks: CODE](../console/cartridge/chunks.md#code). How to write and build a module is in [Writing a code module](modules.md).

### Steps

1. It takes the loader lock (see [Loader lock](#loader-lock)).
2. It saves `CART_ASSET` and `CART_WINDOW_POS` of the calling thread.
3. It checks the cartridge, the id and the type of the asset.
4. It checks the asset through the cartridge window:
   - the 8-byte asset header is all 0;
   - each section has a kind 1 (`.text`), 2 (`.data`), 3 (`.rodata`) or 4 (`.bss`), its flags byte and reserved bytes 0, and its data, padded to 4 bytes, inside the asset;
   - each section lies inside the window of its kind, with no 32-bit overflow (the windows are in [Boot ROM: game program](README.md#checks));
   - a `.bss` section starts on a multiple of 4;
   - the sections fill the asset exactly. A module with no `.text` (data only) is accepted, and so is one with no section.
5. It copies each section in order:
   - kinds 1 to 3: one DMA channel 0 transfer from the asset to the load address;
   - kind 4: the CPU writes zeros, one word per 4 bytes, so the size is rounded up to a multiple of 4. A module's `.bss` is always zeroed: the previous module left its data there.
   - A section of size 0 is skipped.
6. It restores `CART_ASSET` and `CART_WINDOW_POS`, releases the lock, and returns.

- The ROM does not know where the overlay starts: that split is in the manifest, and `n32pack` checks it. The ROM checks only the windows, so a module built for other addresses can overwrite the main program. That is a bug of the game, never a break of the memory rights: the windows hold only game memory.
- The ROM clears nothing but the module's own `.bss`. Bytes of a previous, larger module stay where they are.
- The call is synchronous: it returns when the last section is copied.

### Running module code

The copy into `.text` is done by the DMA, started by the ROM in M: the game never writes `.text` (W^X).
The game must not run module code while `load_module` runs, on any thread: the old code is being replaced.
A thread that calls into the overlay waits until the call has returned.

### DMA channel 0

Channel 0 is also a channel of the game.
Before each start, the ROM sleeps on `HW_DMA0` while the channel is busy, as for `load_mpuc` (see [DMA channels](#dma-channels)).
A refused start is fatal: crash screen `DMA REFUSED` with the DMA error code.

### Time

Each section costs one DMA transfer of channel 0, see [DMA](../console/dma.md), plus the checks, which read each section header through the cartridge window.
Zeroing `.bss` costs about 3 instructions per 4 bytes.
Other threads run while the calling thread sleeps on the DMA.

### Errors

| Value | Name in `n32sys.inc` | Meaning |
|-------|----------------------|---------|
| −1 | `LD_ERR_NO_CART` | No valid cartridge: `CART_STATUS` is not 3 |
| −2 | `LD_ERR_ID` | The asset id is not below `CART_INDX_COUNT` |
| −3 | `LD_ERR_TYPE` | The asset is not a `CODE` asset |
| −4 | `LD_ERR_FORMAT` | Bad asset: asset header not 0, bad kind, flags or reserved bytes not 0, a section past the end of the asset, sections that do not fill the asset, or a `.bss` start that is not a multiple of 4 |
| −5 | `LD_ERR_RANGE` | A section is outside the window of its kind |

The checks run in the order of the table, then section by section: the first failure gives the code.

Example, from the test game `tests/cartridge/boot/modgame.s`:

```asm
.equ OVERLAY_TEXT, MMAP_CODE + 0x0010_0000   ; overlay text start, from the manifest

    li   a0, MOD_A                  ; asset id
    li   a7, SYS_NR_LOAD_MODULE
    ecall
    bnez a0, fail                   ; a0 = 0, or LD_ERR_*
    li   t0, OVERLAY_TEXT           ; jump table entry 0
    jalr ra, 0(t0)
```

## load_mpuc (0x011)

`load_mpuc` copies an `MPUC` asset of the cartridge to the MPU memories. `a0` is the asset id.
It returns 0 when the copy is done, or an error code. On an error nothing is copied: every check runs before the first copy.

The asset format is in [Chunks: MPUC](../console/cartridge/chunks.md#mpuc).

### Steps

1. It takes the loader lock (see [Loader lock](#loader-lock)).
2. It saves `CART_ASSET` and `CART_WINDOW_POS` of the calling thread.
3. It checks the cartridge, the id and the type of the asset.
4. It checks the asset through the cartridge window:
   - the 8-byte asset header is all 0;
   - each section has a kind 1 (P), 2 (X) or 3 (Y), its flags byte and reserved bytes 0, and its data, padded to 4 bytes, inside the asset;
   - each section lies inside its MPU memory, as a DMA channel 2 device offset, with no 32-bit overflow;
   - the sections fill the asset exactly. An asset with no section is accepted.
5. It copies each section in blocks of at most 16 KiB, through the staging buffer of the ROM RAM:
   DMA channel 0 copies a block from the asset to the buffer, then channel 2 copies it from the buffer to the MPU memory.
6. It restores `CART_ASSET` and `CART_WINDOW_POS`, releases the lock, and returns.

| Kind | Memory | Device offsets |
|------|--------|----------------|
| 1 | P | `0x0_0000` to `0x0_7FFF` |
| 2 | X | `0x1_0000` to `0x1_FFFF` |
| 3 | Y | `0x2_0000` to `0x2_FFFF` |

- `load_mpuc` never stops or starts the MPU. A load into X or Y while the MPU runs is allowed, for example new data for a resident program. If the new code replaces the program that runs, the game stops the MPU first.
- The boot flag of the asset does not matter here. Any `MPUC` asset can be loaded.
- The call is synchronous: it returns when the last block is in the MPU memory.

### DMA channels

Channel 0 is also a channel of the game, and channel 2 may be too.
Before each start, the ROM sleeps on `HW_DMA0` or `HW_DMA2` while the channel is busy.
It reads the error code of `DMA_STATUS` right after the start store, then sleeps on the event until the copy ends.
Every wake is checked again, because a wake may be spurious.

A refused start is fatal: crash screen `DMA REFUSED` with the DMA error code. See [DMA: checks and error codes](../console/dma.md#checks-and-error-codes).

### Time

Each 16 KiB block costs about 2 x 4,100 cycles of DMA.
A full MPU image of 160 KiB (P 32 KiB, X 64 KiB and Y 64 KiB, all full) takes about 82,000 cycles, about 0.3 frame.
Other threads run while the calling thread sleeps on the DMA.

### Errors

| Value | Name in `n32sys.inc` | Meaning |
|-------|----------------------|---------|
| −1 | `LD_ERR_NO_CART` | No valid cartridge: `CART_STATUS` is not 3 |
| −2 | `LD_ERR_ID` | The asset id is not below `CART_INDX_COUNT` |
| −3 | `LD_ERR_TYPE` | The asset is not an `MPUC` |
| −4 | `LD_ERR_FORMAT` | Bad asset: asset header not 0, bad kind, flags or reserved bytes not 0, a section past the end of the asset, or sections that do not fill the asset |
| −5 | `LD_ERR_RANGE` | A section is outside its MPU memory |

The checks run in the order of the table, then section by section: the first failure gives the code.

## Loader lock

`load_module` and `load_mpuc` share the loader state and DMA channel 0, and `load_mpuc` also uses the 16 KiB staging buffer, so only one thread runs them at a time.
The lock is a word of the ROM state, at `0x0020_800C`: 0 free, 1 taken.

- A thread that finds the lock taken runs `sleep.t` with the address of the lock word as waitkey, then tests again.
- The release writes 0, then runs `wake.t` on the same address.

Threads are cooperative: nothing runs between the test and the set, so a flag is enough.
A game that runs `wake.t` on `0x0020_800C` only causes a spurious wake, which the ROM handles.

## Syscalls and threads

Any thread can call the ROM. Each thread has its own kernel stack and its own syscall state in the ROM RAM.

- A call can sleep (on a DMA event or on the loader lock). Other threads run meanwhile, and may trap or call the ROM too.
- The ROM keeps, for each thread, the address of its `ecall`, the call number and an "in syscall" flag. The crash screen uses them when a fault happens inside a call.

## See also

- [Boot ROM](README.md)
- [Traps](../console/cpu/traps.md)
- [Writing a code module](modules.md)
- [Cartridge chunks: CODE](../console/cartridge/chunks.md#code)
- [Cartridge chunks: MPUC](../console/cartridge/chunks.md#mpuc)
- [MPU: CPU interface](../console/mpu/cpu-interface.md)
- [DMA](../console/dma.md)
- [Thread instructions](../console/cpu/instructions.md)
