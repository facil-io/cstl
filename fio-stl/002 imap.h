/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_IMAP_CORE          /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




            Index Maps (mapping a partial hash to an Array object)
        Maps a Log 2 sized index map to a position in a Log 2 sized Array



Copyright: Boaz Segev, 2019-2021; License: ISC / MIT (choose your license)
***************************************************************************** */
#if defined(FIO_IMAP_CORE) && !defined(H___FIO_IMAP_CORE___H)
#define H___FIO_IMAP_CORE___H

/* *****************************************************************************
iMap Helper Macros
***************************************************************************** */

/** Helper macro for simple iMap array types - always valid. */
#define FIO_IMAP_ALWAYS_VALID(o) (1)
/** Helper macro for simple iMap array types - valid if nonzero. */
#define FIO_IMAP_VALID_NON_ZERO(o) (!!((o)[0]))
/** Helper macro for simple iMap array types - type comparison always true. */
#define FIO_IMAP_ALWAYS_CMP_TRUE(a, b) (1)
/** Helper macro for simple iMap array types - type comparison always false. */
#define FIO_IMAP_ALWAYS_CMP_FALSE(a, b) (0)
/** Helper macro for simple iMap array types - simple comparison. */
#define FIO_IMAP_SIMPLE_CMP(a, b) ((a)[0] == (b)[0])
/** Helper macro for simple iMap array types. */
#define FIO_IMAP_EACH(array_name, map_ptr, i)                                  \
  for (size_t i = 0; i < (map_ptr)->w; ++i)                                    \
    if (!FIO_NAME(array_name, is_valid)((map_ptr)->ary + i))                   \
      continue;                                                                \
    else

/* *****************************************************************************
iMap Creation Macro
***************************************************************************** */

/**
 * This MACRO defines the type and functions needed for an indexed array.
 *
 * This is used internally and documentation is poor.
 *
 * An indexed array is simple ordered array who's objects are indexed using an
 * almost-hash map, allowing for easy seeking while also enjoying an array's
 * advantages.
 *
 * The index map uses one `imap_type` (i.e., `uint64_t`) to store both the array
 * index and any leftover hash data (the first half being tested during the
 * random access and the leftover during comparison). The reserved value `0`
 * indicates a free slot. The reserved value `~0` indicates a freed item (a free
 * slot that was previously used).
 *
 * - `array_name_s`        the main array container (.ary is the array itself)
 * - `array_name_seeker_s` is a seeker type that finds objects.
 * - `array_name_seek`     finds an object or its future position.
 *
 * - `array_name_capa`     the imap's theoretical storage capacity.
 * - `array_name_set`      writes or overwrites data to the array.
 * - `array_name_get`      returns a pointer to the object within the array.
 * - `array_name_remove`   removes an object and resets its memory to zero.
 * - `array_name_reserve`  reserves a minimum imap storage capacity.
 * - `array_name_rehash`   re-builds the imap (use after sorting).
 * - `array_name_destroy`  de-allocates internal dynamic memory.
 */
