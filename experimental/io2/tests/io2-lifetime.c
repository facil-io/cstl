/* Actual opt-in IO2 lifetime helpers. Reactor defer/wakeup is an explicit test
 * stub: this tests ownership and cleanup, not a dispatcher or native backend.
 */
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
#define SELF(n)  CHECK((n).next == &(n) && (n).prev == &(n))

/* Wrap only the draft allocations; poison fresh storage and check matching
 * allocation families and sizes, including external/file packet headers. */
static struct {
  void *ptr;
  size_t size;
  int aligned;
} allocations[64];
static size_t allocation_attempts, frees, live;
static int fail_alloc, bad_rounding;
static size_t test_round(size_t size) {
  return bad_rounding ? 0 : FIO_MEM_ALLOC_SIZE(size);
}
static void *test_alloc(size_t size, size_t alignment) {
  ++allocation_attempts;
  if (fail_alloc)
    return NULL;
  void *p = NULL;
  if (alignment)
    FIO_MEM_REALLOC_ALIGNED(p, 0, size, 0, alignment);
  else
    p = FIO_MEM_REALLOC(NULL, 0, size, 0);
  CHECK(p);
  FIO_MEMSET(p, 0xA5, size);
  for (size_t i = 0; i < 64; ++i) {
    if (allocations[i].ptr)
      continue;
    allocations[i].ptr = p;
    allocations[i].size = size;
    allocations[i].aligned = !!alignment;
    ++live;
    return p;
  }
  CHECK(0);
  return NULL;
}
static void test_free(void *p, size_t size, int aligned) {
  for (size_t i = 0; i < 64; ++i) {
    if (allocations[i].ptr != p)
      continue;
    CHECK(allocations[i].size == size);
    CHECK(allocations[i].aligned == aligned);
    allocations[i].ptr = NULL;
    --live;
    ++frees;
    if (aligned)
      FIO_MEM_FREE_ALIGNED(p, size);
    else
      FIO_MEM_FREE(p, size);
    return;
  }
  CHECK(0);
}
#undef FIO_MEM_REALLOC_
#undef FIO_MEM_FREE_
#undef FIO_MEM_REALLOC_ALIGNED_
#undef FIO_MEM_FREE_ALIGNED_
#undef FIO_MEM_ALLOC_SIZE
#define FIO_MEM_ALLOC_SIZE(size)             test_round(size)
#define FIO_MEM_REALLOC_(p, old, size, copy) test_alloc((size), 0)
#define FIO_MEM_FREE_(p, size)               test_free((p), (size), 0)
#define FIO_MEM_REALLOC_ALIGNED_(p, old, size, copy, align)                    \
  ((p) = test_alloc((size), (align)))
#define FIO_MEM_FREE_ALIGNED_(p, size) test_free((p), (size), 1)
#include "experimental/io2/fio-stl/021 io state.h"
#include "io2-link-stubs.h"

static volatile size_t wakes;
/* The reactor is not implemented. Verify that public free uses its declared
 * queue-and-wakeup entry point instead of pushing directly into a queue. */
SFUNC void fio_io2_defer(void (*fn)(void *, void *), void *a, void *b) {
  CHECK(!fio_queue_push(&FIO___IO2.queue, fn, a, b));
  fio_atomic_add(&wakes, 1);
}

