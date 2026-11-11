/* *****************************************************************************
Test - queue dynamic allocation (`011 queue.h`, static task pool exhausted)
***************************************************************************** */
/* the static pool holds a single block, the rest is dynamically allocated */
#define FIO_QUEUE_RESERVED_TASK_COUNT 64
#include "test-helpers.h"

#define FIO_QUEUE
#include FIO_INCLUDE_FILE

#define FIO___QUEUE_DYN_BACKLOG 2000 /* ~12 blocks */

static fio_queue_s fio___queue_dyn = FIO_QUEUE_STATIC_INIT(fio___queue_dyn);
static size_t fio___queue_dyn_done, fio___queue_dyn_errors,
    fio___queue_dyn_expect;

FIO_SFUNC void fio___queue_dyn_seq_task(void *i_, void *ignr_) {
  fio___queue_dyn_errors += ((size_t)i_ != fio___queue_dyn_expect);
  ++fio___queue_dyn_expect;
  ++fio___queue_dyn_done;
  (void)ignr_;
}

FIO_SFUNC void fio___queue_dyn_count_task(void *ignr1_, void *ignr2_) {
  fio_atomic_add(&fio___queue_dyn_done, 1);
  (void)ignr1_, (void)ignr2_;
}

FIO_SFUNC void *fio___queue_dyn_producer(void *ignr_) {
  for (size_t i = 0; i < 50000; ++i)
    FIO_ASSERT(!fio_queue_push(&fio___queue_dyn,
                               .fn = fio___queue_dyn_count_task),
               "push failed");
  return ignr_;
}

int main(void) {
  /* 1. backlog (no consumers), FIFO across static + dynamic blocks */
  for (int round = 0; round < 3; ++round) {
    for (size_t i = 0; i < FIO___QUEUE_DYN_BACKLOG; ++i)
      FIO_ASSERT(!fio_queue_push(&fio___queue_dyn,
                                 .fn = fio___queue_dyn_seq_task,
                                 .udata1 = (void *)i),
                 "push failed at %zu",
                 i);
    fio___queue_dyn_done = fio___queue_dyn_expect = 0;
    fio_queue_perform_all(&fio___queue_dyn);
    FIO_ASSERT(fio___queue_dyn_done == FIO___QUEUE_DYN_BACKLOG &&
                   !fio___queue_dyn_errors,
               "backlog: done %zu, order errors %zu",
               fio___queue_dyn_done,
               fio___queue_dyn_errors);
    FIO_ASSERT(fio_queue_is_empty(&fio___queue_dyn), "queue should be empty");
  }
  /* 2. destroy with a pending backlog (frees static + dynamic blocks) */
  for (size_t i = 0; i < FIO___QUEUE_DYN_BACKLOG; ++i)
    fio_queue_push(&fio___queue_dyn,
                   .fn = fio___queue_dyn_seq_task,
                   .udata1 = (void *)i);
  fio_queue_destroy(&fio___queue_dyn);
  FIO_ASSERT(fio_queue_is_empty(&fio___queue_dyn),
             "destroy should empty the queue");
  /* 3. concurrent: 4 producers + 4 workers over a tiny pool */
  fio___queue_dyn_done = 0;
  FIO_ASSERT(!fio_queue_workers_add(&fio___queue_dyn, 4), "workers failed");
  fio_thread_t th[4];
  for (size_t i = 0; i < 4; ++i)
    FIO_ASSERT(!fio_thread_create(th + i, fio___queue_dyn_producer, NULL),
               "thread failed");
  for (size_t i = 0; i < 4; ++i)
    fio_thread_join(th + i);
  fio_queue_workers_join(&fio___queue_dyn);
  FIO_ASSERT(fio___queue_dyn_done == 200000,
             "concurrent: done %zu",
             fio___queue_dyn_done);
  fio_queue_destroy(&fio___queue_dyn);
  fprintf(stderr, "* queue dynamic allocation tests passed\n");
  return 0;
}
