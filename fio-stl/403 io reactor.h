/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_IO                 /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************

              IO Reactor - an Evented IO Reactor, Single-Threaded

Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_IO) && !defined(FIO___RECURSIVE_INCLUDE) &&                    \
    !defined(H___FIO_IO_REACTOR___H) &&                                        \
    (defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN))
#define H___FIO_IO_REACTOR___H

/* *****************************************************************************
The IO Reactor Cycle (the actual work)
***************************************************************************** */

/* The first stop signal requests graceful shutdown; a later one forces exit.
 * Stop signals arriving within FIO___IO_SIGNAL_COLLAPSE_MS of the first are
 * collapsed into it: on CTRL+C a worker receives the terminal's SIGINT and,
 * moments later, the master's SIGTERM - one stop request, not an emergency.
 * Logging and shutdown run on the reactor thread, not in the handler. */
#ifndef FIO___IO_SIGNAL_COLLAPSE_MS
#define FIO___IO_SIGNAL_COLLAPSE_MS 100
#endif
static unsigned fio___io_signal_stopping;
static int64_t fio___io_signal_stopping_at;
static void fio___io_signal_stop(int sig, void *flg) {
  int64_t now = fio_time_milli(); /* clock_gettime is async-signal-safe */
  if (!fio_atomic_or(&fio___io_signal_stopping, 1U)) {
    fio_atomic_store(&fio___io_signal_stopping_at, now);
    return;
  }
  /* 0: the first handler hasn't stored its time yet (concurrent signals) */
  int64_t first;
  fio_atomic_load(first, &fio___io_signal_stopping_at);
  if (!first || now - first < FIO___IO_SIGNAL_COLLAPSE_MS)
    return;
  _exit(128 + sig);
  (void)flg;
}

static void fio___io_signal_review(void) {
  if (fio_atomic_or(&fio___io_signal_stopping, 0) && !(FIO___IO.stop & 1U)) {
    fio_io_stop();
    FIO_LOG_INFO("(%d) stop signal detected.", FIO___IO.pid);
  }
  fio_signal_review();
}

static void fio___io_signal_restart(int sig, void *flg) {
  if (fio_io_is_master())
    fio_io_restart(FIO___IO.workers);
  else {
    FIO_LOG_INFO("(%d) restart signal detected.", FIO___IO.pid);
    fio_io_stop();
  }
  (void)sig, (void)flg;
}

FIO_IFUNC int fio___io_queue_timers(void) {
  fio___io_last_tick_update(NULL, NULL);
  fio_timer_push2queue(&FIO___IO.queue, &FIO___IO.timer, FIO___IO.tick);
  int64_t first = fio_timer_next_at(&FIO___IO.timer);
  FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, a) {
    fio_timer_push2queue(a->q, &a->timers, FIO___IO.tick);
    if (first > fio_timer_next_at(&a->timers))
      first = fio_timer_next_at(&a->timers);
  }
  /* convert first event timestamp to delta */
  first -= FIO___IO.tick;
  if (first < 0) /* shouldn't be possible, but just n case */
    first = 0;
  if (first > 0xFFFFFF) /* cap */
    first = 0xFFFFFF;
  return (int)first;
}

FIO_SFUNC void fio___io_tick(int max_timeout) {
  static size_t performed_idle = 0;
  FIO___IO_ASSERT_IO_THREAD();
  int timeout = fio___io_queue_timers();
  if (!fio___io_queue_is_empty())
    timeout = 0;
  if (timeout > max_timeout)
    timeout = max_timeout;
  size_t idle_round = (fio_poll_review(&FIO___IO.poll, timeout) == 0);
  idle_round &= (timeout > 0);
  performed_idle &= idle_round;
  idle_round ^= performed_idle;
  if ((idle_round & !FIO___IO.stop)) {
    fio_state_callback_force(FIO_CALL_ON_IDLE);
    performed_idle = 1;
  }
  fio___io_queue_timers();
  fio___io_review_timeouts();
  fio___io_signal_review();
}

FIO_SFUNC void fio___io_run_async_as_sync(void *ignr_1, void *ignr_2) {
  (void)ignr_1, (void)ignr_2;
  unsigned repeat = 0;
  FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, pos) {
    if (fio_queue_perform(&pos->queue))
      continue;
    repeat = 1;
  }
  if (repeat)
    fio_queue_push(&FIO___IO.queue, fio___io_run_async_as_sync, NULL, NULL);
}

FIO_SFUNC void fio___io_shutdown_task(void *shutdown_start_, void *a2) {
  intptr_t shutdown_start =
      (intptr_t)shutdown_start_ + FIO___IO.shutdown_timeout;
  if (shutdown_start < FIO___IO.tick || FIO_LIST_IS_EMPTY(&FIO___IO.protocols))
    return;
  fio___io_tick(100);
  fio_queue_push(&FIO___IO.queue, fio___io_run_async_as_sync, NULL, NULL);
  fio_queue_push(&FIO___IO.queue, fio___io_shutdown_task, shutdown_start_, a2);
}

