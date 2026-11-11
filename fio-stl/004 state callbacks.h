/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_STATE              /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




                      State Callback Management API



Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_STATE) && !defined(H___FIO_STATE___H) &&                       \
    !defined(FIO___RECURSIVE_INCLUDE)
#define H___FIO_STATE___H
/* *****************************************************************************
State Callback API
***************************************************************************** */

/* *****************************************************************************
Startup / State Callbacks (fork, start up, idle, etc')
***************************************************************************** */

/** a callback type enum */
typedef enum {
  /** Called once during library initialization. */
  FIO_CALL_ON_INITIALIZE,
  /** Called once before starting up the IO reactor. */
  FIO_CALL_PRE_START,
  /** Called before forking starts for a worker group. */
  FIO_CALL_BEFORE_FORK,
  /** Called by a child worker process right after it was forked. */
  FIO_CALL_IN_CHILD,
  /** Called by the master process right after spawning a worker. */
  FIO_CALL_IN_MASTER,
  /** Called after forking ends for a worker group. */
  FIO_CALL_AFTER_FORK,
  /** Called by each worker thread in a Server Async queue as it starts. */
  FIO_CALL_ON_WORKER_THREAD_START,
  /** Called every time a *Worker* process starts. */
  FIO_CALL_ON_START,
  /** Reserved for internal use. */
  FIO_CALL_RESERVED1,
  /** Reserved for internal use. */
  FIO_CALL_RESERVED2,
  /** User state event queue (unused, available for the user). */
  FIO_CALL_ON_USER1,
  /** User state event queue (unused, available for the user). */
  FIO_CALL_ON_USER2,
  /** Called when facil.io enters idling mode. */
  FIO_CALL_ON_IDLE,
  /** A reversed user state event queue (unused, available for the user). */
  FIO_CALL_ON_USER1_REVERSE,
  /** A reversed user state event queue (unused, available for the user). */
  FIO_CALL_ON_USER2_REVERSE,
  /** Reserved for internal use. */
  FIO_CALL_RESERVED1_REVERSED,
  /** Reserved for internal use. */
  FIO_CALL_RESERVED2_REVERSED,
  /** Called before starting the shutdown sequence. */
  FIO_CALL_ON_SHUTDOWN,
  /** Called by each worker the moment it detects the master process crashed. */
  FIO_CALL_ON_PARENT_CRUSH,
  /** Called by the parent (master) after a worker process crashed. */
  FIO_CALL_ON_CHILD_CRUSH,
  /** Called by each worker thread in a Server Async queue as it ends. */
  FIO_CALL_ON_WORKER_THREAD_END,
  /** Called when wither a *Worker* or *Master* stopped. */
  FIO_CALL_ON_STOP,
  /** An alternative to the system's at_exit. */
  FIO_CALL_AT_EXIT,
  /** Use after cleanup (e.g., leak testing). */
  FIO_CALL_AFTER_EXIT,
  /** used for testing and array allocation - must be last. */
  FIO_CALL_NEVER
} fio_state_event_type_e;

/** Adds a callback to the list of callbacks to be called for the event. */
SFUNC void fio_state_callback_add(fio_state_event_type_e,
                                  void (*func)(void *),
                                  void *arg);

/** Removes a callback from the list of callbacks to be called for the event. */
SFUNC int fio_state_callback_remove(fio_state_event_type_e,
                                    void (*func)(void *),
                                    void *arg);

/** Clears all the existing callbacks for the event. */
SFUNC void fio_state_callback_clear(fio_state_event_type_e);

/**
 * Forces all the existing callbacks to run, as if the event occurred.
 *
 * Callbacks for all initialization / idling tasks are called in order of
 * creation (where fio_state_event_type_e <= FIO_CALL_ON_IDLE).
 *
 * Callbacks for all cleanup oriented tasks are called in reverse order of
 * creation (where fio_state_event_type_e >= FIO_CALL_ON_SHUTDOWN).
 *
 * During an event, changes to the callback list are ignored (callbacks can't
 * add or remove other callbacks for the same event).
 */
SFUNC void fio_state_callback_force(fio_state_event_type_e);

/* *****************************************************************************
State Callback Implementation - possibly externed functions.
***************************************************************************** */
#if defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)

/* *****************************************************************************
State Callback Map - I'd use the global mapping types...
(Ordered Hash Map)   but we can't depend on types yet, possible collisions.
***************************************************************************** */

