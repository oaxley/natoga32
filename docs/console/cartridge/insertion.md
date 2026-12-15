# Cartridge insertion

This page explains how a cartridge enters the console: how the host inserts and ejects it, what the device checks at reset, and what happens with no cartridge or an invalid one.

The functions are in the [libvc C API](../libvc-api.md#rom-and-cartridge-loading).
The registers the program reads are in [Console view](console-view.md).

## Insert and eject

The host gives a file to the console with `vc_loadCartridgeFile` or `vc_loadCartridgeData`.
It asks to remove the cartridge with `vc_ejectCartridge`.
These calls do not change the console at once: the change is kept aside until the next `vc_reset`.

| Step | What happens |
|------|--------------|
| `vc_loadCartridgeFile` / `vc_loadCartridgeData` | The file is stored as pending. It is not checked. A call replaces the previous pending file |
| `vc_ejectCartridge` | The pending change becomes "no cartridge" |
| `vc_reset` | The pending change is applied, then the device checks the file and sets its state |

Until the reset:

- CH, CW and the registers show the cartridge of the last reset, and a running game is not disturbed;
- `vc_cartridgeRead8` and `vc_getCartridgeSize` show that same cartridge.

Without a new call, a reset keeps the cartridge that is already inserted and checks it again.
`vc_shutdown` drops the cartridge, inserted or pending.

The load calls fail only when the console is not initialized, the file cannot be read or is empty, or the data pointer is null or the size is 0.
A file that is not a cartridge is accepted by them.
The check at reset reports it.

## What the device checks

At each reset the memory is cleared, then the device checks the file and sets its state: status, valid, `INDX` count. Nothing is copied into memory, and every thread loses its asset selection.
The header checks come first, in the order of the table (1, 2, 3, 13, 4). Then the chunks are checked one by one, and the first bad chunk gives the code. A truncated `IHDR` or `INDX` gives 10 before 6 or 8. See [Console view](console-view.md#error-codes):

| Checked | Error |
|---------|-------|
| File of at least 16 bytes, magic `7F 4E 33 32` | 1 |
| Format version `0x10` | 2 |
| CRC-32 of the header | 3 |
| Header flags: reserved bits, mode 0 to 3, mode bit | 13 |
| Size in the header equal to the file size, at most 256 MiB | 4 |
| `IHDR` first, length 64, valid fields (regions, reserved fields, save RAM = 0, RISC-V entry in `.text`; the game ID at `+0x38` may be any value) | 5 |
| CRC-32 of `IHDR` | 6 |
| `INDX` second, length a multiple of 16 | 7 |
| CRC-32 of `INDX` | 8 |
| At most 4,091 `INDX` entries | 9 |
| Every chunk fits in the file, `IEND` last and empty, nothing after it | 10 |
| Valid chunk names, no unknown critical chunk (`MCRD` is a known critical chunk) | 11 |
| `INDX` has one correct entry for each chunk (type, id, flags, offset, length) | 12 |

The first error stops the check.
The comparison with `INDX` (12) is made last, when the walk reaches `IEND`.

## What the device does not check

- The CRC-32 of the chunks other than `IHDR` and `INDX`.
- The content of `RSCV`, of the asset chunks, of `MCRD` and of `dSYM`. See [Chunks](chunks.md).
- The game ID in `IHDR` (`+0x38`): any value is accepted.
- The reserved byte `+0x05` of the file header.
- That a chunk such as `RSCV` is present, or that the boot flags of `INDX` are set.
- The minimum boot ROM version and the regions of `IHDR`. The boot ROM compares the minimum version with its own; nothing checks the regions.
- The meaning of the graphics mode in the flags.

`n32pack` checks the CRC and the content of the chunks when it builds the cartridge.
The window shows only the data of an asset, not the chunk header and CRC: a program cannot check a chunk CRC itself.

## No cartridge, or an invalid one

The values of `CART_STATUS` for the three cases are in [Console view](console-view.md#registers).
CH and CW in each case:

- No cartridge: CH reads 0, `CART_INDX_COUNT` is 0, and a selection with bit 31 faults, so every CW load faults.
- Invalid cartridge: the same, with the error code in `CART_STATUS`.
- Valid cartridge: CH shows the header, `IHDR` and `INDX`, and CW shows the selected asset.

An invalid cartridge is not an error of the console: the state stays Ready, and the CPU starts as usual.
Only the status register tells the program.

The boot ROM reads `CART_STATUS` at reset. With no cartridge or an invalid one, it shows a stop screen after its splash. With a valid one, it checks and loads the game.
See [Boot ROM: cartridge checks](../../rom/README.md#cartridge-checks).

## Host access

The host does not use CW and does not change the asset selection of the threads.
It reads the file by absolute offset with `vc_cartridgeRead8(console, offset)`.
The call works for a valid and for an invalid cartridge, and returns 0 past the end of the file or with no cartridge.

The registers are not in memory, so `vc_memRead32` does not reach them.
`vc_getCartridgeStatus` and `vc_getCartridgeAssetCount` return the values of `CART_STATUS` and `CART_INDX_COUNT`.
For example, `vc_cartcheck` in the tests resets the console and prints them.

## Not built

Nothing checks the regions of `IHDR`.

## See also

- [Cartridge](README.md)
- [Console view](console-view.md)
- [File format](file-format.md)
- [libvc C API](../libvc-api.md)
- [vchost](../../host/vchost.md)
- [Boot ROM](../../rom/README.md)