FIO_SFUNC void fio___io_shutdown(void) {
  /* collect tick for shutdown start, to monitor for possible timeout */
  fio___io_last_tick_update(NULL, NULL);
  int64_t shutdown_start = fio_io_last_tick();
  size_t connected = 0;
  /* first notify that shutdown is starting */
  fio_state_callback_force(FIO_CALL_ON_SHUTDOWN);
  /* preform on_shutdown callback for each connection and close */
  FIO_LIST_EACH(fio_io_protocol_s,
                reserved.protocols,
                &FIO___IO.protocols,
                pr) {
    FIO_LIST_EACH(fio_io_s, node, &pr->reserved.ios, io) {
      pr->on_shutdown(io); /* TODO / FIX: move callback to task? */
      if (!(io->flags & FIO___IO_FLAG_SUSPENDED))
        fio_io_close(io); /* TODO / FIX: skip close on return value? */
      ++connected;
    }
  }
  FIO_LOG_DEBUG2("(%d) IO Reactor shutting down with %zu connected clients",
                 fio_io_pid(),
                 connected);
  /* cycle while connections exist. */
  fio_queue_push(&FIO___IO.queue,
                 fio___io_shutdown_task,
                 (void *)(intptr_t)shutdown_start,
                 NULL);
  fio___io_queue_perform_all();
  /* in case of timeout, force close remaining connections. */
  connected = 0;
  FIO_LIST_EACH(fio_io_protocol_s,
                reserved.protocols,
                &FIO___IO.protocols,
                pr) {
    FIO_LIST_EACH(fio_io_s, node, &pr->reserved.ios, io) {
      fio_io_close_now(io);
      ++connected;
    }
  }
  FIO_LOG_DEBUG2("(%d) IO Reactor shutdown timeout/done with %zu clients",
                 fio_io_pid(),
                 connected);
  (void)connected; /* if no logger */
  /* perform remaining tasks. */
  fio___io_queue_perform_all();
}

FIO_SFUNC FIO___TSAN_AVOID void fio___io_work_task(void *ignr_1, void *ignr_2) {
  if (FIO___IO.stop)
    goto no_run;
  fio___io_tick(500);
  fio_queue_push(&FIO___IO.queue, fio___io_work_task, ignr_1, ignr_2);
  return;
no_run:
  return;
}

FIO_SFUNC void fio___io_work(int is_worker) {
  FIO___IO.is_worker = is_worker;
  FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, q) {
    fio___io_async_start(q);
  }
  FIO___IO_FLAG_SET(&FIO___IO, FIO___IO_FLAG_ASYNC); /* restarted after forks */
  /* run pre-start callbacks only once, on master */
  if (fio_io_is_master())
    fio_state_callback_force(FIO_CALL_PRE_START);
  /* Performing the queued tasks will spawn any workers waiting to be spawned */
  fio___io_queue_perform_all();
  if (is_worker) {
    fio_state_callback_force(FIO_CALL_ON_START);
  }
  fio___io_wakeup_init();
  FIO_LOG_DEBUG2("(%d) IO reactor work loop starting (is_worker: %d).",
                 fio_io_pid(),
                 is_worker);

  fio_queue_push(&FIO___IO.queue, fio___io_work_task, NULL, NULL);
  FIO___IO_FLAG_SET(&FIO___IO, FIO___IO_FLAG_CYCLING);
  fio___io_queue_perform_all();
  FIO___IO_FLAG_UNSET(&FIO___IO, FIO___IO_FLAG_CYCLING);

  fio___io_shutdown();

  /* no async task runs after this point (i.e., during ON_STOP callbacks) */
  FIO___IO_FLAG_UNSET(&FIO___IO, FIO___IO_FLAG_ASYNC);
  FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, q) {
    fio___io_async_stop(q);
  }
  /* signal all child workers to terminate, parent is going away. */
  FIO___LOCK_LOCK(FIO___IO.lock);
  FIO_LIST_EACH(fio___io_pid_s, node, &FIO___IO.pids, pos) {
    if (!pos->done)
      fio_thread_kill(pos->pid, SIGTERM);
  }
  FIO___LOCK_UNLOCK(FIO___IO.lock);

  fio___io_queue_perform_all();
  fio_state_callback_force(FIO_CALL_ON_STOP);
  fio___io_queue_perform_all();
  FIO___IO.workers = 0;
}

/* *****************************************************************************
Worker Forking
***************************************************************************** */
static void fio___io_spawn_workers_task(void *ignr_1, void *ignr_2);
static void fio___io_unwait_forked_worker(void *thr_);

static void fio___io_wait_for_worker(void *thr_) {
  fio_thread_t t = (fio_thread_t)(uintptr_t)thr_;
  fio_state_callback_remove(FIO_CALL_ON_STOP,
                            fio___io_wait_for_worker,
                            (void *)(uintptr_t)t);
  fio_state_callback_remove(FIO_CALL_IN_CHILD,
                            fio___io_unwait_forked_worker,
                            thr_);
  fio_thread_join(&t);
}

static void fio___io_unwait_forked_worker(void *thr_) {
  fio_state_callback_remove(FIO_CALL_ON_STOP, fio___io_wait_for_worker, thr_);
  fio_state_callback_remove(FIO_CALL_IN_CHILD,
                            fio___io_unwait_forked_worker,
                            thr_);
}

