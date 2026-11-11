# Static Scratch Allocator

A tiny, statically-backed allocator for short-lived temporary buffers.

Use it when you need a quick buffer you can return to a caller that should not be freed by the caller, or as a safer alternative to `alloca` for data that only needs to stay valid until the next few function calls.

The implementation is in [`./000 core.h`](./000%20core.h).

## `FIO_STATIC_ALLOC_SAFE_CONCURRENCY_MAX`

```c
#ifndef FIO_STATIC_ALLOC_SAFE_CONCURRENCY_MAX
#define FIO_STATIC_ALLOC_SAFE_CONCURRENCY_MAX 256
#endif
```

Default slot count for library allocators that explicitly pass it as the fourth argument to `FIO_STATIC_ALLOC_DEF`.

`FIO_STATIC_ALLOC_DEF` does not use this setting implicitly. For each allocator, choose its `max_concurrent_allocations` argument according to the number of short-lived slots that may be outstanding at once. Raise this setting only when an allocator uses it and its slots are being reused too early.

## `FIO_STATIC_ALLOC_DEF`

```c
#define FIO_STATIC_ALLOC_DEF(name, type_T, units_per_allocation, max_concurrent_allocations)
```

Defines a static allocator named `name`.

```c
static type_T *name(size_t count);
```

The generated function returns an aligned `type_T *` to a slot containing `units_per_allocation` elements. Its `count` argument advances the atomic round-robin position by that number of slots; it does not change the size of the returned slot. Passing `0` returns the first slot without advancing the position.

- `name` — the allocator function name.
- `type_T` — the element type of each slot.
- `units_per_allocation` — number of `type_T` elements in each slot.
- `max_concurrent_allocations` — number of round-robin slots available before reuse.

The logical arena capacity reported by `name##_size()` is:

```
max_concurrent_allocations * units_per_allocation
```

## Generated API

The macro produces two functions:

- **`type_T *name(size_t count)`** — returns a pointer to a slot selected from the static round-robin buffer. No matching free exists; the memory is static and reused automatically.
- **`size_t name##_size(void)`** — returns the logical arena capacity in `type_T` units.

There is no generated `name##_free`, `name##_reset`, or similar helper. The buffer is managed by an atomic position counter and wraps around after `max_concurrent_allocations` slots.

## Example

```c
FIO_STATIC_ALLOC_DEF(numer2hex_allocator,
                     char,
                     19,
                     FIO_STATIC_ALLOC_SAFE_CONCURRENCY_MAX);

char *ntos16(uint16_t n) {
  char *buf = numer2hex_allocator(1);
  buf[0] = '0';
  buf[1] = 'x';
  fio_ltoa16u(buf + 2, n, 16);
  buf[18] = 0;
  return buf;
}
```

The returned string is valid only until the allocator wraps around. A similar pattern is used by `fiobj_num2cstr` for temporary conversions.

## Thread Safety

The allocator is only "good enough" thread-safe. The atomic position counter protects the round-robin index, but the safety window is bounded by the allocator's `max_concurrent_allocations` argument. Keep slots short-lived and do not hold a returned pointer across too many calls or threads.

## `FIO_STATIC_SAFE_ALLOC_DEF`

```c
#define FIO_STATIC_SAFE_ALLOC_DEF(name, type_T, units_per_allocation, max_concurrent_allocations)
```

Defines a static pool of reusable scratch slots with explicit checkout and release.

Unlike `FIO_STATIC_ALLOC_DEF`, a slot stays yours until you release it. When every slot is in use, checkout returns `NULL` instead of handing out a slot that is still in use.

- `name` — prefix for the generated function names.
- `type_T` — the element type of each slot.
- `units_per_allocation` — number of `type_T` elements in each slot.
- `max_concurrent_allocations` — number of slots in the pool.

Both counts must be greater than 0 (checked at compile time).

### Generated API

The macro produces three `static` functions:

