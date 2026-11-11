/* Exercise the actual attachment body and empty event routes. Close and reactor
 * wakeup are explicit integration stubs below; no native backend is tested.
 * Compile the complete state header; do not substitute the attachment body. */
#define FIO_SOCK
#define FIO_QUEUE
#define FIO_URL
#define FIO_STR
#define FIO_IMAP_CORE
#include "fio-stl/include.h"
#undef SFUNC
#define SFUNC FIO_SFUNC
#define FIO_IO2_DRAFT_021
#include "experimental/io2/fio-stl/020 io api.h"

#define CHECK(c) FIO_ASSERT((c), "%s:%d: %s", __FILE__, __LINE__, #c)
#define SELF(n) CHECK((n).next == &(n) && (n).prev == &(n))
static size_t allocations, releases;
static int fail_alloc;
static size_t argument_allocations, argument_releases;
static void *args_alloc(size_t size) {
  ++argument_allocations;
  void *p = FIO_MEM_REALLOC(NULL, 0, size, 0);
  CHECK(p);
  return p;
}
static void args_free(void *p, size_t size) {
  ++argument_releases;
  FIO_MEM_FREE(p, size);
  (void)size;
}
static void *io_alloc(size_t size, size_t alignment) {
  ++allocations;
  if (fail_alloc)
    return NULL;
  void *p = NULL;
  FIO_MEM_REALLOC_ALIGNED(p, 0, size, 0, alignment);
  CHECK(p);
  FIO_MEMSET(p, 0xA5, size);
  return p;
}
static void io_free(void *p, size_t size) {
  ++releases;
  FIO_MEM_FREE_ALIGNED(p, size);
  (void)size;
}
#undef FIO_MEM_REALLOC_
#undef FIO_MEM_FREE_
#define FIO_MEM_REALLOC_(p, old, size, copy) args_alloc(size)
#define FIO_MEM_FREE_(p, size) args_free((p), (size))
#undef FIO_MEM_REALLOC_ALIGNED_
#undef FIO_MEM_FREE_ALIGNED_
#define FIO_MEM_REALLOC_ALIGNED_(p, old, size, copy, align) \
  ((p) = io_alloc((size), (align)))
#define FIO_MEM_FREE_ALIGNED_(p, size) io_free((p), (size))
#ifndef IO2_TEST_STATE_HEADER
#define IO2_TEST_STATE_HEADER "experimental/io2/fio-stl/021 io state.h"
#endif
#include IO2_TEST_STATE_HEADER

static volatile size_t wakes;
static size_t aborts, attached, closed;
static fio_io2_protocol_s protocols[FIO_IO2_LAYERS_MAX];
static int initial[FIO_IO2_LAYERS_MAX], replaced[FIO_IO2_LAYERS_MAX];
static fio_io2_s *current;
static size_t count, abort_layer;
static int with_abort, retain, nested;
static fio_io2_s *retained;
static fio_io2_protocol_s nested_protocol;
static fio_thread_t reactor_thread;
static void on_reactor(void) {
  fio_thread_t here = fio_thread_current();
  CHECK(fio_thread_equal(&here, &reactor_thread));
}

FIO_SFUNC int fio___io2_file_submit(void (*task)(void *, void *), void *arg) {
  (void)task;
  (void)arg;
  CHECK(0);
  return -1;
}
SFUNC void fio_io2_defer(void (*fn)(void *, void *), void *a, void *b) {
  CHECK(!fio_queue_push(&FIO___IO2.queue, fn, a, b));
  fio_atomic_add(&wakes, 1);
}
/* Model only the declared close boundary. The actual close/cancellation path
 * remains unimplemented. In particular, it must latch abort while attaching. */
SFUNC void fio_io2_close_now(fio_io2_s *io) {
  if (io->flags & FIO___IO2_ATTACHING) {
    io->flags |= FIO___IO2_ABORT_PENDING;
    return;
  }
  if (io->flags & FIO___IO2_TERMINAL)
    return;
  CHECK(attached == count);
  ++aborts;
  io->flags |= FIO___IO2_TERMINAL | FIO_IO2_STATE_CLOSING |
               FIO_IO2_STATE_READ_CLOSED | FIO_IO2_STATE_WRITE_CLOSED;
  FIO_LIST_REMOVE_RESET(&io->node);
  FIO_LIST_REMOVE_RESET(&io->runnable);
  /* Stress attachment's temporary reference: drop the open reference now.
   * Real close must also cancel backend work and discard queued data. */
  CHECK(fio___io2_free(io) == -1);
}

