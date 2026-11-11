/* Core system-page allocator: native by default; also included by the static
 * variant. Only core/thread headers own platform dependencies. */
#define FIO_THREADS
#include "fio-stl/include.h"

#define TEST_PAGE ((size_t)1 << FIO_MEM_PAGE_SIZE_LOG)

static void test_bytes(const void *mem, size_t len, uint8_t value) {
  const uint8_t *p = (const uint8_t *)mem;
  for (size_t i = 0; i < len; ++i)
    FIO_ASSERT(p[i] == value, "byte %zu: %u != %u", i, p[i], value);
}

static void test_basic(void) {
  fio_mem_sys_free(NULL, 0);
  FIO_ASSERT(!fio_mem_sys_alloc(0, 0), "zero allocation");
  FIO_ASSERT(!fio_mem_sys_realloc(NULL, 0, 0, 0), "zero realloc");
  for (uint8_t log = 0; log <= 24; ++log) {
#ifdef FIO_MEM_SYS_FORCE_STATIC
    if (log + 2 > FIO_MEM_SYS_STATIC_SIZE_LOG)
      break; /* The macro limits alignment to one quarter of its capacity. */
#endif
    uint8_t *p = fio_mem_sys_realloc(NULL, 0, TEST_PAGE + 7, log);
    FIO_ASSERT(p && !((uintptr_t)p & (((uintptr_t)1 << log) - 1)) &&
                   !((uintptr_t)p & (TEST_PAGE - 1)),
               "alignment log %u",
               log);
    test_bytes(p, TEST_PAGE * 2, 0);
    FIO_MEMSET(p, 0xA5, TEST_PAGE * 2);
    fio_mem_sys_free(p, TEST_PAGE + 7);
  }
  FIO_ASSERT(!fio_mem_sys_alloc(SIZE_MAX, 0) && errno == ENOMEM,
             "size overflow");
  FIO_ASSERT(!fio_mem_sys_alloc(TEST_PAGE, 255) && errno == EINVAL,
             "alignment overflow");

  uint8_t *p = fio_mem_sys_alloc(TEST_PAGE * 3, 0);
  FIO_ASSERT(p, "three-page allocation");
  for (size_t i = 0; i < TEST_PAGE * 3; ++i)
    p[i] = (uint8_t)(1 + (i % 251));
#ifdef FIO_MEM_SYS_FORCE_STATIC
  void *blocker = fio_mem_sys_alloc(TEST_PAGE, 0);
  FIO_ASSERT(blocker == p + TEST_PAGE * 3, "adjacent blocker");
#endif
  uint8_t *q = fio_mem_sys_realloc(p, TEST_PAGE * 3, TEST_PAGE * 7, 0);
  FIO_ASSERT(q, "moving/growing realloc");
#ifdef FIO_MEM_SYS_FORCE_STATIC
  FIO_ASSERT(q != p, "blocked allocation must move");
  fio_mem_sys_free(blocker, TEST_PAGE);
#endif
  for (size_t i = 0; i < TEST_PAGE * 3; ++i)
    FIO_ASSERT(q[i] == (uint8_t)(1 + (i % 251)), "copy at %zu", i);
  test_bytes(q + TEST_PAGE * 3, TEST_PAGE * 4, 0);
  FIO_MEMSET(q, 0x37, TEST_PAGE * 7);
  p = fio_mem_sys_realloc(q, TEST_PAGE * 7, TEST_PAGE, 0);
  FIO_ASSERT(p == q, "shrink in place");
  test_bytes(p, TEST_PAGE, 0x37);
  q = fio_mem_sys_realloc(p, TEST_PAGE, TEST_PAGE * 7, 0);
  FIO_ASSERT(q, "regrow");
  test_bytes(q, TEST_PAGE, 0x37);
  test_bytes(q + TEST_PAGE, TEST_PAGE * 6, 0);
  FIO_ASSERT(!fio_mem_sys_realloc(q, TEST_PAGE * 7, SIZE_MAX, 0),
             "failed realloc");
  test_bytes(q, TEST_PAGE, 0x37);
  FIO_ASSERT(!fio_mem_sys_realloc(q, TEST_PAGE * 7, 0, 0), "free realloc");
}

