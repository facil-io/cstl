/* ************************************************************************* */
/*
 * IO2 — completion IO / stack event draft.
 * Design only; the operational API remains 401. Copyright: 000 copyright.h.
 * Select explicitly after loading queue/socket/URL prerequisites.
 * No reactor implementation or benchmark claim is made here.
 */
#if defined(FIO_IO2_DRAFT_021) && !defined(FIO___RECURSIVE_INCLUDE) &&         \
    !defined(H___FIO_IO2_DRAFT_021___H)
#define H___FIO_IO2_DRAFT_021___H
#ifdef H___FIO_IO2___H
#error "IO2 declarations already selected"
#endif
#define H___FIO_IO2___H

/* *****************************************************************************
Model and configuration
***************************************************************************** */
/*
 * Single-threaded reactor with a FIFO task queue. Protocol 0 is the transport,
 * followed by optional transforms and an optional application. Input travels up
 * the stack; output travels down it.
 *
 * - Each attachment has private data, one contiguous input backlog and an
 *   ordered output list.
 * - Callbacks receive a stack-local event and borrow its payload. They consume
 *   bytes by advancing the payload and forward data through the event's
 *   dispatchers, never by calling neighbouring protocols directly.
 * - A dispatcher may run the next eligible layer inline, or queue the work when
 *   that attachment is busy. Accepted work belongs to the destination; success
 *   does not promise it was sent.
 * - Packets have one owner. A fully consumed source may be transferred instead
 *   of copied; partial consumption copies.
 * - All callbacks, including final cleanup, run on the reactor thread. Only
 *   operations documented as thread-safe may run on workers. The safe attach
 *   function queues attachment; the unsafe variation requires the reactor.
 * - Protocol definitions outlive their attachments and queued commands. Queued
 *   work retains the IO until it completes. The final `on_close` runs after the
 *   last reference is released, not when the transport closes.
 *   `fio_io2_close_now` discards pending data.
 * - On peer EOF (including half-close) the default socket protocol marks the IO
 *   closed and lets queued input drain. Half-open transports require a custom
 *   protocol.
 *
 * Settings, environments, attachment and synchronous callback routing are
 * implemented in the state header. Reactor scheduling, close and native
 * transport remain incomplete; file routing requires worker integration.
 */
#ifndef FIO_IO2_LAYERS_MAX
/** Maximum attached protocols, including transport and application. */
#define FIO_IO2_LAYERS_MAX 4
#endif
#ifndef FIO_IO2_READ_SIZE
/** Maximum bytes in a new read or materialized file block. */
#define FIO_IO2_READ_SIZE 65536U
#endif
#ifndef FIO_IO2_INPUT_MAX
/** Buffered-input high-water mark at one attachment. */
#define FIO_IO2_INPUT_MAX 262144U
#endif
#ifndef FIO_IO2_OUTPUT_MAX
/** Pending-output high-water mark, used to pace producers. */
#define FIO_IO2_OUTPUT_MAX 2097152U
#endif
#ifndef FIO_IO2_PACKETS_MAX
/** Advisory queued-packet high-water mark, reserved for producer pacing. */
#define FIO_IO2_PACKETS_MAX 4096U
#endif
#ifndef FIO_IO2_READY_LIMIT
/** Pending-output low-water mark for on_ready notifications. */
#define FIO_IO2_READY_LIMIT 65536U
#endif
#ifndef FIO_IO2_TIMEOUT_MAX
/** Maximum idle timeout in milliseconds. */
#define FIO_IO2_TIMEOUT_MAX 300000U
#endif
#ifndef FIO_IO2_SHUTDOWN_TIMEOUT
/** Graceful close and reactor shutdown timeout, in milliseconds. */
#define FIO_IO2_SHUTDOWN_TIMEOUT 15000U
#endif
#if FIO_IO2_LAYERS_MAX < 2
#error "IO2 requires at least transport and application layer slots"
#endif
/*
 * The limit macros set the initial reactor settings (see `fio_io2_settings`).
 * `FIO_IO2_LAYERS_MAX` stays fixed because it determines the IO object layout.
 */

/** An IO connection (opaque). */
typedef struct fio_io2_s fio_io2_s;

/** A protocol definition; see `fio_io2_protocol_s` below. */
typedef struct fio_io2_protocol_s fio_io2_protocol_s;

/** A reference-counted TLS settings object. */
typedef struct fio_io2_tls_s fio_io2_tls_s;

/** An IO async queue with its own worker threads. */
typedef struct fio_io2_async_s fio_io2_async_s;

/** A pubsub message. */
typedef struct fio_pubsub_msg_s fio_pubsub_msg_s;

/** A peer certificate information record. */
typedef struct fio_x509_cert_s fio_x509_cert_s;

/** Graceful close has begun. */
#define FIO_IO2_STATE_CLOSING ((uint32_t)1U)
/** No further transport input will arrive. */
#define FIO_IO2_STATE_READ_CLOSED ((uint32_t)2U)
/** The transport write side has closed. */
#define FIO_IO2_STATE_WRITE_CLOSED ((uint32_t)4U)
/** Application input callbacks are suspended. */
#define FIO_IO2_STATE_SUSPENDED ((uint32_t)8U)

/** A callback's borrowed event; see `struct fio_io2_event_s` below. */
typedef struct fio_io2_event_s fio_io2_event_s;

/**
 * Describes bytes to write or deliver: memory when `buf` is non-NULL, otherwise
 * the file `fd`.
 *
 * - Use `fd = -1` for an empty description. A zero-initialized value names
 *   descriptor 0, a valid file.
 * - Memory starts at `buf + offset`. File offsets are absolute and leave the
 *   seek position unchanged.
 * - `len` is exact; zero never means "whole file". The core rejects arithmetic
 *   overflow and invalid ranges; the caller guarantees the source's real size
 *   and lifetime.
 * - Submission transfers memory (released by `dealloc`) or the descriptor
 *   unless `copy` is set, which copies the memory or duplicates the descriptor
 *   before returning. Memory without `dealloc` is copied, except when
 *   forwarding the current event's own source.
 *
 * See `fio_io2_write2` for ownership rules.
 */
typedef struct {
  /** Memory allocation base; NULL selects a file or an empty description. */
  char *buf;
  /** File descriptor, ignored when buf is non-NULL; -1 means no file. */
  intptr_t fd;
  /** Offset from buf, or an absolute file offset. */
  uint64_t offset;
  /** Number of bytes to process. */
  uint64_t len;
  /** Releases the original memory base once; NULL requests a copy. */
  void (*dealloc)(void *);
  /** Copy memory or duplicate a file rather than transfer ownership. */
  uint8_t copy;
} fio_io2_write_args_s;

/**
 * A callback's borrowed, stack-local context. Do not retain the event, its
 * payload or its `pdata` pointer after the callback returns. Deferred work
 * retains the IO and any independently owned state, then requests a fresh
 * callback.
 *
 * - Only `pdata` and the payload's position and length may change. Input memory
 *   is writable; output memory is read-only.
 * - Payloads never own resources: never call their `dealloc`, free their `buf`
 *   or close their `fd`. Borrowed views have `copy = 0` and `dealloc = NULL`.
 * - Consume a prefix by increasing `payload.offset` and decreasing
 *   `payload.len` by the same amount (for memory, advancing `payload.buf`
 *   instead of the offset also works). Count each byte once; never grow the
 *   window or change its storage kind. Empty lifecycle events keep `fd = -1`.
 * - To forward a range, save its description before consuming it. Once the
 *   window is fully consumed, the first successful same-direction forward of
 *   the source ends access to the source and every saved range, whether the
 *   core transferred the packet or copied a bounded window. Forward earlier
 *   ranges before consuming the last bytes; those are copied. Cross-direction
 *   forwards always copy and keep source access.
 * - Callbacks are not transactions: children may have observed accepted work
 *   even if the parent later fails.
 */