static size_t releases;
static intptr_t last_fd;
static void external_free(void *p) {
  ++releases;
  free(p);
}
static void file_close(intptr_t fd) {
  ++releases;
  last_fd = fd;
}
static fio___io2_packet_s *external_packet(void) {
  fio___io2_packet_s *p = fio___io2_packet_new(0);
  CHECK(p);
  p->etype = FIO___IO2_PACKET_EXTERNAL;
  p->external.buf = malloc(7);
  CHECK(p->external.buf);
  p->external.dealloc = external_free;
  p->offset = 2;
  p->length = 5;
  return p;
}
static void packets(void) {
  CHECK(!fio___io2_packet_dup(NULL));
  CHECK(fio___io2_packet_free(NULL) == -1);
  size_t before = allocation_attempts;
  CHECK(!fio___io2_packet_new(SIZE_MAX));
  CHECK(!fio___io2_packet_new(SIZE_MAX - sizeof(fio___io2_packet_s) + 1));
  CHECK(allocation_attempts == before);
  bad_rounding = 1;
  CHECK(!fio___io2_packet_new(1));
  CHECK(allocation_attempts == before);
  bad_rounding = 0;
  fail_alloc = 1;
  CHECK(!fio___io2_packet_new(0));
  CHECK(!fio___io2_packet_new(31));
  fail_alloc = 0;
  for (size_t capacity = 0; capacity <= 31; capacity += 31) {
    fio___io2_packet_s *p = fio___io2_packet_new(capacity);
    CHECK(p && !p->ref && !p->offset && !p->length);
    CHECK(p->etype == FIO___IO2_PACKET_DATA);
    CHECK(!p->node.next && !p->node.prev);
    CHECK(p->data.capa >= capacity);
    FIO_MEMSET(p->buf, 'x', p->data.capa);
    CHECK(fio___io2_packet_dup(p) == p && p->ref == 1);
    before = frees;
    CHECK(fio___io2_packet_free(p) == -1);
    CHECK(!p->ref && frees == before);
    CHECK(!fio___io2_packet_free(p) && frees == before + 1);
  }
  fio___io2_packet_s *p = external_packet();
  fio_list_node_s head = FIO_LIST_INIT(head);
  FIO_LIST_PUSH(&head, &p->node);
  CHECK(fio___io2_packet_dup(p) == p);
  CHECK(fio___io2_packet_free(p) == -1 && releases == 0);
  CHECK(head.next == &p->node && head.prev == &p->node);
  CHECK(!fio___io2_packet_free(p));
  SELF(head);
  CHECK(releases == 1);
  p = fio___io2_packet_new(0);
  CHECK(p);
  p->etype = FIO___IO2_PACKET_EXTERNAL;
  p->external.buf = (char *)"static";
  p->external.dealloc = NULL;
  CHECK(!fio___io2_packet_free(p));
  p = fio___io2_packet_new(0);
  CHECK(p);
  p->etype = FIO___IO2_PACKET_FILE;
  p->file.fd = 0;
  p->file.close = file_close;
  CHECK(!fio___io2_packet_free(p));
  CHECK(releases == 2 && last_fd == 0);
  p = fio___io2_packet_new(0);
  CHECK(p);
  p->etype = FIO___IO2_PACKET_FILE;
  p->file.fd = INTPTR_MAX;
  p->file.close = NULL;
  CHECK(!fio___io2_packet_free(p) && releases == 2);
  CHECK(!live);
}

