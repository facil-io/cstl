/* Explicitly opt the existing pooled allocators into the core static backend.
 * This exercises integration without changing the memory module's defaults. */
#define FIO_MEM_SYS_FORCE_STATIC
#define FIO_MEM_SYS_STATIC_SIZE_LOG 26
#define FIO_MEM_SYS_ALLOC(bytes, alignment_log)                                \
  fio_mem_sys_alloc((bytes), (alignment_log))
#define FIO_MEM_SYS_REALLOC(ptr, old_len, new_len, alignment_log)               \
  fio_mem_sys_realloc((ptr), (old_len), (new_len), (alignment_log))
#define FIO_MEM_SYS_FREE(ptr, bytes) fio_mem_sys_free((ptr), (bytes))
#include "malloc.c"
