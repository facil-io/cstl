/* *****************************************************************************
Test - queue and timer queue (`011 queue.h`)
***************************************************************************** */
#include "test-helpers.h"

#define FIO_QUEUE
#include FIO_INCLUDE_FILE

/* tasks per allocation block (approximate, used to cross block bounds) */
#define FIO___QUEUE_TEST_BLOCK (4096 / sizeof(fio_queue_task_s))
#define FIO___QUEUE_TEST_COUNT (FIO___QUEUE_TEST_BLOCK * 4)

typedef struct {
  fio_queue_s *q;
  uintptr_t *counter;
  size_t remaining;
} fio___queue_test_s;

FIO_SFUNC void fio___queue_increment_task(void *counter_, void *unused_) {
  (void)unused_;
  fio_atomic_add((uintptr_t *)counter_, 1);
}

FIO_SFUNC void fio___queue_order_task(void *expected1_, void *expected2_) {
  static intptr_t counter = 0;
  if (!expected1_ && !expected2_) {
    counter = 0;
    return;
  }
  FIO_ASSERT((intptr_t)expected1_ == counter + 1,
             "udata1 value error in queued task");
  FIO_ASSERT((intptr_t)expected2_ == counter + 2,
             "udata2 value error in queued task");
  ++counter;
}

FIO_SFUNC void fio___queue_schedule_more(void *info_, void *unused_) {
  (void)unused_;
  fio___queue_test_s *info = (fio___queue_test_s *)info_;
  fio_atomic_add(info->counter, 1);
  if (!--info->remaining)
    return;
    FIO_ASSERT(!fio_queue_push(info->q, fio___queue_schedule_more, info, NULL),
               "queue push from task failed");
}

FIO_SFUNC int fio___queue_timer_task(void *counter_, void *should_stop_) {
  fio_atomic_add((uintptr_t *)counter_, 1);
  return should_stop_ ? -1 : 0;
}

FIO_SFUNC void test_queue_basic_ordering(void) {
  fio_queue_s q_, *q = &q_;
  fio_queue_init(q);

  fio___queue_order_task(NULL, NULL);
  for (size_t i = 0; i < FIO___QUEUE_TEST_COUNT; ++i) {
    FIO_ASSERT(!fio_queue_push(q,
                               .fn = fio___queue_order_task,
                               .udata1 = (void *)(i + 1),
                               .udata2 = (void *)(i + 2)),
               "fio_queue_push failed");
  }
  FIO_ASSERT(!fio_queue_is_empty(q), "queue empty after pushes");
  fio_queue_perform_all(q);
  FIO_ASSERT(fio_queue_is_empty(q), "queue should be empty after perform_all");
  FIO_ASSERT(fio_queue_perform(q) == -1, "empty queue perform should fail");

  uintptr_t counter = 0;
  for (size_t i = 0; i < FIO___QUEUE_TEST_COUNT; ++i) {
    FIO_ASSERT(!fio_queue_push(q,
                               .fn = fio___queue_increment_task,
                               .udata1 = &counter),
               "fio_queue_push increment failed");
  }
  fio_queue_perform_all(q);
  FIO_ASSERT(counter == FIO___QUEUE_TEST_COUNT,
             "queued increment count mismatch");
  fio_queue_destroy(q);
}

FIO_SFUNC void test_queue_recursive_tasks(void) {
  fio_queue_s q;
  fio_queue_init(&q);
  FIO_ASSERT(fio_queue_perform(&q) == -1, "perform should fail on empty queue");

  uintptr_t counter = 0;
  fio___queue_test_s info = {
      .q = &q,
      .counter = &counter,
      .remaining = 128,
  };
  FIO_ASSERT(!fio_queue_push(&q, fio___queue_schedule_more, &info, NULL),
             "initial recursive task push failed");
  while (!fio_queue_is_empty(&q))
    fio_queue_perform_all(&q);
  FIO_ASSERT(counter == 128, "recursive scheduling count mismatch");

  fio_queue_destroy(&q);
}

/* Task blocks are allocated lazily; destroy frees them; reused (dirty) blocks
 * never leak stale tasks. */
