# Memory card

A memory card is one image file (`.n32m`) of 16, 32, 64 or 128 MiB that holds the saves, replays, settings and user content of the games.
The card is split into 4 KiB blocks: a header, a FAT, a directory of 1,024 files, then the data blocks.
Every change follows a copy-on-write order, so a crash leaves either the old file or the new file, never a corrupt card.
The `n32card` tool formats, lists, checks and repairs cards, and imports, exports and removes files.

## Pages

| Page | Content |
|------|---------|
| [Format](format.md) | Block layout, header, serial number, FAT, directory entry, crash-safe write order, check |

## See also

- [Cartridge](../cartridge/README.md)