#ifdef FIO_MEM_SYS_FORCE_STATIC
#define TEST_CAP   ((size_t)1 << FIO_MEM_SYS_STATIC_SIZE_LOG)
#define TEST_PAGES (TEST_CAP / TEST_PAGE)
static void test_static_runs(void) {
  static void *pages[TEST_PAGES];
  for (size_t i = 0; i < TEST_PAGES; ++i) {
    pages[i] = fio_mem_sys_alloc(TEST_PAGE, 0);
    FIO_ASSERT(pages[i], "pool page %zu", i);
    test_bytes(pages[i], TEST_PAGE, 0);
    FIO_MEMSET(pages[i], 0xFF, TEST_PAGE);
    if (i)
      FIO_ASSERT((uint8_t *)pages[i] == (uint8_t *)pages[0] + i * TEST_PAGE,
                 "first fit page %zu",
                 i);
  }
  FIO_ASSERT(!fio_mem_sys_alloc(1, 0) && errno == ENOMEM, "exhaustion");
  FIO_ASSERT(!fio_mem_sys_realloc(pages[0], TEST_PAGE, TEST_PAGE * 2, 0),
             "exhausted realloc must fail");
  test_bytes(pages[0], TEST_PAGE, 0xFF);
  /* A run crosses multiple bitmap words, starting inside a word. */
  for (size_t i = 61; i < 131; ++i)
    fio_mem_sys_free(pages[i], TEST_PAGE);
  void *run = fio_mem_sys_alloc(TEST_PAGE * 70, 0);
  FIO_ASSERT(run == pages[61], "cross-word run search");
  test_bytes(run, TEST_PAGE * 70, 0);
  fio_mem_sys_free(run, TEST_PAGE * 70);
  for (size_t i = 0; i < TEST_PAGES; ++i)
    if (i < 61 || i >= 131)
      fio_mem_sys_free(pages[i], TEST_PAGE);

  /* Fragmentation: free alternating pages, but no two-page run exists. */
  for (size_t i = 0; i < TEST_PAGES; ++i) {
    pages[i] = fio_mem_sys_alloc(TEST_PAGE, 0);
    FIO_ASSERT(pages[i], "fragmentation fill");
  }
  for (size_t i = 0; i < TEST_PAGES; i += 2)
    fio_mem_sys_free(pages[i], TEST_PAGE);
  FIO_ASSERT(!fio_mem_sys_alloc(TEST_PAGE * 2, 0), "fragmented run must fail");
  for (size_t i = 1; i < TEST_PAGES; i += 2)
    fio_mem_sys_free(pages[i], TEST_PAGE);

  FIO_ASSERT(!fio_mem_sys_alloc(TEST_CAP / 2 + 1, 0) && errno == ENOMEM,
             "macro half-pool request limit");
  FIO_ASSERT(!fio_mem_sys_alloc(TEST_PAGE, FIO_MEM_SYS_STATIC_SIZE_LOG - 1) &&
                 errno == EINVAL,
             "macro quarter-pool alignment limit");
  run = fio_mem_sys_alloc(TEST_CAP / 2, 0);
  void *other = fio_mem_sys_alloc(TEST_CAP / 2, 0);
  FIO_ASSERT(run == pages[0] && other == pages[TEST_PAGES / 2],
             "whole pool recoverable as two half-pool requests");
  FIO_MEMSET(run, 0xAA, TEST_CAP / 2);
  void *same = fio_mem_sys_realloc(run, TEST_CAP / 2, TEST_PAGE, 0);
  FIO_ASSERT(same == run, "half-pool shrink");
  void *tail = fio_mem_sys_alloc(TEST_CAP / 2 - TEST_PAGE, 0);
  FIO_ASSERT(tail == (uint8_t *)run + TEST_PAGE, "shrink tail reclaimed");
  test_bytes(tail, TEST_CAP / 2 - TEST_PAGE, 0);
  fio_mem_sys_free(tail, TEST_CAP / 2 - TEST_PAGE);
  fio_mem_sys_free(run, TEST_PAGE);
  fio_mem_sys_free(other, TEST_CAP / 2);

  /* The hint must not relocate an allocation that can remain in place. */
  void *guard = fio_mem_sys_alloc(TEST_PAGE, 0);
  uint8_t *p = fio_mem_sys_alloc(TEST_PAGE * 3, 0);
  FIO_ASSERT(guard && p, "alignment hint setup");
  const uint8_t hint = FIO_MEM_SYS_STATIC_SIZE_LOG - 2;
  if (!((uintptr_t)p & (((uintptr_t)1 << hint) - 1))) {
    /* Ensure the tested address does not already satisfy the stronger hint. */
    fio_mem_sys_free(p, TEST_PAGE * 3);
    other = fio_mem_sys_alloc(TEST_PAGE, 0);
    p = fio_mem_sys_alloc(TEST_PAGE * 3, 0);
    FIO_ASSERT(other && p, "unaligned hint setup");
  } else {
    other = NULL;
  }
  FIO_ASSERT((uintptr_t)p & (((uintptr_t)1 << hint) - 1),
             "test address must not meet stronger alignment hint");
  FIO_MEMSET(p, 0x63, TEST_PAGE * 3);
  uint8_t *q = fio_mem_sys_realloc(p, TEST_PAGE * 3, TEST_PAGE * 3, hint);
  FIO_ASSERT(q == p, "same-size realloc ignores alignment hint");
  q = fio_mem_sys_realloc(p, TEST_PAGE * 3, TEST_PAGE, hint);
  FIO_ASSERT(q == p, "shrinking realloc ignores alignment hint");
  q = fio_mem_sys_realloc(p, TEST_PAGE, TEST_PAGE * 3, hint);
  FIO_ASSERT(q == p, "adjacent growth ignores alignment hint");
  test_bytes(q, TEST_PAGE, 0x63);
  test_bytes(q + TEST_PAGE, TEST_PAGE * 2, 0);
  void *blocker = fio_mem_sys_alloc(TEST_PAGE, 0);
  FIO_ASSERT(blocker == p + TEST_PAGE * 3, "block adjacent growth");
  q = fio_mem_sys_realloc(p, TEST_PAGE * 3, TEST_PAGE * 4, hint);
  FIO_ASSERT(q && q != p && !((uintptr_t)q & (((uintptr_t)1 << hint) - 1)),
             "moving growth applies alignment hint to replacement");
  test_bytes(q, TEST_PAGE, 0x63);
  test_bytes(q + TEST_PAGE, TEST_PAGE * 3, 0);
  fio_mem_sys_free(q, TEST_PAGE * 4);
  fio_mem_sys_free(blocker, TEST_PAGE);
  fio_mem_sys_free(other, TEST_PAGE);
  fio_mem_sys_free(guard, TEST_PAGE);
}