struct fio_io2_event_s {
  /** Borrowed connection identity; NULL when attachment arguments are rejected. */
  fio_io2_s *io;
  /** Borrowed attached definition; read-only. */
  fio_io2_protocol_s *protocol;
  /**
   * Attachment data, saved on return except from `on_detach` and `on_close`.
   */
  void *pdata;
  /**
   * Read-only application-data snapshot at callback entry. Available even when
   * io is NULL for rejected-argument cleanup. Assignments are not saved; use
   * fio_io2_udata_set on a live IO to replace its hint.
   */
  void *udata;
  /** Borrowed input or output window. */
  fio_io2_write_args_s payload;
  /**
   * Delivers writable memory above this attachment (never files). Returns 0
   * once the whole range belongs to the destination, even if a child then
   * closes the IO, or -1 if it was rejected before reaching a child.
   *
   * - Requires the currently executing original event; unavailable during
   *   `on_close`, `on_detach` and read-only queries.
   * - Owned arguments are released on either path. Invalid ranges or allocation
   *   failure abort an open IO. Accepted work is not rolled back; there is no
   *   partial admission.
   * - Calls into a busy attachment wait rather than re-enter it. Existing work
   *   on a route precedes newer work. Input arrivals merge into one contiguous
   *   backlog, so input windows may relocate between callbacks.
   * - Transport closure alone does not reject delivery of queued input; an
   *   abort does.
   * - Upstream dispatch and transport reads stop while the receiving backlog is
   *   at or above `input_max`. A running callback may overshoot by its window's
   *   output (expanding codecs bound it). A stalled backlog waits for
   *   consumption or the idle timeout.
   */
  int (*deliver)(fio_io2_event_s *event, fio_io2_write_args_s args);
  /**
   * Writes memory or a file below this attachment, under the same contract as
   * `deliver`. New external memory and files follow the `fio_io2_write2`
   * ownership rules.
   *
   * - Lifecycle callbacks such as `on_attach` and `on_finish` may emit data.
   * - Forwarding the source: if it is entirely consumed, the core may transfer
   *   the packet with the selected range. Otherwise memory is copied before any
   *   child runs and a file descriptor is duplicated. Borrowed files are never
   *   closed by argument cleanup. Passing `dealloc` for borrowed source memory
   *   is invalid.
   * - After a whole-source transfer, no callback may access the packet,
   *   including read-only queries of its old contents.
   * - Files are validated and materialized on workers, not read in callbacks.
   *   Memory-only transforms receive bounded blocks; `accepts_files` handlers
   *   may receive the remaining range directly. A short file or later IO error
   *   aborts rather than truncating an exact-length write.
   * - `fio_io2_write2` targets the top; this targets below the current layer.
   *   Do not mix the routes for one ordered sequence: a lower-route trailer
   *   could overtake a body waiting at the top.
   */
  int (*write)(fio_io2_event_s *event, fio_io2_write_args_s args);
  /** Read-only connection state snapshot. */
  uint32_t state;
};

/* *****************************************************************************
Starting / Stopping the IO Reactor
***************************************************************************** */

/** Stops the IO reactor. */
SFUNC void fio_io2_stop(void);

/** Adds `workers` worker processes to the root IO reactor process. */
SFUNC void fio_io2_add_workers(int workers);

/**
 * Starts the IO reactor, optionally with `workers` worker processes.
 *
 * This call blocks while the reactor runs.
 */
SFUNC void fio_io2_start(int workers);

/** Retires all existing workers and restarts with `workers` workers. */
SFUNC void fio_io2_restart(int workers);

/* *****************************************************************************
The IO Reactor's State
***************************************************************************** */

/**
 * Returns 1 if the IO reactor is running, or 0 if it is stopped or shutting
 * down.
 */
SFUNC int fio_io2_is_running(void);

/** Returns true if the current process is the IO reactor's master process. */
SFUNC int fio_io2_is_master(void);

/** Returns true if the current process is an IO reactor's worker process. */
SFUNC int fio_io2_is_worker(void);

/**
 * Returns the number of workers the IO reactor will actually run when
 * `workers_requested` workers are requested.
 */
SFUNC uint16_t fio_io2_workers(int workers_requested);

/** Returns the current process id. */
SFUNC int fio_io2_pid(void);

/** Returns the root / master process id. */
SFUNC int fio_io2_root_pid(void);

/**
 * Returns the monotonic time, in milliseconds, at which the IO reactor last
 * processed completions. While the reactor is stopped, returns the current
 * monotonic time.
 */
SFUNC int64_t fio_io2_last_tick(void);

/**
 * Returns a cached wall-clock timestamp in milliseconds, updated each IO tick
 * alongside `fio_io2_last_tick`. While the reactor is stopped, returns the
 * current time.
 */
SFUNC int64_t fio_io2_last_tick_time(void);

/* *****************************************************************************
Listening to Incoming Connections
***************************************************************************** */

/** Named arguments for the `fio_io2_listen` function. */
typedef struct {
  /**
   * The binding address in URL format. Defaults to `tcp://0.0.0.0:3000`.
   *
   * The URL may include an optional query used to build a TLS context.
   * Supported query values include:
   *
   * - `tls` or `ssl` (no value): enables TLS, possibly with a self-signed
   *   certificate.
   * - `tls=` or `ssl=`: the value is a file-name prefix for `key.pem` and
   *   `cert.pem`.
   * - `key=` and `cert=`: paths to the `.pem` files.
   */
  const char *url;
  /**
   * The top protocol layer for accepted connections. When TLS is in effect,
   * the listener's TLS layer sits between this protocol and the endpoint.
   *
   * May be NULL when TLS is used and ALPN selection pushes the protocol
   * (see `fio_io2_protocol_push`).
   */
  fio_io2_protocol_s *protocol;
  /**
   * Shared service data, borrowed by every accepted IO.
   *
   * The listener may stop before its accepted connections close, so keep
   * `udata` alive until every consumer has detached.
   */
  void *udata;
  /**
   * TLS settings. The call takes ownership of this reference whether it
   * succeeds or fails.
   */
  fio_io2_tls_s *tls;
  /**
   * Called when the listening socket starts listening.
   *
   * May be called more than once (for example, if the IO reactor stops and
   * restarts).
   */
  void (*on_start)(fio_io2_protocol_s *protocol, void *udata);
  /**
   * Called during listener cleanup.
   *
   * It is called separately in every process before that process exits.
   */
  void (*on_stop)(fio_io2_protocol_s *protocol, void *udata);
  /**
   * Optional queue used to schedule a pre-accept task.
   *
   * This can be used to check worker-thread load before accepting new
   * connections.
   */
  fio_io2_async_s *queue_for_accept;
  /** If set and the IO reactor forks, only the root process listens. */
  uint8_t on_root;
  /** If set, hides the "started/stopped listening" log messages. */
  uint8_t hide_from_log;
} fio_io2_listen_args_s;

/**
 * A borrowed handle to the listener's retained service arguments. This is not
 * an owned IO reference. Stopping the listener consumes the handle; connections
 * it already accepted stay alive.
 */
typedef struct fio_io2_listener_s fio_io2_listener_s;

/**
 * Sets up a network service on a listening socket. Returns a listener handle on
 * success, or NULL on error. The handle is borrowed from the reactor and stays
 * valid until `fio_io2_listen_stop` consumes it.
 *
 * - The call always releases its `.tls` reference, on success or failure. Pass
 *   `fio_io2_tls_dup(tls)` to keep your own.
 * - TLS is mandatory when requested: if a TLS object is in effect (through
 *   `.tls`, a TLS URL scheme or URL TLS hints) and the TLS backend's
 *   `layer_new` returns NULL, no listener is created and NULL is returned. As
 *   with a failed bind, `on_stop` (if set) is still called.
 * - Accepted IOs keep their own protocol and service lifetime requirements,
 *   independent of the listener.
 *
 * **Note**: this schedules a task; do not call it from a PRE_START or ON_START
 * state callback.
 */
