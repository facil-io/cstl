/* ************************************************************************* */
/* IO2 draft internals. Load 020 io api.h and queue/socket/URL,
 * string/keystr and IMAP prerequisites first. No production inclusion wiring,
 * reactor/backend implementation or performance claim is provided here. */
/* *****************************************************************************




              IO2 API - Completion Event Design Draft



Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_IO2_DRAFT_021) && defined(H___FIO_IO2_DRAFT_021___H) &&        \
    (defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)) &&                  \
    !defined(H___FIO_IO2_STATE___H) && !defined(FIO___RECURSIVE_INCLUDE)
#define H___FIO_IO2_STATE___H

/* *****************************************************************************
`env` structure and helpers
***************************************************************************** */

/** An environment entry. Both udata and on_close are NULL in an empty slot. */
typedef struct {
  fio_keystr_s name;
  intptr_t type;
  void *udata;
  void (*on_close)(void *);
} fio___io2_env_entry_s;

#define FIO___IO2_ENV_HASH(o)                                                  \
  fio_risky_num(fio_keystr_hash((o)->name), (uint64_t)(o)->type)
#define FIO___IO2_ENV_CMP(a, b)                                                \
  ((a)->type == (b)->type && fio_keystr_is_eq((a)->name, (b)->name))
#define FIO___IO2_ENV_VALID(o) ((o)->udata || (o)->on_close)
FIO_TYPEDEF_IMAP_ARRAY(fio___io2_env_map,
                       fio___io2_env_entry_s,
                       uint32_t,
                       FIO___IO2_ENV_HASH,
                       FIO___IO2_ENV_CMP,
                       FIO___IO2_ENV_VALID)
#undef FIO___IO2_ENV_VALID
#undef FIO___IO2_ENV_CMP
#undef FIO___IO2_ENV_HASH

/** Environment storage used by connections and the reactor. Initialize to zero.
 */
typedef struct {
  fio_lock_i lock;
  fio___io2_env_map_s map;
} fio___io2_env_s;

/** Releases a detached entry outside the environment lock. */
FIO_IFUNC void fio___io2_env_entry_destroy(fio___io2_env_entry_s *entry) {
  fio___io2_env_entry_s old = *entry;
  *entry = (fio___io2_env_entry_s){0};
  fio_keystr_destroy(&old.name, FIO_STRING_FREE_KEY);
  if (old.on_close)
    old.on_close(old.udata);
}

/** Returns borrowed data. The caller synchronizes its use with removal. */
FIO_IFUNC void *fio___io2_env_get(fio___io2_env_s *env,
                                  fio_io2_env_get_args_s args) {
  fio___io2_env_entry_s key = {
      .name = fio_keystr_tmp(args.name.buf, (uint32_t)args.name.len),
      .type = args.type,
      .udata = env};
  fio_lock(&env->lock);
  fio___io2_env_entry_s *entry = fio___io2_env_map_get(&env->map, key);
  void *udata = entry ? entry->udata : NULL;
  fio_unlock(&env->lock);
  return udata;
}

/** Stores an owned value, ignoring entries with neither data nor a callback.
 * Replacement invokes the old callback after unlocking. Allocation failure
 * releases the supplied value and follows the fatal allocation policy. */
FIO_IFUNC void fio___io2_env_set(fio___io2_env_s *env,
                                 fio_io2_env_set_args_s args) {
  if (!args.udata && !args.on_close)
    return;
  fio___io2_env_entry_s entry = {
      .name = fio_keystr_tmp(args.name.buf, (uint32_t)args.name.len),
      .type = args.type,
      .udata = args.udata,
      .on_close = args.on_close};
  fio___io2_env_entry_s old = {0};
  fio_lock(&env->lock);
  uint32_t count = env->map.count;
  fio___io2_env_entry_s *found = fio___io2_env_map_set(&env->map, entry, 0);
  if (!found)
    goto no_mem;
  if (env->map.count != count) {
    /* Only a new entry needs a persistent name. The temporary key never
     * escapes the lock; initialization preserves its hash and equality. */
    fio_keystr_s name =
        fio_keystr_init(FIO_STR_INFO3(args.name.buf,
                                      args.name.len,
                                      args.const_name ? FIO_KEYSTR_CONST : 0),
                        FIO_STRING_ALLOC_KEY);
    if (args.name.len && !fio_keystr_buf(&name).len) {
      /* The key helper logs but returns empty on allocation failure. Extract
       * with the still-valid temporary key BEFORE replacing its hash identity.
       */
      (void)fio___io2_env_map_extract(&env->map, entry);
      found = NULL;
      goto no_mem;
    }
    found->name = name;
  } else {
    /* Keep the existing name and its ownership; replace only the value. */
    old.udata = found->udata;
    old.on_close = found->on_close;
    found->udata = args.udata;
    found->on_close = args.on_close;
  }
  fio_unlock(&env->lock);
  fio___io2_env_entry_destroy(&old);
  return;

no_mem:
  fio_unlock(&env->lock);
  if (args.on_close)
    args.on_close(args.udata);
  FIO_ASSERT_ALLOC(found);
}

/** Detaches an entry into out without invoking its callback. Returns 0 on
 * success, or -1 with a zeroed out value when the entry is absent. */
FIO_IFUNC int fio___io2_env_take(fio___io2_env_s *env,
                                 fio_io2_env_get_args_s args,
                                 fio___io2_env_entry_s *out) {
  fio___io2_env_entry_s key = {
      .name = fio_keystr_tmp(args.name.buf, (uint32_t)args.name.len),
      .type = args.type,
      .udata = env};
  fio_lock(&env->lock);
  *out = fio___io2_env_map_extract(&env->map, key);
  fio_unlock(&env->lock);
  return fio___io2_env_map_is_valid(out) ? 0 : -1;
}

/** Removes an entry without invoking its callback or freeing its data. */
FIO_IFUNC int fio___io2_env_unset(fio___io2_env_s *env,
                                  fio_io2_env_get_args_s args) {
  fio___io2_env_entry_s old;
  int result = fio___io2_env_take(env, args, &old);
  old.on_close = NULL;
  fio___io2_env_entry_destroy(&old);
  return result;
}

/** Removes an entry and invokes its callback outside the lock. */
FIO_IFUNC int fio___io2_env_remove(fio___io2_env_s *env,
                                   fio_io2_env_get_args_s args) {
  fio___io2_env_entry_s old;
  int result = fio___io2_env_take(env, args, &old);
  fio___io2_env_entry_destroy(&old);
  return result;
}

/** Destroys the environment after all other users have stopped accessing it.
 * Cleanup callbacks may add entries; keep draining until none remain. */
FIO_IFUNC void fio___io2_env_destroy(fio___io2_env_s *env) {
  for (;;) {
    fio_lock(&env->lock);
    fio___io2_env_map_s map = env->map;
    env->map = (fio___io2_env_map_s){0};
    fio_unlock(&env->lock);
    if (!map.ary)
      return;
    for (uint32_t i = 0; i < map.w; ++i) {
      if (fio___io2_env_map_is_valid(map.ary + i))
        fio___io2_env_entry_destroy(map.ary + i);
    }
    fio___io2_env_map_destroy(&map);
  }
}

/* *****************************************************************************
Incoming and outgoing packets
***************************************************************************** */

/**
 * Owns one memory buffer or file range. Packets have one routing owner; extra
 * lifetime references do not share slices. Output packets form an ordered
 * list; an input packet is unlinked.
 *
 * Embedded bytes are accessed through packet->buf. Keeping this last flexible
 * member outside the union makes the header valid ISO C.
 * Allocate the header with the library allocator, checking capacity against
 * SIZE_MAX - sizeof(*packet). Destruction releases external data or the file
 * through its callback, then frees the packet. Embedded bytes need no separate
 * cleanup.
 */
typedef struct fio___io2_packet_s {
  /** Links queued output. Both pointers are NULL for input packets. */
  FIO_LIST_NODE node;
  /** Additional lifetime references; zero means one owner remains. These do
   * not permit shared slices or membership in more than one output list. */
  volatile size_t ref;
  /** Offset of the first unread or unsent byte. */
  size_t offset;
  /** Number of bytes remaining from offset. */
  size_t length;
  /** Selects the storage owned by this packet. */
  enum {
    /** Bytes are allocated in the packet's trailing buf array. */
    FIO___IO2_PACKET_DATA = 0,
    /** The packet owns a separately allocated or static buffer. */
    FIO___IO2_PACKET_EXTERNAL = 1,
    /** The packet describes a file range. */
    FIO___IO2_PACKET_FILE = 2
  } etype;
  union {
    struct {
      /** Capacity of the embedded buffer; offset + length must fit. */
      size_t capa;
    } data;
    struct {
      /** Releases buf when the packet is destroyed; NULL leaves it untouched.
       */
      void (*dealloc)(void *);
      /** Original buffer address, passed unchanged to dealloc. */
      char *buf;
    } external;
    struct {
      /** Closes fd when the packet is destroyed; NULL leaves it open. */
      void (*close)(intptr_t);
      /** File descriptor for this range. Zero is a valid descriptor. */
      intptr_t fd;
      /** 0 = unchecked, 1 = checked, 2 = worker currently owns this range. */
      uint8_t validated;
    } file;
  };
  /** Access to the FIO___IO2_PACKET_DATA buffer (must be last). */
  char buf[];
} fio___io2_packet_s;

FIO_LEAK_COUNTER_DEF(fio___io2_packet_s)

/** Allocates an empty packet with one owned reference. Zero capacity also
 * supports a later external/file tag. Returns NULL on overflow or allocation
 * failure without callbacks. Embedded bytes are initially unspecified. */
FIO_SFUNC fio___io2_packet_s *fio___io2_packet_new(size_t capacity) {
  fio___io2_packet_s *r = NULL;
  if (capacity > SIZE_MAX - sizeof(*r))
    return NULL;
  size_t size = sizeof(*r) + capacity;
  if (capacity) {
    size_t rounded = FIO_MEM_ALLOC_SIZE(size);
    if (rounded < size)
      return NULL;
    size = rounded;
  }
  r = FIO_MEM_REALLOC_(NULL, 0, size, 0);
  if (!r)
    return NULL;
  *r = (fio___io2_packet_s){.data = {.capa = size - sizeof(*r)}};
  FIO_LEAK_COUNTER_ON_ALLOC(fio___io2_packet_s);
  return r;
}

/** Retains a live packet, or returns NULL for NULL. Does not grant another
 * queue membership or independent mutable view. Thread-safe; O(1). */
FIO_IFUNC fio___io2_packet_s *fio___io2_packet_dup(fio___io2_packet_s *p) {
  if (p)
    fio_atomic_add_fetch(&p->ref, 1);
  return p;
}

/** Consumes a packet reference on the reactor thread. Returns 0 after final
 * resource cleanup, or -1 for NULL/a retained packet. Final release unlinks
 * queued output; unlinked input has NULL links. O(1), excluding cleanup. */
