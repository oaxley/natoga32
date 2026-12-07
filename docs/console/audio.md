# Audio

This page describes the audio chip: Audio RAM, voices, players, tracks, FM patches, samples, macros, the echo, the mixer, errors and timing.

## Overview

The audio chip plays music and sound effects by itself. A program puts its data in Audio RAM, then writes commands to the chip's registers: it never fills a sample buffer.

| Feature | Summary |
|---------|---------|
| Output | Stereo, signed 16-bit, 48 kHz: one sample every 375 cycles, 800 per frame |
| Voices | 8 FM voices (0-7) and 16 sample voices (8-23), in one pool |
| FM | 4 operators in the manner of the YM2612, 13 algorithms, 4 waveforms, an LFO per voice |
| Samples | Signed 8 or 16-bit mono, any rate up to 192 kHz, loops, linear interpolation |
| Players | 4 track players, each takes the voices its track needs |
| Tracks | One format (`N32T`) for MOD, FM and mixed music, with the ProTracker effects |
| Macros | Up to 4 per instrument: volume, arpeggio, pitch, operator TL |
| Echo | One stereo delay line in Audio RAM, with a send per voice |
| Errors | Never a trap: an error code in a register |
| Events | `HW_AUDIO0` to `HW_AUDIO3`, at the end of a track |

The samples depend only on the program and its inputs: the same cartridge gives the same samples, bit for bit, on every host.
The chip uses integer maths only, and the CPU takes the same number of cycles with or without sound.

The constants of this page (register offsets, values, error codes) are in `sdk/n32hw.json`, see [n32hwgen](../tools/n32hwgen.md).

## Audio RAM

| Item | Value |
|------|-------|
| Address | `0x0030_0000` to `0x003F_FFFF`, 1 MiB (`AUDIO_RAM_SIZE`) |
| Rights | Load and store in U and M. Never executable |
| Filled by | The [DMA](dma.md) (channel 0 from a cartridge asset, channel 3 from memory), or plain stores |
| Read by the chip | Tracks, FM patches, samples, macros |
| Written by the chip | The echo buffer only |
| Reset | Cleared, like the rest of memory |

Every place the chip reads is given as an **offset in Audio RAM** (0 to `0xF_FFFF`), never as a CPU address.
A chip read at or past the end of Audio RAM reads 0.

An audio asset of a cartridge starts with the 8-byte asset header. The chip formats do not include it: copy the asset with `DMA_SRC_OFFSET` = 8.

Data that the program changes while it plays is used as it is, without an error. The checks happen when a track or a note starts.
An FM patch and a sample header are copied into the voice at key on; the sample data is read while it plays.

## Registers

Page 0 of slot 2, at `0x0800_4000`. Page 1 is empty. Registers are 32-bit words, `lw` and `sw` only.

