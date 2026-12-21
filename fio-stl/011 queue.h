/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_QUEUE             /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




                                Task / Timer Queues
                                (Event Loop Engine)



Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_QUEUE) && !defined(H___FIO_QUEUE___H)
#define H___FIO_QUEUE___H

/* *****************************************************************************
Queue Type(s)
***************************************************************************** */

#ifndef FIO_QUEUE_RESERVED_TASK_COUNT
/** The maximum number of tasks the queue could hold. */
#define FIO_QUEUE_RESERVED_TASK_COUNT 524288
#endif

#ifndef FIO_QUEUE_DYNAMIC_ALLOC
#define FIO_QUEUE_DYNAMIC_ALLOC 1
#endif

/** Task information */
typedef struct {
  /** The function to call */
  void (*fn)(void *udata1, void *udata2);
  /** Opaque user data pointer */
  void *udata1;
  /** Opaque user data pointer */
  void *udata2;
} fio_queue_task_s;

/** The queue object - should be considered opaque (or, at least, read only). */
typedef struct {
  struct {
    /** Head / Tail lock. */
    fio_lock_i lock[FIO_CACHE_LINE_SIZE / sizeof(fio_lock_i)];
    /** Current block (block[0].udata1 links to the next block). */
    fio_queue_task_s *volatile tasks;
    /** Index of the last pushed (head, release) / popped (tail) task. */
    volatile size_t pos;
    char padding___[FIO_CACHE_LINE_SIZE -
                    (sizeof(size_t) + sizeof(fio_queue_task_s *))];
  } head, tail;
  /** Global lock (consumer list) */
  fio_lock_i lock[FIO_CACHE_LINE_SIZE / sizeof(fio_lock_i)];
  /** linked lists of consumer threads. */
  FIO_LIST_NODE consumers;
  /** Workers waiting (or about to wait) on a group condition variable. */
  volatile size_t sleepers;
} fio_queue_s;

/* *****************************************************************************
Queue API
***************************************************************************** */

/** May be used to initialize global, static memory, queues. */
#define FIO_QUEUE_STATIC_INIT(queue)                                          \
  {                                                                          \
    .consumers = { .next = &(queue).consumers, .prev = &(queue).consumers },    \
  }

/** Initializes a fio_queue_s object. */
FIO_IFUNC void fio_queue_init(fio_queue_s *q);

/** Destroys a queue and re-initializes it, after freeing any used resources. */
SFUNC void fio_queue_destroy(fio_queue_s *q);

/** Pushes a task to the queue. Returns -1 on error. */
SFUNC int fio_queue_push(fio_queue_s *q, fio_queue_task_s task);

/**
 * Pushes a task to the queue, offering named arguments for the task.
 * Returns -1 on error.
 */
#define fio_queue_push(q, ...)                                                \
  fio_queue_push((q), (fio_queue_task_s){__VA_ARGS__})

/** Tries to perform a task from the queue. Returns -1 if no task performed. */
SFUNC int fio_queue_perform_try(fio_queue_s *q);

/** Performs a task from the queue. Returns -1 on error (queue empty). */
SFUNC int fio_queue_perform(fio_queue_s *q);

/** Performs all tasks in the queue. */
SFUNC void fio_queue_perform_all(fio_queue_s *q);

/** returns true if the queue appears empty. */
FIO_IFUNC bool fio_queue_is_empty(fio_queue_s *q);

/** Adds worker / consumer threads to perform the jobs in the queue. */
SFUNC int fio_queue_workers_add(fio_queue_s *q, size_t count);

/**
 * Signals all worker threads to stop performing tasks and terminate.
 *
 * Returns the number of worker groups signaled. Does NOT wait and does NOT
 * promise that pending tasks are performed.
 */
SFUNC size_t fio_queue_workers_stop(fio_queue_s *q);

/**
 * Signals all worker threads to stop, waiting for them to complete.
 *
 * If the queue had workers, pending tasks are performed before returning.
 */
SFUNC void fio_queue_workers_join(fio_queue_s *q);

/** Wakes a worker per group (woken workers wake others while tasks remain). */
SFUNC void fio_queue_workers_wake(fio_queue_s *q);

/* *****************************************************************************
Timer Queue Types and API
***************************************************************************** */

typedef struct fio___timer_event_s fio___timer_event_s;