FIO_SFUNC int fio___io2_packet_free(fio___io2_packet_s *p) {
  if (!p || fio_atomic_add(&p->ref, (~(size_t)0)))
    return -1;
  if (p->node.next)
    FIO_LIST_REMOVE(&p->node);
  switch (p->etype) {
  case FIO___IO2_PACKET_DATA: break;
  case FIO___IO2_PACKET_EXTERNAL:
    if (p->external.dealloc)
      p->external.dealloc(p->external.buf);
    break;
  case FIO___IO2_PACKET_FILE:
    if (p->file.close)
      p->file.close(p->file.fd);
    break;
  }
  FIO_MEM_FREE_(p,
                sizeof(*p) +
                    (p->etype == FIO___IO2_PACKET_DATA ? p->data.capa : 0));
  FIO_LEAK_COUNTER_ON_FREE(fio___io2_packet_s);
  return 0;
}

/* *****************************************************************************
The IO Object
***************************************************************************** */

/**
 * Reactor-owned connection state. Protocol pointers occupy a separate array
 * because they change less often than the layer backlogs. Traversal always
 * checks the array bound; a full stack needs no extra NULL sentinel.
 *
 * Protocol 0 owns transport state through pdata. Each layer holds one
 * contiguous input packet and an ordered output list. Incoming bytes merge
 * into the input backlog rather than creating an input list. Packets contain
 * data and ownership information, not transport closure state.
 *
 * The IO belongs only to the top protocol's activity list. That protocol owns
 * timeout policy and enumeration for the connection. Allocate IO storage with
 * FIO_MEM_REALLOC_ALIGNED_ and FIO_ALIGNOF(fio_io2_s), and release it with
 * FIO_MEM_FREE_ALIGNED_. Alignment is advisory on unsupported compilers, not a
 * synchronization mechanism.
 */
struct fio_io2_s {
  /** Attached definitions, bottom to top; unused slots are NULL. */
  fio_io2_protocol_s *protocols[FIO_IO2_LAYERS_MAX];
  struct {
    /** Attachment data; the live event holds its current value in a callback.
     */
    void *pdata;
    /** Contiguous input backlog, or NULL when no bytes are waiting. */
    fio___io2_packet_s *in;
    /** Ordered output packets, with an initialized list sentinel. */
    FIO_LIST_HEAD out;
  } layers[FIO_IO2_LAYERS_MAX];
  /** Number of layers whose on_attach has completed. */
  size_t attached;
  /** Membership in the top protocol's IO list, ordered by activity. */
  FIO_LIST_NODE node;
  /** Last useful activity, in monotonic milliseconds. */
  int64_t active;
  /** Application hint. The IO has no independent destructor for this pointer.
   */
  void *udata;
  /** Output bytes waiting in core queues, excluding submitted operations. */
  size_t pending;
  /** Connection state and pending reactor work. */
  uint32_t flags;
  /** Membership in the reactor's deferred-dispatch list. */
  FIO_LIST_NODE runnable;
  /** Additional lifetime references; zero means one owner remains. Updated
   * through atomic helpers; final release is performed on the reactor. */
  FIO_ALIGN(FIO_CACHE_LINE_SIZE) volatile size_t ref;
  /** Separately locked environment, available until final destruction. */
  fio___io2_env_s env;
};

FIO_DEF_GETSET_FUNC(SFUNC, fio_io2, fio_io2_s, void *, udata, FIO_NOOP_FN)

FIO_LEAK_COUNTER_DEF(fio_io2_s)

/** Allocates initialized IO storage with one owned reference and no started
 * attachments. Returns NULL on allocation failure without callbacks. */
FIO_SFUNC fio_io2_s *fio___io2_new(void) {
  fio_io2_s *r = NULL;
  FIO_MEM_REALLOC_ALIGNED_(r, 0, sizeof(*r), 0, FIO_ALIGNOF(fio_io2_s));
  if (!r)
    return NULL;
  *r = (fio_io2_s){0};
  FIO_LEAK_COUNTER_ON_ALLOC(fio_io2_s);
  r->node = FIO_LIST_INIT(r->node);
  r->runnable = FIO_LIST_INIT(r->runnable);
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i)
    r->layers[i].out = FIO_LIST_INIT(r->layers[i].out);
  return r;
}

/** Retains a live IO, or returns NULL for NULL. Thread-safe; O(1). Final
 * cleanup callbacks must not duplicate or resurrect the IO. */
FIO_IFUNC fio_io2_s *fio___io2_dup(fio_io2_s *io) {
  if (io)
    fio_atomic_add_fetch(&io->ref, 1);
  return io;
}

/* *****************************************************************************
Dispatch invariants
***************************************************************************** */
/* A callback borrows one source packet. Whole-source forwarding may transfer
 * ownership; partial forwarding copies. Clear transferred ownership before
 * invoking a child callback. No independently retained slices share a buffer.
 *
 * Move live input out of the layer backlog before invoking on_data. Nested
 * arrivals must not relocate that callback's bytes; merge any surviving source
 * before newer arrivals on return. Busy attachments cannot be re-entered.
 * Dispatcher-local bookkeeping belongs with the implementation, not a
 * speculative shared callback representation here.
 */

/** Terminal close has stopped new work; final destruction still awaits. */
#define FIO___IO2_TERMINAL ((uint32_t)32U)
/** Structural attachment is running. Complete every supplied on_attach and
 * save pdata before applying a close request. Data may dispatch only to layers
 * whose attachment has completed. See fio_io2_close_now for abort timing. */
#define FIO___IO2_ATTACHING ((uint32_t)64U)
/** Reactor-thread close_now latches this during attachment. Worker calls
 * queue an abort command; they never inspect or mutate these flags. */
#define FIO___IO2_ABORT_PENDING ((uint32_t)128U)
/** A coalesced low-water notification is waiting for the top protocol. */
#define FIO___IO2_READY_PENDING ((uint32_t)256U)
/* Bits 9-31 hold the graceful-close cursor: zero means no layer remains;
 * otherwise cursor - 1 identifies the next layer to finish. Decrement before
 * calling on_finish so it runs once. Output at and above that layer still
 * drains before its callback runs. */
#define FIO___IO2_FINISH_SHIFT 9U
#if FIO_IO2_LAYERS_MAX > 0x7FFFFF
#error "IO2 layer count does not fit the graceful-close cursor"
#endif

/*
 * Protocol changes are FIFO commands, not per-connection pending state. They
 * execute outside callbacks. Replacement preserves unread input, detaches the
 * old top, and attaches the new one. It neither finishes the old protocol nor
 * waits for output already owned by lower layers.
 *
 * Attachment accepts every supplied layer as one structural operation, then
 * calls on_attach bottom-up with each layer's initial pdata. NULL callbacks
 * preserve that data. A close request cannot refuse or skip later attachments:
 * save every callback's pdata and finish the whole stack before invalidation,
 * unlinking or release of the reactor's open reference. No data dispatch runs
 * into uninitialized layers during attachment. TLS owns application selection
 * and plaintext ordering; the reactor has no pending-application state.
 *
 * Terminal close stops submissions and asks protocol 0 to cancel outstanding
 * operations. After callbacks and any structural attachment complete, it
 * releases the reactor's open reference.
 * Each queued task or submitted operation retains its own IO reference and
 * owns any packet it uses until actual completion. Cancellation does not make
 * referenced storage safe to free. Backend operation records belong to their
 * transport, not to this generic IO representation.
 *
 * Transport closure makes is_open false; retained queued work can still drain
 * input using fresh stack-local callback events. This differs from an abort,
 * which stops dispatch and discards pending data.
 * The default socket protocol closes on peer EOF instead of keeping the write
 * side open. Already queued input remains eligible to drain, unlike the input
 * stop requested explicitly by fio_io2_close.
 *
 * The last reference schedules final destruction on the reactor. It calls
 * on_close top-down, then destroys the environment, backlogs and IO storage.
 * on_detach is a protocol-replacement event, never a destruction callback.
 * Final callbacks cannot retain or resurrect the connection.
 */

/* *****************************************************************************
Reactor core state
***************************************************************************** */
/** Reactor state. Only stop, the task queue and environments are shared with
 * worker threads; connection dispatch runs on one reactor thread. */
static struct {
  FIO_ALIGN(FIO_CACHE_LINE_SIZE) fio_queue_s queue;
  fio_timer_queue_s timer;
  FIO_LIST_NODE runnable;
  FIO_LIST_NODE protocols;
  FIO_LIST_NODE listeners;
  FIO_LIST_NODE async;
  FIO_LIST_NODE pids;
  int64_t monotonic;
  int64_t wall_clock;
  /** Current reactor-wide settings. */
  fio_io2_settings_s settings;
  /** Reactor shutdown deadline for switching graceful close to abort. */
  int64_t shutdown_deadline;
  uintptr_t io_thread;
  fio_thread_pid_t root_pid;
  fio_thread_pid_t pid;
  uint32_t flags;
  uint32_t to_spawn;
  uint16_t workers;
  uint8_t is_worker;
  /** Prevents recursive peer queries. */
  uint8_t querying;
  /** Access through the atomic helpers. */
  volatile uint8_t stop;
  FIO_ALIGN(FIO_CACHE_LINE_SIZE) fio___io2_env_s env;
} FIO___IO2 = {
    .queue = FIO_QUEUE_STATIC_INIT(FIO___IO2.queue),
    .timer = FIO_TIMER_QUEUE_INIT,
    .runnable = FIO_LIST_INIT(FIO___IO2.runnable),
    .protocols = FIO_LIST_INIT(FIO___IO2.protocols),
    .listeners = FIO_LIST_INIT(FIO___IO2.listeners),
    .async = FIO_LIST_INIT(FIO___IO2.async),
    .pids = FIO_LIST_INIT(FIO___IO2.pids),
    .settings =
        {
            .read_size = FIO_IO2_READ_SIZE,
            .input_max = FIO_IO2_INPUT_MAX,
            .output_max = FIO_IO2_OUTPUT_MAX,
            .packets_max = FIO_IO2_PACKETS_MAX,
            .ready_limit = FIO_IO2_READY_LIMIT,
            .shutdown_timeout = FIO_IO2_SHUTDOWN_TIMEOUT,
            .timeout_max = FIO_IO2_TIMEOUT_MAX,
        },
    .stop = 1,
};

/** Consumes an IO reference on the reactor, outside active callbacks. Returns
 * 0 after final destruction, or -1 for NULL/a retained IO. The reactor keeps
 * its open reference until terminal close and completes all supplied
 * attachments before releasing it. Membership removed earlier must have been
 * reset to self-links.
 * Cleanup runs top-down, then env, packets and aligned storage. */
