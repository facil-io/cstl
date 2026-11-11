/* Compile the opt-in attachment contract and examples, not a reactor. No
 * fio_io2_attach implementation is linked or simulated by this test. */
#define FIO_SOCK
#define FIO_QUEUE
#define FIO_URL
#define FIO_STR
#define FIO_IMAP_CORE
#include "fio-stl/include.h"
#undef SFUNC
#define SFUNC extern
#define FIO_IO2_DRAFT_021
#define FIO_IO2_DRAFT_EXAMPLES
#include "experimental/io2/fio-stl/020 io api.h"

#ifdef FIO_IO2_TURN_BUDGET
#error "obsolete IO2 dispatch turn budget"
#endif

#if defined(fio_io2_new) || defined(fio_io2_attach_fd)
#error "obsolete IO2 constructor macro"
#endif

/* The isolated make harness expects these legacy probes to fail compilation. */
#if defined(IO2_REMOVED_TYPE)
static IO2_REMOVED_TYPE removed_type;
#elif defined(IO2_REMOVED_FIELD)
static fio_io2_attach_args_s removed_field = {.IO2_REMOVED_FIELD = 0};
#elif defined(IO2_REMOVED_FUNCTION)
static void (*removed_function)(void) = (void (*)(void))IO2_REMOVED_FUNCTION;
#endif

FIO_ASSERT_STATIC(sizeof(((fio_io2_attach_args_s *)0)->protocols) /
                          sizeof(((fio_io2_attach_args_s *)0)->protocols[0]) ==
                      FIO_IO2_LAYERS_MAX,
                  "attachment stack includes protocol zero");
FIO_ASSERT_STATIC(sizeof(((fio_io2_attach_args_s *)0)->protocols[0].protocol) ==
                      sizeof(fio_io2_protocol_s *),
                  "each layer has a protocol pointer");
FIO_ASSERT_STATIC(sizeof(((fio_io2_attach_args_s *)0)->protocols[0].pdata) ==
                      sizeof(void *),
                  "each layer has initial private data");

FIO_ASSERT_STATIC(sizeof(((fio_io2_event_s *)0)->udata) == sizeof(void *),
                  "application data is available without an IO");

/* Happy path: no transport kind or native handle is imposed by the core. */
FIO_SFUNC int attach_pair(fio_io2_protocol_s *protocols, void *states) {
  int (*attach)(fio_io2_attach_args_s) = (fio_io2_attach);
  fio_io2_s *(*unsafe)(fio_io2_attach_args_s) = (fio_io2_attach_unsafe);
  (void)unsafe;
  (void)attach;
  return fio_io2_attach(.protocols = {{.protocol = protocols, .pdata = NULL},
                                    {.protocol = protocols + 1, .pdata = states}},
                       .udata = states);
}

/* Failure-path call shape only: missing protocol zero returns -1 and queues
 * cleanup. Runtime behavior is exercised by io2-attach.c. */
FIO_SFUNC int attach_invalid(void) {
  return fio_io2_attach(.protocols = {{.protocol = NULL, .pdata = NULL}});
}

/* Composition: TLS can queue application selection without a core pending
 * application slot or a constructor flag. This is a syntax check only. */
FIO_SFUNC void application_selected(fio_io2_s *io) {
  static fio_io2_protocol_s application;
  (void)fio_io2_protocol_push(&application, io);
}

int main(void) {
  fio_io2_protocol_s protocols[2] = {{0}, {0}};
  int state = 0;
  fio_io2_attach_args_s args = {
      .protocols = {{.protocol = protocols, .pdata = NULL},
                    {.protocol = protocols + 1, .pdata = &state}},
      .udata = &state};
  if (args.protocols[0].protocol != protocols ||
      args.protocols[0].pdata != NULL ||
      args.protocols[1].protocol != protocols + 1 ||
      args.protocols[1].pdata != &state || args.udata != &state)
    return 1;
  /* Check the entire fixed array is usable, without requiring a sentinel. */
  fio_io2_protocol_s full[FIO_IO2_LAYERS_MAX] = {{0}};
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i)
    args.protocols[i].protocol = full + i;
  return args.protocols[FIO_IO2_LAYERS_MAX - 1].protocol !=
         full + FIO_IO2_LAYERS_MAX - 1;
}