#define FIO_TYPEDEF_IMAP_ARRAY(array_name,                                     \
                               array_type,                                     \
                               imap_type,                                      \
                               hash_fn,                                        \
                               cmp_fn,                                         \
                               is_valid_fn)                                    \
  FIO_LEAK_COUNTER_DEF(FIO_NAME(array_name, s))                                \
  typedef struct {                                                             \
    array_type *ary;                                                           \
    imap_type count;                                                           \
    imap_type w;                                                               \
    uint32_t capa_bits;                                                        \
  } FIO_NAME(array_name, s);                                                   \
  typedef struct {                                                             \
    imap_type pos;                                                             \
    imap_type ipos;                                                            \
    imap_type set_val;                                                         \
  } FIO_NAME(array_name, seeker_s);                                            \
  /** Returns the theoretical capacity for the indexed array. */               \
  FIO_IFUNC int FIO_NAME(array_name, is_valid)(array_type * pobj) {            \
    return pobj && (!!is_valid_fn(pobj));                                      \
  }                                                                            \
  /** Returns the theoretical capacity for the indexed array. */               \
  FIO_IFUNC size_t FIO_NAME(array_name, capa)(FIO_NAME(array_name, s) * a) {   \
    if (!a || !a->capa_bits)                                                   \
      return 0;                                                                \
    return ((size_t)1ULL << a->capa_bits);                                     \
  }                                                                            \
  /** Returns a pointer to the index map. */                                   \
  FIO_IFUNC imap_type *FIO_NAME(array_name,                                    \
                                imap)(FIO_NAME(array_name, s) * a) {           \
    return (imap_type *)(a->ary + ((size_t)1ULL << a->capa_bits));             \
  }                                                                            \
  /** Deallocates dynamic memory. */                                           \
  FIO_IFUNC void FIO_NAME(array_name, destroy)(FIO_NAME(array_name, s) * a) {  \
    size_t capa = FIO_NAME(array_name, capa)(a);                               \
    if (a->ary) {                                                              \
      FIO_LEAK_COUNTER_ON_FREE(FIO_NAME(array_name, s));                       \
      FIO_TYPEDEF_IMAP_FREE(                                                   \
          a->ary,                                                              \
          (capa * (sizeof(*a->ary)) + (capa * (sizeof(imap_type)))));          \
    }                                                                          \
    *a = (FIO_NAME(array_name, s)){0};                                         \
    (void)capa; /* if unused */                                                \
  }                                                                            \
  /** Allocates a buffer with an empty imap (`bits >= 3` aligns the imap). */  \
  FIO_IFUNC array_type *FIO_NAME(array_name, __alloc)(size_t bits) {           \
    if (bits < 3 || bits > ((sizeof(imap_type) << 3) - 2) ||                   \
        bits >= ((sizeof(size_t) << 3) - 1))                                   \
      return NULL;                                                             \
    const size_t capa = (size_t)1 << bits;                                     \
    if (capa > (~(size_t)0) / (sizeof(array_type) + sizeof(imap_type)))        \
      return NULL;                                                             \
    if (bits > (size_t)(FIO_MAP_WARNING_BITSIZE - 1))                          \
      FIO_LOG_WARNING(                                                         \
          "The " #array_name "_s map is now using a LOT of memory - %zu Mb!",  \
          (capa >> 20) * (sizeof(array_type) + sizeof(imap_type)));            \
    array_type *tmp = (array_type *)FIO_TYPEDEF_IMAP_REALLOC(                  \
        NULL,                                                                  \
        0,                                                                     \
        (capa * (sizeof(array_type)) + (capa * (sizeof(imap_type)))),          \
        0);                                                                    \
    if (tmp && !FIO_TYPEDEF_IMAP_REALLOC_IS_SAFE)                              \
      FIO_MEMSET((tmp + capa), 0, (capa * (sizeof(imap_type))));               \
    return tmp;                                                                \
  }                                                                            \
  /** Returns the index map position and array position of a value, if any. */ \
  FIO_SFUNC FIO_NAME(array_name, seeker_s)                                     \
      FIO_NAME(array_name, seek)(FIO_NAME(array_name, s) * a,                  \
                                 array_type * pobj) {                          \
    FIO_NAME(array_name, seeker_s)                                             \
    r = {0, ((imap_type) ~(imap_type)0), ((imap_type) ~(imap_type)0)};         \
    if (!a || ((!a->capa_bits) | (!a->ary)))                                   \
      return r;                                                                \
    r.pos = a->w;                                                              \
    imap_type capa = (imap_type)1UL << a->capa_bits;                           \
    imap_type *imap = (imap_type *)(a->ary + capa);                            \
    const imap_type pos_mask = (imap_type)(capa - (imap_type)1);               \
    const imap_type hash_mask = (imap_type)~pos_mask;                          \
    const imap_type hash = (imap_type)hash_fn(pobj);                           \
    imap_type tester = (hash & hash_mask); /* hides lower bits for `tester` */ \
    imap_type pos = hash + (hash >> a->capa_bits); /* use more bits for pos */ \
    tester += (imap_type)((imap_type)(!tester) << a->capa_bits);               \
    tester -= (imap_type)((imap_type)(hash_mask == tester) << a->capa_bits);   \
    size_t attempts = 11;                                                      \
    for (;;) {                                                                 \
      /* tests up to 3 groups of 4 bytes (uint32_t) within a 64 byte group */  \
      for (size_t mini_steps = 0;;) {                                          \
        pos &= pos_mask;                                                       \
        const imap_type pos_hash = imap[pos] & hash_mask;                      \
        const imap_type pos_index = imap[pos] & pos_mask;                      \
        if ((pos_hash == tester) && cmp_fn((a->ary + pos_index), pobj)) {      \
          r.ipos = pos;                                                        \
          r.pos = pos_index;                                                   \
          r.set_val = tester | pos_index;                                      \
          return r;                                                            \
        }                                                                      \
        if (!imap[pos]) {                                                      \
          r.ipos = pos;                                                        \
          r.set_val = tester | r.pos; /* r.pos == a->w */                      \
          return r;                                                            \
        }                                                                      \
        if (imap[pos] == (imap_type)(~(imap_type)0)) {                         \
          r.ipos = pos;                                                        \
          r.set_val = tester | r.pos; /* r.pos == a->w */                      \
        }                                                                      \
        if (!((--attempts)))                                                   \
          return r;                                                            \
        if (mini_steps == 2)                                                   \
          break;                                                               \
        pos += 3 + mini_steps; /* 0, 3, 7 =  max of 56 byte distance */        \
        ++mini_steps;                                                          \
      }                                                                        \
      pos += (imap_type)0xC19F5985UL; /* big step */                           \
    }                                                                          \
  }                                                                            \
  /** fills an empty imap with the info about existing elements. */            \
  FIO_SFUNC int FIO_NAME(array_name,                                           \
                         __fill_imap)(FIO_NAME(array_name, s) * a) {           \
    if (!a->count) {                                                           \
      a->w = 0;                                                                \
      return 0;                                                                \
    }                                                                          \
    imap_type *imap = FIO_NAME(array_name, imap)(a);                           \
    if (a->count != a->w) {                                                    \
      a->count = 0;                                                            \
      for (size_t i = 0; i < a->w; ++i) {                                      \
        if (!is_valid_fn((a->ary + i)))                                        \
          continue;                                                            \
        if (a->count != i)                                                     \
          a->ary[a->count] = a->ary[i];                                        \
        ++a->count;                                                            \
      }                                                                        \
    }                                                                          \
    for (a->w = 0; a->w < a->count; ++(a->w)) {                                \
      FIO_NAME(array_name, seeker_s)                                           \
      s = FIO_NAME(array_name, seek)(a, a->ary + a->w);                        \
      if (s.pos != a->w || s.ipos == (imap_type)(~(imap_type)0)) {             \
        a->w = a->count;                                                       \
        return -1; /* destination not big enough to contain collisions! */     \
      }                                                                        \
      imap[s.ipos] = s.set_val;                                                \
    }                                                                          \
    a->w = a->count;                                                           \
    return 0;                                                                  \
  }                                                                            \
  /** Rebuilds into a new buffer (>= `bits`); `a` is unchanged on failure. */  \
  FIO_SFUNC int FIO_NAME(array_name, __grow)(FIO_NAME(array_name, s) * a,      \
                                             size_t bits) {                    \
    if (bits < 3)                                                              \
      bits = 3;                                                                \
    /* collision driven retries are bounded (hashes may be attacker chosen) */ \
    for (size_t retry = 0; retry < 3; ++retry, ++bits) {                       \
      const size_t capa = (size_t)1 << bits;                                   \
      if ((size_t)a->count >= capa)                                            \
        continue;                                                              \
      FIO_NAME(array_name, s) n = {0};                                         \
      n.ary = FIO_NAME(array_name, __alloc)(bits);                             \
      if (!n.ary)                                                              \
        return -1;                                                             \
      n.capa_bits = (uint32_t)bits;                                            \
      if (a->count == a->w) {                                                  \
        if (a->w)                                                              \
          FIO_MEMCPY(n.ary, a->ary, ((size_t)a->w * sizeof(array_type)));      \
        n.count = a->count;                                                    \
      } else {                                                                 \
        for (size_t i = 0; i < (size_t)a->w && (size_t)n.count < capa; ++i) {  \
          if (is_valid_fn((a->ary + i)))                                       \
            n.ary[n.count++] = a->ary[i];                                      \
        }                                                                      \
      }                                                                        \
      n.w = n.count;                                                           \
      if (!FIO_NAME(array_name, __fill_imap)(&n)) {                            \
        if (a->ary) {                                                          \
          const size_t old_capa = (size_t)1 << a->capa_bits;                   \
          FIO_TYPEDEF_IMAP_FREE(a->ary,                                        \
                                (old_capa * (sizeof(array_type)) +             \
                                 (old_capa * (sizeof(imap_type)))));           \
          (void)old_capa; /* if unused */                                      \
        } else                                                                 \
          FIO_LEAK_COUNTER_ON_ALLOC(FIO_NAME(array_name, s));                  \
        *a = n;                                                                \
        return 0;                                                              \
      }                                                                        \
      FIO_TYPEDEF_IMAP_FREE(                                                   \
          n.ary,                                                               \
          (capa * (sizeof(array_type)) + (capa * (sizeof(imap_type)))));       \
    }                                                                          \
    return -1;                                                                 \
  }                                                                            \
  /** Reserves a minimum imap storage capacity. */                             \
  FIO_IFUNC int FIO_NAME(array_name, reserve)(FIO_NAME(array_name, s) * a,     \
                                              imap_type min) {                 \
    size_t bits = 3;                                                           \
    if (!a)                                                                    \
      return -1;                                                               \
    while (((uint64_t)1 << bits) < (uint64_t)min)                              \
      if (++bits > ((sizeof(imap_type) << 3) - 2))                             \
        return -1;                                                             \
    if (bits <= a->capa_bits)                                                  \
      return 0;                                                                \
    return FIO_NAME(array_name, __grow)(a, bits);                              \
  }                                                                            \
  /** Rehashes the array and fills the imap (use after sorting). */            \
  FIO_IFUNC int FIO_NAME(array_name, rehash)(FIO_NAME(array_name, s) * a) {    \
    if (!a || !a->ary)                                                         \
      return -1;                                                               \
    size_t bytes = sizeof(imap_type) * ((size_t)1ULL << a->capa_bits);         \
    imap_type *imap = FIO_NAME(array_name, imap)(a);                           \
    FIO_MEMSET(imap, 0, bytes);                                                \
    if (!FIO_NAME(array_name, __fill_imap)(a))                                 \
      return 0;                                                                \
    return FIO_NAME(array_name, __grow)(a, (size_t)a->capa_bits + 1);          \
  }                                                                            \
  /** Sets an object in the Array. Optionally overwrites existing data. */     \
  FIO_IFUNC array_type *FIO_NAME(array_name, set)(FIO_NAME(array_name, s) * a, \
                                                  array_type obj,              \
                                                  int overwrite) {             \
    if (!a || !is_valid_fn((&obj)))                                            \
      return NULL;                                                             \
    for (;;) {                                                                 \
      size_t capa = FIO_NAME(array_name, capa)(a);                             \
      if ((size_t)a->w >= capa ||                                              \
          (a->count != a->w && ((size_t)a->w + (a->w >> 1)) > capa)) {         \
        /* grow when full, otherwise compact freed slots (same capacity) */    \
        size_t bits = a->capa_bits;                                            \
        bits += (((size_t)a->count + (a->count >> 1)) >= capa);                \
        if (FIO_NAME(array_name, __grow)(a, bits) &&                           \
            (bits == a->capa_bits || /* fallback: compact if possible */       \
             a->count == a->w ||                                               \
             FIO_NAME(array_name, __grow)(a, a->capa_bits)))                   \
          return NULL;                                                         \
        continue;                                                              \
      }                                                                        \
      FIO_NAME(array_name, seeker_s) s = FIO_NAME(array_name, seek)(a, &obj);  \
      if (s.ipos == (imap_type)(~(imap_type)0)) { /* no room in the imap */    \
        /* a sparse map implies colliding hashes, growing will not help */     \
        if (((size_t)a->count << 3) < capa ||                                  \
            FIO_NAME(array_name, __grow)(a, (size_t)a->capa_bits + 1))         \
          return NULL;                                                         \
        continue;                                                              \
      }                                                                        \
      if (s.pos == a->w) { /* new object (`a->w < capa` tested above) */       \
        a->ary[a->w] = obj;                                                    \
        ++a->w;                                                                \
        ++a->count;                                                            \
        FIO_NAME(array_name, imap)(a)[s.ipos] = s.set_val;                     \
        return a->ary + s.pos;                                                 \
      }                                                                        \
      FIO_ASSERT_DEBUG(s.pos < a->w && s.ipos < FIO_NAME(array_name, capa)(a), \
                       "WTF?");                                                \
      if (!overwrite)                                                          \
        return a->ary + s.pos;                                                 \
      a->ary[s.pos] = obj;                                                     \
      return a->ary + s.pos;                                                   \
    }                                                                          \
  }                                                                            \
  /** Finds an object in the Array using the index map. */                     \
  FIO_IFUNC array_type *FIO_NAME(array_name, get)(FIO_NAME(array_name, s) * a, \
                                                  array_type obj) {            \
    if (!a || !is_valid_fn((&obj)))                                            \
      return NULL;                                                             \
    FIO_NAME(array_name, seeker_s) s = FIO_NAME(array_name, seek)(a, &obj);    \
    if (s.pos >= a->w)                                                         \
      return NULL;                                                             \
    return a->ary + s.pos;                                                     \
  }                                                                            \
  /** Removes an object (unsupported if a zeroed object is still valid). */    \
  FIO_IFUNC int FIO_NAME(array_name, remove)(FIO_NAME(array_name, s) * a,      \
                                             array_type obj) {                 \
    array_type zeroed_ = (array_type){0};                                      \
    if (!a || !is_valid_fn((&obj)) || is_valid_fn((&zeroed_)))                 \
      return -1;                                                               \
    FIO_NAME(array_name, seeker_s) s = FIO_NAME(array_name, seek)(a, &obj);    \
    if (s.pos >= a->w)                                                         \
      return -1;                                                               \
    a->ary[s.pos] = zeroed_;                                                   \
    FIO_NAME(array_name, imap)(a)[s.ipos] = (imap_type)(~(imap_type)0);        \
    --a->count;                                                                \
    while (a->w && !is_valid_fn((a->ary + a->w - 1)))                          \
      --a->w;                                                                  \
    return 0;                                                                  \
  }                                                                            \
  /** Removes and returns an object. Returns all zeros on error/missing. */    \
  FIO_IFUNC array_type FIO_NAME(array_name,                                    \
                                extract)(FIO_NAME(array_name, s) * a,          \
                                         array_type obj) {                     \
    array_type old = (array_type){0};                                          \
    array_type zeroed_ = (array_type){0};                                      \
    if (!a || !is_valid_fn((&obj)) || is_valid_fn((&zeroed_)))                 \
      return old;                                                              \
    FIO_NAME(array_name, seeker_s) s = FIO_NAME(array_name, seek)(a, &obj);    \
    if (s.pos >= a->w)                                                         \
      return old;                                                              \
    old = a->ary[s.pos];                                                       \
    a->ary[s.pos] = zeroed_;                                                   \
    FIO_NAME(array_name, imap)(a)[s.ipos] = (imap_type)(~(imap_type)0);        \
    --a->count;                                                                \
    if (!is_valid_fn((&zeroed_)))                                              \
      while (a->w && !is_valid_fn((a->ary + a->w - 1)))                        \
        --a->w;                                                                \
    return old;                                                                \
  }