FIO_SFUNC int fio___io2_free(fio_io2_s *io) {
  if (!io || fio_atomic_add(&io->ref, (~(size_t)0)))
    return -1;
  FIO_LIST_REMOVE_RESET(&io->node);
  FIO_LIST_REMOVE_RESET(&io->runnable);
  for (size_t i = FIO_IO2_LAYERS_MAX; i--;) {
    fio_io2_protocol_s *p = io->protocols[i];
    if (!p)
      continue;
    if (p->reserved.protocols.next && p->reserved.ios.next &&
        FIO_LIST_IS_EMPTY(&p->reserved.ios))
      FIO_LIST_REMOVE_RESET(&p->reserved.protocols);
    break;
  }
  for (size_t i = FIO_IO2_LAYERS_MAX; i--;) {
    if (!io->protocols[i])
      continue;
    fio_io2_event_s event = {
        .io = io,
        .protocol = io->protocols[i],
        .pdata = io->layers[i].pdata,
        .udata = io->udata,
        .payload = {.fd = -1},
        .state =
            io->flags & (FIO_IO2_STATE_CLOSING | FIO_IO2_STATE_READ_CLOSED |
                         FIO_IO2_STATE_WRITE_CLOSED | FIO_IO2_STATE_SUSPENDED)};
    if (io->protocols[i]->on_close)
      io->protocols[i]->on_close(&event);
    io->layers[i].pdata = NULL;
    io->protocols[i] = NULL;
  }
  fio___io2_env_destroy(&io->env);
  for (size_t i = FIO_IO2_LAYERS_MAX; i--;) {
    fio___io2_packet_free(io->layers[i].in);
    while (!FIO_LIST_IS_EMPTY(&io->layers[i].out)) {
      fio___io2_packet_s *p;
      FIO_LIST_POP(fio___io2_packet_s, node, p, &io->layers[i].out);
      /* A retained packet must no longer refer to this IO's list sentinel. */
      p->node = (fio_list_node_s){0};
      fio___io2_packet_free(p);
    }
  }
  FIO_MEM_FREE_ALIGNED_(io, sizeof(*io));
  FIO_LEAK_COUNTER_ON_FREE(fio_io2_s);
  return 0;
}

FIO_SFUNC void fio___io2_free_task(void *io, void *null_) {
  fio___io2_free(io);
  (void)null_;
}

/** Consumes an owned reference through the reactor's FIFO/wakeup path. */
SFUNC void fio_io2_free(fio_io2_s *io) {
  if (io)
    fio_io2_defer(fio___io2_free_task, io, NULL);
}

SFUNC fio_io2_s *fio_io2_dup(fio_io2_s *io) { return fio___io2_dup(io); }

/* *****************************************************************************
Attachment
***************************************************************************** */

/* *****************************************************************************
Synchronous callback routes
***************************************************************************** */

/** Stack-local activation and routing bookkeeping. */
typedef struct fio___io2_frame_s {
  struct fio___io2_frame_s *prev;
  fio_io2_s *io;
  fio___io2_packet_s **source;
  fio_io2_write_args_s original;
  size_t layer;
  int writing;
  /** New input/output admitted while this attachment was busy. */
  uint8_t pending;
} fio___io2_frame_s;
static fio___io2_frame_s *fio___io2_current;

/** Distinguishes explicit abort from a transport EOF that can drain input. */
#define FIO___IO2_ABORTED ((uint32_t)16U)

FIO_SFUNC int fio___io2_event_deliver(fio_io2_event_s *, fio_io2_write_args_s);
FIO_SFUNC int fio___io2_event_write(fio_io2_event_s *, fio_io2_write_args_s);
FIO_SFUNC void fio___io2_drain(fio_io2_s *io);
FIO_SFUNC int fio___io2_route(fio_io2_s *, size_t, fio___io2_packet_s *, int);

/** Releases a transferred file descriptor, never a socket handle. */
FIO_SFUNC void fio___io2_file_close(intptr_t fd) { close((int)fd); }

/** Releases owned submission arguments. Borrowed sources never use this. */
FIO_SFUNC void fio___io2_args_destroy(fio_io2_write_args_s args) {
  if (args.buf) {
    if (args.dealloc)
      args.dealloc(args.buf);
  } else if (args.fd != -1 && !args.copy) {
    fio___io2_file_close(args.fd);
  }
}

/** Latches abort before calling the close integration boundary. */
FIO_SFUNC void fio___io2_route_abort(fio_io2_s *io) {
  if (!io)
    return;
  io->flags |= FIO___IO2_ABORTED;
  if (!(io->flags & FIO___IO2_TERMINAL))
    fio_io2_close_now(io);
}

/** Returns a non-owning packet view. */
FIO_SFUNC fio_io2_write_args_s
fio___io2_packet_view(fio___io2_packet_s *p) {
  fio_io2_write_args_s r = {.fd = -1};
  if (!p)
    return r;
  r.offset = p->offset;
  r.len = p->length;
  if (p->etype == FIO___IO2_PACKET_FILE)
    r.fd = p->file.fd;
  else
    r.buf = p->etype == FIO___IO2_PACKET_DATA ? p->buf : p->external.buf;
  return r;
}

/** Invokes one original event, retains the IO through nested close, saves
 * pdata and updates the caller's owned source. NULL source denotes lifecycle.
 * The source must be detached from its backlog before entering this function.
 * Returns input/output bits admitted while busy; retry after settling source. */
FIO_SFUNC uint8_t fio___io2_callback(fio_io2_s *io,
                                  size_t layer,
                                  fio___io2_packet_s **source,
                                  int writing,
                                  void (*fn)(fio_io2_event_s *)) {
  fio_io2_event_s event = {
      .io = io,
      .protocol = io->protocols[layer],
      .pdata = io->layers[layer].pdata,
      .udata = io->udata,
      .payload = fio___io2_packet_view(source ? *source : NULL),
      .deliver = fio___io2_event_deliver,
      .write = fio___io2_event_write,
      .state = io->flags & (FIO_IO2_STATE_CLOSING | FIO_IO2_STATE_READ_CLOSED |
                            FIO_IO2_STATE_WRITE_CLOSED | FIO_IO2_STATE_SUSPENDED)};
  fio___io2_frame_s frame = {.prev = fio___io2_current,
                             .io = io,
                             .source = source,
                             .original = event.payload,
                             .layer = layer,
                             .writing = writing};
  fio___io2_dup(io);
  fio___io2_current = &frame;
  fn(&event);
  io->layers[layer].pdata = event.pdata;
  if (source && *source) {
    (*source)->offset = (size_t)event.payload.offset;
    if (event.payload.buf)
      (*source)->offset +=
          (uintptr_t)event.payload.buf - (uintptr_t)frame.original.buf;
    (*source)->length = (size_t)event.payload.len;
  }
  fio___io2_current = frame.prev;
  /* The caller owns a protective reference until its detached packet settles. */
  fio___io2_free(io);
  return frame.pending;
}

/** Copies a memory range into one owned writable packet. */
FIO_SFUNC fio___io2_packet_s *fio___io2_memory_copy(fio_io2_write_args_s a) {
  if (a.offset > SIZE_MAX || a.len > SIZE_MAX - a.offset)
    return NULL;
  fio___io2_packet_s *p = fio___io2_packet_new((size_t)a.len);
  if (p) {
    p->length = (size_t)a.len;
    if (a.len)
      FIO_MEMCPY(p->buf, a.buf + (size_t)a.offset, (size_t)a.len);
  }
  return p;
}

/** Prepares external submissions; never reads file content or metadata. */
FIO_SFUNC fio___io2_packet_s *
fio___io2_prepare(fio_io2_write_args_s a) {
  fio___io2_packet_s *p = NULL;
  if (a.offset > SIZE_MAX || a.len > SIZE_MAX - a.offset ||
      (a.buf && a.copy && a.dealloc) ||
      (!a.buf && (a.dealloc || a.fd < -1 || a.fd > INT_MAX)) ||
      (!a.buf && a.fd == -1 && (a.offset || a.len)))
    goto done;
  if (a.buf && (!a.dealloc || a.copy)) {
    p = fio___io2_memory_copy(a);
    goto done;
  }
  p = fio___io2_packet_new(0);
  if (!p)
    goto done;
  p->offset = (size_t)a.offset;
  p->length = (size_t)a.len;
  if (a.buf) {
    p->etype = FIO___IO2_PACKET_EXTERNAL;
    p->external.buf = a.buf;
    p->external.dealloc = a.dealloc;
    return p;
  }
  if (a.fd != -1) {
    intptr_t fd = a.copy ? fio_file_dup((int)a.fd) : a.fd;
    if (fd == -1) {
      fio___io2_packet_free(p);
      p = NULL;
      goto done;
    }
    p->etype = FIO___IO2_PACKET_FILE;
    p->file.fd = fd;
    p->file.close = fio___io2_file_close;
    p->file.validated = 0;
    return p;
  }
done:
  fio___io2_args_destroy(a);
  return p;
}

/** Merges owned input in arrival order, without moving any live callback view.
 * Always allocates separately; allocator hooks need not support realloc. */
FIO_SFUNC int fio___io2_input_merge(fio___io2_packet_s **dest,
                                     fio___io2_packet_s *p,
                                     int prepend) {
  fio___io2_packet_s *old = *dest;
  if (!old) {
    *dest = p;
    return 0;
  }
  if (p->length > SIZE_MAX - old->length)
    return -1;
  fio___io2_packet_s *merged = fio___io2_packet_new(old->length + p->length);
  if (!merged)
    return -1;
  fio_io2_write_args_s a = fio___io2_packet_view(prepend ? p : old);
  fio_io2_write_args_s b = fio___io2_packet_view(prepend ? old : p);
  FIO_MEMCPY(merged->buf, a.buf + a.offset, (size_t)a.len);
  FIO_MEMCPY(merged->buf + a.len, b.buf + b.offset, (size_t)b.len);
  merged->length = (size_t)(a.len + b.len);
  *dest = merged;
  fio___io2_packet_free(old);
  fio___io2_packet_free(p);
  return 0;
}

/** An attachment cannot re-enter itself, including across directions. */
FIO_SFUNC int fio___io2_busy(fio_io2_s *io, size_t layer) {
  for (fio___io2_frame_s *f = fio___io2_current; f; f = f->prev)
    if (f->io == io && f->layer == layer)
      return 1;
  return 0;
}

/** File work owns a reference to the queued packet and to the IO. */
typedef struct {
  fio_io2_s *io;
  fio___io2_packet_s *file;
  fio___io2_packet_s *block;
  size_t layer;
  int materialize;
  int failed;
} fio___io2_file_work_s;
/** Integration boundary: enqueue on a real worker, never the reactor. Return
 * zero only after taking the task; failure leaves task ownership with caller.
 * The reactor lifecycle owns workers and must join/drain before fork or exit. */
FIO_SFUNC int fio___io2_file_submit(void (*task)(void *, void *), void *arg);

#if FIO_OS_WIN
/** Windows transport integration: exact read using independent positional IO;
 * must not alter the shared descriptor cursor. Zero success, nonzero failure. */
FIO_SFUNC int fio___io2_file_read_at(int fd, void *buf, size_t len, size_t at);
#endif

FIO_SFUNC void fio___io2_file_done(void *, void *);

/** Validates the exact file range and optionally loads one bounded block. */
FIO_SFUNC void fio___io2_file_work(void *arg, void *unused) {
  fio___io2_file_work_s *w = arg;
  fio___io2_packet_s *p = w->file;
  struct stat st;
  uint64_t end = (uint64_t)p->offset + p->length;
  off_t at = (off_t)p->offset;
  if (at < 0 || (uint64_t)at != p->offset ||
      (off_t)end < 0 || (uint64_t)(off_t)end != end ||
      fstat((int)p->file.fd, &st) || st.st_size < 0 ||
      (uint64_t)st.st_size < end) {
    w->failed = 1;
  } else if (w->materialize) {
    w->block->length = w->block->data.capa;
    if (w->block->length > p->length)
      w->block->length = p->length;
    /* The requested length is stored in offset until the worker runs; the
     * allocator may round capacity above the configured read size. */
    if (w->block->length > w->block->offset)
      w->block->length = w->block->offset;
    w->block->offset = 0;
#if FIO_OS_WIN
    w->failed = fio___io2_file_read_at((int)p->file.fd,
                                      w->block->buf,
                                      w->block->length,
                                      p->offset);
#else
    size_t read = 0;
    while (read < w->block->length) {
      ssize_t n = pread((int)p->file.fd,
                        w->block->buf + read,
                        w->block->length - read,
                        at + (off_t)read);
      if (n > 0) {
        read += (size_t)n;
      } else if (n != -1 || errno != EINTR) {
        w->failed = 1;
        break;
      }
    }
#endif
  }
  fio_io2_defer(fio___io2_file_done, w, NULL);
  (void)unused;
}