static void detached(fio_io2_event_s *e) {
  (void)e;
  CHECK(0);
}
static void closed_cb(fio_io2_event_s *e) {
  on_reactor();
  CHECK(attached == count);
  CHECK(e->udata == initial);
  size_t i = count - ++closed;
  CHECK(e->protocol == protocols + i);
  CHECK(e->pdata == (protocols[i].on_attach ? (void *)(replaced + i)
                                            : (void *)(initial + i)));
  CHECK(!e->deliver && !e->write);
  CHECK(e->payload.fd == -1 && !e->payload.len);
  CHECK(!(e->io->flags & FIO___IO2_ATTACHING));
  e->pdata = NULL;
}
static void attached_cb(fio_io2_event_s *e) {
  on_reactor();
  size_t i = attached++;
  CHECK(i < count);
  if (!i)
    current = e->io;
  CHECK(e->io == current && e->protocol == protocols + i);
  CHECK(e->pdata == initial + i);
  CHECK(e->io->udata == initial);
  CHECK(e->udata == initial);
  CHECK(e->payload.fd == -1 && !e->payload.buf && !e->payload.len);
  CHECK(!e->state);
  CHECK(e->io->flags & FIO___IO2_ATTACHING);
  CHECK(!(e->io->flags & FIO___IO2_TERMINAL));
  CHECK(e->io->active > 0);
  CHECK(e->deliver == fio___io2_event_deliver);
  CHECK(e->write == fio___io2_event_write);
  CHECK(e->io->protocols[count - 1] == protocols + count - 1);
  CHECK(protocols[count - 1].reserved.ios.prev == &e->io->node);
  for (size_t j = 0; j < count; ++j) {
    CHECK(e->io->layers[j].pdata == (j < i ? (void *)(replaced + j)
                                          : (void *)(initial + j)));
    SELF(e->io->layers[j].out);
  }
  CHECK(!e->deliver(e, (fio_io2_write_args_s){.fd = -1}));
  CHECK(!e->write(e, (fio_io2_write_args_s){.fd = -1}));
  if (nested && !i) {
    fio_io2_s *other = fio_io2_attach_unsafe(
        .protocols = {{.protocol = &nested_protocol, .pdata = NULL}});
    CHECK(other && other != e->io && !other->layers[0].pdata);
    CHECK(!fio___io2_free(other));
  }
  if (with_abort && i == abort_layer) {
    fio_io2_close_now(e->io);
    fio_io2_close_now(e->io);
    CHECK(!aborts && !closed);
    CHECK(!(e->io->flags & FIO___IO2_TERMINAL));
  }
  if (retain && !i)
    retained = fio_io2_dup(e->io);
  e->pdata = replaced + i;
  e->udata = NULL; /* event snapshots are not an application-data setter */
}
static void reset(size_t n) {
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  FIO_MEMSET(protocols, 0, sizeof(protocols));
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i)
    protocols[i] = (fio_io2_protocol_s){.on_attach = attached_cb,
                                      .on_detach = detached,
                                      .on_close = closed_cb};
  current = retained = NULL;
  attached = closed = aborts = 0;
  wakes = 0;
  with_abort = retain = nested = 0;
  count = n;
}
static fio_io2_attach_args_s args_new(void) {
  fio_io2_attach_args_s a = {.udata = initial};
  for (size_t i = 0; i < count; ++i) {
    a.protocols[i].protocol = protocols + i;
    a.protocols[i].pdata = initial + i;
  }
  return a;
}
/* Rejection callbacks never have an IO, but must receive application data.
 * Test distinct values even for duplicate protocol definitions. */