FIO_SFUNC void test_queue_lazy_blocks(void) {
  static fio_queue_s sq = FIO_QUEUE_STATIC_INIT(sq);
  uintptr_t counter = 0;
  FIO_ASSERT(!sq.head.tasks && !sq.tail.tasks,
             "static queue should start without blocks");
  FIO_ASSERT(fio_queue_is_empty(&sq) && fio_queue_perform(&sq) == -1,
             "static queue starts empty");
  FIO_ASSERT(!fio_queue_push(&sq, fio___queue_increment_task, &counter),
             "static queue push failed");
  FIO_ASSERT(sq.head.tasks && sq.head.tasks == sq.tail.tasks,
             "first push should allocate one block");
  FIO_ASSERT(!fio_queue_perform(&sq) && counter == 1,
             "static queue perform failed");
  fio_queue_destroy(&sq);
  FIO_ASSERT(!sq.head.tasks && !sq.tail.tasks, "destroy should free blocks");

  fio_queue_s q;
  fio_queue_init(&q);
  FIO_ASSERT(!q.head.tasks && !q.tail.tasks, "init should not allocate");
  const size_t total = FIO___QUEUE_TEST_BLOCK * 3;
  for (int round = 0; round < 2; ++round) { /* round 1 reuses dirty blocks */
    fio___queue_order_task(NULL, NULL); /* reset order counter */
    for (size_t i = 0; i < total; ++i)
      FIO_ASSERT(!fio_queue_push(&q,
                                 .fn = fio___queue_order_task,
                                 .udata1 = (void *)(i + 1),
                                 .udata2 = (void *)(i + 2)),
                 "fio_queue_push failed");
    FIO_ASSERT(q.head.tasks != q.tail.tasks, "pushes should span blocks");
    if (round) {
      fio_queue_destroy(&q); /* frees pending blocks */
      break;
    }
    fio_queue_perform_all(&q); /* fio___queue_order_task tests order */
    FIO_ASSERT(fio_queue_perform(&q) == -1, "lazy blocks should be empty");
    FIO_ASSERT(q.head.tasks && q.head.tasks == q.tail.tasks,
               "a drained queue should keep exactly one block");
  }
  FIO_ASSERT(fio_queue_is_empty(&q) && !q.head.tasks, "destroy should empty");
  counter = 0;
  FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &counter) &&
                 !fio_queue_perform(&q) && fio_queue_perform(&q) == -1 &&
                 counter == 1,
             "stale task after destroy");
  fio_queue_destroy(&q);
}

FIO_SFUNC void test_timer_queue(void) {
  fio_queue_s q;
  fio_queue_init(&q);
  fio_timer_queue_s timers = FIO_TIMER_QUEUE_INIT;
  uintptr_t counter = 0;

  fio_timer_schedule(&timers,
                     .fn = fio___queue_timer_task,
                     .udata1 = &counter,
                     .on_finish = fio___queue_increment_task,
                     .every = 1,
                     .repetitions = -1,
                     .start_at = fio_time_milli() - 10);
  FIO_ASSERT(counter == 0, "valid timer should be scheduled, not run inline");
  for (size_t i = 0; i < 8; ++i) {
    uint64_t now = fio_time_milli();
    fio_timer_push2queue(&q, &timers, now);
    fio_timer_push2queue(&q, &timers, now);
    FIO_ASSERT(!fio_queue_perform(&q), "timer should enqueue a task");
    FIO_ASSERT(fio_queue_is_empty(&q), "timer should enqueue one task only");
    FIO_ASSERT(counter == i + 1, "timer run count mismatch");
  }
  fio_timer_destroy(&timers);
  FIO_ASSERT(counter == 9, "timer destroy should call on_finish");

  counter = 0;
  int64_t now = fio_time_milli();
  fio_timer_schedule(&timers,
                     .fn = fio___queue_timer_task,
                     .udata1 = &counter,
                     .on_finish = fio___queue_increment_task,
                     .every = 1,
                     .repetitions = 1,
                     .start_at = now - 10);
  fio_timer_push2queue(&q, &timers, now);
  FIO_ASSERT(!fio_queue_perform(&q), "single-use timer not enqueued");
  FIO_ASSERT(counter == 2, "single-use timer plus on_finish count mismatch");
  fio_timer_destroy(&timers);
  FIO_ASSERT(!timers.next, "timer queue should be empty after destroy");

  fio_queue_destroy(&q);
}