/** Starts file work without falling back to reactor-thread file IO. */
FIO_SFUNC int fio___io2_file_start(fio_io2_s *io,
                                   size_t layer,
                                   fio___io2_packet_s *p,
                                   int materialize) {
  fio___io2_file_work_s *w = FIO_MEM_REALLOC_(NULL, 0, sizeof(*w), 0);
  if (!w)
    return -1;
  *w = (fio___io2_file_work_s){.io = io,
                               .file = p,
                               .layer = layer,
                               .materialize = materialize};
  if (materialize) {
    size_t len = p->length;
    if (len > FIO___IO2.settings.read_size)
      len = FIO___IO2.settings.read_size;
    w->block = fio___io2_packet_new(len);
    if (!w->block)
      goto failed;
    w->block->offset = len;
  }
  p->file.validated = 2;
  fio___io2_dup(io);
  fio___io2_packet_dup(p);
  if (!fio___io2_file_submit(fio___io2_file_work, w))
    return 0;
  p->file.validated = 0;
  fio___io2_packet_free(p);
  fio___io2_free(io);
failed:
  fio___io2_packet_free(w->block);
  FIO_MEM_FREE_(w, sizeof(*w));
  return -1;
}

/** Removes already consumed bytes from pending-output accounting. */
FIO_SFUNC void fio___io2_pending_sub(fio_io2_s *io, size_t n) {
  if (n <= io->pending) {
    size_t before = io->pending;
    io->pending -= n;
    if (before > FIO___IO2.settings.ready_limit &&
        io->pending <= FIO___IO2.settings.ready_limit)
      io->flags |= FIO___IO2_READY_PENDING;
  }
}

/** Prepends with a stable head pointer (list macros evaluate head repeatedly). */
FIO_SFUNC void fio___io2_output_prepend(fio_list_node_s *head,
                                         fio_list_node_s *node) {
  fio_list_node_s *first = head->next;
  FIO_LIST_PUSH(first, node);
}

/** Drains one layer until it stalls, closes or waits for file work. */
FIO_SFUNC int fio___io2_layer_drain(fio_io2_s *io, size_t layer, int writing) {
  int input_progress = 0;
  if (fio___io2_busy(io, layer) ||
      ((io->flags & FIO___IO2_ATTACHING) && layer >= io->attached))
    return input_progress;
  fio_io2_protocol_s *protocol = io->protocols[layer];
  if (!protocol)
    return input_progress;
  for (;;) {
    if (io->flags & (FIO___IO2_ABORTED | FIO___IO2_ABORT_PENDING))
      return input_progress;
    if (writing && (io->flags & FIO_IO2_STATE_WRITE_CLOSED))
      return input_progress;
    if (!writing &&
        ((io->flags & FIO_IO2_STATE_CLOSING) ||
         ((io->flags & FIO_IO2_STATE_SUSPENDED) &&
          (layer + 1 == FIO_IO2_LAYERS_MAX || !io->protocols[layer + 1]))))
      return input_progress;
    fio___io2_packet_s *p = NULL;
    if (writing) {
      if (FIO_LIST_IS_EMPTY(&io->layers[layer].out))
        return input_progress;
      p = FIO_PTR_FROM_FIELD(fio___io2_packet_s, node,
                            io->layers[layer].out.next);
      if (p->etype == FIO___IO2_PACKET_FILE && p->file.validated == 2)
        return input_progress;
      if (p->etype == FIO___IO2_PACKET_FILE &&
          (!p->file.validated ||
           (p->length && protocol->on_write && !protocol->accepts_files))) {
        if (fio___io2_file_start(io, layer, p,
                                p->length && protocol->on_write && !protocol->accepts_files))
          fio___io2_route_abort(io);
        return input_progress;
      }
      FIO_LIST_REMOVE(&p->node);
      p->node = (fio_list_node_s){0};
      if (!p->length) {
        fio___io2_packet_free(p);
        continue;
      }
    } else {
      p = io->layers[layer].in;
      io->layers[layer].in = NULL;
      if (!p)
        return input_progress;
      if (layer + 1 < FIO_IO2_LAYERS_MAX && io->protocols[layer + 1] &&
          io->layers[layer + 1].in &&
          io->layers[layer + 1].in->length >= FIO___IO2.settings.input_max) {
        io->layers[layer].in = p;
        return input_progress;
      }
    }
    size_t before = p->length;
    void (*fn)(fio_io2_event_s *) = writing ? protocol->on_write : protocol->on_data;
    uint8_t pending = 0;
    if (fn) {
      pending = fio___io2_callback(io, layer, &p, writing, fn);
    } else {
      size_t next = writing ? layer - 1 : layer + 1;
      if ((writing && layer) ||
          (!writing && next < FIO_IO2_LAYERS_MAX && io->protocols[next])) {
        if (writing)
          fio___io2_pending_sub(io, before);
        fio___io2_packet_s *forward = p;
        p = NULL;
        (void)fio___io2_route(io, next, forward, writing);
      } else {
        p->offset += p->length;
        p->length = 0;
      }
    }
    size_t remaining = p ? p->length : 0;
    input_progress |= !writing && remaining < before;
    if (writing && p)
      fio___io2_pending_sub(io, before - remaining);
    if (!p) {
      if (pending & (uint8_t)(1U << !writing))
        input_progress |= fio___io2_layer_drain(io, layer, !writing);
      if (!writing && layer && before >= FIO___IO2.settings.input_max &&
          (!io->layers[layer].in ||
           io->layers[layer].in->length < FIO___IO2.settings.input_max))
        input_progress |= fio___io2_layer_drain(io, layer - 1, 0);
      continue;
    }
    if (!remaining || (io->flags & FIO___IO2_ABORTED)) {
      if (writing && remaining)
        fio___io2_pending_sub(io, remaining);
      fio___io2_packet_free(p);
    } else if (writing) {
      fio___io2_output_prepend(&io->layers[layer].out, &p->node);
    } else if (fio___io2_input_merge(&io->layers[layer].in, p, 1)) {
      fio___io2_packet_free(p);
      fio___io2_route_abort(io);
      return input_progress;
    }
    /* The source is settled before running work deferred by this activation.
     * Retry only directions that received new work while they were busy. */
    if (pending & (uint8_t)(1U << !writing))
      input_progress |= fio___io2_layer_drain(io, layer, !writing);
    if (!writing && layer && before >= FIO___IO2.settings.input_max &&
        (!io->layers[layer].in ||
         io->layers[layer].in->length < FIO___IO2.settings.input_max))
      input_progress |= fio___io2_layer_drain(io, layer - 1, 0);
    if (remaining == before && !(pending & (uint8_t)(1U << writing)))
      return input_progress;
  }
}

/** Retry backlogs after an activation or an explicit protocol resume. */
FIO_SFUNC void fio___io2_drain(fio_io2_s *io) {
  fio___io2_dup(io);
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX && io->protocols[i]; ++i) {
    (void)fio___io2_layer_drain(io, i, 0);
    (void)fio___io2_layer_drain(io, i, 1);
  }
  fio___io2_free(io);
}

/** Consumes an owned packet and accepts it into an ordered destination. */
FIO_SFUNC int fio___io2_route(fio_io2_s *io,
                              size_t layer,
                              fio___io2_packet_s *p,
                              int writing) {
  if (!p)
    return -1;
  if (!io || layer >= FIO_IO2_LAYERS_MAX || !io->protocols[layer] ||
      (io->flags & FIO___IO2_ABORTED) ||
      (writing && (io->flags & FIO_IO2_STATE_WRITE_CLOSED))) {
    fio___io2_packet_free(p);
    return -1;
  }
  if (!p->length && p->etype != FIO___IO2_PACKET_FILE) {
    fio___io2_packet_free(p);
    return 0;
  }
  if (writing) {
    if (p->length > SIZE_MAX - io->pending)
      goto failed;
    io->pending += p->length;
    FIO_LIST_PUSH(&io->layers[layer].out, &p->node);
  } else if (p->etype == FIO___IO2_PACKET_FILE ||
             fio___io2_input_merge(&io->layers[layer].in, p, 0)) {
    goto failed;
  }
  for (fio___io2_frame_s *f = fio___io2_current; f; f = f->prev) {
    if (f->io == io && f->layer == layer) {
      f->pending |= (uint8_t)(1U << writing);
      break;
    }
  }
  fio___io2_dup(io);
  (void)fio___io2_layer_drain(io, layer, writing);
  fio___io2_free(io);
  return 0;
failed:
  fio___io2_packet_free(p);
  fio___io2_route_abort(io);
  return -1;
}

/** Commits worker results on the reactor, never touching a removed queue node. */
FIO_SFUNC void fio___io2_file_done(void *arg, void *unused) {
  fio___io2_file_work_s *w = arg;
  fio_io2_s *io = w->io;
  fio___io2_packet_s *p = w->file;
  p->file.validated = 0;
  if (w->failed) {
    fio___io2_route_abort(io);
  } else if (!(io->flags & (FIO___IO2_ABORTED | FIO_IO2_STATE_WRITE_CLOSED)) &&
             p->node.next) {
    p->file.validated = 1;
    if (w->block) {
      fio___io2_packet_s *b = w->block;
      p->offset += b->length;
      p->length -= b->length;
      fio___io2_output_prepend(&io->layers[w->layer].out, &b->node);
      w->block = NULL;
      if (!p->length) {
        FIO_LIST_REMOVE(&p->node);
        p->node = (fio_list_node_s){0};
        fio___io2_packet_free(p); /* queue ownership */
      }
    }
    (void)fio___io2_layer_drain(io, w->layer, 1);
  }
  fio___io2_packet_free(w->block);
  fio___io2_packet_free(p); /* worker ownership */
  FIO_MEM_FREE_(w, sizeof(*w));
  fio___io2_free(io);
  (void)unused;
}

