/* Exercise the identical API with a small, exhaustible fixed backing store. */
#define FIO_MEM_SYS_FORCE_STATIC
#define FIO_MEM_SYS_STATIC_SIZE_LOG 23
#include "mem-sys.c"
