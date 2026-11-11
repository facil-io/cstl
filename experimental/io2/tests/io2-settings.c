/* Actual opt-in IO2 settings updater; no transport or dispatcher is exercised. */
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

/* Restore allocator aliases cleaned by include.h for this opt-in draft. */
#define FIO_MEM_REALLOC_ FIO_MEM_REALLOC
#define FIO_MEM_FREE_ FIO_MEM_FREE
#define FIO_MEM_REALLOC_ALIGNED_ FIO_MEM_REALLOC_ALIGNED
#define FIO_MEM_FREE_ALIGNED_ FIO_MEM_FREE_ALIGNED
#include "experimental/io2/fio-stl/021 io state.h"
#include "io2-link-stubs.h"

#define CHECK(c) FIO_ASSERT((c), "%s:%d: %s", __FILE__, __LINE__, #c)

/* Settings updates must not dispatch callbacks or queue work. */
SFUNC void fio_io2_defer(void (*fn)(void *, void *), void *a, void *b) {
  (void)fn;
  (void)a;
  (void)b;
  CHECK(0);
}
static void unexpected_callback(fio_io2_event_s *event) {
  (void)event;
  CHECK(0);
}
static fio_io2_protocol_s protocols[6] = {
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
    {.on_attach = unexpected_callback, .on_close = unexpected_callback},
};

static void settings_same(fio_io2_settings_s a, fio_io2_settings_s b) {
#define FIELD(f) CHECK(a.f == b.f)
  FIELD(sockets);
  FIELD(files);
  FIELD(tls);
  FIELD(read_size);
  FIELD(input_max);
  FIELD(output_max);
  FIELD(packets_max);
  FIELD(ready_limit);
  FIELD(shutdown_timeout);
  FIELD(timeout_max);
  FIELD(restart_signal);
#undef FIELD
}
static void settings_reject(fio_io2_settings_s args) {
  fio_io2_settings_s before = fio_io2_settings(0);
  settings_same((fio_io2_settings)(args), (fio_io2_settings_s){0});
  settings_same(before, fio_io2_settings(0));
}

int main(void) {
  fio_io2_settings_s initial = fio_io2_settings(0);
  CHECK(!initial.sockets && !initial.files && !initial.tls);
  CHECK(initial.read_size == FIO_IO2_READ_SIZE);
  CHECK(initial.input_max == FIO_IO2_INPUT_MAX);
  CHECK(initial.output_max == FIO_IO2_OUTPUT_MAX);
  CHECK(initial.packets_max == FIO_IO2_PACKETS_MAX);
  CHECK(initial.ready_limit == FIO_IO2_READY_LIMIT);
  CHECK(initial.timeout_max == FIO_IO2_TIMEOUT_MAX);
  CHECK(initial.shutdown_timeout == FIO_IO2_SHUTDOWN_TIMEOUT);
  settings_same(initial, fio_io2_settings(.read_size = 0, .packets_max = 0));

  fio_io2_settings_s expected = initial;
  expected.sockets = protocols;
  settings_same(expected, fio_io2_settings(.sockets = protocols));
  expected.files = protocols + 1;
  settings_same(expected, fio_io2_settings(.files = protocols + 1));
  expected.tls = protocols + 2;
  settings_same(expected, fio_io2_settings(.tls = protocols + 2));
  settings_same(expected, fio_io2_settings(.sockets = NULL,
                                         .files = NULL,
                                         .tls = NULL));
  settings_same(expected, fio_io2_settings(.tls = protocols + 2));

  /* Defaults change without rewriting existing attachments. */
  fio_io2_s existing = {0};
  existing.protocols[0] = protocols;
  existing.pending = 17;
  expected.sockets = protocols + 3;
  expected.files = protocols + 4;
  expected.tls = protocols + 5;
  settings_same(expected, fio_io2_settings(.sockets = protocols + 3,
                                         .files = protocols + 4,
                                         .tls = protocols + 5));
  CHECK(existing.protocols[0] == protocols && existing.pending == 17);

  /* Validate before publishing either pointers or scalar settings. */
  settings_reject((fio_io2_settings_s){.sockets = protocols,
                                     .files = protocols + 1,
                                     .tls = protocols + 2,
                                     .read_size = initial.input_max + 1});
  settings_reject((fio_io2_settings_s){.input_max = initial.read_size - 1});
  settings_reject((fio_io2_settings_s){.ready_limit = initial.output_max,
                                     .tls = protocols});
  settings_reject((fio_io2_settings_s){.ready_limit = SIZE_MAX});
  settings_reject((fio_io2_settings_s){.restart_signal = -1,
                                     .files = protocols});

  fio_io2_settings_s small = expected;
  small.read_size = 1;
  small.input_max = 1;
  small.output_max = 2;
  small.ready_limit = 1;
  small.packets_max = 1;
  small.timeout_max = 1;
  small.shutdown_timeout = 1;
  small.restart_signal = 1;
  settings_same(small, (fio_io2_settings)(small));
  settings_same(small, fio_io2_settings(.restart_signal = 0, .timeout_max = 0));

  fio_io2_settings_s large = small;
  large.read_size = large.input_max = large.output_max = SIZE_MAX;
  large.packets_max = SIZE_MAX;
  settings_same(large, fio_io2_settings(.read_size = SIZE_MAX,
                                      .input_max = SIZE_MAX,
                                      .output_max = SIZE_MAX,
                                      .packets_max = SIZE_MAX));
  CHECK(existing.protocols[0] == protocols && existing.pending == 17);
  puts("io2 settings pointer/scalar merge and atomic rejection: PASS");
  return 0;
}