/** Routes one callback submission, transferring or copying its borrowed source. */
FIO_SFUNC int fio___io2_event_route(fio_io2_event_s *event,
                                    fio_io2_write_args_s args,
                                    int writing) {
  fio___io2_frame_s *f = fio___io2_current;
  /* Identify ownership only; callbacks guarantee valid source ranges. Include
   * interior memory pointers because consumption may advance payload.buf. */
  int borrowed = f->source &&
      ((!args.buf && f->original.fd != -1 && args.fd == f->original.fd) ||
       (args.buf && f->original.buf &&
        (uintptr_t)args.buf >= (uintptr_t)f->original.buf &&
        (uintptr_t)args.buf - (uintptr_t)f->original.buf <=
            f->original.offset + f->original.len));
  fio_io2_s *io = event->io;
  fio___io2_packet_s *p = NULL;
  size_t dest = writing ? f->layer - 1 : f->layer + 1;
  if ((writing && !f->layer) || dest >= FIO_IO2_LAYERS_MAX ||
      !io->protocols[dest]) {
    /* An empty lifecycle emission is harmless at either end of the stack. */
    if (!args.len) {
      if (!borrowed)
        fio___io2_args_destroy(args);
      return 0;
    }
    goto rejected;
  }
  if (io->flags & FIO___IO2_ABORTED ||
      (writing && (io->flags & FIO_IO2_STATE_WRITE_CLOSED)))
    goto rejected;
  if (borrowed) {
    if (!event->payload.len && writing == f->writing && !args.copy) {
      p = *f->source;
      *f->source = NULL;
      p->offset = (size_t)args.offset;
      if (args.buf)
        p->offset += (uintptr_t)args.buf - (uintptr_t)f->original.buf;
      p->length = (size_t)args.len;
      if (writing)
        fio___io2_pending_sub(io, (size_t)f->original.len);
    } else if (args.buf) {
      p = fio___io2_memory_copy(args);
    } else {
      args.copy = 1;
      p = fio___io2_prepare(args);
    }
  } else {
    p = fio___io2_prepare(args);
  }
  if (!p) {
    fio___io2_route_abort(io);
    return -1;
  }
  return fio___io2_route(io, dest, p, writing);
rejected:
  if (!borrowed)
    fio___io2_args_destroy(args);
  return -1;
}

FIO_SFUNC int fio___io2_event_deliver(fio_io2_event_s *event,
                                      fio_io2_write_args_s args) {
  return fio___io2_event_route(event, args, 0);
}
FIO_SFUNC int fio___io2_event_write(fio_io2_event_s *event,
                                    fio_io2_write_args_s args) {
  return fio___io2_event_route(event, args, 1);
}

/** Checks the whole array without callbacks, allocation or shared mutation. */
FIO_SFUNC int fio___io2_attach_validate(const fio_io2_attach_args_s *args) {
  int ended = 0;
  if (!args->protocols[0].protocol)
    return -1;
  for (size_t i = 0; i < FIO_IO2_LAYERS_MAX; ++i) {
    if (!args->protocols[i].protocol) {
      ended = 1;
      if (args->protocols[i].pdata)
        return -1;
      continue;
    }
    if (ended)
      return -1;
    for (size_t j = 0; j < i; ++j)
      if (args->protocols[i].protocol == args->protocols[j].protocol)
        return -1;
  }
  return 0;
}

/** Consumes rejected entries on the reactor even if the stack is malformed.
 * Each entry owns its own data; repeated definitions still get one close per
 * entry. No IO allocation is needed for failure cleanup. */
FIO_SFUNC void fio___io2_attach_reject(fio_io2_attach_args_s args) {
  for (size_t i = FIO_IO2_LAYERS_MAX; i--;) {
    fio_io2_protocol_s *p = args.protocols[i].protocol;
    if (!p || !p->on_close)
      continue;
    fio_io2_event_s event = {.protocol = p,
                             .pdata = args.protocols[i].pdata,
                             .udata = args.udata,
                             .payload = {.fd = -1}};
    p->on_close(&event);
  }
}

int fio_io2_attach_unsafe___(void); /* IDE Marker */
/** Accepts a stack as one structural operation on the reactor thread. A
 * temporary reference survives callbacks and close_now's open-ref release;
 * its queued release preserves a borrowed result after an attachment abort. */
SFUNC fio_io2_s *fio_io2_attach_unsafe FIO_NOOP(fio_io2_attach_args_s args) {
  if (fio___io2_attach_validate(&args)) {
    fio___io2_attach_reject(args);
    return NULL;
  }
  fio_io2_s *io = fio___io2_new();
  if (!io) {
    fio___io2_attach_reject(args);
    return NULL;
  }
  size_t count = 0;
  while (count < FIO_IO2_LAYERS_MAX && args.protocols[count].protocol)
    ++count;
  io->udata = args.udata;
  io->active = fio_io2_last_tick();
  io->flags = FIO___IO2_ATTACHING;
  for (size_t i = 0; i < count; ++i) {
    fio_io2_protocol_s *p = args.protocols[i].protocol;
    io->protocols[i] = p;
    io->layers[i].pdata = args.protocols[i].pdata;
    if (!p->reserved.ios.next) {
      p->reserved.ios = FIO_LIST_INIT(p->reserved.ios);
      p->reserved.protocols = FIO_LIST_INIT(p->reserved.protocols);
    }
  }
  fio_io2_protocol_s *top = io->protocols[count - 1];
  if (top->reserved.protocols.next == &top->reserved.protocols)
    FIO_LIST_PUSH(&FIO___IO2.protocols, &top->reserved.protocols);
  FIO_LIST_PUSH(&top->reserved.ios, &io->node);
  fio___io2_dup(io);
  for (size_t i = 0; i < count; ++i) {
    fio_io2_protocol_s *p = io->protocols[i];
    if (!p->on_attach) {
      io->attached = i + 1;
      fio___io2_drain(io);
      continue;
    }
    fio___io2_callback(io, i, NULL, 0, p->on_attach);
    io->attached = i + 1;
    fio___io2_drain(io);
  }
  uint32_t abort_pending = io->flags & FIO___IO2_ABORT_PENDING;
  io->flags &= ~(FIO___IO2_ATTACHING | FIO___IO2_ABORT_PENDING);
  if (abort_pending) {
    fio_io2_close_now(io);
    fio_io2_free(io);
  } else {
    fio___io2_free(io); /* the reactor still owns its open reference */
  }
  return io;
}

/** Owns the copied arguments until synchronous attach or rejection completes.
 * Reactor stop/fork handling must execute owned tasks once, never drop them or
 * replay them in both parent and child. */
FIO_SFUNC void fio___io2_attach_task(void *args_, void *null_) {
  fio_io2_attach_args_s *args = (fio_io2_attach_args_s *)args_;
  (void)(fio_io2_attach_unsafe)(*args);
  FIO_MEM_FREE_(args, sizeof(*args));
  (void)null_;
}

int fio_io2_attach___(void); /* IDE Marker */
/** Validation reads only the submitted value. Even invalid submissions queue
 * their owned arguments so no protocol cleanup runs on a submitting worker. */
SFUNC int fio_io2_attach FIO_NOOP(fio_io2_attach_args_s args) {
  int status = fio___io2_attach_validate(&args);
  fio_io2_attach_args_s *copy = FIO_MEM_REALLOC_(NULL, 0, sizeof(*copy), 0);
  FIO_ASSERT_ALLOC(copy);
  *copy = args;
  fio_io2_defer(fio___io2_attach_task, copy, NULL);
  return status;
}

/* Native reactor/start/stop/fork and global-env exit cleanup remain
 * unimplemented. */

/* *****************************************************************************
Runtime settings (reactor thread only)
***************************************************************************** */

/** Validates a complete candidate before any runtime setting changes. */
FIO_IFUNC int fio___io2_settings_validate(const fio_io2_settings_s *s) {
  return (!s->read_size || !s->input_max || !s->output_max || !s->packets_max ||
          !s->timeout_max || !s->shutdown_timeout ||
          s->restart_signal < 0 || s->read_size > s->input_max ||
          s->ready_limit >= s->output_max)
             ? -1
             : 0;
}

SFUNC fio_io2_settings_s fio_io2_settings FIO_NOOP(fio_io2_settings_s args) {
  fio_io2_settings_s next = FIO___IO2.settings;
#define FIO___IO2_SETTING_MERGE(field)                                         \
  if (args.field)                                                              \
  next.field = args.field
  FIO___IO2_SETTING_MERGE(sockets);
  FIO___IO2_SETTING_MERGE(files);
  FIO___IO2_SETTING_MERGE(tls);
  FIO___IO2_SETTING_MERGE(read_size);
  FIO___IO2_SETTING_MERGE(input_max);
  FIO___IO2_SETTING_MERGE(output_max);
  FIO___IO2_SETTING_MERGE(packets_max);
  FIO___IO2_SETTING_MERGE(ready_limit);
  FIO___IO2_SETTING_MERGE(timeout_max);
  FIO___IO2_SETTING_MERGE(shutdown_timeout);
  FIO___IO2_SETTING_MERGE(restart_signal);
#undef FIO___IO2_SETTING_MERGE
  if (fio___io2_settings_validate(&next))
    return (fio_io2_settings_s){0};
  FIO___IO2.settings = next;
  return next;
}

/* *****************************************************************************
Clock updates
***************************************************************************** */

FIO_IFUNC void fio___io2_tick(void *ignr_, void *ignr2_) {
  FIO___IO2.monotonic = fio_time_milli();
  FIO___IO2.wall_clock = fio_time2milli(fio_time_real());
  (void)ignr_, (void)ignr2_;
}

/* *****************************************************************************
Reactor core startup state
***************************************************************************** */

FIO_IFUNC void fio___io2_init(void) {
  FIO___IO2.root_pid = FIO___IO2.pid = fio_thread_getpid();
  fio___io2_tick(NULL, NULL);
}

FIO_CONSTRUCTOR(fio___io2_initialize) {
  FIO_ASSERT(!fio___io2_settings_validate(&FIO___IO2.settings),
             "Invalid IO2 default settings");
  fio___io2_init();
}

/* *****************************************************************************
`env` public API
***************************************************************************** */

int fio_io2_env_get___(void); /* IDE Mark */
/** Returns borrowed named data from the IO, or the global environment for NULL.
 */
SFUNC void *fio_io2_env_get FIO_NOOP(fio_io2_s *io, fio_io2_env_get_args_s a) {
  fio___io2_env_s *env = &FIO___IO2.env;
  if (io)
    env = &io->env;
  return fio___io2_env_get(env, a);
}

int fio_io2_env_set___(void); /* IDE Mark */
/** Stores owned named data on the IO, or in the global environment for NULL. */
SFUNC void fio_io2_env_set FIO_NOOP(fio_io2_s *io, fio_io2_env_set_args_s a) {
  fio___io2_env_s *env = &FIO___IO2.env;
  if (io)
    env = &io->env;
  fio___io2_env_set(env, a);
}

int fio_io2_env_unset___(void); /* IDE Mark */
/** Removes named data without calling on_close. Returns 0 on success, -1 if
 * absent. A NULL IO selects the global environment. */
SFUNC int fio_io2_env_unset FIO_NOOP(fio_io2_s *io, fio_io2_env_get_args_s a) {
  fio___io2_env_s *env = &FIO___IO2.env;
  if (io)
    env = &io->env;
  return fio___io2_env_unset(env, a);
}

int fio_io2_env_remove___(void); /* IDE Mark */
/** Removes named data and calls on_close. Returns 0 on success, -1 if absent.
 * A NULL IO selects the global environment. */
SFUNC int fio_io2_env_remove FIO_NOOP(fio_io2_s *io, fio_io2_env_get_args_s a) {
  fio___io2_env_s *env = &FIO___IO2.env;
  if (io)
    env = &io->env;
  return fio___io2_env_remove(env, a);
}

/* *****************************************************************************
The IO Reactor's State
***************************************************************************** */

/** Returns true while the reactor is running, or 0 when stopping or stopped. */
SFUNC int fio_io2_is_running(void) {
  uint8_t stop;
  fio_atomic_load(stop, &FIO___IO2.stop);
  return !stop;
}

