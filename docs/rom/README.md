# Boot ROM

This page describes what the boot ROM does: the boot sequence, the splash, the stop screens, the crash screen, the ROM header, the ROM RAM it uses, and how it is built.
The syscalls are in [Boot ROM syscalls](syscalls.md). Code modules are in [Writing a code module](modules.md).

## Overview

The boot ROM is the program the console runs at reset, in M mode.
It is written in assembly and assembled by `n32asm` into `rombios.sys`. `vchost` loads that file at `0x0000_0000`.
The console starts thread 0 at `0x0000_0100`, the entry point of the ROM.

The ROM has three jobs:

1. **Boot**: show a splash with a jingle, check the cartridge, load the game program (`RSCV`) and the boot MPU programs (`MPUC`), then start the game in U mode.
2. **Syscalls**: after the start, the ROM runs only when the game calls it with `ecall`. See [Boot ROM syscalls](syscalls.md).
3. **Traps**: every other trap is fatal. The ROM shows a crash screen and stops.

| Property | Value |
|----------|-------|
| Sources | `rom/boot.s`, `rom/screen.s`, `rom/trap.s`, `rom/loader.s`, `rom/rom.inc` |
| Output | `rombios.sys`, assembled with `n32asm -f rom` |
| Version | 1.0 |
| Entry point | `0x0000_0100` |
| Threads used | Thread 0 at boot; any thread that calls a syscall or traps |
| Memory written | Framebuffer A, Audio RAM (the jingle, cleared before the game starts), the ROM RAM, the game sections, the MPU memories |

| File | Content |
|------|---------|
| [`rom/boot.s`](../../rom/boot.s) | The ROM header, the entry point, the boot sequence and the splash loop. It includes the other files |
| [`rom/screen.s`](../../rom/screen.s) | Fill, logo, fade, text, the stop screens, the crash screen, the jingle start and stop |
| [`rom/trap.s`](../../rom/trap.s) | The trap handler, the crash path, the syscall dispatch, `sys_info`, the game memory access, the loader lock |
| [`rom/loader.s`](../../rom/loader.s) | The `RSCV` checks and load, the game entry, the `MPUC` checks and copy, `load_mpuc`, the `CODE` checks and copy, `load_module` |
| [`rom/rom.inc`](../../rom/rom.inc) | The names used only by the ROM: header offsets, ROM RAM layout, colours, screen positions |

The hardware addresses come from `sdk/include/n32hw.inc`, see [n32hwgen](../tools/n32hwgen.md).
The syscall numbers, the error codes and the `sys_info` offsets come from `sdk/include/n32sys.inc`, shared with games.

## Boot sequence

At reset, thread 0 runs the ROM in M at `0x0000_0100`. Threads 1 to 7 are Free.
The ROM runs these steps:

