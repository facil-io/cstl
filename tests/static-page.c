/* Static page macro: stable-state bitmap reference checks and allocator tests.
 * Deliberately single-threaded: unlocked ordinary bitmap probes are not a
 * synchronized concurrent-reader API. No strict-aliasing proof is implied. */
#define FIO_CORE
#include "fio-stl.h"

#define PAGE ((size_t)64)
FIO_STATIC_PAGE_ALLOC_DEF(static, page4, 6, PAGE * 4) /* minimum arena */
FIO_STATIC_PAGE_ALLOC_DEF(static, page63, 6, PAGE * 63)
FIO_STATIC_PAGE_ALLOC_DEF(static, page64, 6, PAGE * 64)
FIO_STATIC_PAGE_ALLOC_DEF(static, page65, 6, PAGE * 65)
FIO_STATIC_PAGE_ALLOC_DEF(static, partial65, 6, PAGE * 65 - 7)
FIO_STATIC_PAGE_ALLOC_DEF(static, arena, 6, PAGE * 257)
FIO_STATIC_PAGE_ALLOC_DEF(static, minimum, 3, 8 * 65)
FIO_STATIC_PAGE_ALLOC_DEF(static, page4k, 12, 4096 * 65)

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "static-page:%d: %s\n", __LINE__, #condition);           \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

typedef struct {
  const char *name;
  uint64_t *map;
  size_t words;
  size_t total;
  uint8_t *base;
  size_t (*next)(size_t, size_t);
  int (*used)(size_t, size_t);
  int (*release)(size_t, size_t);
  void *(*alloc)(size_t, size_t);
  void *(*realloc_mem)(void *, size_t, size_t, size_t);
  int (*free_mem)(void *, size_t);
  size_t (*pos)(void *);
} fixture_s;

#define FIXTURE(name)                                                          \
  {                                                                            \
    #name, name##___state.bitmap,                                               \
        sizeof(name##___state.bitmap) / sizeof(uint64_t),                       \
        name##___pages_total(), name##___static_buffer(),                       \
        name##___next_available, name##___set_used, name##___set_free,           \
        name##_alloc, name##_realloc, name##_free, name##___pos                 \
  }

static void map_zero(fixture_s *f) {
  for (size_t word = 0; word < f->words; ++word)
    f->map[word] = 0;
}

static void bit_write(uint64_t *map, size_t at, int used) {
  uint64_t bit = UINT64_C(1) << (at & 63);
  if (used)
    map[at >> 6] |= bit;
  else
    map[at >> 6] &= ~bit;
}

static int bit_read(const uint64_t *map, size_t at) {
  return !!(map[at >> 6] & (UINT64_C(1) << (at & 63)));
}

static void map_check(fixture_s *f, const uint64_t *expected) {
  for (size_t word = 0; word < f->words; ++word)
    CHECK(f->map[word] == expected[word]);
}

static size_t reference_next(fixture_s *f, size_t at, size_t pages) {
  if (!pages || at >= f->total || pages > f->total - at)
    return SIZE_MAX;
  for (size_t candidate = at; candidate <= f->total - pages; ++candidate) {
    size_t i = 0;
    while (i < pages && !bit_read(f->map, candidate + i))
      ++i;
    if (i == pages)
      return candidate - at;
  }
  return SIZE_MAX;
}

static uint64_t test_random(uint64_t *state) {
  *state ^= *state << 13;
  *state ^= *state >> 7;
  *state ^= *state << 17;
  return *state;
}

static void test_bitmap(fixture_s *f) {
  uint64_t baseline[8] = {0};
  uint64_t expected[8] = {0};
  CHECK(f->words <= 8);

  /* Exhaust every valid range, preserving arbitrary surrounding/padding bits. */
  for (size_t at = 0; at < f->total; ++at) {
    for (size_t pages = 1; pages <= f->total - at; ++pages) {
      for (size_t word = 0; word < f->words; ++word)
        baseline[word] = UINT64_C(0xA596C3F0875A690F);
      for (size_t i = at; i < at + pages; ++i)
        bit_write(baseline, i, 0);
      for (size_t word = 0; word < f->words; ++word)
        f->map[word] = expected[word] = baseline[word];
      for (size_t i = at; i < at + pages; ++i)
        bit_write(expected, i, 1);

      CHECK(f->next(at, pages) == 0);
      CHECK(f->used(at, pages) == 0);
      map_check(f, expected);
      CHECK(f->used(at, pages) == -1);
      map_check(f, expected);
      CHECK(f->release(at, pages) == 0);
      map_check(f, baseline);
      CHECK(f->release(at, pages) == -1);
      map_check(f, baseline);
    }
  }

  /* A failed multiword claim must not partially mark an initially free head. */
  map_zero(f);
  bit_write(f->map, f->total - 1, 1);
  for (size_t word = 0; word < f->words; ++word)
    baseline[word] = f->map[word];
  CHECK(f->used(0, f->total) == -1);
  map_check(f, baseline);
  CHECK(f->release(0, f->total) == (f->total == 1 ? 0 : -1));
  for (size_t word = 0; word < f->words; ++word)
    CHECK(!f->map[word]);

  const size_t invalid[][2] = {{0, 0}, {f->total, 1}, {0, f->total + 1},
                               {f->total - 1, 2}, {0, SIZE_MAX},
                               {SIZE_MAX, 1}, {SIZE_MAX, SIZE_MAX}};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    CHECK(f->next(invalid[i][0], invalid[i][1]) == SIZE_MAX);
    CHECK(f->used(invalid[i][0], invalid[i][1]) == -1);
    CHECK(f->release(invalid[i][0], invalid[i][1]) == -1);
    for (size_t word = 0; word < f->words; ++word)
      CHECK(!f->map[word]);
  }

  /* Compare probes against a deliberately simple page-by-page first fit. */
  uint64_t random = UINT64_C(0x123456789ABCDEF);
  for (size_t pattern = 0; pattern < 24; ++pattern) {
    for (size_t word = 0; word < f->words; ++word) {
      uint64_t value = test_random(&random);
      f->map[word] = pattern == 0 ? 0 : pattern == 1 ? UINT64_MAX : value;
    }
    if (pattern == 2) {
      map_zero(f);
      for (size_t i = 0; i < f->total / 2; ++i)
        bit_write(f->map, i, 1);
    }
    for (size_t query = 0; query < 512; ++query) {
      size_t at = (size_t)(test_random(&random) % (f->total + 1));
      size_t pages = (size_t)(test_random(&random) % (f->total + 2));
      CHECK(f->next(at, pages) == reference_next(f, at, pages));
    }
  }
  map_zero(f);
  fprintf(stderr, "  bitmap %s (%zu pages): passed\n", f->name, f->total);
}