typedef struct {
  FIO___LOCK_TYPE lock;
  fio___timer_event_s *next;
} fio_timer_queue_s;

#if FIO_USE_THREAD_MUTEX_TMP
#define FIO_TIMER_QUEUE_INIT                                                   \
  { .lock = ((fio_thread_mutex_t)FIO_THREAD_MUTEX_INIT) }
#else
#define FIO_TIMER_QUEUE_INIT                                                   \
  { .lock = FIO_LOCK_INIT }
#endif

typedef struct {
  /** The timer function. If it returns a non-zero value, the timer stops. */
  int (*fn)(void *, void *);
  /** Opaque user data. */
  void *udata1;
  /** Opaque user data. */
  void *udata2;
  /** Called when the timer is done (finished). */
  void (*on_finish)(void *, void *);
  /** Timer interval, in milliseconds. */
  uint32_t every;
  /** The number of times the timer should be performed. -1 == infinity. */
  int32_t repetitions;
  /** Millisecond at which to start. If missing, filled automatically. */
  int64_t start_at;
} fio_timer_schedule_args_s;

/** Adds a time-bound event to the timer queue. */
SFUNC void fio_timer_schedule(fio_timer_queue_s *timer_queue,
                              fio_timer_schedule_args_s args);

/** A MACRO allowing named arguments to be used. See fio_timer_schedule_args_s.
 */
#define fio_timer_schedule(timer_queue, ...)                                   \
  fio_timer_schedule((timer_queue), (fio_timer_schedule_args_s){__VA_ARGS__})

/** Pushes due events from the timer queue to an event queue. */
SFUNC size_t fio_timer_push2queue(fio_queue_s *queue,
                                  fio_timer_queue_s *timer_queue,
                                  int64_t now_in_milliseconds);

/*
 * Returns the millisecond at which the next event should occur.
 *
 * If no timer is due (list is empty), returns the maximum possible value.
 *
 * NOTE: unless manually specified, millisecond timers are relative to
 * `fio_time_milli()`.
 */
FIO_IFUNC int64_t fio_timer_next_at(fio_timer_queue_s *timer_queue);

/**
 * Clears any waiting timer bound tasks.
 *
 * NOTE:
 *
 * The timer queue must NEVER be freed when there's a chance that timer tasks
 * are waiting to be performed in a `fio_queue_s`.
 *
 * This is due to the fact that the tasks may try to reschedule themselves (if
 * they repeat).
 */
SFUNC void fio_timer_destroy(fio_timer_queue_s *timer_queue);

/* *****************************************************************************
Queue Inline Helpers
***************************************************************************** */

/** returns true if the queue appears empty (optimistic, unguarded probe). */
FIO_IFUNC FIO___TSAN_AVOID bool fio_queue_is_empty(fio_queue_s *q) {
  return q->head.tasks == q->tail.tasks && q->head.pos == q->tail.pos;
}

/** Initializes a fio_queue_s object. */
FIO_IFUNC void fio_queue_init(fio_queue_s *q) {
  *q = (fio_queue_s)FIO_QUEUE_STATIC_INIT(*q);
}

/* *****************************************************************************
Timer Queue Inline Helpers
***************************************************************************** */

struct fio___timer_event_s {
  int (*fn)(void *, void *);
  void *udata1;
  void *udata2;
  void (*on_finish)(void *udata1, void *udata2);
  int64_t due;
  uint32_t every;
  int32_t repetitions;
  struct fio___timer_event_s *next;
};

/*
 * Returns the millisecond at which the next event should occur.
 *
 * If no timer is due (list is empty), returns the maximum possible value.
 *
 * NOTE: unless manually specified, millisecond timers are relative to
 * `fio_time_milli()`.
 */
FIO_IFUNC int64_t fio_timer_next_at(fio_timer_queue_s *tq) {
  int64_t v = (int64_t)((~(uint64_t)0) >> 1);
  if (!tq)
    goto missing_tq;
  if (!tq->next)
    return v;
  FIO___LOCK_LOCK(tq->lock);
  if (tq->next)
    v = tq->next->due;
  FIO___LOCK_UNLOCK(tq->lock);
  return v;

missing_tq:
  FIO_LOG_ERROR("`fio_timer_next_at` called with a NULL timer queue!");
  return v;
}