/** Worker sentinel */
static void *fio___io_worker_sentinel(void *pid_data) {
#ifdef WEXITSTATUS
  fio___io_pid_s sentinal = {.pid = (fio_thread_pid_t)(uintptr_t)pid_data};
  int status = 0;
  (void)status;
  fio_thread_t thr = fio_thread_current();
  fio_state_callback_add(FIO_CALL_IN_CHILD,
                         fio___io_unwait_forked_worker,
                         (void *)thr);
  fio_state_callback_add(FIO_CALL_ON_STOP,
                         fio___io_wait_for_worker,
                         (void *)thr);

  FIO___LOCK_LOCK(FIO___IO.lock);
  FIO_LIST_PUSH(&FIO___IO.pids, &sentinal.node);
  FIO___LOCK_UNLOCK(FIO___IO.lock);

  fio_thread_pid_t waited;
  do { /* retry interrupted waits, the child wasn't reaped yet */
    waited = fio_thread_waitpid(sentinal.pid, &status, 0);
  } while (waited == (fio_thread_pid_t)-1 && errno == EINTR);
  if (waited != sentinal.pid && !FIO___IO.stop)
    FIO_LOG_ERROR("(%d) waitpid failed for %d, worker re-spawning might fail.",
                  fio_thread_getpid(),
                  sentinal.pid);
  /* `done` and `stop` are only accessed under the lock while listed. */
  FIO___LOCK_LOCK(FIO___IO.lock);
  sentinal.done = 1;
  FIO_LIST_REMOVE(&sentinal.node);
  FIO___LOCK_UNLOCK(FIO___IO.lock);

  if (!WIFEXITED(status) || WEXITSTATUS(status)) {
    FIO_LOG_WARNING("(%d) abnormal worker exit detected for %d",
                    FIO___IO.pid,
                    sentinal.pid);
    fio_state_callback_force(FIO_CALL_ON_CHILD_CRUSH);
  }
  if (!FIO___IO.stop && !sentinal.stop) {
    FIO_ASSERT_DEBUG(
        0,
        "DEBUG mode prevents worker re-spawning, now crashing parent.");
    // fio_thread_detach(&thr);
    FIO_LOG_WARNING("(%d) worker exit detected, replacing worker %d",
                    FIO___IO.pid,
                    sentinal.pid);
    fio_atomic_add(&FIO___IO.to_spawn, (uint32_t)1);
    fio_queue_push(&FIO___IO.urgent, fio___io_spawn_workers_task, NULL, NULL);
  }
#else /* Non POSIX? no `fork`? no fio_thread_waitpid? */
  FIO_ASSERT(
      0,
      "facil.io doesn't know how to spawn and wait on workers on this system.");
#endif
  return NULL;
}

static void fio___io_spawn_worker(void) {
  fio_thread_t t;
  fio___io_signal_review();

  if (FIO___IO.stop || !fio_io_is_master())
    return;

  fio_thread_pid_t pid = fio_thread_fork();
  FIO_ASSERT(pid != (fio_thread_pid_t)-1, "system call `fork` failed.");
  if (!pid)
    goto is_worker_process;
  if (fio_thread_create(&t, fio___io_worker_sentinel, (void *)(uintptr_t)pid)) {
    FIO_LOG_FATAL(
        "sentinel thread creation failed, no worker will be spawned.");
    /* the worker is untracked - retire and reap it now. */
    fio_thread_kill(pid, SIGTERM);
#ifdef WEXITSTATUS
    {
      int status = 0;
      while (fio_thread_waitpid(pid, &status, 0) == (fio_thread_pid_t)-1 &&
             errno == EINTR)
        ;
    }
#endif
    fio_io_stop();
  }
  return;

is_worker_process:
  /* Only the forking thread survives: a lock held by any other parent thread
   * (e.g., an application thread calling `fio_io_defer`) would never be
   * released. Reset the locks before the queue is used. Better leak the lock,
   * avoid UB. */
  fio___io_reset_in_child();
  FIO___IO.pid = fio_thread_getpid();
  FIO___IO.is_worker = 1;

  /* close all inherited connections immediately? */
  FIO_LIST_EACH(fio_io_protocol_s,
                reserved.protocols,
                &FIO___IO.protocols,
                pr) {
    FIO_LIST_EACH(fio_io_s, node, &pr->reserved.ios, io) {
      fio_io_close_now(io);
    }
  }
  fio___io_queue_perform_all();
  /* TODO: keep? */

  FIO_LOG_INFO("(%d) worker starting up.", fio_io_pid());

  if (FIO___IO.stop)
    goto skip_work;
  fio_state_callback_force(FIO_CALL_IN_CHILD);
  fio___io_queue_perform_all();
  fio_state_callback_force(FIO_CALL_AFTER_FORK);
  fio___io_queue_perform_all();
  fio___io_work(1);
  FIO_LOG_INFO("(%d) worker exiting.", fio_io_pid());
  exit(0);
skip_work:
  FIO_LOG_WARNING("(%d) worker exiting - stop signal detected during restart.",
                  fio_io_pid());
  exit(0);
}

static void fio___io_spawn_workers_task(void *ignr_1, void *ignr_2) {
  static volatile unsigned is_running = 0;

  if (!fio_io_is_master() || !FIO___IO.to_spawn)
    return;
  /* don't run nested */
  if (fio_atomic_or(&is_running, 1))
    return;
  FIO_LOG_INFO("(%d) spawning %d workers.", fio_io_pid(), FIO___IO.to_spawn);

  /* do not allow master tasks to run in worker - pretend to stop. */
  fio___io_last_tick_update(NULL, NULL);
  if (fio_atomic_or_fetch(&FIO___IO.stop, 2) != 2)
    goto faild_or_done;

  FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, q) {
    fio___io_async_stop(q);
  }
  fio___io_queue_perform_all();

  /* perform forking procedure with the stop flag reset. */
  fio_atomic_and_fetch(&FIO___IO.stop, 1);
  fio___io_last_tick_update(NULL, NULL);

  fio_state_callback_force(FIO_CALL_BEFORE_FORK);
  /* perform actual fork */
  do {
    fio___io_spawn_worker();
    fio_state_callback_force(FIO_CALL_IN_MASTER);
  } while (fio_atomic_sub_fetch(&FIO___IO.to_spawn, 1));
  fio_state_callback_force(FIO_CALL_AFTER_FORK);

  /* finish up: restart async queues stopped above (pending / late tasks run),
   * including when spawning from the first queue pass (before cycling). */
  if ((FIO___IO.flags & FIO___IO_FLAG_CYCLING))
    fio___io_defer_no_wakeup(fio___io_work_task, NULL, NULL);
  if ((FIO___IO.flags & FIO___IO_FLAG_ASYNC)) {
    FIO_LIST_EACH(fio_io_async_s, node, &FIO___IO.async, q) {
      fio___io_async_start(q);
    }
  }