1. It writes the address of its trap handler in `mtvec`, clears `mscratch` (thread 0 runs in M, see [Trap handler](#trap-handler)) and sets `sp` to `0x0020_1000`, the top of the kernel stack of thread 0.
2. It writes "booting" in the ROM state.
3. It fills Framebuffer A with the navy background and draws the version line (see [Splash](#splash)).
4. It starts the jingle (see [Jingle](#jingle)).
5. It reads `CART_STATUS` and checks the minimum boot ROM version (see [Cartridge checks](#cartridge-checks)).
6. If the cartridge is accepted, it checks the sections of the game program, before any copy (see [Game program](#game-program)).
7. It runs the splash loop, one step per frame. During the loop it copies the game program, one DMA transfer per frame.
8. When the splash ends, it checks and copies the boot MPU programs (see [Boot MPU programs](#boot-mpu-programs)).
9. If anything failed, it shows a stop screen (see [Stop screens](#stop-screens)) and never ends.
10. Otherwise it starts the game (see [Game entry](#game-entry)).

Steps 2 to 6 run in frame 0, before the first vblank.

## Splash

The splash shows the logo with a fade-in, and the version line at the bottom left.

| Item | Position (pixels) | Size | Colour (RGB565) |
|------|-------------------|------|-----------------|
| Background | whole screen | 640 x 384 | navy `(8, 10, 24)`, rounded to `0x0843` |
| Logo | `(40, 60)` | 560 x 205 | fades from the background to white `0xFFFF` |
| Version line | `(8, 368)` | 8 x 8 per character | `0xCE5A`, a light grey |

The version line is `ROM <major>.<minor> <name>`, built from the [ROM header](#rom-header), for example `ROM 1.0 NATOGA32`.
It uses the 8x8 font at its own size.
`0x0843` is red 1, green 2, blue 3 in 5-6-5 bits.
The logo and the font are converted at build time, see [ROM assets](assets.md).

### Splash loop

The splash loop runs one step per frame.
Each step starts with `sleep.t` on `HW_VBLANK` (`0x8000_0001`), so the frame count goes up by one at each vblank:

1. If the game program is still loading, the ROM starts the next DMA transfer and does not wait for it, so the copy runs while the logo is drawn.
2. It runs the fade step for this frame.
3. It reads the skip inputs (see [Skip](#skip)).
4. If a transfer was started in 1, it sleeps on `HW_DMA0` until channel 0 is idle, then checks whether the load is done.

The splash ends:

- at frame 180 (3 s at 60 fps), if no skip was pressed and the load is done;
- when the load is done, if it ends after frame 180;
- at the first frame where a skip is seen, once the load is done.

With no game to load (no cartridge, a cartridge refused by the device or by the checks of frame 0), a skip ends the splash at once.

### Logo fade-in

The logo has 16 grey levels (0 to 15) and 4 bits per pixel.
The ROM turns a level into a colour with a table of 16 colours, and builds a new table at each fade step.

- There are 15 steps, numbered 1 to 15. Each step lasts 6 frames, so the fade covers frames 1 to 90 (1.5 s).
- In frame `f`, the step is `s = (f - 1) / 6 + 1`.
- The first frame of a step builds the tables and draws the top 103 rows of the logo. The second frame draws the other 102 rows. The four other frames draw nothing.
  The logo is drawn in two parts because the whole logo does not fit in one frame next to a load transfer.
- At step `s`, level `v` has this colour, with integer divisions:
  `R5 = 1 + 30 * v * s / 225`, `G6 = 2 + 61 * v * s / 225`, `B5 = 3 + 28 * v * s / 225`.
- Level 0 is always the background colour `(1, 2, 3)` in 5-6-5 bits, which is `0x0843`.
- Level 15 at step 15 is `(31, 63, 31)`, which is white.

For each step the ROM also builds a table of 256 words, one for each byte of the logo.
A word holds the two pixels of the byte, so the logo is drawn with one table lookup per 2 pixels.
Both tables are in the [ROM RAM scratch](#rom-ram).

After frame 90 the logo stays at full white until the splash ends.

### Skip

These inputs end the splash early:

| Device | Input | Register and bit |
|--------|-------|------------------|
| Any of the 4 pads | Start | `PAD_BUTTONS` bit 14 |
| Any of the 4 pads | A | `PAD_BUTTONS` bit 4 |
| Keyboard | Enter (key position 40) | `KEY_HELD1` bit 8 |
| Keyboard | Space (key position 44) | `KEY_HELD1` bit 12 |

The registers are in [Inputs](../console/inputs.md).

- The inputs are read from frame 1, after the first vblank latch. A press made before the first vblank is latched by it, so it is seen in frame 1.
- A press is remembered: the input can be released before the splash ends.
- A press during the load takes effect once the load is done.

### Jingle

The jingle is an `N32T` FM track stored in the ROM.
The audio chip plays it on player 0; the ROM has no tracker of its own.

1. In frame 0, the ROM copies the track from the ROM to Audio RAM offset 0 with DMA channel 3, then writes `PLAY_TRACK` = 0, `PLAY_ORDER` = 0 and `PLAY_CTL` = 1 (play) on player 0.
2. The track has no loop, so it ends by itself. The ROM ignores `HW_AUDIO0`.
3. A stop screen writes `PLAY_CTL` = 2 (stop) on player 0. Stop is harmless if the track has already ended. Stop cuts and frees the voices of the player.
4. Before the game starts, the ROM stops player 0, then clears the Audio RAM bytes of the track with DMA channel 3, from the zero block of the ROM RAM, in 4 KiB steps. The game finds Audio RAM all 0.

The length of the copy is the track length at `+0x1C` of the track.
The clear covers that length rounded up to 4 KiB.
See [Audio: players](../console/audio.md#players) and [ROM assets: jingle](assets.md#jingle).

## Cartridge checks

The [cartridge device](../console/cartridge/insertion.md) has already checked the file at reset.
In frame 0 the ROM reads `CART_STATUS` (`0x0800_A004`):

| `CART_STATUS` | Result |
|---------------|--------|
| 0 (no cartridge) | Insert screen after the splash |
| `1 \| (err << 8)` (refused by the device) | Device error screen with `err` after the splash |
| 3 (valid) | The ROM goes on |

With a valid cartridge, the ROM compares the minimum boot ROM version of `IHDR` (`+0x02` major and `+0x03` minor, at `0x0022_0012` and `0x0022_0013`) with its own version from the [ROM header](#rom-header).
The game is refused if its `(major, minor)` is greater: "boot ROM too old" screen after the splash.

The ROM does not check the regions of `IHDR`.

## Game program

The game program is the `RSCV` chunk, asset 0. Its format is in [Chunks: RSCV](../console/cartridge/chunks.md#rscv).

### Checks

In frame 0, before any copy, the ROM checks:

1. `INDX` entry 0 (at `0x0022_0050`) has the type `RSCV`. Otherwise: "no game program" screen.
2. Each section, read through the cartridge window (`CART_ASSET` = `0x8000_0000`, asset 0):
   - the kind is 1 to 4, the flags byte and the reserved bytes are 0;
   - `[load, load + size)` is inside the window of its kind (table below), with no 32-bit overflow;
   - the data, padded to 4 bytes, does not run past the end of the asset.
3. The sections fill the asset exactly: the last section ends at the asset length.
4. There is at least one `.text` section.

Any failure gives the "bad game program" screen after the splash, and nothing is copied.

| Kind | Section | Window |
|------|---------|--------|
| 1 | `.text` | `0x01A0_0000` to `0x01FF_FFFF` |
| 2 | `.data` | `0x0140_0000` to `0x019F_FFFF` |
| 3 | `.rodata` | `0x0120_0000` to `0x013F_FFFF` |
| 4 | `.bss` | `0x0100_0000` to `0x011F_FFFF` |

The ROM does not check overlaps between sections: `n32pack` does.

### Load

The ROM copies the sections in order with DMA channel 0, during the splash loop:

- kinds 1 to 3: `SRC` = 0 (asset 0), `SRC_OFFSET` = the offset of the section data in the asset, `DST` = the load address, in transfers of at most 512 KiB, one transfer per frame. A 512 KiB transfer takes about 131,000 cycles, less than half a frame. A 6 MiB `.text` takes 12 frames.
- kind 4 (`.bss`): nothing is copied. The reset clears all the RAM, so `.bss` is already 0.

The ROM reads the error code of `DMA0_STATUS` right after each start. A refused start gives the "bad game program" screen.
After the load, `CART_ASSET` and `CART_WINDOW_POS` of thread 0 are set back to 0.

## Boot MPU programs

When the splash ends with the game program loaded, the ROM loads the boot MPU programs:

1. It stops the MPU (`MPU_CTRL` bit 1).
2. It checks every `INDX` entry of type `MPUC` that has the boot flag (bit 0 of the entry flags), in `INDX` order, with the checks of [`load_mpuc`](syscalls.md#load_mpuc-0x011).
3. If all are valid, it copies them, in `INDX` order. A later one overwrites what an earlier one wrote at the same place.

- A failed check, or a refused DMA start, gives the "bad game program" screen. With a failed check, nothing is copied.
- No boot `MPUC` is not an error: nothing is loaded.
- `MPUC` entries without the boot flag, and other assets with the boot flag, are not loaded.
- The MPU is left stopped. The game starts it.
- `CART_ASSET` and `CART_WINDOW_POS` of thread 0 are set back to 0.

The copy goes through the 16 KiB staging buffer of the ROM RAM: DMA channel 0 copies a block of the asset to the buffer, then channel 2 copies it to the MPU memory.
Each 16 KiB block costs about 2 x 4,100 cycles. A full MPU image of 160 KiB (P 32 KiB, X 64 KiB, Y 64 KiB) takes about 82,000 cycles.
The boot programs are copied after the splash, before the game entry, not during the splash.

## Game entry

The ROM starts the game in this order:

1. It writes "running" in the ROM state.
2. It stops the jingle and clears its bytes in Audio RAM (see [Jingle](#jingle)).
3. It writes 0 in `VIDEO_CTRL`, `VIDEO_MODE` and `VIDEO_BACKDROP`, and fills Framebuffer A with black.
4. It writes `0x0020_1000` (`KSTACK_TOP(0)`) in `mscratch`, sets `mstatus.MPP` to U and `mepc` to the entry point of `IHDR` (`+0x0C`, at `0x0022_001C`).
5. It clears every register, sets `sp` to `0x0202_0000` and runs `mret`.

State at the first instruction of the game:

| Part | State |
|------|-------|
| Thread 0 | In U at the `IHDR` entry point |
| Threads 1 to 7 | Free |
| Registers | All 0, except `sp` = `0x0202_0000`, the top of the stack of thread 0 |
| CSRs | `mtvec` = the ROM trap handler; `mscratch` = `0x0020_1000` |
| Audio | Player 0 stopped, every voice free and silent, Audio RAM all 0. The other registers keep their reset values |
| Video | `VIDEO_CTRL`, `VIDEO_MODE` and `VIDEO_BACKDROP` at 0, Framebuffer A shown and black |
| DMA | Every channel idle |
| MPU | Stopped; the boot `MPUC` programs loaded |
| Inputs | Untouched |
| Cartridge | `CART_ASSET` = 0 and `CART_WINDOW_POS` = 0 for thread 0 |
| Game sections | Copied; `.bss` is 0 from the reset |
| ROM RAM | Keeps the ROM state |

The ROM sets up the memory card state in Card RAM for the game (game ID and `MCRD` list); the card is mounted by the first card call. See [memory card syscalls](../console/memory-card/syscalls.md).

## Stop screens

When the boot cannot start a game, the ROM shows a stop screen after the splash.
It writes "stopped" in the ROM state, stops the jingle, fills the screen with the navy background, and draws the text with the 8x8 font scaled to 16 x 16, in `0xCE5A`.

| Case | Line 1, at `(48, 310)` | Line 2, at `(48, 330)` |
|------|------------------------|------------------------|
| No cartridge | `INSERT A CARTRIDGE AND PRESS RESET` | none |
| Refused by the device | `CARTRIDGE ERROR nn` | `PRESS RESET` |
| Boot ROM too old | `THIS GAME NEEDS A NEWER BOOT ROM` | `PRESS RESET` |
| Bad `RSCV`, bad boot `MPUC`, or refused DMA during the boot | `BAD GAME PROGRAM` | `PRESS RESET` |
| No `RSCV` in `INDX` entry 0 | `NO GAME PROGRAM` | `PRESS RESET` |

- `nn` is the device error code, in decimal on two digits, for example `CARTRIDGE ERROR 05`. The codes are in [Console view: error codes](../console/cartridge/console-view.md#error-codes).
- The insert screen blinks its line: shown for 30 frames, hidden for 30 frames. To hide the text, the ROM draws it again in the background colour.
- The other screens do not blink.
- Thread 0 then sleeps on `HW_VBLANK` forever. To start again, reset the console (the R key of [vchost](../host/vchost.md#keys)).

## Trap handler

One handler at `mtvec` takes every trap. It uses the `mscratch` rule:

- while a thread runs in U, its `mscratch` is `KSTACK_TOP(n)` = `0x0020_1000 + n × 0x1000`, the top of its kernel stack;
- while a thread runs in M (the boot code, a syscall, the crash path), its `mscratch` is 0.

The first instruction of the handler is `csrrw sp, mscratch, sp`. Then:

- If `sp` is 0, the trap came from M: the ROM takes the **M crash path**. Every trap taken in M is fatal, including `ecall` from M (cause 11).
- Otherwise the trap came from U. The handler saves `x1` to `x31` in a 128-byte frame on the kernel stack (the user `sp` in the slot of `x2`) and clears `mscratch`.
  - `mcause` 8 (`ecall` from U): syscall, see [Boot ROM syscalls](syscalls.md).
  - Any other cause: the **U crash path**.

The CPU writes `KSTACK_TOP(n)` in `mscratch` at reset and at `new.t`, see [Kernel stacks](../console/cpu/traps.md#kernel-stacks).
A syscall writes it back before `mret`.

## Crash screen

The crash screen is shown for every fatal trap, and for the two errors the ROM raises inside a syscall.

### Crash path

1. `mtvec` = 0 first. A second trap, on any thread, now halts the CPU (see [Trap without a handler](../console/cpu/traps.md#trap-without-a-handler)).
2. `sp` = `0x0020_E000`, the top of the crash stack in the ROM RAM.
3. The ROM saves `mcause`, `mhartid`, `mepc`, `mtval`, and the `ra` and `sp` of the trapped thread.
4. Audio: master volume 0, the 4 players stopped, every voice of the game released.
5. MPU: stopped. DMA: the ROM waits until channels 0 to 3 are idle (there is no cancel), so a copy of the game into Framebuffer A cannot overwrite the crash screen.
6. Video: every register written by a game back to its reset value: every layer off, mode 0, no double buffering, Framebuffer A shown.
7. The ROM fills Framebuffer A with red `0xF800` and draws 7 lines in white `0xFFFF`.
8. It loops forever on a busy loop. It never calls `sleep.t` or `yield.t`, so no other thread runs again.

### Text

The text uses the 8x8 font scaled to 16 x 16. Line `n` (0 to 6) is at `(16, 16 + 20 × n)`.

```
SYSTEM ERROR
CAUSE  nn  <NAME>
THREAD n
PC     xxxxxxxx
ADDR   xxxxxxxx
RA     xxxxxxxx
SP     xxxxxxxx
```

- `nn` is the cause in decimal, at least two digits. `n` is the thread number, in decimal.
- `PC` = `mepc`, `ADDR` = `mtval`, `RA` and `SP` = the values of the trapped thread, as 8 hexadecimal digits in upper case.

| Cause | Name |
|-------|------|
| 0 | `MISALIGNED JUMP` |
| 1 | `FETCH FAULT` |
| 2 | `ILLEGAL INSTRUCTION` |
| 3 | `BREAKPOINT` |
| 4 | `MISALIGNED LOAD` |
| 5 | `LOAD FAULT` |
| 6 | `MISALIGNED STORE` |
| 7 | `STORE FAULT` |
| 24 | `MAIN THREAD EXIT` |
| 25 | `THREAD SPAWN ERROR` |
| 26 | `STACK OVERFLOW` |
| 27 | `DEADLOCK` |
| 8 to 23, 28 and more, interrupts | `UNKNOWN` |

The causes are described in [Traps: causes](../console/cpu/traps.md#causes).
`ebreak` (cause 3) is fatal. A store on the stack guard of a game thread is a `STORE FAULT` like any other.

Example, an illegal instruction in the boot code:

```
SYSTEM ERROR
CAUSE  02  ILLEGAL INSTRUCTION
THREAD 0
PC     00000110
ADDR   00000000
RA     00000000
SP     02020000
```

### Crash inside a syscall

A trap in M while the thread is inside a syscall shows the game's call, not the ROM code:

- `PC` = the address of the game's `ecall`;
- `ADDR` = `mtval`, for example the bad game pointer of a load or store fault;
- `RA` and `SP` = the game's values, read from the trap frame.

The name is the name of the M cause, for example `STORE FAULT` when `sys_info` gets a pointer the game cannot write.

Two errors are raised by the ROM itself, inside a syscall:

| Name | Cause number shown | `ADDR` |
|------|--------------------|--------|
| `BAD SYSCALL` | The call number (`a7`), in decimal | `a0` of the call |
| `DMA REFUSED` | The DMA error code | The game argument of the call (the asset id for `load_mpuc`) |

See [Boot ROM syscalls: errors](syscalls.md#fatal-errors).

## ROM header

The first 256 bytes of the ROM (`0x0000_0000` to `0x0000_00FF`) are the ROM header.
The console does not read it. The ROM reads its own version and name from it.
Games cannot read the ROM in U: they get the version and name with [`sys_info`](syscalls.md#sys_info-0x000).

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Magic `N32R` |
| `+0x04` | 2 | Version major (1) |
| `+0x06` | 2 | Version minor (0) |
| `+0x08` | 4 | Entry point (`0x0000_0100`) |
| `+0x0C` | 4 | Address of the trap handler |
| `+0x10` | 4 | Address of the syscall table, see [Boot ROM syscalls](syscalls.md#dispatch) |
| `+0x14` | 4 | Address of the logo |
| `+0x18` | 4 | Address of the font |
| `+0x1C` | 4 | Address of the jingle (`N32T` track) |
| `+0x20` | 32 | Casual name, ASCII, padded with zeros. No 0 is needed when it is 32 characters long |
| `+0x40` | 192 | Reserved, 0 |

The casual name comes from the CMake cache variable `ROM_NAME` (default `NATOGA32`).
CMake refuses a name longer than 32 characters or with a character outside printable ASCII.
It writes the name into `<build>/rom/rom_name.inc`, which `boot.s` includes.

```bash
cmake -B build -DROM_NAME="MY CONSOLE"
```

## ROM RAM

The ROM RAM is 128 KiB at `0x0020_0000` to `0x0021_FFFF`. It is M only: a game access faults.
The reset clears it. The ROM uses it this way:

| Address | Size | Content |
|---------|------|---------|
| `0x0020_0000` | 32 KiB | 8 kernel stacks of 4 KiB. The top of thread `n` is `0x0020_1000 + n × 0x1000` |
| `0x0020_8000` | 4 KiB | ROM state (below) |
| `0x0020_9000` | 16 KiB | Staging buffer of the `MPUC` copy |
| `0x0020_D000` | 4 KiB | Crash stack, top `0x0020_E000` |
| `0x0020_E000` | 4 KiB | Zero block, always 0: the source to clear the jingle bytes |
| `0x0020_F000` | 4 KiB | Screen and crash scratch (below) |
| `0x0021_0000` | 64 KiB | Not used |

ROM state, at `0x0020_8000`:

| Offset | Size | Content |
|--------|------|---------|
| `+0x00` | 4 | Boot state: 0 booting, 1 running (the game was entered), 2 stopped (stop screen) |
| `+0x04` | 4 | Skip flag: 1 once a skip input was seen |
| `+0x08` | 4 | Splash frame count |
| `+0x0C` | 4 | Loader lock (`load_module`, `load_mpuc`): 0 free, 1 taken |
| `+0x10` | 4 | Load cursor: offset in the `RSCV` of the next section header or byte |
| `+0x14` | 4 | Bytes left in the current section |
| `+0x18` | 4 | Destination of the next byte |
| `+0x100` | 8 x 32 | Syscall state of thread `n` at `+0x100 + n × 32` (below) |

| Offset in the thread block | Size | Content |
|----------------------------|------|---------|
| `+0x00` | 4 | 1 while the thread is inside a syscall |
| `+0x04` | 4 | Call number |
| `+0x08` | 4 | Address of the game's `ecall` |
| `+0x0C` | 4 | Saved `CART_ASSET` |
| `+0x10` | 4 | Saved `CART_WINDOW_POS` |

Screen and crash scratch, at `0x0020_F000`:

| Offset | Size | Content |
|--------|------|---------|
| `+0x000` | 32 | The 16 colours of the fade levels, 16 bits each |
| `+0x040` | 1024 | The 256 words of the logo, two pixels each |
| `+0x460` | up to 49 | The version line, with a 0 at the end |
| `+0x4A0` | 28 | Saved crash values: cause, thread, address of the name, PC, ADDR, RA, SP |
| `+0x4C0` | 64 | One text line of a screen, with a 0 at the end |

The crash path uses only the crash stack and this scratch, so it works whatever the game did to its own memory.
The stop screens run before any game code, on the kernel stack of thread 0, and use this scratch.

## Waiting for a frame

The ROM never loops on a timer.
To wait for a frame it runs `sleep.t` with the waitkey `HW_VBLANK` (`0x8000_0001`) and no duration:

```asm
wait_vblank:
    li a0, WAITKEY_VBLANK
    sleep.t a0, zero
    ret
```

The CPU is Idle until the host triggers the vblank at the end of the frame.
See [`sleep.t`](../console/cpu/instructions.md#sleept) and [Waitkey values](../console/cpu/instructions.md#waitkey-values).

## Build

The CMake target `rombios` builds the ROM.
It needs `n32asm` and Python 3 with Pillow. Without them, CMake prints a warning and the ROM is not built.

| Step | Command | Output |
|------|---------|--------|
| 1 | `python3 rom/tools/make_assets.py rom/assets/playerone.png <build>/rom` | `logo.raw`, `font.raw` |
| 2 | CMake writes `<build>/rom/rom_name.inc` from `ROM_NAME` | the casual name |
| 3 | `n32asm rom/boot.s -f rom -o <build>/core/host/rombios.sys -I sdk/include -I <build>/rom -B <build>/rom -B rom/assets` | `rombios.sys` |

- `-I` gives the directories of `.include`: `n32hw.inc` and `n32sys.inc` in `sdk/include`, `rom_name.inc` in `<build>/rom`. `screen.s`, `trap.s`, `loader.s` and `rom.inc` are found next to `boot.s`.
- `-B` gives the directories of `.incbin`: `logo.raw` and `font.raw` in `<build>/rom`, `jingle.n32t` in `rom/assets`.
- The jingle is committed. It is not made at build time.

`rombios.sys` ends up next to `vchost`, which looks for it there by default.
See [Building](../overview/building.md#build-outputs) for the output paths, and [ROM assets](assets.md) for step 1.

The `-f rom` output writes the `.rom` section as a flat image from `0x0000_0000`.

## Tests

| Test | What it checks |
|------|----------------|
| `Boot ROM` (`tests/libvc/test_bootrom.cpp`) | Header, splash, fade, version line, jingle, skip inputs, stop screens, `RSCV` checks and load, game entry state, boot `MPUC`, crash screen in M |
| `Boot ROM crash screen from U`, `Boot ROM syscalls`, `Boot ROM load_module`, `Boot ROM code modules end to end`, `Boot ROM load_mpuc` (`tests/libvc/test_syscalls.cpp`) | Crash screen for each cause from U, the syscall dispatch, `BAD SYSCALL`, `sys_info`, bad pointers, kernel stack depth, `load_module` and its errors, a game with two modules built by `n32asm` and `n32pack`, `load_mpuc` and its errors, the loader lock, `DMA REFUSED` |
| `rom_make_jingle` (`rom/tools/test_make_jingle.py`) | The committed jingle is a valid track and equals the script output |

The tests run the ROM with test games from `tests/cartridge/boot/` (`entry`, `crash`, `sys`, `mpuc`, `module`, `modgame`), assembled and packed at build time, and with cartridges made by `tests/libvc/cartridge_builder.h`.
They are skipped when the ROM is not built.

## Not built

- The memory card: no `mc_boot_init` at boot, no memory card syscalls.
- No Home menu, no card manager, no interrupt handler for games.

## See also

- [Boot ROM syscalls](syscalls.md)
- [Writing a code module](modules.md)
- [ROM assets](assets.md)
- [vchost](../host/vchost.md)
- [Memory map: ROM](../console/memory-map.md#rom)
- [Traps](../console/cpu/traps.md)
- [Thread instructions](../console/cpu/instructions.md)
- [Cartridge chunks](../console/cartridge/chunks.md)
- [Cartridge insertion](../console/cartridge/insertion.md)
- [Building](../overview/building.md)