/* *****************************************************************************
Test - queue worker threads (buildup, work, teardown)
***************************************************************************** */

/* Counts worker thread start/end events via the global state callbacks.
   The worker threads force these events on buildup and teardown, so the
   deltas assert both correct buildup and complete teardown. */
static uintptr_t fio___queue_workers_started;
static uintptr_t fio___queue_workers_ended;

FIO_SFUNC void fio___queue_worker_started_callback(void *ignore) {
  (void)ignore;
  fio_atomic_add(&fio___queue_workers_started, 1);
}

FIO_SFUNC void fio___queue_worker_ended_callback(void *ignore) {
  (void)ignore;
  fio_atomic_add(&fio___queue_workers_ended, 1);
}

typedef struct {
  fio_queue_s *q;   /* target queue (recursive spawning) */
  uintptr_t done;   /* tasks performed */
  uintptr_t sum;    /* sum of performed task IDs (detects double-runs) */
  uintptr_t issued; /* task IDs issued (recursive spawning) */
  uintptr_t total;  /* expected task count */
} fio___queue_workers_test_s;

FIO_SFUNC uintptr_t fio___queue_workers_load(uintptr_t *p) {
  uintptr_t r;
  fio_atomic_load(r, p);
  return r;
}

/* Busy-waits (yielding) until `*counter` reaches `target`.
   Returns -1 on timeout so a broken queue fails the test instead of hanging. */
FIO_SFUNC int fio___queue_workers_wait(uintptr_t *counter,
                                       uintptr_t target,
                                       int64_t timeout_ms) {
  int64_t deadline = fio_time_milli() + timeout_ms;
  while (fio___queue_workers_load(counter) < target) {
    if (fio_time_milli() > deadline)
      return -1;
    fio_thread_yield();
  }
  return 0;
}

FIO_SFUNC void fio___queue_workers_counted_task(void *id_, void *info_) {
  fio___queue_workers_test_s *info = (fio___queue_workers_test_s *)info_;
  fio_atomic_add(&info->sum, (uintptr_t)id_);
  fio_atomic_add(&info->done, 1);
}

FIO_SFUNC uintptr_t fio___queue_workers_sum_up_to(uintptr_t n) {
  return n * (n + 1) / 2;
}

FIO_SFUNC void fio___queue_workers_assert_lifecycle(uintptr_t started,
                                                    uintptr_t ended) {
  FIO_ASSERT(!fio___queue_workers_wait(&fio___queue_workers_started,
                                       started,
                                       30000),
             "worker thread buildup timed out (%zu/%zu started)",
             (size_t)fio___queue_workers_load(&fio___queue_workers_started),
             (size_t)started);
  FIO_ASSERT(!fio___queue_workers_wait(&fio___queue_workers_ended,
                                       ended,
                                       30000),
             "worker thread teardown timed out (%zu/%zu ended)",
             (size_t)fio___queue_workers_load(&fio___queue_workers_ended),
             (size_t)ended);
}

FIO_SFUNC void test_queue_workers_noop_without_consumers(void) {
  fio_queue_s q;
  fio_queue_init(&q);
  /* stop / wake / join on a queue that never had workers must be no-ops */
  FIO_ASSERT(!fio_queue_workers_stop(&q),
             "fio_queue_workers_stop should report no worker groups");
  fio_queue_workers_wake(&q);
  fio_queue_workers_join(&q);
  uintptr_t counter = 0;
  FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &counter, NULL),
             "push after worker no-ops failed");
  FIO_ASSERT(!fio_queue_perform(&q), "queue unusable after worker no-ops");
  FIO_ASSERT(counter == 1, "task not performed after worker no-ops");
  /* adding zero workers is a valid buildup/teardown edge case */
  FIO_ASSERT(!fio_queue_workers_add(&q, 0), "fio_queue_workers_add(0) failed");
  fio_queue_workers_join(&q);
  FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &counter, NULL),
             "push after zero-worker cycle failed");
  FIO_ASSERT(!fio_queue_perform(&q), "queue unusable after zero-worker cycle");
  FIO_ASSERT(counter == 2, "task not performed after zero-worker cycle");
  fio_queue_destroy(&q);
}

