# Task and Timer Queues

```c
#define FIO_QUEUE
#include "fio-stl.h"
```

A thread-safe MPMC task queue built from linked task blocks, plus a timer queue that moves due events into a task queue. Worker threads can be attached to drain the queue in the background.

---

## Configuration

#### `FIO_QUEUE_RESERVED_TASK_COUNT`

```c
#define FIO_QUEUE_RESERVED_TASK_COUNT 524288
```

The number of tasks reserved in a static, process-wide pool of task blocks (shared by all queues). Each block fits a 4 KiB page.

Blocks are allocated lazily: a queue owns no block until its first push. When a queue drains, it keeps its last block for reuse; `fio_queue_destroy` frees it.

#### `FIO_QUEUE_DYNAMIC_ALLOC`

```c
#define FIO_QUEUE_DYNAMIC_ALLOC 1
```

If true, a push that finds the static pool exhausted (after a few retries) allocates the block from the heap (`FIO_MEM_REALLOC_`). If false, such a push fails (returns `-1`).
---

## Task Queue Types

#### `fio_queue_task_s`

```c
typedef struct {
  void (*fn)(void *, void *);
  void *udata1;
  void *udata2;
} fio_queue_task_s;
```

A single task. `fn` receives both `udata` pointers. Tasks with `fn == NULL` are ignored.

#### `fio_queue_s`

```c
typedef struct {
  struct {
    fio_lock_i lock[/* a cache line */];
    fio_queue_task_s *volatile tasks; /* NULL until the first push */
    volatile size_t pos;
    char padding___[/* to the next cache line */];
  } head, tail;
  fio_lock_i lock[/* a cache line */]; /* consumers (workers) list lock */
  FIO_LIST_NODE consumers;
  volatile size_t sleepers;
} fio_queue_s;
```

Queue object. Treat as opaque. Allocate it statically, on the stack, or embed it in another object. Producers (`head`) and consumers (`tail`) use separate locks on separate cache lines, so pushing and popping don't contend. The struct isn't aligned, so it doesn't need an aligned allocator.

---

## Task Queue API

#### `FIO_QUEUE_STATIC_INIT`

```c
#define FIO_QUEUE_STATIC_INIT(queue) /* ... */
```

Static initializer for a global queue. It allocates nothing: the first push allocates a task block.

#### `fio_queue_init`

```c
FIO_IFUNC void fio_queue_init(fio_queue_s *q);
```

Initializes `q` in place. Allocates nothing. Don't call it on a queue that holds blocks (use `fio_queue_destroy`), or the blocks leak.

#### `fio_queue_destroy`

```c
SFUNC void fio_queue_destroy(fio_queue_s *q);
```

Stops and joins workers, frees all task blocks, and re-initializes `q`. Pending tasks are performed only if the queue has workers (see `fio_queue_workers_join`); otherwise they are discarded without being performed. After destruction the queue may be reused.

#### `fio_queue_push`

```c
SFUNC int fio_queue_push(fio_queue_s *q, fio_queue_task_s task);
#define fio_queue_push(q, ...) \
  fio_queue_push((q), (fio_queue_task_s){__VA_ARGS__})
```

Pushes a task to the tail of the queue. The macro accepts named arguments.

**Returns:** `0` on success, `-1` on memory error.

```c
fio_queue_push(&q, .fn = my_task, .udata1 = arg);
```

#### `fio_queue_perform`

```c
SFUNC int fio_queue_perform(fio_queue_s *q);
```

Pops and performs one task. Returns `-1` if the queue was empty.

#### `fio_queue_perform_try`

```c
SFUNC int fio_queue_perform_try(fio_queue_s *q);
```

Like `fio_queue_perform`, but doesn't wait for the consumer lock: returns `-1` if the queue was empty or another thread was popping a task.

#### `fio_queue_perform_all`

```c
SFUNC void fio_queue_perform_all(fio_queue_s *q);
```

Performs every task currently in the queue.

#### `fio_queue_is_empty`

```c
FIO_IFUNC bool fio_queue_is_empty(fio_queue_s *q);
```

Returns `true` if the queue appears empty. This is an unguarded probe: under concurrency the result may be stale by the time it returns.

---

## Worker Threads

#### `fio_queue_workers_add`

```c
SFUNC int fio_queue_workers_add(fio_queue_s *q, size_t count);
```

Spawns `count` consumer threads that automatically perform tasks as they arrive. Idle threads spin briefly, then sleep on a condition variable. A push wakes a sleeping worker; a woken worker that finds more tasks wakes another.

**Returns:** `0` on success, `-1` on thread creation failure.

#### `fio_queue_workers_stop`