/* *****************************************************************************
Queue Implementation
***************************************************************************** */
#if defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)

/* Publication: a task's `fn` is its ready flag (release store, acquire load),
 * so blocks are zeroed. A new block is published by its link
 * (`block[0].udata1`, release). Consumers only test `fn` at `tail.pos + 1`
 * (or the link), never reading the producers' (head) cache line. */

/* Entries per block, including the header (block[0].udata1 == next block) */
#define FIO___QUEUE_TASKS_PER_BLOCK ((4096 / sizeof(fio_queue_task_s) - 1))

/* task queue leak detection */
FIO_LEAK_COUNTER_DEF(fio_queue_tasks)

/* Bounded Allocator */
FIO_STATIC_SAFE_ALLOC_DEF(fio___queue_task_buffer,
                          fio_queue_task_s,
                          FIO___QUEUE_TASKS_PER_BLOCK,
                          ((FIO_QUEUE_RESERVED_TASK_COUNT +
                            (FIO___QUEUE_TASKS_PER_BLOCK - 1)) /
                           FIO___QUEUE_TASKS_PER_BLOCK))

/* Returns a zeroed block: a non-NULL `fn` marks a published task. */
FIO_IFUNC fio_queue_task_s *fio___queue_task_new(void) {
  fio_queue_task_s *buf = fio___queue_task_buffer_try();
  size_t attempts = 32;
  while (!buf && --attempts) {
    FIO_THREAD_RESCHEDULE();
    buf = fio___queue_task_buffer_try();
  }
#if FIO_QUEUE_DYNAMIC_ALLOC
  if (!buf) { /* dynamic allocation? */
    buf = FIO_MEM_REALLOC_(NULL,
                           0,
                           sizeof(*buf) * FIO___QUEUE_TASKS_PER_BLOCK,
                           0);
  }
#endif
  if (buf) {
    FIO_MEMSET(buf, 0, sizeof(*buf) * FIO___QUEUE_TASKS_PER_BLOCK);
    FIO_LEAK_COUNTER_ON_ALLOC(fio_queue_tasks);
  }
  return buf;
}
FIO_IFUNC void fio___queue_task_free(fio_queue_task_s *buf) {
  if (!buf)
    return;
  if (fio___queue_task_buffer_free(buf)) {
#if FIO_QUEUE_DYNAMIC_ALLOC /* dynamic allocation ? */
    FIO_MEM_FREE_(buf, sizeof(*buf) * FIO___QUEUE_TASKS_PER_BLOCK);
#endif
  }
  FIO_LEAK_COUNTER_ON_FREE(fio_queue_tasks);
}

typedef struct {
  FIO_LIST_NODE node;
  fio_queue_s *queue;
  fio_thread_t thread;
  fio_thread_mutex_t mutex;
  fio_thread_cond_t cond;
  size_t workers;
  volatile unsigned stop;
} fio___queue_group_s;

/** Destroys a queue and re-initializes it, after freeing any used resources. */
SFUNC void fio_queue_destroy(fio_queue_s *q) {
  fio_queue_workers_join(q);
  fio_lock(q->tail.lock);
  fio_lock(q->head.lock);
  fio_lock(q->lock);
  fio_queue_task_s *tail = q->tail.tasks; /* oldest block, links to head */
  fio_queue_init(q);                      /* unlocks spinlocks */
  while (tail) {
    fio_queue_task_s *next = (fio_queue_task_s *)tail[0].udata1;
    fio___queue_task_free(tail);
    tail = next;
  }
}

/* Wakes one idle worker per group (a no-op for groups without waiters). Call
 * with `q->lock` held. */
FIO_SFUNC void fio___queue_workers_signal(fio_queue_s *q) {
  if (!q->consumers.next || FIO_LIST_IS_EMPTY(&q->consumers))
    return;
  FIO_LIST_EACH(fio___queue_group_s, node, &q->consumers, pos) {
    if (pos->stop)
      continue;
    fio_thread_mutex_lock(&pos->mutex);
    fio_thread_cond_signal(&pos->cond);
    fio_thread_mutex_unlock(&pos->mutex);
  }
}