- **`type_T *name##_try(void)`** — checks out a slot and returns it, or `NULL` if all slots are in use. The slot is not cleared and may hold data from an earlier use.
- **`void name##_free(type_T *ptr)`** — returns a slot from `name##_try` to the pool. `NULL` and other pointers are ignored.
- **`size_t name##_size(void)`** — returns the pool's capacity in `type_T` units (`max_concurrent_allocations * units_per_allocation`).

### Example

```c
FIO_STATIC_SAFE_ALLOC_DEF(my_scratch, uint8_t, 4096, 16);

size_t work(const void *in, size_t len) {
  uint8_t *slot = my_scratch_try();
  if (!slot)
    return 0; /* all slots in use: fall back (e.g. skip compression) */
  size_t r = do_work(slot, in, len);
  my_scratch_free(slot);
  return r;
}
```

### Thread Safety

All functions can be called from any thread. Each checked-out slot belongs to one caller until `name##_free`. Callers must handle `NULL` when many threads use the pool at once.

## `FIO_STATIC_PAGE_ALLOC_DEF`

```c
#define FIO_STATIC_PAGE_ALLOC_DEF(extern, name, page_log, total_bytes)
#define FIO_STATIC_PAGE_ALLOC_DEC(extern, name, page_log, total_bytes)
```

Defines a page allocator backed by a fixed, static memory arena. Use it when memory must come from a preallocated pool instead of the system.

`FIO_STATIC_PAGE_ALLOC_DEF` defines the functions. Use it once per arena. `FIO_STATIC_PAGE_ALLOC_DEC` only declares them, for use in other translation units.

- `extern` — linkage prefix for the generated functions, e.g. `FIO_SFUNC` or `static`. Leave it empty for external linkage.
- `name` — prefix for the generated function names.
- `page_log` — page size as a power of two (`12` means 4 KiB pages).
- `total_bytes` — arena size, a compile-time constant. Must be at least four pages: allocations need at least page alignment, and fail when their alignment exceeds a quarter of the arena.

Every allocation is rounded up to whole pages and is at least page-aligned. A single allocation may use at most half the arena.

### Generated API

The macro produces four functions, each prefixed with `extern`:

- **`void *name##_alloc(size_t bytes, size_t aligned)`** — allocates zeroed memory. `aligned` is a power-of-two byte alignment, up to a quarter of the arena; 0 means page alignment. Returns `NULL` if `bytes` is 0 or on failure. On failure, `errno` is `ENOMEM` (no room) or `EINVAL` (alignment too large).
- **`void *name##_realloc(void *old, size_t old_bytes, size_t new_bytes, size_t aligned_hint)`** — resizes memory from `name##_alloc`, keeping existing data up to the smaller length. New pages are zeroed. `NULL` `old` allocates; zero `new_bytes` frees `old` and returns `NULL`. `aligned_hint` applies only if the memory has to move. Returns the resized memory, which may have moved. On failure, returns `NULL` and `old` remains valid and unchanged.
- **`int name##_free(void *mem, size_t bytes)`** — frees memory from `name##_alloc` or `name##_realloc`. `NULL` is ignored. Returns 0 on success, or -1 on error (`EINVAL` for memory outside the arena, `EBADF` for memory that was already free).
- **`void name##_on_fork(void *ignored)`** — resets the allocator's lock. Call it in the child process after `fork`.

`old_bytes` and `bytes` must be the length used when the memory was allocated (or last resized). A wrong length or a double free may corrupt other allocations.

### Example

```c
FIO_STATIC_PAGE_ALLOC_DEF(FIO_SFUNC, my_pages, 12, (size_t)1 << 20)

void work(void) {
  uint8_t *buf = my_pages_alloc(10000, 0); /* three zeroed 4 KiB pages */
  if (!buf)
    return;
  /* ... */
  my_pages_free(buf, 10000);
}
```

### Thread Safety

Different allocations can be used from different threads. Calls that use the same allocation must be synchronized by the caller.
