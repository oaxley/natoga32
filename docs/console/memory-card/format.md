# Memory card format

This page gives the byte layout of a memory card image (`.n32m`): the block layout, the header, the FAT, the directory, and the rules that keep the card valid after a crash.

`n32card` is the reference implementation of this format.

## General rules

| Rule | Value |
|------|-------|
| Byte order | Little-endian for every multi-byte value |
| CRC-32 | The PNG / zlib CRC-32, the same as the cartridge. "Running CRC" means the zlib form: `crc(crc(0, a), b) = crc(0, a ‖ b)` |
| Block | 4 KiB (4,096 bytes). Block numbers are `u16`. Block 0 is the header |
| Card sizes | 16, 32, 64 or 128 MiB (4,096 to 32,768 blocks). No other size is accepted |
| Dates | Seconds since 2026-01-01 00:00 UTC, as in `IHDR`. 0 = unknown; the ROM always writes 0 |

## Block layout

```
block 0                  header
blocks 1 .. F            FAT (one u16 per block of the card)
blocks F+1 .. F+16       directory (16 blocks, 1,024 entries of 64 B)
blocks F+17 .. end       data
```

| Card | Type | Blocks | FAT blocks (F) | Directory start | Data start | Data blocks |
|------|------|--------|----------------|-----------------|------------|-------------|
| 16 MiB | 0 | 4,096 | 2 | 3 | 19 | 4,077 |
| 32 MiB | 1 | 8,192 | 4 | 5 | 21 | 8,171 |
| 64 MiB | 2 | 16,384 | 8 | 9 | 25 | 16,359 |
| 128 MiB | 3 | 32,768 | 16 | 17 | 33 | 32,735 |

## Header

The header is the first 128 bytes of block 0.
The rest of block 0 is 0.

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Magic `"N32M"` (`0x4D32334E`) |
| `+0x04` | 1 | Format version, BCD: `0x10` is version 1.0 |
| `+0x05` | 1 | Card type, 0 to 3 (table above) |
| `+0x06` | 2 | Flags: bit 0 = dirty; the other bits are 0 |
| `+0x08` | 4 | Serial number, see below |
| `+0x0C` | 2 | Total blocks (`u16`; 32,768 fits) |
| `+0x0E` | 2 | Free data blocks (a hint, rebuilt by the check) |
| `+0x10` | 2 | FAT start block (1) |
| `+0x12` | 2 | FAT block count |
| `+0x14` | 2 | Directory start block |
| `+0x16` | 2 | Directory block count (16) |
| `+0x18` | 2 | Data start block |
| `+0x1A` | 2 | Reserved (0) |
| `+0x1C` | 4 | Next sequence number (1 on a fresh card) |
| `+0x20` | 4 | Format date (set by `n32card` or `vchost`; the ROM never formats) |
| `+0x24` | 32 | Card label, UTF-8, zero padded |
| `+0x44` | 56 | Reserved (0) |
| `+0x7C` | 4 | CRC-32 of the bytes `0x00` to `0x7B` |

A header is **valid** when all of these hold:

- the magic is `"N32M"` and the version is `0x10`;
- the type is 0 to 3, and the total blocks, FAT count, directory start, directory count and data start match the type;
- the FAT start is 1 and the reserved fields are 0;
- the CRC is right.

Otherwise the card is "not formatted" (`MC_ERR_FORMAT`).

### Serial number

The serial number is 5 base62 characters: `0`-`9`, `A`-`Z`, `a`-`z` stand for 0 to 61.
Each character takes 6 bits, packed in bits 29-0, the first character in bits 29-24.
Bits 31-30 are 0.

| Serial | Value |
|--------|-------|
| `00000` | `0x0000_0000` |
| `zzzzz` | `0x3DF7_DF7D` |

The serial is chosen at format time: random, unless given.

## FAT

The FAT has one `u16` per block of the card, starting at block 1.

| Value | Meaning |
|-------|---------|
| `0x0000` | Free |
| `0xFFFF` | End of chain |
| `0xFFFE` | Reserved: the header, FAT and directory blocks (0 to data start − 1) |
| Other | The next block of the file |