int fio_queue_push___(void); /* sublime text marker */
/** Pushes a task to the queue. Returns -1 on error. */
SFUNC int fio_queue_push FIO_NOOP(fio_queue_s *q, fio_queue_task_s task) {
  if (!q || !task.fn)
    return 0;
  fio_lock(q->head.lock);
  fio_queue_task_s *b = q->head.tasks;
  size_t p = q->head.pos + 1;
  if (!b || p >= FIO___QUEUE_TASKS_PER_BLOCK) {
    /* rotate: fill the new block, then publish it (link is the release) */
    fio_queue_task_s *t = fio___queue_task_new();
    if (!t)
      goto no_mem;
    t[1] = task;
    if (b)
      fio_atomic_store(&b[0].udata1, (void *)t);
    else /* first block ever: the tail can't be in use */
      fio_atomic_store(&q->tail.tasks, t);
    q->head.tasks = t;
    q->head.pos = 1;
  } else {
    b[p].udata1 = task.udata1;
    b[p].udata2 = task.udata2;
    fio_atomic_store(&b[p].fn, task.fn);
    q->head.pos = p;
  }
  fio_unlock(q->head.lock);
  {
    size_t sleepers;
    fio_atomic_load(sleepers, &q->sleepers); /* see worker_task */
    if (sleepers) {
      fio_lock(q->lock);
      fio___queue_workers_signal(q);
      fio_unlock(q->lock);
    }
  }
  return 0;
no_mem:
  fio_unlock(q->head.lock);
  FIO_LOG_ERROR("No memory for Queue %p to increase task ring buffer.",
                (void *)q);
  return -1;
}

/** Pops a task from the queue (FIFO). Returns a NULL task on error. */
FIO_IFUNC fio_queue_task_s fio___queue_pop(fio_queue_s *q, bool spin) {
  fio_queue_task_s t = {.fn = NULL};
  fio_queue_task_s *to_free = NULL;
  fio_queue_task_s *tail;
  /* no `fio_queue_is_empty` probe: it reads the producers' cache line. An
   * unguarded `fn` probe could read a block freed by another consumer. */
  if (spin)
    fio_lock(q->tail.lock);
  else if (fio_trylock(q->tail.lock))
    return t;
  fio_atomic_load(tail, &q->tail.tasks);
  if (!tail)
    goto finish;
  size_t p = q->tail.pos + 1;
  if (p >= FIO___QUEUE_TASKS_PER_BLOCK) {
    /* rotate (if the next block was published) */
    void *next;
    fio_atomic_load(next, &tail[0].udata1);
    if (!next)
      goto finish;
    to_free = tail;
    q->tail.tasks = tail = (fio_queue_task_s *)next;
    q->tail.pos = 0;
    p = 1;
  }
  fio_atomic_load(t.fn, &tail[p].fn);
  if (t.fn) {
    t.udata1 = tail[p].udata1;
    t.udata2 = tail[p].udata2;
    q->tail.pos = p;
  }
finish:
  fio_unlock(q->tail.lock);
  fio___queue_task_free(to_free);
  return t;
}

/** Tries to perform a task from the queue. Returns -1 if no task performed. */
SFUNC int fio_queue_perform_try(fio_queue_s *q) {
  fio_queue_task_s t = fio___queue_pop(q, 0);
  if (!t.fn)
    return -1;
  t.fn(t.udata1, t.udata2);
  return 0;
}

/** Performs a task from the queue. Returns -1 on error (queue empty). */
SFUNC int fio_queue_perform(fio_queue_s *q) {
  fio_queue_task_s t = fio___queue_pop(q, 1);
  if (!t.fn)
    return -1;
  t.fn(t.udata1, t.udata2);
  return 0;
}

/** Performs all tasks in the queue. */
SFUNC void fio_queue_perform_all(fio_queue_s *q) {
  fio_queue_task_s t;
  while ((t = fio___queue_pop(q, 1)).fn)
    t.fn(t.udata1, t.udata2);
}

/* *****************************************************************************
Queue Consumer Threads
***************************************************************************** */

FIO_LEAK_COUNTER_DEF(fio___queue_worker_manager)
FIO_LEAK_COUNTER_DEF(fio___queue_worker)