SFUNC fio_io2_listener_s *fio_io2_listen(fio_io2_listen_args_s args);
#define fio_io2_listen(...) fio_io2_listen((fio_io2_listen_args_s){__VA_ARGS__})

/** Stops listening and destroys the listener, consuming the handle. */
SFUNC void fio_io2_listen_stop(fio_io2_listener_s *l);

/** Returns the listener's top protocol. */
SFUNC fio_io2_protocol_s *fio_io2_listener_protocol(fio_io2_listener_s *l);

/** Returns the listener's associated `udata`. */
SFUNC void *fio_io2_listener_udata(fio_io2_listener_s *l);

/** Sets the listener's associated `udata`, returning the old value. */
SFUNC void *fio_io2_listener_udata_set(fio_io2_listener_s *l, void *new_udata);

/** Returns the URL the listener is listening on. */
SFUNC fio_buf_info_s fio_io2_listener_url(fio_io2_listener_s *l);

/** Returns true if the listener attaches a TLS layer to connections. */
SFUNC int fio_io2_listener_is_tls(fio_io2_listener_s *l);

/* *****************************************************************************
Connecting as a Client
***************************************************************************** */

/** Named arguments for the `fio_io2_connect` function. */
typedef struct {
  /**
   * The URL to connect to. TLS may be requested through a `tls` scheme or URL
   * query hints.
   */
  const char *url;
  /**
   * The top protocol layer. When TLS is in effect, the TLS layer attaches below
   * it.
   */
  fio_io2_protocol_s *protocol;
  /**
   * Called when the connection fails; use it for cleanup.
   *
   * Always runs on the reactor thread, possibly asynchronously after
   * `fio_io2_connect` returns (even when it returns NULL).
   */
  void (*on_failed)(fio_io2_protocol_s *protocol, void *udata);
  /**
   * Application data visible while layers attach. If the top protocol never
   * attaches, `on_failed` must clean it up.
   */
  void *udata;
  /**
   * TLS settings for TLS connections. The call takes ownership of this
   * reference.
   */
  fio_io2_tls_s *tls;
  /** Connection timeout in milliseconds (defaults to 30 seconds). */
  uint32_t timeout;
  /**
   * Opt-in peer verification for TLS connections.
   *
   * When set and the connection uses TLS, a TLS object without any trust
   * entries gets the system trust store (same as `?trust=sys` or
   * `fio_io2_tls_trust_add(tls, NULL)`). Explicit trust entries are kept.
   *
   * Ignored for non-TLS connections (the scheme is never changed).
   */
  uint8_t verify;
} fio_io2_connect_args_s;

/**
 * Connects to a URL, returning the new IO or NULL. The IO belongs to the
 * reactor; the pointer is valid only until the next event is processed. The
 * connection completes asynchronously: `on_failed` runs on the reactor thread,
 * possibly after this call returns (even when it returns NULL).
 *
 * Ownership:
 *
 * - `protocol` is borrowed and must outlive every attachment.
 * - `udata` is released exactly once: by `on_failed` if the application's top
 *   layer never attached, otherwise by the application (for example in the top
 *   layer's `on_close` or `on_detach`, or through an env entry). Lower layers
 *   never free it, and a NULL return alone does not release it. By contrast,
 *   attachment functions consume data on failure too, using each supplied
 *   protocol's on_close with io = NULL and the submitted event.udata. A
 *   connection attempt must hand cleanup to either attachment or on_failed,
 *   never both for the same data.
 * - `tls` is consumed on every path; use `fio_io2_tls_dup` to keep a reference.
 *
 * TLS is mandatory when requested: if a TLS object is in effect and the
 * backend's `layer_new` returns NULL, no connection is attempted, NULL is
 * returned and `on_failed` runs.
 */
SFUNC fio_io2_s *fio_io2_connect(fio_io2_connect_args_s args);
#define fio_io2_connect(url_, ...)                                             \
  fio_io2_connect((fio_io2_connect_args_s){.url = url_, __VA_ARGS__})

/* *****************************************************************************
Construction, attachment and access
***************************************************************************** */

/** Named arguments shared by the safe and unsafe attachment functions. */
typedef struct {
  /**
   * Layers from bottom to top. Protocol 0 is required; a definition may appear
   * only once. A NULL protocol ends the stack; all later entries must be zero.
   * A full array needs no sentinel. Each non-NULL pdata requires a protocol
   * that knows how to release it, including when attachment is rejected.
   */
  struct {
    /** Borrowed definition; outlives queued attachment and final cleanup. */
    fio_io2_protocol_s *protocol;
    /** Initial owned attachment data, including NULL; interpreted by protocol. */
    void *pdata;
  } protocols[FIO_IO2_LAYERS_MAX];
  /**
   * Application data passed as event.udata to every layer. Its cleanup belongs
   * to the application protocol, not to each layer or an independent core
   * destructor. Supply that protocol even when lower-layer arguments are bad.
   */
  void *udata;
} fio_io2_attach_args_s;

/**
 * Thread-safe attachment submission. Always queues, even on the reactor thread;
 * no protocol callbacks or reactor-list mutations run inline. Returns 0 if the
 * arguments are valid and attachment is scheduled, or -1 for a missing protocol
 * 0, duplicate definitions or a nonempty entry after the NULL terminator.
 *
 * Both results consume the supplied layer data and application data. Rejected
 * submissions queue cleanup on the reactor: each supplied protocol's on_close
 * runs once per entry, top-down across the entire array, with io = NULL,
 * initial pdata, the submitted udata, empty payload and NULL dispatchers. There
 * is no on_attach or on_detach. A protocol owning data must define on_close;
 * each supplied entry must own its own data/reference. Do not retry consumed
 * arguments. NULL-protocol entries have no cleanup callback and must not own
 * data. The single shared udata hint is released once by its designated
 * application owner, not once per entry; lower-layer cleanup treats it as
 * opaque. While stopped, attachment/cleanup waits for the queue to drain.
 *
 * Copies the argument structure into one temporary allocation, freed by the
 * event after attachment or cleanup. Allocation failure follows the queue's
 * fatal policy. A 0 return does not promise IO allocation will succeed later;
 * that failure also runs rejection cleanup with io = NULL. No IO pointer or
 * reference is returned. Validation is O(FIO_IO2_LAYERS_MAX squared); enqueue
 * is O(1) amortized.
 */
SFUNC int fio_io2_attach(fio_io2_attach_args_s args);
#define fio_io2_attach(...) fio_io2_attach((fio_io2_attach_args_s){__VA_ARGS__})

/**
 * Synchronous attachment; call only on the reactor thread. Consumes arguments
 * under the same ownership and rejection-cleanup contract as fio_io2_attach,
 * but cleanup completes before a NULL return. Returns NULL for argument or IO
 * allocation failure; otherwise returns a reactor-owned IO borrowed until the
 * next reactor event. No owned reference is returned.
 *
 * Initializes all supplied layer data, then calls on_attach bottom-up and saves
 * pdata on return. A NULL callback preserves initial data. Protocols cannot
 * refuse attachment: even after a close request every supplied layer completes
 * attachment before invalidation, unlinking or release of the open reference.
 * Data dispatch waits until attachment completes; handshake success is not
 * implied. Final cleanup uses on_close, never on_detach. Validation is bounded
 * as above; allocation, initialization and callbacks run inline.
 */
SFUNC fio_io2_s *fio_io2_attach_unsafe(fio_io2_attach_args_s args);
#define fio_io2_attach_unsafe(...)                                            \
  fio_io2_attach_unsafe((fio_io2_attach_args_s){__VA_ARGS__})

/**
 * Queues a protocol above the current top. Always queues, even on the reactor
 * thread; no attachment callback runs inline. Its initial `pdata` is NULL.
 * Call on the reactor thread.
 *
 * Returns 0 if queued, or -1 for NULL arguments or a closing IO. The command
 * retains the IO and borrows `protocol`. Commands run in FIFO order outside
 * callbacks. A closing IO discards them; a duplicate definition or a full stack
 * aborts an open IO. A successful attachment cannot be refused; a close request
 * takes effect after its `on_attach` returns. O(1) to enqueue, O(layers) to
 * execute.
 */
