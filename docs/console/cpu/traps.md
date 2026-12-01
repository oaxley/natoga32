# Traps

This page describes what the CPU does when an instruction cannot complete: how a trap is taken, which causes exist, and how `ecall` and `mret` work.

## Overview

A trap stops the current instruction and jumps to a handler written in the program.
The CPU raises traps for errors, `ecall` and `ebreak`.
It raises no interrupt: the interrupt bit of `mcause` is never set today.

A trap runs in the thread that trapped.
It does not switch thread, and the handler sees and changes the registers of that thread.

## Trap entry

When an instruction traps, the CPU does these steps:

1. `mepc` receives the address of the instruction that trapped.
2. `mcause` receives the cause code (see [Causes](#causes)).
3. `mtval` receives a value that goes with the cause (see the `mtval` column of [Causes](#causes)).
4. The PC becomes the value of `mtvec`.

`mtvec` is direct mode only: every trap jumps to the same address. Its bits 1:0 always read 0, and so do the bits 1:0 of `mepc`: a write keeps only the multiple of 4.

The registers are not saved and `mstatus` is not changed.
The handler must save what it uses.
`mepc`, `mcause`, `mtval` and `mstatus` are per thread: a trap writes them for the thread that trapped, and the other threads keep theirs.

The instruction that trapped has no other effect:

- the destination register is unchanged and memory is not written;
- the PC does not move to the next instruction;
- the instruction is not counted in `instret`. See [CPU](README.md#cycle-counters).

If a second trap happens in the handler, it overwrites `mepc`, `mcause` and `mtval`.
The CSRs are described in [CSR registers](csr.md).

## Trap without a handler

`mtvec` is 0 at reset.
A trap taken while `mtvec` is 0 halts the CPU:

- `mepc`, `mcause` and `mtval` are set as usual;
- the PC stays on the instruction that trapped;
- the CPU stays Halted until the next reset;
- the console goes to its error state with the text `CPU halted due to exception`.

For this reason, a program sets `mtvec` first, with `csrw`.
The address 0 cannot be a handler.

## Causes

| `mcause` | Name | Raised by | `mtval` |
|----------|------|-----------|---------|
| 0 | Instruction address misaligned | A taken branch, `jal`, `jalr` or `new.t` whose target is not a multiple of 4. See [Alignment](#alignment) | The target |
| 1 | Instruction access fault | A fetch where the 4 bytes at the PC touch the cartridge control zone or the cartridge window | The PC |
| 2 | Illegal instruction | An opcode that does not exist, an unassigned encoding of a known opcode, a write to a read-only CSR | 0 |
| 3 | Breakpoint | `ebreak` | The PC of the `ebreak` |
| 4 | Load address misaligned | A load whose address is not a multiple of its size | The address of the load |
| 5 | Load access fault | A load that crosses the edge of a cartridge zone | The address of the load |
| 6 | Store address misaligned | A store whose address is not a multiple of its size | The address of the store |
| 7 | Store access fault | A store that touches a cartridge zone | The address of the store |
| 11 | Environment call from M-mode | `ecall` | 0 |
| 24 | Main thread exit | `end.t` in thread 0 | 0 |
| 25 | Thread spawn error | `new.t` with no Free slot | 0 |
| 26 | Stack overflow | `yield.t`, `sleep.t` or `end.t` when the stack canary has changed. Fatal: every other thread stops | 0 |
| 27 | Deadlock | `sleep.t` or `end.t` when no thread is Ready and none can wake up | 0 |

The values 0 to 7 and 11 are the RISC-V ones.
The values 24 to 27 are specific to the console.

### Access faults

The rules for the zones are in the [memory map](../memory-map.md).
For a program:

| Access | Result |
|--------|--------|
| Load fully inside the cartridge control zone or the cartridge window | Works. The window is read through `cartbank` |
| Aligned load that starts outside a cartridge zone and ends inside it, or the reverse | Load access fault (5). Zone edges are multiples of 4, so an aligned load never does this: a load across an edge is misaligned (4) first |
| Store that touches the cartridge control zone or the cartridge window | Store access fault (7) |
| Fetch that touches the cartridge control zone or the cartridge window | Instruction access fault (1) |

The alignment check comes first: a word at `0x0020_4FFE` raises 4 or 6, not 5 or 7.
The check uses the size of the access (1, 2 or 4 bytes).
Outside these rules, there is no access fault: an address beyond the 32 MiB reads 0 and a write is ignored.
The CSR zone and the thread state have no addresses: a load or a store cannot reach them.

### Illegal instruction

The CPU raises an illegal instruction trap (2) for:

- an opcode that is not in the [instruction list](README.md#instructions-decoded);
- opcode `0x0F` with a `funct3` other than 0 (`fence`) and 1 (`fence.i`);
- a load with `funct3` 3, 6 or 7, and a store with `funct3` above 2. The CPU checks this before any access;
- a CSR instruction that writes a read-only CSR, or that uses a CSR number not in the list, see [CSR registers](csr.md#access-rules);
- a known opcode with an unassigned `funct3`, `funct7` or `rs2` field, see [CPU](README.md#what-the-cpu-does-with-the-rest).

### Alignment

The CPU has no compressed instructions and does not support misaligned accesses, as RISC-V without the C extension:

- `lh`, `lhu`, `sh` need an address multiple of 2; `lw`, `sw` a multiple of 4. `lb`, `lbu`, `sb` have no rule. Otherwise: trap 4 (load) or 6 (store), nothing is read or written.
- The target of a taken branch, `jal`, `jalr` (after clearing bit 0) and the entry of `new.t` must be a multiple of 4. Otherwise: trap 0 on the jump itself, `mepc` = the jump, `rd` unchanged, no thread created. A branch that is not taken never traps.

So the PC of a thread is always a multiple of 4.

### `ebreak` and `wfi`

- `ebreak` raises the trap 3, `mepc` = `mtval` = its address. A handler that wants to go on resumes after it.
- `wfi` is a hint: it does nothing and the PC moves to the next instruction. Threads wait with `sleep.t`.

### Thread traps

| `mcause` | When | State after the trap |
|----------|------|----------------------|
| 24 | Thread 0 calls `end.t` | Thread 0 keeps running |
| 25 | `new.t` finds no Free slot | `rd` is unchanged |
| 26 | `yield.t`, `sleep.t` or `end.t` finds the canary changed | Every other thread is Dead. The thread stays Running and the instruction has no effect. See [Stack canary](threads.md#stack-canary) |
| 27 | After `sleep.t` or `end.t`, no thread is Ready and no thread waits for a hardware event or a timer | The trap runs in the thread that tried to switch. Its state is already Sleeping or Dead |

For 24 to 27, `mepc` is the address of the thread instruction.
The instructions are in [Instructions](instructions.md), the stacks in [Threads](threads.md).

## ecall

`ecall` raises the trap 11 and the PC jumps to `mtvec`.
The CPU does not look at the registers: the handler does, in software.

`mepc` is the address of the `ecall` itself.
The handler ends with `mret`, which resumes at `mepc + 4`, the instruction after the `ecall`.
The handler does not add 4 to `mepc` (see [mret](#mret)).

### Calling convention

The call follows the standard RISC-V convention.
The CPU does not check it, the program and its handler agree on it.

| Register | Role |
|----------|------|
| `a7` | Call number |
| `a0` to `a6` | Arguments |
| `a0` | Return value (`a1` for a second value, or the high half of a 64-bit value) |

A call behaves like a function call:

- the handler may overwrite `t0` to `t6`, so the caller saves them if it needs them;
- `a0` (and `a1` when used) receive the result;
- every other register is preserved, including `ra`, `sp`, `gp`, `tp` and `s0` to `s11`.

Syscall numbers are not defined yet.
The [boot ROM](../../rom/README.md) has no syscall handler: its trap handler shows an error screen and the value of `mcause`, for every trap.

## mret

`mret` (`0x3020_0073`) ends a handler.

- The PC becomes `mepc + 4`.
- In `mstatus`, bit 3 (MIE) receives bit 7 (MPIE), then bit 7 (MPIE) is set to 1.

The `+ 4` is part of the instruction, whatever the cause of the trap.
It is what a handler for `ecall` needs: the program resumes after the `ecall`.
After another trap (a fault, an illegal instruction), `mret` also skips the instruction that trapped.
A handler that wants to run it again, or to resume somewhere else, writes `mepc` before `mret`: to resume at the address `x`, it writes `x - 4`.

The trap entry does not change `mstatus`, so its bits only follow what the program wrote.

## Example: a handler for ecall

```asm
.equ CSR_MTVEC, 0x305

.text
.global main
main:
    la   t0, handler
    csrw CSR_MTVEC, t0
    li   a7, 1              # call number, chosen by the program
    li   a0, 5              # argument
    ecall
    mv   s1, a0             # s1 = 6, the handler added 1
done:
    j    done

handler:
    addi a0, a0, 1          # result in a0
    mret                    # resumes after the ecall
```

## See also

- [CPU](README.md)
- [Threads](threads.md)
- [Instructions](instructions.md)
- [CSR registers](csr.md)
- [Memory map](../memory-map.md)
- [Boot ROM](../../rom/README.md)