FIO_SFUNC FIO___TSAN_AVOID void *fio___queue_worker_task(void *g_) {
  fio___queue_group_s *grp = (fio___queue_group_s *)g_;
  fio_queue_s *q = grp->queue;
  FIO_LEAK_COUNTER_ON_ALLOC(fio___queue_worker);
  fio_state_callback_force(FIO_CALL_ON_WORKER_THREAD_START);
  while (!grp->stop) {
    fio_queue_task_s t = fio___queue_pop(q, 1);
    if (t.fn) {
      size_t sleepers; /* wake chaining: more work, more workers */
      fio_atomic_load(sleepers, &q->sleepers);
      if (sleepers && !fio_queue_is_empty(q))
        fio_queue_workers_wake(q);
      t.fn(t.udata1, t.udata2);
      fio_queue_perform_all(q);
    }
    /* idle: spin re-testing before sleeping */
    for (size_t i = 0; i < 32 && fio_queue_is_empty(q); ++i)
      FIO_THREAD_YIELD();
    if (!fio_queue_is_empty(q))
      continue;
    fio_thread_mutex_lock(&grp->mutex);
    /* Lost wakeup protection: count this sleeper (atomic RMW), then probe. A
     * pusher publishes, unlocks the head (atomic RMW), then reads `sleepers`.
     * Either the probe sees the push, or the pusher sees a non-zero count and
     * signals under the group mutex (held until we wait). Pushes never clear
     * the count, so a busy worker can't consume an idle worker's request. */
    fio_atomic_add(&q->sleepers, 1);
    if (!grp->stop && fio_queue_is_empty(q))
      fio_thread_cond_wait(&grp->cond, &grp->mutex);
    fio_atomic_sub(&q->sleepers, 1);
    fio_thread_mutex_unlock(&grp->mutex);
  }
  fio_state_callback_force(FIO_CALL_ON_WORKER_THREAD_END);
  FIO_LEAK_COUNTER_ON_FREE(fio___queue_worker);
  return NULL;
}
FIO_SFUNC void *fio___queue_worker_manager(void *g_) {
  fio_thread_t threads_buf[256] = {0};
  const fio_thread_t not_a_thread = {0};
  FIO_LEAK_COUNTER_ON_ALLOC(fio___queue_worker_manager);
  fio___queue_group_s grp = *(fio___queue_group_s *)g_;
  grp.thread = fio_thread_current();
  FIO_LIST_PUSH(&grp.queue->consumers, &grp.node);
  grp.stop = 0;
  fio_thread_t *threads = threads_buf;
  fio_thread_mutex_init(&grp.mutex);
  fio_thread_cond_init(&grp.cond);
  for (size_t i = 0; i < grp.workers; ++i) {
    if (fio_thread_create(threads + i,
                          fio___queue_worker_task,
                          (void *)&grp)) {
      FIO_LOG_ERROR("(%d) Failed to spawn thread", fio_getpid());
      threads[i] = not_a_thread;
      --grp.workers;
      --i;
    }
  }
  fio_atomic_and(&((fio___queue_group_s *)g_)->stop, 0);
  /* from this point on, g_ is invalid! */
  for (size_t i = 0; i < grp.workers; ++i) {
    if (!FIO_MEMCMP(threads + i, &not_a_thread, sizeof(not_a_thread)))
      continue;
    fio_thread_join(threads + i);
  }
  fio_queue_perform_all(grp.queue);

  fio_lock(grp.queue->lock);
  FIO_LIST_REMOVE(&grp.node);
  if (!(grp.stop & 2)) {
    fio_unlock(grp.queue->lock);
    fio_thread_cond_destroy(&grp.cond);
    fio_thread_mutex_destroy(&grp.mutex);
    fio_thread_detach(&grp.thread);
  } else {
    fio_atomic_or(&grp.stop, 1);
    fio_atomic_and(&grp.stop, 1);
    fio_unlock(grp.queue->lock);
    unsigned stop;
    do {
      /* The joiner releases this stack frame by clearing the handshake. */
      fio_atomic_load(stop, &grp.stop);
      if (stop & 1)
        FIO_THREAD_RESCHEDULE();
    } while (stop & 1);
  }
  FIO_LEAK_COUNTER_ON_FREE(fio___queue_worker_manager);
  return NULL;
}