faild_or_done:
  is_running = 0;
  (void)ignr_1, (void)ignr_2;
}

/* *****************************************************************************
Starting / Stopping the IO Reactor
***************************************************************************** */

/** Adds `workers` amount of workers to the root IO reactor process. */
SFUNC void fio_io_add_workers(int workers) {
  if (!workers || !fio_io_is_master())
    return;
  fio_atomic_add(&FIO___IO.to_spawn, (uint32_t)fio_io_workers(workers));
  fio_queue_push(&FIO___IO.urgent, fio___io_spawn_workers_task, NULL, NULL);
}

/** Starts the IO reactor, using optional `workers` processes. Will BLOCK! */
SFUNC void fio_io_start(int workers) {
  FIO___IO.stop = 0;
  FIO___IO.workers = fio_io_workers(workers);
  workers = (int)FIO___IO.workers;
  FIO___IO.is_worker = !workers;
  fio_sock_maximize_limits(0);

  fio_atomic_and(&fio___io_signal_stopping, 0U);
  fio_atomic_store(&fio___io_signal_stopping_at, (int64_t)0);
  FIO_ASSERT(!fio_signal_monitor(.sig = SIGINT,
                                 .callback = fio___io_signal_stop,
                                 .immediate = 1),
             "couldn't monitor SIGINT");
  FIO_ASSERT(!fio_signal_monitor(.sig = SIGTERM,
                                 .callback = fio___io_signal_stop,
                                 .immediate = 1),
             "couldn't monitor SIGTERM");
  if (FIO___IO.restart_signal)
    FIO_ASSERT(!fio_signal_monitor(.sig = FIO___IO.restart_signal,
                                   .callback = fio___io_signal_restart),
               "couldn't monitor restart signal");

#ifdef SIGPIPE
  /* Process-lifetime suppression, shared with the TLS backend. Reactor
   * shutdown must not re-enable SIGPIPE for outstanding OpenSSL writes. */
  FIO_ASSERT(!fio_signal_monitor(.sig = SIGPIPE), "couldn't suppress SIGPIPE");
#endif
  fio___io_last_tick_update(NULL, NULL);
  if (workers) {
    FIO___IO.to_spawn = workers;
    fio___io_spawn_workers_task(NULL, NULL);
    FIO_LOG_DEBUG2("(%d) starting facil.io IO reactor in single process mode.",
                   fio_io_root_pid());
  } else {
    FIO_LOG_DEBUG2("(%d) starting facil.io IO reactor in single process mode.",
                   fio_io_root_pid());
  }
  fio___io_work(!workers);
  if (fio_signal_forget(SIGINT))
    FIO_LOG_ERROR("couldn't stop monitoring SIGINT");
  if (fio_signal_forget(SIGTERM))
    FIO_LOG_ERROR("couldn't stop monitoring SIGTERM");
  if (FIO___IO.restart_signal && fio_signal_forget(FIO___IO.restart_signal))
    FIO_LOG_ERROR("couldn't stop monitoring restart signal");
  fio___io_queue_perform_all();
}

/** Returns the number or workers the IO reactor will actually run. */
SFUNC uint16_t fio_io_workers(int workers) {
  if (workers < 0) {
    long cores = -1;
#ifdef _SC_NPROCESSORS_ONLN
    cores = sysconf(_SC_NPROCESSORS_ONLN);
#endif /* _SC_NPROCESSORS_ONLN */
    if (cores == -1L) {
      cores = 8;
      FIO_LOG_WARNING(
          "fio_io_start / fio_io_workers called with negative value for worker "
          "count, but auto-detect failed, assuming %ld CPU cores",
          cores);
    }
    workers = (int)(cores / (0 - (int64_t)workers)); /* INT_MIN safe */
    workers += !workers;
  }
  if (workers > 0x0FFF)
    workers = 0x0FFF;
  return (uint16_t)workers;
}

/** Retiers all existing workers and restarts with the number of workers. */
FIO_SFUNC void fio___io_restart(void *workers_, void *ignr_) {
  int workers = (int)(uintptr_t)workers_;
  (void)ignr_;
  if (!fio_io_is_master())
    return;
  if (!FIO___IO.workers)
    goto no_workers;

  FIO___IO.workers = fio_io_workers(workers);
  workers = (int)FIO___IO.workers;
  if (workers) {
    FIO_LOG_INFO(
        "(%d) shutting down existing workers and (re)spawning %d workers.",
        fio_io_root_pid(),
        workers);
    fio_atomic_add(&FIO___IO.to_spawn, (uint32_t)workers);
    /* schedule workers to spawn - won't run until we return from function. */
    fio_queue_push(&FIO___IO.urgent, fio___io_spawn_workers_task, NULL, NULL);
  } else {
    FIO_LOG_INFO(
        "(%d) shutting down existing workers and switching to single mode.",
        fio_io_root_pid());
  }
  /* signal existing children */
  FIO___LOCK_LOCK(FIO___IO.lock);
  FIO_LIST_EACH(fio___io_pid_s, node, &FIO___IO.pids, w) {
    w->stop = 1;
    /* signal 0 (no restart signal configured) would not stop the worker */
    if (fio_thread_kill(
            w->pid,
            (FIO___IO.restart_signal ? FIO___IO.restart_signal : SIGTERM)))
      FIO_LOG_ERROR("(%d) couldn't signal worker %d to stop.",
                    fio_io_root_pid(),
                    (int)w->pid);
  }
  FIO___LOCK_UNLOCK(FIO___IO.lock);
  /* switch to single mode? */
  if (!workers) {
    fio_state_callback_force(FIO_CALL_ON_START);
    FIO___IO.is_worker = 1;
  }
  return;
no_workers:
  FIO_LOG_ERROR("no workers to restart - IO worker restart is only available "
                "in cluster mode!");
  /* TODO: exec with all listeners intact...? */
  return;
}

