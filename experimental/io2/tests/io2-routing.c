/* Real IO2 adjacent routing. Only the unfinished reactor close/defer boundaries
 * are stubbed here; packets, attachment, event activation and routing come from
 * the actual draft headers. No native backend or file materializer is modeled. */
#define FIO_SOCK
#define FIO_FILES
#define FIO_QUEUE
#define FIO_URL
#define FIO_STR
#define FIO_IMAP_CORE
#include "fio-stl/include.h"
#undef SFUNC
#define SFUNC FIO_SFUNC
#define FIO_IO2_DRAFT_021
#define FIO_IO2_DRAFT_EXAMPLES
#include "experimental/io2/fio-stl/020 io api.h"
#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);                  \
      FIO_ASSERT(0, "routing check failed");                                    \
    }                                                                          \
  } while (0)
/* include.h clears private allocator aliases; restore the real allocator. */
#define FIO_MEM_REALLOC_ FIO_MEM_REALLOC
#define FIO_MEM_FREE_ FIO_MEM_FREE
#ifndef IO2_TEST_STATE_HEADER
#define IO2_TEST_STATE_HEADER "experimental/io2/fio-stl/021 io state.h"
#endif
#include IO2_TEST_STATE_HEADER
FIO_ASSERT_STATIC(sizeof(((fio_io2_s *)0)->layers[0]) == sizeof(void *) * 4,
                  "IO2 layers keep their four-pointer layout");

#if FIO_IO2_LAYERS_MAX < 4
#error "io2-routing requires at least four layers"
#endif
static size_t aborts, releases;
static volatile size_t deferred;
/* Close probe: latch the attachment exception, otherwise stop dispatch without
 * destroying a callback's borrowed storage. The fixture owns final cleanup. */
SFUNC void fio_io2_close_now(fio_io2_s *io) {
  if (io->flags & FIO___IO2_ATTACHING) {
    io->flags |= FIO___IO2_ABORT_PENDING;
    return;
  }
  if (!(io->flags & FIO___IO2_TERMINAL)) {
    ++aborts;
    io->flags |= FIO___IO2_ABORTED | FIO___IO2_TERMINAL | FIO_IO2_STATE_CLOSING |
                 FIO_IO2_STATE_READ_CLOSED | FIO_IO2_STATE_WRITE_CLOSED;
  }
}
SFUNC void fio_io2_defer(void (*fn)(void *, void *), void *a, void *b) {
  fio_atomic_add(&deferred, 1);
  CHECK(!fio_queue_push(&FIO___IO2.queue, fn, a, b));
}

/* Real worker transport for the unfinished runtime's private submission hook.
 * Library code still performs all file validation/materialization and replies. */
static fio_queue_s file_queue = FIO_QUEUE_STATIC_INIT(file_queue);
SFUNC int fio___io2_file_submit(void (*task)(void *, void *), void *arg) {
  return fio_queue_push(&file_queue, task, arg, NULL);
}

static fio_io2_protocol_s protocols[4];
static int initial[4], changed[4], hint;
static size_t calls[4], depth[4], maximum_depth[4], attaches, closes;
static char observed[256];
static size_t observed_len;
static int phase, stalled;
static char *source_base;
static intptr_t source_fd, child_fd;
static fio_io2_write_args_s submission;