SFUNC int fio_queue_workers_add(fio_queue_s *q, size_t workers) {
  if (!q)
    return -1;
  while (workers > 255) {
    if (fio_queue_workers_add(q, 128))
      return -1;
    if (fio_queue_workers_add(q, 128))
      return -1;
    workers -= 256;
  }
  if (!workers)
    return 0;
  fio_lock(q->lock);
  if (!q->consumers.next || !q->consumers.prev) {
    q->consumers = FIO_LIST_INIT(q->consumers);
  }
  fio___queue_group_s grp = {.queue = q, .workers = workers, .stop = 1};
  if (fio_thread_create(&grp.thread, fio___queue_worker_manager, &grp)) {
    fio_unlock(q->lock);
    return -1;
  }
  unsigned stop;
  while (true) {
    /* Acquire the manager's copy before releasing this stack argument. */
    fio_atomic_load(stop, &grp.stop);
    if (!stop)
      break;
    FIO_THREAD_RESCHEDULE();
  }
  fio_unlock(q->lock);
  return 0;
}

SFUNC FIO___TSAN_AVOID size_t fio_queue_workers_stop(fio_queue_s *q) {
  if (!q)
    return 0;
  size_t count = 0;
  fio_lock(q->lock);
  if (q->consumers.next) {
    FIO_LIST_EACH(fio___queue_group_s, node, &q->consumers, pos) {
      pos->stop |= 1;
      fio_thread_mutex_lock(&pos->mutex);
      fio_thread_cond_broadcast(&pos->cond);
      fio_thread_mutex_unlock(&pos->mutex);
      ++count;
    }
  }
  fio_unlock(q->lock);
  return count;
}

/** Wakes a worker per group (woken workers wake others while tasks remain). */
SFUNC void fio_queue_workers_wake(fio_queue_s *q) {
  if (!q)
    return;
  fio_lock(q->lock);
  fio___queue_workers_signal(q);
  fio_unlock(q->lock);
}

/** Signals all worker threads to stop, waiting for them to complete. */
SFUNC void fio_queue_workers_join(fio_queue_s *q) {
  if (!q)
    return;
  uint8_t had_workers = !!fio_queue_workers_stop(q);
  fio_lock(q->lock);
  while (q->consumers.next && q->consumers.next != &q->consumers) {
    fio___queue_group_s *pos =
        FIO_PTR_FROM_FIELD(fio___queue_group_s, node, q->consumers.next);
    fio_atomic_or(&pos->stop, 3);
    fio_unlock(q->lock);
    had_workers = 1;
    unsigned stop;
    do {
      /* Acquire the manager's retirement before destroying its wait state. */
      fio_atomic_load(stop, &pos->stop);
      if (stop & 2)
        FIO_THREAD_RESCHEDULE();
    } while (stop & 2);
    fio_thread_cond_destroy(&pos->cond);
    fio_thread_mutex_destroy(&pos->mutex);
    fio_thread_t thr = pos->thread;
    fio_atomic_and(&pos->stop, 0); /* releases manager: pos is invalid now */
    fio_thread_join(&thr);
    fio_lock(q->lock);
  }
  fio_unlock(q->lock);
  if (had_workers) /* a queue with worker threads is emptied on `join` */
    fio_queue_perform_all(q);
}

/* *****************************************************************************
Timer Queue Implementation
***************************************************************************** */
FIO_LEAK_COUNTER_DEF(fio___timer_event_s)

FIO_IFUNC void fio___timer_insert(fio___timer_event_s **pos,
                                  fio___timer_event_s *e) {
  while (*pos && e->due >= (*pos)->due)
    pos = &((*pos)->next);
  e->next = *pos;
  *pos = e;
}

FIO_IFUNC fio___timer_event_s *fio___timer_pop(fio___timer_event_s **pos,
                                               int64_t due) {
  if (!*pos || (*pos)->due > due)
    return NULL;
  fio___timer_event_s *t = *pos;
  *pos = t->next;
  return t;
}

FIO_IFUNC fio___timer_event_s *fio___timer_event_new(
    fio_timer_schedule_args_s args) {
  fio___timer_event_s *t = NULL;
  t = (fio___timer_event_s *)FIO_MEM_REALLOC_(NULL, 0, sizeof(*t), 0);
  if (!t)
    goto init_error;
  FIO_LEAK_COUNTER_ON_ALLOC(fio___timer_event_s);
  args.repetitions += !args.repetitions;
  *t = (fio___timer_event_s){
      .fn = args.fn,
      .udata1 = args.udata1,
      .udata2 = args.udata2,
      .on_finish = args.on_finish,
      .due = args.start_at + args.every,
      .every = args.every,
      .repetitions = args.repetitions,
  };
  return t;
init_error:
  if (args.on_finish)
    args.on_finish(args.udata1, args.udata2);
  return NULL;
}