/** Returns true if the current process is the IO reactor's master process. */
SFUNC int fio_io2_is_master(void) {
  return FIO___IO2.root_pid == FIO___IO2.pid;
}

/** Returns true if the current process is an IO reactor's worker process. */
SFUNC int fio_io2_is_worker(void) { return FIO___IO2.is_worker; }

/** Returns the current process ID. */
SFUNC int fio_io2_pid(void) { return (int)FIO___IO2.pid; }

/** Returns the root / master process id. */
SFUNC int fio_io2_root_pid(void) { return (int)FIO___IO2.root_pid; }

/** Returns the last millisecond when the IO reactor processed completions.
 *
 * While the reactor is stopped, returns the current (monotonic) time. */
SFUNC int64_t fio_io2_last_tick(void) {
  return fio_io2_is_running() ? FIO___IO2.monotonic
                              : (FIO___IO2.monotonic = fio_time_milli());
}

/** Returns a cached real-time (wall-clock) timestamp in milliseconds,
 * updated each IO tick alongside `fio_io2_last_tick`. While the reactor is
 * stopped, returns the current time. */
SFUNC int64_t fio_io2_last_tick_time(void) {
  return fio_io2_is_running()
             ? FIO___IO2.wall_clock
             : (FIO___IO2.wall_clock = fio_time2milli(fio_time_real()));
}

/* *****************************************************************************
`fio_io2_workers`
***************************************************************************** */

/** Resolves the requested worker count, including negative CPU-based scaling.
 */
SFUNC uint16_t fio_io2_workers(int workers) {
  if (workers < 0) {
    long cores = -1;
#ifdef _SC_NPROCESSORS_ONLN
    cores = sysconf(_SC_NPROCESSORS_ONLN);
#endif /* _SC_NPROCESSORS_ONLN */
    if (cores == -1L) {
      cores = 8;
      FIO_LOG_WARNING("fio_io2_workers called with negative value for worker "
                      "count, but auto-detect failed, assuming %ld CPU cores",
                      cores);
    }
    workers = (int)(cores / (0 - (int64_t)workers)); /* INT_MIN safe */
    workers += !workers;
  }
  if (workers > 0x0FFF)
    workers = 0x0FFF;
  return (uint16_t)workers;
}

/* *****************************************************************************
Async public API
***************************************************************************** */

/** Registers an async queue once and preserves its tasks and timers on
 * reattach. Timer-only registrations do not start worker threads. */
FIO_IFUNC void fio___io2_async_init(fio_io2_async_s *q) {
  if (!q->node.next) {
    *q = (fio_io2_async_s){
        .q = &FIO___IO2.queue,
        .queue = FIO_QUEUE_STATIC_INIT(q->queue),
        .timers = FIO_TIMER_QUEUE_INIT,
        .node = FIO_LIST_INIT(q->node),
    };
    FIO_LIST_PUSH(&FIO___IO2.async, &q->node);
  }
}

SFUNC void fio_io2_async_attach(fio_io2_async_s *q, int threads) {
  if (!q)
    return;
  fio___io2_async_init(q);
  if (!threads)
    threads = 1;
  if (threads > 4096)
    threads = 4096;
  if (threads > 0)
    q->count = threads;
  else
    q->count = fio_io2_workers(threads);
  (void)fio_queue_workers_stop(&q->queue);
  if (!fio_io2_is_running()) {
    q->q = &FIO___IO2.queue;
  } else {
    if (!fio_queue_workers_add(&q->queue, q->count)) {
      q->q = &q->queue;
    } else {
      q->q = &FIO___IO2.queue;
      (void)fio_queue_workers_stop(
          &q->queue); /* partial creation is possible */
      FIO_LOG_ERROR("IO2 Async Queue couldn't spawn threads; using IO queue");
      fio_queue_perform_all(&q->queue);
    }
  }
}

/** Schedules a timer bound task for the async queue (`fio_timer_schedule`). */
SFUNC void fio_io2_async_every FIO_NOOP(fio_io2_async_s *q,
                                        fio_timer_schedule_args_s args) {
  if (q)
    fio___io2_async_init(q);
  fio_timer_schedule FIO_NOOP(q ? &q->timers : NULL, args);
}

/* *****************************************************************************
TLS Context Type and Helpers
***************************************************************************** */

typedef struct {
  fio_keystr_s nm;
  void (*fn)(fio_io2_s *);
} fio___io2_tls_alpn_s;

typedef struct {
  fio_keystr_s nm;
  fio_keystr_s public_cert_file;
  fio_keystr_s private_key_file;
  fio_keystr_s pk_password;
} fio___io2_tls_cert_s;

typedef struct {
  fio_keystr_s nm;
} fio___io2_tls_trust_s;

#define FIO___IO2_ALPN_HASH(o)   ((uint16_t)fio_keystr_hash(o->nm))
#define FIO___IO2_ALPN_CMP(a, b) fio_keystr_is_eq(a->nm, b->nm)
#define FIO___IO2_ALPN_VALID(o)  fio_keystr_buf(&o->nm).len

FIO_TYPEDEF_IMAP_ARRAY(fio___io2_tls_alpn_map,
                       fio___io2_tls_alpn_s,
                       uint16_t,
                       FIO___IO2_ALPN_HASH,
                       FIO___IO2_ALPN_CMP,
                       FIO___IO2_ALPN_VALID)
FIO_TYPEDEF_IMAP_ARRAY(fio___io2_tls_trust_map,
                       fio___io2_tls_trust_s,
                       uint16_t,
                       FIO___IO2_ALPN_HASH,
                       FIO___IO2_ALPN_CMP,
                       FIO___IO2_ALPN_VALID)
FIO_TYPEDEF_IMAP_ARRAY(fio___io2_tls_cert_map,
                       fio___io2_tls_cert_s,
                       uint16_t,
                       FIO___IO2_ALPN_HASH,
                       FIO___IO2_ALPN_CMP,
                       FIO_IMAP_ALWAYS_VALID)

#undef FIO___IO2_ALPN_HASH
#undef FIO___IO2_ALPN_CMP
#undef FIO___IO2_ALPN_VALID

struct fio_io2_tls_s {
  fio___io2_env_s env;
  fio___io2_tls_cert_map_s cert;
  fio___io2_tls_alpn_map_s alpn;
  fio___io2_tls_trust_map_s trust;
  /** Client's expected server name: verified, and sent as SNI unless it is an
   * IP literal (empty = no SNI / no host name check). */
  fio_keystr_s sni;
  uint8_t trust_sys; /** Set to 1 if system certificate registry is trusted */
  /** Set to 1 if a requested trust entry couldn't be added (fail closed). */
  uint8_t trust_failed;
};

/** Destroys a key string that may hold a secret, wiping owned copies. */
FIO_IFUNC void fio___io2_tls_keystr_destroy_secret(fio_keystr_s *k) {
  if (!k->info && k->buf) /* owned heap copy (const / tmp have info 0xFF) */
    fio_secure_zero((void *)k->buf, k->len);
  fio_keystr_destroy(k, FIO_STRING_FREE_KEY);
  fio_secure_zero(k, sizeof(*k)); /* embedded (short) strings */
}

#define FIO___RECURSIVE_INCLUDE 1
#define FIO_REF_NAME            fio_io2_tls
#define FIO_REF_INIT(tls)       ((tls) = (fio_io2_tls_s){0})
#define FIO_REF_DESTROY(tls)                                                   \
  do {                                                                         \
    fio___io2_env_destroy(&tls.env);                                           \
    FIO_IMAP_EACH(fio___io2_tls_alpn_map, &tls.alpn, i) {                      \
      fio_keystr_destroy(&tls.alpn.ary[i].nm, FIO_STRING_FREE_KEY);            \
    }                                                                          \
    FIO_IMAP_EACH(fio___io2_tls_trust_map, &tls.trust, i) {                    \
      fio_keystr_destroy(&tls.trust.ary[i].nm, FIO_STRING_FREE_KEY);           \
    }                                                                          \
    FIO_IMAP_EACH(fio___io2_tls_cert_map, &tls.cert, i) {                      \
      fio_keystr_destroy(&tls.cert.ary[i].nm, FIO_STRING_FREE_KEY);            \
      fio_keystr_destroy(&tls.cert.ary[i].public_cert_file,                    \
                         FIO_STRING_FREE_KEY);                                 \
      fio_keystr_destroy(&tls.cert.ary[i].private_key_file,                    \
                         FIO_STRING_FREE_KEY);                                 \
      fio___io2_tls_keystr_destroy_secret(&tls.cert.ary[i].pk_password);       \
    }                                                                          \
    fio_keystr_destroy(&tls.sni, FIO_STRING_FREE_KEY);                         \
    fio___io2_tls_alpn_map_destroy(&tls.alpn);                                 \
    fio___io2_tls_trust_map_destroy(&tls.trust);                               \
    fio___io2_tls_cert_map_destroy(&tls.cert);                                 \
  } while (0)
#include FIO_INCLUDE_FILE
#undef FIO___RECURSIVE_INCLUDE

/** Performs a `new` operation, returning a new `fio_io2_tls_s` context. */
SFUNC fio_io2_tls_s *fio_io2_tls_new(void) {
  fio_io2_tls_s *r = fio_io2_tls_new2();
  FIO_ASSERT_ALLOC(r);
  *r = (fio_io2_tls_s){.trust_sys = 0};
  return r;
}

/** Performs a `dup` operation, increasing the object's reference count. */
SFUNC fio_io2_tls_s *fio_io2_tls_dup(fio_io2_tls_s *tls) {
  return fio_io2_tls_dup2(tls);
}

/** Performs a `free` operation, reducing the reference count and freeing. */
SFUNC void fio_io2_tls_free(fio_io2_tls_s *tls) {
  if (!tls)
    return;
  fio_io2_tls_free2(tls);
}

