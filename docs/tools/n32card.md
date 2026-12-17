# n32card

This page says what n32card is, how to build it, its commands, its exit codes, and gives examples.

n32card is the memory card tool of NATOGA32, written in Go (`tools/n32card`).
It formats, lists, checks and repairs memory card images (`.n32m`), and imports, exports and removes files on them.
It is the reference implementation of the [memory card format](../console/memory-card/format.md).

## Build

```bash
cd tools/n32card
go build -o n32card .
```

The CMake build does this too (target `vc_n32card`, output `build/n32card`), see [Building](../overview/building.md).

## Usage

```text
n32card format <file> --size 16|32|64|128 [--serial XXXXX] [--label TEXT] [--date N]
n32card ls <file>
n32card check <file> [--fix]
n32card import <file> <game-id> <name> <type> <in>
n32card export <file> <game-id> <name> <out>
n32card rm <file> <game-id> <name>
```

- The command comes first. The options can come before or after the other arguments, as `--name value`, `--name=value` or with one dash.
- `<game-id>` is `0x` and exactly 16 hex digits, the `game_id` of the [cartridge manifest](n32pack/manifest.md#memory-card-fields).
- `<name>` is the file name on the card: 1 to 32 bytes, no byte 0. A game ID and a name identify one file.
- `<type>` says what kind of data the file holds. It is a name or its number:
  - `save` (1): the progress of a game;
  - `replay` (2): a recording of a play session;
  - `settings` (3): the options of a game;
  - `user` (4): content the player made, such as a level built in an editor;
  - a number `0x80` to `0xFF`: a type whose meaning the game chooses, such as a high-score table.

  The type is only a label: n32card stores and reads every type the same way. `ls` prints the name, or the number for a game-defined type. See [File types](../console/memory-card/format.md#file-types).

## Commands

| Command | What it does |
|---------|--------------|
| `format` | Writes a blank card of `--size` MiB to `<file>`, replacing it. `--serial`: 5 characters `0-9`, `A-Z`, `a-z`; random if absent. `--label`: at most 32 bytes of UTF-8, no byte 0; empty if absent. `--date`: seconds since 2026-01-01 00:00 UTC; now if absent |
| `ls` | Prints the card (size, serial, label, date, `(dirty)` when the dirty flag is set), the free data blocks and the next sequence number, then one line per file: game ID, type, size, sequence, CRC, name |
| `check` | Applies the [check](../console/memory-card/format.md#check) and also checks the CRC of each file. Prints one line per problem, nothing when the card is clean. With `--fix`, repairs the card (FAT, directory, header) and writes it back if it changed; CRC mismatches are reported, not repaired |
| `import` | Reads the file `<in>` and writes it on the card, in the [crash-safe order](../console/memory-card/format.md#crash-safe-write-order). A file with the same game ID and name is replaced |
| `export` | Reads a file of the card, checks its CRC, and writes it to `<out>` |
| `rm` | Removes a file of the card |

- Every command that reads a card first checks its header and its size. A card that fails gives `n32card: <file>: card not formatted: <reason>`.
- Each file is written through a temporary file in the same directory, synced, then renamed over the target: a failure leaves the old file.
- `format` with `--date 0` gives the same bytes as `vc_formatMemcardImage` with the same serial and label, see [libvc C API](../console/libvc-api.md#memory-card).

## Exit codes

| Code | Case |
|------|------|
| 0 | Success. `check` found no problem, or `check --fix` left none |
| 1 | An error, printed as `n32card: <message>` on the standard error: a file that cannot be read or written, a card not formatted, a bad game ID, type, name, serial, label or size, a file not found, a card or directory full, a CRC mismatch on `export`. Also `check` that found problems, and `check --fix` with problems left (CRC mismatches) |
| 2 | A bad command line: no command, an unknown command or option, a missing `--size` or option value, a wrong number of arguments. The usage goes to the standard error |

## Examples

```bash
$ n32card format saves.n32m --size 16 --serial AB12z --label "MY CARD" --date 0
$ n32card import saves.n32m 0x0123456789ABCDEF slot1 save slot1.bin
$ n32card ls saves.n32m
card 16 MiB, serial AB12z, label "MY CARD", date 0
4076 of 4077 data blocks free, next sequence 2
0x0123456789abcdef save              5 seq 1      crc 3610a686 slot1
$ n32card check saves.n32m
$ n32card export saves.n32m 0x0123456789ABCDEF slot1 copy.bin
$ n32card rm saves.n32m 0x0123456789ABCDEF slot1
$ n32card export saves.n32m 0x0123456789ABCDEF slot1 copy.bin
n32card: file not found: 0x0123456789abcdef "slot1"
```

The card is then ready for `vchost --memcard saves.n32m`, see [vchost: memory card](../host/vchost.md#memory-card).

## Tests

```bash
(cd tools/n32card && go test ./...)
```

`ctest` also formats two cards with n32card and checks that `vc_formatMemcardImage` gives the same bytes.

## See also

- [Memory card](../console/memory-card/README.md)
- [Memory card format](../console/memory-card/format.md)
- [n32pack](n32pack/README.md)
- [vchost](../host/vchost.md)
