# Memory card syscalls

This page describes the five memory card calls of the boot ROM: `mc_info`, `mc_save`, `mc_load`, `mc_delete` and `mc_list`.
They are group 1 of the [syscalls](../../rom/syscalls.md), numbers `0x100` to `0x104`.
The numbers, the error codes and the struct offsets are in `sdk/include/n32sys.inc`.
The disk format is in [Format](format.md); the device behind the calls is in [Device](device.md).

## Rules

- The calling convention is the one of the other calls: `a7` = number, `a0` to `a3` = arguments, result in `a0`. A result of 0 or more is a success; a negative result is an error `MC_ERR_*`.
- A game is known by its game ID, the `game_id` of its cartridge header. Its files are the files whose owner is this ID. A game writes, replaces and deletes only its own files; it reads its own files or the files of the games in its `MCRD` list. A game with ID 0 gets `MC_ERR_NO_ID` from every call except `mc_info`.
- A name is a zero-terminated string of 1 to 32 bytes before the 0; otherwise the call returns `MC_ERR_ARG`.
- A type is 1 to 4 (`MC_TYPE_SAVE`, `MC_TYPE_REPLAY`, `MC_TYPE_SETTINGS`, `MC_TYPE_USER`) or `0x80` to `0xFF`; otherwise `MC_ERR_ARG`.
- `src` (the read calls): `MC_SRC_OWN` (0) = the game's own files; 1 to 16 = the game of entry `src - 1` of its `MCRD` list. Another value, or an entry that does not exist, returns `MC_ERR_REFUSED`.
- Every pointer is accessed with the rights of the game. A pointer the game cannot read or write (or a buffer that stops being accessible after the first block) is fatal: the crash screen shows `LOAD FAULT`, `STORE FAULT` or `DMA REFUSED`. For a data buffer the screen shows `DMA REFUSED` and `ADDR` is the address of the block that was refused (`buffer + k * 4096`), not the start of the buffer. The card is left in a state the next mount repairs.
- The calls take a mutex: one call runs at a time, a thread that calls while another call runs waits (it sleeps, the other threads keep running). No call returns with the mutex held. A call takes time: each block read costs 10,000 cycles and each block write 40,000 cycles (see [Device](device.md)), so a 64 KiB save takes several frames. The calling thread sleeps until the end.
- Data moves by DMA channel 1, from and to the buffer of the game. The buffer must not move or change during the call; the ROM never copies file data with the CPU.

### Order of the errors

A call checks in this order, and returns the first error:

1. Argument errors: `MC_ERR_NO_ID` (except `mc_info`), `MC_ERR_ARG`, `MC_ERR_REFUSED`. A call with bad arguments never mounts the card.
2. The mount: `MC_ERR_NO_CARD`, `MC_ERR_CHANGED`, `MC_ERR_FORMAT`, `MC_ERR_IO`.
3. `MC_ERR_WP`, `MC_ERR_NOT_FOUND`, `MC_ERR_FULL`, `MC_ERR_DIR_FULL`, `MC_ERR_SMALL`, `MC_ERR_CORRUPT`, in the order the call meets them. A write-protected card returns `MC_ERR_WP` before anything is computed from the length, so `mc_save` with a length of `0xFFFFFFFF` on such a card returns `MC_ERR_WP` and writes nothing.

## The calls

| Number | Name | Arguments | Result |
|--------|------|-----------|--------|
| `0x100` | `mc_info` | `a0` = pointer to a 64-byte struct | 0 |
| `0x101` | `mc_save` | `a0` = name, `a1` = type, `a2` = buffer, `a3` = length | 0 |
| `0x102` | `mc_load` | `a0` = name, `a1` = buffer, `a2` = max length, `a3` = `src` | The size of the file |
| `0x103` | `mc_delete` | `a0` = name | 0 |
| `0x104` | `mc_list` | `a0` = index, `a1` = pointer to a 64-byte entry, `a2` = `src` | 0 |

### mc_info (0x100)

Writes the 64-byte info struct at `a0` (a multiple of 4) and returns 0, with a card or without.
If the card changes or a card command fails during the mount, it returns `MC_ERR_CHANGED` or `MC_ERR_IO` and does not write the struct.
It mounts the card (and repairs it if it was left dirty).
It is the only call that works for a game with ID 0.

| Offset | Size | Name | Content |
|--------|------|------|---------|
| `+0x00` | 4 | `MC_INFO_FLAGS` | Bit 0 `MC_INFO_PRESENT`, bit 1 `MC_INFO_FORMATTED`, bit 2 `MC_INFO_WP` |
| `+0x04` | 4 | `MC_INFO_SERIAL` | Serial number of the card |
| `+0x08` | 4 | `MC_INFO_BLOCKS` | Total blocks |
| `+0x0C` | 4 | `MC_INFO_FREE` | Free bytes: free data blocks x 4,096 |
| `+0x10` | 4 | `MC_INFO_FILES` | Number of the game's own files (0 for ID 0) |
| `+0x14` | 4 | `MC_INFO_FREE_ENTRIES` | Free directory entries |
| `+0x18` | 32 | `MC_INFO_LABEL` | Label, zero-padded |
| `+0x38` | 8 | `MC_INFO_RESERVED` | 0 |

`MC_INFO_SIZE` is 64. With no card only the flags are set (0), and everything else is 0. A card that is not formatted has flags 1 (present), or 5 when it is write-protected; the other fields are 0.

### mc_save (0x101)