static void *test_worker(void *arg) {
  const uint8_t value = (uint8_t)(uintptr_t)arg;
  for (size_t i = 0; i < 512; ++i) {
    const size_t len = (1 + i % 5) * TEST_PAGE;
    uint8_t *p = fio_mem_sys_alloc(len, 0);
    FIO_ASSERT(p, "concurrent allocation");
    test_bytes(p, len, 0);
    FIO_MEMSET(p, value, len);
    uint8_t *q = fio_mem_sys_realloc(p, len, len + TEST_PAGE, 0);
    FIO_ASSERT(q, "concurrent growth");
    test_bytes(q, len, value);
    test_bytes(q + len, TEST_PAGE, 0);
    FIO_MEMSET(q, value, len + TEST_PAGE);
    fio_thread_yield();
    test_bytes(q, len + TEST_PAGE, value);
    fio_mem_sys_free(q, len + TEST_PAGE);
  }
  return NULL;
}

static void test_concurrent(void) {
  fio_thread_t threads[8];
  for (size_t i = 0; i < 8; ++i)
    FIO_ASSERT(!fio_thread_create(threads + i,
                                  test_worker,
                                  (void *)(uintptr_t)(i + 1)),
               "thread create");
  for (size_t i = 0; i < 8; ++i)
    FIO_ASSERT(!fio_thread_join(threads + i), "thread join");
  void *first = fio_mem_sys_alloc(TEST_CAP / 2, 0);
  void *second = fio_mem_sys_alloc(TEST_CAP / 2, 0);
  FIO_ASSERT(first && second, "concurrent full recovery");
  test_bytes(first, TEST_CAP / 2, 0);
  test_bytes(second, TEST_CAP / 2, 0);
  fio_mem_sys_free(first, TEST_CAP / 2);
  fio_mem_sys_free(second, TEST_CAP / 2);
}
#endif

int main(void) {
  test_basic();
#ifdef FIO_MEM_SYS_FORCE_STATIC
  test_static_runs();
  test_concurrent();
#endif
  fprintf(stderr, "* system page allocator passed.\n");
  return 0;
}