static size_t rejected, expected_rejections;
static void rejection_cb(fio_io2_event_s *e) {
  on_reactor();
  CHECK(!e->io && !e->state && !e->deliver && !e->write);
  CHECK(e->udata == initial);
  CHECK(e->payload.fd == -1 && !e->payload.buf && !e->payload.len);
  CHECK(e->pdata == initial + expected_rejections - ++rejected);
}
static void invalid(void) {
  reset(2);
  size_t attempts = allocations;
  CHECK(!fio_io2_attach_unsafe(.udata = initial));
  fio_io2_attach_args_s a = args_new();
  protocols[0].on_close = protocols[1].on_close = rejection_cb;
  a.protocols[1].protocol = protocols;
  expected_rejections = 2;
  rejected = 0;
  CHECK(!(fio_io2_attach_unsafe)(a));
  CHECK(rejected == 2);
  CHECK(!attached && !closed && !wakes && allocations == attempts);
  a = args_new();
  rejected = 0;
  fail_alloc = 1;
  CHECK(!(fio_io2_attach_unsafe)(a));
  fail_alloc = 0;
  CHECK(rejected == 2);
  CHECK(!attached && !closed && !wakes && allocations == attempts + 1);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  CHECK(!protocols[0].reserved.ios.next);
}
static void ordinary(size_t n) {
  reset(n);
  nested = 1;
  fio_io2_s *io = (fio_io2_attach_unsafe)(args_new());
  CHECK(io && attached == n);
  CHECK(!io->ref && !io->flags && !wakes);
  CHECK(!fio___io2_free(io));
  CHECK(closed == n);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
}
static void shared_top(void) {
  reset(1);
  protocols[0].on_attach = protocols[0].on_close = NULL;
  fio_io2_attach_args_s a = {.protocols = {{.protocol = protocols,
                                          .pdata = initial}}};
  fio_io2_s *first = (fio_io2_attach_unsafe)(a);
  fio_io2_s *second = (fio_io2_attach_unsafe)(a);
  CHECK(first && second && first != second);
  CHECK(first->layers[0].pdata == initial);
  CHECK(second->layers[0].pdata == initial);
  CHECK(FIO___IO2.protocols.next == &protocols[0].reserved.protocols);
  CHECK(FIO___IO2.protocols.prev == &protocols[0].reserved.protocols);
  CHECK(protocols[0].reserved.ios.next == &first->node);
  CHECK(protocols[0].reserved.ios.prev == &second->node);
  CHECK(!fio___io2_free(first));
  CHECK(protocols[0].reserved.ios.next == &second->node);
  CHECK(FIO___IO2.protocols.next == &protocols[0].reserved.protocols);
  CHECK(!fio___io2_free(second));
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  first = (fio_io2_attach_unsafe)(a);
  CHECK(first && first->layers[0].pdata == initial);
  CHECK(!fio___io2_free(first));
}
static void reattach_cb(fio_io2_event_s *e) {
  CHECK(e->pdata == initial);
  ++attached;
  if (attached == 1)
    fio_io2_close_now(e->io);
}
static void reattach_closed(fio_io2_event_s *e) {
  CHECK(e->pdata == initial);
  ++closed;
}
static void aborted_then_attach(void) {
  reset(1);
  protocols[0].on_attach = reattach_cb;
  protocols[0].on_close = reattach_closed;
  fio_io2_s *aborted = (fio_io2_attach_unsafe)(args_new());
  CHECK(aborted && aborts == 1 && !closed);
  SELF(aborted->node);
  CHECK(FIO_LIST_IS_EMPTY(&protocols[0].reserved.ios));
  fio_io2_s *next = (fio_io2_attach_unsafe)(args_new());
  CHECK(next && next != aborted);
  CHECK(FIO___IO2.protocols.next == &protocols[0].reserved.protocols);
  CHECK(FIO___IO2.protocols.prev == &protocols[0].reserved.protocols);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(attached == 2 && closed == 1);
  CHECK(protocols[0].reserved.ios.next == &next->node);
  CHECK(FIO___IO2.protocols.next == &protocols[0].reserved.protocols);
  CHECK(!fio___io2_free(next));
  CHECK(closed == 2);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
}
static void top_also_lower(void) {
  reset(2);
  protocols[0].on_attach = protocols[0].on_close = NULL;
  protocols[1].on_attach = protocols[1].on_close = NULL;
  fio_io2_s *single = fio_io2_attach_unsafe(.protocols = {{.protocol = protocols}});
  fio_io2_s *stack = (fio_io2_attach_unsafe)(args_new());
  CHECK(single && stack);
  CHECK(protocols[0].reserved.ios.next == &single->node);
  CHECK(protocols[1].reserved.ios.next == &stack->node);
  CHECK(!fio___io2_free(stack));
  CHECK(protocols[0].reserved.ios.next == &single->node);
  CHECK(FIO___IO2.protocols.next == &protocols[0].reserved.protocols);
  CHECK(FIO___IO2.protocols.prev == &protocols[0].reserved.protocols);
  CHECK(!fio___io2_free(single));
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
}
static void nulls_and_terminator(void) {
  reset(1);
  protocols[0].on_attach = protocols[0].on_close = NULL;
  fio_io2_attach_args_s a = {.protocols = {{.protocol = protocols}}};
  fio_io2_s *io = (fio_io2_attach_unsafe)(a);
  CHECK(io && !attached && !io->layers[0].pdata && !io->protocols[1]);
  CHECK(!fio___io2_free(io));
  CHECK(!closed);
  SELF(protocols[0].reserved.ios);
  SELF(protocols[0].reserved.protocols);
}
static void abort_during_attach(size_t layer, int extra_ref) {
  reset(FIO_IO2_LAYERS_MAX);
  with_abort = 1;
  abort_layer = layer;
  retain = extra_ref;
  fio_io2_s *io = (fio_io2_attach_unsafe)(args_new());
  CHECK(io && attached == count && aborts == 1 && !closed);
  CHECK(io->flags & FIO___IO2_TERMINAL);
  CHECK(!(io->flags & (FIO___IO2_ATTACHING | FIO___IO2_ABORT_PENDING)));
  CHECK(wakes == 1);
  fio_queue_perform_all(&FIO___IO2.queue);
  if (extra_ref) {
    CHECK(!closed && retained == io);
    fio_io2_free(retained);
    fio_queue_perform_all(&FIO___IO2.queue);
  }
  CHECK(closed == count);
}
/* Worker calls return status, never an IO pointer. Its stack arguments may
 * disappear before the reactor runs either attachment or rejection cleanup. */
