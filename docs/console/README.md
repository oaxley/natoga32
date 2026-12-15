# Console

This page describes the NATOGA32 console as a program sees it, and links to the pages of each part.

## What a program sees

| Part | What it is |
|------|------------|
| CPU | One 32-bit RISC-V core running at 18 MHz, with 8 cooperative threads. |
| Memory | 64 MiB of RAM in one flat address space, with fixed zones for the ROM, the devices, the program sections and the stacks. |
| Cartridge device | Shows the inserted `.n32` file to the program through a header zone, registers and a 256 KiB window inside one asset. |
| Video chip | Composes a picture at each vblank from backgrounds, sprites, a GP buffer and a text layer, into framebuffer A or B. The host shows it on the screen. |
| DMA | Copies cartridge assets and memory blocks alongside the CPU, 4 bytes per cycle per channel, with an end event. |
| Inputs | 4 controllers, a keyboard, a mouse and 2 light guns, latched once per frame at vblank. |
| MPU | A maths coprocessor with 32-bit floats and its own program, running alongside the CPU. |
| Audio chip | 8 FM voices and 16 sample voices, 4 track players and an echo, mixed to stereo 48 kHz. The host plays the sound. |
| Memory card | A card image of 16 to 128 MiB, read and written by 4 KiB blocks, M only. The host keeps the card file. |

There is no operating system. The boot ROM runs first, and a program talks to the hardware by reading and writing memory and CSR registers.

With every video layer off, a program draws Framebuffer A itself, as the boot ROM does.

## The CPU

- One core, 8 threads. Thread 0 starts at `0x0000_0100` at reset.
- Threads are cooperative: the running thread keeps the CPU until it sleeps, yields or ends.
- The clock is 18 MHz and a frame is 300,000 cycles (60 frames per second).
- Time is counted in cycles. When every thread sleeps, the console skips the time instead of running it.

The details are in [CPU](cpu/README.md), [Threads](cpu/threads.md), [Instructions](cpu/instructions.md), [CSR registers](cpu/csr.md) and [Traps](cpu/traps.md).

## The memory

The RAM is split in zones, from the 2 MiB ROM at `0x0000_0000` to the thread stacks that end at `0x020F_FFFF`.
The CSRs and the thread state are not in memory. The cartridge zones are read-only.
See the [memory map](memory-map.md).

## The cartridge

A cartridge is a `.n32` file built with `n32asm` and `n32pack`.
The console checks it at reset, then a program reads its chunk index in the header zone and its assets through the window.
See [Cartridge](cartridge/README.md).

## Running the console

The host owns the loop. It creates the console, loads the ROM and a cartridge, resets it, then asks for one frame at a time.
After each frame, the vblank event wakes the threads that wait for it, and the host copies the shown framebuffer to the screen.

## The video chip

The video chip has 4 screen modes, two framebuffers, 4 tile backgrounds, 2,048 sprites, a GP buffer and a text layer.
It composes the picture at vblank, at no CPU cost. See [Video chip](video.md).
See the [libvc C API](libvc-api.md) for the functions, and [vchost](../host/vchost.md) for the host program.

## The DMA

The DMA has 4 channels. Channel 0 copies a part of a cartridge asset into memory, channel 1 copies to and from the memory card, channel 2 to and from the MPU, channel 3 copies memory to memory.
A copy runs alongside the CPU and ends with the event `HW_DMAn`. See [DMA](dma.md).

## The audio chip

The audio chip plays tracks (MOD, FM or mixed) on 4 players, and sound effects on the voices the program claims.
The program loads its data into Audio RAM with the DMA, then writes commands to the chip. A track end raises `HW_AUDIOn`. See [Audio](audio.md).

## The inputs

The input device shows 4 controllers, a keyboard with a 64-character text buffer, a mouse and 2 light guns.
The host passes their state at any time; the device latches it at each vblank, before `HW_VBLANK`. See [Inputs](inputs.md).

## The MPU

The MPU is a second processor for floating-point maths: the CPU has no floats.
The game loads a routine into it with DMA channel 2, passes parameters in a mailbox, starts it, and sleeps on `HW_MPU` until it halts. See [MPU](mpu/README.md).

## The memory card

The memory card device reads and writes one 4 KiB block of the card at a time, into a page buffer that DMA channel 1 copies to and from memory. A command ends with `HW_MEMCARD`.
Only M reaches it: the boot ROM will give games their files through syscalls. See [Memory card](memory-card/README.md).

## See also

- [Memory map](memory-map.md)
- [libvc C API](libvc-api.md)
- [Video chip](video.md)
- [DMA](dma.md)
- [Inputs](inputs.md)
- [MPU](mpu/README.md)
- [Memory card](memory-card/README.md)
- [CPU](cpu/README.md)
- [Cartridge](cartridge/README.md)
- [Boot ROM](../rom/README.md)
- [Design principles](../overview/principles.md)
- [Architecture](../overview/architecture.md)
- [Documentation index](../README.md)