/** Takes a parsed URL and optional TLS target and returns a TLS if needed. */
SFUNC fio_io2_tls_s *fio_io2_tls_from_url(fio_io2_tls_s *tls, fio_url_s url) {
  /* test for TLS info in URL */
  fio_url_tls_info_s tls_info = fio_url_is_tls(url);
  if (!tls_info.tls)
    return tls;

  if (!tls && tls_info.tls)
    tls = fio_io2_tls_new();

  if (tls_info.key.buf && tls_info.cert.buf) {
    const char *tmp = NULL;
    FIO_STR_INFO_TMP_VAR(host_tmp, 512);
    FIO_STR_INFO_TMP_VAR(key_tmp, 128);
    FIO_STR_INFO_TMP_VAR(cert_tmp, 128);
    FIO_STR_INFO_TMP_VAR(pass_tmp, 128);
    if (url.host.len < 512 && url.host.buf)
      fio_string_write(&host_tmp, NULL, url.host.buf, url.host.len);
    else
      host_tmp.buf = NULL;

    if (tls_info.key.len < 124 && tls_info.cert.len < 124 &&
        tls_info.pass.len < 124) {
      fio_string_write(&key_tmp, NULL, tls_info.key.buf, tls_info.key.len);
      fio_string_write(&cert_tmp, NULL, tls_info.cert.buf, tls_info.cert.len);
      if (tls_info.pass.len)
        fio_string_write(&pass_tmp, NULL, tls_info.pass.buf, tls_info.pass.len);
      else
        pass_tmp.buf = NULL;

      if (tls_info.key.buf ==
          tls_info.cert.buf) { /* assume value is prefix / folder */
        if ((tmp = fio_sys_env(cert_tmp.buf))) {
          fio_buf_info_s buf_tmp = FIO_BUF_INFO1((char *)tmp);
          if (buf_tmp.len < 124) {
            key_tmp.len = cert_tmp.len = buf_tmp.len;
            FIO_MEMCPY(key_tmp.buf, buf_tmp.buf, buf_tmp.len);
            FIO_MEMCPY(cert_tmp.buf, buf_tmp.buf, buf_tmp.len);
          }
        }
        fio_string_write(&key_tmp, NULL, "key.pem", 7);
        fio_string_write(&cert_tmp, NULL, "cert.pem", 8);
      } else {
        if ((tmp = fio_sys_env(key_tmp.buf))) {
          fio_buf_info_s buf_tmp = FIO_BUF_INFO1((char *)tmp);
          if (buf_tmp.len < 124) {
            key_tmp.len = buf_tmp.len;
            FIO_MEMCPY(key_tmp.buf, buf_tmp.buf, buf_tmp.len);
          }
        }

        if ((tmp = fio_sys_env(cert_tmp.buf))) {
          fio_buf_info_s buf_tmp = FIO_BUF_INFO1((char *)tmp);
          if (buf_tmp.len < 124) {
            cert_tmp.len = buf_tmp.len;
            FIO_MEMCPY(cert_tmp.buf, buf_tmp.buf, buf_tmp.len);
          }
        }

        if (tls_info.key.len < 5 ||
            (fio_buf2u32u(tls_info.key.buf + (tls_info.key.len - 4)) |
             0x20202020UL) != fio_buf2u32u(".pem")) {
          fio_string_write(&key_tmp, NULL, ".pem", 4);
        }
        if (tls_info.cert.len < 5 ||
            (fio_buf2u32u(tls_info.cert.buf + (tls_info.cert.len - 4)) |
             0x20202020UL) != fio_buf2u32u(".pem")) {
          fio_string_write(&cert_tmp, NULL, ".pem", 4);
        }
      }
      fio_io2_tls_cert_add(tls,
                           host_tmp.buf,
                           cert_tmp.buf,
                           key_tmp.buf,
                           pass_tmp.buf);
      if (pass_tmp.buf)
        fio_secure_zero(pass_tmp.buf, pass_tmp.len);
    } else {
      FIO_LOG_ERROR("TLS files in `fio_io2_listen` URL too long, "
                    "construct TLS object separately");
    }
  }

  if (tls_info.trust.len) {
    if (((tls_info.trust.len == 6 &&
          ((fio_buf2u32u(tls_info.trust.buf + 2) | 0x20202020UL) ==
           fio_buf2u32u((char *)"stem"))) ||
         (tls_info.trust.len == 3)) &&
        ((tls_info.trust.buf[0] | 32) == 's') &&
        ((tls_info.trust.buf[1] | 32) == 'y') &&
        ((tls_info.trust.buf[2] | 32) == 's')) {
      fio_io2_tls_trust_add(tls, NULL);
    } else if (tls_info.trust.len < 124) {
      FIO_STR_INFO_TMP_VAR(trust_tmp, 128);
      fio_string_write(&trust_tmp,
                       NULL,
                       tls_info.trust.buf,
                       tls_info.trust.len);
      if (tls_info.trust.len < 5 ||
          (fio_buf2u32u(tls_info.trust.buf + (tls_info.trust.len - 4)) |
           0x20202020UL) != fio_buf2u32u(".pem")) {
        fio_string_write(&trust_tmp, NULL, ".pem", 4);
      }
      fio_io2_tls_trust_add(tls, trust_tmp.buf);
    } else {
      FIO_LOG_ERROR("TLS trust file in `fio_io2_listen` URL too long, "
                    "construct TLS object separately");
      tls->trust_failed = 1; /* never silently drop peer verification */
    }
  }
  return tls;
}

/** Adds a certificate a new SSL/TLS context / settings object (SNI support). */
SFUNC fio_io2_tls_s *fio_io2_tls_cert_add(fio_io2_tls_s *t,
                                          const char *server_name,
                                          const char *public_cert_file,
                                          const char *private_key_file,
                                          const char *pk_password) {
  if (!t)
    return t;
  /* server names are case-insensitive: store them lowercased (SNI index) */
  char nm_buf[256];
  size_t nm_len = server_name ? FIO_STRLEN(server_name) : 0;
  if (nm_len > 255) {
    FIO_LOG_ERROR("fio_io2_tls_cert_add: server name too long (max 255)");
    return t;
  }
  for (size_t i = 0; i < nm_len; ++i)
    nm_buf[i] = (char)(server_name[i] |
                       ((server_name[i] >= 'A' && server_name[i] <= 'Z') << 5));
  fio___io2_tls_cert_s o = {
      .nm =
          fio_keystr_init(FIO_STR_INFO2(nm_buf, nm_len), FIO_STRING_ALLOC_KEY),
      .public_cert_file =
          fio_keystr_init(FIO_STR_INFO1((char *)public_cert_file),
                          FIO_STRING_ALLOC_KEY),
      .private_key_file =
          fio_keystr_init(FIO_STR_INFO1((char *)private_key_file),
                          FIO_STRING_ALLOC_KEY),
      .pk_password = fio_keystr_init(FIO_STR_INFO1((char *)pk_password),
                                     FIO_STRING_ALLOC_KEY),
  };
  fio___io2_tls_cert_s *old = fio___io2_tls_cert_map_get(&t->cert, o);
  if (old)
    goto replace_old;
  if (fio___io2_tls_cert_map_set(&t->cert, o, 1))
    return t;
  FIO_LOG_ERROR("fio_io2_tls_cert_add failed to store certificate!");
  fio_keystr_destroy(&o.nm, FIO_STRING_FREE_KEY);
  fio_keystr_destroy(&o.public_cert_file, FIO_STRING_FREE_KEY);
  fio_keystr_destroy(&o.private_key_file, FIO_STRING_FREE_KEY);
  fio___io2_tls_keystr_destroy_secret(&o.pk_password);
  return t;
replace_old:
  fio_keystr_destroy(&old->nm, FIO_STRING_FREE_KEY);
  fio_keystr_destroy(&old->public_cert_file, FIO_STRING_FREE_KEY);
  fio_keystr_destroy(&old->private_key_file, FIO_STRING_FREE_KEY);
  fio___io2_tls_keystr_destroy_secret(&old->pk_password);
  *old = o;
  return t;
}

/**
 * Adds an ALPN protocol callback to the SSL/TLS context.
 *
 * The first protocol added will act as the default protocol to be selected.
 *
 * Except for the `tls` and `protocol_name` arguments, all arguments can be
 * NULL.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_alpn_add(fio_io2_tls_s *t,
                                          const char *protocol_name,
                                          void (*on_selected)(fio_io2_s *)) {
  if (!t || !protocol_name)
    return t;
  size_t pr_name_len = FIO_STRLEN(protocol_name);
  if (pr_name_len > 255) {
    FIO_LOG_ERROR(
        "fio_io2_tls_alpn_add called with name longer than 255 chars!");
    return t;
  }
  fio___io2_tls_alpn_s o = {
      .nm = fio_keystr_init(FIO_STR_INFO2((char *)protocol_name, pr_name_len),
                            FIO_STRING_ALLOC_KEY),
      .fn = on_selected,
  };
  fio___io2_tls_alpn_s *old = fio___io2_tls_alpn_map_get(&t->alpn, o);
  if (old)
    goto replace_old;
  if (!fio___io2_tls_alpn_map_set(&t->alpn, o, 1)) {
    FIO_LOG_ERROR("fio_io2_tls_alpn_add failed to store protocol!");
    fio_keystr_destroy(&o.nm, FIO_STRING_FREE_KEY);
  }
  return t;
replace_old:
  fio_keystr_destroy(&old->nm, FIO_STRING_FREE_KEY);
  *old = o;
  return t;
}

/** Calls the `on_selected` callback for the `fio_io2_tls_s` object. */
SFUNC int fio_io2_tls_alpn_select(fio_io2_tls_s *t,
                                  const char *protocol_name,
                                  size_t name_length,
                                  fio_io2_s *io) {
  if (!t || !protocol_name || name_length > 0xFF)
    return -1;
  fio___io2_tls_alpn_s seeking = {
      .nm = fio_keystr_tmp(protocol_name, (uint32_t)name_length)};
  fio___io2_tls_alpn_s *alpn = fio___io2_tls_alpn_map_get(&t->alpn, seeking);
  if (!alpn) {
    FIO_LOG_DDEBUG2("TLS ALPN %.*s not found in %zu long list",
                    (int)name_length,
                    protocol_name,
                    (size_t)t->alpn.count);
    return -1;
  }
  if (alpn->fn)
    alpn->fn(io);
  return 0;
}

/**
 * Adds a certificate to the "trust" list, which automatically adds a peer
 * verification requirement.
 *
 * If `public_cert_file` is `NULL`, adds the system's default trust registry.
 *
 * Note: when the `fio_io2_tls_s` object is used for server connections, this
 * will limit connections to clients that connect using a trusted certificate.
 *
 *      fio_io2_tls_trust_add(tls, "google-ca.pem" );
 */
SFUNC fio_io2_tls_s *fio_io2_tls_trust_add(fio_io2_tls_s *t,
                                           const char *public_cert_file) {
  if (!t)
    return t;
  if (!public_cert_file) {
    t->trust_sys = 1;
    return t;
  }
  fio___io2_tls_trust_s o = {
      .nm = fio_keystr_init(FIO_STR_INFO1((char *)public_cert_file),
                            FIO_STRING_ALLOC_KEY),
  };
  fio___io2_tls_trust_s *old = fio___io2_tls_trust_map_get(&t->trust, o);
  if (old)
    goto replace_old;
  if (fio___io2_tls_trust_map_set(&t->trust, o, 1))
    return t;
  /* fail closed: a dropped trust entry must never disable verification */
  FIO_LOG_ERROR("fio_io2_tls_trust_add failed to store trust certificate!");
  fio_keystr_destroy(&o.nm, FIO_STRING_FREE_KEY);
  t->trust_failed = 1;
  return t;
replace_old:
  fio_keystr_destroy(&old->nm, FIO_STRING_FREE_KEY);
  *old = o;
  return t;
}

/** Returns true if `host` is an IP literal rather than a DNS host name. */
FIO_IFUNC int fio___io2_tls_is_ip_literal(const char *host, size_t len) {
  /* RFC 6066, section 3: SNI carries DNS host names only, never IP literals. */
  if (!host || !len)
    return 1;
  if (host[0] == '[')
    return 1; /* bracketed IPv6 */
  int has_colon = 0, has_name_char = 0;
  for (size_t i = 0; i < len; ++i) {
    const char c = (char)(host[i] | 32);
    has_colon |= (host[i] == ':');
    has_name_char |= (c >= 'a' && c <= 'z');
  }
  if (has_colon)
    return 1; /* IPv6 */
  /* only digits and dots => IPv4 (a DNS name has at least one letter) */
  return !has_name_char;
}