static size_t layer(fio_io2_event_s *e) {
  CHECK(e->protocol >= protocols && e->protocol < protocols + 4);
  return (size_t)(e->protocol - protocols);
}
static void consume(fio_io2_event_s *e, size_t n) {
  CHECK(n <= e->payload.len);
  e->payload.offset += n;
  e->payload.len -= n;
}
static void append(fio_io2_event_s *e) {
  CHECK(e->payload.buf && e->payload.fd == -1);
  CHECK(!e->payload.dealloc && !e->payload.copy);
  CHECK(observed_len + e->payload.len <= sizeof(observed));
  FIO_MEMCPY(observed + observed_len,
             e->payload.buf + (size_t)e->payload.offset,
             (size_t)e->payload.len);
  observed_len += (size_t)e->payload.len;
}
static void released(void *p) {
  CHECK(p == source_base);
  ++releases;
  FIO_MEM_FREE(p, 32);
}
static char *owned(const char *text) {
  source_base = FIO_MEM_REALLOC(NULL, 0, 32, 0);
  CHECK(source_base);
  FIO_MEMCPY(source_base, text, strlen(text));
  return source_base;
}
static fio_io2_write_args_s memory(char *s, size_t n) {
  return (fio_io2_write_args_s){.buf = s, .fd = -1, .len = n};
}
static void close_cb(fio_io2_event_s *e) {
  CHECK(!e->deliver && !e->write);
  CHECK(e->payload.fd == -1 && !e->payload.len);
  ++closes;
}
static void attach_cb(fio_io2_event_s *e) {
  CHECK(layer(e) == attaches++);
  CHECK(e->pdata == initial + layer(e));
  CHECK(e->deliver == fio___io2_event_deliver);
  CHECK(e->write == fio___io2_event_write);
}
static fio_io2_s *fixture(void) {
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  FIO_MEMSET(protocols, 0, sizeof(protocols));
  FIO_MEMSET(calls, 0, sizeof(calls));
  FIO_MEMSET(depth, 0, sizeof(depth));
  FIO_MEMSET(maximum_depth, 0, sizeof(maximum_depth));
  attaches = closes = observed_len = aborts = deferred = releases = 0;
  phase = stalled = 0;
  source_fd = child_fd = -1;
  for (size_t i = 0; i < 4; ++i)
    protocols[i] = (fio_io2_protocol_s){.on_attach = attach_cb,
                                      .on_close = close_cb};
  fio_io2_attach_args_s a = {.udata = &hint};
  for (size_t i = 0; i < 4; ++i) {
    a.protocols[i].protocol = protocols + i;
    a.protocols[i].pdata = initial + i;
  }
  fio_io2_s *io = (fio_io2_attach_unsafe)(a);
  CHECK(io && attaches == 4 && !io->ref);
  return io;
}
static void finish(fio_io2_s *io) {
  fio_queue_perform_all(&FIO___IO2.queue);
  if (io->ref)
    fprintf(stderr, "finish retained ref=%zu pending=%zu phase=%d\n",
            (size_t)io->ref, io->pending, phase);
  CHECK(!fio___io2_free(io));
  CHECK(closes == 4);
  CHECK(FIO_LIST_IS_EMPTY(&FIO___IO2.protocols));
  fio_queue_perform_all(&FIO___IO2.queue);
}
static void sink(fio_io2_event_s *e) {
  size_t i = layer(e);
  ++calls[i];
  CHECK(e->udata == &hint);
  CHECK(e->pdata == (calls[i] == 1 ? initial + i : changed + i));
  e->pdata = changed + i;
  e->udata = NULL; /* snapshot mutation is not saved */
  if (stalled)
    return;
  append(e);
  consume(e, (size_t)e->payload.len);
}
static void adjacent(fio_io2_event_s *e) {
  CHECK(layer(e) == 1);
  CHECK(!calls[0] && !calls[2]);
  CHECK(!e->write(e, memory("down", 4)));
  CHECK(calls[0] == 1 && observed_len == 4);
  CHECK(!e->deliver(e, memory("up", 2)));
  CHECK(calls[2] == 1 && observed_len == 6);
  CHECK(e->io->layers[0].pdata == changed);
  CHECK(e->io->layers[2].pdata == changed + 2);
  CHECK(e->io->udata == &hint);
  /* Child callbacks and pdata save completed before each wrapper returned. */
}
static void emit_write(fio_io2_event_s *e) {
  CHECK(!e->write(e, submission));
}
static void emit_deliver(fio_io2_event_s *e) {
  CHECK(!e->deliver(e, submission));
}
static void strip_record(fio_io2_event_s *e) {
  CHECK(layer(e) == 1 && e->payload.len == (phase ? 20 : 16));
  CHECK(!releases);
  /* Exact API example: save the interior plaintext, consume the complete
   * record, then forward it. With trailing input this must copy. */
  fio_io2_example_data(e);
  CHECK(calls[2] == 1 && observed_len == 8);
  if (phase) {
    CHECK(!releases && e->payload.len == 4);
    CHECK(!memcmp(e->payload.buf + e->payload.offset, "tail", 4));
    consume(e, 4);
  }
  /* With no tail, do not inspect source memory after forwarding. */
}
static void strip_sink(fio_io2_event_s *e) {
  CHECK(e->payload.len == 8);
  CHECK(!memcmp(e->payload.buf + e->payload.offset, "contents", 8));
  if (phase)
    CHECK(e->payload.buf != source_base); /* unread parent forces copy */
  sink(e);
}
static void partial_forward(fio_io2_event_s *e) {
  fio_io2_write_args_s prefix = e->payload;
  prefix.len = 3;
  consume(e, 3);
  CHECK(!e->write(e, prefix));
  CHECK(calls[0] == 1 && !releases);
  CHECK(e->payload.len == 3);
  CHECK(!memcmp(e->payload.buf + e->payload.offset, "def", 3));
  consume(e, 3);
}
static void partial_sink(fio_io2_event_s *e) {
  CHECK(e->payload.buf != source_base);
  sink(e);
}
static void advance_forward(fio_io2_event_s *e) {
  /* Alternate legal consumption: buf advances instead of offset. */
  fio_io2_example_memory(e);
  CHECK(calls[0] == 1);
  /* Never touch the former source after the successful transfer. */
}
static void cross_direction(fio_io2_event_s *e) {
  fio_io2_write_args_s a = e->payload;
  consume(e, (size_t)e->payload.len);
  CHECK(!e->write(e, a)); /* input source, output route: always copy */
  CHECK(!releases);
  CHECK(!memcmp(a.buf + a.offset, "cross", 5));
}
static void close_child(fio_io2_event_s *e) {
  ++calls[layer(e)];
  fio_io2_close_now(e->io);
  consume(e, (size_t)e->payload.len);
}
static void accepted_then_abort(fio_io2_event_s *e) {
  CHECK(!e->write(e, memory("ok", 2)));
  CHECK(calls[0] == 1 && aborts == 1);
  CHECK(e->write(e, (fio_io2_write_args_s){.buf = owned("bad"),
                                         .len = 3,
                                         .dealloc = released}) == -1);
  CHECK(releases == 1);
  e->pdata = changed + layer(e); /* still saved when abort unwinds */
}
static void activate(fio_io2_s *io, size_t i, int writing,
                     void (*fn)(fio_io2_event_s *)) {
  fio___io2_callback(io, i, NULL, writing, fn);
}
static void route_owned(fio_io2_s *io, size_t i, int writing,
                        const char *text) {
  fio___io2_packet_s *p = fio___io2_prepare(
      (fio_io2_write_args_s){.buf = owned(text), .fd = -1,
                            .len = strlen(text), .dealloc = released});
  CHECK(p && !fio___io2_route(io, i, p, writing));
}
static void synchronous_and_null(void) {
  fio_io2_s *io = fixture();
  protocols[0].on_write = sink;
  protocols[2].on_data = sink;
  activate(io, 1, 0, adjacent);
  CHECK(!memcmp(observed, "downup", 6));
  finish(io);
  io = fixture();
  protocols[0].on_write = sink;
  protocols[3].on_data = sink;
  submission = memory("below", 5);
  activate(io, 3, 1, emit_write); /* NULL layers 2 and 1 forward downward */
  submission = memory("above", 5);
  activate(io, 0, 0, emit_deliver); /* NULL layers 1 and 2 forward upward */
  CHECK(calls[0] == 1 && calls[3] == 1 && observed_len == 10);
  CHECK(!memcmp(observed, "belowabove", 10));
  CHECK(!io->pending);
  finish(io);
}
static void copied_forward(fio_io2_event_s *e) {
  fio_io2_write_args_s a = e->payload;
  consume(e, (size_t)a.len);
  a.copy = 1;
  CHECK(!e->write(e, a));
  CHECK(calls[0] == 1 && !releases);
  /* The source contract ends access here even though forwarding copied it. */
}
static void source_ownership(void) {
  for (int tail = 0; tail != 2; ++tail) {
    fio_io2_s *io = fixture();
    phase = tail;
    protocols[1].on_data = strip_record;
    protocols[2].on_data = strip_sink;
    route_owned(io, 1, 0, tail ? "headcontentstag!tail" : "headcontentstag!");
    CHECK(observed_len == 8 && releases == 1 && !aborts);
    finish(io);
  }
  fio_io2_s *io = fixture();
  protocols[1].on_write = partial_forward;
  protocols[0].on_write = partial_sink;
  route_owned(io, 1, 1, "abcdef");
  CHECK(releases == 1 && observed_len == 3 && !memcmp(observed, "abc", 3));
  CHECK(!io->pending && !aborts);
  finish(io);
  io = fixture();
  protocols[1].on_write = advance_forward;
  protocols[0].on_write = sink;
  route_owned(io, 1, 1, "advance");
  CHECK(releases == 1 && observed_len == 7 && !io->pending && !aborts);
  finish(io);
  io = fixture();
  protocols[1].on_data = cross_direction;
  protocols[0].on_write = partial_sink;
  route_owned(io, 1, 0, "cross");
  CHECK(releases == 1 && observed_len == 5 && !aborts);
  finish(io);
}
static void copied_ownership(void) {
  fio_io2_s *io = fixture();
  protocols[1].on_write = copied_forward;
  protocols[0].on_write = partial_sink;
  route_owned(io, 1, 1, "copied");
  CHECK(releases == 1 && observed_len == 6 && !io->pending && !aborts);
  finish(io);
}
static void fifo(void) {
  for (int writing = 0; writing != 2; ++writing) {
    fio_io2_s *io = fixture();
    size_t target = writing ? 0 : 2;
    if (writing)
      protocols[target].on_write = sink;
    else
      protocols[target].on_data = sink;
    stalled = 1;
    submission = memory("old", 3);
    activate(io, 1, writing, writing ? emit_write : emit_deliver);
    submission = memory("new", 3);
    activate(io, 1, writing, writing ? emit_write : emit_deliver);
    CHECK(!observed_len && calls[target] == 2);
    stalled = 0;
    fio___io2_drain(io);
    CHECK(observed_len == 6 && !memcmp(observed, "oldnew", 6));
    CHECK(!io->pending && !aborts);
    finish(io);
  }
}
static void external_ownership(void) {
  fio_io2_s *io = fixture();
  protocols[0].on_write = sink;
  stalled = 1;
  char temporary[] = "copy";
  submission = memory(temporary, 4);
  activate(io, 1, 1, emit_write);
  FIO_MEMSET(temporary, 'x', 4);
  stalled = 0;
  fio___io2_drain(io);
  CHECK(observed_len == 4 && !memcmp(observed, "copy", 4));
  finish(io);
  io = fixture();
  protocols[0].on_write = sink;
  stalled = 1;
  submission = (fio_io2_write_args_s){.buf = owned("owned"), .len = 5,
                                     .dealloc = released};
  activate(io, 1, 1, emit_write);
  CHECK(!releases && io->pending == 5);
  finish(io); /* cleanup owns the unconsumed packet */
  CHECK(releases == 1);
}
static void busy_sink(fio_io2_event_s *e) {
  size_t i = layer(e);
  ++depth[i];
  if (depth[i] > maximum_depth[i]) maximum_depth[i] = depth[i];
  append(e);
  consume(e, (size_t)e->payload.len);
  if (!phase++) {
    submission = memory("new", 3);
    activate(e->io, 1, 0, emit_deliver);
    CHECK(observed_len == 3); /* nested arrival cannot re-enter this layer */
  }
  --depth[i];
}
static void busy_fifo(void) {
  fio_io2_s *io = fixture();
  protocols[2].on_data = busy_sink;
  submission = memory("old", 3);
  activate(io, 1, 0, emit_deliver);
  fio___io2_drain(io);
  CHECK(maximum_depth[2] == 1 && observed_len == 6);
  CHECK(!memcmp(observed, "oldnew", 6));
  finish(io);
}
static void bounce_from_transport(fio_io2_event_s *e) {
  ++calls[0];
  consume(e, (size_t)e->payload.len);
  CHECK(!e->deliver(e, memory("reply", 5)));
  CHECK(!calls[1]); /* busy output layer cannot be re-entered for input */
}
static void bounce_write(fio_io2_event_s *e) {
  fio_io2_write_args_s a = e->payload;
  consume(e, (size_t)a.len);
  CHECK(!e->write(e, a));
  CHECK(calls[0] == 1 && !calls[1]);
}
static void no_unrelated_retry(void) {
  fio_io2_s *io = fixture();
  protocols[2].on_data = sink;
  protocols[0].on_write = sink;
  stalled = 1;
  submission = memory("waiting", 7);
  activate(io, 1, 0, emit_deliver);
  CHECK(calls[2] == 1);
  stalled = 0;
  submission = memory("independent", 11);
  activate(io, 1, 1, emit_write);
  CHECK(calls[0] == 1 && calls[2] == 1);
  CHECK(observed_len == 11 && !memcmp(observed, "independent", 11));
  finish(io);
}
static void unwind_input(void) {
  fio_io2_s *io = fixture();
  protocols[0].on_write = bounce_from_transport;
  protocols[1].on_write = bounce_write;
  protocols[1].on_data = sink;
  route_owned(io, 1, 1, "request");
  CHECK(calls[1] == 1); /* no explicit drain: run queued input on unwind */
  CHECK(observed_len == 5 && !memcmp(observed, "reply", 5));
  CHECK(!aborts);
  finish(io);
}
static void capacity_retry(void) {
  fio_io2_s *io = fixture();
  fio_io2_settings_s old = fio_io2_settings(0);
  CHECK(fio_io2_settings(.read_size = 1, .input_max = 3).input_max == 3);
  protocols[1].on_data = sink;
  stalled = 1;
  CHECK(!fio___io2_route(io, 1, fio___io2_prepare(memory("old", 3)), 0));
  CHECK(!fio___io2_route(io, 0, fio___io2_prepare(memory("new", 3)), 0));
  CHECK(io->layers[0].in && calls[1] == 1);
  stalled = 0;
  (void)fio___io2_layer_drain(io, 1, 0);
  CHECK(!io->layers[0].in && !io->layers[1].in);
  CHECK(observed_len == 6 && !memcmp(observed, "oldnew", 6));
  (void)(fio_io2_settings)(old);
  finish(io);
}
static void child_abort(void) {
  fio_io2_s *io = fixture();
  protocols[0].on_write = close_child;
  activate(io, 1, 1, accepted_then_abort);
  CHECK(io->layers[1].pdata == changed + 1);
  finish(io);
}
static void upward_attach_sink(fio_io2_event_s *e) {
  CHECK(attaches > layer(e)); /* destination on_attach has returned */
  sink(e);
}
static void upward_attachment(fio_io2_event_s *e) {
  attach_cb(e);
  if (!layer(e)) {
    CHECK(!e->deliver(e, memory("init", 4)));
    CHECK(!calls[1]); /* next layer is not initialized yet */
  }
}
static void attachment_input(void) {
  fio_io2_s *old = fixture();
  finish(old);
  attaches = closes = observed_len = 0;
  protocols[0].on_attach = upward_attachment;
  protocols[1].on_data = upward_attach_sink;
  fio_io2_attach_args_s a = {.udata = &hint};
  for (size_t i = 0; i < 4; ++i) {
    a.protocols[i].protocol = protocols + i;
    a.protocols[i].pdata = initial + i;
  }
  fio_io2_s *io = (fio_io2_attach_unsafe)(a);
  CHECK(io && attaches == 4);
  fio___io2_drain(io);
  CHECK(calls[1] == 1 && observed_len == 4 && !memcmp(observed, "init", 4));
  finish(io);
}
static void attachment_output(fio_io2_event_s *e) {
  attach_cb(e);
  if (layer(e) != 3)
    return;
  CHECK(!e->write(e, memory("hello", 5)));
  CHECK(calls[0] == 1 && observed_len == 5);
}
static void attachment_abort_output(fio_io2_event_s *e) {
  attach_cb(e);
  if (!layer(e)) {
    fio_io2_close_now(e->io);
  } else if (layer(e) == 3) {
    CHECK(!e->write(e, (fio_io2_write_args_s){.buf = owned("discard"),
                                            .len = 7, .dealloc = released}));
    CHECK(!calls[0]); /* abort pending accepts ownership, never dispatches */
  }
}
static void attachment(void) {
  for (int aborting = 0; aborting != 2; ++aborting) {
    /* fixture initializes bookkeeping; dispose it before installing attach
     * probes, then reset only counters that belong to this fresh attachment. */
    fio_io2_s *old = fixture();
    finish(old);
    attaches = closes = observed_len = aborts = releases = 0;
    protocols[0].on_write = sink;
    protocols[3].on_attach = aborting ? attachment_abort_output : attachment_output;
    if (aborting)
      protocols[0].on_attach = attachment_abort_output;
    fio_io2_attach_args_s a = {.udata = &hint};
    for (size_t i = 0; i < 4; ++i) {
      a.protocols[i].protocol = protocols + i;
      a.protocols[i].pdata = initial + i;
    }
    fio_io2_s *io = (fio_io2_attach_unsafe)(a);
    CHECK(io && attaches == 4);
    if (aborting) {
      CHECK(aborts == 1 && !observed_len);
      /* Abort integration stub did not drop the open reference. */
      fio_queue_perform_all(&FIO___IO2.queue);
      CHECK(!fio___io2_free(io));
      CHECK(releases == 1 && closes == 4);
    } else {
      CHECK(!memcmp(observed, "hello", 5));
      finish(io);
    }
  }
}
static void wait_files(fio_io2_s *io) {
  for (size_t n = 0; n < 10000; ++n) {
    fio_queue_perform_all(&FIO___IO2.queue);
    if ((!io->pending || aborts) && !io->ref)
      return;
    FIO_THREAD_WAIT(1000000);
  }
  CHECK(0); /* timed out waiting for actual library file worker */
}
static void file_sink(fio_io2_event_s *e) {
  CHECK(!e->payload.buf && e->payload.fd >= 0);
  CHECK(e->payload.offset == 2 && e->payload.len == 5);
  CHECK(!e->payload.dealloc && !e->payload.copy);
  child_fd = e->payload.fd;
  ++calls[layer(e)];
  consume(e, (size_t)e->payload.len);
}
static void bounded_files(void) {
  fio_io2_s *io = fixture();
  size_t read_size = FIO___IO2.settings.read_size;
  FIO___IO2.settings.read_size = 2;
  protocols[0].on_write = sink;
  source_fd = fio_filename_tmp();
  CHECK(source_fd >= 0 && fio_fd_write((int)source_fd, "xxbytesyy", 9) == 9);
  submission = (fio_io2_write_args_s){.fd = source_fd, .offset = 2, .len = 5};
  activate(io, 1, 1, emit_write);
  submission = memory("after", 5);
  activate(io, 1, 1, emit_write);
  wait_files(io);
  CHECK(!aborts && calls[0] == 4 && !io->pending);
  CHECK(observed_len == 10 && !memcmp(observed, "bytesafter", 10));
  FIO___IO2.settings.read_size = read_size;
  finish(io);
  io = fixture();
  protocols[0].on_write = sink;
  source_fd = fio_filename_tmp();
  CHECK(source_fd >= 0);
  submission = (fio_io2_write_args_s){.fd = source_fd, .len = 0};
  activate(io, 1, 1, emit_write);
  for (size_t n = 0; n < 10000 && io->ref; ++n) {
    fio_queue_perform_all(&FIO___IO2.queue);
    FIO_THREAD_WAIT(1000000);
  }
  CHECK(!aborts && !calls[0] && !io->pending);
  char c;
  CHECK(fio_fd_read((int)source_fd, &c, 1, 0) != 1);
  finish(io);
}
static void files(void) {
  for (int accepts = 0; accepts != 2; ++accepts) {
    for (int copy = 0; copy != 2; ++copy) {
      fio_io2_s *io = fixture();
      source_fd = fio_filename_tmp();
      CHECK(source_fd >= 0);
      CHECK(fio_fd_write((int)source_fd, "xxbytesyy", 9) == 9);
      CHECK(lseek((int)source_fd, 1, SEEK_SET) == 1);
      protocols[0].on_write = accepts ? file_sink : sink;
      protocols[0].accepts_files = (uint8_t)accepts;
      submission = (fio_io2_write_args_s){.fd = source_fd, .offset = 2,
                                         .len = 5, .copy = (uint8_t)copy};
      activate(io, 3, 1, emit_write); /* NULL file forwarding at 2 and 1 */
      wait_files(io);
      CHECK(!aborts && calls[0] == 1 && !io->pending);
      if (accepts)
        CHECK(copy ? child_fd != source_fd : child_fd == source_fd);
      else
        CHECK(observed_len == 5 && !memcmp(observed, "bytes", 5));
      if (copy)
        CHECK(lseek((int)source_fd, 0, SEEK_CUR) == 1);
      char c;
      CHECK((fio_fd_read((int)source_fd, &c, 1, 0) == 1) == !!copy);
      if (copy)
        CHECK(!close((int)source_fd));
      finish(io);
    }
  }
  /* Exact-length file validation must abort, not silently truncate. */
  fio_io2_s *io = fixture();
  source_fd = fio_filename_tmp();
  CHECK(source_fd >= 0 && fio_fd_write((int)source_fd, "tiny", 4) == 4);
  protocols[0].on_write = sink;
  submission = (fio_io2_write_args_s){.fd = source_fd, .len = 20};
  activate(io, 1, 1, emit_write);
  wait_files(io);
  CHECK(aborts == 1 && !calls[0]);
  finish(io);
  bounded_files();
  fio_queue_workers_stop(&file_queue);
  fio_queue_workers_join(&file_queue);
  fio_queue_destroy(&file_queue);
}
int main(void) {
  synchronous_and_null();
  source_ownership();
  copied_ownership();
  fifo();
  external_ownership();
  busy_fifo();
  no_unrelated_retry();
  unwind_input();
  capacity_retry();
  child_abort();
  attachment();
  attachment_input();
  CHECK(!fio_queue_workers_add(&file_queue, 1));
  files();
  fprintf(stderr, "IO2 real routing PASS (close/defer runtime boundaries stubbed)\n");
  return 0;
}
