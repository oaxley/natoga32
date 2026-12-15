# n32pack manifest

This page describes the JSON manifest that n32pack reads, every field with its type, default and limits, the `assets.inc` file, and a full example.

The manifest is one JSON object.
An unknown field is an error, and so is any data after the object.
Field names are written in lowercase, as below.
Every path in it is relative to the directory of the manifest (an absolute path is used as it is).

## Game fields

| Field | Type | Required | Default | Rule |
|-------|------|----------|---------|------|
| `name` | string | yes | | Game name, 1 to 32 bytes of valid UTF-8. |
| `version` | string | no | `"1.00"` | `M.mm`: 1 or 2 digits, a dot, 2 digits. Stored in BCD: `"1.00"` is `0x0100`, `"12.34"` is `0x1234`. |
| `min_rom` | string | no | `"0.1"` | `major.minor`: two decimal numbers, each 0 to 255. |
| `regions` | array of strings | yes | | At least one of `"americas"`, `"europe"`, `"asia"`. |
| `languages` | array of strings | no | `[]` | `"english"` is the only value. The array may be empty. |
| `date` | string | no | the time of the run | RFC 3339, for example `"2026-11-18T00:00:00Z"`. Not before `2026-01-01T00:00:00Z`. |
| `graphics_mode` | integer | no | absent | 0 to 3. Absent means the game has no requirement. |
| `rscv` | string | yes | | Path of the `RSCV` chunk file, written by `n32asm -f rscv`. |
| `dsym` | string | no | none | Path of the `dSYM` chunk file, written by `n32asm --sym`. |
| `entry` | string | no | the first `.text` section | The RISC-V entry point, see below. |
| `overlay` | object | no | none | The overlay starts of the code modules, see [Overlay](#overlay). |
| `game_id` | string | no | 0 (no ID, with a warning) | The game ID: `0x` and exactly 16 hex digits, any case, not 0. See [Memory card fields](#memory-card-fields). |
| `memcard_read` | array of strings | no | `[]` | Up to 16 game IDs whose card files the game reads. See [Memory card fields](#memory-card-fields). |
| `assets` | array of objects | no | `[]` | The asset chunks, see [Assets](#assets). |

How the fields reach the cartridge:

| Field | Where it goes |
|-------|---------------|
| `name` | [IHDR](../../console/cartridge/file-format.md#ihdr) game name at `+0x18`, padded with zeros. |
| `version` | IHDR game version at `+0x00`. |
| `min_rom` | IHDR minimum boot ROM version at `+0x02` (major) and `+0x03` (minor). |
| `regions` | IHDR regions at `+0x04`: bit 0 `americas`, bit 1 `europe`, bit 2 `asia`. |
| `languages` | IHDR languages at `+0x06`: bit 0 `english`. |
| `date` | IHDR creation date at `+0x08`: seconds since 2026-01-01 00:00 UTC. |
| `entry` | IHDR RISC-V entry point at `+0x0C`. |
| `graphics_mode` | Flags of the [file header](../../console/cartridge/file-format.md#file-header-16-bytes): the mode in bits 0-2, and bit 3 set. Without the field, the flags are 0. |
| `rscv` | The `RSCV` chunk, copied as it is. |
| `dsym` | The `dSYM` chunk, copied as it is. |
| `game_id` | IHDR game ID at `+0x38`, a little-endian `u64`. Without the field, 0. |
| `memcard_read` | The `MCRD` chunk, after the assets and before `dSYM`. No chunk when the list is empty or absent. |

Notes:

- `date`: a time zone offset is accepted: `Z`, or `+hh:mm` / `-hh:mm` with `hh` 00 to 23 and `mm` 00 to 59. Other offsets (`+24:00`, `+0100`) and a date without an offset give `date must be RFC 3339`. A date more than 2^32 - 1 seconds after 2026-01-01 is refused.
  Without `date`, n32pack uses the current time, so two runs do not give the same file.
- The console does not use the version, the minimum ROM version, the languages, the date or the graphics mode.
- `entry` has three forms:
  - absent: the load address of the first `.text` section of the `RSCV` chunk;
  - `"0x…"` (or `"0X…"`): an address in hexadecimal, up to 32 bits;
  - anything else: a label, looked up in the `dSYM` chunk. The `dsym` field is then required.
- The entry point must be 4-byte aligned and inside a `.text` section. A label of another section is refused.

### Overlay

`overlay` splits each section window into a resident part (the main program) and an overlay part (the code modules, see [Writing a code module](../../rom/modules.md)):

```json
"overlay": { "text": "0x01B00000", "data": "0x01500000", "rodata": "0x01300000", "bss": "0x01100000" }
```

- The keys are `text`, `data`, `rodata` and `bss`, each optional. Another key is refused.
- Each value is a string `"0x…"`, a multiple of 4, inside the window of its section.
- Every section of `RSCV` must end at or before the overlay start of its kind. A section of size 0 never fails.
- Every section of a `CODE` asset must start at or after the overlay start of its kind.
- Kinds without a key are not checked.
- The overlay goes nowhere in the cartridge: the boot ROM does not know it.

### Memory card fields

The game ID identifies the game's files on the [memory card](../../console/memory-card/README.md).
A game writes only its own files, and reads its own files and those of the games listed in `memcard_read`.

- `game_id`: `"0x"` followed by exactly 16 hexadecimal digits, upper or lower case, for example `"0x0123456789ABCDEF"`. 0 is refused.
  Make one once with `n32pack --new-game-id`, paste it into the manifest, and keep it across builds and versions of the game: a new ID loses access to the old saves.
  n32pack never writes the manifest.
- Without `game_id`, the ID is 0 and the game can't use the memory card. `n32pack -o` then prints `n32pack: warning: no game_id: ...` on stderr; the cartridge is still built.
- `memcard_read`: a list of game IDs in the same form, written in that order to the [`MCRD` chunk](../../console/cartridge/chunks.md#mcrd). n32pack refuses an ID of 0, the same ID twice (in any case), the game's own ID, more than 16 IDs, and a non-empty list without `game_id`.

```json
"game_id": "0x0123456789ABCDEF",
"memcard_read": ["0x1111111111111111", "0x2222222222222222"]
```

## Assets

Each element of `assets` is an object:

| Field | Type | Required | Default | Rule |
|-------|------|----------|---------|------|
| `name` | string | yes | | `[A-Z][A-Z0-9_]*`, unique in the manifest. It becomes `ASSET_<name>` in `assets.inc`. |
| `type` | string | yes | | One of the 15 asset chunk types: `TILS` `TMAP` `TPAL` `TMAT` `SPRS` `SOAM` `SPAL` `SMAT` `FNTS` `FPAL` `ATRK` `AIFM` `APCM` `MPUC` `CODE`. An `ATRK` asset made from a `.mod` file is converted to an `N32T` track; an `APCM` asset made from a mono 8 or 16-bit `.wav` file is converted to an `N32S` sample. An `AIFM` asset must be an `N32F` FM patch: `n32pack` checks its magic, version, every field range and the macros that follow the patch, then copies it as it is. Other files are copied as they are. See [Audio assets](#audio-assets). |
| `slot` | integer | no | `0` | 0 to 65535 (u16). |
| `format` | integer | no | `0` | 0 to 255 (u8). |
| `count` | integer | no | `0` | 0 to 65535 (u16). |
| `file` | string | yes | | Path of the payload file. An empty file is allowed. |
| `boot` | boolean | no | `false` | `true` sets the boot flag of the `INDX` entry. |
| `pan` | string | no | `"soft"` | `ATRK` from a `.mod` file only: `"soft"` pans the channels 64 / 192, `"amiga"` pans them 0 / 256. |

- The file holds only the payload.
  n32pack writes the 8-byte header (slot, format, count) before it, see [Asset chunks](../../console/cartridge/chunks.md#asset-chunks).
- The meaning of `slot`, `format`, `count` is free for the game. The payload is reserved, except for `MPUC`, `CODE` and the audio assets, see below.
- The asset files are read only when the cartridge is written (`-o`), not for `-inc`.
- The order of the array is the order of the chunks, and it gives the asset ids.

There can be at most 4,090 assets without `dsym`, and 4,089 with it: `INDX` holds 4,091 entries, and `RSCV` and `dSYM` use some of them.

### Audio assets

The audio assets hold data for the [audio chip](../../console/audio.md); see [Chunks: audio assets](../../console/cartridge/chunks.md#audio-assets).
n32pack converts or checks them by type and by file extension (in any case):

| Type | File | What n32pack does |
|------|------|-------------------|
| `ATRK` | `.mod` | Converts it to an `N32T` track, see below |
| `ATRK` | other | Copies it as it is: it must be an `N32T` track, the chip checks it at play |
| `AIFM` | any | Checks an `N32F` FM patch: magic, version, every field range, reserved bytes 0 and the macros. Then copies it as it is |
| `APCM` | `.wav` | Converts it to an `N32S` sample, see below |
| `APCM` | other | Copies it as it is: it must be an `N32S` sample, the chip checks it at key on |

**`.mod` to `N32T`.**

- The file must be a 31-instrument MOD with the signature `M.K.`, `M!K!`, `4CHN`, `FLT4`, `6CHN` or `8CHN`. Any other is refused: `MOD signature "…" not supported`.
- The track uses the Amiga period mode (PAL clock, 3,546,895 Hz, as ProTracker 2.3D: see the pitch modes in the [audio page](../../console/audio.md)), with 4, 6 or 8 sample channels, no FM channel, and patterns of 64 rows. Only the patterns the song plays are kept.
- Each instrument becomes an 8-bit `N32S` sample with its volume, finetune and loop. A loop of 2 words or less becomes no loop; a loop past the end is cut to the end. A truncated sample reads as silence past the end of the file.
- The `Dxx` parameter, decimal in ProTracker, is stored in binary. `E8x` becomes the marker effect `0x1F`.
- The channels are panned left, right, right, left (repeated for 6 and 8 channels). The `pan` field gives the level: `"soft"` (64 / 192, the default) or `"amiga"` (0 / 256).
- The song length must be 1 to 128, the order entries below 128, the instruments 0 to 31, and the converted track at most 1 MiB.

**`.wav` to `N32S`.**

- PCM only, mono, 8 or 16 bits, rate 1 to 192,000 Hz. A stereo file, a compressed format or another sample size is refused.
- The sample has the rate of the file at base note 48 (C-4), volume 64, no loop and no macro. 8-bit frames are turned from unsigned to signed.
- The converted sample must fit in 1 MiB.

### MPUC assets

An `MPUC` asset is an MPU program: its file is the output of `n32mpu -f mpuc`.
A cartridge can hold any number of them; the game tells them apart by their `ASSET_<name>` id.
n32pack checks:

- `slot`, `format` and `count` are 0.
- The file is a list of sections in the `RSCV` format: a 12-byte header (kind, 3 reserved bytes at 0, load address, size), then the data padded to 4 bytes.
- The kind is `0x01` (P), `0x02` (X) or `0x03` (Y).
- Each section is whole words (8 bytes in P, 4 in X and Y) inside its memory, at its DMA device offset: P `0x0_0000`-`0x0_7FFF`, X `0x1_0000`-`0x1_FFFF`, Y `0x2_0000`-`0x2_FFFF`.
- No two sections of the same memory overlap.

`boot: true` marks the program for the boot loader, which loads it into the MPU before the game starts.
Only `MPUC` entries with the boot flag are loaded by the boot loader; for the other kinds the flag is set in `INDX` but currently ignored.

### CODE assets

A `CODE` asset is a code module: its file is the output of `n32asm -f rscv`, usually with `--sections`.
n32pack checks:

- `slot`, `format` and `count` are 0, and `boot` is false.
- The file is a list of sections in the `RSCV` format, with kinds 1 to 4 (`.text`, `.data`, `.rodata`, `.bss`). A module with no `.text` is accepted.
- Each section lies inside its window, and no two sections overlap.
- With an `overlay`, each section starts at or after the overlay start of its kind.

n32pack does not check that two modules agree with each other: they all load at the same addresses, and each one replaces the previous one.

## assets.inc

`-inc` writes one `.equ` line per asset, after one comment line.
The number is the id of the asset in `INDX`: the first asset is 1, because `RSCV` is 0.

```
# assets.inc (generated by n32pack from hello.json, do not edit)
.equ ASSET_LEVEL1_TILES, 1
```

- The comment line has the file name of the manifest as given on the command line, without its directory.
- With no asset, the file only has the comment line.
- The file is plain n32asm source: include it with `.include "assets.inc"`.
  The `#` comment and the `.equ` with a decimal number are accepted by n32asm, see [Syntax](../n32asm/syntax.md#data-directives).
- The ids do not depend on the `dsym` or `memcard_read` fields: `MCRD` and `dSYM` come after the assets.

A game writes the id to `CART_ASSET` to read the asset in the window, and finds its `INDX` entry in the Cartridge Header zone, see [Console view](../../console/cartridge/console-view.md).

## Example

This is the manifest of the sample cartridge, `tests/cartridge/hello.json`:

```json
{
    "name": "Hello",
    "date": "2026-11-18T00:00:00Z",
    "regions": ["americas", "europe", "asia"],
    "languages": ["english"],
    "graphics_mode": 1,
    "rscv": "hello.rscv",
    "dsym": "hello.sym",
    "entry": "main",
    "assets": [
        {
            "name": "LEVEL1_TILES",
            "type": "TILS",
            "slot": 0,
            "format": 4,
            "count": 1,
            "file": "level1.tiles",
            "boot": true
        }
    ]
}
```

- `version` and `min_rom` are absent: the defaults `"1.00"` and `"0.1"` apply.
- `date` is fixed, so the cartridge is always the same bytes.
- `graphics_mode` 1 gives the header flags `0x0009`.
- `entry` is the label `main`, found in `hello.sym`.
- The cartridge has 3 chunks in `INDX`: `RSCV` (id 0), `TILS` (id 1, boot flag, ignored by the boot loader for now) and `dSYM` (id 2).
  The [file format](../../console/cartridge/file-format.md#file-header-16-bytes) page shows the first 16 bytes of the result.

The commands that build it are on the [n32pack](README.md#workflow) page.

## Errors

Some messages, as n32pack prints them (`n32pack: <file>: <message>`):

| Cause | Message |
|-------|---------|
| Unknown field | `json: unknown field "foo"` |
| Name too long or empty | `name must be 1 to 32 bytes of UTF-8` |
| Bad version | `version must look like 1.00` |
| Bad minimum ROM | `min_rom must look like 0.1` |
| No region | `regions: at least one region` |
| Unknown region or language | `regions: unknown region "x"`, `languages: unknown language "x"` |
| Bad date | `date must be RFC 3339`, `date is before 2026-01-01`, `date is too far in the future` |
| Bad graphics mode | `graphics_mode must be 0 to 3` |
| No `rscv` | `rscv is required` |
| Bad asset name | `asset name "x" must match [A-Z][A-Z0-9_]*` |
| Same asset name twice | `duplicate asset name "X"` |
| Unknown asset type | `asset "X": unknown type "Y"` |
| No asset file | `asset "X": file is required` |
| Asset number out of range or not an integer, for example `count` 70000 | `asset "X": count must be an integer from 0 to 65535` (`format`: 0 to 255) |
| Wrong JSON type | `version must be a string`, `regions must be a list of strings`, `assets must be a list of objects`, `asset "X": boot must be true or false`. An asset without a usable name is named by its index: `assets[1]: slot must be ...` |
| Not an object | `the manifest must be a JSON object` |
| Label without `dsym` | `entry "main": no dsym file given` |
| Unknown label | `entry "x": unknown symbol` |
| Bad entry point | `entry 0x... is not 4-byte aligned`, `entry 0x... is not in a .text section` |
| Bad overlay | `overlay text "x" must be a hexadecimal address "0x…"`, `overlay text 0x... is not 4-byte aligned`, `overlay text 0x... is outside the .text window ...`, `json: unknown field "code"` |
| Main program in the overlay | `RSCV: section 0 ends past its overlay start 0x...` |
| Module below the overlay | `CODE: section 0 (.text at 0x...) starts before its overlay start 0x...` |
| Bad game ID | `game_id must be 0x and 16 hex digits`, `game_id must not be 0`, `game_id must be a string` |
| Bad read list | `memcard_read needs a game_id`, `memcard_read: at most 16 game IDs`, `memcard_read[1] must be 0x and 16 hex digits`, `memcard_read[0] must not be 0`, `memcard_read[0] is the game's own ID`, `memcard_read[1]: duplicate game ID 0x...`, `memcard_read must be a list of strings` |
| Bad `CODE` entry | `asset "X": CODE asset: slot, format and count must be 0`, `asset "X": CODE asset: boot must be false` |

## See also

- [n32pack](README.md)
- [Cartridge file format](../../console/cartridge/file-format.md)
- [Cartridge chunks](../../console/cartridge/chunks.md)
- [Console view](../../console/cartridge/console-view.md)
- [n32asm output formats](../n32asm/output-formats.md)