SFUNC int fio_io2_protocol_push(fio_io2_protocol_s *protocol, fio_io2_s *io);

/**
 * Queues replacement of the top non-transport protocol, under the same command
 * and return contract as `fio_io2_protocol_push`. Execution detaches the old
 * definition, attaches the new one and preserves unread input. It does not call
 * `on_finish` or `on_close`, flush old output or wait for lower-layer output.
 * Protocol 0 cannot be replaced.
 *
 * - Hand all old-top output below that layer before requesting replacement.
 *   Residual old-top output at execution is a protocol error and aborts the IO.
 *   A successful `event.write` hands work to the lower route, and a NULL
 *   `on_write` forwards there directly. Queueing `fio_io2_write2` then `set` is
 *   therefore safe only with a NULL `on_write`; otherwise dispatch may still be
 *   waiting.
 * - For HTTP upgrades, forward the complete 101 response before requesting
 *   `set`, and queue new-protocol writes after it. Suspend input before
 *   returning unread upgraded bytes from the old `on_data`. The new protocol
 *   normally resumes input in `on_attach`; replacement itself neither suspends
 *   nor resumes input.
 * - The old definition stays borrowed until `on_detach` returns. The IO keeps
 *   its activity timestamp. The new layer starts with NULL `pdata`; if its
 *   `on_attach` closes the IO, attachment completes before teardown and the old
 *   definition is not restored.
 * - Use env for handoff data that must survive a detached protocol or a
 *   discarded command.
 */
SFUNC int fio_io2_protocol_set(fio_io2_protocol_s *protocol, fio_io2_s *io);

/**
 * Returns the borrowed current top definition, or NULL. Queued changes have no
 * effect until executed. O(layers), bounded by `FIO_IO2_LAYERS_MAX`.
 */
SFUNC fio_io2_protocol_s *fio_io2_protocol(fio_io2_s *io);

/**
 * Replaces the application hint and returns its old value without cleanup. Call
 * on the reactor thread. O(1).
 */
SFUNC void *fio_io2_udata_set(fio_io2_s *io, void *udata);

/** Returns the borrowed application hint. Call on the reactor thread. O(1). */
SFUNC void *fio_io2_udata(fio_io2_s *io);

/**
 * Returns a diagnostic descriptor, or INVALID for closed or custom transports.
 * Use it for options and addresses, never to bypass the transport's IO. O(1).
 */
SFUNC fio_socket_i fio_io2_fd(fio_io2_s *io);

/**
 * Queries the first defining layer from the top down. Returns 0 for an item, or
 * -1 when done or `dest` is NULL. Start with a zeroed `dest`; at most 128 items
 * are exposed. Borrowed result fields expire at the next peer query on any IO,
 * at connection close, or when the callback or task that made the query
 * returns.
 *
 * A layer with a live event is queried with that event as const, so `pdata` is
 * current; otherwise the core supplies an empty read-only event. The query
 * reads only `io`, `protocol` and `pdata`, and cannot mutate state, dispatch
 * work or issue another peer query. Protocols return -1 while their `pdata` is
 * not ready. No allocation; O(layers + callback depth).
 */
SFUNC int fio_io2_peer_info_next(fio_x509_cert_s *dest, fio_io2_s *io);

/**
 * Resets idle activity and moves the IO to the tail of its top protocol's
 * activity list. Useful IO also touches; callbacks making no progress do not.
 * Call on the reactor thread. O(layers).
 */
SFUNC void fio_io2_touch(fio_io2_s *io);

/* *****************************************************************************
Writing and delivering
***************************************************************************** */

/**
 * Queues application output for the top protocol. Thread-safe. Always queues,
 * even on the reactor thread; FIFO order with protocol changes decides which
 * top receives the write. The caller keeps the IO alive; the queued command
 * holds its own reference until processed.
 *
 * Returns 0 once the complete submission is queued (not consumed or sent), or
 * -1 on preparation failure, releasing transferred arguments. Copy or dup
 * failure also queues an abort.
 *
 * - Memory with `dealloc` transfers its allocation on every path, including
 *   errors; the callback receives the original `buf` once, not `buf + offset`.
 *   Memory without `dealloc` is copied. `copy` also requests copying and
 *   requires `dealloc = NULL`.
 * - A file transfers with `copy = 0`, or is duplicated with `copy` set
 *   (duplication shares file contents, not a snapshot).
 * - A non-NULL `buf` selects memory and ignores `fd`. Empty descriptions use
 *   `fd = -1` and zero offset and length; they still release transferred
 *   resources.
 * - Offset, length and their sum must fit `SIZE_MAX`. Invalid metadata, file
 *   failure or backlog allocation failure abort an open IO when processed; a
 *   closed IO discards and releases the submission.
 * - File length counts as pending bytes without allocating them. Pace producers
 *   through `fio_io2_backlog` or `on_ready`; the task queue is not bounded by
 *   `output_max`.
 *
 * Copying is O(len); transfer and file submission are O(1) and read no file
 * contents.
 */
SFUNC int fio_io2_write2(fio_io2_s *io, fio_io2_write_args_s args);
#define fio_io2_write2(io, ...)                                                \
  fio_io2_write2(io, (fio_io2_write_args_s){__VA_ARGS__})

/**
 * Writes memory using the ordinary copy policy. Evaluates each argument once.
 */
#define fio_io2_write(io, buf_, len_)                                          \
  fio_io2_write2(io, .buf = (char *)(buf_), .fd = -1, .len = (len_))

/**
 * Sends exactly `len_` bytes and consumes `fd_` on every path. To keep the
 * original descriptor, use `fio_io2_write2` with `copy` set. Evaluates each
 * argument once.
 */
#define fio_io2_sendfile(io, fd_, offset_, len_)                               \
  fio_io2_write2(io, .fd = (fd_), .offset = (offset_), .len = (len_))

/* *****************************************************************************
Lifetime and flow control
***************************************************************************** */

/**
 * Queues a graceful close. Thread-safe and idempotent; O(1). Always queues,
 * even on the reactor thread, so it cannot overtake earlier writes. Writes
 * queued before it are processed first; later application work is discarded.
 *
 * Each layer, in turn, drains its earlier output, calls its `on_finish` once,
 * then drains its final output before the next layer down finishes. Lower
 * control input may continue meanwhile, but finalizers cannot wait for a new
 * peer reply. This application-requested close stops application input when its
 * command runs; transport EOF instead lets queued input drain.
 *
 * Closing IOs stay on their top protocol's activity list. A stalled close
 * aborts at the shorter of the protocol's idle timeout and `shutdown_timeout`;
 * reactor shutdown has its own global deadline. The final `on_close` still
 * waits for destruction.
 */
SFUNC void fio_io2_close(fio_io2_s *io);

/**
 * Aborts the connection. Thread-safe and idempotent; O(1). Outside attachment,
 * it stops dispatch immediately on the reactor thread; elsewhere it queues an
 * abort command.
 * Active callbacks unwind and save `pdata` first. During attachment, an abort
 * only records the request: every supplied layer completes `on_attach` with
 * the pre-abort state and normal dispatchers. Terminal state, `is_open` becoming
 * false, write rejection, protocol 0 cancellation and unlinking wait until the
 * whole attachment completes. After the abort request, new routed data is
 * retained for disposal rather than dispatched. Effects children already
 * accepted before the request cannot be undone.
 *
 * Protocol 0 stops submissions and requests cancellation. Each submitted
 * operation keeps its IO reference and packets until it actually completes, not
 * merely until cancellation is acknowledged; late completions only release
 * resources.
 *
 * The IO is unlinked from its top protocol and the reactor's open reference is
 * released after callbacks unwind. The last reference schedules destruction on
 * the reactor: `on_close` for each layer, top-down, then environment, backlog
 * and IO storage cleanup. `on_detach` is never called, and no ordinary callback
 * runs afterwards.
 */