Block 0 is never a data block, so 0 can mean free.
The FAT entries past the last block of the card do not exist (the FAT of each size fills its blocks exactly).

## Directory entry (64 bytes)

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 1 | State: 0 free, 1 being written, 2 valid. Other values: corrupt |
| `+0x01` | 1 | Type: 1 save, 2 replay, 3 settings, 4 user content, `0x80`-`0xFF` game-defined. 0 and 5-`0x7F` are invalid. See [File types](#file-types) |
| `+0x02` | 2 | First block (0 = empty file, size 0) |
| `+0x04` | 4 | Size in bytes |
| `+0x08` | 8 | Owner game ID |
| `+0x10` | 4 | Sequence number |
| `+0x14` | 4 | CRC-32 of the file data (`crc(0, data)`; 0 for an empty file) |
| `+0x18` | 4 | Date (0) |
| `+0x1C` | 4 | Reserved (0) |
| `+0x20` | 32 | Name, UTF-8, zero padded; 1 to 32 bytes, no byte 0 inside, case-sensitive |

A file is identified by its **key**: (owner game ID, name).
Two valid entries with the same key exist only after a crash: the higher sequence number wins, and the check frees the other one.

Each new or replaced file takes the next sequence number from the header, which then grows by 1.

A file of `size` bytes uses exactly `ceil(size / 4096)` blocks.
The bytes past the end of the file in its last block are 0 (the ROM and `n32card` write them as 0; readers ignore them).

## File types

The type says what kind of data a file holds, so that a game or a tool such as [n32card](../../tools/n32card.md) can show it to the player.
It is only a label: the card, the ROM and n32card store every type the same way, and never choose how to store or read a file from its type.
The type is not part of the key: a game cannot have two files with the same name and different types.

| Value | Name in n32card | What it holds | Examples |
|-------|-----------------|---------------|----------|
| 1 | `save` | The progress of a game | The position in a story, the items found, the levels finished |
| 2 | `replay` | A recording of a play session, to watch it again | The inputs of a race or of a fight |
| 3 | `settings` | The options of a game | Controls, sound volume, difficulty |
| 4 | `user` | Content the player made with the game | A level built in an editor, a ghost (the best lap of a racing game), a BASIC program typed with the [keyboard](../inputs.md#keyboard) |
| `0x80`-`0xFF` | the number, for example `0x80` | Anything else, with a meaning chosen by the game; another game can give the same value another meaning | A high-score table, the list of unlocked bonuses |
| 0, 5-`0x7F` | — | Invalid: the ROM and n32card refuse it, and the [check](#check) frees an entry that has it | — |

## Crash-safe write order

Every change of the card is copy-on-write and follows this order, one block write at a time:

1. the header with the dirty flag set (skipped if already set);
2. the new data blocks, in **free** blocks only (a block of a valid file is never overwritten);
3. the changed FAT blocks;
4. the directory block holding the new entry (valid, new sequence number, CRC). **This is the commit.** The new entry is always in a free entry slot, never in the old file's slot;
5. for a replace or a delete: the directory block with the old entry marked free, then the FAT blocks with its chain freed;
6. the header with the dirty flag cleared, the new free count and next sequence.

Whatever the last block write before a crash, the card mounts afterwards with either the old file or the new file valid, never neither and never a corrupt card.
The cost of a crash is at most the change being made, plus orphan blocks that the check frees.

## Check

The check runs when a card is mounted with the dirty flag set (and on `n32card check`).
It works on the FAT and the directory, then writes them back in the order above (FAT blocks, directory blocks, header):

- entries "being written", or with an invalid state, type or name, become free;
- a valid entry whose chain is broken becomes free. A chain is broken when it has a block out of the data range, a free or reserved FAT entry, a loop, a block shared with another valid entry, or a length that does not match `ceil(size / 4096)`;
- duplicate keys: the higher sequence wins, the other entry becomes free;
- every data block that no valid entry reaches becomes free;
- the free count and the next sequence (highest sequence + 1) are rebuilt, and the dirty flag is cleared.

The check never reads the file data and never checks the file CRCs (only `mc_load` does; `n32card check` also checks them).

## See also

- [Memory card](README.md)
- [Cartridge file format](../cartridge/file-format.md)