static void bytes_check(const void *mem, size_t bytes, uint8_t expected) {
  const uint8_t *p = mem;
  for (size_t i = 0; i < bytes; ++i)
    CHECK(p[i] == expected);
}

static void test_guards(fixture_s *f) {
  const size_t capacity = f->total * PAGE;
  CHECK(f->pos(f->base) == 0);
  CHECK(f->pos(f->base + capacity - 1) == f->total - 1);
  CHECK(f->pos(f->base + capacity) == SIZE_MAX);
  CHECK(f->pos((void *)((uintptr_t)f->base - 1)) == SIZE_MAX);
  CHECK(f->pos((void *)UINTPTR_MAX) == SIZE_MAX);
  CHECK(!f->alloc(0, 0));
  CHECK(!f->realloc_mem(NULL, 0, 0, 0));
  CHECK(!f->alloc(SIZE_MAX, 0));
  CHECK(!f->alloc(1, SIZE_MAX / 2 + 1));
  CHECK(f->free_mem(NULL, SIZE_MAX) == 0);
  CHECK(f->free_mem(f->base, SIZE_MAX) == -1);
  CHECK(f->free_mem(f->base + capacity, PAGE) == -1);
  CHECK(f->free_mem((void *)((uintptr_t)f->base - 1), 1) == -1);
  CHECK(f->free_mem((void *)UINTPTR_MAX, 1) == -1);
  CHECK(f->free_mem(f->base + capacity - PAGE, PAGE + 1) == -1);
  CHECK(f->free_mem(f->base, 0) == -1);
  for (size_t word = 0; word < f->words; ++word)
    CHECK(!f->map[word]);
}

static void test_exhaustion(fixture_s *f) {
  if (f->total < 4)
    return; /* The intentional allocation/alignment policies reject tiny pools. */
  void *pointers[257] = {0};
  for (size_t i = 0; i < f->total; ++i) {
    pointers[i] = f->alloc(PAGE, 0);
    CHECK(pointers[i] == f->base + i * PAGE);
    bytes_check(pointers[i], PAGE, 0);
    for (size_t j = 0; j <= i; ++j)
      CHECK(bit_read(f->map, j));
    memset(pointers[i], 0xA5, PAGE);
  }
  CHECK(!f->alloc(1, 0));
  CHECK(!f->realloc_mem(pointers[0], PAGE, PAGE * 2, 0));
  bytes_check(pointers[0], PAGE, 0xA5);
  for (size_t i = 0; i < f->total; ++i)
    CHECK(f->free_mem(pointers[i], PAGE) == 0);
  bytes_check(f->base, f->total * PAGE, 0);
  for (size_t word = 0; word < f->words; ++word)
    CHECK(!f->map[word]);
}