SFUNC void fio_io2_close_now(fio_io2_s *io);

/**
 * Returns an owned reference to a borrowed live IO. Thread-safe; O(1). Keeps
 * storage and final cleanup alive, not a particular attachment or event view.
 * Final cleanup callbacks must not duplicate the IO.
 */
SFUNC fio_io2_s *fio_io2_dup(fio_io2_s *io);

/**
 * Consumes an owned reference by queueing its release on the reactor.
 * Thread-safe; O(1); does not itself close an open IO. While the reactor is
 * stopped, the release runs once its queue is drained.
 */
SFUNC void fio_io2_free(fio_io2_s *io);

/**
 * Suspends application `on_data`. Lower control layers may continue within
 * their input bounds. Reactor thread; idempotent.
 */
SFUNC void fio_io2_suspend(fio_io2_s *io);

/**
 * Resumes application input. Reactor thread; idempotent. Suspension carries
 * across top-protocol replacement.
 */
SFUNC void fio_io2_unsuspend(fio_io2_s *io);

/** Returns whether application input is suspended. Reactor thread; O(1). */
SFUNC int fio_io2_is_suspended(fio_io2_s *io);

/**
 * Queues a retry of both data handlers for an attached definition, or for all
 * attachments when `protocol` is NULL. Call on the reactor thread; O(layers).
 *
 * The command waits until callbacks unwind and skips detached definitions.
 * Handlers receive an empty window (`{ .fd = -1 }`). Use it to flush private
 * work after a known trigger (handshake, timer or downstream progress), not to
 * poll: a callback making no progress cannot schedule its own immediate retry.
 * Application input still honors suspension. Retries stop after abort or
 * `on_finish`.
 */
SFUNC void fio_io2_protocol_schedule(fio_io2_protocol_s *protocol,
                                     fio_io2_s *io);

/**
 * Returns the CLOSING, READ_CLOSED, WRITE_CLOSED and SUSPENDED state flags
 * only; private work flags are excluded. Reactor thread; O(1).
 */
SFUNC uint32_t fio_io2_state(fio_io2_s *io);

/**
 * Returns whether the IO is open for new application work. Returns 0 after
 * closure, even while retained queued work drains. It does not say whether the
 * object is safe to free; references control its lifetime. A queued close takes
 * effect when processed. Reactor thread; O(1).
 */
SFUNC int fio_io2_is_open(fio_io2_s *io);

/**
 * Returns output bytes waiting in core queues across all layers. Excludes
 * submitted operations, unprocessed application commands and codec-private
 * buffers. File ranges contribute their remaining length, not a memory
 * reservation. A packet moving between layers is not counted twice. Reactor
 * thread; O(1).
 *
 * This is a producer-pacing snapshot, not an allocation cap, socket writability
 * or peer receipt. Workers should defer a query task rather than read
 * reactor-owned accounting directly.
 */
SFUNC size_t fio_io2_backlog(fio_io2_s *io);

/** Does nothing. O(1). */
SFUNC void fio_io2_noop(fio_io2_s *io);

/* *****************************************************************************
Scheduling and protocol definition
***************************************************************************** */

/**
 * Queues a task in FIFO order and wakes the reactor. Thread-safe; never runs
 * inline. The task owns its arguments and releases them when done; retain IO
 * references explicitly. O(1) amortized; allocation failure follows the queue
 * policy.
 */
SFUNC void fio_io2_defer(void (*task)(void *, void *),
                         void *udata1,
                         void *udata2);

/**
 * Schedules a timer under `fio_timer_schedule`'s ownership and cancellation
 * contract.
 */
SFUNC void fio_io2_run_every(fio_timer_schedule_args_s args);
#define fio_io2_run_every(...)                                                 \
  fio_io2_run_every((fio_timer_schedule_args_s){__VA_ARGS__})

/**
 * Returns the borrowed task queue. Prefer `fio_io2_defer`, which also wakes an
 * idle reactor. O(1).
 */
SFUNC fio_queue_s *fio_io2_queue(void);

/**
 * Shared protocol definition. Zero-initialize before first use. Callbacks and
 * options must not change while attached; `reserved` belongs to the reactor.
 * Every layer receives events with its own `pdata`, while only the top protocol
 * owns the IO's activity-list membership and timeout policy.
 */
struct fio_io2_protocol_s {
  /** Reactor-owned membership and registration state; callers leave it zero. */
  struct {
    /** IOs whose current top is this protocol, ordered by activity. */
    FIO_LIST_HEAD ios;
    /** Membership in the reactor's registered-protocol list. */
    FIO_LIST_NODE protocols;
    /** Internal registration flags. */
    uintptr_t flags;
  } reserved;
  /**
   * Called once per attachment. `pdata` starts with this layer's value from
   * attachment arguments, or NULL for a queued push/replacement. Assign owned
   * state to `event.pdata`; release any initial state replaced here. Attachment
   * cannot be refused: closing the IO takes effect only after all supplied layers
   * complete attachment. Attachment proceeds bottom-up: routed output may run
   * in initialized lower layers, while input for a not-yet-initialized layer
   * waits until that layer completes attachment. NULL keeps the initial data
   * without a callback.
   */
  void (*on_attach)(fio_io2_event_s *event);
  /**
   * Releases attachment state when this protocol is replaced, not when the IO
   * is destroyed. Writeback is ignored. Replacement never calls `on_close`.
   */
  void (*on_detach)(fio_io2_event_s *event);
  /**
   * Consumes borrowed, writable input by advancing the payload. The core
   * repeats the call while progress is made and bytes remain. Without progress,
   * wait for more input or an explicit `fio_io2_protocol_schedule` rather than
   * polling.
   *
   * Queued input work may run after transport closure; test `is_open` to
   * process EOF-delimited input. Each callback still receives a fresh, borrowed
   * event, and an abort discards pending input. NULL forwards bytes through a
   * transform and discards them at the application.
   */
  void (*on_data)(fio_io2_event_s *event);
  /**
   * Consumes one borrowed output range. Memory is read-only; files are offered
   * only when `accepts_files` is set (memory-only handlers receive file blocks
   * loaded asynchronously). NULL forwards either kind below this attachment; a
   * custom transport with no handler discards it.
   *
   * Bound any private buffering. Flush now, or arrange a known external trigger
   * for `fio_io2_protocol_schedule`. Graceful close calls `on_finish` for the
   * final flush; replacement requires flushing before requesting `set`. The
   * built-in transport owns submitted packets until they actually complete, so
   * callbacks never retain borrowed descriptors or bytes.
   */
  void (*on_write)(fio_io2_event_s *event);
  /**
   * Called on the current top when pending output falls from above
   * `ready_limit` to at or below it. Notifications coalesce. Signals producer
   * pacing only, not codec-private drainage, socket writability or peer
   * delivery.
   */
  void (*on_ready)(fio_io2_event_s *event);
  /**
   * Called when the top protocol's idle timeout expires, after the core
   * confirms the IO is still idle under this protocol. NULL aborts; otherwise
   * touch or close explicitly. Callbacks making no progress are not activity.
   * Closing IOs abort directly at the shorter of this timeout and
   * `shutdown_timeout`, without calling `on_timeout`.
   */
  void (*on_timeout)(fio_io2_event_s *event);
  /** Called before graceful close during reactor shutdown. NULL skips it. */
  void (*on_shutdown)(fio_io2_event_s *event);
  /**
   * Called once after this attachment's earlier output drains during graceful
   * close. Flush private output below this layer without waiting for new peer
   * replies. Replacement does not call it. NULL skips it.
   */
  void (*on_finish)(fio_io2_event_s *event);
  /**
   * Releases this layer's data. Also called for rejected attachment arguments
   * without on_attach: io is NULL, pdata is the submitted value, and udata is
   * the application hint. Release only this entry's owned data; the application
   * owner releases the single shared udata hint exactly once, even when a
   * rejected stack repeats its definition. Lower layers treat udata as opaque
   * during cleanup. No IO API calls are allowed with NULL io.
   *
   * For attached IOs, this is the final callback at destruction, top-down on the
   * reactor after all retained tasks and operations finish. Release `pdata`
   * here; no `on_detach` follows and writeback is ignored. Do not emit IO,
   * queue work, retain events or resurrect references.
   */
  void (*on_close)(fio_io2_event_s *event);
  /**
   * Optional read-only peer query. Reads only `io`, `protocol` and `pdata`;
   * does not allocate, mutate, dispatch or recurse. May borrow an existing live
   * event.
   */
  int (*peer_info_next)(fio_x509_cert_s *dest, const fio_io2_event_s *event);
  /** Receives a pubsub message, borrowed for the callback. */
  void (*on_pubsub)(fio_pubsub_msg_s *msg);
  /** Receives user event 1, under the existing user-event contract. */
  void (*on_user1)(fio_io2_s *io, void *user_data);
  /** Receives user event 2, under the existing user-event contract. */
  void (*on_user2)(fio_io2_s *io, void *user_data);
  /** Receives user event 3, under the existing user-event contract. */
  void (*on_user3)(fio_io2_s *io, void *user_data);
  /** Reserved application-event callback. */
  void (*on_reserved)(fio_io2_s *io, void *user_data);
  /**
   * Idle timeout in milliseconds while this protocol is the top. Zero uses
   * `timeout_max`; a nonzero value is clamped to it. Lower transforms arrange
   * protocol-specific timers through their own state.
   */
  uint32_t timeout;
  /**
   * Nonzero lets `on_write` receive files as well as memory; such a handler
   * must not block reading files. Zero requests asynchronous materialization
   * before a defined `on_write`; a NULL handler always forwards files
   * unchanged.
   */
  uint8_t accepts_files;
};

