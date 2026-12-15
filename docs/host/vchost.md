# vchost

This page describes `vchost`, the host program: its command line, the window, the keys, the memory card, the headless mode, the frame pacing and the exit codes.

## Overview

`vchost` (version 0.1.0) is the only host of the console today.
It is a C++20 program in `core/host` that uses [`libvc`](../console/libvc-api.md) for the console and SDL3 for the window.

At start-up it does these steps:

1. It creates and initializes a console.
2. It loads the boot ROM (`--rombios`, or `rombios.sys` next to the executable).
3. It loads the cartridge, if a file is given.
4. It opens the memory card file, if `--memcard` is given, and queues its insertion. See [Memory card](#memory-card).
5. It resets the console and resumes it: the card is in the slot at power-on.
6. It runs the frames, in a window or without one.

Without a cartridge, the [boot ROM](../rom/README.md) shows its splash, then the insert screen.
The build puts `rombios.sys` next to `vchost`, see [Building](../overview/building.md#build-outputs).

## Command line

```text
vchost [--help] [--version] [--debug] [--debug-port PORT] [--rombios FILENAME] [--superscalar] [--no-audio] [--frames N] [--memcard FILE] [--memcard-readonly] [--memcard-size MIB] [file]
```

| Option | Default | Meaning |
|--------|---------|---------|
| `file` | none | Cartridge file (`.n32`). At most one. See [Cartridge](#cartridge) |
| `--rombios FILENAME` | `rombios.sys` in the directory of the executable | Boot ROM file |
| `--superscalar` | off | Opens a 1280 x 768 window: the display is scaled x2 |
| `--no-audio` | off | Opens no audio device. See [Sound](#sound) |
| `--frames N` | `0` | `N > 0`: run N frames without a window, then exit. `0`: open a window. `N < 0` is an error |
| `--memcard FILE` | none | Memory card file (`.n32m`). A missing file is created, formatted. Without it, the slot is empty. See [Memory card](#memory-card) |
| `--memcard-readonly` | off | Insert the card write-protected: the file is never written |
| `--memcard-size MIB` | `16` | Size of a card file that `--memcard` creates: 16, 32, 64 or 128. Another value is an error |
| `--debug` | off | Accepted, no effect yet |
| `--debug-port PORT` | `2600` | Accepted, no effect yet |
| `-h`, `--help` | | Prints the help and exits |
| `-v`, `--version` | | Prints the version and exits |

The options and the file can come in any order.
A bad command line (a value that is not an integer, a second file) prints the error and the usage, and exits with 1.

The default of `--rombios` is the directory where the executable is, wherever `vchost` is started from.
`--help` prints that directory in full.

`--debug` and `--debug-port` are read and stored, but nothing uses them: the host starts no debug server.

### Examples

```bash
build/core/host/vchost                       # boot screen in a window
build/core/host/vchost game.n32              # with a cartridge
build/core/host/vchost --superscalar         # 1280 x 768 window
build/core/host/vchost --frames 60           # headless, 60 frames
build/core/host/vchost --rombios my.sys      # another boot ROM
build/core/host/vchost --memcard saves.n32m game.n32   # with a memory card
```

## Cartridge

`vchost` gives the file to `vc_loadCartridgeFile` before the first reset.
The call fails only if the file cannot be read or is empty: the host then prints `Failed to load cartridge: <path>: <reason>` and exits with 1.

A file that is not a valid cartridge is accepted.
The cartridge device reports it in its status register, and the console runs as usual.
See [Cartridge insertion](../console/cartridge/insertion.md#no-cartridge-or-an-invalid-one).

The boot ROM shows its splash, then checks the cartridge and starts the game.
When it cannot, it shows a stop screen after the splash:

| Case | Text |
|------|------|
| No cartridge | `INSERT A CARTRIDGE AND PRESS RESET`, blinking |
| Refused by the device | `CARTRIDGE ERROR nn`, then `PRESS RESET` |
| The game needs a newer boot ROM | `THIS GAME NEEDS A NEWER BOOT ROM`, then `PRESS RESET` |
| A bad game program or boot MPU program | `BAD GAME PROGRAM`, then `PRESS RESET` |
| No game program | `NO GAME PROGRAM`, then `PRESS RESET` |

See [Boot ROM: stop screens](../rom/README.md#stop-screens).

## Window

The windowed mode starts when `--frames` is 0 (the default).

| Property | Value |
|----------|-------|
| Title | `NATOGA32` |
| Size | 640 x 384, or 1280 x 768 with `--superscalar`; the picture is scaled to it in every video mode |
| Content | The shown framebuffer, RGB565, read with `vc_getFramebuffer` at the size given by `vc_getVideoSize` |
| Scaling | Nearest neighbour, over the whole window |

One loop turn does these steps:

1. It reads the pending events (keys, close button, gamepads, mouse) and passes the inputs to the console, see [Inputs](#inputs).
2. It runs one console frame with `vc_runFrame`, then writes the memory card file when needed (see [When the file is written](#when-the-file-is-written)), and sends the rumble and the mouse capture the program asked for.
3. It copies the framebuffer into an SDL texture and shows it. The texture is created again when the [video mode](../console/video.md#modes) changes the picture size.
4. It waits for the next frame, see [Frame pacing](#frame-pacing).

The window has no other option: it is not resizable by the code, and `--superscalar` is a host option only.
The console does not know about the scale.

### Keys

The host keys start with `F12`, so every other key goes to the console. `Esc` and `R` are plain console keys.

| Keys | Action |
|------|--------|
| `F12` `Q` | Quit |
| `F12` `R` | Reset the console and resume it, and clear the sound queue |
| `F12` `E` | Eject the memory card, or insert it again. See [Memory card](#memory-card) |
| `F12` `F12` | Send `F12` to the console |

- `F12` arms the prefix and prints a reminder on the standard error: `F12: Q quit, R reset, E card, F12 send F12`. The first `F12` never reaches the console.
- The next key decides. Any other key cancels the prefix and is swallowed: it never reaches the console, its text neither.
- A key used by the prefix (`F12`, then the deciding key) stays swallowed while it is held: its auto-repeat never reaches the console.
- With no key 2 seconds after `F12`, the prefix is cancelled.
- The keys are the key symbols of the layout (`SDLK_Q`, `SDLK_R`, `SDLK_E`).

The close button of the window quits too.
The reset applies the pending cartridge change as any `vc_reset` does, see [libvc C API](../console/libvc-api.md#lifecycle).
`vchost` never changes the cartridge after start-up, so a reset checks the same file again.

## Inputs

`vchost` gives the console its devices with a fixed assignment:

| Console device | Host device |
|----------------|-------------|
| Controllers 0–3 | Gamepads, in the order they are plugged in. An unplugged gamepad frees its controller; a fifth is ignored |
| Keyboard | The system keyboard: held keys, modifiers, typed text and editing keys |
| Mouse | The system mouse, over the picture |
| Light guns | None |

- Gamepads use SDL's standard layout. Face buttons go by position: the bottom one is A.
- Sticks are passed raw; triggers are scaled from 0–32,767 to 0–255.
- Typed text follows the system keyboard layout and auto-repeat. Characters outside the [code table](../console/inputs.md#text-buffer) are dropped.
- The mouse position is the pointer position scaled from the window to the picture of the current video mode. The host pointer is hidden over the window.
- Rumble is sent after each frame for 100 ms and renewed while the program keeps it on, so the motors stop if the host stalls.
- When the program sets the capture request, the mouse is captured (relative mode) while the window has the focus. Losing the focus releases it.

A mapping file (choosing which device is which controller, arcade encoders, light guns) is not built yet.

### Testing the inputs

The build makes a test ROM next to `vchost`, `inputs.sys` (source `rom/tests/inputs.s`). Run it in place of the boot ROM:

```bash
build/core/host/vchost --rombios build/core/host/inputs.sys
```

It shows the input registers in hex each frame: controller 0 in full, controller 1 buttons, the keyboard, the mouse and the last text entry.
The typed text appears on the bottom line (letters in capitals, `?` for a character the font cannot draw; Backspace erases, Enter clears).
A yellow square follows the mouse. On controller 0, holding A runs the heavy motor and B the light one.
The middle mouse button turns the capture request on and off. `F12` `Q` quits and `F12` `R` resets.

Set `VC_INPUT_LOG` to print the gamepad events to the terminal: each gamepad and the controller it takes, each button press and release with the button value sent to the console, and each rumble change.

```bash
VC_INPUT_LOG=1 build/core/host/vchost --rombios build/core/host/inputs.sys
```
See [Inputs](../console/inputs.md) for what the program reads.

## Memory card

With `--memcard FILE`, the host keeps one card file for the slot of the console. The [memory card device](../console/memory-card/device.md) works on the image in memory; the host writes it back to the file.

### Opening the card

| Case | What happens |
|------|--------------|
| The file exists | It is read whole. Its size must be 16, 32, 64 or 128 MiB. The header is not checked |
| The file is missing | The host formats a card of `--memcard-size` MiB with a random serial, an empty label and the date 0, writes it, and prints `Memory card: created <path> (<n> MiB)` |
| The file is missing, with `--memcard-readonly` | `Memory card: <path>: missing file, cannot create a read-only card`, exit 1 |
| The file cannot be read, or has a bad size | A message on the standard error, exit 1 |

The card is queued before the first reset, so it is in the slot at power-on.

### Changing the card

- **`F12` `E`**: a card in the slot is ejected (`Memory card: <path> ejected`). With an empty slot, the last card file is read again and inserted (`Memory card: <path> inserted`). Nothing happens while a card change (an eject, an insert or a drop) is still waiting to be applied.
- **Drag and drop**: a card file dropped on the window replaces the card in the slot, or goes in the empty slot. It becomes the file that `F12` `E` inserts again. A file that cannot be read or has a bad size changes nothing. A drop while a change is still waiting is ignored (`a card change is in progress`).
- `--memcard-readonly` applies to every card inserted, by `F12` `E` or by a drop.
- Without `--memcard`, the slot starts empty; a dropped file still goes in.

The device applies a change at a frame end, and never in the middle of a command, see [Memory card device: card changes](../console/memory-card/device.md#card-changes).

### When the file is written

| When | What is written |
|------|-----------------|
| A FLUSH command ended | After the frame: the card in the slot, to its file |
| A card left the slot (`F12` `E`, or a drop that replaced it) | After the frame where the device applied the change: the removed card, to its own file |
| Quit (window closed, `F12` `Q`, end of a headless run) | The card in the slot, and a removed card not saved yet. A change still waiting is never applied |

- A write-protected card (`--memcard-readonly`) is never written. A FLUSH on it runs as usual in the console and writes nothing.
- Each write goes to `<file>.tmp` in the same directory, then renames it over the file: the file on disk is always a whole image. On a failure, the temporary file is removed and `Memory card: save failed: <reason>` is printed; the console goes on.
- A headless run (`--frames N`) writes the file too, as a window does.

### Known limits

- The host does not call `fsync` before the rename: after a crash of the system (not of `vchost`), the file may be the old one, or empty on some file systems.
- The temporary file has a fixed name (`<file>.tmp`): two `vchost` on the same card file overwrite each other.

## Headless mode

`--frames N` with `N > 0` runs without a window.
The code makes no SDL call in this mode, so it works without a display.

The host calls `vc_runFrame` N times, writing the memory card file as in a window, then saves the card and checks the console.
The exit code is 0 if the console is not in the Error state, and 1 otherwise.
For example, a ROM that traps without a handler gives `Console error: CPU halted due to exception`.
The console state and the errors are described in [libvc C API](../console/libvc-api.md#state-and-errors).

The headless mode does not wait: it runs as fast as the machine allows.
`--superscalar` has no effect with `--frames`.

In a window, the host does not check the state of the console after a frame.
If the console goes to the Error state, the window stays open and no message is printed.

## Sound

In a window, the host opens the default audio device through SDL3: a stream of signed 16-bit stereo at 48 kHz.
After each frame, it pushes the 800 frames of sound the console made with `vc_getAudioSamples`. SDL plays them from its own thread.

- The amount queued paces the console frames (see [Frame pacing](#frame-pacing)): 2 to 3 frames of sound stay queued, so the stream does not run empty.
- If the stream runs empty anyway (the host is too slow, for example), SDL plays silence.
- If more than 4 frames of sound (3,200 stereo frames, about 67 ms) are queued, the host clears the queue before it pushes: the sound catches up with the picture.
- `F12` `R` (reset) clears the queue too.
- With no audio device, or a device that does not start, the host prints `No audio output (<reason>), running silent` (or `Audio device did not start`) and runs without sound.
- `--no-audio` opens no device. The console still makes its samples.

The headless mode opens no audio device. The console still makes the samples, the same as in a window.

### Testing the sound

The build makes a second test ROM next to `vchost`, `audio.sys` (source `rom/tests/audio.s`). It plays the first `ATRK` asset of the cartridge, so it needs a cartridge made from a `.mod` file.
`rom/tests/music.json` and `rom/tests/music.s` are a template: copy them next to a `.mod` file named `music.mod`, then:

```bash
build/n32asm music.s -f rscv -o music.rscv
build/n32pack -o music.n32 music.json
build/core/host/vchost --rombios build/core/host/audio.sys music.n32
```

The ROM copies the track into Audio RAM with DMA channel 0 and plays it on player 0 at a volume of 340 divided by the number of channels: 85 for a 4-channel MOD, 56 for 6 channels, 42 for 8, as a MOD tracker lowers its master volume with more channels. A 4-channel MOD never clips at 85. It shows the player and chip registers in hex each frame, and the mask of the voices sounding (`SOUNDING`, bit n = voice n).

The ROM claims FM voices 5 to 7 and sample voices 20 to 22 once at start, as a game claims its sound-effect voices; a player never takes them, so the effects play over the music. Their patches and samples sit in Audio RAM from `0xF_0100`; the sample frames are made by the ROM at start (noise from an LFSR, one cycle of a saw and of a square). `Q` and `J` share FM voice 6, `W` and `I` share FM voice 5: the last key pressed takes the voice. A track with 13 to 16 sample channels needs sample voices 20 to 22: the ROM then gives them back to the player, and `T`, `Y` and `U` do nothing (the help line says so in red).

| Key | Action |
|-----|--------|
| `Space` | Pause, resume, or play again when the track has ended |
| `Enter` | Play again from order 0 |
| `1` to `8` (number row) | Play C-4 to C-5 on FM voice 7, which the ROM claims, while the key is held |
| `E` | Echo output on or off. Only the notes of keys 1-8 send to the echo: the effects do not, and a player's voices cannot |
| `M` | Mute the sample voices (the music and the sample effects), to hear the FM voices alone |
| `Q` | Coin, on FM voice 6: an arpeggio macro (+7, then +12 semitones) and a volume macro that falls to silence |
| `W` | Laser, on FM voice 5: a pitch macro that dives 24 semitones and a TL macro that fades the modulator |
| `J` | Jump, on FM voice 6: the ROM slides `VOICE_NOTE` up (fine tune +8/128 semitone a frame for 14 frames), then keys off on the 15th |
| `T` | Explosion, on sample voice 20: looped noise while held; at the release its volume macro fades it out and the voice stops |
| `Y` | Engine, on sample voice 21: a looped saw cycle while held; the key off cuts it (no volume macro) |
| `U` | Pan sweep, on sample voice 22: the ROM moves `VOICE_PAN` from 0 to 256 in 64 frames, then keys off |
| `I` | Wah, on FM voice 5 while held: the ROM sweeps the TL of operator 2 between 0 and 60 with `VOICE_SET` |

The keys are key positions, so they are the same on every layout. A red message names the problem when the cartridge is missing, has no `ATRK` asset, or the copy fails.

## Frame pacing

The console runs 60 frames per second (300,000 cycles of the 18 MHz clock per frame).
Only the windowed mode paces the frames.

| Case | What paces the loop |
|------|---------------------|
| VSync available | `SDL_SetRenderVSync(renderer, 1)` worked: the display refresh paces the loop |
| VSync unavailable | A timer at 60 fps, from `FramePacer` |

With a sound device, the sound decides how many console frames each pass of the loop runs, so the console keeps its speed (60 frames per second of sound) on any display, and the sound has no gaps.
Before each pass, the host reads how much sound is queued in the SDL stream:

| Queued | Console frames this pass |
|--------|--------------------------|
| Less than 2 frames (1,600 stereo frames) | 2 |
| 2 to 3 frames (1,600 to 2,400) | 1 |
| More than 3 frames | 0: the last picture is shown again |

So 2 to 3 frames of sound (33 to 50 ms) are always waiting.
On a 59.94 Hz display the host runs an extra frame now and then; on a 75 Hz or 144 Hz display it skips passes.
With no sound device (or `--no-audio`) each pass runs one frame, and a display that is not at 60 Hz changes the speed of the console.
The rules are `consoleFramesToRun` in `core/host/src/audio_output.h`.

In the timer case the host prints `VSync unavailable (<reason>), using a timer at 60 fps` and waits with `SDL_DelayPrecise`.
`FramePacer` (`core/host/src/frame_pacer.h`) has no SDL call and works in nanoseconds:

- the frame N ends at `start + N / 60` seconds, computed from the start, so the timer does not drift;
- a frame a little late is caught up by the next ones;
- if a frame is late by more than one frame (a stall), the cadence restarts from now, instead of running frames back to back.

## Exit codes

| Code | Case |
|------|------|
| 0 | Normal exit: the window was closed or `F12` `Q` was pressed, or a headless run ended without a console error. `--help` and `--version` too |
| 1 | The console cannot start, the ROM or the cartridge cannot be loaded, the memory card cannot be opened (see [Opening the card](#opening-the-card)), `--frames` is negative, `--memcard-size` is not 16, 32, 64 or 128, the command line is bad, an SDL call fails, or a headless run ends in the Error state |

The error messages go to the standard error.

## Tests

`ctest` runs `vchost` headless: a missing ROM, a negative `--frames`, a missing cartridge, a ROM that traps, an invalid cartridge (the boot ROM still starts), the default ROM found through `PATH`, and 5 frames with the boot ROM, with and without `--superscalar`.
The memory card tests check a created card file of 16 and 32 MiB, a bad `--memcard-size`, a missing file with `--memcard-readonly`, and a file of a bad size.
The F12 prefix and the card files have unit tests in `tests/host/test_shortcuts.cpp` and `tests/host/test_memcard_file.cpp`.
The frame pacer has its own unit tests in `tests/host/test_frame_pacer.cpp`.
See [Building](../overview/building.md#tests).

## See also

- [Boot ROM](../rom/README.md)
- [libvc C API](../console/libvc-api.md)
- [Cartridge insertion](../console/cartridge/insertion.md)
- [Memory card device](../console/memory-card/device.md)
- [n32card](../tools/n32card.md)
- [Architecture](../overview/architecture.md)
- [Building](../overview/building.md)