```c
SFUNC size_t fio_queue_workers_stop(fio_queue_s *q);
```

Signals all workers to stop. Returns immediately without waiting.

Pending tasks may remain in the queue (they can be performed later using `fio_queue_perform_all` or discarded by `fio_queue_destroy`).

**Returns:** the number of worker groups signaled (one per successful `fio_queue_workers_add` call still attached to the queue).

#### `fio_queue_workers_join`

```c
SFUNC void fio_queue_workers_join(fio_queue_s *q);
```

Signals workers to stop and blocks until they terminate.

If the queue had workers, any pending tasks are performed before the function returns (so `fio_queue_destroy`, which calls `fio_queue_workers_join`, drains a queue that has workers). A queue without workers is not drained: `fio_queue_destroy` on such a queue discards pending tasks without performing them.

#### `fio_queue_workers_wake`

```c
SFUNC void fio_queue_workers_wake(fio_queue_s *q);
```

Wakes a worker per worker group (woken workers wake others while tasks remain). Pushes wake sleeping workers automatically.

---

## Timer Queue Types

#### `fio_timer_queue_s`

```c
typedef struct { /* internal */ } fio_timer_queue_s;
```

Opaque timer queue. Initialize with `FIO_TIMER_QUEUE_INIT`.

#### `FIO_TIMER_QUEUE_INIT`

```c
#define FIO_TIMER_QUEUE_INIT /* ... */
```

Static initializer for a timer queue.

#### `fio_timer_schedule_args_s`

```c
typedef struct {
  int (*fn)(void *, void *);
  void *udata1;
  void *udata2;
  void (*on_finish)(void *, void *);
  uint32_t every;
  int32_t repetitions;
  int64_t start_at;
} fio_timer_schedule_args_s;
```

Timer schedule arguments.

**Members:**
- `fn` — callback. Return non-zero to stop the timer.
- `udata1`, `udata2` — opaque data passed to `fn` and `on_finish`.
- `on_finish` — called when the timer stops.
- `every` — interval in milliseconds.
- `repetitions` — repeat count; `-1` means forever.
- `start_at` — base time in milliseconds; `0` uses `fio_time_milli()`.

---

## Timer Queue API

#### `fio_timer_schedule`

```c
SFUNC void fio_timer_schedule(fio_timer_queue_s *timer_queue,
                              fio_timer_schedule_args_s args);
#define fio_timer_schedule(timer_queue, ...) \
  fio_timer_schedule((timer_queue), (fio_timer_schedule_args_s){__VA_ARGS__})
```

Adds a timed event to the timer queue. The macro accepts named arguments.

```c
fio_timer_schedule(&timers,
                   .fn = tick,
                   .udata1 = ctx,
                   .every = 1000,
                   .repetitions = -1);
```

#### `fio_timer_push2queue`

```c
SFUNC size_t fio_timer_push2queue(fio_queue_s *queue,
                                  fio_timer_queue_s *timer_queue,
                                  int64_t now_in_milliseconds);
```

Moves all due timer events into `queue`. Pass `0` for `now_in_milliseconds` to use `fio_time_milli()`.

If `queue` cannot grow (no memory), the remaining due events stay scheduled and are moved by a later call; none is dropped.

**Returns:** number of timers pushed.

#### `fio_timer_next_at`

```c
FIO_IFUNC int64_t fio_timer_next_at(fio_timer_queue_s *timer_queue);
```

Returns the due time of the next event, or `INT64_MAX` if the queue is empty.

#### `fio_timer_destroy`

```c
SFUNC void fio_timer_destroy(fio_timer_queue_s *timer_queue);
```

Cancels all pending timers. Do not free the timer queue while timer tasks may still be queued in a `fio_queue_s`, because repeating timers reschedule themselves.

---

## Example

```c
#define FIO_QUEUE
#include "fio-stl.h"

void work(void *a, void *b) {
  (void)a; (void)b;
  fprintf(stderr, "working\n");
}

int tick(void *a, void *b) {
  (void)a; (void)b;
  fprintf(stderr, "tick\n");
  return 0;
}

int main(void) {
  fio_queue_s q = {0};
  fio_queue_init(&q);

  fio_queue_push(&q, .fn = work);
  fio_queue_perform(&q);

  fio_timer_queue_s t = FIO_TIMER_QUEUE_INIT;
  fio_timer_schedule(&t, .fn = tick, .every = 100, .repetitions = 3);
  fio_timer_push2queue(&q, &t, 0);
  fio_queue_perform_all(&q);

  fio_timer_destroy(&t);
  fio_queue_destroy(&q);
  return 0;
}
```

------------------------------------------------------------