/**
 * Visits non-terminal IOs whose current top is `protocol`, stopping at the tail
 * recorded at entry. Returns the number visited. Call on the reactor thread;
 * O(visited IOs).
 *
 * The task may touch or close its own IO; other membership changes are
 * deferred. Arguments are borrowed; retaining an IO requires `fio_io2_dup`. No
 * `pdata` lookup is provided.
 */
SFUNC size_t fio_io2_protocol_each(fio_io2_protocol_s *protocol,
                                   void (*task)(fio_io2_s *, void *),
                                   void *udata2);

/* *****************************************************************************
Connection Object Links / Environment
***************************************************************************** */

/** Named arguments for the `fio_io2_env_set` function. */
typedef struct {
  /** A numerical type filter. Defaults to 0; negative values are reserved. */
  intptr_t type;
  /**
   * The name of the link. The name and type together uniquely identify the
   * object.
   */
  fio_buf_info_s name;
  /** The object being linked to the IO object. */
  void *udata;
  /**
   * Releases `udata`. Called when the IO object is freed (its last reference is
   * released), or when the entry is removed or replaced.
   */
  void (*on_close)(void *data);
  /**
   * Set to 1 if the name string stays valid for as long as the entry exists, so
   * it can be borrowed instead of copied.
   */
  uint8_t const_name;
} fio_io2_env_set_args_s;

/**
 * Named arguments for `fio_io2_env_get`, `fio_io2_env_unset` and
 * `fio_io2_env_remove`.
 */
typedef struct {
  /** The numerical type filter used with `fio_io2_env_set`. */
  intptr_t type;
  /** The object's name, as used with `fio_io2_env_set`. */
  fio_buf_info_s name;
} fio_io2_env_get_args_s;

/**
 * Returns the `udata` linked to the IO under the given type and name, or NULL.
 * Thread-safe, but the result is borrowed: the caller must synchronize with any
 * concurrent removal or replacement. A NULL `io` selects the global
 * environment.
 */
SFUNC void *fio_io2_env_get(fio_io2_s *io, fio_io2_env_get_args_s);
#define fio_io2_env_get(io, ...)                                               \
  fio_io2_env_get(io, (fio_io2_env_get_args_s){__VA_ARGS__})

/**
 * Links an object to the IO's lifetime. Thread-safe; takes ownership of
 * `udata`. An existing entry with the same type and name is replaced and its
 * `on_close` is called, on the calling thread and outside the map lock.
 *
 * `on_close` otherwise runs on the reactor thread when the IO is freed (its
 * last reference is released), not when the connection closes, so tasks that
 * still hold a reference can reach the env. If `io` is NULL, the value is
 * stored in the global environment and `on_close` runs when the process exits.
 * Allocation failure is fatal.
 *
 * **Note**: a value must not hold a reference to its own IO; that would prevent
 * the IO and its env from ever being destroyed.
 */
SFUNC void fio_io2_env_set(fio_io2_s *io, fio_io2_env_set_args_s);
#define fio_io2_env_set(io, ...)                                               \
  fio_io2_env_set(io, (fio_io2_env_set_args_s){__VA_ARGS__})

/**
 * Unlinks an object without calling its `on_close`; cleanup becomes the
 * caller's responsibility. Thread-safe. Returns 0 on success, or -1 if the
 * object was not found.
 */
SFUNC int fio_io2_env_unset(fio_io2_s *io, fio_io2_env_get_args_s);
#define fio_io2_env_unset(io, ...)                                             \
  fio_io2_env_unset(io, (fio_io2_env_get_args_s){__VA_ARGS__})

/**
 * Removes an object and calls its `on_close` on the calling thread.
 * Thread-safe. Returns 0 on success, or -1 if the object was not found.
 */
SFUNC int fio_io2_env_remove(fio_io2_s *io, fio_io2_env_get_args_s);
#define fio_io2_env_remove(io, ...)                                            \
  fio_io2_env_remove(io, (fio_io2_env_get_args_s){__VA_ARGS__})

/* *****************************************************************************
TLS Settings (unchanged builder) and the TLS Layer Backend
***************************************************************************** */

/** Creates a new TLS settings object. Release it with `fio_io2_tls_free`. */
SFUNC fio_io2_tls_s *fio_io2_tls_new(void);

/**
 * Applies a parsed URL's TLS hints to `target_or_null` and returns that same
 * reference. If the target is NULL and TLS is requested, creates an owned
 * settings object; otherwise NULL stays NULL. Does not duplicate or consume an
 * existing target reference.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_from_url(fio_io2_tls_s *target_or_null,
                                          fio_url_s url);

/** Increases the object's reference count and returns the object. */
SFUNC fio_io2_tls_s *fio_io2_tls_dup(fio_io2_tls_s *);

/**
 * Decreases the object's reference count, freeing it when no references remain.
 */
SFUNC void fio_io2_tls_free(fio_io2_tls_s *);

/**
 * TLS-local named storage. Keys are exact (binary-safe) name/type pairs.
 * Lookups do not lock: populate before sharing with listeners/connections,
 * then only read until final cleanup. Mutations require exclusive access.
 * NULL tls never selects the global environment.
 * Payload aliases, type namespaces and cleanup dependencies belong to callers.
 */

/**
 * Returns borrowed data, or NULL for an absent entry or NULL tls. The result
 * lasts until replacement/removal or final TLS release. No allocation; expected
 * O(name.len). Unlike SNI lookup, names are byte-exact and case-sensitive.
 */
SFUNC void *fio_io2_tls_env_get(fio_io2_tls_s *tls, fio_io2_env_get_args_s);
#define fio_io2_tls_env_get(tls, ...)                                          \
  fio_io2_tls_env_get(tls, (fio_io2_env_get_args_s){__VA_ARGS__})

/**
 * Stores an owned value using the existing env argument fields. Copies the
 * binary key unless const_name is set; borrowed keys must outlive the entry.
 * Replacement releases the old value through on_close. A value with neither
 * data nor callback is ignored. NULL tls releases the supplied value without
 * storing it. NULL key buffers with nonzero length, or lengths above
 * UINT32_MAX, also release the supplied value without storing it. Allocation
 * failure is fatal after releasing the supplied value. Expected amortized
 * O(name.len), may allocate; callbacks run synchronously on the calling thread,
 * including final TLS release. No payload references are added. Never retain a
 * reference from a value to its own owning TLS object.
 */
