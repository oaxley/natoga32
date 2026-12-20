# SDK `time.s` and `thread.s` — time and threads

This page describes `sdk/lib/time.s` (prefix `time_`), `sdk/lib/thread.s` (prefix `thr_`) and their macros in `n32sdk.inc` (spec 16 3.14).

## Overview

- **Time.** The `time` CSR counts 3 MHz ticks since the reset: the cycle counter divided by 6.
  One frame is exactly 50,000 ticks; `TIME_TICKS_PER_MS` (3,000) ticks make a millisecond.
  The value is 64 bits wide: `time_read` and `time_now` read both halves safely.
- **Threads.** Threads are cooperative: a thread keeps the CPU until it runs `yield.t`, `sleep.t` or `end.t`.
  Thread 0 runs the game; up to 7 more threads can run (ids 1 to 7).
  See [Threads](../console/cpu/threads.md) for the hardware.
- **Mutex.** A word: 0 = free, else the owner's thread id + 1. A zero word (for example in `.bss`) is a free mutex.

`time.s` includes `n32sdk.inc`; `thread.s` includes `n32sdk.inc` and `debug.s`.
Every routine follows the SDK calling convention and uses no stack.

## Macros

| Macro | Operands | What it does | Changes |
|-------|----------|--------------|---------|
| `time_read lo, hi, tmp` | 3 different registers | `rdtimeh hi`, `rdtime lo`, `rdtimeh tmp`, again while `tmp` ≠ `hi` | `lo`, `hi`, `tmp` |
| `thr_start entry, data` | 2 registers | `new.t a0, entry, data`: starts a thread at `entry` with `a0` = `data`; `a0` = its id | `a0` |
| `thr_start_l label, data` | label, register (not `t0`) | `la t0, label`, then as `thr_start` | `a0`, `t0` |
| `thr_enter` | none | First line of a thread entry: `mv tp, a0` | `tp` |

When no thread slot is free, `new.t` raises a fatal trap (`mcause` 25): the game knows how many threads it runs.
A thread ends with `end.t`; its slot can then be used again.

```asm
    la s1, worker_data
    thr_start_l worker, s1
    ...

worker:
    thr_enter               ; tp = worker_data
    ...
    end.t
```

## Routines

| Routine | Arguments | Result | Gives the CPU away | Changes |
|---------|-----------|--------|--------------------|---------|
| `time_now()` | none | `a0` = time low, `a1` = time high | no | `t0`, `a0`, `a1` |
| `thr_yield()` | none | none | yes | nothing |
| `thr_wait_frame()` | none | none | yes | `t0` |
| `thr_wait_frames(n)` | `a0` = n, unsigned | none | yes (not when n = 0) | `t0`, `a0` |
| `thr_sleep(cycles)` | `a0` = cycles, unsigned | none | yes (not when 0) | nothing |
| `thr_signal(key)` | `a0` = key | none | no | nothing |
| `thr_wait(key)` | `a0` = key | none | yes (not when 0) | nothing |
| `thr_lock(m)` | `a0` = mutex address | none | yes, while the mutex is held | `t0`, `t1`, `a0`, `ra` |
| `thr_unlock(m)` | `a0` = mutex address | none | no | `t0`, `t1`, `a0`, `ra` |

`thr_lock` and `thr_unlock` change `a0` and `ra` only when they fail (they call `dbg_fail`).

### `time_now`

Returns the 64-bit time in `a0` (low) and `a1` (high), read with `time_read`.
The high word changes every 1,431 seconds (about 24 minutes).
For a short delay, the low words are enough: `later - earlier` is right across a wrap.

### `thr_yield`

Runs `yield.t`: the other Ready threads run, then this one goes on.
When it is the only Ready thread, it goes on at once.

### `thr_wait_frame` and `thr_wait_frames`

`thr_wait_frame` sleeps until the next vblank (`sleep.t HW_VBLANK, zero`).
It always sleeps until the next one, even if a vblank just happened.

`thr_wait_frames(n)` waits `n` vblanks.
`n` = 0 returns at once and does not give the CPU away.

### `thr_sleep`

Sleeps for `a0` cycles (`sleep.t zero, a0`), counted from the call.
The thread wakes at the first thread switch or idle tick after that cycle: a thread that runs long delays the wake-up.
0 does nothing and does not give the CPU away.
`CYCLES_PER_FRAME` (300,000) cycles make one frame.

### `thr_signal` and `thr_wait`

`thr_wait(key)` sleeps until a thread runs `thr_signal` with the same key (`sleep.t key, zero` and `wake.t key`).
`thr_signal` makes every thread waiting on the key Ready, but does not give the CPU away: they run at the next switch.

- The key is used as given. A software key has bit 31 = 0: a RAM address (to wait on a variable) or a number the game picks, for example in `0x1000_0000`–`0x1FFF_FFFF`.
  A key with bit 31 = 1 is a hardware event.
- A signal is not kept: `thr_signal` before the `thr_wait` wakes nothing. Test the condition in a loop around `thr_wait`.
- Key 0 means no event: `thr_wait(0)` does nothing.
- If every thread waits on a software key, nothing can wake them: the CPU raises the deadlock trap (`mcause` 27).

## Mutex

Use a mutex only around a section that **gives the CPU away** inside (an asset load, a memory card save, a `thr_wait_frame`).
Code that does not give the CPU away cannot be interrupted by another thread, so it needs no lock.

```asm
.bss
.align 3
save_lock:  .space 4

.text
    la a0, save_lock
    call thr_lock
    ; ... a card save: gives the CPU away ...
    la a0, save_lock
    call thr_unlock
```

### `thr_lock`

Takes the mutex at `a0` (a 4-aligned word).
While another thread holds it, the thread sleeps with the mutex address as key and tests again when woken.
Then it stores its id + 1 in the word.
The test and the store are never split, because no other thread runs between them.

- If the mutex is free, `thr_lock` does not give the CPU away.
- Locking a mutex the thread already holds calls `dbg_fail("thr_lock: already held")`: there is no recursive lock.

### `thr_unlock`

Stores 0 in the word, then wakes every thread that waits for the mutex (`wake.t m`).
Each of them tests the word again when it runs: the first one takes it, the others sleep again.
`thr_unlock` does not give the CPU away, so the waiters run at the next switch.

- Unlocking a mutex the thread does not hold (a free one, or one held by another thread) calls `dbg_fail("thr_unlock: not the owner")`.
- A thread that ends while it holds a mutex never frees it: unlock before `end.t`.

## See also

- [SDK](README.md)
- [debug](debug.md)
- [Threads](../console/cpu/threads.md)
- [Thread instructions](../console/cpu/instructions.md)
- [CSR registers](../console/cpu/csr.md)
