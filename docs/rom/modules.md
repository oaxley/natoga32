# Writing a code module

This page shows how a game splits its code into a resident main program and code modules that it loads at run time with the [`load_module`](syscalls.md#load_module-0x010) syscall.
The examples come from the test game `tests/cartridge/boot/modgame.s`, `modgame_a.s`, `modgame_b.s` and `modgame.json`.

## Overview

- The **main program** is the `RSCV` chunk. The boot ROM loads it before the game starts, and it stays in memory.
- A **code module** is an asset of type `CODE`. The game loads it with `load_module`, and loading another module replaces it.
- Each section window (`.text`, `.data`, `.rodata`, `.bss`, see [Boot ROM: checks](README.md#checks)) is split into two parts:
  - the resident part, from the window start, holds the main program;
  - the overlay part, from the overlay start, holds the module that is loaded.
- Every module of a game is assembled at the same overlay starts.

## Choosing the split

The split is per game: choose an overlay start for each kind of section the modules use.

- The main program must end before the overlay start: n32pack refuses a main program that goes past it.
- The overlay part must be large enough for the largest module.
- The starts must be multiples of 4.

`modgame` uses 1 MiB of each window for the main program:

| Section | Window start | Overlay start |
|---------|--------------|---------------|
| `.text` | `0x01A0_0000` | `0x01B0_0000` |
| `.data` | `0x0140_0000` | `0x0150_0000` |
| `.rodata` | `0x0120_0000` | `0x0130_0000` |
| `.bss` | `0x0100_0000` | `0x0110_0000` |

## The manifest

The overlay starts go in the `overlay` object of the manifest, see [n32pack manifest: Overlay](../tools/n32pack/manifest.md#overlay).
Each module is an asset of type `CODE`:

```json
"overlay": {
    "text": "0x01B00000",
    "data": "0x01500000",
    "rodata": "0x01300000",
    "bss": "0x01100000"
},
"assets": [
    { "name": "MOD_A", "type": "CODE", "file": "modgame_a.rscv" },
    { "name": "MOD_B", "type": "CODE", "file": "modgame_b.rscv" }
]
```

With `overlay`, n32pack checks that the main program ends before each start and that each module starts at or after it.
Without a key for a kind, that kind is not checked: a module can then overlap the main program, and n32pack says nothing.
Give a key for every kind your modules use.

## Building

1. Assemble the main program with `--export`. It writes the global labels as `.equ` lines:

   ```bash
   n32asm modgame.s -I sdk/include -o modgame.rscv --sym modgame.sym --export modgame.inc
   ```

2. Assemble each module at the overlay starts, with `--sections`. The module includes the exported labels:

   ```bash
   n32asm modgame_a.s -I sdk/include -I . -o modgame_a.rscv \
       --sections text=0x01B00000,data=0x01500000,rodata=0x01300000,bss=0x01100000
   ```

3. Pack the cartridge:

   ```bash
   n32pack -o modgame.n32 modgame.json
   ```

Rebuild every module when the main program changes: the exported addresses may have moved.
The options are in [n32asm: Code modules](../tools/n32asm/README.md#code-modules).

## The jump table

The main program does not know the labels of a module. By convention, a module starts its `.text` with a jump table:
entry `n` is the word at `overlay text start + 4 × n`, and holds a `j` to the routine.

Module (`modgame_a.s`, without its `.bss` check):

```asm
.include "modgame.inc"          ; bump, counter, result: labels of the main program

.text
    j a_entry                   ; jump table entry 0

a_entry:
    addi sp, sp, -16
    sw ra, 12(sp)
    li a0, 1
    li t0, bump                 ; call into the main program
    jalr ra, 0(t0)
    lw ra, 12(sp)
    addi sp, sp, 16
    ret
```

Main program (`modgame.s`):

```asm
.equ OVERLAY_TEXT, MMAP_CODE + 0x0010_0000   ; overlay start of .text (modgame.json)

    li a0, MOD_A                ; asset id
    li a7, SYS_NR_LOAD_MODULE
    ecall
    bnez a0, fail               ; LD_ERR_*
    li t0, OVERLAY_TEXT         ; entry 0
    jalr ra, 0(t0)
```

- Calls between the main program and a module use `li` + `jalr`, never `jal`: its range is ±1 MiB, and the overlay may be farther.
- The main program is assembled before n32pack writes `assets.inc`, so it cannot include the asset ids. `modgame.s` writes them by hand, in the order of the manifest: the first asset is 1.

## Limits

- One module at a time: all modules load at the same addresses, and each `load_module` replaces the previous one.
- The `.bss` of the module is zeroed at each load. Nothing else is cleared: bytes of a previous, larger module stay in the overlay.
- No relocation: a module runs only at the addresses it was assembled for. A module built for other addresses can overwrite the main program; the boot ROM checks only the windows.
- Do not run module code while `load_module` runs, on any thread. See [Running module code](syscalls.md#running-module-code).
- The data of a module (`.data`, `.bss`) is lost when another module is loaded. Keep what must survive in the main program.

## See also

- [Boot ROM syscalls: load_module](syscalls.md#load_module-0x010)
- [Cartridge chunks: CODE](../console/cartridge/chunks.md#code)
- [n32pack manifest](../tools/n32pack/manifest.md)
- [n32asm](../tools/n32asm/README.md)