/**
 * Sets the SNI (Server Name Indication) host name a TLS client should send
 * during the handshake (RFC 6066).
 *
 * `fio_io2_connect` sets this automatically from the URL's host name, so
 * manual calls are rarely needed.
 *
 * NULL / empty host names and IP literals (IPv4 / IPv6) are silently
 * ignored, leaving any previously set name untouched.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_sni_set(fio_io2_tls_s *t,
                                         const char *hostname,
                                         size_t len) {
  if (!t || !hostname || !len || len > 255 ||
      fio___io2_tls_is_ip_literal(hostname, len))
    return t;
  fio_keystr_s nm = fio_keystr_init(FIO_STR_INFO2((char *)hostname, len),
                                    FIO_STRING_ALLOC_KEY);
  fio_keystr_destroy(&t->sni, FIO_STRING_FREE_KEY);
  t->sni = nm;
  return t;
}

/**
 * Internal: sets a client's expected server identity (the URL host).
 *
 * Unlike `fio_io2_tls_sni_set`, IP literals are stored and any previous name is
 * always replaced, so a reused TLS object never verifies a stale identity.
 * Backends verify the peer against this name and send it as SNI only when it
 * is a DNS host name (never an IP literal, RFC 6066).
 */
FIO_SFUNC void fio___io2_tls_peer_name_set(fio_io2_tls_s *t,
                                           const char *host,
                                           size_t len) {
  if (!t)
    return;
  fio_keystr_s nm = {0};
  if (host && len && len < 256)
    nm =
        fio_keystr_init(FIO_STR_INFO2((char *)host, len), FIO_STRING_ALLOC_KEY);
  fio_keystr_destroy(&t->sni, FIO_STRING_FREE_KEY);
  t->sni = nm;
}

/**
 * Returns the number of `fio_io2_tls_cert_add` instructions.
 *
 * This could be used when deciding if to add a NULL instruction (self-signed).
 *
 * If `fio_io2_tls_cert_add` was never called, zero (0) is returned.
 */
SFUNC uintptr_t fio_io2_tls_cert_count(fio_io2_tls_s *tls) {
  return tls ? tls->cert.count : 0;
}

/**
 * Returns the number of registered ALPN protocol names.
 *
 * This could be used when deciding if protocol selection should be delegated to
 * the ALPN mechanism, or whether a protocol should be immediately assigned.
 *
 * If no ALPN protocols are registered, zero (0) is returned.
 */
SFUNC uintptr_t fio_io2_tls_alpn_count(fio_io2_tls_s *tls) {
  return tls ? tls->alpn.count : 0;
}

/**
 * Returns the number of `fio_io2_tls_trust_add` instructions.
 *
 * This could be used when deciding if to disable peer verification or not.
 *
 * If `fio_io2_tls_trust_add` was never called, zero (0) is returned.
 */
SFUNC uintptr_t fio_io2_tls_trust_count(fio_io2_tls_s *tls) {
  /* a failed trust instruction still counts, so verification stays on */
  return tls ? ((uintptr_t)tls->trust.count + tls->trust_failed) : 0;
}

/** Calls callbacks for certificate, trust certificate and ALPN added. */
void fio_io2_tls_each___(void); /* IDE Marker*/
SFUNC int fio_io2_tls_each FIO_NOOP(fio_io2_tls_each_s a) {
  if (!a.tls)
    return -1;
  if (a.each_cert) {
    FIO_IMAP_EACH(fio___io2_tls_cert_map, &a.tls->cert, i) {
      if (a.each_cert(&a,
                      fio_keystr_buf(&a.tls->cert.ary[i].nm).buf,
                      fio_keystr_buf(&a.tls->cert.ary[i].public_cert_file).buf,
                      fio_keystr_buf(&a.tls->cert.ary[i].private_key_file).buf,
                      fio_keystr_buf(&a.tls->cert.ary[i].pk_password).buf))
        return -1;
    }
  }
  if (a.each_alpn) {
    FIO_IMAP_EACH(fio___io2_tls_alpn_map, &a.tls->alpn, i) {
      if (a.each_alpn(&a,
                      fio_keystr_buf(&a.tls->alpn.ary[i].nm).buf,
                      a.tls->alpn.ary[i].fn))
        return -1;
    }
  }
  if (a.each_trust) {
    if (a.tls->trust_failed) {
      FIO_LOG_ERROR("TLS trust configuration incomplete (failed trust_add)");
      return -1; /* fail closed: the context must not be built */
    }
    if (a.tls->trust_sys && a.each_trust(&a, NULL))
      return -1;
    FIO_IMAP_EACH(fio___io2_tls_trust_map, &a.tls->trust, i) {
      if (a.each_trust(&a, fio_keystr_buf(&a.tls->trust.ary[i].nm).buf))
        return -1;
    }
  }
  return 0;
}

/* *****************************************************************************
TLS-local storage and certificate selection
***************************************************************************** */

SFUNC void *fio_io2_tls_env_get FIO_NOOP(fio_io2_tls_s *tls,
                                         fio_io2_env_get_args_s args) {
  if (!tls || args.name.len > UINT32_MAX || (!args.name.buf && args.name.len))
    return NULL;
  fio___io2_env_entry_s key = {
      .name = fio_keystr_tmp(args.name.buf, (uint32_t)args.name.len),
      .type = args.type,
      .udata = tls};
  fio___io2_env_entry_s *entry = fio___io2_env_map_get(&tls->env.map, key);
  return entry ? entry->udata : NULL;
}

SFUNC void fio_io2_tls_env_set FIO_NOOP(fio_io2_tls_s *tls,
                                        fio_io2_env_set_args_s args) {
  if (!tls || args.name.len > UINT32_MAX || (!args.name.buf && args.name.len)) {
    if (args.on_close)
      args.on_close(args.udata);
    return;
  }
  fio___io2_env_set(&tls->env, args);
}

SFUNC int fio_io2_tls_env_unset FIO_NOOP(fio_io2_tls_s *tls,
                                         fio_io2_env_get_args_s args) {
  if (!tls || args.name.len > UINT32_MAX || (!args.name.buf && args.name.len))
    return -1;
  return fio___io2_env_unset(&tls->env, args);
}

SFUNC int fio_io2_tls_env_remove FIO_NOOP(fio_io2_tls_s *tls,
                                          fio_io2_env_get_args_s args) {
  if (!tls || args.name.len > UINT32_MAX || (!args.name.buf && args.name.len))
    return -1;
  return fio___io2_env_remove(&tls->env, args);
}

/** Lowercases a length-delimited selection name; 0 means empty or invalid. */
FIO_SFUNC size_t fio___io2_tls_sni_normalize(char *dest,
                                             const char *name,
                                             size_t len,
                                             int allow_wildcard) {
  if (!name || !len || len > 255)
    return 0;
  for (size_t i = 0; i < len; ++i) {
    const uint8_t c = (uint8_t)name[i];
    if (c <= 0x20 || c >= 0x7F ||
        (c == '*' && (!allow_wildcard || i || len < 3 || name[1] != '.')))
      return 0;
    dest[i] = (char)fio_ct_tolower(c);
  }
  return len;
}

/** Changes a normalized exact name into its one-label wildcard view. */
FIO_SFUNC fio_buf_info_s fio___io2_tls_sni_wildcard(char *buf, size_t len) {
  char *dot = (char *)FIO_MEMCHR(buf + 1, '.', len);
  if (!dot || dot == buf + 1 || (size_t)(dot - buf) == len)
    return (fio_buf_info_s){0};
  dot[-1] = '*';
  return FIO_BUF_INFO2(dot - 1, len + 2 - (size_t)(dot - buf));
}

SFUNC int fio_io2_tls_sni_add FIO_NOOP(fio_io2_tls_s *tls,
                                       fio_io2_env_set_args_s args) {
  char buf[256];
  size_t len = args.name.len;
  if (!tls ||
      (len &&
       !(len = fio___io2_tls_sni_normalize(buf, args.name.buf, len, 1)))) {
    if (args.on_close)
      args.on_close(args.udata);
    return -1;
  }
  args.name = FIO_BUF_INFO2(buf, len);
  args.const_name = 0; /* the normalized key lives only for this call */
  fio_io2_tls_env_set FIO_NOOP(tls, args);
  return 0;
}

SFUNC void *fio_io2_tls_sni_find FIO_NOOP(fio_io2_tls_s *tls,
                                          fio_io2_env_get_args_s args) {
  if (!tls)
    return NULL;
  char buf[257];
  size_t len =
      fio___io2_tls_sni_normalize(buf + 1, args.name.buf, args.name.len, 0);
  void *found;
  if (len) {
    args.name = FIO_BUF_INFO2(buf + 1, len);
    if ((found = fio_io2_tls_env_get FIO_NOOP(tls, args)))
      return found;
    args.name = fio___io2_tls_sni_wildcard(buf, len);
    if (args.name.len && (found = fio_io2_tls_env_get FIO_NOOP(tls, args)))
      return found;
  }
  args.name = (fio_buf_info_s){0};
  if ((found = fio_io2_tls_env_get FIO_NOOP(tls, args)))
    return found;
  FIO_IMAP_EACH(fio___io2_env_map, &tls->env.map, i) {
    if (tls->env.map.ary[i].type == args.type && tls->env.map.ary[i].udata)
      return tls->env.map.ary[i].udata;
  }
  return NULL;
}

SFUNC int fio_io2_tls_cert(const fio_io2_tls_s *tls,
                           size_t index,
                           fio_io2_tls_cert_s *out) {
  if (!out)
    return -1;
  *out = (fio_io2_tls_cert_s){0};
  if (!tls || index >= tls->cert.count)
    return -1;
  fio___io2_tls_cert_s *entry = tls->cert.ary + index;
  *out = (fio_io2_tls_cert_s){
      .server_name = fio_keystr_buf(&entry->nm).buf,
      .public_cert_file = fio_keystr_buf(&entry->public_cert_file).buf,
      .private_key_file = fio_keystr_buf(&entry->private_key_file).buf,
      .pk_password = fio_keystr_buf(&entry->pk_password).buf};
  return 0;
}

SFUNC size_t fio_io2_tls_cert_find(const fio_io2_tls_s *tls,
                                   const char *server_name,
                                   size_t name_len) {
  if (!tls || !tls->cert.count)
    return SIZE_MAX;
  char buf[257];
  size_t len = fio___io2_tls_sni_normalize(buf + 1, server_name, name_len, 0);
  /* IMAP lookup is read-only, but its older signature takes a mutable map. */
  fio___io2_tls_cert_map_s *map = (fio___io2_tls_cert_map_s *)&tls->cert;
  fio___io2_tls_cert_s *found;
  fio___io2_tls_cert_s key = {0};
  if (len) {
    key.nm = fio_keystr_tmp(buf + 1, (uint32_t)len);
    if ((found = fio___io2_tls_cert_map_get(map, key)))
      return (size_t)(found - map->ary);
    fio_buf_info_s wildcard = fio___io2_tls_sni_wildcard(buf, len);
    if (wildcard.len) {
      key.nm = fio_keystr_tmp(wildcard.buf, (uint32_t)wildcard.len);
      if ((found = fio___io2_tls_cert_map_get(map, key)))
        return (size_t)(found - map->ary);
    }
  }
  key.nm = fio_keystr_tmp(NULL, 0);
  found = fio___io2_tls_cert_map_get(map, key);
  return found ? (size_t)(found - map->ary) : 0;
}

#endif /* H___FIO_IO2_STATE___H */