SFUNC void fio_io_restart(int workers) {
  fio_queue_push(&FIO___IO.queue,
                 fio___io_restart,
                 (void *)(uintptr_t)workers,
                 NULL);
}

/* *****************************************************************************
Listening to Incoming Connections
***************************************************************************** */

typedef struct {
  fio_io_protocol_s *protocol;
  void *udata;
  void *tls_ctx;
  fio_io_async_s *queue_for_accept;
  fio_queue_s *queue;
  fio_io_s *io;
  void (*on_start)(fio_io_protocol_s *protocol, void *udata);
  void (*on_stop)(fio_io_protocol_s *protocol, void *udata);
  int owner;
  fio_socket_i fd;
  size_t ref_count; /* references beyond the owner's (IO / pending attach) */
  size_t url_len;
  unsigned stopped;
  uint8_t hide_from_log;
  char url[];
} fio___io_listen_s;

FIO_LEAK_COUNTER_DEF(fio_io_listen)

static fio___io_listen_s *fio___io_listen_dup(fio___io_listen_s *l) {
  fio_atomic_add(&l->ref_count, 1);
  return l;
}

FIO_SFUNC void fio___io_listen_attach_task(void *l_);
/** Drops a reference, releasing the listener on the last one. */
static void fio___io_listen_free(void *l_) {
  fio___io_listen_s *l = (fio___io_listen_s *)l_;
  if (fio_atomic_sub(&l->ref_count, 1))
    return;
  fio___io_func_free_context_caller(l->protocol->io_functions.free_context,
                                    l->tls_ctx);
  fio_sock_close(l->fd);

#ifdef AF_UNIX
  /* delete the unix socket file, if any. */
  fio_url_s u = fio_url_parse(l->url, FIO_STRLEN(l->url));
  if (FIO___IO.pid == l->owner && !u.host.buf && !u.port.buf && u.path.buf) {
    unlink(u.path.buf);
  }
#endif

  if (l->on_stop)
    l->on_stop(l->protocol, l->udata);

  if (l->hide_from_log)
    FIO_LOG_DEBUG2("(%d) stopped listening @ %.*s",
                   fio_thread_getpid(),
                   (int)l->url_len,
                   l->url);
  else
    FIO_LOG_INFO("(%d) stopped listening @ %.*s",
                 fio_thread_getpid(),
                 (int)l->url_len,
                 l->url);
  fio___io_queue_perform_all();
  FIO_LEAK_COUNTER_ON_FREE(fio_io_listen);
  FIO_MEM_FREE_(l, sizeof(*l) + l->url_len + 1);
}

/** Releases the owner's reference (once), cancelling any future attachment. */
static void fio___io_listen_stop(void *l_) {
  fio___io_listen_s *l = (fio___io_listen_s *)l_;
  if (fio_atomic_or(&l->stopped, 1U))
    return;
  fio_state_callback_remove(FIO_CALL_AT_EXIT, fio___io_listen_stop, l_);
  fio_state_callback_remove(FIO_CALL_ON_START, fio___io_listen_attach_task, l_);
  fio_state_callback_remove(FIO_CALL_PRE_START,
                            fio___io_listen_attach_task,
                            l_);
  if (l->io) {
    fio_io_close(l->io);
    l->io = NULL;
  }
  fio___io_listen_free(l);
}

SFUNC void fio_io_listen_stop(fio_io_listener_s *listener) {
  if (listener)
    fio___io_listen_stop((void *)listener);
}

/** Returns the URL on which the listener is listening. */
SFUNC fio_buf_info_s fio_io_listener_url(fio_io_listener_s *listener) {
  fio___io_listen_s *l = (fio___io_listen_s *)listener;
  return FIO_BUF_INFO2(l->url, l->url_len);
}

/** Returns true if the listener protocol has an attached TLS context. */
SFUNC int fio_io_listener_is_tls(fio_io_listener_s *listener) {
  fio___io_listen_s *l = (fio___io_listen_s *)listener;
  return !!l->tls_ctx;
}

/** Returns the listener's associated protocol. */
SFUNC fio_io_protocol_s *fio_io_listener_protocol(fio_io_listener_s *listener) {
  fio___io_listen_s *l = (fio___io_listen_s *)listener;
  return l->protocol;
}

/** Returns the listener's associated `udata`. */
SFUNC void *fio_io_listener_udata(fio_io_listener_s *listener) {
  fio___io_listen_s *l = (fio___io_listen_s *)listener;
  return l->udata;
}

/** Sets the listener's associated `udata`, returning the old value. */
SFUNC void *fio_io_listener_udata_set(fio_io_listener_s *listener,
                                      void *new_udata) {
  void *old;
  fio___io_listen_s *l = (fio___io_listen_s *)listener;
  old = l->udata;
  l->udata = new_udata;
  return old;
}