| Offset | Register | Access | Reset | Content |
|--------|----------|--------|-------|---------|
| `0x000` | `AUDIO_ID` | load | `0x0003_0100` | Device ID, version 1.0 |
| `0x004` | `AUDIO_ERROR` | load, store | 0 | Bits 0-7: code of the last refused write. Bits 8-15: voice number for a voice error, else `0xFF`. Any store clears it |
| `0x008` | `AUDIO_MASTER` | load, store | 256 | Master volume 0-256 (256 = x1) |
| `0x00C` | `AUDIO_MUTE` | load, store | 0 | Bit 0: mute the FM voices. Bit 1: mute the sample voices. Bit 2: mute the echo |
| `0x010` | `AUDIO_FREE` | load | `0x00FF_FFFF` | Bit n: voice n is free |
| `0x014` | `AUDIO_CLAIM` | load, store | 0 | Store: mask of voices to claim. Load: mask of the voices the program owns |
| `0x018` | `AUDIO_RELEASE` | store (reads 0) | | Mask of the program's voices to free |
| `0x020` | `ECHO_OFFSET` | load, store | 0 | Start of the echo buffer in Audio RAM, multiple of 4 |
| `0x024` | `ECHO_LENGTH` | load, store | 0 | Length of the echo buffer in bytes, multiple of 4. 0 = echo off |
| `0x028` | `ECHO_FEEDBACK` | load, store | 0 | Signed, -128 to 127: gain = value / 128 |
| `0x02C` | `ECHO_WET` | load, store | 0 | 0 to 256: gain = value / 256 |
| `0x100 + n × 0x40` | player `n` group | | | Players 0 to 3, see [Players](#players) |
| `0x400 + v × 0x40` | voice `v` group | | | Voices 0 to 23, see [Voices](#voices) |

- Every other offset is reserved: an access faults.
- A store to a read-only register (`AUDIO_ID`, `AUDIO_FREE`, `PLAY_STATUS`, `PLAY_MARKER`, `PLAY_VOICES`, `VOICE_STATUS`) raises a store access fault. Any other size or page 1 raise an access fault.
- A value out of range is not a trap: the store is refused, the register keeps its value and `AUDIO_ERROR` gets a code, see [Errors](#errors).
- `AUDIO_MASTER` above 256, or a set bit above bit 2 in `AUDIO_MUTE`, is refused with code 6.
- An echo offset or length that is not a multiple of 4 (code 6), or a buffer past the end of Audio RAM (code 1), is refused.

## Voices

| Voices | Numbers | Kind |
|--------|---------|------|
| FM | 0 to 7 | 4-operator FM, see [FM patches](#fm-patches) |
| Sample | 8 to 23 | Sample playback, see [Samples](#samples) |

Each voice is free, owned by the program, or owned by a player.

- The program claims free voices with `AUDIO_CLAIM` and frees them with `AUDIO_RELEASE`. Both take a mask: bit n = voice n, bits 24-31 must be 0.
- A claim is all or nothing: if one voice of the mask is not free, nothing is claimed (code 5).
- A release of a voice the program does not own releases nothing (code 4). A released voice is silent at once and its group goes back to the reset values.
- A player takes the voices it needs when it starts, and frees them when it stops or ends. It never takes a voice of the program.

A program usually claims its sound-effect voices once, for example when a level loads. Each sound is then just a key on.
For example, `0x00F0_00C0` claims FM voices 6 and 7 and sample voices 20 to 23.

### Voice registers

Offsets from `0x400 + v × 0x40`:

| Offset | Register | Access | Reset | Content |
|--------|----------|--------|-------|---------|
| `+0x00` | `VOICE_INSTR` | load, store | 0 | Offset in Audio RAM of an FM patch (voices 0-7) or a sample (voices 8-23). Read at the next key on |
| `+0x04` | `VOICE_NOTE` | load, store | 0 | Bits 0-6: note 0 to 95 (C-0 to B-7, C-4 = 48, A-4 = 57 = 440 Hz). Bits 16-31: fine tune, signed, in 1/128 semitone |
| `+0x08` | `VOICE_VOLUME` | load, store | 64 | 0 to 64 |
| `+0x0C` | `VOICE_PAN` | load, store | 128 | 0 (left) to 256 (right), 128 = centre |
| `+0x10` | `VOICE_FLAGS` | load, store | 0 | Bit 0: send to the echo |
| `+0x14` | `VOICE_KEY` | store (reads 0) | | 1 = key on, 2 = key off, 3 = cut |
| `+0x18` | `VOICE_SET` | store (reads 0) | | FM voices only: bits 24-31 parameter id, bits 0-15 value |
| `+0x1C` | `VOICE_STATUS` | load | 0 | Bit 0: sounding. Bits 8-9: owner (0 free, 1 program, 2 player). Bits 10-11: player. Bits 16-17: FM envelope phase or sample loop state (for debugging) |

- The program may write the group of a voice it owns. A store to the group of another voice is refused with code 4. Any voice group can be read.
- `VOICE_NOTE`, `VOICE_VOLUME`, `VOICE_PAN`, `VOICE_FLAGS` and `VOICE_SET` change the sounding note at the next sample: this is how a program makes slides and sweeps.
- **Key on** reads and checks the instrument at `VOICE_INSTR`. If the check fails, the voice stays silent and `AUDIO_ERROR` gets the code (1, 2 or 7). A key on while a note sounds starts the note again.
- **Key off** starts the release: the FM envelopes release, and a volume macro with a release point runs its release part. A sample with no such macro is cut.
- **Cut** silences the voice at once.

`VOICE_SET` changes one setting of the voice's copy of the FM patch, at once (ranges as in [FM patches](#fm-patches)):

| Id | Parameter |
|----|-----------|
| `op × 0x10 + k` (op 0-3) | Operator `op + 1`, field `k`: 0 waveform, 1 MUL, 2 DT, 3 TL, 4 AR, 5 D1R, 6 D2R, 7 D1L, 8 RR, 9 KS, 10 AM |
| `0x40` | Algorithm |
| `0x41` | Feedback |
| `0x42` | LFO speed |
| `0x43` | Vibrato depth (PMS) |
| `0x44` | Tremolo depth (AMS) |

Another id or a value out of range gives code 6. `VOICE_SET` on a sample voice gives code 7.

## Players

Player n (0 to 3) at `0x100 + n × 0x40`:

| Offset | Register | Access | Reset | Content |
|--------|----------|--------|-------|---------|
| `+0x00` | `PLAY_TRACK` | load, store | 0 | Offset of the track in Audio RAM |
| `+0x04` | `PLAY_ORDER` | load, store | 0 | Order position where the next play starts |
| `+0x08` | `PLAY_CTL` | store (reads 0) | | 1 = play, 2 = stop, 3 = pause, 4 = resume |
| `+0x0C` | `PLAY_STATUS` | load | 0 | Bits 0-1: state (0 stopped, 1 playing, 2 paused). Bits 8-15: error code of the last command. Bits 16-23: order position. Bits 24-31: row |
| `+0x10` | `PLAY_VOLUME` | load, store | 256 | 0 to 256 |
| `+0x14` | `PLAY_TEMPO` | load, store | 0 | Bits 0-7: BPM (32-255). Bits 8-15: speed (ticks per row, 1-31). A store while stopped is ignored |
| `+0x18` | `PLAY_MARKER` | load | 0 | Last value of the marker effect, 0 at play |
| `+0x1C` | `PLAY_VOICES` | load | 0 | Mask of the voices the player owns |

**Play** (1) checks everything before it changes anything:

1. The track at `PLAY_TRACK` is checked (codes 1 and 2), and `PLAY_ORDER` must be below its order count (code 6).
2. The track needs `F` FM voices and `S` sample voices. The voices of this player count as free, so a restart reuses them. Too few: code 3.
3. On a failure, the code is set and `HW_AUDIOn` is raised. Nothing else changes: a track that was playing goes on.
4. On success, the old track of the player stops, the player takes the `F` lowest free FM voices and the `S` lowest free sample voices, and the track starts at `PLAY_ORDER`, row 0, with the speed, BPM and channel pans of its header. The first tick runs at the next sample.

Channel `c` of the track plays on the `c`-th voice the player took: FM channels first, then sample channels.

- **Stop** (2): the voices are cut and freed. No event: the program asked for it.
- **Pause** (3): the player stops, its voices are silent but stay owned. **Resume** (4) goes on from the same tick.
- Pause on a stopped player, or resume on a player that is not paused, gives code 6.

**End of a track.** A track ends when its order list runs past the last position, or a `Bxx` or `Dxx` jumps past it.
The voices are cut and freed, the state is stopped, and `HW_AUDIOn` is raised.
A track that loops back with `Bxx` never ends.

**Ticks.** A tick lasts `120000 / BPM` samples (960 at 125 BPM), the ProTracker timing.
When this is not a whole number, some ticks are one sample longer, so the average is exact.

## Errors

The chip never traps on its data. A refused write sets a code in `AUDIO_ERROR` (global and voice registers) or in `PLAY_STATUS` (player commands), and changes nothing else.

| Code | Name | Meaning |
|------|------|---------|
| 0 | `AUDIO_ERR_OK` | OK |
| 1 | `AUDIO_ERR_RANGE` | The data, or a part of it, is past the end of Audio RAM |
| 2 | `AUDIO_ERR_DATA` | Bad data: magic, version, a field out of range, an inner offset past the data |
| 3 | `AUDIO_ERR_VOICES` | Not enough free voices for the track |
| 4 | `AUDIO_ERR_OWNER` | The voice is not the program's |
| 5 | `AUDIO_ERR_CLAIM` | A voice of the claim is not free |
| 6 | `AUDIO_ERR_VALUE` | Bad value: out of range, reserved bits, bad command |
| 7 | `AUDIO_ERR_KIND` | Wrong kind: a sample on an FM voice, an FM patch on a sample voice, `VOICE_SET` on a sample voice |

A store to a read-only register or a reserved offset is still an access fault: that is a program bug, not a chip error.

## FM patches

An FM voice follows the YM2612 operator and envelope, at its precision: a YM2612 patch sounds the same on waveform 0.
It adds 8 voices, 13 algorithms, feedback on every algorithm, 4 waveforms (0 sine, 1 square, 2 triangle, 3 saw) and an LFO per voice.
The YM2612 SSG-EG, channel 3 mode, DAC and timers are left out.

One operator at full level peaks at ±8168, `8168 << 2` = 32672 at the output. The carriers of a voice are added and clamped to 14 bits, then shifted to 16 bits.

An FM patch, `N32F` (an `AIFM` asset, or an instrument of a track), little-endian:

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Magic `"N32F"` |
| `+0x04` | 1 | Version, 1 |
| `+0x05` | 1 | Algorithm 0-12 |
| `+0x06` | 1 | Feedback 0-7, on operator 4 |
| `+0x07` | 1 | LFO speed 0-7 (the 8 YM2612 frequencies) |
| `+0x08` | 1 | Vibrato depth (PMS) 0-7 |
| `+0x09` | 1 | Tremolo depth (AMS) 0-3 |
| `+0x0A` | 1 | Macro count 0-4 |
| `+0x0B` | 1 | Reserved, 0 |
| `+0x0C` | 4 × 12 | Operators 1 to 4, see below |
| `+0x3C` | | The macros, see [Macros](#macros) |

Each operator is 12 bytes: waveform 0-3, MUL 0-15, DT 0-7, TL 0-127, AR 0-31, D1R 0-31, D2R 0-31, D1L 0-15, RR 0-15, KS 0-3, AM 0-1, reserved 0.

The algorithms. An arrow goes from the modulator to the operator it modulates; "out" marks the carriers.

| Algorithm | Wiring | YM2612 |
|-----------|--------|--------|
| 0 | 4→3→2→1→out | 0 |
| 1 | 3→2, 4→2, 2→1→out | 1 |
| 2 | 3→2→1, 4→1, 1→out | 2 |
| 3 | 4→3→1, 2→1, 1→out | 3 |
| 4 | 4→3→2; 1 and 2 out | — |
| 5 | 4→3, 3→1, 3→2; 1 and 2 out | — |
| 6 | 2→1, 4→3; 1 and 3 out | 4 |
| 7 | 3→2, 4→2; 1 and 2 out | — |
| 8 | 2→1, 3→1, 4→1; 1 out | — |
| 9 | 4→3; 1, 2 and 3 out | 6 |
| 10 | 4→1, 4→2, 4→3; 1, 2 and 3 out | 5 |
| 11 | 4→2, 4→3, 2→1, 3→1; 1 out | — |
| 12 | 1, 2, 3 and 4 out | 7 |

Operator 4 here is YM2612 operator 1, the one with feedback: a converter from a YM2612 patch reverses the order of the operators.

## Samples

A sample, `N32S` (an `APCM` asset, or an instrument of a track), little-endian:

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Magic `"N32S"` |
| `+0x04` | 1 | Version, 1 |
| `+0x05` | 1 | Format: 0 = signed 8-bit, 1 = signed 16-bit |
| `+0x06` | 1 | Default volume 0-64 |
| `+0x07` | 1 | Base note 0-95: the note at which the sample plays at its own rate |
| `+0x08` | 4 | Rate in Hz at the base note, 1 to 192,000 |
| `+0x0C` | 4 | Length in frames |
| `+0x10` | 4 | Loop start, in frames |
| `+0x14` | 4 | Loop length, in frames. 0 = no loop |
| `+0x18` | 1 | Macro count 0-4 |
| `+0x19` | 1 | Finetune, signed -8 to 7, in 1/8 semitone |
| `+0x1A` | 6 | Reserved, 0 |
| `+0x20` | | The frames, then the macros, 4-byte aligned |

- Mono. The loop must end inside the sample (code 2).
- The sample plays at `rate × 2^((note + fine / 128 − base note) / 12)` frames per second, with linear interpolation between two frames. 8-bit frames are scaled to 16 bits.
- Without a loop, the voice stops after the last frame. With a loop, it plays until a key off or a cut.
- The finetune adds `finetune × 16` to the fine tune. In a track in Amiga mode, it selects the ProTracker period table instead.

## Tracks

A track, `N32T` (an `ATRK` asset), holds MOD, FM or mixed music. `n32pack` makes it from a `.mod` file; the chip reads only this format.
Every offset inside a track is relative to its start, so a track can be loaded anywhere in Audio RAM.

| Offset | Size | Field |
|--------|------|-------|
| `+0x00` | 4 | Magic `"N32T"` |
| `+0x04` | 1 | Version, 1 |
| `+0x05` | 1 | Pitch mode: 0 = semitones, 1 = Amiga periods |
| `+0x06` | 1 | FM channels `F`, 0-8 |
| `+0x07` | 1 | Sample channels `S`, 0-16. `F + S` is at least 1 |
| `+0x08` | 1 | Initial speed 1-31 |
| `+0x09` | 1 | Initial BPM 32-255 |
| `+0x0A` | 2 | Order count 1-256 |
| `+0x0C` | 2 | Pattern count 1-256 |
| `+0x0E` | 2 | Instrument count 0-255 |
| `+0x10` | 4 | Offset of the order list: one byte per order, a pattern number |
| `+0x14` | 4 | Offset of the pattern table: 8 bytes per pattern, offset (4), row count 1-256 (2), reserved (2) |
| `+0x18` | 4 | Offset of the instrument table: 4 bytes per instrument, the offset of an FM patch or a sample |
| `+0x1C` | 4 | Total length of the track in bytes |
| `+0x20` | `F + S` | Initial pan of each channel, 0-255 (255 = 256), padded to 4 bytes |

A pattern is `rows × (F + S)` cells of 5 bytes, row by row, channel by channel:

| Byte | Field |
|------|-------|
| 0 | Note: 0 = none, 1-96 = C-0 to B-7, 97 = key off, 98 = cut |
| 1 | Instrument 1-255, 0 = none |
| 2 | Volume 0-64, 255 = none |
| 3 | Effect |
| 4 | Effect parameter |

The whole track is checked at play: header fields, tables and patterns inside the track, order entries below the pattern count, and every instrument of the right kind for the channels that use it.

### Effects

Effects `0x00` to `0x0F` are the ProTracker effects, as ProTracker 2.3D plays them: arpeggio, slides, tone portamento, vibrato, tremolo, `8xx` pan, sample offset, volume slide, position jump, set volume, pattern break, set speed or BPM, and the `Exy` effects.
`E0x` (filter) and `EFx` (invert loop) do nothing; `E8x` is replaced by the marker below. The extensions:

| Effect | Parameter | Action |
|--------|-----------|--------|
| `0x10`-`0x13` | 0-127 | TL of operator 1 to 4 (FM) |
| `0x14` | 0-7 | Feedback (FM) |
| `0x15` | 0-12 | Algorithm (FM) |
| `0x16` | 0-7 | LFO speed (FM) |
| `0x17` | 0-7 | Vibrato depth (FM) |
| `0x18` | 0-3 | Tremolo depth (FM) |
| `0x1F` | 0-255 | Marker: `PLAY_MARKER` = parameter |

An unknown effect, or an FM effect on a sample channel, does nothing.

### Pitch modes

- **Mode 0, semitones.** Slides and vibrato work in 1/128 semitone. The `xx` of `1xx`, `2xx` and `3xx` counts 1/16 semitone per tick.
- **Mode 1, Amiga periods.** Slides and vibrato work on periods, as in ProTracker. Period `p` plays at `3546895 / p` Hz, whatever the base note and rate of the sample. 3,546,895 Hz is the clock of a PAL Amiga, as ProTracker 2.3D uses: players built on the NTSC clock (3,579,545 Hz) play the same MOD about 16 cents (0.9 %) higher. Notes use the ProTracker 2.3D period tables, one per finetune; ProTracker C-1 (period 856) is note 36. Periods are kept between 28 and 6848. FM channels turn a period into a pitch the same way.

### FM channels

- An instrument number on an FM channel copies the patch to the channel and sets the channel volume to 64.
- Effects `0x10` to `0x18` change that copy until the next instrument number on the channel. A new note keeps them.
- A key-off cell (97) starts the release, a cut cell (98) silences the channel at once.
- With `E9x` (retrigger) on the same row, a key-off or cut cell counts as a note: it is not retriggered at tick 0.

## Macros

An FM patch or a sample can hold up to 4 macros: lists of values applied one step at a time.
The first value applies at the key on. Then the macro takes one step per tick on a player's voice, and one step every 960 samples (50 Hz) on a program's voice.
The rules are those of the Furnace tracker.

| Offset | Size | Field |
|--------|------|-------|
| `+0` | 1 | Target: 0 volume, 1 arpeggio, 2 pitch, 3-6 TL of operator 1 to 4 (FM only) |
| `+1` | 1 | Length 1-64 |
| `+2` | 1 | Loop point 0-63, 255 = no loop (the last value holds) |
| `+3` | 1 | Release point 0-63, 255 = none |
| `+4` | length | Values, signed 8-bit |

Each macro is padded to 4 bytes. They follow the patch at `+0x3C`, or the sample frames.
Key on and the track check refuse a bad macro with code 2: a target out of range or TL on a sample, a length of 0 or above 64, a loop or release point past the end, a volume above 64 or a TL above 127.

| Target | Effect of a value |
|--------|-------------------|
| Volume | Multiplies the volume: `volume × value / 64` |
| Arpeggio | Adds `value` semitones to the pitch |
| Pitch | Adds `value / 16` semitone to an offset that adds up, kept within ±96 semitones |
| TL | Replaces the TL of the operator |

The arpeggio and pitch macros act on the final pitch, after the effects, in both pitch modes.

Each step:

- while the note is held, a position that reaches the release point goes back to the loop point if the loop point is before it, else it holds;
- at key off, the position jumps to the release point and runs to the end;
- at the end, the position goes back to the loop point if there is one at or after the release point (or no release point), else the last value holds.

A key on or a cut starts every macro again.
After a key off, a volume macro whose release part ends on 0 with no loop stops the voice: `VOICE_STATUS` bit 0 clears.

## Echo

One stereo delay line on the mix, in Audio RAM at `ECHO_OFFSET`, `ECHO_LENGTH` bytes long.
A frame is 4 bytes (left, then right, signed 16-bit), so the delay is `ECHO_LENGTH / 4` samples: 64 KiB gives 16,384 samples, about 0.34 s.

Each output sample, when `ECHO_LENGTH` is not 0:

1. `e` = the frame at the echo position.
2. The output adds `e × ECHO_WET / 256`, unless the echo is muted.
3. The frame at the echo position becomes `echo input + e × ECHO_FEEDBACK / 128`, clipped to 16 bits.
4. The position moves on one frame, and wraps at the end of the buffer.

- The echo input is the sum of the voices with `VOICE_FLAGS` bit 0, after their volume and pan. A muted voice does not reach it.
- Muting the echo removes only its output: the delay line keeps running.
- A store to `ECHO_OFFSET` or `ECHO_LENGTH` starts the position again at the start of the buffer.
- The buffer is ordinary Audio RAM: keep other data out of it. Clearing it (with the DMA or stores) silences the echo tail.
- With `ECHO_LENGTH` = 0, the echo is off and the chip writes nothing.

## Mixing

For each output sample, in integer maths (divisions round toward minus infinity):

1. Each sounding voice gives one value: its FM output or its interpolated sample.
2. `× volume / 64`, the volume macro included, then `× PLAY_VOLUME / 256` for a player's voice.
3. Pan: left `× min(256, 2 × (256 − pan)) / 256`, right `× min(256, 2 × pan) / 256`. A centred voice keeps its full level on both sides.
4. The voices are added. Muted FM or sample voices are left out (they still play, silently).
5. The echo adds its output.
6. `× AUDIO_MASTER / 256`, then clipped to -32768 to 32767.

## Timing and events

- Sample n is made at cycle `n × 375` after the reset, before the CPU instruction of that cycle. A register store at a cycle below `n × 375` is heard in sample n.
- Making a sample costs no CPU cycle. A register access costs one cycle, like any load or store.
- When every thread sleeps, the console skips the idle time but stops at each sample cycle.
- Frame f holds the samples `800 × f` to `800 × f + 799`.

| Event | Value | Raised |
|-------|-------|--------|
| `HW_AUDIO0` to `HW_AUDIO3` | `0x8000_0020` to `0x8000_0023` | At the end of a track of player 0 to 3, and when a play is refused |

`sleep.t` on `HW_AUDIOn` while player n is stopped does not sleep: it acts as `yield.t`, so the end of a track is never missed.
A paused player is not stopped: the thread sleeps.

## Reset

Every voice is free and silent, every player stopped, every register at its reset value: master 256, no mute, echo off.
The output buffer is empty, and Audio RAM is cleared with the rest of memory.

## Example: play a track

The track is asset `ASSET_MUSIC`, copied into Audio RAM at offset 0 without its asset header, then played on player 0 until it ends.

```asm
.include "n32hw.inc"
.include "assets.inc"

.equ DMA0_SRC,        DMA_CH_BASE + DMA_SRC
.equ DMA0_SRC_OFFSET, DMA_CH_BASE + DMA_SRC_OFFSET
.equ DMA0_DST,        DMA_CH_BASE + DMA_DST
.equ DMA0_LEN,        DMA_CH_BASE + DMA_LEN
.equ DMA0_CTL,        DMA_CH_BASE + DMA_CTL
.equ DMA0_STATUS,     DMA_CH_BASE + DMA_STATUS
.equ P0_TRACK,        AUDIO_PLAYER_BASE + PLAY_TRACK
.equ P0_ORDER,        AUDIO_PLAYER_BASE + PLAY_ORDER
.equ P0_CTL,          AUDIO_PLAYER_BASE + PLAY_CTL
.equ P0_STATUS,       AUDIO_PLAYER_BASE + PLAY_STATUS

    # copy the track (a1 = its length) into Audio RAM, skipping the 8-byte asset header
    li    s0, IO_BASE + IO_SLOT_DMA * IO_SLOT_SIZE
    li    t0, ASSET_MUSIC
    sw    t0, DMA0_SRC(s0)
    li    t0, 8
    sw    t0, DMA0_SRC_OFFSET(s0)
    li    t0, MMAP_AUDIO_RAM
    sw    t0, DMA0_DST(s0)
    sw    a1, DMA0_LEN(s0)
    li    t0, DMA_CTL_START
    sw    t0, DMA0_CTL(s0)
wait_copy:
    lw    t0, DMA0_STATUS(s0)
    andi  t0, t0, DMA_STATUS_BUSY
    beqz  t0, play
    li    a0, HW_DMA0
    sleep.t a0, zero
    j     wait_copy

    # play it on player 0, from order 0
play:
    li    s1, IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE
    sw    zero, P0_TRACK(s1)
    sw    zero, P0_ORDER(s1)
    li    t0, PLAY_CTL_PLAY
    sw    t0, P0_CTL(s1)

    # wait for the end; a wake-up does not always mean the end, so test the state again
wait_end:
    lw    t0, P0_STATUS(s1)
    andi  t1, t0, 3
    beqz  t1, ended
    li    a0, HW_AUDIO0
    sleep.t a0, zero
    j     wait_end
ended:
    srli  t0, t0, 8
    andi  t0, t0, 0xFF                      # error code of the play, 0 = played to the end
```

## Example: a sound effect

The program claims sample voice 23 once, then each sound is a key on. The sample is at offset `0x1_0000` in Audio RAM.
The voice groups above voice 15 are past the reach of a `sw` immediate (2047) from the start of the page: point a register at the group.

```asm
.equ VOICE23, IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE + AUDIO_VOICE_BASE + 23 * AUDIO_VOICE_SIZE

    li    s1, IO_BASE + IO_SLOT_AUDIO * IO_SLOT_SIZE
    li    t0, 1 << 23
    sw    t0, AUDIO_CLAIM(s1)               # once, at level start
    li    s2, VOICE23                       # the voice group: its offsets fit in an immediate
    li    t0, 0x1_0000
    sw    t0, VOICE_INSTR(s2)

    # each time the sound plays: note C-4, panned a little to the right
    li    t0, 48
    sw    t0, VOICE_NOTE(s2)
    li    t0, 160
    sw    t0, VOICE_PAN(s2)
    li    t0, VOICE_KEY_ON
    sw    t0, VOICE_KEY(s2)
```

## See also

- [Memory map](memory-map.md)
- [DMA](dma.md)
- [Chunks](cartridge/chunks.md#audio-assets)
- [n32pack manifest](../tools/n32pack/manifest.md)
- [Instructions: sleep.t](cpu/instructions.md#sleept)
- [libvc C API](libvc-api.md#audio)
- [vchost](../host/vchost.md)
- [Console](README.md)