static void test_allocator(void) {
  uint8_t *base = arena___static_buffer();
  CHECK(!arena_alloc(PAGE * 129, 0)); /* Half-pool cap is intentional. */
  CHECK(!arena_realloc(NULL, 0, 0, 0));
  CHECK(!arena_realloc(base, 0, PAGE, 0));
  CHECK(!arena_realloc(base, SIZE_MAX, PAGE, 0));
  CHECK(!arena_realloc(base, SIZE_MAX, SIZE_MAX, 0));
  CHECK(!arena_realloc(base + 257 * PAGE, PAGE, PAGE, 0));
  CHECK(!arena_realloc((void *)UINTPTR_MAX, PAGE, PAGE, 0));
  CHECK(!arena_realloc(base + 256 * PAGE, PAGE * 2, PAGE, 0));

  uint8_t *p = arena_alloc(PAGE * 3 - 7, 0);
  CHECK(p == base);
  memset(p, 0x63, PAGE * 3);
  uint8_t *blocker = arena_alloc(PAGE, 0);
  CHECK(blocker == p + PAGE * 3);
  uint8_t *q = arena_realloc(p, PAGE * 3 - 7, PAGE * 7, 0);
  CHECK(q && q != p);
  bytes_check(q, PAGE * 3, 0x63);
  bytes_check(q + PAGE * 3, PAGE * 4, 0);
  bytes_check(p, PAGE * 3, 0);
  CHECK(arena_free(blocker, PAGE) == 0);
  memset(q, 0x37, PAGE * 7);
  CHECK(arena_realloc(q, PAGE * 7, PAGE, 0) == q);
  bytes_check(q + PAGE, PAGE * 6, 0);
  CHECK(arena_realloc(q, PAGE, PAGE * 7, 0) == q);
  bytes_check(q, PAGE, 0x37);
  bytes_check(q + PAGE, PAGE * 6, 0);
  CHECK(!arena_realloc(q, PAGE * 7, SIZE_MAX, 0));
  bytes_check(q, PAGE, 0x37);
  CHECK(!arena_realloc(q, PAGE * 7, 0, 0));
  bytes_check(q, PAGE * 7, 0);

  p = arena_alloc(PAGE * 128, 0);
  CHECK(p == base);
  memset(p, 0xAA, PAGE * 128);
  CHECK(arena_free(p, SIZE_MAX) == -1);
  bytes_check(p, PAGE * 128, 0xAA);
  for (size_t i = 0; i < 128; ++i)
    CHECK(bit_read(arena___state.bitmap, i));
  CHECK(arena_free(p, PAGE * 128) == 0);
  CHECK(arena___set_used(0, 257) == 0);
  CHECK(arena___set_free(61, 70) == 0);
  p = arena_alloc(PAGE * 70, 0);
  CHECK(p == base + PAGE * 61);
  CHECK(arena_free(p, PAGE * 70) == 0);
  for (size_t i = 0; i < 257; ++i)
    bit_write(arena___state.bitmap, i, 0);

  p = arena_alloc(PAGE, 0);
  for (size_t alignment = PAGE; alignment <= PAGE * 64; alignment <<= 1) {
    q = arena_alloc(PAGE + 1, alignment);
    CHECK(q && !((uintptr_t)q & (alignment - 1)));
    bytes_check(q, PAGE * 2, 0);
    CHECK(arena_free(q, PAGE + 1) == 0);
  }
  CHECK(arena_free(p, PAGE) == 0);

  p = arena_alloc(PAGE * 61, 0);
  CHECK(p == base);
  memset(p, 0x73, PAGE * 61);
  blocker = arena_alloc(PAGE, 0);
  CHECK(blocker == p + PAGE * 61);
  q = arena_realloc(p, PAGE * 61, PAGE * 90, 0);
  CHECK(q == base + PAGE * 62);
  bytes_check(q, PAGE * 61, 0x73);
  bytes_check(q + PAGE * 61, PAGE * 29, 0);
  bytes_check(p, PAGE * 61, 0);
  CHECK(arena_free(blocker, PAGE) == 0);
  CHECK(arena_realloc(q, PAGE * 90, PAGE * 63, 0) == q);
  CHECK(arena_realloc(q, PAGE * 63, PAGE * 100, 0) == q);
  bytes_check(q, PAGE * 61, 0x73);
  bytes_check(q + PAGE * 61, PAGE * 39, 0);
  CHECK(arena_free(q, PAGE * 100) == 0);

  /* Retain the draft's policy of rounding an interior free down to its page. */
  p = arena_alloc(PAGE, 0);
  memset(p, 0xF1, PAGE);
  CHECK(arena_free(p + 1, PAGE - 1) == 0);
  bytes_check(p, PAGE, 0);
}