static void *submit_worker(void *invalid_) {
  fio_io2_attach_args_s a = args_new();
  int bad = (invalid_ != NULL);
  if (bad)
    a.protocols[1].protocol = a.protocols[0].protocol;
  CHECK((fio_io2_attach)(a) == (bad ? -1 : 0));
  FIO_MEMSET(&a, 0xA5, sizeof(a));
  return NULL;
}
static void safe_worker(int invalid_args) {
  reset(2);
  expected_rejections = 2;
  rejected = 0;
  if (invalid_args)
    protocols[0].on_close = protocols[1].on_close = rejection_cb;
  fio_thread_t worker;
  CHECK(!fio_thread_create(&worker, submit_worker,
                           invalid_args ? (void *)initial : NULL));
  CHECK(!fio_thread_join(&worker));
  CHECK(!attached && !closed && !rejected && wakes == 1);
  CHECK(!protocols[0].reserved.ios.next);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  fio_queue_perform_all(&FIO___IO2.queue);
  if (invalid_args) {
    CHECK(rejected == 2 && !attached && !current);
  } else {
    CHECK(attached == 2 && current);
    CHECK(!fio___io2_free(current));
    CHECK(closed == 2);
  }
}
static void safe_rejections(void) {
  reset(1);
  protocols[0].on_close = rejection_cb;
  expected_rejections = 1;
  rejected = 0;
  /* Protocol zero is absent; still release a supplied application protocol. */
  fio_io2_attach_args_s a = {.udata = initial};
  a.protocols[1].protocol = protocols;
  a.protocols[1].pdata = initial;
  CHECK((fio_io2_attach)(a) == -1);
  CHECK(!rejected);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(rejected == 1);
#if FIO_IO2_LAYERS_MAX > 2
  /* Do not leak the application protocol supplied after a gap. */
  rejected = 0;
  expected_rejections = 2;
  a = (fio_io2_attach_args_s){.udata = initial};
  a.protocols[0].protocol = protocols;
  a.protocols[0].pdata = initial;
  a.protocols[2].protocol = protocols;
  a.protocols[2].pdata = initial + 1;
  CHECK((fio_io2_attach)(a) == -1);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(rejected == 2);
#endif
  /* Valid submission may fail IO allocation later; still clean on reactor. */
  rejected = 0;
  expected_rejections = 1;
  a = args_new();
  CHECK(!(fio_io2_attach)(a));
  fail_alloc = 1;
  fio_queue_perform_all(&FIO___IO2.queue);
  fail_alloc = 0;
  CHECK(rejected == 1);
}
static size_t owned_cleaned;
static void owned_layer_close(fio_io2_event_s *e) {
  on_reactor();
  CHECK(!e->io && e->pdata && e->udata);
  /* A higher application layer may already have released the shared hint. */
  FIO_MEM_FREE(e->pdata, sizeof(int));
  ++owned_cleaned;
}
static void owned_app_close(fio_io2_event_s *e) {
  CHECK(*(int *)e->udata == 42);
  owned_layer_close(e);
  FIO_MEM_FREE(e->udata, sizeof(int));
  ++owned_cleaned;
}
static void rejected_resources(void) {
  reset(2);
  protocols[0].on_close = owned_layer_close;
  protocols[1].on_close = owned_app_close;
  fio_io2_attach_args_s a = args_new();
  a.protocols[1].pdata = FIO_MEM_REALLOC(NULL, 0, sizeof(int), 0);
  CHECK(a.protocols[1].pdata);
  a.udata = FIO_MEM_REALLOC(NULL, 0, sizeof(int), 0);
  CHECK(a.udata);
  *(int *)a.udata = 42;
  /* Missing transport still cleans the supplied application's two resources. */
  a.protocols[0].protocol = NULL;
  a.protocols[0].pdata = NULL;
  owned_cleaned = 0;
  CHECK((fio_io2_attach)(a) == -1);
  CHECK(!owned_cleaned);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(owned_cleaned == 2);
  /* If allocation fails after valid submission, top-down cleanup releases
   * application data first, then lower-layer data without accessing the hint. */
  a = args_new();
  for (size_t i = 0; i < 2; ++i) {
    a.protocols[i].pdata = FIO_MEM_REALLOC(NULL, 0, sizeof(int), 0);
    CHECK(a.protocols[i].pdata);
  }
  a.udata = FIO_MEM_REALLOC(NULL, 0, sizeof(int), 0);
  CHECK(a.udata);
  *(int *)a.udata = 42;
  owned_cleaned = 0;
  CHECK(!(fio_io2_attach)(a));
  fail_alloc = 1;
  fio_queue_perform_all(&FIO___IO2.queue);
  fail_alloc = 0;
  CHECK(owned_cleaned == 3);
}
static void safe_abort(void) {
  reset(FIO_IO2_LAYERS_MAX);
  with_abort = 1;
  abort_layer = 0;
  CHECK(!(fio_io2_attach)(args_new()));
  CHECK(!attached && !closed);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(attached == count && aborts == 1 && closed == count);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
}
static void safe_inline(void) {
  reset(1);
  CHECK(!fio_io2_attach(.protocols = {{.protocol = protocols,
                                      .pdata = initial}},
                        .udata = initial));
  CHECK(!attached && !current); /* even the reactor thread always queues */
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(attached == 1 && current);
  CHECK(!fio___io2_free(current));
}
int main(void) {
  reactor_thread = fio_thread_current();
  invalid();
  nulls_and_terminator();
  shared_top();
  aborted_then_attach();
  top_also_lower();
  ordinary(1);
  ordinary(FIO_IO2_LAYERS_MAX);
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i) {
    abort_during_attach(i, 0);
    abort_during_attach(i, 1);
  }
  safe_inline();
  safe_abort();
  safe_worker(0);
  safe_worker(1);
  safe_rejections();
  rejected_resources();
  CHECK(allocations == releases + 3); /* three injected IO allocation failures */
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  CHECK(argument_allocations == argument_releases && argument_allocations > 0);
  fprintf(stderr, "IO2 actual attach PASS (abort/wakeup integration stubs)\n");
  return 0;
}
