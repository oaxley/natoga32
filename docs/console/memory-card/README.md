# Memory card

A memory card is one image file (`.n32m`) of 16, 32, 64 or 128 MiB that holds the saves, replays, settings and user content of the games.
The card is split into 4 KiB blocks: a header, a FAT, a directory of 1,024 files, then the data blocks.
Every change follows a copy-on-write order, so a crash leaves either the old file or the new file, never a corrupt card.
The console reads and writes the card one block at a time through the memory card device, in I/O slot 4, and DMA channel 1.
The host (`vchost`) keeps the card file and writes it back when the program asks for it (FLUSH), when the card is removed, and at quit.
The `n32card` tool formats, lists, checks and repairs cards, and imports, exports and removes files.

The device, DMA channel 1, the libvc calls, `vchost` and `n32card` are built. The boot ROM filesystem and its syscalls (the code that games call to save and load) are not built yet.

## Pages

| Page | Content |
|------|---------|
| [Format](format.md) | Block layout, header, serial number, FAT, directory entry, crash-safe write order, check |
| [Device](device.md) | Registers, page buffer, commands, error codes, CRC unit, card changes, reset, `HW_MEMCARD`, timing |

## See also

- [Cartridge](../cartridge/README.md)
- [DMA: channel 1](../dma.md#channel-1-the-memory-card)
- [libvc C API: memory card](../libvc-api.md#memory-card)
- [vchost: memory card](../../host/vchost.md#memory-card)
- [n32card](../../tools/n32card.md)
