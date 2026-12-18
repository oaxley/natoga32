# Memory card syscalls

This page describes the ten memory card calls of the boot ROM: `mc_info`, `mc_save`, `mc_load`, `mc_delete` and `mc_list` (whole files), then `mc_create`, `mc_write`, `mc_open`, `mc_read` and `mc_close` (files as streams).
They are group 1 of the [syscalls](../../rom/syscalls.md), numbers `0x100` to `0x109`.
The numbers, the error codes and the struct offsets are in `sdk/include/n32sys.inc`.
The disk format is in [Format](format.md); the device behind the calls is in [Device](device.md).

## Rules

- The calling convention is the one of the other calls: `a7` = number, `a0` to `a3` = arguments, result in `a0`. A result of 0 or more is a success; a negative result is an error `MC_ERR_*`.
- A game is known by its game ID, the `game_id` of its cartridge header. Its files are the files whose owner is this ID. A game writes, replaces and deletes only its own files; it reads its own files or the files of the games in its `MCRD` list. A game with ID 0 gets `MC_ERR_NO_ID` from every call that takes a name or a `src` (`mc_save`, `mc_load`, `mc_delete`, `mc_list`, `mc_create`, `mc_open`). It cannot get a handle, so `mc_write`, `mc_read` and `mc_close` return `MC_ERR_ARG`.
- A name is a zero-terminated string of 1 to 32 bytes before the 0; otherwise the call returns `MC_ERR_ARG`.
- A type is 1 to 4 (`MC_TYPE_SAVE`, `MC_TYPE_REPLAY`, `MC_TYPE_SETTINGS`, `MC_TYPE_USER`) or `0x80` to `0xFF`; otherwise `MC_ERR_ARG`.
- `src` (the read calls): `MC_SRC_OWN` (0) = the game's own files; 1 to 16 = the game of entry `src - 1` of its `MCRD` list. Another value, or an entry that does not exist, returns `MC_ERR_REFUSED`.
- Every pointer is accessed with the rights of the game. A pointer the game cannot read or write (or a buffer that stops being accessible after the first block) is fatal: the crash screen shows `LOAD FAULT`, `STORE FAULT` or `DMA REFUSED`. For a data buffer the screen shows `DMA REFUSED` and `ADDR` is the address of the block that was refused (`buffer + k * 4096`), not the start of the buffer. The card is left in a state the next mount repairs.
- The calls take a mutex: one call runs at a time, a thread that calls while another call runs waits (it sleeps, the other threads keep running). No call returns with the mutex held. A call takes time: each block read costs 10,000 cycles and each block write 40,000 cycles (see [Device](device.md)), so a 64 KiB save takes several frames. The calling thread sleeps until the end.
- Data moves by DMA channel 1, from and to the buffer of the game. The buffer must not move or change during the call; the ROM never copies file data with the CPU.

### Order of the errors

A call checks in this order, and returns the first error:

1. Argument errors: `MC_ERR_NO_ID` (calls with a name or a `src`), `MC_ERR_ARG` (name, type, handle number, handle mode), `MC_ERR_REFUSED`. A call with bad arguments never mounts the card.
2. `MC_ERR_NO_HANDLE` (`mc_create` and `mc_open` only). It is checked before the card is touched.
3. The mount: `MC_ERR_NO_CARD`, `MC_ERR_CHANGED`, `MC_ERR_FORMAT`, `MC_ERR_IO`.
4. The stale code of the handle (`mc_write`, `mc_read`).
5. `MC_ERR_WP`, `MC_ERR_NOT_FOUND`, `MC_ERR_FULL`, `MC_ERR_DIR_FULL`, `MC_ERR_SMALL`, `MC_ERR_CORRUPT`, in the order the call meets them. A write-protected card returns `MC_ERR_WP` before anything is computed from the length, so `mc_save` with a length of `0xFFFFFFFF` on such a card returns `MC_ERR_WP` and writes nothing.

## The calls