static void test_random_allocations(void) {
  struct {
    uint8_t *mem;
    size_t bytes;
    uint8_t value;
  } live[48] = {{0}};
  uint64_t random = UINT64_C(0x456789ABCDEF123);
  uint8_t *base = arena___static_buffer();

  for (size_t round = 0; round < 4096; ++round) {
    size_t slot = (size_t)(test_random(&random) % 48);
    if (live[slot].mem) {
      bytes_check(live[slot].mem, live[slot].bytes, live[slot].value);
      CHECK(arena_free(live[slot].mem, live[slot].bytes) == 0);
      live[slot].mem = NULL;
    } else {
      size_t bytes = 1 + (size_t)(test_random(&random) % (PAGE * 12));
      size_t pages = arena___pages(bytes);
      size_t alignment = PAGE << (test_random(&random) % 6);
      size_t expected = SIZE_MAX;
      /* Independent page-by-page search, including actual-address alignment. */
      for (size_t at = 0; at <= 257 - pages; ++at) {
        if ((uintptr_t)(base + at * PAGE) & (alignment - 1))
          continue;
        size_t i = 0;
        while (i < pages && !bit_read(arena___state.bitmap, at + i))
          ++i;
        if (i == pages) {
          expected = at;
          break;
        }
      }
      uint8_t *p = arena_alloc(bytes, alignment);
      CHECK(p == (expected == SIZE_MAX ? NULL : base + expected * PAGE));
      if (p) {
        bytes_check(p, pages * PAGE, 0);
        live[slot].mem = p;
        live[slot].bytes = bytes;
        live[slot].value = (uint8_t)(1 + round % 251);
        memset(p, live[slot].value, bytes);
      }
    }
    for (size_t i = 0; i < 48; ++i)
      if (live[i].mem)
        bytes_check(live[i].mem, live[i].bytes, live[i].value);
  }
  for (size_t i = 0; i < 48; ++i)
    if (live[i].mem)
      CHECK(arena_free(live[i].mem, live[i].bytes) == 0);
  bytes_check(base, 257 * PAGE, 0);
}

static void test_page_sizes(void) {
  uint8_t *p = minimum_alloc(8 * 3, 0);
  CHECK(p && !((uintptr_t)p & 7));
  memset(p, 0x37, 8 * 3);
  CHECK(minimum_realloc(p, 8 * 3, 8 * 7, 0) == p);
  bytes_check(p, 8 * 3, 0x37);
  bytes_check(p + 8 * 3, 8 * 4, 0);
  CHECK(minimum_free(p, 8 * 7) == 0);
  bytes_check(p, 8 * 7, 0);

  p = page4k_alloc(4096 * 3, 0);
  CHECK(p && !((uintptr_t)p & 4095));
  memset(p, 0x63, 4096 * 3);
  uint8_t *blocker = page4k_alloc(4096, 0);
  CHECK(blocker == p + 4096 * 3);
  uint8_t *q = page4k_realloc(p, 4096 * 3, 4096 * 7, 0);
  CHECK(q && q != p);
  bytes_check(q, 4096 * 3, 0x63);
  bytes_check(q + 4096 * 3, 4096 * 4, 0);
  CHECK(page4k_free(blocker, 4096) == 0);
  CHECK(page4k_free(q, 4096 * 7) == 0);
  bytes_check(q, 4096 * 7, 0);
}

int main(void) {
  fixture_s fixtures[] = {FIXTURE(page4), FIXTURE(page63), FIXTURE(page64),
                          FIXTURE(page65), FIXTURE(partial65), FIXTURE(arena)};
  for (size_t i = 0; i < sizeof(fixtures) / sizeof(*fixtures); ++i) {
    test_bitmap(fixtures + i);
    test_guards(fixtures + i);
    test_exhaustion(fixtures + i);
  }
  test_allocator();
  test_random_allocations();
  test_page_sizes();
  fprintf(stderr, "static-page: all stable-state tests passed\n");
  return 0;
}
