# Traps

This page describes what the CPU does when an instruction cannot complete: the privilege modes, how a trap is taken, which causes exist, and how `ecall` and `mret` work.

## Overview

A trap stops the current instruction and jumps to a handler written in the program.
The CPU raises traps for errors, `ecall` and `ebreak`.
It can also take interrupts (see [Interrupts](#interrupts)), but no device raises one in this version, so outside the tests the interrupt bit of `mcause` is never set.

A trap runs in the thread that trapped.
It does not switch thread, and the handler sees and changes the registers of that thread.

## Privilege modes

Each thread runs in one of two modes:

| Mode | Value (MPP) | Who | Rights |
|------|-------------|-----|--------|
| M (machine) | 3 | The boot ROM | Every CSR; the memory zones with the M rights of the [memory map](../memory-map.md#access-rights) |
| U (user) | 0 | The game | Only `cycle`, `time`, `instret` (read); the memory zones with the U rights |

- Thread 0 starts in M at reset. `new.t` gives the new thread the mode of the thread that runs it.
- The mode only changes on a trap (to M) and on `mret` (to the mode in MPP). U cannot enter M in another way.
- The mode is per thread: `yield.t` and `sleep.t` keep it.

## Trap entry

When an instruction traps, the CPU does these steps:

1. `mepc` receives the address of the instruction that trapped.
2. `mcause` receives the cause code (see [Causes](#causes)).
3. `mtval` receives a value that goes with the cause (see the `mtval` column of [Causes](#causes)).
4. In `mstatus`: MPIE receives MIE, MIE becomes 0, MPP receives the current mode.
5. The mode becomes M.
6. The PC becomes the value of `mtvec`.

`mtvec` is direct mode only: every trap jumps to the same address. Its bits 1:0 always read 0, and so do the bits 1:0 of `mepc`: a write keeps only the multiple of 4.

The registers are not saved and the CPU does not switch stacks.
The handler must save what it uses; see [Kernel stacks](#kernel-stacks).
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
| 1 | Instruction access fault | A fetch from a zone without the fetch right for the mode. See [Access faults](#access-faults) | The PC |
| 2 | Illegal instruction | An opcode that does not exist, an unassigned encoding of a known opcode, a write to a read-only CSR, an M CSR or `mret` in U | 0 |
| 3 | Breakpoint | `ebreak` | The PC of the `ebreak` |
| 4 | Load address misaligned | A load whose address is not a multiple of its size | The address of the load |
| 5 | Load access fault | A load from a zone without the load right for the mode | The address of the load |
| 6 | Store address misaligned | A store whose address is not a multiple of its size | The address of the store |
| 7 | Store access fault | A store to a zone without the store right for the mode | The address of the store |
| 8 | Environment call from U-mode | `ecall` in U | 0 |
| 11 | Environment call from M-mode | `ecall` in M | 0 |
| 24 | Main thread exit | `end.t` in thread 0 | 0 |
| 25 | Thread spawn error | `new.t` with no Free slot | 0 |
| 26 | Stack overflow | `yield.t`, `sleep.t` or `end.t` when the stack canary has changed. Fatal: every other thread stops | 0 |
| 27 | Deadlock | `sleep.t` or `end.t` when no thread is Ready and none can wake up | 0 |

The values 0 to 8 and 11 are the RISC-V ones.
The values 24 to 27 are specific to the console.

### Access faults

Every fetch, load and store is checked against the rights of its zone, in the [memory map](../memory-map.md#access-rights).
A refused access raises 1 (fetch), 5 (load) or 7 (store); nothing is read or written and `rd` is unchanged.

- A fetch uses the mode of the thread.
- A load or a store uses the **effective mode**: MPP when the thread is in M with MPRV = 1, otherwise the mode of the thread. The ROM sets MPRV = 1, MPP = U to access a game buffer with the rights of the game.
- In U, a thread reaches only its own stack. M reaches every stack.
- An address outside every zone faults in both modes.
- A store to the ROM faults in both modes.

The alignment check comes first: a word at `0x0020_4FFE` raises 4 or 6, not 5 or 7.
An aligned access never crosses a zone edge (edges are multiples of 4 KiB), so the check looks at the zone of the first byte.
The CSRs and the thread state have no addresses: a load or a store cannot reach them.

### Illegal instruction

The CPU raises an illegal instruction trap (2) for:

- an opcode that is not in the [instruction list](README.md#instructions-decoded);
- opcode `0x0F` with a `funct3` other than 0 (`fence`) and 1 (`fence.i`);
- a load with `funct3` 3, 6 or 7, and a store with `funct3` above 2. The CPU checks this before any access;
- a CSR instruction that writes a read-only CSR, or that uses a CSR number not in the list, see [CSR registers](csr.md#access-rules);
- in U, a CSR instruction on a CSR whose number has bits 9:8 not 0 (every M CSR), and `mret`. This check comes before the others;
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

`ecall` raises the trap 8 in U and 11 in M; the PC jumps to `mtvec`.
The CPU does not look at the registers: the handler does, in software.

`mepc` is the address of the `ecall` itself.
To resume after the `ecall`, the handler adds 4 to `mepc` before `mret`.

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

The boot ROM gives more than this: its calls return one value in `a0` and preserve every other register, including `t0` to `t6`.

### Syscalls of the boot ROM

The [boot ROM](../../rom/README.md) handles `ecall` from U (cause 8) as a syscall.
Its trap handler saves the registers of the game on the kernel stack of the thread, runs the call in M, writes `a0`, adds 4 to `mepc` and returns with `mret`.
The numbers, the errors and the calls are in [Boot ROM syscalls](../../rom/syscalls.md).

Every other trap, from U or from M, is fatal: the ROM shows a red crash screen with the cause, its name, the thread, `mepc`, `mtval`, `ra` and `sp`, then stops.
`ecall` from M (cause 11) is one of these. See [Boot ROM: crash screen](../../rom/README.md#crash-screen).

**Rule for every syscall.** Every address a game passes to a syscall (buffer, string, structure, with its full length) is accessed with U rights, never with M rights: with MPRV = 1 and MPP = U, or after a check of the whole range against the U rights. Otherwise a game could make the ROM write a protected zone for it.

## mret

`mret` (`0x3020_0073`) ends a handler. It is an illegal instruction (2) in U. In M:

1. The mode becomes the one in MPP. If it is U, MPRV is cleared.
2. MIE receives MPIE, then MPIE is set to 1.
3. MPP is set to U.
4. The PC becomes `mepc`.

There is no `+ 4`: `mret` resumes at `mepc`, as in RISC-V.
After an `ecall` or an `ebreak`, the handler adds 4 to `mepc` to resume after it.
After a fault, `mret` with an unchanged `mepc` runs the instruction that trapped again.

## Interrupts

The CPU takes interrupts as RISC-V does, but no device sets a `mip` bit yet: devices signal with hardware events (see [Threads](threads.md)).
The rules below are ready for a future source.

| Code | Name | `mie` / `mip` bit |
|------|------|-------------------|
| 3 | Machine software interrupt | 3 (MSIE / MSIP) |
| 7 | Machine timer interrupt | 7 (MTIE / MTIP) |
| 11 | Machine external interrupt | 11 (MEIE / MEIP) |

Before the Running thread fetches an instruction, the CPU computes `mip & mie`.
If it is not 0, and the thread is in U, or in M with `mstatus.MIE` = 1:

1. the CPU picks the pending interrupt with the highest priority: 11, then 3, then 7;
2. it takes a trap (see [Trap entry](#trap-entry)) with `mcause` = `0x8000_0000 | code`, `mepc` = the PC of the instruction not yet run, and `mtval` = 0;
3. the instruction is not run. Taking the interrupt uses one cycle, and it is not counted in `instret`.

`mret` returns to `mepc`, so the interrupted instruction then runs once.

- An interrupt goes to the thread that is Running when the CPU checks. `mstatus.MIE` is per thread.
- While every thread sleeps (the CPU is Idle), a pending interrupt waits, and the first thread that runs takes it. An interrupt never wakes a thread.
- The check happens between two instructions only.

## Kernel stacks

A handler must not push on the `sp` of the game: in U the game chooses it, and could point it at a protected zone.
The ROM RAM holds one 4 KiB kernel stack per thread slot. Its top is `KSTACK_TOP(n)` = `0x0020_1000 + n × 0x1000`.

- The CPU writes `KSTACK_TOP(n)` into `mscratch` of thread `n` at reset (thread 0) and at `new.t` (the new thread).
- U cannot read or write `mscratch`.
- The handler switches stacks itself, the RISC-V way: its first instruction is `csrrw sp, mscratch, sp`, and it swaps back before `mret`.
- The boot ROM keeps `mscratch` at 0 while a thread runs in M (boot, syscall, crash), so after the swap `sp` = 0 tells a trap from M. See [Boot ROM: trap handler](../../rom/README.md#trap-handler).

## Example: a handler for ecall

```asm
.equ CSR_MTVEC, 0x305
.equ CSR_MEPC,  0x341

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
    csrr t0, CSR_MEPC
    addi t0, t0, 4          # resume after the ecall
    csrw CSR_MEPC, t0
    mret
```

## See also

- [CPU](README.md)
- [Threads](threads.md)
- [Instructions](instructions.md)
- [CSR registers](csr.md)
- [Memory map](../memory-map.md)
- [Boot ROM](../../rom/README.md)