static void fio___io_listen_on_data_task(void *io_, void *ignr_) {
  (void)ignr_;
  fio_io_s *io = (fio_io_s *)io_;
  fio_socket_i fd;
  fio___io_listen_s *l = (fio___io_listen_s *)fio_io_udata(io);
  if (!fio_io_is_open(io)) /* closed while the accept task was queued */
    goto done;
  if ((FIO___IO_FLAG_UNSET(io, FIO___IO_FLAG_SUSPENDED) &
       FIO___IO_FLAG_SUSPENDED))
    fio___io_monitor_in(io);
  while (FIO_SOCK_FD_ISVALID(fd = fio_sock_accept(fio_io_fd(io), NULL, NULL))) {
    // FIO_LOG_DDEBUG2("(%d) accepted new connection with fd %d",
    //                 fio_io_pid(),
    //                 fd);
    /* each receiver owns its own context reference */
    fio_io_attach_fd(fd,
                     l->protocol,
                     l->udata,
                     l->protocol->io_functions.dup_context(l->tls_ctx));
  }
done:
  fio___io_free2(io);
}
static void fio___io_listen_on_data_task_reschd(void *io_, void *ignr_) {
  fio_io_defer(fio___io_listen_on_data_task, io_, ignr_);
}
static void fio___io_listen_on_attach(fio_io_s *io) {
  fio___io_listen_s *l = (fio___io_listen_s *)(io->udata);
  l->queue = (l->queue_for_accept && l->queue_for_accept->q != &FIO___IO.queue)
                 ? l->queue_for_accept->q
                 : NULL;
  if (l->on_start)
    l->on_start(l->protocol, l->udata);
  if (l->hide_from_log)
    FIO_LOG_DEBUG2("(%d) started listening @ %s%s",
                   fio_io_pid(),
                   l->url,
                   l->tls_ctx ? " (TLS)" : "");
  else
    FIO_LOG_INFO("(%d) started listening @ %s%s",
                 fio_io_pid(),
                 l->url,
                 l->tls_ctx ? " (TLS)" : "");
}
static void fio___io_listen_on_shutdown(fio_io_s *io) {
  fio___io_listen_s *l = (fio___io_listen_s *)(io->udata);
  l->queue = fio_io_queue();
}
static void fio___io_listen_on_data(fio_io_s *io) {
  fio___io_listen_s *l = (fio___io_listen_s *)(io->udata);
  if (l->queue) {
    fio_io_suspend(io);
    fio_queue_push(l->queue,
                   fio___io_listen_on_data_task_reschd,
                   fio___io_dup2(io),
                   NULL);
    return;
  }
  fio___io_listen_on_data_task(fio___io_dup2(io), NULL);
}
static void fio___io_listen_on_close(void *buffer, void *l) {
  ((fio___io_listen_s *)l)->io = NULL;
  fio___io_listen_free(l);
  (void)buffer;
}

static fio_io_protocol_s FIO___IO_LISTEN_PROTOCOL = {
    .on_attach = fio___io_listen_on_attach,
    .on_data = fio___io_listen_on_data,
    .on_close = fio___io_listen_on_close,
    .on_timeout = fio_io_touch,
    .on_shutdown = fio___io_listen_on_shutdown,
};

FIO_SFUNC void fio___io_listen_assert_dup(fio_socket_i fd,
                                          fio_socket_i original_fd) {
#if FIO_OS_WIN
  if (FIO_UNLIKELY(!FIO_SOCK_FD_ISVALID(fd))) {
    const int wsa_error = WSAGetLastError();
    FIO_ASSERT(0,
               "listening socket failed to `dup` (original fd: %zu, "
               "WSAGetLastError: %d)",
               (size_t)original_fd,
               wsa_error);
  }
#else
  FIO_ASSERT(FIO_SOCK_FD_ISVALID(fd),
             "listening socket failed to `dup` (original fd: %d, errno: %s)",
             (int)original_fd,
             strerror(errno));
#endif
}

/* Consumes the reference taken when the task was scheduled. */
FIO_SFUNC void fio___io_listen_attach_task_deferred(void *l_, void *ignr_) {
  fio___io_listen_s *l = (fio___io_listen_s *)l_;
  (void)ignr_;
  if (l->stopped) {
    fio___io_listen_free(l); /* stopped before attaching */
    return;
  }
  fio_socket_i fd = fio_sock_dup(l->fd);
  fio___io_listen_assert_dup(fd, l->fd);
  FIO_LOG_DEBUG2("(%d) Called dup to attach new fd as a listening socket.",
                 (int)fio_io_pid());
  /* the reference transfers to the IO (released by on_close) */
  l->io = fio_io_attach_fd(fd, &FIO___IO_LISTEN_PROTOCOL, l, NULL);
}

FIO_SFUNC void fio___io_listen_attach_task(void *l_) {
  /* make sure to run in server thread */
  fio_io_defer(fio___io_listen_attach_task_deferred,
               fio___io_listen_dup((fio___io_listen_s *)l_),
               NULL);
}

int fio_io_listen___(void); /* IDE marker */
/**
 * Sets up a network service on a listening socket.
 *
 * Returns 0 on success or -1 on error.
 *
 * See the `fio_listen` Macro for details.
 */