static fio_io2_s *closing;
static size_t trace[32], trace_at, packet_frees_before_cleanup;
static int states[FIO_IO2_LAYERS_MAX];
static uint32_t visible_state;
static void on_close(fio_io2_event_s *e) {
  CHECK(e->io == closing);
  size_t layer = (size_t)((int *)e->pdata - states);
  CHECK(layer < FIO_IO2_LAYERS_MAX);
  CHECK(e->protocol == closing->protocols[layer]);
  CHECK(e->payload.fd == -1 && !e->payload.buf && !e->payload.len);
  CHECK(!e->write && !e->deliver && e->state == visible_state);
  CHECK(frees == packet_frees_before_cleanup);
  CHECK(fio_io2_env_get(closing, .name = {.len = 0}) == closing);
  trace[trace_at++] = layer;
  /* Final cleanup ignores writeback; there is no subsequent detach callback. */
  e->pdata = NULL;
}
static void on_detach(fio_io2_event_s *e) {
  (void)e;
  fprintf(stderr, "Unexpected on_detach during final IO destruction\n");
  CHECK(0); /* Protocol exchange only, never final IO destruction. */
}
static void env_close(void *p) {
  CHECK(p == closing);
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i)
    CHECK(!closing->protocols[i] && !closing->layers[i].pdata);
  CHECK(trace_at == 2);
  CHECK(frees == packet_frees_before_cleanup);
  CHECK(!fio_trylock(&closing->env.lock));
  fio_unlock(&closing->env.lock);
  trace[trace_at++] = 999;
}
static void objects(void) {
  CHECK(!fio___io2_dup(NULL) && !fio_io2_dup(NULL));
  CHECK(fio___io2_free(NULL) == -1);
  size_t before = wakes;
  fio_io2_free(NULL);
  CHECK(wakes == before);
  fail_alloc = 1;
  CHECK(!fio___io2_new());
  fail_alloc = 0;
  fio_io2_s *io = fio___io2_new();
  CHECK(io && !io->ref && !io->flags && !io->pending && !io->active);
  CHECK(!((uintptr_t)io % FIO_ALIGNOF(fio_io2_s)));
  SELF(io->node);
  SELF(io->runnable);
  CHECK(!io->udata && !io->env.map.ary);
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i) {
    CHECK(!io->protocols[i] && !io->layers[i].pdata && !io->layers[i].in);
    SELF(io->layers[i].out);
  }
  CHECK(fio_io2_dup(io) == io && io->ref == 1);
  fio_io2_free(io);
  CHECK(wakes == before + 1 && io->ref == 1);
  CHECK(!fio_queue_perform(&FIO___IO2.queue));
  CHECK(io->ref == 0 && live == 1);
  fio_io2_free(io);
  CHECK(live == 1);
  CHECK(!fio_queue_perform(&FIO___IO2.queue));
  CHECK(!live);

  /* Final cleanup calls only close top-down; env outlives callbacks and
   * backlogs outlive env cleanup. Unattached slots still release packets. */
  io = fio___io2_new();
  CHECK(io);
  closing = io;
  fio_io2_protocol_s protocols[2] = {
      {.on_close = on_close, .on_detach = on_detach},
      {.on_close = on_close, .on_detach = on_detach}};
  const size_t top = FIO_IO2_LAYERS_MAX - 1;
  io->protocols[0] = &protocols[0];
  io->protocols[top] = &protocols[1];
  io->layers[0].pdata = states;
  io->layers[top].pdata = states + top;
  io->flags = FIO___IO2_TERMINAL | FIO___IO2_READY_PENDING |
              FIO_IO2_STATE_CLOSING | FIO_IO2_STATE_READ_CLOSED;
  visible_state = FIO_IO2_STATE_CLOSING | FIO_IO2_STATE_READ_CLOSED;
  io->layers[0].in = external_packet();
  fio___io2_packet_s *a = external_packet(), *b = external_packet();
  FIO_LIST_PUSH(&io->layers[top].out, &a->node);
  FIO_LIST_PUSH(&io->layers[top].out, &b->node);
  CHECK(fio___io2_packet_dup(a) == a);
  /* Layer 1 is deliberately unattached when the configured stack allows it. */
  size_t slot = FIO_IO2_LAYERS_MAX > 2 ? 1 : 0;
  fio___io2_packet_s *c = external_packet();
  FIO_LIST_PUSH(&io->layers[slot].out, &c->node);
  fio_io2_env_set(io, .udata = io, .on_close = env_close);
  fio_list_node_s activity = FIO_LIST_INIT(activity);
  fio_list_node_s runnable = FIO_LIST_INIT(runnable);
  FIO_LIST_PUSH(&activity, &io->node);
  FIO_LIST_PUSH(&runnable, &io->runnable);
  packet_frees_before_cleanup = frees;
  CHECK(!fio___io2_free(io));
  SELF(activity);
  SELF(runnable);
  CHECK(trace_at == 3 && trace[0] == top && trace[1] == 0 && trace[2] == 999);
  CHECK(live == 1 && !a->node.next && !a->node.prev && !a->ref);
  CHECK(!fio___io2_packet_free(a) && !live && releases == 6);
  /* Missing on_close does not turn final destruction into a detach event. */
  io = fio___io2_new();
  CHECK(io);
  protocols[0] = (fio_io2_protocol_s){.on_detach = on_detach};
  io->protocols[0] = &protocols[0];
  io->layers[0].pdata = states;
  CHECK(!fio___io2_free(io) && trace_at == 3 && !live);
  /* NULL callbacks are valid; all-input/no-output and empty objects free. */
  io = fio___io2_new();
  CHECK(io);
  protocols[0] = (fio_io2_protocol_s){0};
  io->protocols[0] = &protocols[0];
  io->layers[0].in = fio___io2_packet_new(3);
  CHECK(io->layers[0].in && !fio___io2_free(io) && !live);
}

static void *retain_worker(void *p) {
  fio_io2_s *io = p;
  for (size_t i = 0; i < 256; ++i) {
    CHECK(fio_io2_dup(io) == io);
    fio_io2_free(io);
  }
  fio_io2_free(io);
  return NULL;
}
static void concurrent_refs(void) {
  fio_thread_t threads[4];
  fio_io2_s *io = fio___io2_new();
  CHECK(io);
  for (size_t i = 0; i < 4; ++i)
    CHECK(!fio_thread_create(threads + i, retain_worker, fio_io2_dup(io)));
  for (size_t i = 0; i < 4; ++i)
    CHECK(!fio_thread_join(threads + i));
  CHECK(io->ref == 4 * 257);
  fio_queue_perform_all(&FIO___IO2.queue);
  CHECK(!io->ref && live == 1);
  CHECK(!fio___io2_free(io) && !live);
}
int main(void) {
  packets();
  objects();
  concurrent_refs();
  fio_queue_destroy(&FIO___IO2.queue);
  CHECK(!live);
  fprintf(stderr,
          "IO2 lifetime helpers PASS (defer/wakeup stub; no reactor)\n");
  return 0;
}