Creates the file, or replaces it when the game already has a file of this name, and returns 0.
The file keeps the type and the length given; a length of 0 makes an empty file and never reads the buffer.
The save is atomic: it follows the order of [Format](format.md) (new blocks in free blocks, FAT, the new directory entry, then the old file is freed, then the header). Whatever the moment of a crash, a reset or a removal of the card, the old file or the new file is valid, never neither.
Errors, in order: `NO_ID`, `ARG` (name, type), mount errors, `WP`, `FULL` (the blocks of the old file count as used until the commit, so a replace needs room for the new file besides the old one), `DIR_FULL` (the 1,024 entries are used; the entry of the old file counts as used), then `CHANGED` or `IO` during the writes. A refused call writes nothing and sends no FLUSH.
The card is written back to the host (FLUSH) at the end of the call.

### mc_load (0x102)

Reads the file into the buffer at `a1` and returns its size in bytes. The file is checked: its chain and its CRC.
The call returns `MC_ERR_SMALL` when the size is more than `a2`, and copies nothing. The buffer is written only up to the size of the file.
Errors, in order: `NO_ID`, `ARG` (name), `REFUSED` (`src`), mount errors, `NOT_FOUND`, `SMALL`, `CORRUPT`.
`MC_ERR_CORRUPT` (a broken chain, or a CRC that does not match) leaves the contents of the buffer undefined: the data was copied before the CRC was known. Do not use it.
An empty file returns 0 and touches nothing.
A file of a game of the `MCRD` list is read with `src` = 1 to 16; the call does not change the files (only the mount may repair a dirty card).

### mc_delete (0x103)

Deletes the file of the game and returns 0. A file of another game cannot be deleted.
Errors, in order: `NO_ID`, `ARG` (name), mount errors, `WP`, `NOT_FOUND`.
The delete follows the same crash-safe order: the entry is freed first, then its blocks.

### mc_list (0x104)

Copies the `a0`-th valid file of the game selected by `src` (0-based, in directory order) into the 64-byte entry at `a1` (a multiple of 4) and returns 0. Past the last file the result is `MC_ERR_NOT_FOUND`: loop on `a0` until then.
Errors, in order: `NO_ID`, `REFUSED`, mount errors, `NOT_FOUND`.
A file being written (state 1) is not listed.

| Offset | Size | Name | Content |
|--------|------|------|---------|
| `+0x00` | 1 | `MC_ENT_STATE` | 2 (valid) |
| `+0x01` | 1 | `MC_ENT_TYPE` | Type of the file |
| `+0x02` | 2 | `MC_ENT_FIRST` | First data block |
| `+0x04` | 4 | `MC_ENT_SIZE` | Size in bytes |
| `+0x08` | 8 | `MC_ENT_OWNER` | Game ID of the owner |
| `+0x10` | 4 | `MC_ENT_SEQ` | Sequence number |
| `+0x14` | 4 | `MC_ENT_CRC` | CRC-32 of the data |
| `+0x18` | 4 | `MC_ENT_DATE` | Date (0 when the ROM wrote the file) |
| `+0x1C` | 4 | | Reserved (0) |
| `+0x20` | 32 | `MC_ENT_NAME` | Name, zero-padded |

`MC_ENT_SIZE_BYTES` is 64: the same as the directory entry of [Format](format.md).

## Card changes

The host changes a card only at a frame boundary, never in the middle of a block command.
When the card is swapped or removed while a call runs, the next block command of the call fails and the call returns `MC_ERR_CHANGED`: this is the code for a swapped card and for a removed card (`MC_ERR_IO` is only for a failure that should not happen). The call stops, the mutex is free and the card is unmounted.
What the game sees:

- `mc_save`, `mc_delete`: the old file is still valid on the card that was removed, or the new one is (the order of the writes). Nothing was written on the new card.
- `mc_load`: the buffer may be partly written. Do not use it.
- The next call mounts what is in the slot (and sends the ACK): `MC_ERR_NO_CARD` if the slot is empty, the new card otherwise. Cached data of the old card is never used.

A crash (a fatal trap, for example a broken stack canary, during a save) leaves the dirty flag set on the card. The next mount checks the card and repairs it, as `n32card check --fix` does.

## Errors

| Value | Name | Meaning |
|-------|------|---------|
| -1 | `MC_ERR_NO_CARD` | No card |
| -2 | `MC_ERR_FORMAT` | The card is not formatted, or its header is bad |
| -3 | `MC_ERR_NOT_FOUND` | No such file (`mc_list`: past the last one) |
| -4 | `MC_ERR_FULL` | Not enough free blocks |
| -5 | `MC_ERR_DIR_FULL` | No free directory entry |
| -6 | `MC_ERR_CORRUPT` | The chain or the CRC of the file is wrong (`mc_load`) |
| -7 | `MC_ERR_NO_HANDLE` | No free handle (not in this ROM) |
| -8 | `MC_ERR_ARG` | Bad name or type |
| -9 | `MC_ERR_CHANGED` | The card was swapped or removed during the call |
| -10 | `MC_ERR_WP` | The card is write-protected |
| -11 | `MC_ERR_NO_ID` | The game has no game ID |
| -12 | `MC_ERR_REFUSED` | `src` is not allowed |
| -13 | `MC_ERR_SMALL` | The buffer is smaller than the file (`mc_load`) |
| -14 | `MC_ERR_STALE` | A handle made stale (not in this ROM) |
| -15 | `MC_ERR_IO` | A card command failed for another reason; should not happen. The device code is kept in Card RAM for the debugger |

## Not in this ROM

The streaming calls `mc_create` (`0x105`), `mc_write` (`0x106`), `mc_open` (`0x107`), `mc_read` (`0x108`) and `mc_close` (`0x109`) are not built. They give `BAD SYSCALL`. Their errors `MC_ERR_NO_HANDLE` and `MC_ERR_STALE` are never returned by this ROM.

## See also

- [Format](format.md)
- [Device](device.md)
- [ROM syscalls](../../rom/syscalls.md)
- [n32card](../../tools/n32card.md)
