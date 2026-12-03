# Threads

This page describes the 8 threads of the CPU: their states, their context, their stacks and how the CPU moves from one to the next.

## Overview

- The console has one core and 8 threads, numbered 0 to 7.
- Thread 0 is the main thread. It starts at `0x0000_0100` at reset and it cannot end.
- The threads are cooperative. The running thread keeps the CPU until it calls `yield.t`, `sleep.t` or `end.t`.
- There is no scheduler. The next thread is the first ready one after the current thread, in the order 0, 1, ..., 7, 0, ... (round robin).
- Each thread has its own context in the CPU: 32 registers, program counter, state, trap CSRs and counters. See [Thread context](#thread-context).

At reset, thread 0 is Running and the threads 1 to 7 are Free.
A thread is created with `new.t` and it uses the first Free or Dead slot, from 1 to 7.
The instructions are described in [Instructions](instructions.md).

## States

The state of a thread is one of five values, and a thread has one state at a time. A host reads it with `vc_getThreadState`.

| State | Meaning |
|-------|---------|
| Free | The slot is not in use. `new.t` can take it |
| Ready | The thread can run. It waits for its turn |
| Running | The thread runs now. Only one thread is Running |
| Sleeping | The thread waits for an event, a timer, or both |
| Dead | The thread has ended. `new.t` can take the slot again |

`new.t` treats a Dead slot like a Free one, so a slot is available again as soon as its thread ends: a program can start and end threads as often as it needs.
The two states stay separate so a debugger can tell an ended thread from a slot never used.
Thread ids are reused: after a thread ended, a new thread can get its id.

| From | To | Cause |
|------|----|-------|
| Free or Dead | Ready | `new.t` takes the slot |
| Ready | Running | The CPU gives the thread its turn |
| Running | Ready | `yield.t` |
| Running | Sleeping | `sleep.t` |
| Running | Dead | `end.t` |
| Sleeping | Ready | `wake.t`, an event, or the end of the timer |

When the CPU is Idle, no thread is Running, see [CPU](README.md#idle-cpu).

## Thread context

The state of a thread is a context inside the CPU, not in console memory.
No address of the memory map reads or writes it, so a program cannot change it by a load or a store.
The host reads it through the [libvc C API](../libvc-api.md#memory-cpu-and-thread-inspection).

| Field | Content |
|-------|---------|
| `x[0..31]` | The 32 registers. `x0` always reads 0 |
| `pc` | Program counter. For a thread that is not running, the address where it resumes |
| `state` | State of the thread (see [States](#states)) |
| `waitkey` | Event the thread waits for, 0 = none |
| `sleep_until` | Global cycle at which the thread wakes, 0 = none |
| `total_cycles` | Instructions completed by the thread (the `instret` counter) |
| Mode | M or U, see [Privilege modes](traps.md#privilege-modes) |
| Trap state | `mstatus`, `mepc`, `mcause`, `mtval`, `mscratch`: see [CSR registers](csr.md) |

A new thread starts with all its registers at 0, except `sp` (`x2`), which is the top of its stack (see [Stacks](#stacks)), and `a0` (`x10`), which is the value of `rs2` given to `new.t`.
It runs in the mode of the thread that ran `new.t`, and its `mscratch` is its kernel stack top (see [Kernel stacks](traps.md#kernel-stacks)).
In U, a thread can only load and store in its own stack.
`tp` (`x4`) is 0: there is no thread local storage in the console.
`new.t` and the reset set the whole context to these values, so a reused slot shows nothing of its old thread.
At reset, thread 0 has every register at 0 except `sp`.

## Passing data to a thread

`new.t rd, rs1, rs2` gives the new thread one word in `a0`: the value of `rs2`.
To pass more, put the data in a structure (in `.bss`, `.data` or the heap) and pass its address.

`tp` belongs to the program: the console never writes it after `new.t` and the RISC-V ABI never uses it.
A thread can keep the address of its own data there for its whole life:

```asm
.equ CTX_PLAYER, 0          # offsets in the game's per-thread structure
.equ CTX_FRAMES, 4

main:                       # thread 0: its data in .bss
    la   tp, main_ctx
    la   a0, worker_ctx     # structure for the worker
    la   a1, worker
    new.t s1, a1, a0        # the worker starts with a0 = worker_ctx
    ...

worker:
    mv   tp, a0
    lw   t0, CTX_PLAYER(tp)
    ...
```

The size and content of the structure are the program's choice.
Do not pass the address of a buffer on the stack of a thread: in U, another thread cannot reach it (see [Stacks](#stacks)).


## Stacks

Each thread has a stack of 64 KiB (`0x1_0000`) in the stack zone `0x0200_0000` to `0x020F_FFFF`, just above `.text`.
Below each stack is a 64 KiB guard, which is unmapped: any access to it raises an access fault.
The stack grows downward.
The first `sp` is the address just after the stack, so the first push writes at top - 4.

| Thread | Guard | Stack base | Stack top (first `sp`) |
|--------|-------|------------|------------------------|
| 0 | `0x0200_0000` | `0x0201_0000` | `0x0202_0000` |
| 1 | `0x0202_0000` | `0x0203_0000` | `0x0204_0000` |
| 2 | `0x0204_0000` | `0x0205_0000` | `0x0206_0000` |
| 3 | `0x0206_0000` | `0x0207_0000` | `0x0208_0000` |
| 4 | `0x0208_0000` | `0x0209_0000` | `0x020A_0000` |
| 5 | `0x020A_0000` | `0x020B_0000` | `0x020C_0000` |
| 6 | `0x020C_0000` | `0x020D_0000` | `0x020E_0000` |
| 7 | `0x020E_0000` | `0x020F_0000` | `0x0210_0000` |

The guard is at `0x0200_0000 + tid * 0x2_0000`, the base at `0x0201_0000 + tid * 0x2_0000` and the top at `0x0202_0000 + tid * 0x2_0000`.

In U, a thread that runs past the base of its stack lands in its guard, in the stack of another thread, or (thread 0) at the end of `.text`: each of these raises an access fault at the first access (store 7, load 5).
In M nothing stops an overflow except the canary below.

### Stack canary

The first word of each stack (at the base) holds the canary `0xBAAD_F00D`, in plain memory.
The reset and `new.t` write it.
`yield.t`, `sleep.t` (when the thread really sleeps) and `end.t` read it before the thread gives the CPU away.
If the value changed, the stack has overflowed and memory is corrupted, so the overflow is fatal:

1. Every other thread becomes Dead, thread 0 included.
2. The CPU raises a trap (`mcause` 26, see [Traps](traps.md#thread-traps)) on the thread that overflowed. It stays Running and the instruction has no effect: no switch, no sleep, no end.
3. From then on the canary is no longer checked, until the next reset. The trap handler is the only code that runs, and it can wait for the vblank with `sleep.t` (the boot ROM does this to show its error screen).

- With no handler (`mtvec` = 0) the CPU halts, as for any trap.
- A handler that runs `mret` goes back to the thread that overflowed, alone. Do not do it: its memory is corrupted.
- The check finds an overflow that reached the base. It does not stop the overflow.
- The canary is the only thread data in memory: the thread state is in the CPU.
- An overflow of thread `n` runs into the stack of thread `n - 1`. An overflow of thread 0 runs into Video RAM.

## Switching threads

The CPU switches thread in these cases only.

| Event | What happens |
|-------|--------------|
| `yield.t` | The current thread becomes Ready. The CPU picks the next Ready thread. If it is the only one, it runs again |
| `sleep.t` with a waitkey or a duration | The current thread becomes Sleeping. The CPU picks the next Ready thread |
| `end.t` | The current thread becomes Dead. The CPU picks the next Ready thread |

The thread that gives the CPU away resumes at the instruction after the one that switched.
The thread that gets the CPU resumes at its saved `pc`. A new thread starts at the address given to `new.t`.

Before it picks the next thread, a switch wakes the threads whose timer is over.
The timers are checked only then, and while the CPU is Idle: a thread that runs for a long time delays the wake-up of the others.
If no thread is Ready after a `sleep.t` or an `end.t`:

- if a thread sleeps with a timer or on a hardware event, the CPU becomes Idle;
- if not, nothing can wake any thread and the CPU raises the deadlock trap (`mcause` 27).

A trap does not switch thread: the handler runs as the thread that trapped.

## Sleeping and waking

A sleeping thread has a waitkey (an event code), a wake-up cycle, or both.
It wakes at the first of these:

- `wake.t` with the same waitkey, from another thread;
- the host triggers the same event with `vc_triggerEvent`, or a device raises it (`HW_VBLANK`, `HW_DMAn`);
- the global cycle counter reaches `sleep_until`.

A woken thread becomes Ready, and its `waitkey` and `sleep_until` return to 0.
It does not run at once: it waits for the running thread to give the CPU away, or for the Idle CPU to pick it.

The waitkey ranges are in [Instructions](instructions.md#waitkey-values).
A waitkey of 0 means "no event": `wake.t` with a register at 0 wakes the threads that sleep on a timer only.

## See also

- [CPU](README.md)
- [Instructions](instructions.md)
- [CSR registers](csr.md)
- [Traps](traps.md)
- [Memory map](../memory-map.md)
- [libvc C API](../libvc-api.md)