| Number | Name | Arguments | Result |
|--------|------|-----------|--------|
| `0x100` | `mc_info` | `a0` = pointer to a 64-byte struct | 0 |
| `0x101` | `mc_save` | `a0` = name, `a1` = type, `a2` = buffer, `a3` = length | 0 |
| `0x102` | `mc_load` | `a0` = name, `a1` = buffer, `a2` = max length, `a3` = `src` | The size of the file |
| `0x103` | `mc_delete` | `a0` = name | 0 |
| `0x104` | `mc_list` | `a0` = index, `a1` = pointer to a 64-byte entry, `a2` = `src` | 0 |
| `0x105` | `mc_create` | `a0` = name, `a1` = type | A handle, 0 to 3 |
| `0x106` | `mc_write` | `a0` = handle, `a1` = buffer, `a2` = length | The length |
| `0x107` | `mc_open` | `a0` = name, `a1` = `src` | A handle, 0 to 3 |
| `0x108` | `mc_read` | `a0` = handle, `a1` = offset, `a2` = buffer, `a3` = length | The bytes read |
| `0x109` | `mc_close` | `a0` = handle | 0 |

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

## Streams

`mc_save` and `mc_load` move a whole file from or to one buffer. A stream moves a file in pieces, so a game does not need a buffer as big as the file.
A game also uses a stream for a file that it builds as it goes.

### Handles

- There are 4 handles, numbered 0 to 3. A call that needs one (`mc_create`, `mc_open`) takes the lowest free number.
- The handles belong to the game, not to a thread: all the threads share the same 4. A handle made by one thread can be used by another.
- When a thread ends, its handles stay open. A handle is freed only by `mc_close` (or by a boot). A game that lets a thread end with a handle open must close the handle from another thread, or the handle stays taken until the next boot.
- A handle is a write handle (`mc_create`) or a read handle (`mc_open`). `mc_write` on a read handle, and `mc_read` on a write handle, return `MC_ERR_ARG`. So does a handle number above 3 (also `0xFFFFFFFF`), or a handle that is free.
- Only one thread should use a handle at a time. The calls themselves are safe (they take the mutex), but two threads that write to the same handle write their pieces in the order the calls run.

### mc_create (0x105)

Opens a new file for writing and returns its handle. The file has the given name and type and is empty.
Nothing is visible on the card until `mc_close`: the old file of the same name (if any) stays valid, and `mc_load`, `mc_open` and `mc_list` do not see the new file.
Errors, in order: `NO_ID`, `ARG` (name, type), `NO_HANDLE`, mount errors, `WP`, `DIR_FULL`, then `CHANGED` or `IO` when the dirty flag is written. On an error no handle is made.
The call reserves the lowest free directory entry for the file now. This is the only call of a stream that can return `DIR_FULL`: `mc_close` always has its entry. A file that is replaced needs one entry for each of the two files until the close.
The call also sets the dirty flag of the card (step 1 of the write order of [Format](format.md)). The flag stays set until the last write handle is closed.

### mc_write (0x106)

Adds `a2` bytes from `a1` at the end of the file and returns `a2`. A length of 0 returns 0 and never reads the buffer.
Errors, in order: `ARG` (handle number, handle mode), mount errors, the stale code of the handle, `FULL`, then `CHANGED` or `IO` during the block writes (the handle is then stale).
The call is all or nothing. Before it moves a byte it counts the new blocks it needs. If there are not enough free blocks (or if the size of the file would pass 2^32 - 1), it returns `MC_ERR_FULL`, writes nothing, and the handle stays open with the bytes it already has. The game can then close the handle (the file is kept with the bytes written so far) or write less.
The blocks are taken when the first byte of a block is written, not at the close: a file of `n` bytes owns `ceil(n / 4096)` blocks as soon as the bytes are written. So among the stream calls `FULL` can only come from `mc_write`, never from `mc_create` or `mc_close`.
Whole blocks go to the card at once. The last partial block waits in a staging block of Card RAM, one per handle, and goes to the card at `mc_close`. A call of any size works: pieces of 1 byte or 64 KiB give the same file.
The CRC of the file is computed as the bytes go. Each block written costs 40,000 cycles, as in `mc_save`.