typedef struct {
  void (*func)(void *);
  void *arg;
} fio___state_task_s;

FIO_IFUNC uint64_t fio___state_callback_hash_fn(fio___state_task_s *t) {
  return fio_risky_num((uintptr_t)(t->func), (uintptr_t)(t->arg));
}

#define FIO_STATE_CALLBACK_IS_VALID(pobj) ((pobj)->func)
#define FIO_STATE_CALLBACK_CMP(a, b)                                           \
  ((a)->func == (b)->func && (a)->arg == (b)->arg)
FIO_TYPEDEF_IMAP_ARRAY(fio___state_map,
                       fio___state_task_s,
                       uint32_t,
                       fio___state_callback_hash_fn,
                       FIO_STATE_CALLBACK_CMP,
                       FIO_STATE_CALLBACK_IS_VALID)
#undef FIO_STATE_CALLBACK_CMP
#undef FIO_STATE_CALLBACK_IS_VALID

/* *****************************************************************************
Names.
***************************************************************************** */

static const char *FIO___STATE_TASKS_NAMES[FIO_CALL_NEVER + 1] = {
    [FIO_CALL_ON_INITIALIZE] = "ON_INITIALIZE",
    [FIO_CALL_PRE_START] = "PRE_START",
    [FIO_CALL_BEFORE_FORK] = "BEFORE_FORK",
    [FIO_CALL_IN_CHILD] = "IN_CHILD",
    [FIO_CALL_IN_MASTER] = "IN_MASTER",
    [FIO_CALL_AFTER_FORK] = "AFTER_FORK",
    [FIO_CALL_ON_WORKER_THREAD_START] = "ON_WORKER_THREAD_START",
    [FIO_CALL_ON_START] = "ON_START",
    [FIO_CALL_RESERVED1] = "RESERVED1",
    [FIO_CALL_RESERVED2] = "RESERVED2",
    [FIO_CALL_ON_USER1] = "ON_USER1",
    [FIO_CALL_ON_USER2] = "ON_USER2",
    [FIO_CALL_ON_IDLE] = "ON_IDLE",
    [FIO_CALL_ON_USER1_REVERSE] = "ON_USER1_REVERSE",
    [FIO_CALL_ON_USER2_REVERSE] = "ON_USER2_REVERSE",
    [FIO_CALL_RESERVED1_REVERSED] = "RESERVED1_REVERSED",
    [FIO_CALL_RESERVED2_REVERSED] = "RESERVED2_REVERSED",
    [FIO_CALL_ON_SHUTDOWN] = "ON_SHUTDOWN",
    [FIO_CALL_ON_PARENT_CRUSH] = "ON_PARENT_CRUSH",
    [FIO_CALL_ON_CHILD_CRUSH] = "ON_CHILD_CRUSH",
    [FIO_CALL_ON_WORKER_THREAD_END] = "ON_WORKER_THREAD_END",
    [FIO_CALL_ON_STOP] = "ON_STOP",
    [FIO_CALL_AT_EXIT] = "AT_EXIT",
    [FIO_CALL_AFTER_EXIT] = "AFTER_EXIT",
    [FIO_CALL_NEVER] = "NEVER",
};

/* *****************************************************************************
State Callback Global State and Locks
***************************************************************************** */
/* use `weak` instead of `static` to make sure state callbacks are global. */
FIO_WEAK_VAR fio___state_map_s FIO___STATE_TASKS_ARRAY[FIO_CALL_NEVER + 1];
FIO_WEAK_VAR fio_lock_line_s FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_NEVER + 1];
/* The initialize queue lock protects this state and the deferred task list.
 * 0: not started, 1: preparing snapshot, 2: dispatching, 3: complete. */
typedef struct fio___state_pending_s {
  struct fio___state_pending_s *next;
  fio___state_task_s task;
} fio___state_pending_s;
FIO_WEAK_VAR unsigned fio___state_init_phase;
FIO_WEAK_VAR fio___state_pending_s *fio___state_init_pending_head;
FIO_WEAK_VAR fio___state_pending_s *fio___state_init_pending_tail;