FIO_SFUNC void test_queue_workers_basic(void) {
  const uintptr_t total = FIO___QUEUE_TEST_COUNT;
  fio_queue_s q_, *q = &q_;
  fio_queue_init(q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);

  /* buildup */
  FIO_ASSERT(!fio_queue_workers_add(q, 4), "fio_queue_workers_add failed");
  fio___queue_workers_assert_lifecycle(started + 4, ended);

  /* work */
  fio___queue_workers_test_s info = {.total = total};
  for (uintptr_t i = 1; i <= total; ++i) {
    FIO_ASSERT(!fio_queue_push(q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "worker queue push failed");
  }
  FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 30000),
             "workers did not drain the queue (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                 fio___queue_workers_sum_up_to(total),
             "task sum mismatch - task(s) lost or performed twice");
  FIO_ASSERT(fio_queue_is_empty(q), "queue not empty after workers drained it");
  fio_queue_workers_wake(q); /* must be safe while workers are idle */

  /* teardown */
  FIO_ASSERT(fio_queue_workers_stop(q) == 1,
             "fio_queue_workers_stop should report one worker group");
  fio_queue_workers_join(q);
  fio___queue_workers_assert_lifecycle(started + 4, ended + 4);

  /* queue remains usable after worker teardown */
  FIO_ASSERT(!fio_queue_push(q,
                             .fn = fio___queue_workers_counted_task,
                             .udata1 = (void *)0,
                             .udata2 = &info),
             "push after worker teardown failed");
  FIO_ASSERT(!fio_queue_perform(q), "perform after worker teardown failed");
  FIO_ASSERT(fio___queue_workers_load(&info.done) == total + 1,
             "task after worker teardown not performed");
  fio_queue_destroy(q);
}

FIO_SFUNC void test_queue_workers_backlog(void) {
  const uintptr_t total = 2048;
  fio_queue_s q;
  fio_queue_init(&q);
  fio___queue_workers_test_s info = {.total = total};
  /* push all tasks BEFORE the workers exist (backlog buildup) */
  for (uintptr_t i = 1; i <= total; ++i) {
    FIO_ASSERT(!fio_queue_push(&q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "backlog push failed");
  }
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  FIO_ASSERT(!fio_queue_workers_add(&q, 3), "fio_queue_workers_add failed");
  FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 30000),
             "workers did not drain the backlog (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                 fio___queue_workers_sum_up_to(total),
             "backlog sum mismatch - task(s) lost or performed twice");
  fio_queue_workers_stop(&q);
  fio_queue_workers_join(&q);
  fio___queue_workers_assert_lifecycle(started + 3, ended + 3);
  fio_queue_destroy(&q);
}

/* NOTE: this test uses TWO worker groups (two manager threads) on one queue.
   It originally exposed a library defect (use-after-free in
   fio_queue_workers_join: joiners accessed thread-group objects on the
   manager threads' own stacks after the managers had returned). Fixed in
   the library via the stop-bit handshake + manager-side object lifetime.
   History: ./ai-research/2026-10-07 000 queue worker thread lifecycle.md */
FIO_SFUNC void test_queue_workers_multiple_groups(void) {
  const uintptr_t total = 2048;
  fio_queue_s q;
  fio_queue_init(&q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  /* two worker groups (two manager threads) consume the same queue */
  FIO_ASSERT(!fio_queue_workers_add(&q, 2), "first group add failed");
  FIO_ASSERT(!fio_queue_workers_add(&q, 2), "second group add failed");
  fio___queue_workers_assert_lifecycle(started + 4, ended);
  fio___queue_workers_test_s info = {.total = total};
  for (uintptr_t i = 1; i <= total; ++i) {
    FIO_ASSERT(!fio_queue_push(&q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "multi-group push failed");
  }
  FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 30000),
             "worker groups did not drain the queue (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                 fio___queue_workers_sum_up_to(total),
             "multi-group sum mismatch - task(s) lost or performed twice");
  /* stop + join must terminate BOTH manager threads (list iteration) */
  fio_queue_workers_stop(&q);
  fio_queue_workers_join(&q);
  fio___queue_workers_assert_lifecycle(started + 4, ended + 4);
  FIO_ASSERT(FIO_LIST_IS_EMPTY(&q.consumers),
             "consumer list not empty after joining all worker groups");
  fio_queue_destroy(&q);
}