### mc_open (0x107)

Opens a file for reading and returns its handle. `a1` is `src`, as for `mc_load`.
Errors, in order: `NO_ID`, `ARG` (name), `REFUSED` (`src`), `NO_HANDLE`, mount errors, `NOT_FOUND`, `CORRUPT`.
The call follows the chain of the file (as `mc_load` does) and returns `MC_ERR_CORRUPT` if it is broken, so `mc_read` can follow it safely. A file that a game is writing (a handle from `mc_create` not yet closed) is not valid: it is `NOT_FOUND`.
The call does not check the CRC of the data. See [No CRC check](#no-crc-check).

### mc_read (0x108)

Reads up to `a3` bytes of the file, starting at the byte `a1` (the offset), into the buffer `a2`, and returns the number of bytes read.
Errors, in order: `ARG` (handle number, handle mode), mount errors, the stale code of the handle.
The result is `min(a3, size - a1)`. An offset at or past the end of the file, or a length of 0, returns 0 and never touches the buffer. A large offset or length (`0xFFFFF000`, `0xFFFFFFFF`) is not an error: the result is the bytes that exist, or 0.
The offset is given at each call: there is no file position. A game can read pieces in any order.
Each block costs a read of 10,000 cycles, even for a few bytes of it.

### mc_close (0x109)

Closes a handle and returns 0. For a write handle, 0 means the file is on the card.
Errors: `ARG` (a handle number above 3, a free handle), `CHANGED` for a stale write handle, and `CHANGED` or `IO` during the commit of a write handle (see below). Except for `ARG`, the handle is always freed, whatever the result.
- A read handle: freed, 0. The card is not touched. This is also the result if the handle is stale.
- A write handle: the file is committed to the card, in the order of [Format](format.md): the last block, the FAT blocks, the directory entry (the one reserved by `mc_create`), the old file of the same name freed, the header (dirty flag cleared) and a FLUSH. A crash at any moment leaves the old file or the new file, never neither.
- A stale write handle: freed, returns `MC_ERR_CHANGED`, the file is not written (the card changed, so there is nothing to commit to). The game must know that the file was not saved. The call mounts the card first, and if that mount makes the handle stale it returns `MC_ERR_CHANGED` too, not the error of the mount. See [Stale handles](#stale-handles).
- If the card changes or a card command fails during the commit, the call returns `MC_ERR_CHANGED` or `MC_ERR_IO`. The handle is freed and the card is unmounted. The card that was removed is repaired by its next mount: the old file is still valid, or the new one is.

The commit needs no new block and no new directory entry, so a close of a handle cannot return `FULL` or `DIR_FULL`.

### Last close wins

Two `mc_create` can be open on the same name at once (from two threads, or from one). Each close replaces the valid file of that name that it finds. The last close wins: its file is the one on the card, the other file is freed. There is never a duplicate name on the card.
The same applies to a stream open on a name that an `mc_save` replaces in between: whichever call ends last wins. The card stays valid at every step.

### Stale handles

A card can change while a handle is open, and a file can be replaced or deleted. A handle then no longer describes what is on the card. Such a handle is stale: its calls return an error code and do nothing, and `mc_close` frees it.
- `MC_ERR_CHANGED`: the card was mounted again (a swapped or removed card, or an `IO` or `CHANGED` error that unmounted it). This applies to every open handle, read and write. After this, the blocks that a write handle had taken are no longer marked on the card, so the handle cannot go on.
- `MC_ERR_STALE`: the file of a read handle was replaced or deleted (by `mc_save`, `mc_delete` or the close of a stream of the same name). Only the read handles open on that file are stale. The other handles keep working.
- A write handle is not affected by the replace or the delete of another file, or of a file of the same name: its file is not on the card yet. It is committed at its close (the last close wins).
- A handle that is stale stays stale. If it was `CHANGED`, a later replace of a file of the same name does not change its code.
- `mc_read` and `mc_write` check the number and the mode of the handle first, then mount the card, then give the stale code. `mc_close` of a stale read handle returns 0 and does not mount the card. `mc_close` of a stale write handle returns `MC_ERR_CHANGED` and frees it; the file is not written.

### Crash and the dirty flag

While a write handle is open the card is dirty (see `mc_create`). Other calls (`mc_save`, `mc_delete`) can run in the meantime: they leave the flag set, and the FAT blocks that they write also hold the links of the open stream. On the card those blocks look like orphans until the close. If the console is reset before the close, the next mount sees the dirty flag, checks the card and repairs it (as `n32card check --fix`): the stream's file is absent, its blocks are free, and the files saved in the meantime are present.
A stream that is not closed when the game ends is lost in the same way.

### No CRC check

`mc_open` and `mc_read` do not check the CRC of the data: the CRC covers the whole file and a stream does not read the whole file. A flipped byte on the card is read as it is.
Use `mc_load` for data that must be trusted: it checks the chain and the CRC and returns `MC_ERR_CORRUPT`.
A game that streams a big file and needs a check can keep its own sum in the file.

## Card changes

The host changes a card only at a frame boundary, never in the middle of a block command.
When the card is swapped or removed while a call runs, the next block command of the call fails and the call returns `MC_ERR_CHANGED`: this is the code for a swapped card and for a removed card (`MC_ERR_IO` is only for a failure that should not happen). The call stops, the mutex is free and the card is unmounted.
What the game sees:

- `mc_save`, `mc_delete`: the old file is still valid on the card that was removed, or the new one is (the order of the writes). Nothing was written on the new card.
- `mc_load`: the buffer may be partly written. Do not use it.
- `mc_create`: the call returns `MC_ERR_CHANGED` and no handle is made.
- `mc_write`: the handle is stale (`CHANGED`) and the bytes are not on the new card. `mc_close` then frees it and returns `MC_ERR_CHANGED`: the file is not saved.
- `mc_read`: the buffer may be partly written. Do not use it. The handle is `CHANGED`.
- `mc_close` (commit): the call returns `MC_ERR_CHANGED`. The old file is valid on the card that was removed, or the new file is.
- The next call mounts what is in the slot (and sends the ACK): `MC_ERR_NO_CARD` if the slot is empty, the new card otherwise. Cached data of the old card is never used.

A crash (a fatal trap, for example a broken stack canary, during a save or a stream call) leaves the dirty flag set on the card. The next mount checks the card and repairs it, as `n32card check --fix` does.

## Errors

| Value | Name | Meaning |
|-------|------|---------|
| -1 | `MC_ERR_NO_CARD` | No card |
| -2 | `MC_ERR_FORMAT` | The card is not formatted, or its header is bad |
| -3 | `MC_ERR_NOT_FOUND` | No such file (`mc_list`: past the last one) |
| -4 | `MC_ERR_FULL` | Not enough free blocks (`mc_save`, `mc_write`) |
| -5 | `MC_ERR_DIR_FULL` | No free directory entry (`mc_save`, `mc_create`) |
| -6 | `MC_ERR_CORRUPT` | The chain of the file is wrong (`mc_open`), or the chain or the CRC (`mc_load`) |
| -7 | `MC_ERR_NO_HANDLE` | The 4 handles are open (`mc_create`, `mc_open`) |
| -8 | `MC_ERR_ARG` | Bad name, type, handle number or handle mode |
| -9 | `MC_ERR_CHANGED` | The card was swapped or removed during the call, or since the handle was opened |
| -10 | `MC_ERR_WP` | The card is write-protected |
| -11 | `MC_ERR_NO_ID` | The game has no game ID |
| -12 | `MC_ERR_REFUSED` | `src` is not allowed |
| -13 | `MC_ERR_SMALL` | The buffer is smaller than the file (`mc_load`) |
| -14 | `MC_ERR_STALE` | The file of a read handle was replaced or deleted |
| -15 | `MC_ERR_IO` | A card command failed for another reason; should not happen. The device code is kept in Card RAM for the debugger |

## See also

- [Format](format.md)
- [Device](device.md)
- [ROM syscalls](../../rom/syscalls.md)
- [n32card](../../tools/n32card.md)