FIO_IFUNC void fio_state_callback_clear_all(void) {
  for (size_t i = 0; i < FIO_CALL_NEVER; ++i) {
    fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
    fio___state_map_destroy(FIO___STATE_TASKS_ARRAY + i);
    fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
  }
  FIO_LOG_DEBUG2("(%d) fio_state_callback maps have been cleared.",
                 fio_getpid());
}

FIO_SFUNC void fio___state_cleanup_task_at_exit(void *ignr_) {
  fio_state_callback_clear_all();
  (void)ignr_;
}

/** Adds a callback to the list of callbacks to be called for the event. */
SFUNC void fio_state_callback_add(fio_state_event_type_e e,
                                  void (*func)(void *),
                                  void *arg) {
  if ((uintptr_t)e >= FIO_CALL_NEVER || !func)
    return;
  fio___state_task_s t = {.func = func, .arg = arg};
  unsigned phase = 0;
  fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  if (e == FIO_CALL_ON_INITIALIZE)
    phase = fio___state_init_phase;
  if (phase == 2) {
    /* The current snapshot has already been taken. Defer until its callbacks
     * finish, even if an initialization callback registers another callback. */
    fio___state_pending_s *p =
        (fio___state_pending_s *)FIO_MEM_REALLOC(NULL, 0, sizeof(*p), 0);
    FIO_ASSERT_ALLOC(p);
    *p = (fio___state_pending_s){.task = t};
    if (fio___state_init_pending_tail)
      fio___state_init_pending_tail->next = p;
    else
      fio___state_init_pending_head = p;
    fio___state_init_pending_tail = p;
  }
  fio___state_map_set(FIO___STATE_TASKS_ARRAY + (uintptr_t)e, t, 0);
  fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  if (phase == 3)
    func(arg);
}

/** Removes a callback from the list of callbacks to be called for the event. */
SFUNC int fio_state_callback_remove(fio_state_event_type_e e,
                                    void (*func)(void *),
                                    void *arg) {
  if ((uintptr_t)e >= FIO_CALL_NEVER)
    return -1;
  int ret;
  fio___state_task_s t = {.func = func, .arg = arg};
  fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  ret = fio___state_map_remove(FIO___STATE_TASKS_ARRAY + (uintptr_t)e, t);
  fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  return ret;
}

/** Clears all the existing callbacks for the event. */
SFUNC void fio_state_callback_clear(fio_state_event_type_e e) {
  if ((uintptr_t)e >= FIO_CALL_NEVER)
    return;
  fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  fio___state_map_destroy(FIO___STATE_TASKS_ARRAY + (uintptr_t)e);
  fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
}

FIO_SFUNC void fio___state_cleanup_task_at_exit(void *ignr_); /* fwd decl */

FIO_SFUNC void fio_state_callback_force___task(void *fn_p, void *arg) {
  union {
    void *p;
    void (*fn)(void *);
  } u = {.p = fn_p};
  u.fn(arg);
}
/**
 * Forces all the existing callbacks to run, as if the event occurred.
 *
 * Callbacks are called from last to first (last callback executes first).
 *
 * During an event, changes to the callback list are ignored (callbacks can't
 * remove other callbacks for the same event).
 */