/* A task that performs its own bookkeeping and then spawns the next task,
   so workers produce and consume concurrently until `total` tasks ran. */
FIO_SFUNC void fio___queue_workers_spawn_task(void *id_, void *info_) {
  fio___queue_workers_test_s *info = (fio___queue_workers_test_s *)info_;
  fio_atomic_add(&info->sum, (uintptr_t)id_);
  fio_atomic_add(&info->done, 1);
  uintptr_t id = fio_atomic_add_fetch(&info->issued, 1);
  if (id > info->total)
    return;
  int err = fio_queue_push(info->q,
                           .fn = fio___queue_workers_spawn_task,
                           .udata1 = (void *)id,
                           .udata2 = info);
  FIO_ASSERT(!err, "recursive worker push failed");
}

FIO_SFUNC void test_queue_workers_concurrent_producers(void) {
  const uintptr_t total = (1ULL << 14);
  const uintptr_t seed = 64;
  fio_queue_s q;
  fio_queue_init(&q);
  fio___queue_workers_test_s info = {.total = total, .issued = seed, .q = &q};
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  FIO_ASSERT(!fio_queue_workers_add(&q, 8), "fio_queue_workers_add failed");
  fio___queue_workers_assert_lifecycle(started + 8, ended);
  for (uintptr_t i = 1; i <= seed; ++i) {
    FIO_ASSERT(!fio_queue_push(&q,
                               .fn = fio___queue_workers_spawn_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "seed push failed");
  }
  FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 60000),
             "concurrent workers did not complete all tasks (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                 fio___queue_workers_sum_up_to(total),
             "concurrent sum mismatch - task(s) lost or performed twice");
  FIO_ASSERT(fio_queue_is_empty(&q), "queue not empty after concurrent drain");
  fio_queue_workers_stop(&q);
  fio_queue_workers_join(&q);
  fio___queue_workers_assert_lifecycle(started + 8, ended + 8);
  fio_queue_destroy(&q);
}

FIO_SFUNC void test_queue_workers_repeated_cycles(void) {
  fio_queue_s q;
  fio_queue_init(&q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  for (uintptr_t round = 0; round < 6; ++round) {
    const uintptr_t total = 512;
    fio___queue_workers_test_s info = {.total = total};
    FIO_ASSERT(!fio_queue_workers_add(&q, 2),
               "fio_queue_workers_add failed on round %zu",
               (size_t)round);
    for (uintptr_t i = 1; i <= total; ++i) {
      FIO_ASSERT(!fio_queue_push(&q,
                                 .fn = fio___queue_workers_counted_task,
                                 .udata1 = (void *)i,
                                 .udata2 = &info),
                 "cycle push failed");
    }
    FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 30000),
               "cycle %zu: workers did not drain the queue (%zu/%zu)",
               (size_t)round,
               (size_t)fio___queue_workers_load(&info.done),
               (size_t)total);
    FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                   fio___queue_workers_sum_up_to(total),
               "cycle %zu: sum mismatch - task(s) lost or performed twice",
               (size_t)round);
    fio_queue_workers_stop(&q);
    fio_queue_workers_join(&q);
  }
  /* 6 rounds x 2 workers must have started AND ended, nothing left behind */
  fio___queue_workers_assert_lifecycle(started + 12, ended + 12);
  FIO_ASSERT(FIO_LIST_IS_EMPTY(&q.consumers),
             "consumer list not empty after repeated worker cycles");
  fio_queue_destroy(&q);
}