#ifndef FIO_TYPEDEF_IMAP_REALLOC
#define FIO_TYPEDEF_IMAP_REALLOC FIO_MEM_REALLOC
#endif
#ifndef FIO_TYPEDEF_IMAP_REALLOC_IS_SAFE
#define FIO_TYPEDEF_IMAP_REALLOC_IS_SAFE FIO_MEM_REALLOC_IS_SAFE
#endif

#ifndef FIO_TYPEDEF_IMAP_FREE
#define FIO_TYPEDEF_IMAP_FREE FIO_MEM_FREE
#endif

#define FIO___IMAP_SEEKER_TYPE(bits)                                           \
  typedef struct {                                                             \
    uint##bits##_t pos;                                                        \
    uint##bits##_t ipos;                                                       \
    uint##bits##_t set_val;                                                    \
    bool is_valid;                                                             \
  } fio___imap##bits##_seeker_s;                                               \
  /** Returns the index map position and array position of a value, if any. */ \
  FIO_SFUNC fio___imap##bits##_seeker_s fio___imap##bits##_seek(               \
      void *ary,                                                               \
      uint##bits##_t *imap,                                                    \
      const uint##bits##_t capa_bits,                                          \
      void *pobj,                                                              \
      uint##bits##_t hash,                                                     \
      bool cmp_fn(void *arry, void *obj, uint##bits##_t indx),                 \
      const size_t max_attempts) {                                             \
    fio___imap##bits##_seeker_s r = {(uint##bits##_t)(~(uint##bits##_t)0),     \
                                     (uint##bits##_t)(~(uint##bits##_t)0),     \
                                     (uint##bits##_t)(~(uint##bits##_t)0),     \
                                     0};                                       \
    if (!ary || !imap || capa_bits >= bits)                                    \
      return r;                                                                \
    const uint##bits##_t capa = (uint##bits##_t)((uint64_t)1 << capa_bits);    \
    const uint##bits##_t pos_mask = (uint##bits##_t)(capa - 1);                \
    const uint##bits##_t hash_mask = (uint##bits##_t) ~pos_mask;               \
    uint##bits##_t tester = (hash & hash_mask); /* hide `tester` lower bits */ \
    uint##bits##_t pos = hash;                  /* use more bits */            \
    /* make sure tester isn't a reserved value (0 || ~0) */                    \
    tester += (uint##bits##_t)((uint64_t)(!tester) << capa_bits);              \
    tester -= (uint##bits##_t)((uint64_t)(hash_mask == tester) << capa_bits);  \
    r.set_val = tester; /* store tester value */                               \
    size_t attempts = max_attempts;                                            \
    /* tests up to 3 groups of 4 bytes (uint32_t) within a 64 byte group */    \
    for (;;) {                                                                 \
      for (size_t mini_steps = 0;;) {                                          \
        pos &= pos_mask;                                                       \
        const uint##bits##_t pos_hash = imap[pos] & hash_mask;                 \
        const uint##bits##_t pos_index = imap[pos] & pos_mask;                 \
        if ((pos_hash == tester) && cmp_fn(ary, pobj, pos_index)) {            \
          r.ipos = pos;                                                        \
          r.pos = pos_index;                                                   \
          r.set_val = tester | pos_index;                                      \
          r.is_valid = 1;                                                      \
          return r;                                                            \
        }                                                                      \
        if (!imap[pos]) {                                                      \
          r.ipos = pos;                                                        \
          r.set_val = tester; /* mark empty slot */                            \
          return r;                                                            \
        }                                                                      \
        if (imap[pos] == (uint##bits##_t)(~(uint##bits##_t)0)) {               \
          r.ipos = pos;                                                        \
        }                                                                      \
        if (!((--attempts)))                                                   \
          return r;                                                            \
        if (mini_steps == 2)                                                   \
          break;                                                               \
        pos += 3 + mini_steps; /* 0, 3, 7 =>  max of 56 byte distance */       \
        ++mini_steps;                                                          \
      }                                                                        \
      pos += (uint##bits##_t)FIO_U##bits##_HASH_PRIME0;                        \
    }                                                                          \
  }                                                                            \
  /** utilizes the values returned by the seeker object. */                    \
  FIO_IFUNC void fio___imap##bits##_set(uint##bits##_t *imap,                  \
                                        uint##bits##_t ipos,                   \
                                        uint##bits##_t set_val) {              \
    imap[ipos] = set_val;                                                      \
  }

FIO___IMAP_SEEKER_TYPE(8)
FIO___IMAP_SEEKER_TYPE(16)
FIO___IMAP_SEEKER_TYPE(32)
FIO___IMAP_SEEKER_TYPE(64)

// #define FIO_IMAP_STATIC()

// FIO_NAME(array_name, s)
/* *****************************************************************************
iMap Cleanup
***************************************************************************** */
#endif /* FIO_IMAP_CORE */
#undef FIO_IMAP_CORE