SFUNC void fio_io2_tls_env_set(fio_io2_tls_s *tls, fio_io2_env_set_args_s);
#define fio_io2_tls_env_set(tls, ...)                                          \
  fio_io2_tls_env_set(tls, (fio_io2_env_set_args_s){__VA_ARGS__})

/**
 * Unlinks an entry without invoking on_close; the caller owns its cleanup.
 * Returns 0, or -1 if absent/tls is NULL. No allocation; expected O(name.len).
 */
SFUNC int fio_io2_tls_env_unset(fio_io2_tls_s *tls, fio_io2_env_get_args_s);
#define fio_io2_tls_env_unset(tls, ...)                                        \
  fio_io2_tls_env_unset(tls, (fio_io2_env_get_args_s){__VA_ARGS__})

/**
 * Unlinks an entry and invokes on_close synchronously. Returns 0, or -1 if
 * absent/tls is NULL. No allocation; expected O(name.len), plus callback work.
 * Final cleanup detaches entries before calling back; callbacks may unlink
 * aliases, but cannot rely on their presence or on destruction order.
 */
SFUNC int fio_io2_tls_env_remove(fio_io2_tls_s *tls, fio_io2_env_get_args_s);
#define fio_io2_tls_env_remove(tls, ...)                                       \
  fio_io2_tls_env_remove(tls, (fio_io2_env_get_args_s){__VA_ARGS__})

/**
 * Registers a prepared credential/alias in TLS storage using env fields.
 * Lowercases and copies name, ignoring const_name. Accepts 1..255 printable
 * ASCII bytes; '*' is allowed only as a leading '*.' with a nonempty suffix.
 * An empty name registers the default for this type. Names are DNS selection
 * keys, not parsed/verified certificates; callers register each desired SAN.
 * Duplicate normalized names replace the old entry, as env_set does.
 * Returns 0, or -1 for NULL tls / invalid name, releasing the supplied value
 * through on_close on failure. Allocation failure follows env_set policy.
 * May allocate; expected amortized O(name.len), plus callback work. Call during
 * setup.
 */
SFUNC int fio_io2_tls_sni_add(fio_io2_tls_s *tls, fio_io2_env_set_args_s);
#define fio_io2_tls_sni_add(tls, ...)                                          \
  fio_io2_tls_sni_add(tls, (fio_io2_env_set_args_s){__VA_ARGS__})

/**
 * Returns borrowed prepared data for name/type: case-insensitive exact match,
 * then a single-label wildcard, then the empty-name default or first non-NULL
 * value stored for this type. Empty/malformed names select that default.
 * No type match / NULL tls returns NULL. No allocation or file/certificate
 * parsing. Expected O(name.len) with an explicit default; otherwise fallback
 * scans entries in registration order, O(entries + name.len).
 * Lookup never mutates storage. Returned data has env_get lifetime.
 */
SFUNC void *fio_io2_tls_sni_find(fio_io2_tls_s *tls, fio_io2_env_get_args_s);
#define fio_io2_tls_sni_find(tls, ...)                                         \
  fio_io2_tls_sni_find(tls, (fio_io2_env_get_args_s){__VA_ARGS__})

/** Borrowed certificate configuration; not a parsed credential. */
typedef struct {
  /** Lowercased selection name, or NULL for the unnamed default. */
  const char *server_name;
  /** Certificate path, or NULL if unspecified. */
  const char *public_cert_file;
  /** Private key path, or NULL if unspecified. */
  const char *private_key_file;
  /** Private key password, or NULL if unspecified. */
  const char *pk_password;
} fio_io2_tls_cert_s;

/**
 * Gets configuration at a dense zero-based index in tls_each visitation order.
 * Returns 0; -1 for NULL tls/out or an invalid index (clears non-NULL out).
 * Strings last until any configuration mutation or final TLS release. O(1);
 * no allocation, file access or parsing. Adding names appends; replacement
 * keeps the index. Do not mutate configuration while consumers use it.
 */
SFUNC int fio_io2_tls_cert(const fio_io2_tls_s *tls,
                           size_t index,
                           fio_io2_tls_cert_s *out);

/**
 * Finds a configuration index: exact, single-label wildcard, then default
 * (unnamed entry, else index 0). Empty/malformed names select the default.
 * Returns SIZE_MAX for NULL tls / no configured certificates. Expected
 * O(name_len). Does not allocate, mutate tls, access files or parse
 * credentials. Use sni_find instead to retrieve prepared data from TLS-local
 * storage.
 */
SFUNC size_t fio_io2_tls_cert_find(const fio_io2_tls_s *tls,
                                   const char *server_name,
                                   size_t name_len);

/**
 * Adds a certificate for `server_name` (SNI support). Same contract as the
 * existing TLS API.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_cert_add(fio_io2_tls_s *,
                                          const char *server_name,
                                          const char *public_cert_file,
                                          const char *private_key_file,
                                          const char *pk_password);

/**
 * Adds an ALPN protocol callback. `on_selected` runs on the reactor thread
 * after the handshake and normally calls `fio_io2_protocol_push(protocol, io)`.
 * The TLS layer owns application selection, including its no-ALPN/default
 * policy, and must arrange application attachment before delivering plaintext.
 * The core neither interprets ALPN nor reserves an application slot.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_alpn_add(fio_io2_tls_s *tls,
                                          const char *protocol_name,
                                          void (*on_selected)(fio_io2_s *));

/**
 * Calls the registered ALPN callback synchronously on the reactor thread and
 * returns 0. Returns -1 if `tls` or `protocol_name` is NULL, `name_length`
 * exceeds 255, or the name is not registered.
 */
SFUNC int fio_io2_tls_alpn_select(fio_io2_tls_s *tls,
                                  const char *protocol_name,
                                  size_t name_length,
                                  fio_io2_s *);

/**
 * Adds a trusted certificate; a NULL file adds the system trust store. Same
 * contract as the existing TLS API.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_trust_add(fio_io2_tls_s *,
                                           const char *public_cert_file);

/**
 * Sets the SNI host name a TLS client sends. Same contract as the existing TLS
 * API.
 */
SFUNC fio_io2_tls_s *fio_io2_tls_sni_set(fio_io2_tls_s *tls,
                                         const char *hostname,
                                         size_t hostname_len);

/** Returns the number of certificates added with `fio_io2_tls_cert_add`. */
SFUNC uintptr_t fio_io2_tls_cert_count(fio_io2_tls_s *tls);

/** Returns the number of registered ALPN protocol names. */
SFUNC uintptr_t fio_io2_tls_alpn_count(fio_io2_tls_s *tls);

/** Returns the number of trust entries added with `fio_io2_tls_trust_add`. */
SFUNC uintptr_t fio_io2_tls_trust_count(fio_io2_tls_s *tls);

/** Named arguments for `fio_io2_tls_each`; also passed to each callback. */
typedef struct fio_io2_tls_each_s {
  /** The TLS settings to visit. */
  fio_io2_tls_s *tls;
  /** Opaque user data for the callbacks. */
  void *udata;
  /** Second opaque user data pointer. */
  void *udata2;
  /**
   * Called for each certificate; strings are borrowed. Return 0 to continue, or
   * nonzero to stop.
   */
  int (*each_cert)(struct fio_io2_tls_each_s *,
                   const char *server_name,
                   const char *public_cert_file,
                   const char *private_key_file,
                   const char *pk_password);
  /**
   * Called for each ALPN protocol; strings are borrowed. Return 0 to continue,
   * or nonzero to stop.
   */
  int (*each_alpn)(struct fio_io2_tls_each_s *,
                   const char *protocol_name,
                   void (*on_selected)(fio_io2_s *));
  /**
   * Called for each trust entry; the string is borrowed. Return 0 to continue,
   * or nonzero to stop.
   */
  int (*each_trust)(struct fio_io2_tls_each_s *, const char *public_cert_file);
} fio_io2_tls_each_s;

