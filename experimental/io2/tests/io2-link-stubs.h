/* Link-only close boundary for helper tests of the unfinished IO2 draft.
 * These tests must never abort. The queue/wakeup stub remains owned by each
 * test; routing uses the actual state-header implementation. */
#ifndef H___IO2_TEST_LINK_STUBS___H
#define H___IO2_TEST_LINK_STUBS___H
FIO_SFUNC int fio___io2_file_submit(void (*task)(void *, void *), void *arg) {
  (void)task;
  (void)arg;
  FIO_ASSERT(0, "unexpected IO2 file work in helper test");
  return -1;
}
SFUNC void fio_io2_close_now(fio_io2_s *io) {
  (void)io;
  FIO_ASSERT(0, "unexpected IO2 abort in helper test");
}
#endif /* H___IO2_TEST_LINK_STUBS___H */