SFUNC void fio_state_callback_force(fio_state_event_type_e e) {
  /** a type-to-string map for callback types */

  if ((uintptr_t)e >= FIO_CALL_NEVER)
    return;
  if (e == FIO_CALL_IN_CHILD) {
    /* make sure the `in_child` events re-initializes all locks (child only). */
    for (size_t i = 0; i < FIO_CALL_NEVER; ++i) {
      FIO___STATE_TASKS_ARRAY_LOCK[i].lock = FIO_LOCK_INIT;
    }
    fio_rand_on_fork(NULL); /* re-seed, so child and parent streams diverge */
  }
  if (e == FIO_CALL_AFTER_FORK) {
    fio_rand_reseed(); /* re-seed shifted random state */
  }
  fio___state_task_s *ary = NULL;
  size_t ary_capa = 0;
  size_t len = 0;
  if (e == FIO_CALL_ON_INITIALIZE) {
    /* FIO_CALL_ON_INITIALIZE should run only once */
    if (fio_trylock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_NEVER].lock))
      return;
    /* State initialization that should run only once */
    fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_ON_INITIALIZE].lock);
    fio___state_init_phase = 1;
    fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_ON_INITIALIZE].lock);
    for (size_t i = 0; i < FIO_CALL_NEVER; ++i)
      if (i != FIO_CALL_ON_INITIALIZE) {
        fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
        fio___state_map_reserve(FIO___STATE_TASKS_ARRAY + i, 32);
        fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
      }
    fio_state_callback_add(FIO_CALL_AFTER_EXIT,
                           fio___state_cleanup_task_at_exit,
                           NULL);
  }

  /* copy task queue while holding the lock */
  fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  FIO_LOG_DEBUG2("(%d) scheduling %s callbacks (%zu tasks).",
                 (int)(fio_getpid()),
                 FIO___STATE_TASKS_NAMES[e],
                 (size_t)FIO___STATE_TASKS_ARRAY[e].count);
  if (FIO___STATE_TASKS_ARRAY[e].w) {
    ary_capa = (sizeof(*ary) * FIO___STATE_TASKS_ARRAY[e].count);
    ary = (fio___state_task_s *)FIO_MEM_REALLOC(NULL, 0, ary_capa, 0);
    FIO_ASSERT_ALLOC(ary);
    for (size_t i = 0; i < FIO___STATE_TASKS_ARRAY[e].w; ++i) {
      if (!FIO___STATE_TASKS_ARRAY[e].ary[i].func)
        continue;
      ary[len++] = FIO___STATE_TASKS_ARRAY[e].ary[i];
    }
  }
  if (e == FIO_CALL_ON_INITIALIZE)
    fio___state_init_phase = 2;
  fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[(uintptr_t)e].lock);
  if (!len && e != FIO_CALL_ON_INITIALIZE)
    return;

  /* perform copied tasks in correct order */
  if (e <= FIO_CALL_ON_IDLE) {
    /* perform tasks in order */
    for (size_t i = 0; i < len; ++i)
      ary[i].func(ary[i].arg);
  } else {
    /* perform tasks in reverse */
    while (len--)
      ary[len].func(ary[len].arg);
  }
  /* cleanup */
  FIO_MEM_FREE(ary, ary_capa);
  if (e == FIO_CALL_ON_INITIALIZE) {
    /* Drain registrations made while the snapshot was executing. The lock is
     * never held while invoking a callback (callbacks may register callbacks).
     */
    for (;;) {
      fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_ON_INITIALIZE].lock);
      fio___state_pending_s *p = fio___state_init_pending_head;
      if (!p) {
        fio___state_init_phase = 3;
        fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_ON_INITIALIZE].lock);
        break;
      }
      fio___state_init_pending_head = p->next;
      if (!p->next)
        fio___state_init_pending_tail = NULL;
      fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[FIO_CALL_ON_INITIALIZE].lock);
      p->task.func(p->task.arg);
      FIO_MEM_FREE(p, sizeof(*p));
    }
  }

  (void)FIO___STATE_TASKS_NAMES; /* if unused */
}

/* *****************************************************************************
Debug Helpers
***************************************************************************** */

FIO_IFUNC void fio_state_callback_print_state(void) {
  FIO_LOG2STDERR("DEBUG:    fio_state_callback maps state:");
  for (size_t i = 0; i < FIO_CALL_NEVER; ++i) {
    fio_lock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
    const size_t count = FIO___STATE_TASKS_ARRAY[i].count;
    const size_t capa = fio___state_map_capa(FIO___STATE_TASKS_ARRAY + i);
    fio_unlock(&FIO___STATE_TASKS_ARRAY_LOCK[i].lock);
    fprintf(stderr,
            "\t%-32s %-4zu out of %-4zu\n",
            FIO___STATE_TASKS_NAMES[i],
            count,
            capa);
  }
}

/* *****************************************************************************
State constructor / destructor
***************************************************************************** */

FIO_CONSTRUCTOR(fio___state_constructor) {
  FIO_LOG_DEBUG2("fio_state_callback maps are now active.");
  /* reserve memory for future use */
  fio_state_callback_force(FIO_CALL_ON_INITIALIZE);
}

FIO_DESTRUCTOR(fio___state_at_exit_hook) {
  fio_state_callback_force(FIO_CALL_AT_EXIT);
  fio_state_callback_force(FIO_CALL_AFTER_EXIT);
}

/* *****************************************************************************
Module Cleanup
***************************************************************************** */

#endif /* FIO_EXTERN_COMPLETE */
#undef FIO_STATE
#endif /* FIO_STATE */