FIO_SFUNC void test_queue_workers_destroy_teardown(void) {
  const uintptr_t total = 1024;
  fio_queue_s q_, *q = &q_;
  fio_queue_init(q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  FIO_ASSERT(!fio_queue_workers_add(q, 3), "fio_queue_workers_add failed");
  fio___queue_workers_test_s info = {.total = total};
  for (uintptr_t i = 1; i <= total; ++i) {
    FIO_ASSERT(!fio_queue_push(q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "push failed");
  }
  FIO_ASSERT(!fio___queue_workers_wait(&info.done, total, 30000),
             "workers did not drain the queue (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  /* teardown without explicit stop/join: fio_queue_destroy must stop and join the idle worker group itself. */
  fio_queue_destroy(q);
  fio___queue_workers_assert_lifecycle(started + 3, ended + 3);
}

/* Destroying a queue without workers must NOT perform pending tasks: a full
   queue may be discarded. Uses several task blocks to exercise freeing. */
FIO_SFUNC void test_queue_destroy_discards_without_workers(void) {
  fio_queue_s q;
  fio_queue_init(&q);
  uintptr_t counter = 0;
  for (size_t i = 0; i < FIO___QUEUE_TEST_COUNT; ++i)
    FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &counter, NULL),
               "push failed");
  fio_queue_destroy(&q);
  FIO_ASSERT(!counter, "destroy without workers performed tasks (%zu)",
             (size_t)counter);
  FIO_ASSERT(fio_queue_is_empty(&q), "queue not empty after destroy");
  /* queue is re-initialized and remains usable */
  FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &counter, NULL),
             "push after destroy failed");
  fio_queue_perform_all(&q);
  FIO_ASSERT(counter == 1, "queue unusable after destroying a full queue");
  fio_queue_destroy(&q);
}

/* `fio_queue_workers_join` on a queue with workers must drain pending tasks,
   even when called right after pushing (no waiting for the workers). */