SFUNC fio_io_listener_s *fio_io_listen
FIO_NOOP(struct fio_io_listen_args_s args) {
  fio___io_listen_s *l = NULL;
  void *built_tls = NULL;
  FIO_STR_INFO_TMP_VAR(url_alt, 2048);
  if (!args.protocol) {
    FIO_LOG_ERROR("fio_io_listen requires a protocol to be assigned.");
    fio_io_tls_free(args.tls);
    return (fio_io_listener_s *)l;
  }
  if (args.on_root && !fio_io_is_master()) {
    FIO_LOG_ERROR("fio_io_listen called with `on_root` by a non-root worker.");
    fio_io_tls_free(args.tls);
    return (fio_io_listener_s *)l;
  }
  if (!args.url) {
    args.url = fio_sys_env("ADDRESS");
    if (!args.url)
      args.url = "0.0.0.0";
  }
  url_alt.len = FIO_STRLEN(args.url);
  if (url_alt.len > 2024) { /* never fall back to a different address */
    FIO_LOG_ERROR("binding address / url too long.");
    fio_io_tls_free(args.tls);
    return (fio_io_listener_s *)l;
  }
  fio_url_s url = fio_url_parse(args.url, url_alt.len);
  args.tls = fio_io_tls_from_url(args.tls, url);
  if (url.scheme.buf &&
      (url.scheme.len > 2 && url.scheme.len < 5 &&
       (url.scheme.buf[0] | (char)0x20) == 't' &&
       (url.scheme.buf[1] | (char)0x20) == 'c') &&
      (url.scheme.buf[2] | (char)0x20) == 'p')
    url.scheme = FIO_BUF_INFO0;
  if (!url.port.buf && !url.scheme.buf) {
    static size_t port_counter = 3000;
    size_t port = fio_atomic_add(&port_counter, 1);
    if (!port_counter | (port_counter > 65535ULL))
      port = port_counter = 3000;
    if (port == 3000 && fio_sys_env("PORT")) {
      char *port_env = fio_sys_env("PORT");
      port = fio_atol(&port_env);
      if (!port | (port > 65535ULL))
        port = 3000;
    }
    url_alt.len = 0;
    fio_string_write2(&url_alt,
                      NULL,
                      FIO_STRING_WRITE_STR2(url.scheme.buf, url.scheme.len),
                      (url.scheme.len ? FIO_STRING_WRITE_STR2("://", 3)
                                      : FIO_STRING_WRITE_STR2(NULL, 0)),
                      FIO_STRING_WRITE_STR2(url.host.buf, url.host.len),
                      FIO_STRING_WRITE_STR2(":", 1),
                      FIO_STRING_WRITE_NUM(port));
    args.url = url_alt.buf;
    url = fio_url_parse(args.url, url_alt.len);
  }

  fio___io_protocol_init_test(args.protocol, !!args.tls);
  built_tls = args.protocol->io_functions.build_context(args.tls, 0);
  if (args.tls && !built_tls) { /* TLS requested: never fall back to plain */
    FIO_LOG_ERROR("(%d) fio_io_listen failed to build a TLS context for %s",
                  fio_io_pid(),
                  args.url);
    fio_io_tls_free(args.tls);
    if (args.on_stop) /* same cleanup contract as a failed bind */
      args.on_stop(args.protocol, args.udata);
    return (fio_io_listener_s *)l;
  }
  fio_buf_info_s url_buf = FIO_BUF_INFO2((char *)args.url, url_alt.len);
  /* remove query details from URL */
  if (url.query.len)
    url_buf.len = url.query.buf - (url_buf.buf + 1);
  else if (url.target.len)
    url_buf.len = url.target.buf - (url_buf.buf + 1);
  l = (fio___io_listen_s *)
      FIO_MEM_REALLOC_(NULL, 0, sizeof(*l) + url_buf.len + 1, 0);
  if (!l) { /* same cleanup contract as a failed bind / TLS context */
    FIO_LOG_ERROR("(%d) fio_io_listen: no memory for %s",
                  fio_io_pid(),
                  args.url);
    fio___io_func_free_context_caller(args.protocol->io_functions.free_context,
                                      built_tls);
    fio_io_tls_free(args.tls);
    if (args.on_stop)
      args.on_stop(args.protocol, args.udata);
    return NULL;
  }
  FIO_LEAK_COUNTER_ON_ALLOC(fio_io_listen);
  *l = (fio___io_listen_s){
      .protocol = args.protocol,
      .udata = args.udata,
      .tls_ctx = built_tls,
      .queue_for_accept = args.queue_for_accept,
      .on_start = args.on_start,
      .on_stop = args.on_stop,
      .owner = FIO___IO.pid,
      .url_len = url_buf.len,
      .hide_from_log = args.hide_from_log,
  };
  FIO_MEMCPY(l->url, url_buf.buf, url_buf.len);
  l->url[l->url_len] = 0;
  fio_io_tls_free(args.tls); /* owned by the call (callers dup to keep it) */

  l->fd = fio_sock_open2(l->url, FIO_SOCK_SERVER | FIO_SOCK_TCP);
  if (!FIO_SOCK_FD_ISVALID(l->fd)) {
    fio___io_listen_free(l);
    return (fio_io_listener_s *)(l = NULL);
  }
  if (fio_io_is_running()) {
    fio___io_listen_attach_task(l);
  } else {
    fio_state_callback_add(
        (args.on_root ? FIO_CALL_PRE_START : FIO_CALL_ON_START),
        fio___io_listen_attach_task,
        (void *)l);
  }
  fio_state_callback_add(FIO_CALL_AT_EXIT, fio___io_listen_stop, l);
  return (fio_io_listener_s *)l;
}

/* *****************************************************************************
Connecting as a Client
***************************************************************************** */

typedef struct {
  fio_io_protocol_s protocol;
  fio_io_protocol_s *upr;
  void (*on_failed)(fio_io_protocol_s *protocol, void *udata);
  void *udata;
  void *tls_ctx;
  size_t url_len;
  char url[];
} fio___io_connecting_s;

FIO_LEAK_COUNTER_DEF(fio___io_connecting_s)