/**
 * Visits certificates, ALPN protocols and trust entries, in that order.
 * Callback arguments are borrowed for the call. Returns 0 on completion, or -1
 * for a NULL `tls`, an interrupted visit or an incomplete trust configuration.
 * Setup callbacks may populate TLS-local env/SNI storage; configuration entries
 * must not be added/replaced during a visit. Earlier stored values remain owned
 * by tls if a later callback stops the visit (there is no rollback).
 */
SFUNC int fio_io2_tls_each(fio_io2_tls_each_s);
#define fio_io2_tls_each(tls_, ...)                                            \
  fio_io2_tls_each(((fio_io2_tls_each_s){.tls = tls_, __VA_ARGS__}))

/* *****************************************************************************
Reactor settings
***************************************************************************** */

/**
 * Reactor-wide settings. Zero fields passed to `fio_io2_settings` leave their
 * current values unchanged. The limit macros provide the initial values and IO
 * objects keep no private copies. These settings do not bound codec,
 * environment, submitted-operation or task-queue allocations.
 */
typedef struct {
  /** The default protocol layer for managing socket IO. */
  fio_io2_protocol_s *sockets;
  /** The default protocol layer for managing file IO. */
  fio_io2_protocol_s *files;
  /** The default protocol layer for TLS encryption (sockets). */
  fio_io2_protocol_s *tls;
  /** Maximum bytes per new read or materialized file block. */
  size_t read_size;
  /** Buffered-input high-water mark at one attachment. */
  size_t input_max;
  /** Pending-output high-water mark used to pace producers. */
  size_t output_max;
  /** Advisory queued-packet high-water mark, reserved for producer pacing. */
  size_t packets_max;
  /** Pending-output low-water mark for on_ready. */
  size_t ready_limit;
  /** Graceful close and reactor shutdown timeout, in milliseconds. */
  size_t shutdown_timeout;
  /** Maximum idle timeout, in milliseconds. */
  uint32_t timeout_max;
  /** Positive restart signal number, installed on the next reactor start. */
  int restart_signal;
} fio_io2_settings_s;

/**
 * Merges nonzero fields into the current settings and returns the result;
 * `fio_io2_settings(0)` reads without changing anything. Returns an all-zero
 * struct and changes nothing for invalid limits or a negative restart signal
 * (success has a nonzero `read_size`).
 *
 * - Size thresholds and timeouts must be positive. `read_size` must not exceed
 *   `input_max`, and `ready_limit` must be below `output_max`. A zero initial
 *   `ready_limit` requests notification when output becomes empty. The initial
 *   macro values undergo the same validation at startup.
 * - Zero cannot clear the restart signal or a default protocol pointer, or
 *   disable a timeout. The restart signal is recorded, not checked against the
 *   operating system.
 * - Updated limits apply to subsequent work and discard no queued data. Output
 *   and packet thresholds pace producers; they are not hard bounds on queued
 *   commands, allocation or file length. Running callbacks may cross the input
 *   mark; codecs bound their expansion per window.
 * - `timeout_max` and `shutdown_timeout` apply at the next idle review (an
 *   active global shutdown deadline stays fixed), and `restart_signal` at the
 *   next start. Default protocol pointers apply to future IOs only; they are
 *   borrowed and must outlive their use.
 *
 * Call on the reactor thread or before start; workers defer an update task.
 * Does not allocate, call back, block or take pointer ownership. O(1) and safe
 * to retry. Settings are process-local.
 */
SFUNC fio_io2_settings_s fio_io2_settings(fio_io2_settings_s args);
#define fio_io2_settings(...)                                                  \
  fio_io2_settings((fio_io2_settings_s){__VA_ARGS__})

/* *****************************************************************************
IO Async Queue - Worker Threads for non-IO tasks
***************************************************************************** */

/** A worker queue for tasks that must not block the reactor thread. */
struct fio_io2_async_s {
  /**
   * Queue currently receiving tasks; re-routed by the reactor on start and
   * stop.
   */
  fio_queue_s *q;
  /** Requested number of worker threads. */
  uint32_t count;
  /** The queue served by this object's worker threads. */
  fio_queue_s queue;
  /** Timers scheduled with `fio_io2_async_every`. */
  fio_timer_queue_s timers;
  /** Registration in the reactor's async queue list. */
  FIO_LIST_NODE node;
};

/**
 * Static initializer for an IO async queue; queues should use static storage.
 */
#define FIO_IO2_ASYN_INIT                                                      \
  { 0 }

/** Returns the task queue currently associated with the IO async queue. */
FIO_IFUNC fio_queue_s *fio_io2_async_queue(fio_io2_async_s *q) {
  return q->q; /* the reactor thread re-routes it on start / stop */
}

/**
 * Attaches worker threads to an IO async queue. Call from the reactor thread.
 *
 * A `threads` value of 0 selects one thread. Negative values scale with the CPU
 * count, as `fio_io2_workers` does. Positive values are capped at 4096.
 */
SFUNC void fio_io2_async_attach(fio_io2_async_s *q, int threads);

/** Pushes a task onto an IO async queue (a `fio_queue_push` wrapper). */
#define fio_io2_async(q_, ...)                                                 \
  fio_queue_push(fio_io2_async_queue(q_), __VA_ARGS__)

/**
 * Schedules a timer task on the IO async queue, with the same arguments as
 * `fio_timer_schedule`.
 */
SFUNC void fio_io2_async_every(fio_io2_async_s *q, fio_timer_schedule_args_s);
#define fio_io2_async_every(async, ...)                                        \
  fio_io2_async_every(async, (fio_timer_schedule_args_s){__VA_ARGS__})

/* *****************************************************************************
Callback examples (compile-time API checks, not a TLS implementation)
***************************************************************************** */
#if defined(FIO_IO2_DRAFT_EXAMPLES)
/**
 * Processes one illustrative record with a four-byte header and a four-byte
 * tag. Real TLS authenticates and decrypts before exposing plaintext. With one
 * full record in the source, forwarding may transfer the packet; with trailing
 * records, it copies because unread bytes remain.
 */
FIO_SFUNC void fio_io2_example_data(fio_io2_event_s *event) {
  if (event->payload.len < 16)
    return;
  fio_io2_write_args_s plaintext = event->payload;
  plaintext.offset += 4;
  plaintext.len = 8;
  event->payload.offset += 16;
  event->payload.len -= 16;
  (void)event->deliver(event, plaintext);
  /* The source may have transferred; do not access its bytes again. */
}

/**
 * Forwards a whole output window without taking ownership of its borrowed fd. A
 * file-aware definition sets `accepts_files`; otherwise it receives memory.
 */
FIO_SFUNC void fio_io2_example_write(fio_io2_event_s *event) {
  if (!event->payload.len)
    return;
  fio_io2_write_args_s bytes = event->payload;
  event->payload.offset += bytes.len;
  event->payload.len = 0;
  (void)event->write(event, bytes);
}

/** Stack memory is copied before dispatch returns. */
FIO_SFUNC void fio_io2_example_header(fio_io2_event_s *event) {
  char header[] = "example\r\n";
  (void)event->write(
      event,
      (fio_io2_write_args_s){.buf = header, .len = sizeof(header) - 1});
}

/** Memory consumption may advance buf instead of offset. */
FIO_SFUNC void fio_io2_example_memory(fio_io2_event_s *event) {
  if (!event->payload.len)
    return;
  fio_io2_write_args_s bytes = event->payload;
  event->payload.buf += (size_t)bytes.len;
  event->payload.len = 0;
  (void)event->write(event, bytes);
}

/** Attachment data is assigned through the event, not an external setter. */
FIO_SFUNC void fio_io2_example_attach(fio_io2_event_s *event) {
  /* Replace NULL with a checked protocol-specific allocation. */
  event->pdata = NULL;
}
#endif /* FIO_IO2_DRAFT_EXAMPLES */

#endif /* FIO_IO2_DRAFT_021 */