FIO_SFUNC void test_queue_workers_join_drains(void) {
  const uintptr_t total = FIO___QUEUE_TEST_COUNT * 4;
  fio_queue_s q;
  fio_queue_init(&q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  uintptr_t ended = fio___queue_workers_load(&fio___queue_workers_ended);
  FIO_ASSERT(!fio_queue_workers_add(&q, 2), "fio_queue_workers_add failed");
  fio___queue_workers_test_s info = {.total = total};
  for (uintptr_t i = 1; i <= total; ++i)
    FIO_ASSERT(!fio_queue_push(&q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "push failed");
  fio_queue_workers_join(&q);
  FIO_ASSERT(fio___queue_workers_load(&info.done) == total,
             "join did not drain the queue (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  FIO_ASSERT(fio___queue_workers_load(&info.sum) ==
                 fio___queue_workers_sum_up_to(total),
             "join drain sum mismatch - task(s) lost or performed twice");
  FIO_ASSERT(fio_queue_is_empty(&q), "queue not empty after join");
  fio___queue_workers_assert_lifecycle(started + 2, ended + 2);

  /* same promise for fio_queue_destroy with active workers */
  info = (fio___queue_workers_test_s){.total = total};
  FIO_ASSERT(!fio_queue_workers_add(&q, 2), "fio_queue_workers_add failed");
  for (uintptr_t i = 1; i <= total; ++i)
    FIO_ASSERT(!fio_queue_push(&q,
                               .fn = fio___queue_workers_counted_task,
                               .udata1 = (void *)i,
                               .udata2 = &info),
               "push failed");
  fio_queue_destroy(&q);
  FIO_ASSERT(fio___queue_workers_load(&info.done) == total,
             "destroy with workers did not drain the queue (%zu/%zu)",
             (size_t)fio___queue_workers_load(&info.done),
             (size_t)total);
  fio___queue_workers_assert_lifecycle(started + 4, ended + 4);
}

/* *****************************************************************************
MPMC: producers and consumers threads (no workers), per producer FIFO order
***************************************************************************** */
#define FIO___QUEUE_MPMC_PER_PRODUCER 100000UL
#define FIO___QUEUE_MPMC_MAX          8

static fio_queue_s fio___queue_mpmc = FIO_QUEUE_STATIC_INIT(fio___queue_mpmc);
static uintptr_t fio___queue_mpmc_done;
static uintptr_t fio___queue_mpmc_errors;
static uintptr_t fio___queue_mpmc_produced;
static __thread size_t fio___queue_mpmc_last[FIO___QUEUE_MPMC_MAX + 1];

/* each consumer sees every producer's tasks in push order */
FIO_SFUNC void fio___queue_mpmc_task(void *prod_, void *seq_) {
  size_t prod = (size_t)prod_, seq = (size_t)seq_;
  if (fio___queue_mpmc_last[prod] >= seq)
    fio_atomic_add(&fio___queue_mpmc_errors, 1);
  fio___queue_mpmc_last[prod] = seq;
  fio_atomic_add(&fio___queue_mpmc_done, 1);
}

FIO_SFUNC void *fio___queue_mpmc_producer(void *id) {
  for (size_t i = 1; i <= FIO___QUEUE_MPMC_PER_PRODUCER; ++i)
    FIO_ASSERT(!fio_queue_push(&fio___queue_mpmc,
                               .fn = fio___queue_mpmc_task,
                               .udata1 = id,
                               .udata2 = (void *)i),
               "MPMC push failed");
  return NULL;
}

FIO_SFUNC void *fio___queue_mpmc_consumer(void *ignr_) {
  FIO_MEMSET(fio___queue_mpmc_last, 0, sizeof(fio___queue_mpmc_last));
  for (;;) {
    if (!fio_queue_perform(&fio___queue_mpmc))
      continue;
    if (fio___queue_workers_load(&fio___queue_mpmc_produced) &&
        fio_queue_is_empty(&fio___queue_mpmc))
      break;
    FIO_THREAD_YIELD();
  }
  return ignr_;
}

FIO_SFUNC void test_queue_mpmc(void) {
  size_t shapes[][2] = {{1, 1}, {4, 1}, {1, 4}, {4, 4}, {8, 2}};
  for (size_t s = 0; s < sizeof(shapes) / sizeof(shapes[0]); ++s) {
    const size_t np = shapes[s][0], nc = shapes[s][1];
    fio_thread_t p[FIO___QUEUE_MPMC_MAX], c[FIO___QUEUE_MPMC_MAX];
    fio___queue_mpmc_done = fio___queue_mpmc_errors = 0;
    fio___queue_mpmc_produced = 0;
    for (size_t i = 0; i < nc; ++i)
      FIO_ASSERT(!fio_thread_create(c + i, fio___queue_mpmc_consumer, NULL),
                 "consumer thread failed");
    for (size_t i = 0; i < np; ++i)
      FIO_ASSERT(!fio_thread_create(p + i,
                                    fio___queue_mpmc_producer,
                                    (void *)(i + 1)),
                 "producer thread failed");
    for (size_t i = 0; i < np; ++i)
      fio_thread_join(p + i);
    fio_atomic_or(&fio___queue_mpmc_produced, 1);
    for (size_t i = 0; i < nc; ++i)
      fio_thread_join(c + i);
    FIO_ASSERT(fio___queue_mpmc_done == np * FIO___QUEUE_MPMC_PER_PRODUCER,
               "MPMC %zuPx%zuC lost tasks (%zu)",
               np,
               nc,
               (size_t)fio___queue_mpmc_done);
    FIO_ASSERT(!fio___queue_mpmc_errors,
               "MPMC %zuPx%zuC order errors",
               np,
               nc);
    FIO_ASSERT(fio_queue_is_empty(&fio___queue_mpmc), "MPMC queue not empty");
  }
  fio_queue_destroy(&fio___queue_mpmc);
}

/* A task that blocks its worker until the test opens the gate. */
typedef struct {
  uintptr_t started; /* blockers running */
  uintptr_t gate;    /* set to release blockers */
  uintptr_t done;    /* blockers finished */
} fio___queue_blocker_s;

FIO_SFUNC void fio___queue_workers_blocker_task(void *b_, void *unused_) {
  fio___queue_blocker_s *b = (fio___queue_blocker_s *)b_;
  (void)unused_;
  fio_atomic_add(&b->started, 1);
  while (!fio___queue_workers_load(&b->gate))
    fio_thread_yield();
  fio_atomic_add(&b->done, 1);
}

FIO_SFUNC void fio___queue_workers_idle_pause(int64_t ms) {
  int64_t until = fio_time_milli() + ms;
  while (fio_time_milli() < until)
    fio_thread_yield();
}

/* Regression (lost wakeup): tasks pushed while some workers are busy (and the
   queue is empty) must be picked up by the remaining idle workers. */
FIO_SFUNC void fio___queue_workers_test_idle_pickup(size_t groups,
                                                    size_t per_group) {
  const size_t workers = groups * per_group;
  fio_queue_s q;
  fio_queue_init(&q);
  uintptr_t started = fio___queue_workers_load(&fio___queue_workers_started);
  for (size_t i = 0; i < groups; ++i)
    FIO_ASSERT(!fio_queue_workers_add(&q, per_group), "group add failed");
  fio___queue_workers_assert_lifecycle(started + workers,
                                       fio___queue_workers_load(
                                           &fio___queue_workers_ended));
  for (size_t blocked = 1; blocked < workers; ++blocked) {
    fio___queue_blocker_s b = {0};
    fio___queue_workers_idle_pause(20); /* let all workers sleep (cond_wait) */
    for (size_t i = 0; i < blocked; ++i) {
      FIO_ASSERT(!fio_queue_push(&q, fio___queue_workers_blocker_task, &b),
                 "blocker push failed");
      FIO_ASSERT(!fio___queue_workers_wait(&b.started, i + 1, 2000),
                 "idle worker didn't pick up blocker %zu/%zu (%zu groups)",
                 i + 1,
                 blocked,
                 groups);
      fio___queue_workers_idle_pause(5); /* queue empty, idle workers sleep */
    }
    uintptr_t fast = 0;
    for (uintptr_t i = 1; i <= 8; ++i) {
      FIO_ASSERT(!fio_queue_push(&q, fio___queue_increment_task, &fast),
                 "fast push failed");
      FIO_ASSERT(!fio___queue_workers_wait(&fast, i, 2000),
                 "lost wakeup: task %zu not performed while %zu/%zu workers "
                 "blocked (%zu groups)",
                 (size_t)i,
                 blocked,
                 workers,
                 groups);
      fio___queue_workers_idle_pause(2);
    }
    FIO_ASSERT(!fio___queue_workers_load(&b.done),
               "blockers finished early - test is invalid");
    fio_atomic_or(&b.gate, 1);
    FIO_ASSERT(!fio___queue_workers_wait(&b.done, blocked, 2000),
               "blockers did not finish");
  }
  fio_queue_workers_join(&q);
  fio_queue_destroy(&q);
}

FIO_SFUNC void test_queue_workers_idle_pickup(void) {
  fio___queue_workers_test_idle_pickup(1, 4);
  fio___queue_workers_test_idle_pickup(2, 2);
}

int main(void) {
  fio_state_callback_add(FIO_CALL_ON_WORKER_THREAD_START,
                         fio___queue_worker_started_callback,
                         NULL);
  fio_state_callback_add(FIO_CALL_ON_WORKER_THREAD_END,
                         fio___queue_worker_ended_callback,
                         NULL);
  test_queue_basic_ordering();
  test_queue_recursive_tasks();
  test_queue_lazy_blocks();
  test_timer_queue();
  test_queue_mpmc();
  test_queue_destroy_discards_without_workers();
  test_queue_workers_noop_without_consumers();
  test_queue_workers_basic();
  test_queue_workers_backlog();
  test_queue_workers_concurrent_producers();
  test_queue_workers_repeated_cycles();
  test_queue_workers_destroy_teardown();
  test_queue_workers_join_drains();
  test_queue_workers_multiple_groups();
  test_queue_workers_idle_pickup();
  FIO_ASSERT(fio___queue_workers_load(&fio___queue_workers_started) ==
                 fio___queue_workers_load(&fio___queue_workers_ended),
             "worker thread lifecycle leak: %zu started vs %zu ended",
             (size_t)fio___queue_workers_load(&fio___queue_workers_started),
             (size_t)fio___queue_workers_load(&fio___queue_workers_ended));
  return 0;
}