FIO_SFUNC void fio___connecting_cleanup(fio___io_connecting_s *c) {
  FIO_LEAK_COUNTER_ON_FREE(fio___io_connecting_s);
  fio___io_func_free_context_caller(c->protocol.io_functions.free_context,
                                    c->tls_ctx);
  FIO_MEM_FREE_(c, sizeof(*c) + c->url_len + 1);
}

FIO_SFUNC void fio___connecting_on_close(void *buffer, void *udata) {
  fio___io_connecting_s *c = (fio___io_connecting_s *)udata;
  if (c->on_failed)
    c->on_failed(c->upr, c->udata);
  fio___connecting_cleanup(c);
  (void)buffer;
}

FIO_SFUNC void fio___connecting_on_ready(fio_io_s *io) {
  if (!fio_io_is_open(io))
    return;
  /* Readiness is not proof of a successful non-blocking connect: kqueue may
   * report EV_ERROR and poll may report readiness together with POLLERR.
   * Promote only when no async error is pending; otherwise the following
   * on_close routes the failure to `on_failed`. */
  if (fio_sock_error(fio_io_fd(io)))
    return;
  fio___io_connecting_s *c = (fio___io_connecting_s *)fio_io_udata(io);
  FIO_LOG_DEBUG2("(%d) established client connection to %s",
                 fio_io_pid(),
                 c->url);
  fio_io_udata_set(io, c->udata);
  /* The synchronous swap keeps (protocol, udata) atomically consistent.
   * NOTE: fio___io_protocol_set consumes a reference (it ends with
   * fio___io_free_with_flush), so it must be handed a fresh dup2. */
  fio___io_protocol_set((void *)fio___io_dup2(io), (void *)c->upr);
  c->on_failed = NULL;
  fio___io_defer_no_wakeup(fio___connecting_on_close, NULL, (void *)c);
}

void fio_io_connect___(void); /* IDE Marker */
SFUNC fio_io_s *fio_io_connect FIO_NOOP(fio_io_connect_args_s args) {
  if (!args.protocol || !args.url) {
    fio_io_tls_free(args.tls);
    if (args.on_failed)
      fio___io_defer_no_wakeup((void (*)(void *, void *))args.on_failed,
                               args.protocol,
                               args.udata);
    return NULL;
  }
  if (!args.timeout)
    args.timeout = 30000;

  size_t url_len = FIO_STRLEN(args.url);
  fio_url_s url = fio_url_parse(args.url, url_len);
  args.tls = fio_io_tls_from_url(args.tls, url);
  /* opt-in verification: no trust configured -> trust the system store */
  if (args.verify && args.tls && !fio_io_tls_trust_count(args.tls))
    fio_io_tls_trust_add(args.tls, NULL);
  if (args.tls && url.host.len)
    fio___io_tls_peer_name_set(args.tls, url.host.buf, url.host.len);
  /* guarded: the protocol may already have live IOs (e.g., shared with a
   * listener or another client) - re-initializing resets its IO lists. */
  fio___io_protocol_init_test(args.protocol, !!args.tls);
  if (url.query.len)
    url_len = url.query.buf - (args.url + 1);
  else if (url.target.len)
    url_len = url.target.buf - (args.url + 1);
  fio___io_connecting_s *c = (fio___io_connecting_s *)
      FIO_MEM_REALLOC_(NULL, 0, sizeof(*c) + url_len + 1, 0);
  if (!c) {
    FIO_LOG_ERROR("(%d) fio_io_connect: no memory for %s",
                  fio_io_pid(),
                  args.url);
    fio_io_tls_free(args.tls);
    if (args.on_failed)
      fio___io_defer_no_wakeup((void (*)(void *, void *))args.on_failed,
                               args.protocol,
                               args.udata);
    return NULL;
  }
  FIO_LEAK_COUNTER_ON_ALLOC(fio___io_connecting_s);
  *c = (fio___io_connecting_s){
      .protocol =
          {
              .on_ready = fio___connecting_on_ready,
              .on_data = fio___connecting_on_ready,
              .on_close = fio___connecting_on_close,
              .io_functions = args.protocol->io_functions,
              .timeout = args.timeout,
              .buffer_size = args.protocol->buffer_size,
          },
      .upr = args.protocol,
      .on_failed = args.on_failed,
      .udata = args.udata,
      .tls_ctx = args.protocol->io_functions.build_context(args.tls, 1),
  };
  FIO_MEMCPY(c->url, args.url, url_len);
  c->url[url_len] = 0;
  fio_socket_i fd = FIO_SOCKET_INVALID;
  fio_io_s *io = NULL;
  if (args.tls && !c->tls_ctx) /* TLS requested: never fall back to plain */
    FIO_LOG_ERROR("(%d) fio_io_connect failed to build a TLS context for %s",
                  fio_io_pid(),
                  c->url);
  else
    fd = fio_sock_open2(c->url, FIO_SOCK_CLIENT | FIO_SOCK_NONBLOCK);
  if (FIO_SOCK_FD_ISVALID(fd)) {
    /* the TLS context reference transfers to the IO (success or failure) */
    void *tls = c->tls_ctx;
    c->tls_ctx = NULL;
    io = fio_io_attach_fd(fd, &c->protocol, c, tls);
  } else {
    /* never attached. Teardown in IO thread for safety. */
    fio___io_defer_no_wakeup(fio___connecting_on_close, NULL, c);
  }
  fio_io_tls_free(args.tls); /* owned by the call (callers dup to keep it) */
  return io;
}
/* *****************************************************************************
IO Reactor Finish
***************************************************************************** */
#undef FIO___IO_FLAG_SET
#undef FIO___IO_FLAG_UNSET
#undef FIO___IO_GET_TIME_MILLI
#endif /* FIO_IO */