FIO_IFUNC void fio___timer_event_free(fio_timer_queue_s *tq,
                                      fio___timer_event_s *t) {
  if (!t)
    return;
  if (tq && (t->repetitions < 0 || fio_atomic_sub_fetch(&t->repetitions, 1))) {
    FIO___LOCK_LOCK(tq->lock);
    fio___timer_insert(&tq->next, t);
    FIO___LOCK_UNLOCK(tq->lock);
    return;
  }
  if (t->on_finish)
    t->on_finish(t->udata1, t->udata2);
  FIO_LEAK_COUNTER_ON_FREE(fio___timer_event_s);
  FIO_MEM_FREE_(t, sizeof(*t));
}

FIO_SFUNC void fio___timer_perform(void *timer_, void *t_) {
  fio_timer_queue_s *tq = (fio_timer_queue_s *)timer_;
  fio___timer_event_s *t = (fio___timer_event_s *)t_;
  if (t->fn(t->udata1, t->udata2))
    tq = NULL;
  t->due += t->every;
  fio___timer_event_free(tq, t);
}

/** Pushes due events from the timer queue to an event queue. */
SFUNC size_t fio_timer_push2queue(fio_queue_s *queue,
                                  fio_timer_queue_s *timer,
                                  int64_t start_at) {
  size_t r = 0;
  if (!start_at)
    start_at = fio_time_milli();
  if (FIO___LOCK_TRYLOCK(timer->lock))
    return 0;
  fio___timer_event_s *t;
  while ((t = fio___timer_pop(&timer->next, start_at))) {
    if (FIO_UNLIKELY(fio_queue_push(queue,
                                    .fn = fio___timer_perform,
                                    .udata1 = timer,
                                    .udata2 = t))) {
      /* No memory to queue it: keep the (still due) event scheduled and
       * retry on the next call - never drop it (or its on_finish). */
      fio___timer_insert(&timer->next, t);
      break;
    }
    ++r;
  }
  FIO___LOCK_UNLOCK(timer->lock);
  return r;
}

void fio_timer_schedule___(void); /* IDE marker */
/** Adds a time-bound event to the timer queue. */
SFUNC void fio_timer_schedule FIO_NOOP(fio_timer_queue_s *timer,
                                       fio_timer_schedule_args_s args) {
  fio___timer_event_s *t = NULL;
  if (!timer || !args.fn || !args.every)
    goto no_timer_queue;
  if (!args.start_at)
    args.start_at = fio_time_milli();
  t = fio___timer_event_new(args);
  if (!t)
    return;
  FIO___LOCK_LOCK(timer->lock);
  fio___timer_insert(&timer->next, t);
  FIO___LOCK_UNLOCK(timer->lock);
  return;
no_timer_queue:
  if (args.on_finish)
    args.on_finish(args.udata1, args.udata2);
  FIO_LOG_ERROR("fio_timer_schedule called with illegal arguments.");
}

/**
 * Clears any waiting timer bound tasks.
 *
 * NOTE:
 *
 * The timer queue must NEVER be freed when there's a chance that timer tasks
 * are waiting to be performed in a `fio_queue_s`.
 *
 * This is due to the fact that the tasks may try to reschedule themselves (if
 * they repeat).
 */
SFUNC void fio_timer_destroy(fio_timer_queue_s *tq) {
  if (!tq)
    return;
  fio___timer_event_s *next = NULL;
  FIO___LOCK_LOCK(tq->lock);
  next = tq->next;
  tq->next = NULL;
  FIO___LOCK_UNLOCK(tq->lock);
  FIO___LOCK_DESTROY(tq->lock);
  while (next) {
    fio___timer_event_s *tmp = next;
    next = next->next;
    fio___timer_event_free(NULL, tmp);
  }
}
/* *****************************************************************************
Queue/Timer Cleanup
***************************************************************************** */
#endif /* FIO_EXTERN_COMPLETE */
#undef FIO_QUEUE
#endif /* FIO_QUEUE */
