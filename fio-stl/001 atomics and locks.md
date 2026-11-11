# Atomics and Locks

Concurrency primitives live in [`./000 core.h`](./000%20core.h). The lock selector that chooses between spinlocks and OS mutexes is in [`./001 header.h`](./001%20header.h).

## Atomic operations

All atomic macros use sequentially consistent ordering, except `fio_atomic_load` (acquire) and `fio_atomic_store` (release). They work on a pointer to the object and return the **previous** value, unless the name ends in `_fetch`, in which case they return the **new** value.

### Load and exchange

| Macro | Returns | Notes |
|---|---|---|
| `fio_atomic_load(dest, p_obj)` | assigns value to `dest` Acquire read of `*p_obj`; never writes memory (no CAS loop). |
| `fio_atomic_store(p_obj, value)` | nothing | Release write of `*p_obj = value`; earlier reads / writes can't move after it. Never reads memory (no CAS loop). |
| `fio_atomic_exchange(p_obj, value)` | previous value | Atomically sets `*p_obj = value`. |
| `fio_atomic_compare_exchange_p(p_obj, p_expected, p_desired)` | `1` on success, `0` on failure | System-specific compare-and-swap. `p_expected` may be overwritten with the current value. |

### Arithmetic and logic

| Macro | Operation | Returns |
|---|---|---|
| `fio_atomic_add(p_obj, value)` | `*p_obj += value` | previous value |
| `fio_atomic_sub(p_obj, value)` | `*p_obj -= value` | previous value |
| `fio_atomic_and(p_obj, value)` | `*p_obj &= value` | previous value |
| `fio_atomic_or(p_obj, value)` | `*p_obj \|= value` | previous value |
| `fio_atomic_xor(p_obj, value)` | `*p_obj ^= value` | previous value |
| `fio_atomic_add_fetch(p_obj, value)` | `*p_obj += value` | new value |
| `fio_atomic_sub_fetch(p_obj, value)` | `*p_obj -= value` | new value |
| `fio_atomic_and_fetch(p_obj, value)` | `*p_obj &= value` | new value |
| `fio_atomic_or_fetch(p_obj, value)` | `*p_obj \|= value` | new value |
| `fio_atomic_xor_fetch(p_obj, value)` | `*p_obj ^= value` | new value |

The implementation prefers GCC/Clang `__atomic` builtins, falls back to legacy `__sync` builtins, then MSVC `Interlocked` intrinsics. These macros operate on plain (non-`_Atomic`) objects, so C11 `stdatomic.h` is not a valid backend: a C11 compiler with none of these primitives stops with an `#error`.

## Spinlocks

The spinlock is a single word, `fio_lock_i`. Embed it wherever it's needed: inside a struct, a lock usually shares a cache line with the data it protects, which is what the lock holder wants.

For global or static locks, use `fio_lock_line_s`. It wraps a `fio_lock_i` in a whole cache line (`FIO_CACHE_LINE_SIZE` bytes, aligned to that size), so threads spinning on the lock never contend for the cache line of nearby data or of a neighbouring lock.

| Type / macro | Meaning |
|---|---|
| `fio_lock_i` | Spinlock type (`volatile size_t`). |
| `fio_lock_line_s` | Cache-line spinlock: `{ fio_lock_i lock; padding }`, aligned to `FIO_CACHE_LINE_SIZE`. Pass `&x.lock` to the lock functions. |
| `FIO_LOCK_INIT` | Initializer and reset value: `0`. Use `fio_lock_i l = FIO_LOCK_INIT;` or `fio_lock_line_s g = {FIO_LOCK_INIT};`. To reset a lock, assign it: `l = FIO_LOCK_INIT;` or `g.lock = FIO_LOCK_INIT;`. |
| `FIO_CACHE_LINE_SIZE` | Size and alignment of `fio_lock_line_s`. See [version and settings](./001%20version%20and%20settings.md). |

Use `fio_lock_line_s` only where its alignment is honoured, which is static storage: globals, `static` variables and static arrays. Heap memory from `malloc` (or the facil.io allocator) is usually less aligned than a cache line, and a struct embedding `fio_lock_line_s` inherits the cache-line alignment and grows to whole cache lines. Embed a plain `fio_lock_i` in heap-allocated structs.

### Lock API

| Function | Behavior |
|---|---|
| `bool fio_trylock(fio_lock_i *lock)` | Try to acquire the lock. Returns `0` on success, `1` if it is already held. Reads the lock before writing to it, so a failed attempt doesn't take the cache line in exclusive mode. |
| `void fio_lock(fio_lock_i *lock)` | Busy-wait until the lock is acquired. Calls `FIO_THREAD_YIELD()` between attempts and, periodically, `FIO_THREAD_RESCHEDULE()`. Avoid long waits. |
| `bool fio_unlock(fio_lock_i *lock)` | Release the lock. Returns non-zero if the lock wasn't held (an unbalanced unlock), otherwise `0`. |
| `bool fio_is_locked(fio_lock_i *lock)` | Returns non-zero if the lock is held. |

`lock` must point to a valid lock. Passing `NULL` is undefined.

The lock is not recursive. It is not fair: waiters are not served in arrival order.

## Atomic bitmap access

Operate on a single bit inside a byte array. All four helpers are atomic at the byte level.

| Function | Behavior |
|---|---|
| `uint8_t fio_atomic_bit_get(void *map, size_t bit)` | Read bit `bit` from `map`. |
| `void fio_atomic_bit_set(void *map, size_t bit)` | Set bit `bit` to `1`. |
| `void fio_atomic_bit_unset(void *map, size_t bit)` | Set bit `bit` to `0`. |
| `void fio_atomic_bit_flip(void *map, size_t bit)` | Toggle bit `bit`. |

## Lock selector

[`./001 header.h`](./001%20header.h) chooses between facil.io spinlocks and OS mutexes. The default is spinlocks unless `FIO_USE_THREAD_MUTEX` is set to `1`.

| Macro | Purpose |
|---|---|
| `FIO_USE_THREAD_MUTEX_TMP` | Per-include override. Defaults to `FIO_USE_THREAD_MUTEX`. |
| `FIO_THREADS` | Defined when OS mutexes are selected. |

Modules that need thread safety use the selected lock type internally.

## Thread scheduling hints

Defined in [`./000 core.h`](./000%20core.h) and used by the spinlock back-off loops.

| Macro | Behavior |
|---|---|
| `FIO_THREAD_WAIT(nano_sec)` | Sleep the current thread for about `nano_sec` nanoseconds. POSIX uses `nanosleep`; Windows uses `Sleep` (rounded up to at least 1 ms). |
| `FIO_THREAD_YIELD()` | Hint to the CPU that the thread is spinning. Emits `pause` on x86, `yield` on ARM, calls `YieldProcessor()` on MSVC, or falls back to `sched_yield()` on POSIX. |
| `FIO_THREAD_RESCHEDULE()` | Short sleep via `FIO_THREAD_WAIT(4)`. Used periodically by `fio_lock` to back off without fully suspending the thread. |
