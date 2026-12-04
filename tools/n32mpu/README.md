# n32mpu

The assembler of the NATOGA32 MPU (the vector coprocessor). The syntax and the
instruction set are in [docs/console/mpu/isa.md](../../docs/console/mpu/isa.md).

## Building

```bash
cd tools/n32mpu
go build -o n32mpu .
```

CMake builds it as the target `vc_n32mpu`, next to `n32asm` and `n32pack`.

## Usage

```bash
./n32mpu -o dot.mpuc -inc dot.inc testdata/dot.s   # assemble
./n32mpu -d dot.mpuc                               # list an MPUC payload
```

| Option | Meaning |
|---|---|
| `-o file` | Output file (default `a.mpuc`) |
| `-f mpuc` | Output format; `mpuc` is the only one |
| `-inc file` | Also write the `.global` labels as an `n32asm` include file |
| `-I dir` | Directory searched by `.include` after the source's directory (repeatable) |
| `-d` | List an MPUC payload: P disassembled, X and Y in hex with their float value |

The MPUC payload is a list of sections, one per run of consecutive words, P
then X then Y (kinds 1, 2, 3). Each section loads at its DMA channel 2 device
offset: P at `0x0`, X at `0x1_0000`, Y at `0x2_0000`.

The include file gives, for each global label, `NAME` = its word address, and
for X and Y labels also `NAME_DMA` = its DMA device offset.

Float constants cannot be named with `.equ` (integers only); use a macro:

```asm
        .macro HALF
        0.5
        .endm
        li      f0, HALF
```
