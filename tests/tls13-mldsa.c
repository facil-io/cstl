/* *****************************************************************************
Test for fio-stl/190 tls13.h and fio-stl/405 tls13.h - ML-DSA-44 (mldsa44,
0x0904, draft-ietf-tls-mldsa-06) in the native TLS 1.3 backend

Credentials (405, private API): the three RFC 9881 key forms are loaded,
matched against the leaf and stored; mismatched keys, key / leaf type
mismatches, SNI moves, references, allocation failure and the wipe of every
freed key buffer. Protocol (190): CertificateVerify signing / verification
(pure ML-DSA-44, empty context), negotiation, server and client
authentication, ML-DSA-signed certificates, failures (bad signature, wrong
leaf type, scheme not offered, unusable key); 405 IO handshakes (SNI, mTLS);
OpenSSL 3.5+ interoperability both ways (memory BIOs) when available.
Without FIO_MLDSA (not reachable through the FIO_IO bundle) the same
certificates must fail to load at all.
***************************************************************************** */
#include "test-helpers.h"

/* Allocator hook (the modules below): counts the ML-DSA-44 expanded key
 * sized allocations (2560 bytes), can fail them, and counts the frees of
 * such blocks that still hold a non-zero byte. */
static size_t tm_allocs, tm_frees, tm_dirty, tm_fail;
FIO_SFUNC void *tm_realloc(void *ptr, size_t size) {
  if (!ptr && size == 2560) {
    if (tm_fail) {
      --tm_fail;
      return NULL;
    }
    ++tm_allocs;
  }
  return realloc(ptr, size);
}
FIO_SFUNC void tm_free(void *ptr, size_t size) {
  if (ptr && size == 2560) {
    uint8_t any = 0;
    for (size_t i = 0; i < size; ++i)
      any |= ((uint8_t *)ptr)[i];
    ++tm_frees;
    tm_dirty += !!any;
  }
  free(ptr);
}
#undef FIO_MEM_REALLOC
#undef FIO_MEM_FREE
#define FIO_MEM_REALLOC(ptr, old_size, new_size, copy_len)                     \
  tm_realloc((ptr), (new_size))
#define FIO_MEM_FREE(ptr, size) tm_free((ptr), (size))

#define FIO_IO
#define FIO_TLS13
#include FIO_INCLUDE_FILE

#include "mldsa-fixtures.h"

#if defined(H___FIO_MLDSA___H)
FIO_ASSERT_STATIC(FIO_MLDSA44_SECRETKEYBYTES == 2560, "hook block size");
#endif

/* The `p256_by_ml` leaf key (scalar 0x22 * 32), SEC 1 without a public key */
static const char tm_p256_key[] =
    "-----BEGIN EC PRIVATE KEY-----\n"
    "MDECAQEEICIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIiIioAoGCCqGSM49\n"
    "AwEH\n"
    "-----END EC PRIVATE KEY-----\n";

/* *****************************************************************************
Helpers
***************************************************************************** */

static char tm_pem[12288]; /* scratch for joined PEM fixtures */

/** Writes `count` PEM texts to a file named `tmp/fio-tlsml-<tag>-<pid>.pem`. */
FIO_SFUNC void tm_file(char *name, const char *tag, size_t count, ...) {
  va_list ap;
  snprintf(name, 64, "tmp/fio-tlsml-%s-%d.pem", tag, (int)getpid());
  FILE *f = fopen(name, "wb");
  int ok = !!f;
  va_start(ap, count);
  for (size_t i = 0; ok && i < count; ++i) {
    const char *s = va_arg(ap, const char *);
    ok = fwrite(s, 1, strlen(s), f) == strlen(s);
  }
  va_end(ap);
  if (f)
    ok &= !fclose(f);
  FIO_ASSERT(ok, "failed to write %s (tmp/ folder missing?)", name);
}

/** Joins a PEM line array fixture (static scratch, one at a time). */
FIO_SFUNC const char *tm_lines(const char *const *lines) {
  fio___test_mldsa_pem(tm_pem, sizeof(tm_pem), lines);
  return tm_pem;
}

/** A context as `fio___tls13_build_context` allocates it, before loading. */
FIO_SFUNC fio___tls13_context_s *tm_ctx_new(uint8_t is_client) {
  fio___tls13_context_s *ctx =
      (fio___tls13_context_s *)FIO_MEM_REALLOC(NULL, 0, sizeof(*ctx), 0);
  FIO_ASSERT_ALLOC(ctx);
  FIO_LEAK_COUNTER_ON_ALLOC(fio___tls13_context_s);
  FIO_MEMSET(ctx, 0, sizeof(*ctx));
  ctx->ref = 1;
  ctx->is_client = is_client;
  return ctx;
}

/** Returns a TLS object holding the `count` (name, cert, key) triplets. */
FIO_SFUNC fio_io_tls_s *tm_tls(size_t count, ...) {
  va_list ap;
  fio_io_tls_s *tls = fio_io_tls_new();
  va_start(ap, count);
  for (size_t i = 0; i < count; ++i) {
    const char *nm = va_arg(ap, const char *);
    const char *cert = va_arg(ap, const char *);
    const char *key = va_arg(ap, const char *);
    fio_io_tls_cert_add(tls, nm, cert, key, NULL);
  }
  va_end(ap);
  return tls;
}

/** Loads `tls` into a fresh context (private API); returns the context, or
 * NULL after releasing it when loading fails. Frees `tls`. */
FIO_SFUNC fio___tls13_context_s *tm_load(fio_io_tls_s *tls, uint8_t client) {
  fio___tls13_context_s *ctx = tm_ctx_new(client);
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  int r = fio___tls13_context_load_certs(ctx, tls);
  FIO_LOG_LEVEL_SET(lvl);
  fio_io_tls_free(tls);
  if (!r)
    return ctx;
  fio___tls13_context_release(ctx);
  return NULL;
}

/** Public build (native backend): returns 1 when a context was built, then
 * releases it at once (`free_context` defers the release to the IO queue).
 * Frees `tls`. */
FIO_SFUNC int tm_builds(fio_io_tls_s *tls, uint8_t client) {
  fio_io_functions_s fn = fio_tls13_io_functions();
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  void *ctx = fn.build_context(tls, client);
  FIO_LOG_LEVEL_SET(lvl);
  fio_io_tls_free(tls);
  if (!ctx)
    return 0;
  fio___tls13_free_context_task(ctx, NULL);
  return 1;
}

/** ML-DSA-44 key blocks a credential load allocates (none without FIO_MLDSA) */
#if defined(H___FIO_MLDSA___H)
#define TM_ML_BLOCKS 1
#else
#define TM_ML_BLOCKS 0
#endif

/** Public build of a credential set holding one ML-DSA-44 credential. With
 * FIO_MLDSA it must build, storing (then wiping and freeing) exactly one key
 * block; without, it must fail and allocate none. Returns 1 when it does.
 * Frees `tls`. */
FIO_SFUNC int tm_ml_builds(fio_io_tls_s *tls, uint8_t client) {
  size_t a0 = tm_allocs, f0 = tm_frees, d0 = tm_dirty;
  return tm_builds(tls, client) == TM_ML_BLOCKS &&
         tm_allocs - a0 == TM_ML_BLOCKS && tm_frees - f0 == TM_ML_BLOCKS &&
         tm_dirty == d0;
}

/** Asserts no ML-DSA key block is live and every freed one was wiped. */
#define TM_BALANCED(what)                                                      \
  FIO_ASSERT(tm_allocs == tm_frees && !tm_dirty,                               \
             "%s: ML-DSA key blocks allocated %zu, freed %zu, dirty %zu",      \
             (what),                                                           \
             tm_allocs,                                                        \
             tm_frees,                                                         \
             tm_dirty)

/* *****************************************************************************
Test fixtures (files)
***************************************************************************** */

static char tm_ml[64];     /* ml leaf + mlca (ML-DSA leaf, ML-DSA issuer) */
static char tm_mlp[64];    /* ml_by_p256 + p256ca (same key, ECDSA issuer) */
static char tm_ca[64];     /* mlca alone (another ML-DSA-44 key) */
static char tm_p256c[64];  /* p256_by_ml + mlca (P-256 leaf) */
static char tm_p256ca[64]; /* p256ca alone (small P-256 certificate) */
static char tm_p256k[64];  /* the p256_by_ml key */
static char tm_key[3][64]; /* the ml key: seed, expandedKey, both */
static const char *tm_key_pem[3] = {fio___test_mldsa_key_seed,
                                    fio___test_mldsa_key_priv,
                                    fio___test_mldsa_key_both};
static const char *tm_key_nm[3] = {"seed", "expandedKey", "both"};

FIO_SFUNC void tm_files(void) {
  char ca[6144];
  fio___test_mldsa_pem(ca, sizeof(ca), fio___test_mldsa_mlca_lines);
  tm_file(tm_ml, "ml", 2, tm_lines(fio___test_mldsa_ml_lines), ca);
  tm_file(tm_mlp,
          "mlp",
          2,
          fio___test_mldsa_ml_by_p256,
          fio___test_mldsa_p256ca);
  tm_file(tm_ca, "ca", 1, ca);
  tm_file(tm_p256c, "p256c", 2, fio___test_mldsa_p256_by_ml, ca);
  tm_file(tm_p256ca, "p256ca", 1, fio___test_mldsa_p256ca);
  tm_file(tm_p256k, "p256k", 1, tm_p256_key);
  for (size_t i = 0; i < 3; ++i)
    tm_file(tm_key[i], tm_key_nm[i], 1, tm_key_pem[i]);
}

FIO_SFUNC void tm_files_unlink(void) {
  unlink(tm_ml);
  unlink(tm_mlp);
  unlink(tm_ca);
  unlink(tm_p256c);
  unlink(tm_p256ca);
  unlink(tm_p256k);
  for (size_t i = 0; i < 3; ++i)
    unlink(tm_key[i]);
}

/* *****************************************************************************
Public contract: context builds holding ML-DSA-44 certificates succeed (fail
without FIO_MLDSA)
***************************************************************************** */

FIO_SFUNC void tm_test_public(void) {
  /* control: the P-256 leaf issued by the ML-DSA CA builds */
  FIO_ASSERT(tm_builds(tm_tls(1, "localhost", tm_p256c, tm_p256k), 0),
             "P-256 leaf (ML-DSA issuer) and its key should build");
  FIO_ASSERT(tm_builds(tm_tls(1, "localhost", tm_p256c, tm_p256k), 1),
             "client: P-256 leaf (ML-DSA issuer) and its key should build");
  const char *chains[2] = {tm_ml, tm_mlp};
  for (size_t c = 0; c < 2; ++c) {
    for (size_t k = 0; k < 3; ++k) {
      for (uint8_t client = 0; client < 2; ++client) {
        FIO_ASSERT(
            tm_ml_builds(tm_tls(1, "localhost", chains[c], tm_key[k]), client),
            "%s: ML-DSA-44 leaf + %s key build (chain %zu)",
            client ? "client" : "server",
            tm_key_nm[k],
            c);
        /* SNI: an ML-DSA-44 entry anywhere */
        FIO_ASSERT(tm_ml_builds(tm_tls(2,
                                       "a.example.com",
                                       tm_p256c,
                                       tm_p256k,
                                       "localhost",
                                       chains[c],
                                       tm_key[k]),
                                client),
                   "%s: ML-DSA-44 SNI entry (%s key) build",
                   client ? "client" : "server",
                   tm_key_nm[k]);
        FIO_ASSERT(tm_ml_builds(tm_tls(2,
                                       "localhost",
                                       chains[c],
                                       tm_key[k],
                                       "a.example.com",
                                       tm_p256c,
                                       tm_p256k),
                                client),
                   "%s: ML-DSA-44 default entry (%s key) build",
                   client ? "client" : "server",
                   tm_key_nm[k]);
      }
    }
  }
  TM_BALANCED("public builds");
  fprintf(stderr,
          "* native builds with ML-DSA-44 certificates %s: OK\n",
          TM_ML_BLOCKS ? "succeed" : "fail (no FIO_MLDSA)");
}

#if defined(H___FIO_MLDSA___H)
/* *****************************************************************************
Private: loading, matching and storage
***************************************************************************** */

/** Asserts `c` (a context or a cred) holds the ML-DSA key `sk`. */
#define TM_ASSERT_ML_CRED(c, sk, what)                                         \
  do {                                                                         \
    uint8_t z_[65] = {0};                                                      \
    FIO_ASSERT((c)->signature_algo == FIO_TLS13_SIGNATURE_MLDSA44 &&           \
                   (c)->private_key_ext.buf &&                                 \
                   (c)->private_key_ext.len == FIO_MLDSA44_SECRETKEYBYTES &&   \
                   !(c)->private_key_len &&                                    \
                   !FIO_MEMCMP((c)->private_key_ext.buf,                       \
                               (sk),                                           \
                               FIO_MLDSA44_SECRETKEYBYTES) &&                  \
                   FIO___TLS13_CRED_KEY(c).buf == (c)->private_key_ext.buf &&  \
                   FIO___TLS13_CRED_KEY(c).len ==                              \
                       FIO_MLDSA44_SECRETKEYBYTES &&                           \
                   !FIO_MEMCMP((c)->public_key, z_, 65) &&                     \
                   (c)->cert_chain_count == 2,                                 \
               "%s: ML-DSA-44 credential not stored as expected",              \
               (what));                                                        \
  } while (0)

/** Asserts `c` (a context or a cred) holds no key or chain (moved out). */
#define TM_ASSERT_EMPTY_CRED(c, what)                                          \
  FIO_ASSERT(!(c)->signature_algo && !(c)->private_key_ext.buf &&              \
                 !(c)->private_key_ext.len && !(c)->cert_chain &&              \
                 !(c)->cert_chain_count && !(c)->private_key_len,              \
             "%s: moved credential not emptied",                               \
             (what))

FIO_SFUNC void tm_test_store(void) {
  static fio_pem_private_key_s k;
  for (size_t i = 0; i < 3; ++i) {
    FIO_ASSERT(!fio_pem_parse_private_key(&k,
                                          tm_key_pem[i],
                                          FIO_STRLEN(tm_key_pem[i])) &&
                   k.type == FIO_PEM_KEY_MLDSA44,
               "fixture key (%s) should parse",
               tm_key_nm[i]);
    const char *chains[2] = {tm_ml, tm_mlp};
    for (size_t c = 0; c < 2; ++c) {
      for (uint8_t client = 0; client < 2; ++client) {
        size_t a0 = tm_allocs, f0 = tm_frees;
        size_t leak0 = FIO_LEAK_COUNTER_COUNT(fio___tls13_der_buf);
        fio___tls13_context_s *ctx =
            tm_load(tm_tls(1, "localhost", chains[c], tm_key[i]), client);
        FIO_ASSERT(ctx, "%s key + ML-DSA leaf should load", tm_key_nm[i]);
        FIO_ASSERT(tm_allocs == a0 + 1 && tm_frees == f0,
                   "one ML-DSA key block per credential");
        TM_ASSERT_ML_CRED(ctx, k.mldsa44.sk, tm_key_nm[i]);
        FIO_ASSERT(ctx->cert_der.buf == ctx->cert_chain[0].buf,
                   "leaf alias should be set");
        /* references: the key lives until the last one is released */
        FIO_ASSERT(fio___tls13_dup_context(ctx) == ctx, "dup_context");
        fio___tls13_context_release(ctx);
        FIO_ASSERT(tm_frees == f0, "the key must outlive a remaining ref");
        TM_ASSERT_ML_CRED(ctx, k.mldsa44.sk, "after dup + release");
        fio___tls13_context_release(ctx);
        FIO_ASSERT(tm_frees == f0 + 1 && !tm_dirty,
                   "the last release frees the wiped key block");
        FIO_ASSERT(FIO_LEAK_COUNTER_COUNT(fio___tls13_der_buf) == leak0,
                   "key / chain buffers balanced");
      }
    }
  }
  fio_pem_private_key_clear(&k);
  /* control: a P-256 leaf issued by the ML-DSA CA stores no key block */
  fio___tls13_context_s *ctx =
      tm_load(tm_tls(1, "localhost", tm_p256c, tm_p256k), 0);
  FIO_ASSERT(ctx &&
                 ctx->signature_algo ==
                     FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256 &&
                 !ctx->private_key_ext.buf,
             "a P-256 credential should load inline");
  fio___tls13_context_release(ctx);
  TM_BALANCED("stored keys");
  fprintf(stderr, "* ML-DSA-44 keys load, match and are stored: OK\n");
}

FIO_SFUNC void tm_test_mismatch(void) {
  size_t a0 = tm_allocs;
  for (size_t i = 0; i < 3; ++i) {
    for (uint8_t client = 0; client < 2; ++client) {
      FIO_ASSERT(!tm_load(tm_tls(1, "localhost", tm_ca, tm_key[i]), client),
                 "%s key with another ML-DSA-44 certificate must fail",
                 tm_key_nm[i]);
      FIO_ASSERT(!tm_load(tm_tls(1, "localhost", tm_p256c, tm_key[i]), client),
                 "%s ML-DSA-44 key with a P-256 certificate must fail",
                 tm_key_nm[i]);
      /* a leaf smaller than an ML-DSA-44 public key (no over-read) */
      FIO_ASSERT(!tm_load(tm_tls(1, "localhost", tm_p256ca, tm_key[i]), client),
                 "%s ML-DSA-44 key with a small P-256 certificate must fail",
                 tm_key_nm[i]);
    }
  }
  FIO_ASSERT(!tm_load(tm_tls(1, "localhost", tm_ml, tm_p256k), 0),
             "P-256 key with an ML-DSA-44 certificate must fail");
  FIO_ASSERT(
      !tm_load(tm_tls(1, "localhost", tm_mlp, tm_p256k), 0),
      "P-256 key with an ML-DSA-44 (ECDSA issued) certificate must fail");
  FIO_ASSERT(tm_allocs == a0,
             "a rejected key must not reach the key buffer allocation");
  TM_BALANCED("mismatches");
  fprintf(stderr, "* ML-DSA-44 key / leaf mismatches fail: OK\n");
}

FIO_SFUNC void tm_test_sni(void) {
  static fio_pem_private_key_s k[2];
  FIO_ASSERT(!fio_pem_parse_private_key(&k[0],
                                        tm_key_pem[0],
                                        FIO_STRLEN(tm_key_pem[0])) &&
                 !fio_pem_parse_private_key(&k[1],
                                            tm_key_pem[1],
                                            FIO_STRLEN(tm_key_pem[1])),
             "fixture keys should parse");
  { /* P-256 default (first named entry), two ML-DSA-44 SNI entries */
    size_t a0 = tm_allocs, f0 = tm_frees;
    fio___tls13_context_s *ctx = tm_load(tm_tls(3,
                                                "b.example.com",
                                                tm_p256c,
                                                tm_p256k,
                                                "localhost",
                                                tm_ml,
                                                tm_key[0],
                                                "c.example.com",
                                                tm_mlp,
                                                tm_key[1]),
                                         0);
    FIO_ASSERT(ctx && ctx->creds_count == 3 && !ctx->sni.dflt,
               "SNI credentials should load (default: the first)");
    FIO_ASSERT(tm_allocs == a0 + 2, "one key block per ML-DSA-44 entry");
    FIO_ASSERT(ctx->signature_algo ==
                       FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256 &&
                   !ctx->private_key_ext.buf,
               "the P-256 default moves into the context");
    TM_ASSERT_EMPTY_CRED(ctx->creds + 0, "default slot");
    TM_ASSERT_ML_CRED(ctx->creds + 1, k[0].mldsa44.sk, "SNI slot 1 (seed)");
    TM_ASSERT_ML_CRED(ctx->creds + 2, k[1].mldsa44.sk, "SNI slot 2");
    FIO_ASSERT(ctx->creds[1].private_key_ext.buf !=
                   ctx->creds[2].private_key_ext.buf,
               "each SNI entry owns its key block");
    fio___tls13_context_release(ctx);
    FIO_ASSERT(tm_frees == f0 + 2 && !tm_dirty, "SNI key blocks wiped");
  }
  { /* ML-DSA-44 default: the key block moves into the context */
    size_t a0 = tm_allocs, f0 = tm_frees;
    fio___tls13_context_s *ctx = tm_load(tm_tls(2,
                                                "localhost",
                                                tm_ml,
                                                tm_key[1],
                                                "b.example.com",
                                                tm_p256c,
                                                tm_p256k),
                                         0);
    FIO_ASSERT(ctx && ctx->creds_count == 2 && tm_allocs == a0 + 1,
               "SNI credentials should load (ML-DSA-44 default)");
    TM_ASSERT_ML_CRED(ctx, k[1].mldsa44.sk, "moved default");
    TM_ASSERT_EMPTY_CRED(ctx->creds + 0, "moved default slot");
    FIO_ASSERT(ctx->creds[1].signature_algo ==
                       FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256 &&
                   !ctx->creds[1].private_key_ext.buf,
               "the P-256 SNI entry is kept");
    fio___tls13_context_release(ctx);
    FIO_ASSERT(tm_frees == f0 + 1 && !tm_dirty, "moved key block wiped");
  }
  fio_pem_private_key_clear(k);
  fio_pem_private_key_clear(k + 1);
  TM_BALANCED("SNI");
  fprintf(stderr, "* ML-DSA-44 SNI credentials move and are freed: OK\n");
}

FIO_SFUNC void tm_test_errors(void) {
  const char *missing = "tmp/fio-tlsml-missing-file.pem";
  unlink(missing);
  for (uint8_t client = 0; client < 2; ++client) {
    /* a later entry fails after an ML-DSA-44 key block was stored */
    size_t a0 = tm_allocs, f0 = tm_frees;
    FIO_ASSERT(!tm_load(tm_tls(2,
                               "localhost",
                               tm_ml,
                               tm_key[2],
                               "b.example.com",
                               missing,
                               tm_p256k),
                        client),
               "a failing SNI entry fails loading");
    FIO_ASSERT(tm_allocs == a0 + 1 && tm_frees == f0 + 1 && !tm_dirty,
               "the stored key block is wiped and freed on failure");
    a0 = tm_allocs, f0 = tm_frees;
    FIO_ASSERT(!tm_builds(tm_tls(2,
                                 "localhost",
                                 tm_ml,
                                 tm_key[0],
                                 "b.example.com",
                                 tm_p256c,
                                 tm_key[1]),
                          client),
               "a mismatched SNI entry fails the build");
    FIO_ASSERT(tm_allocs == a0 + 1 && tm_frees == f0 + 1 && !tm_dirty,
               "build error path: the key block is wiped and freed");
    /* key block allocation failure */
    size_t leak0 = FIO_LEAK_COUNTER_COUNT(fio___tls13_der_buf);
    a0 = tm_allocs, f0 = tm_frees;
    tm_fail = 1;
    FIO_ASSERT(!tm_load(tm_tls(1, "localhost", tm_ml, tm_key[0]), client),
               "an ML-DSA-44 key block allocation failure fails loading");
    FIO_ASSERT(!tm_fail && tm_allocs == a0 && tm_frees == f0,
               "the failed allocation was the key block");
    tm_fail = 1;
    FIO_ASSERT(!tm_builds(tm_tls(1, "localhost", tm_mlp, tm_key[1]), client),
               "an ML-DSA-44 key block allocation failure fails the build");
    FIO_ASSERT(!tm_fail && tm_allocs == a0 && tm_frees == f0,
               "the failed allocation was the key block (build)");
    FIO_ASSERT(FIO_LEAK_COUNTER_COUNT(fio___tls13_der_buf) == leak0,
               "allocation failure leaks no chain / key buffer");
  }
  TM_BALANCED("errors");
  fprintf(stderr, "* ML-DSA-44 credential error paths clean up: OK\n");
}

/* *****************************************************************************
Protocol (190): credentials, trust and an in-memory handshake pump
***************************************************************************** */

/** A certificate chain (DER, leaf first) and its key in the TLS 1.3 format. */
typedef struct {
  uint8_t der[2][6144];
  fio_ubuf_info_s chain[2];
  size_t count;
  uint8_t key[FIO_MLDSA44_SECRETKEYBYTES];
  size_t key_len;
  uint16_t algo;
} tm_cred_s;

/** Loads `leaf` (+ `issuer`, optional) and a P-256 or ML-DSA-44 key PEM. */
FIO_SFUNC void tm_cred_load(tm_cred_s *c,
                            const char *key_pem,
                            const char *leaf,
                            const char *issuer) {
  static fio_pem_private_key_s k;
  const char *pems[2] = {leaf, issuer};
  FIO_MEMSET(c, 0, sizeof(*c));
  for (c->count = 0; c->count < 2 && pems[c->count]; ++c->count) {
    size_t len = fio_pem_get_certificate_der(c->der[c->count],
                                             sizeof(c->der[0]),
                                             pems[c->count],
                                             FIO_STRLEN(pems[c->count]));
    FIO_ASSERT(len, "test certificate %zu failed", c->count);
    c->chain[c->count] = FIO_UBUF_INFO2(c->der[c->count], len);
  }
  FIO_ASSERT(!fio_pem_parse_private_key(&k, key_pem, FIO_STRLEN(key_pem)),
             "test key failed");
  if (k.type == FIO_PEM_KEY_MLDSA44) {
    FIO_MEMCPY(c->key, k.mldsa44.sk, FIO_MLDSA44_SECRETKEYBYTES);
    c->key_len = FIO_MLDSA44_SECRETKEYBYTES;
    c->algo = FIO_TLS13_SIGNATURE_MLDSA44;
  } else {
    FIO_ASSERT(k.type == FIO_PEM_KEY_ECDSA_P256, "unexpected test key");
    FIO_MEMCPY(c->key, k.ecdsa_p256.private_key, 32);
    c->key_len = 32;
    c->algo = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  }
  fio_pem_private_key_clear(&k);
}

/** A one-root trust store (DER copy of `root_pem`). */
typedef struct {
  uint8_t der[6144];
  const uint8_t *roots[1];
  size_t lens[1];
  fio_x509_trust_store_s store;
} tm_trust_s;

FIO_SFUNC fio_x509_trust_store_s *tm_trust(tm_trust_s *t, const char *pem) {
  t->lens[0] =
      fio_pem_get_certificate_der(t->der, sizeof(t->der), pem, FIO_STRLEN(pem));
  FIO_ASSERT(t->lens[0], "trust root PEM failed");
  t->roots[0] = t->der;
  t->store = (fio_x509_trust_store_s){.roots = t->roots,
                                      .root_lens = t->lens,
                                      .root_count = 1};
  return &t->store;
}

/** Feeds every record of `in`; returns the accumulated output length or -1 */
FIO_SFUNC int tm_feed(void *ep,
                      int is_server,
                      const uint8_t *in,
                      size_t in_len,
                      uint8_t *out,
                      size_t out_cap) {
  size_t total = 0;
  while (in_len) {
    size_t out_len = 0;
    int n = is_server ? fio_tls13_server_process((fio_tls13_server_s *)ep,
                                                 in,
                                                 in_len,
                                                 out + total,
                                                 out_cap - total,
                                                 &out_len)
                      : fio_tls13_client_process((fio_tls13_client_s *)ep,
                                                 in,
                                                 in_len,
                                                 out + total,
                                                 out_cap - total,
                                                 &out_len);
    if (n <= 0)
      return -1;
    total += out_len;
    in += n;
    in_len -= (size_t)n;
  }
  return (int)total;
}

/** Replaces `scheme` in the signature_algorithms list of the ClientHello
 * record `rec` with 0x0000 (unknown: as if not offered); returns the count. */
FIO_SFUNC size_t tm_ch_unoffer(uint8_t *rec, size_t len, uint16_t scheme) {
  uint8_t *end = rec + len, *p = rec + 5 + 4 + 2 + 32;
  FIO_ASSERT(len > 5 + 4 + 2 + 32 && rec[0] == 22 && rec[5] == 1,
             "not a ClientHello record");
  p += 1 + p[0];                       /* session id */
  p += 2 + ((size_t)p[0] << 8 | p[1]); /* cipher suites */
  p += 1 + p[0];                       /* compression */
  p += 2;                              /* extensions length */
  size_t n = 0;
  while (p + 4 <= end) {
    size_t type = (size_t)p[0] << 8 | p[1], elen = (size_t)p[2] << 8 | p[3];
    if (type == FIO_TLS13_EXT_SIGNATURE_ALGORITHMS)
      for (size_t i = 6; i + 1 < 4 + elen; i += 2)
        if (((size_t)p[i] << 8 | p[i + 1]) == scheme) {
          p[i] = p[i + 1] = 0;
          ++n;
        }
    p += 4 + elen;
  }
  return n;
}

/** Keeps only TLS_AES_256_GCM_SHA384 in the ClientHello record `rec` (the
 * others become GREASE 0x0A0A) and restarts the client's transcripts from
 * the rewritten ClientHello, so both ends hash the same bytes. */
FIO_SFUNC void tm_ch_sha384(fio_tls13_client_s *cl, uint8_t *rec, size_t len) {
  uint8_t *p = rec + 5 + 4 + 2 + 32;
  FIO_ASSERT(len == 5 + (size_t)fio_buf2u16_be(rec + 3) && rec[5] == 1,
             "not a single ClientHello record");
  p += 1 + p[0]; /* session id */
  size_t n = fio_buf2u16_be(p), kept = 0;
  for (size_t i = 2; i < 2 + n; i += 2) {
    if (fio_buf2u16_be(p + i) == FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384)
      ++kept;
    else
      p[i] = p[i + 1] = 0x0A;
  }
  FIO_ASSERT(kept == 1, "the ClientHello should offer SHA-384 once");
  cl->transcript_sha256 = fio_sha256_init();
  fio_sha256_consume(&cl->transcript_sha256, rec + 5, len - 5);
  cl->transcript_sha384 = fio_sha384_init();
  fio_sha384_consume(&cl->transcript_sha384, rec + 5, len - 5);
}

/** CertificateVerify framing damage (wire tests). */
typedef enum {
  TM_CV_NONE = 0,  /* the flight is passed on as is */
  TM_CV_INTACT,    /* re-recorded, the message unchanged (control) */
  TM_CV_TRAILING,  /* one byte after the signature */
  TM_CV_TRUNCATED, /* the signature's last byte removed */
  TM_CV_LONG,      /* the declared signature length + 1 */
} tm_cv_mangle_e;

/** Re-records a flight (plaintext handshake records, then encrypted ones
 * decrypted with a copy of `keys` from sequence 0), applying `m` to its
 * CertificateVerify message. Returns the new flight's length. */
FIO_SFUNC size_t tm_cv_mangle(uint8_t *out,
                              const uint8_t *in,
                              size_t in_len,
                              const fio_tls13_record_keys_s *keys,
                              tm_cv_mangle_e m) {
  static uint8_t plain[32768], enc[32768],
      rec[FIO_TLS13_MAX_CIPHERTEXT_LEN + 5];
  size_t plain_len = 0, enc_len = 0, out_len = 0, found = 0;
  fio_tls13_record_keys_s k = *keys;
  k.sequence_number = 0;
  while (in_len >= 5) {
    size_t rlen = 5 + (size_t)fio_buf2u16_be(in + 3);
    FIO_ASSERT(rlen <= in_len, "mangle: truncated record");
    if (in[0] == FIO_TLS13_CONTENT_HANDSHAKE) {
      FIO_MEMCPY(plain + plain_len, in + 5, rlen - 5);
      plain_len += rlen - 5;
    } else if (in[0] == FIO_TLS13_CONTENT_APPLICATION_DATA) {
      fio_tls13_content_type_e ct;
      FIO_MEMCPY(rec, in, rlen);
      int n = fio_tls13_record_decrypt(enc + enc_len,
                                       sizeof(enc) - enc_len - 1,
                                       &ct,
                                       rec,
                                       rlen,
                                       &k);
      FIO_ASSERT(n >= 0 && ct == FIO_TLS13_CONTENT_HANDSHAKE,
                 "mangle: decrypt failed");
      enc_len += (size_t)n;
    }
    in += rlen;
    in_len -= rlen;
  }
  for (size_t i = 0; i + 4 <= enc_len;) { /* find the CertificateVerify */
    size_t mlen =
        (size_t)enc[i + 1] << 16 | (size_t)enc[i + 2] << 8 | enc[i + 3];
    FIO_ASSERT(i + 4 + mlen <= enc_len, "mangle: bad handshake message");
    if (enc[i] == FIO_TLS13_HS_CERTIFICATE_VERIFY) {
      uint8_t *b = enc + i + 4, *e = b + mlen;
      FIO_ASSERT(mlen == 4 + (size_t)fio_buf2u16_be(b + 2), "mangle: CV");
      if (m == TM_CV_TRAILING) { /* insert a byte, grow the message */
        FIO_MEMMOVE(e + 1, e, enc_len - (size_t)(e - enc));
        *e = 0;
        ++enc_len;
        ++mlen;
      } else if (m == TM_CV_TRUNCATED) { /* drop a byte, shrink it */
        FIO_MEMMOVE(e - 1, e, enc_len - (size_t)(e - enc));
        --enc_len;
        --mlen;
      } else if (m == TM_CV_LONG) {
        fio_u2buf16_be(b + 2, (uint16_t)(fio_buf2u16_be(b + 2) + 1));
      }
      enc[i + 1] = (uint8_t)(mlen >> 16);
      enc[i + 2] = (uint8_t)(mlen >> 8);
      enc[i + 3] = (uint8_t)mlen;
      ++found;
    }
    i += 4 + mlen;
  }
  FIO_ASSERT(found == 1, "mangle: one CertificateVerify expected");
  if (plain_len) {
    fio___tls13_write_record_header(out,
                                    FIO_TLS13_CONTENT_HANDSHAKE,
                                    (uint16_t)plain_len);
    FIO_MEMCPY(out + 5, plain, plain_len);
    out_len = 5 + plain_len;
  }
  k.sequence_number = 0;
  for (size_t i = 0; i < enc_len; i += 16000) {
    size_t n = (enc_len - i < 16000) ? enc_len - i : 16000;
    int r = fio_tls13_record_encrypt(out + out_len,
                                     65536 - out_len,
                                     enc + i,
                                     n,
                                     FIO_TLS13_CONTENT_HANDSHAKE,
                                     &k);
    FIO_ASSERT(r > 0, "mangle: encrypt failed");
    out_len += (size_t)r;
  }
  return out_len;
}

/** A native handshake's outcome. */
typedef struct {
  int ok;               /* both connected, every certificate verified */
  uint16_t scheme;      /* the server's CertificateVerify scheme */
  uint16_t peer_scheme; /* the scheme the client received */
  uint8_t s_alert, c_alert;
  uint8_t s_err, c_err;           /* error states */
  uint8_t s_verified, c_verified; /* peer CertificateVerify accepted */
  uint8_t sha384;                 /* both ends used SHA-384 */
} tm_hs_s;

/** `tm_hs_x` options. */
typedef struct {
  tm_cred_s *s;            /* server credential */
  const char *client_root; /* the client's trust root */
  tm_cred_s *c;            /* optional, required client credential */
  const char *server_root; /* the server's trust root (with `c`) */
  uint16_t unoffer;        /* removed from the ClientHello signature list */
  uint8_t hold;            /* pool wait: 1 server CV, 2 client CV, 4 client auth */
  uint8_t skip_verify;     /* the client skips server verification */
  uint8_t sha384;          /* force TLS_AES_256_GCM_SHA384 */
  uint8_t mangle_server;   /* tm_cv_mangle_e for the server's flight */
  uint8_t mangle_client;   /* tm_cv_mangle_e for the client's flight */
} tm_hs_args_s;

/** Holds (1) or releases (0) every ML-DSA scratch slot. */
FIO_SFUNC void tm_pool_hold(int hold) {
  static fio___mldsa_scratch_u *held[4];
  for (size_t i = 0; i < 4; ++i) {
    if (hold) {
      held[i] = fio___mldsa_scratch_try();
      FIO_ASSERT(held[i], "ML-DSA pool slot %zu busy", i);
    } else {
      FIO_ASSERT(!fio___mldsa_scratch_free(held[i]), "pool release failed");
      held[i] = NULL;
    }
  }
  if (hold)
    FIO_ASSERT(!fio___mldsa_scratch_try(), "the ML-DSA pool should be empty");
}

/** A TLS operation performed while another thread owns every scratch slot. */
typedef struct {
  int (*fn)(void *);
  void *arg;
  int result;
  unsigned started, done;
} tm_pool_call_s;

FIO_SFUNC void *tm_pool_worker(void *arg) {
  tm_pool_call_s *o = (tm_pool_call_s *)arg;
  fio_atomic_or(&o->started, 1);
  o->result = o->fn(o->arg);
  fio_atomic_or(&o->done, 1);
  return NULL;
}

/** Releases all four slots only after the worker has had time to wait. */
FIO_SFUNC int tm_pool_run(int (*fn)(void *), void *arg) {
  tm_pool_call_s o = {.fn = fn, .arg = arg};
  fio_thread_t thread;
  tm_pool_hold(1);
  FIO_ASSERT(!fio_thread_create(&thread, tm_pool_worker, &o), "pool worker");
  while (!fio_atomic_add(&o.started, 0))
    fio_thread_yield();
  int64_t until = fio_time_milli() + 10;
  while (!fio_atomic_add(&o.done, 0) && fio_time_milli() < until)
    fio_thread_yield();
  unsigned early = fio_atomic_add(&o.done, 0);
  tm_pool_hold(0);
  FIO_ASSERT(!fio_thread_join(&thread), "pool worker join");
  FIO_ASSERT(!early, "TLS operation must wait for an ML-DSA scratch slot");
  return o.result;
}

/** One handshake feed, optionally contended at its CertificateVerify. */
typedef struct {
  void *ep;
  const uint8_t *in;
  uint8_t *out;
  size_t in_len, out_cap;
  int is_server;
} tm_pool_feed_s;

FIO_SFUNC int tm_pool_feed(void *arg) {
  tm_pool_feed_s *o = (tm_pool_feed_s *)arg;
  return tm_feed(o->ep, o->is_server, o->in, o->in_len, o->out, o->out_cap);
}

/** Native handshake: `s` serves (the client trusts `client_root`); `c`
 * (optional) is a required client certificate the server verifies against
 * `server_root`. See `tm_hs_args_s` for the fault options. */
FIO_SFUNC tm_hs_s tm_hs_x(tm_hs_args_s o) {
  static tm_trust_s ct, st;
  static uint8_t a[65536], b[65536];
  tm_hs_s r = {0};
  fio_tls13_server_s server;
  fio_tls13_client_s client;
  fio_tls13_server_init(&server);
  fio_tls13_server_set_cert_chain(&server, o.s->chain, o.s->count);
  fio_tls13_server_set_private_key(&server,
                                   FIO_UBUF_INFO2(o.s->key, o.s->key_len),
                                   (fio_tls13_signature_algo_e)o.s->algo);
  fio_tls13_client_init(&client, "localhost");
  fio_tls13_client_set_trust_store(&client, tm_trust(&ct, o.client_root));
  if (o.skip_verify)
    fio_tls13_client_skip_verification(&client, 1);
  if (o.c) {
    fio_tls13_server_require_client_cert(&server, 2);
    fio_tls13_server_set_trust_store(&server, tm_trust(&st, o.server_root));
    fio_tls13_client_set_cert_chain(&client,
                                    o.c->chain,
                                    o.c->count,
                                    FIO_UBUF_INFO2(o.c->key, o.c->key_len),
                                    (fio_tls13_signature_algo_e)o.c->algo);
  }
  int n = fio_tls13_client_start(&client, a, sizeof(a));
  FIO_ASSERT(n > 0, "ClientHello failed");
  if (o.unoffer)
    FIO_ASSERT(tm_ch_unoffer(a, (size_t)n, o.unoffer) == 1,
               "the ClientHello should offer 0x%04x once",
               o.unoffer);
  if (o.sha384)
    tm_ch_sha384(&client, a, (size_t)n);
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  for (int round = 0; n > 0 && round < 8; ++round) {
    if ((!round && (o.hold & 1)) || (round == 1 && (o.hold & 4))) {
      tm_pool_feed_s feed = {&server, a, b, (size_t)n, sizeof(b), 1};
      n = tm_pool_run(tm_pool_feed, &feed);
    } else {
      n = tm_feed(&server, 1, a, (size_t)n, b, sizeof(b));
    }
    if (n > 0 && !round && o.mangle_server) {
      n = (int)tm_cv_mangle(a,
                            b,
                            (size_t)n,
                            &server.server_handshake_keys,
                            (tm_cv_mangle_e)o.mangle_server);
      FIO_MEMCPY(b, a, (size_t)n);
    }
    if (n <= 0)
      break;
    if (!round && (o.hold & 2)) {
      tm_pool_feed_s feed = {&client, b, a, (size_t)n, sizeof(a), 0};
      n = tm_pool_run(tm_pool_feed, &feed);
    } else {
      n = tm_feed(&client, 0, b, (size_t)n, a, sizeof(a));
    }
    if (n > 0 && !round && o.mangle_client) {
      n = (int)tm_cv_mangle(b,
                            a,
                            (size_t)n,
                            &client.client_handshake_keys,
                            (tm_cv_mangle_e)o.mangle_client);
      FIO_MEMCPY(a, b, (size_t)n);
    }
  }
  FIO_LOG_LEVEL_SET(lvl);
  r.c_verified = (uint8_t)fio_tls13_client_is_cert_verified(&client);
  r.s_verified = (uint8_t)fio_tls13_server_client_cert_verified(&server);
  r.ok = n >= 0 && fio_tls13_client_is_connected(&client) &&
         fio_tls13_server_is_connected(&server) && r.c_verified;
  if (r.ok && o.c)
    r.ok = r.s_verified && server.peer_auth.chain.count == o.c->count;
  r.scheme = server.signature_algo;
  r.peer_scheme = client.peer_signature_algo;
  r.s_alert = server.alert_description;
  r.c_alert = client.alert_description;
  r.s_err = (uint8_t)fio_tls13_server_is_error(&server);
  r.c_err = (uint8_t)fio_tls13_client_is_error(&client);
  r.sha384 = (uint8_t)(server.use_sha384 && client.use_sha384);
  fio_tls13_client_destroy(&client);
  fio_tls13_server_destroy(&server);
  return r;
}

/** Native handshake without fault options (see `tm_hs_x`). */
FIO_SFUNC tm_hs_s tm_hs(tm_cred_s *s,
                        const char *client_root,
                        tm_cred_s *c,
                        const char *server_root,
                        uint16_t unoffer) {
  return tm_hs_x((tm_hs_args_s){.s = s,
                                .client_root = client_root,
                                .c = c,
                                .server_root = server_root,
                                .unoffer = unoffer});
}

/* the protocol fixtures (loaded once) */
static tm_cred_s tm_c_ml;     /* ml + mlca, the ml key */
static tm_cred_s tm_c_mlp;    /* ml_by_p256 + p256ca, the ml key */
static tm_cred_s tm_c_p256;   /* p256_by_ml + mlca, its P-256 key */
static tm_cred_s tm_c_ml_bad; /* ml + mlca, the mlca key (wrong key) */
static tm_cred_s tm_c_p256ml; /* p256_by_ml + mlca, the ml key, mldsa44 */
static tm_cred_s tm_c_mlp256; /* ml + mlca, the P-256 key, ecdsa */
static char tm_mlca_pem[6144], tm_ml_pem[6144];

/** The mlca key, derived from its seed (00 01 .. 1f, see the fixtures). */
FIO_SFUNC void tm_mlca_sk(uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]) {
  uint8_t seed[32], pk[FIO_MLDSA44_PUBLICKEYBYTES];
  for (size_t i = 0; i < 32; ++i)
    seed[i] = (uint8_t)i;
  FIO_ASSERT(!fio_mldsa44_keypair_derand(pk, sk, seed), "mlca key derive");
  fio_x509_cert_s ca;
  FIO_ASSERT(!fio_x509_parse(&ca, tm_c_ml.chain[1].buf, tm_c_ml.chain[1].len) &&
                 ca.key_algo == FIO_X509_KEY_MLDSA44 &&
                 !FIO_MEMCMP(ca.pubkey.mldsa44.key.buf,
                             pk,
                             FIO_MLDSA44_PUBLICKEYBYTES),
             "the derived key should be mlca's");
}

FIO_SFUNC void tm_proto_load(void) {
  fio___test_mldsa_pem(tm_mlca_pem,
                       sizeof(tm_mlca_pem),
                       fio___test_mldsa_mlca_lines);
  fio___test_mldsa_pem(tm_ml_pem, sizeof(tm_ml_pem), fio___test_mldsa_ml_lines);
  tm_cred_load(&tm_c_ml, fio___test_mldsa_key_seed, tm_ml_pem, tm_mlca_pem);
  tm_cred_load(&tm_c_mlp,
               fio___test_mldsa_key_priv,
               fio___test_mldsa_ml_by_p256,
               fio___test_mldsa_p256ca);
  tm_cred_load(&tm_c_p256,
               tm_p256_key,
               fio___test_mldsa_p256_by_ml,
               tm_mlca_pem);
  tm_c_ml_bad = tm_c_ml;
  tm_mlca_sk(tm_c_ml_bad.key);
  tm_c_p256ml = tm_c_p256; /* P-256 leaf, signs mldsa44 with the ml key */
  FIO_MEMCPY(tm_c_p256ml.key, tm_c_ml.key, FIO_MLDSA44_SECRETKEYBYTES);
  tm_c_p256ml.key_len = FIO_MLDSA44_SECRETKEYBYTES;
  tm_c_p256ml.algo = FIO_TLS13_SIGNATURE_MLDSA44;
  tm_c_mlp256 = tm_c_ml; /* ML-DSA leaf, signs ecdsa with the P-256 key */
  FIO_MEMCPY(tm_c_mlp256.key, tm_c_p256.key, 32);
  tm_c_mlp256.key_len = 32;
  tm_c_mlp256.algo = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
}

/* *****************************************************************************
Protocol (190): CertificateVerify, negotiation and offers
***************************************************************************** */

/** The CertificateVerify content (RFC 8446 4.4.3), built independently. */
FIO_SFUNC size_t tm_cv_content(uint8_t *out,
                               int is_server,
                               const uint8_t *th,
                               size_t th_len) {
  const char *ctx = is_server ? "TLS 1.3, server CertificateVerify"
                              : "TLS 1.3, client CertificateVerify";
  FIO_MEMSET(out, 0x20, 64);
  FIO_MEMCPY(out + 64, ctx, 33);
  out[97] = 0;
  FIO_MEMCPY(out + 98, th, th_len);
  return 98 + th_len;
}

FIO_SFUNC void tm_test_cv(void) {
  static uint8_t msg[8 + FIO_MLDSA44_SIGBYTES + 16];
  uint8_t th[48], content[98 + 48], pk[FIO_MLDSA44_PUBLICKEYBYTES];
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44;
  fio_ubuf_info_s key = FIO_UBUF_INFO2(tm_c_ml.key, tm_c_ml.key_len);
  FIO_ASSERT(!fio_mldsa44_public_key(pk, tm_c_ml.key), "ml public key");
  fio_x509_cert_s leaf, p256;
  FIO_ASSERT(
      !fio_x509_parse(&leaf, tm_c_ml.chain[0].buf, tm_c_ml.chain[0].len) &&
          !fio_x509_parse(&p256,
                          tm_c_p256.chain[0].buf,
                          tm_c_p256.chain[0].len),
      "leaf parse");
  fio_tls13_client_s cl;
  fio_tls13_client_init(&cl, "localhost");
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  for (size_t hl = 32; hl <= 48; hl += 16) { /* SHA-256, SHA-384 */
    cl.use_sha384 = hl == 48;
    fio___tls13_transcript_hash(&cl, th);
    FIO_ASSERT(fio___tls13_hash_len(&cl) == hl, "transcript length");
    for (int is_server = 0; is_server < 2; ++is_server) {
      FIO_MEMSET(msg, 0xA5, sizeof(msg));
      int n = fio___tls13_write_certificate_verify(msg,
                                                   sizeof(msg),
                                                   ml,
                                                   key,
                                                   is_server,
                                                   th,
                                                   hl);
      FIO_ASSERT(n == 8 + FIO_MLDSA44_SIGBYTES && msg[0] == 15 && !msg[1] &&
                     fio_buf2u16_be(msg + 2) == 4 + FIO_MLDSA44_SIGBYTES &&
                     fio_buf2u16_be(msg + 4) == ml &&
                     fio_buf2u16_be(msg + 6) == FIO_MLDSA44_SIGBYTES &&
                     msg[n] == 0xA5,
                 "mldsa44 CertificateVerify layout (%d)",
                 n);
      /* pure ML-DSA-44 over the content, empty context (oracle: the module) */
      size_t cl_len = tm_cv_content(content, is_server, th, hl);
      const fio_ubuf_info_s sig = FIO_UBUF_INFO2(msg + 8, FIO_MLDSA44_SIGBYTES);
      FIO_ASSERT(!fio_mldsa44_verify(
                     sig,
                     pk,
                     (fio_mldsa_msg_s){.msg = FIO_UBUF_INFO2(content, cl_len)}),
                 "the signature should verify (empty context)");
      FIO_ASSERT(
          fio_mldsa44_verify(
              sig,
              pk,
              (fio_mldsa_msg_s){.msg = FIO_UBUF_INFO2(content, cl_len),
                                .ctx = FIO_UBUF_INFO2(content + 64, 33)}),
          "the signature must not verify with a non-empty context");
      tm_cv_content(content, !is_server, th, hl);
      FIO_ASSERT(fio_mldsa44_verify(
                     sig,
                     pk,
                     (fio_mldsa_msg_s){.msg = FIO_UBUF_INFO2(content, cl_len)}),
                 "the signature must not verify for the other role");
      tm_cv_content(content, is_server, th, hl);
      /* the shared peer check (server: client CertificateVerify) */
      FIO_ASSERT(!fio___tls13_mldsa44_cv_verify(&leaf,
                                                msg + 8,
                                                FIO_MLDSA44_SIGBYTES,
                                                content,
                                                cl_len),
                 "mldsa44 peer check should pass");
      FIO_ASSERT(fio___tls13_mldsa44_cv_verify(&p256,
                                               msg + 8,
                                               FIO_MLDSA44_SIGBYTES,
                                               content,
                                               cl_len) &&
                     fio___tls13_mldsa44_cv_verify(&leaf,
                                                   msg + 8,
                                                   FIO_MLDSA44_SIGBYTES - 1,
                                                   content,
                                                   cl_len) &&
                     fio___tls13_mldsa44_cv_verify(&leaf,
                                                   msg + 8,
                                                   FIO_MLDSA44_SIGBYTES + 1,
                                                   content,
                                                   cl_len),
                 "mldsa44 peer check: wrong leaf type / signature length");
      { /* each leaf check on its own: the right key bytes, a wrong label */
        fio_x509_cert_s fake = leaf;
        fake.key_algo = FIO_X509_KEY_ECDSA_P256;
        FIO_ASSERT(fio___tls13_mldsa44_cv_verify(&fake,
                                                 msg + 8,
                                                 FIO_MLDSA44_SIGBYTES,
                                                 content,
                                                 cl_len),
                   "mldsa44 peer check: a non-ML-DSA leaf type must fail");
        fake = leaf;
        fake.pubkey.mldsa44.key.len = FIO_MLDSA44_PUBLICKEYBYTES - 1;
        FIO_ASSERT(fio___tls13_mldsa44_cv_verify(&fake,
                                                 msg + 8,
                                                 FIO_MLDSA44_SIGBYTES,
                                                 content,
                                                 cl_len),
                   "mldsa44 peer check: a short leaf key must fail");
      }
      if (is_server) { /* the client's check of a server CertificateVerify */
        FIO_ASSERT(!fio___tls13_verify_cv_signature(&cl,
                                                    &leaf,
                                                    ml,
                                                    msg + 8,
                                                    FIO_MLDSA44_SIGBYTES),
                   "client: a server mldsa44 CertificateVerify should verify");
        FIO_ASSERT(
            fio___tls13_verify_cv_signature(&cl,
                                            &p256,
                                            ml,
                                            msg + 8,
                                            FIO_MLDSA44_SIGBYTES) &&
                fio___tls13_verify_cv_signature(&cl,
                                                &leaf,
                                                ml,
                                                msg + 8,
                                                FIO_MLDSA44_SIGBYTES - 1) &&
                fio___tls13_verify_cv_signature(&cl,
                                                &leaf,
                                                ml,
                                                msg + 8,
                                                FIO_MLDSA44_SIGBYTES + 1) &&
                fio___tls13_verify_cv_signature(&cl,
                                                &leaf,
                                                FIO_TLS13_SIGNATURE_ED25519,
                                                msg + 8,
                                                FIO_MLDSA44_SIGBYTES),
            "client: wrong leaf / length / scheme must fail");
      }
      msg[8 + 100] ^= 1;
      FIO_ASSERT(fio___tls13_mldsa44_cv_verify(&leaf,
                                               msg + 8,
                                               FIO_MLDSA44_SIGBYTES,
                                               content,
                                               cl_len) &&
                     (!is_server ||
                      fio___tls13_verify_cv_signature(&cl,
                                                      &leaf,
                                                      ml,
                                                      msg + 8,
                                                      FIO_MLDSA44_SIGBYTES)),
                 "a modified signature must fail");
    }
  }
  cl.use_sha384 = 0;
  fio___tls13_transcript_hash(&cl, th);
  /* capacity and key checks: nothing written on failure */
  FIO_MEMSET(msg, 0xA5, sizeof(msg));
  FIO_ASSERT(fio___tls13_write_certificate_verify(msg,
                                                  8 + FIO_MLDSA44_SIGBYTES - 1,
                                                  ml,
                                                  key,
                                                  1,
                                                  th,
                                                  32) == -1 &&
                 fio___tls13_write_certificate_verify(
                     msg,
                     sizeof(msg),
                     ml,
                     FIO_UBUF_INFO2(tm_c_ml.key, tm_c_ml.key_len - 1),
                     1,
                     th,
                     32) == -1 &&
                 fio___tls13_write_certificate_verify(
                     msg,
                     sizeof(msg),
                     ml,
                     FIO_UBUF_INFO2(tm_c_p256.key, tm_c_p256.key_len),
                     1,
                     th,
                     32) == -1,
             "short output / wrong key length must fail");
  for (size_t i = 0; i < sizeof(msg); ++i)
    FIO_ASSERT(msg[i] == 0xA5, "a failed check wrote output (%zu)", i);
  FIO_ASSERT(fio___tls13_write_certificate_verify(msg,
                                                  8 + FIO_MLDSA44_SIGBYTES,
                                                  ml,
                                                  key,
                                                  1,
                                                  th,
                                                  32) ==
                 8 + FIO_MLDSA44_SIGBYTES,
             "an exact output capacity should fit");
  { /* a key signing refuses (s1 coefficient out of range): no signature */
    static uint8_t bad[FIO_MLDSA44_SECRETKEYBYTES];
    FIO_MEMCPY(bad, tm_c_ml.key, sizeof(bad));
    bad[128] = 0xFF;
    FIO_MEMSET(msg, 0xA5, sizeof(msg));
    FIO_ASSERT(
        fio___tls13_write_certificate_verify(msg,
                                             sizeof(msg),
                                             ml,
                                             FIO_UBUF_INFO2(bad, sizeof(bad)),
                                             1,
                                             th,
                                             32) == -1,
        "a key the signer rejects must fail");
    for (size_t i = 8; i < 8 + FIO_MLDSA44_SIGBYTES; ++i)
      FIO_ASSERT(!msg[i], "a failed in-place signature must be zeroed");
  }
  FIO_LOG_LEVEL_SET(lvl);
  fio_tls13_client_destroy(&cl);
  fprintf(stderr, "* mldsa44 CertificateVerify (pure, empty context): OK\n");
}

FIO_SFUNC void tm_test_offers(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  const uint16_t with[] = {ec, ml}, without[] = {ec, 0x0905, 0x0906};
  FIO_ASSERT(FIO_TLS13_SIGNATURE_MLDSA44 == 0x0904, "code point");
  FIO_ASSERT(fio___tls13_sig_select(ml, with, 2) == ml &&
                 !fio___tls13_sig_select(ml, without, 3) &&
                 !fio___tls13_sig_select(ec, with + 1, 1),
             "mldsa44 keys have exactly one scheme");
  FIO_ASSERT(fio___tls13_sig_algo_known(ml) &&
                 !fio___tls13_sig_algo_known(0x0905) &&
                 !fio___tls13_sig_algo_known(0x0906) &&
                 fio___tls13_sig_algos[FIO___TLS13_SIG_ALGOS_COUNT - 1] == ml,
             "mldsa44 is offered (last); mldsa65 / mldsa87 are not");
  FIO_ASSERT(FIO___TLS13_SIG_MAX == FIO_MLDSA44_SIGBYTES &&
                 FIO___TLS13_FLIGHT_EXTRA == 1024 + FIO_MLDSA44_SIGBYTES,
             "flight sizing covers an mldsa44 signature");
  { /* ClientHello (offer) and CertificateRequest (accepted list) */
    uint8_t random[32] = {1}, x25519_pk[32] = {9};
    static uint8_t ch[4096], cr[256];
    static fio___tls13_client_hello_s parsed;
    int n = fio_tls13_build_client_hello(ch,
                                         sizeof(ch),
                                         random,
                                         "localhost",
                                         x25519_pk,
                                         NULL,
                                         0);
    FIO_ASSERT(
        n > 4 &&
            !fio___tls13_parse_client_hello(&parsed, ch + 4, (size_t)n - 4),
        "ClientHello build / parse");
    FIO_ASSERT(parsed.algo_count == FIO___TLS13_SIG_ALGOS_COUNT &&
                   parsed.algos[parsed.algo_count - 1] == ml,
               "the ClientHello should offer mldsa44");
    const uint16_t peer[] = {0x0905, ml, 0x0906, ec};
    uint8_t ctx[1] = {7};
    n = fio_tls13_build_certificate_request(cr,
                                            sizeof(cr),
                                            FIO_UBUF_INFO2(ctx, 1),
                                            peer,
                                            4);
    fio_tls13_certificate_request_s req;
    FIO_ASSERT(
        n > 4 &&
            !fio_tls13_parse_certificate_request(&req, cr + 4, (size_t)n - 4) &&
            req.algo_count == 2 && req.algos[0] == ml && req.algos[1] == ec,
        "a peer list should keep mldsa44 (only)");
  }
  fprintf(stderr, "* mldsa44 offers and selection: OK\n");
}

/* *****************************************************************************
Protocol (190): handshakes
***************************************************************************** */

#define TM_HS_OK(r, scheme_, what)                                             \
  FIO_ASSERT((r).ok && (r).scheme == (scheme_) &&                              \
                 (r).peer_scheme == (scheme_),                                 \
             "%s: handshake failed (ok %d, scheme 0x%04x / 0x%04x, alerts "    \
             "server %d client %d)",                                           \
             (what),                                                           \
             (r).ok,                                                           \
             (r).scheme,                                                       \
             (r).peer_scheme,                                                  \
             (r).s_alert,                                                      \
             (r).c_alert)

#define TM_HS_FAIL(r, s_alert_, c_alert_, what)                                \
  FIO_ASSERT(!(r).ok && (r).s_alert == (s_alert_) &&                           \
                 (r).c_alert == (c_alert_),                                    \
             "%s: expected alerts server %d client %d, got %d %d (ok %d)",     \
             (what),                                                           \
             (s_alert_),                                                       \
             (c_alert_),                                                       \
             (r).s_alert,                                                      \
             (r).c_alert,                                                      \
             (r).ok)

FIO_SFUNC void tm_test_handshake(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  const char *mlca = tm_mlca_pem, *p256ca = fio___test_mldsa_p256ca;
  tm_hs_s r;
  /* server authentication */
  r = tm_hs(&tm_c_ml, mlca, NULL, NULL, 0);
  TM_HS_OK(r, ml, "ML-DSA-44 server (ML-DSA issuer)");
  r = tm_hs(&tm_c_mlp, p256ca, NULL, NULL, 0);
  TM_HS_OK(r, ml, "ML-DSA-44 server (ECDSA issuer)");
  r = tm_hs(&tm_c_p256, mlca, NULL, NULL, 0);
  TM_HS_OK(r, ec, "P-256 server (ML-DSA issuer)");
  /* client authentication */
  r = tm_hs(&tm_c_p256, mlca, &tm_c_ml, mlca, 0);
  TM_HS_OK(r, ec, "ML-DSA-44 client (P-256 server)");
  r = tm_hs(&tm_c_ml, mlca, &tm_c_mlp, p256ca, 0);
  TM_HS_OK(r, ml, "ML-DSA-44 client and server");
  r = tm_hs(&tm_c_mlp, p256ca, &tm_c_p256, mlca, 0);
  TM_HS_OK(r, ml, "P-256 client (ML-DSA issuer), ML-DSA-44 server");
  /* negotiation: a client not offering mldsa44 */
  r = tm_hs(&tm_c_ml, mlca, NULL, NULL, ml);
  TM_HS_FAIL(r,
             FIO_TLS13_ALERT_HANDSHAKE_FAILURE,
             0,
             "mldsa44 not offered: the ML-DSA-44 server must fail");
  FIO_ASSERT(!r.scheme, "no scheme selected");
  r = tm_hs(&tm_c_p256, mlca, NULL, NULL, ml); /* control: selection passes */
  FIO_ASSERT(!r.ok && r.scheme == ec &&
                 r.s_alert != FIO_TLS13_ALERT_HANDSHAKE_FAILURE,
             "mldsa44 not offered: a P-256 server should still select 0x0403 "
             "(the rewritten ClientHello then breaks the transcript)");
  /* wrong key (valid ML-DSA-44 signature by another key) */
  r = tm_hs(&tm_c_ml_bad, mlca, NULL, NULL, 0);
  TM_HS_FAIL(r, 0, FIO_TLS13_ALERT_DECRYPT_ERROR, "server signs with mlca key");
  r = tm_hs(&tm_c_p256, mlca, &tm_c_ml_bad, mlca, 0);
  TM_HS_FAIL(r, FIO_TLS13_ALERT_DECRYPT_ERROR, 0, "client signs with mlca key");
  /* wrong leaf type for the scheme */
  r = tm_hs(&tm_c_p256ml, mlca, NULL, NULL, 0);
  TM_HS_FAIL(r, 0, FIO_TLS13_ALERT_DECRYPT_ERROR, "mldsa44 with a P-256 leaf");
  FIO_ASSERT(r.scheme == ml, "the server signed mldsa44");
  r = tm_hs(&tm_c_mlp256, mlca, NULL, NULL, 0);
  TM_HS_FAIL(r, 0, FIO_TLS13_ALERT_DECRYPT_ERROR, "ecdsa with an ML-DSA leaf");
  r = tm_hs(&tm_c_p256, mlca, &tm_c_p256ml, mlca, 0);
  TM_HS_FAIL(r,
             FIO_TLS13_ALERT_DECRYPT_ERROR,
             0,
             "client mldsa44 with a P-256 leaf");
  { /* a key the signer refuses: the server fails, no CertificateVerify */
    static tm_cred_s bad;
    bad = tm_c_ml;
    bad.key[128] = 0xFF;
    r = tm_hs(&bad, mlca, NULL, NULL, 0);
    TM_HS_FAIL(r, FIO_TLS13_ALERT_INTERNAL_ERROR, 0, "unusable server key");
    r = tm_hs(&tm_c_p256, mlca, &bad, mlca, 0);
    FIO_ASSERT(!r.ok && r.c_alert == FIO_TLS13_ALERT_INTERNAL_ERROR,
               "unusable client key: the client must fail (alert %d)",
               r.c_alert);
  }
  /* trust: the ML-DSA chain under another root */
  r = tm_hs(&tm_c_ml, p256ca, NULL, NULL, 0);
  FIO_ASSERT(!r.ok, "an ML-DSA-44 chain under an untrusted root must fail");
  r = tm_hs(&tm_c_p256, mlca, &tm_c_ml, p256ca, 0);
  FIO_ASSERT(!r.ok, "an untrusted ML-DSA-44 client chain must fail");
  fprintf(stderr,
          "* mldsa44 native handshakes (server, client, failures): OK\n");
}

/* *****************************************************************************
Protocol (190): CertificateVerify framing, pool contention and SHA-384
***************************************************************************** */

/** Copies the CertificateVerify message `src` (`n` bytes) to `dst` with the
 * framing damage `m`; returns the new length. */
FIO_SFUNC size_t tm_cv_frame(uint8_t *dst,
                             const uint8_t *src,
                             size_t n,
                             tm_cv_mangle_e m) {
  FIO_MEMCPY(dst, src, n);
  if (m == TM_CV_TRAILING)
    dst[n++] = 0;
  else if (m == TM_CV_TRUNCATED)
    --n;
  else if (m == TM_CV_LONG)
    fio_u2buf16_be(dst + 6, (uint16_t)(fio_buf2u16_be(dst + 6) + 1));
  dst[1] = (uint8_t)((n - 4) >> 16);
  dst[2] = (uint8_t)((n - 4) >> 8);
  dst[3] = (uint8_t)(n - 4);
  return n;
}

/** The transcript hash a fresh server signs over (`sha384`: 48 bytes). */
FIO_SFUNC size_t tm_srv_th(uint8_t th[48], int sha384) {
  fio_tls13_server_s sv;
  fio_tls13_server_init(&sv);
  sv.use_sha384 = sha384;
  fio___tls13_server_transcript_hash(&sv, th);
  fio_tls13_server_destroy(&sv);
  return sha384 ? 48 : 32;
}

/** A fresh server's check of the client CertificateVerify `msg` (client
 * chain: ml_by_p256 + p256ca). Returns its alert (0: accepted); `*verified`
 * receives the server's verified flag. */
FIO_SFUNC int tm_srv_cv(const uint8_t *msg,
                        size_t len,
                        int sha384,
                        int *verified) {
  static tm_trust_s t;
  fio_tls13_server_s sv;
  fio_tls13_server_init(&sv);
  sv.use_sha384 = sha384;
  fio_tls13_server_set_trust_store(&sv, tm_trust(&t, fio___test_mldsa_p256ca));
  sv.peer_auth.chain.certs[0] = tm_c_mlp.chain[0];
  sv.peer_auth.chain.certs[1] = tm_c_mlp.chain[1];
  sv.peer_auth.chain.count = 2;
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  int r = fio___tls13_server_verify_client_certificate_verify(&sv, msg, len);
  FIO_LOG_LEVEL_SET(lvl);
  *verified = (int)sv.peer_auth.verified;
  FIO_ASSERT(!r == !fio_tls13_server_is_error(&sv),
             "server CertificateVerify: result / error state differ");
  int alert = r ? (sv.alert_description ? sv.alert_description : -1) : 0;
  sv.peer_auth.chain.count = 0; /* external views */
  FIO_MEMSET(sv.peer_auth.chain.certs, 0, sizeof(sv.peer_auth.chain.certs));
  fio_tls13_server_destroy(&sv);
  return alert;
}

FIO_SFUNC void tm_test_framing(void) {
  static uint8_t msg[8 + FIO_MLDSA44_SIGBYTES + 8], bad[sizeof(msg)];
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44;
  const char *mlca = tm_mlca_pem, *p256ca = fio___test_mldsa_p256ca;
  const fio_ubuf_info_s key = FIO_UBUF_INFO2(tm_c_mlp.key, tm_c_mlp.key_len);
  uint8_t th[48];
  for (int sha384 = 0; sha384 < 2; ++sha384) {
    /* direct: the public parser and the server's client CV check */
    size_t th_len = tm_srv_th(th, sha384);
    int n = fio___tls13_write_certificate_verify(msg,
                                                 sizeof(msg),
                                                 ml,
                                                 key,
                                                 0,
                                                 th,
                                                 th_len);
    FIO_ASSERT(n == 8 + FIO_MLDSA44_SIGBYTES, "client CV build");
    int verified = 0;
    FIO_ASSERT(!tm_srv_cv(msg, (size_t)n, sha384, &verified) && verified,
               "server: a valid client mldsa44 CV (SHA-%d) should verify",
               sha384 ? 384 : 256);
    fio_tls13_certificate_verify_s cv;
    FIO_ASSERT(
        !fio_tls13_parse_certificate_verify(&cv, msg + 4, (size_t)n - 4) &&
            cv.signature_algo == ml &&
            cv.signature.len == FIO_MLDSA44_SIGBYTES &&
            cv.signature.buf == msg + 8,
        "parse: an exact CertificateVerify should parse");
    for (int m = TM_CV_TRAILING; m <= TM_CV_LONG; ++m) {
      size_t len = tm_cv_frame(bad, msg, (size_t)n, (tm_cv_mangle_e)m);
      FIO_ASSERT(fio_tls13_parse_certificate_verify(&cv, bad + 4, len - 4),
                 "parse: damaged framing (%d) must fail",
                 m);
      verified = 1;
      int alert = tm_srv_cv(bad, len, sha384, &verified);
      FIO_ASSERT(alert == FIO_TLS13_ALERT_DECODE_ERROR && !verified,
                 "server: damaged client CV framing (%d) must fail with "
                 "decode_error (alert %d, verified %d)",
                 m,
                 alert,
                 verified);
    }
  }
  { /* wire: both endpoints, framing damage inside the encrypted flight */
    tm_hs_s r = tm_hs_x((tm_hs_args_s){.s = &tm_c_ml,
                                       .client_root = mlca,
                                       .c = &tm_c_mlp,
                                       .server_root = p256ca,
                                       .mangle_server = TM_CV_INTACT,
                                       .mangle_client = TM_CV_INTACT});
    TM_HS_OK(r, ml, "re-recorded flights (control)");
    for (int m = TM_CV_TRAILING; m <= TM_CV_LONG; ++m) {
      r = tm_hs_x((tm_hs_args_s){.s = &tm_c_ml,
                                 .client_root = mlca,
                                 .mangle_server = (uint8_t)m});
      FIO_ASSERT(!r.ok && r.c_alert == FIO_TLS13_ALERT_DECODE_ERROR &&
                     r.c_err && !r.c_verified,
                 "client: damaged server CV framing (%d): alert %d, error %d, "
                 "verified %d",
                 m,
                 r.c_alert,
                 r.c_err,
                 r.c_verified);
      r = tm_hs_x((tm_hs_args_s){.s = &tm_c_p256,
                                 .client_root = mlca,
                                 .c = &tm_c_mlp,
                                 .server_root = p256ca,
                                 .mangle_client = (uint8_t)m});
      FIO_ASSERT(!r.ok && r.s_alert == FIO_TLS13_ALERT_DECODE_ERROR &&
                     r.s_err && !r.s_verified,
                 "server: damaged client CV framing (%d): alert %d, error %d, "
                 "verified %d",
                 m,
                 r.s_alert,
                 r.s_err,
                 r.s_verified);
    }
  }
  fprintf(stderr,
          "* mldsa44 CertificateVerify framing (exact, both ends): OK\n");
}

/** Direct TLS CertificateVerify signing / verification under contention. */
typedef struct {
  uint8_t msg[8 + FIO_MLDSA44_SIGBYTES + 8];
  uint8_t th[48], content[98 + 48];
  size_t th_len, content_len;
  fio_x509_cert_s leaf;
  int is_server;
} tm_pool_cv_s;

FIO_SFUNC int tm_pool_sign(void *arg) {
  tm_pool_cv_s *o = (tm_pool_cv_s *)arg;
  return fio___tls13_write_certificate_verify(
      o->msg,
      sizeof(o->msg),
      FIO_TLS13_SIGNATURE_MLDSA44,
      FIO_UBUF_INFO2(tm_c_ml.key, tm_c_ml.key_len),
      o->is_server,
      o->th,
      o->th_len);
}

FIO_SFUNC int tm_pool_verify(void *arg) {
  tm_pool_cv_s *o = (tm_pool_cv_s *)arg;
  return fio___tls13_mldsa44_cv_verify(&o->leaf,
                                        o->msg + 8,
                                        FIO_MLDSA44_SIGBYTES,
                                        o->content,
                                        o->content_len);
}

FIO_SFUNC void tm_test_pool(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  const char *mlca = tm_mlca_pem, *p256ca = fio___test_mldsa_p256ca;
  static tm_pool_cv_s cv;
  FIO_ASSERT(!fio_x509_parse(&cv.leaf,
                              tm_c_ml.chain[0].buf,
                              tm_c_ml.chain[0].len),
             "pool test leaf parse");
  cv.th_len = tm_srv_th(cv.th, 0);
  for (cv.is_server = 0; cv.is_server < 2; ++cv.is_server) {
    FIO_MEMSET(cv.msg, 0xA5, sizeof(cv.msg));
    int n = tm_pool_run(tm_pool_sign, &cv);
    FIO_ASSERT(n == 8 + FIO_MLDSA44_SIGBYTES,
               "CertificateVerify signing resumes after release (%d)",
               n);
    for (size_t i = 8 + FIO_MLDSA44_SIGBYTES; i < sizeof(cv.msg); ++i)
      FIO_ASSERT(cv.msg[i] == 0xA5, "CertificateVerify output guard");
    cv.content_len =
        tm_cv_content(cv.content, cv.is_server, cv.th, cv.th_len);
    FIO_ASSERT(!tm_pool_run(tm_pool_verify, &cv),
               "CertificateVerify verification resumes after release");
  }
  /* Contend each role's signing and verification feed. ECDSA-issued ML
   * peer chains isolate the verifying cases to CertificateVerify itself. */
  const tm_hs_args_s cases[4] = {
      {.s = &tm_c_ml, .client_root = mlca, .hold = 1}, /* server signs */
      {.s = &tm_c_p256,
       .client_root = mlca,
       .c = &tm_c_ml,
       .server_root = mlca,
       .hold = 2},                                      /* client signs */
      {.s = &tm_c_mlp, .client_root = p256ca, .hold = 2}, /* client verifies */
      {.s = &tm_c_p256,
       .client_root = mlca,
       .c = &tm_c_mlp,
       .server_root = p256ca,
       .hold = 4}, /* server verifies (second server feed) */
  };
  for (size_t i = 0; i < 4; ++i) {
    tm_hs_s r = tm_hs_x(cases[i]);
    TM_HS_OK(r,
             cases[i].s->algo == ml ? ml : ec,
             "contended pool handshake resumes after release");
    FIO_ASSERT(!r.s_alert && !r.c_alert && !r.s_err && !r.c_err,
               "pool contention must not send fatal alerts (%u, %u)",
               (unsigned)r.s_alert,
               (unsigned)r.c_alert);
    if (cases[i].c)
      FIO_ASSERT(r.s_verified, "contended client authentication succeeds");
  }
  /* Every slot was returned after the resumed operations. */
  tm_pool_hold(1);
  tm_pool_hold(0);
  fprintf(stderr,
          "* mldsa44 ML-DSA pool wait / resume (sign / verify, both roles, "
          "handshakes): OK\n");
}

FIO_SFUNC void tm_test_sha384(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44;
  const char *mlca = tm_mlca_pem, *p256ca = fio___test_mldsa_p256ca;
  tm_hs_s r = tm_hs_x((tm_hs_args_s){.s = &tm_c_ml,
                                     .client_root = mlca,
                                     .c = &tm_c_mlp,
                                     .server_root = p256ca,
                                     .sha384 = 1});
  TM_HS_OK(r, ml, "TLS_AES_256_GCM_SHA384, mldsa44 both ways");
  FIO_ASSERT(r.sha384, "both ends should use SHA-384");
  r = tm_hs_x((tm_hs_args_s){.s = &tm_c_mlp,
                             .client_root = p256ca,
                             .c = &tm_c_ml,
                             .server_root = mlca,
                             .sha384 = 1});
  TM_HS_OK(r, ml, "TLS_AES_256_GCM_SHA384, mldsa44 both ways (2)");
  FIO_ASSERT(r.sha384, "both ends should use SHA-384 (2)");
  r = tm_hs_x(
      (tm_hs_args_s){.s = &tm_c_ml_bad, .client_root = mlca, .sha384 = 1});
  FIO_ASSERT(!r.ok && r.c_alert == FIO_TLS13_ALERT_DECRYPT_ERROR,
             "SHA-384: a wrong server key must fail (alert %d)",
             r.c_alert);
  fprintf(stderr, "* mldsa44 handshakes over SHA-384 transcripts: OK\n");
}

/* *****************************************************************************
405 IO handshakes (socketpair): contexts from PEM files, SNI and mTLS
***************************************************************************** */

/** Drives two 405 connections over a socketpair until both complete the
 * handshake, then sends a message each way. Returns 1 on success. */
FIO_SFUNC int tm_io_handshake(fio___tls13_connection_s *cs,
                              fio___tls13_connection_s *cc) {
  fio_socket_i fds[2] = {FIO_SOCKET_INVALID, FIO_SOCKET_INVALID};
  FIO_ASSERT(!fio_sock_socketpair(fds), "socketpair failed");
  fio_sock_set_non_block(fds[0]); /* fds[0]: server, fds[1]: client */
  fio_sock_set_non_block(fds[1]);
  int ch =
      fio_tls13_client_start(&cc->state.client, cc->out_buf, cc->out_buf_cap);
  FIO_ASSERT(ch > 0, "ClientHello failed");
  cc->out_buf_len = (size_t)ch;
  int ok = 0;
  char tmp[64];
  for (size_t round = 0; round < 100000 && !ok; ++round) {
    fio___tls13_out_flush(fds[1], cc);
    fio___tls13_out_flush(fds[0], cs);
    errno = 0;
    if (!cs->handshake_complete &&
        fio___tls13_read(fds[0], tmp, sizeof(tmp), cs) < 0 &&
        errno != EWOULDBLOCK && errno != EAGAIN)
      break;
    errno = 0;
    if (!cc->handshake_complete &&
        fio___tls13_read(fds[1], tmp, sizeof(tmp), cc) < 0 &&
        errno != EWOULDBLOCK && errno != EAGAIN)
      break;
    ok = cs->handshake_complete && cc->handshake_complete && !cs->out_buf_len &&
         !cc->out_buf_len;
  }
  if (ok) { /* application data both ways */
    ok = fio___tls13_write(fds[0], "ping", 4, cs) == 4 &&
         fio___tls13_write(fds[1], "pong", 4, cc) == 4;
    size_t got_c = 0, got_s = 0;
    char rc[8], rs[8];
    for (size_t round = 0; ok && round < 100000 && (got_c < 4 || got_s < 4);
         ++round) {
      ssize_t r = fio___tls13_read(fds[1], rc + got_c, 4 - got_c, cc);
      if (r > 0)
        got_c += (size_t)r;
      r = fio___tls13_read(fds[0], rs + got_s, 4 - got_s, cs);
      if (r > 0)
        got_s += (size_t)r;
    }
    ok = ok && got_c == 4 && got_s == 4 && !memcmp(rc, "ping", 4) &&
         !memcmp(rs, "pong", 4);
  }
  fio_sock_close(fds[0]);
  fio_sock_close(fds[1]);
  return ok;
}

/** Builds both contexts (frees the TLS objects), runs an IO handshake and
 * returns the server's scheme (0: failed). `mtls`: both ends verified. */
FIO_SFUNC uint16_t tm_io(fio_io_tls_s *stls, fio_io_tls_s *ctls, int mtls) {
  fio_io_functions_s fn = fio_tls13_io_functions();
  fio___tls13_context_s *sctx =
      (fio___tls13_context_s *)fn.build_context(stls, 0);
  fio___tls13_context_s *cctx =
      (fio___tls13_context_s *)fn.build_context(ctls, 1);
  fio_io_tls_free(stls);
  fio_io_tls_free(ctls);
  FIO_ASSERT(sctx && cctx, "IO contexts should build");
  FIO_ASSERT(sctx->flight_size >= fio_tls13_flight_size(sctx->cert_chain,
                                                        sctx->cert_chain_count),
             "server flight size");
  fio___tls13_connection_s *cs = fio___tls13_connection_new(sctx);
  fio___tls13_connection_s *cc = fio___tls13_connection_new(cctx);
  FIO_ASSERT(cs && cc, "connection allocation failed");
  fio___tls13_server_setup(cs);
  fio___tls13_client_setup(cc);
  int ok =
      tm_io_handshake(cs, cc) &&
      fio_tls13_client_is_cert_verified(&cc->state.client) &&
      cc->state.client.peer_signature_algo == cs->state.server.signature_algo;
  if (ok && mtls)
    ok = fio_tls13_server_client_cert_verified(&cs->state.server);
  uint16_t scheme = ok ? cs->state.server.signature_algo : 0;
  fio___tls13_connection_free(cc);
  fio___tls13_connection_free(cs);
  fio___tls13_free_context_task(cctx, NULL);
  fio___tls13_free_context_task(sctx, NULL);
  return scheme;
}

FIO_SFUNC void tm_test_io(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  for (size_t k = 0; k < 3; ++k) { /* mTLS, ML-DSA-44 both ways */
    fio_io_tls_s *s = tm_tls(1, "localhost", tm_ml, tm_key[k]);
    fio_io_tls_s *c = tm_tls(1, "localhost", tm_ml, tm_key[(k + 1) % 3]);
    fio_io_tls_trust_add(s, tm_ca); /* requires client certificates */
    fio_io_tls_trust_add(c, tm_ca);
    FIO_ASSERT(tm_io(s, c, 1) == ml,
               "IO mTLS, ML-DSA-44 (%s key)",
               tm_key_nm[k]);
  }
  { /* ML-DSA-44 server (ECDSA issuer), P-256 client (ML-DSA issuer) */
    fio_io_tls_s *s = tm_tls(1, "localhost", tm_mlp, tm_key[1]);
    fio_io_tls_s *c = tm_tls(1, "localhost", tm_p256c, tm_p256k);
    fio_io_tls_trust_add(s, tm_ca);
    fio_io_tls_trust_add(c, tm_p256ca);
    FIO_ASSERT(tm_io(s, c, 1) == ml, "IO mixed issuers");
  }
  for (int ml_sni = 0; ml_sni < 2; ++ml_sni) { /* SNI picks the credential */
    fio_io_tls_s *s = tm_tls(2,
                             "a.example.com",
                             ml_sni ? tm_p256c : tm_ml,
                             ml_sni ? tm_p256k : tm_key[2],
                             "localhost",
                             ml_sni ? tm_ml : tm_p256c,
                             ml_sni ? tm_key[2] : tm_p256k);
    fio_io_tls_s *c = fio_io_tls_new();
    fio_io_tls_cert_add(c, "localhost", NULL, NULL, NULL);
    fio_io_tls_trust_add(c, tm_ca);
    FIO_ASSERT(tm_io(s, c, 0) == (ml_sni ? ml : ec),
               "IO SNI (ML-DSA-44 entry: %s)",
               ml_sni ? "SNI" : "default");
  }
  TM_BALANCED("IO handshakes");
  fprintf(stderr, "* mldsa44 IO handshakes (mTLS, SNI): OK\n");
}

#if HAVE_OPENSSL && FIO_OS_POSIX
/* *****************************************************************************
OpenSSL interoperability (memory BIOs; ML-DSA in TLS needs OpenSSL 3.5+)
***************************************************************************** */
#include <openssl/err.h>
#include <openssl/opensslv.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#endif

#if HAVE_OPENSSL && FIO_OS_POSIX && OPENSSL_VERSION_NUMBER >= 0x30500000L
FIO_SFUNC X509 *tm_ossl_x509(const char *pem) {
  BIO *b = BIO_new_mem_buf(pem, -1);
  X509 *x = b ? PEM_read_bio_X509(b, NULL, NULL, NULL) : NULL;
  BIO_free(b);
  FIO_ASSERT(x, "OpenSSL failed to load a certificate");
  return x;
}

FIO_SFUNC EVP_PKEY *tm_ossl_key(const char *pem) {
  BIO *b = BIO_new_mem_buf(pem, -1);
  EVP_PKEY *k = b ? PEM_read_bio_PrivateKey(b, NULL, NULL, NULL) : NULL;
  BIO_free(b);
  FIO_ASSERT(k, "OpenSSL failed to load a private key");
  return k;
}

FIO_SFUNC SSL *tm_ossl_new(SSL_CTX *ctx) {
  SSL *ssl = SSL_new(ctx);
  BIO *rb = BIO_new(BIO_s_mem()), *wb = BIO_new(BIO_s_mem());
  FIO_ASSERT(ssl && rb && wb, "OpenSSL allocation failed");
  SSL_set_bio(ssl, rb, wb);
  return ssl;
}

/** Moves pending OpenSSL output into a native endpoint and its answer back.
 * Returns 0 on success, -1 if the native endpoint failed. */
FIO_SFUNC int tm_ossl_pump(SSL *ssl, void *native, int is_server) {
  static uint8_t in[65536], out[65536];
  size_t in_len = 0;
  BIO *wb = SSL_get_wbio(ssl);
  for (int n; (n = BIO_read(wb, in + in_len, (int)(sizeof(in) - in_len))) > 0;)
    in_len += (size_t)n;
  if (!in_len)
    return 0;
  int out_len = tm_feed(native, is_server, in, in_len, out, sizeof(out));
  if (out_len < 0)
    return -1;
  if (out_len)
    FIO_ASSERT(BIO_write(SSL_get_rbio(ssl), out, out_len) == out_len,
               "BIO_write failed");
  return 0;
}

/** OpenSSL client (trusting `ca_pem`; `sigalgs`: its signature_algorithms,
 * NULL: default) -> native server serving `s`. With `cl_key`, OpenSSL
 * presents the `cl_leaf` client certificate, which the native server
 * requires and verifies against `server_root` (OpenSSL may add issuers from
 * its store). Returns 1 when both ends
 * connect and verify; `*s_alert`: the native server's alert. */
/** OpenSSL TLS 1.3 cipher suites for both helpers (NULL: default). */
static const char *tm_ossl_suites;

FIO_SFUNC int tm_ossl_client(tm_cred_s *s,
                             const char *ca_pem,
                             const char *sigalgs,
                             const char *cl_leaf,
                             const char *cl_key,
                             const char *server_root,
                             uint8_t *s_alert) {
  static tm_trust_s st;
  fio_tls13_server_s server;
  fio_tls13_server_init(&server);
  fio_tls13_server_set_cert_chain(&server, s->chain, s->count);
  fio_tls13_server_set_private_key(&server,
                                   FIO_UBUF_INFO2(s->key, s->key_len),
                                   (fio_tls13_signature_algo_e)s->algo);
  if (cl_key) {
    fio_tls13_server_require_client_cert(&server, 2);
    fio_tls13_server_set_trust_store(&server, tm_trust(&st, server_root));
  }
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  FIO_ASSERT(ctx, "SSL_CTX_new failed");
  SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION);
  if (tm_ossl_suites)
    FIO_ASSERT(SSL_CTX_set_ciphersuites(ctx, tm_ossl_suites) == 1,
               "SSL_CTX_set_ciphersuites failed");
  SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
  if (sigalgs)
    FIO_ASSERT(SSL_CTX_set1_sigalgs_list(ctx, sigalgs) == 1,
               "SSL_CTX_set1_sigalgs_list(%s) failed",
               sigalgs);
  X509 *ca = tm_ossl_x509(ca_pem), *leaf = NULL;
  FIO_ASSERT(X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), ca) == 1,
             "X509_STORE_add_cert failed");
  EVP_PKEY *key = NULL;
  if (cl_key) {
    leaf = tm_ossl_x509(cl_leaf);
    key = tm_ossl_key(cl_key);
    FIO_ASSERT(SSL_CTX_use_certificate(ctx, leaf) == 1 &&
                   SSL_CTX_use_PrivateKey(ctx, key) == 1,
               "OpenSSL client certificate setup failed");
  }
  SSL *ssl = tm_ossl_new(ctx);
  SSL_set_tlsext_host_name(ssl, "localhost");
  FIO_ASSERT(SSL_set1_host(ssl, "localhost") == 1, "SSL_set1_host failed");
  SSL_set_connect_state(ssl);
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  int r = 0, failed = 0;
  for (int i = 0; i < 16 && !failed; ++i) {
    r = SSL_do_handshake(ssl);
    if (r != 1 && SSL_get_error(ssl, r) != SSL_ERROR_WANT_READ)
      break;
    failed = tm_ossl_pump(ssl, &server, 1);
    if (r == 1 && fio_tls13_server_is_connected(&server))
      break;
  }
  FIO_LOG_LEVEL_SET(lvl);
  int ok = !failed && r == 1 && fio_tls13_server_is_connected(&server) &&
           SSL_get_verify_result(ssl) == X509_V_OK &&
           SSL_version(ssl) == TLS1_3_VERSION &&
           server.signature_algo == s->algo &&
           (!tm_ossl_suites || server.use_sha384) &&
           (!cl_key || (fio_tls13_server_client_cert_verified(&server) &&
                        server.peer_auth.chain.count >= 1));
  *s_alert = server.alert_description;
  ERR_clear_error();
  SSL_free(ssl);
  X509_free(ca);
  X509_free(leaf);
  EVP_PKEY_free(key);
  SSL_CTX_free(ctx);
  fio_tls13_server_destroy(&server);
  return ok;
}

/** Native client (trusting `trust_pem`) -> OpenSSL server presenting `leaf`
 * (+ `issuer`) and `key_pem`. With `c`, the native client holds that client
 * certificate and OpenSSL requests one (`required`: fail without), trusting
 * `root_pem`, accepting `client_sigalgs` (NULL: default). Returns 1: verified
 * both ways, 2: connected without a client certificate, 0: failed.
 * `*peer_scheme`: the scheme the native client received. */
FIO_SFUNC int tm_ossl_server(const char *leaf_pem,
                             const char *issuer_pem,
                             const char *key_pem,
                             const char *trust_pem,
                             tm_cred_s *c,
                             const char *root_pem,
                             const char *client_sigalgs,
                             int required,
                             uint16_t *peer_scheme) {
  static tm_trust_s ct;
  SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
  FIO_ASSERT(ctx, "SSL_CTX_new failed");
  SSL_CTX_set_min_proto_version(ctx, TLS1_3_VERSION);
  if (tm_ossl_suites)
    FIO_ASSERT(SSL_CTX_set_ciphersuites(ctx, tm_ossl_suites) == 1,
               "SSL_CTX_set_ciphersuites failed");
  X509 *leaf = tm_ossl_x509(leaf_pem), *issuer = tm_ossl_x509(issuer_pem);
  X509 *root = c ? tm_ossl_x509(root_pem) : NULL;
  EVP_PKEY *pk = tm_ossl_key(key_pem);
  FIO_ASSERT(SSL_CTX_use_certificate(ctx, leaf) == 1 &&
                 SSL_CTX_add1_chain_cert(ctx, issuer) == 1 &&
                 SSL_CTX_use_PrivateKey(ctx, pk) == 1 &&
                 SSL_CTX_check_private_key(ctx) == 1,
             "OpenSSL server setup failed");
  if (c) {
    FIO_ASSERT(X509_STORE_add_cert(SSL_CTX_get_cert_store(ctx), root) == 1,
               "X509_STORE_add_cert failed");
    SSL_CTX_set_verify(ctx,
                       SSL_VERIFY_PEER |
                           (required ? SSL_VERIFY_FAIL_IF_NO_PEER_CERT : 0),
                       NULL);
    if (client_sigalgs)
      FIO_ASSERT(SSL_CTX_set1_client_sigalgs_list(ctx, client_sigalgs) == 1,
                 "SSL_CTX_set1_client_sigalgs_list(%s) failed",
                 client_sigalgs);
  }
  SSL *ssl = tm_ossl_new(ctx);
  SSL_set_accept_state(ssl);
  fio_tls13_client_s client;
  fio_tls13_client_init(&client, "localhost");
  fio_tls13_client_set_trust_store(&client, tm_trust(&ct, trust_pem));
  if (c)
    fio_tls13_client_set_cert_chain(&client,
                                    c->chain,
                                    c->count,
                                    FIO_UBUF_INFO2(c->key, c->key_len),
                                    (fio_tls13_signature_algo_e)c->algo);
  static uint8_t buf[4096];
  int n = fio_tls13_client_start(&client, buf, sizeof(buf));
  FIO_ASSERT(n > 0 && BIO_write(SSL_get_rbio(ssl), buf, n) == n,
             "native client start failed");
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  int r = 0, failed = 0;
  for (int i = 0; i < 16 && !failed; ++i) {
    r = SSL_do_handshake(ssl);
    if (r == 1 && fio_tls13_client_is_connected(&client))
      break; /* (post-handshake tickets are not fed to the client) */
    if (r != 1 && SSL_get_error(ssl, r) != SSL_ERROR_WANT_READ)
      break;
    failed = tm_ossl_pump(ssl, &client, 0);
  }
  FIO_LOG_LEVEL_SET(lvl);
  X509 *peer = SSL_get1_peer_certificate(ssl);
  int result = 0;
  if (!failed && r == 1 && fio_tls13_client_is_connected(&client) &&
      fio_tls13_client_is_cert_verified(&client) &&
      (!tm_ossl_suites || client.use_sha384))
    result = peer ? (SSL_get_verify_result(ssl) == X509_V_OK) : 2;
  *peer_scheme = client.peer_signature_algo;
  ERR_clear_error();
  X509_free(peer);
  fio_tls13_client_destroy(&client);
  SSL_free(ssl);
  EVP_PKEY_free(pk);
  X509_free(leaf);
  X509_free(issuer);
  X509_free(root);
  SSL_CTX_free(ctx);
  return result;
}

FIO_SFUNC void tm_test_openssl(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  const char *mlca = tm_mlca_pem, *p256ca = fio___test_mldsa_p256ca,
             *mlkey = fio___test_mldsa_key_both;
  uint8_t a = 0;
  uint16_t sch = 0;
  /* OpenSSL client -> native server */
  FIO_ASSERT(tm_ossl_client(&tm_c_ml, mlca, NULL, NULL, NULL, NULL, &a),
             "OpenSSL client (default sigalgs) -> native ML-DSA-44 server "
             "(alert %d)",
             a);
  FIO_ASSERT(tm_ossl_client(&tm_c_ml, mlca, "mldsa44", NULL, NULL, NULL, &a),
             "OpenSSL client (mldsa44 only) -> native ML-DSA-44 server");
  FIO_ASSERT(tm_ossl_client(&tm_c_mlp, p256ca, NULL, NULL, NULL, NULL, &a),
             "OpenSSL client -> native ML-DSA-44 server (ECDSA issuer)");
  FIO_ASSERT(tm_ossl_client(&tm_c_p256, mlca, NULL, NULL, NULL, NULL, &a),
             "OpenSSL client -> native P-256 server (ML-DSA issuer)");
  FIO_ASSERT(tm_ossl_client(&tm_c_p256, mlca, NULL, tm_ml_pem, mlkey, mlca, &a),
             "OpenSSL ML-DSA-44 client certificate -> native server (alert %d)",
             a);
  FIO_ASSERT(tm_ossl_client(&tm_c_ml,
                            mlca,
                            NULL,
                            fio___test_mldsa_ml_by_p256,
                            mlkey,
                            p256ca,
                            &a),
             "OpenSSL ML-DSA-44 client -> native ML-DSA-44 server");
  FIO_ASSERT(!tm_ossl_client(&tm_c_ml,
                             mlca,
                             "ECDSA+SHA256:ed25519",
                             NULL,
                             NULL,
                             NULL,
                             &a) &&
                 a == FIO_TLS13_ALERT_HANDSHAKE_FAILURE,
             "OpenSSL client without mldsa44 -> native ML-DSA-44 server must "
             "fail (alert %d)",
             a);
  /* native client -> OpenSSL server */
  FIO_ASSERT(
      tm_ossl_server(tm_ml_pem, mlca, mlkey, mlca, NULL, NULL, NULL, 0, &sch) ==
              2 &&
          sch == ml,
      "native client -> OpenSSL ML-DSA-44 server (scheme 0x%04x)",
      sch);
  FIO_ASSERT(tm_ossl_server(fio___test_mldsa_ml_by_p256,
                            p256ca,
                            mlkey,
                            p256ca,
                            NULL,
                            NULL,
                            NULL,
                            0,
                            &sch) == 2 &&
                 sch == ml,
             "native client -> OpenSSL ML-DSA-44 server (ECDSA issuer)");
  FIO_ASSERT(tm_ossl_server(fio___test_mldsa_p256_by_ml,
                            mlca,
                            tm_p256_key,
                            mlca,
                            NULL,
                            NULL,
                            NULL,
                            0,
                            &sch) == 2 &&
                 sch == ec,
             "native client -> OpenSSL P-256 server (ML-DSA issuer)");
  FIO_ASSERT(tm_ossl_server(fio___test_mldsa_p256_by_ml,
                            mlca,
                            tm_p256_key,
                            mlca,
                            &tm_c_ml,
                            mlca,
                            NULL,
                            1,
                            &sch) == 1,
             "native ML-DSA-44 client certificate -> OpenSSL server");
  FIO_ASSERT(tm_ossl_server(tm_ml_pem,
                            mlca,
                            mlkey,
                            mlca,
                            &tm_c_mlp,
                            p256ca,
                            "mldsa44",
                            1,
                            &sch) == 1 &&
                 sch == ml,
             "native ML-DSA-44 client -> OpenSSL ML-DSA-44 server (mldsa44)");
  FIO_ASSERT(tm_ossl_server(tm_ml_pem,
                            mlca,
                            mlkey,
                            mlca,
                            &tm_c_ml,
                            mlca,
                            "ECDSA+SHA256",
                            0,
                            &sch) == 2,
             "OpenSSL server not accepting mldsa44: the native client should "
             "send no certificate");
  FIO_ASSERT(!tm_ossl_server(tm_ml_pem,
                             mlca,
                             mlkey,
                             mlca,
                             &tm_c_ml,
                             mlca,
                             "ECDSA+SHA256",
                             1,
                             &sch),
             "... and fail when OpenSSL requires one");
  /* SHA-384 transcripts (TLS_AES_256_GCM_SHA384 only), mTLS both ways */
  tm_ossl_suites = "TLS_AES_256_GCM_SHA384";
  FIO_ASSERT(tm_ossl_client(&tm_c_ml,
                            mlca,
                            NULL,
                            fio___test_mldsa_ml_by_p256,
                            mlkey,
                            p256ca,
                            &a),
             "SHA-384: OpenSSL ML-DSA-44 client -> native ML-DSA-44 server "
             "(alert %d)",
             a);
  FIO_ASSERT(tm_ossl_server(tm_ml_pem,
                            mlca,
                            mlkey,
                            mlca,
                            &tm_c_mlp,
                            p256ca,
                            NULL,
                            1,
                            &sch) == 1 &&
                 sch == ml,
             "SHA-384: native ML-DSA-44 client -> OpenSSL ML-DSA-44 server");
  tm_ossl_suites = NULL;
  fprintf(
      stderr,
      "* mldsa44 OpenSSL interop (%s, both directions, mTLS, SHA-384): OK\n",
      OpenSSL_version(OPENSSL_VERSION));
}
#else
FIO_SFUNC void tm_test_openssl(void) {
  fprintf(stderr, "* mldsa44 OpenSSL interop: SKIPPED (no OpenSSL 3.5+)\n");
}
#endif /* OpenSSL 3.5+ */

#else  /* !H___FIO_MLDSA___H */

/** Without FIO_MLDSA the key (and leaf) never load. */
FIO_SFUNC void tm_test_disabled(void) {
  const char *chains[2] = {tm_ml, tm_mlp};
  for (size_t c = 0; c < 2; ++c)
    for (size_t k = 0; k < 3; ++k)
      for (uint8_t client = 0; client < 2; ++client)
        FIO_ASSERT(
            !tm_load(tm_tls(1, "localhost", chains[c], tm_key[k]), client),
            "without FIO_MLDSA an ML-DSA-44 credential can't load");
  FIO_ASSERT(!tm_allocs && !tm_frees, "no ML-DSA key block without FIO_MLDSA");
  fprintf(stderr, "* without FIO_MLDSA, ML-DSA-44 credentials fail: OK\n");
}

/** One native handshake (P-256 server, `server_algo` configured with its
 * key; `client_algo` non-zero: a required client certificate configured with
 * that scheme). Returns the server's alert (the client skips verification:
 * the chain is ML-DSA-issued). */
/** Disabled-build handshake; returns the server's alert. `done` (optional)
 * gets 1 (server connected) | 2 (client connected) | 4 (client verified). */
FIO_SFUNC uint8_t tm_disabled_hs(uint16_t server_algo,
                                 uint16_t client_algo,
                                 int *done) {
  static uint8_t a[65536], b[65536], der[4096], key[32];
  static fio_pem_private_key_s k;
  size_t der_len =
      fio_pem_get_certificate_der(der,
                                  sizeof(der),
                                  fio___test_mldsa_p256_by_ml,
                                  FIO_STRLEN(fio___test_mldsa_p256_by_ml));
  FIO_ASSERT(der_len &&
                 !fio_pem_parse_private_key(&k,
                                            tm_p256_key,
                                            FIO_STRLEN(tm_p256_key)) &&
                 k.type == FIO_PEM_KEY_ECDSA_P256,
             "P-256 fixture");
  FIO_MEMCPY(key, k.ecdsa_p256.private_key, 32);
  fio_pem_private_key_clear(&k);
  fio_ubuf_info_s chain[1] = {FIO_UBUF_INFO2(der, der_len)};
  static const uint8_t *roots[1];
  static size_t lens[1];
  roots[0] = der;
  lens[0] = der_len;
  fio_x509_trust_store_s store = {.roots = roots,
                                  .root_lens = lens,
                                  .root_count = 1};
  fio_tls13_server_s server;
  fio_tls13_client_s client;
  fio_tls13_server_init(&server);
  fio_tls13_server_set_cert_chain(&server, chain, 1);
  fio_tls13_server_set_private_key(&server,
                                   FIO_UBUF_INFO2(key, 32),
                                   (fio_tls13_signature_algo_e)server_algo);
  fio_tls13_client_init(&client, "localhost");
  fio_tls13_client_skip_verification(&client, 1);
  if (client_algo) {
    fio_tls13_server_require_client_cert(&server, 2);
    fio_tls13_server_set_trust_store(&server, &store);
    fio_tls13_client_set_cert_chain(&client,
                                    chain,
                                    1,
                                    FIO_UBUF_INFO2(key, 32),
                                    (fio_tls13_signature_algo_e)client_algo);
  }
  int n = fio_tls13_client_start(&client, a, sizeof(a));
  int lvl = FIO_LOG_LEVEL_GET();
  FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
  for (int round = 0; n > 0 && round < 8; ++round) {
    uint8_t *in = (round & 1) ? b : a, *out = (round & 1) ? a : b;
    size_t in_len = (size_t)n, total = 0;
    while (in_len) {
      size_t out_len = 0;
      int used = (round & 1) ? fio_tls13_client_process(&client,
                                                        in,
                                                        in_len,
                                                        out + total,
                                                        65536 - total,
                                                        &out_len)
                             : fio_tls13_server_process(&server,
                                                        in,
                                                        in_len,
                                                        out + total,
                                                        65536 - total,
                                                        &out_len);
      if (used <= 0) {
        total = 0;
        break;
      }
      total += out_len;
      in += used;
      in_len -= (size_t)used;
    }
    n = (int)total;
  }
  FIO_LOG_LEVEL_SET(lvl);
  uint8_t alert = server.alert_description;
  if (done)
    *done = fio_tls13_server_is_connected(&server) |
            (fio_tls13_client_is_connected(&client) << 1) |
            (fio_tls13_server_client_cert_verified(&server) << 2);
  FIO_ASSERT(client_algo != FIO_TLS13_SIGNATURE_MLDSA44 ||
                 !fio_tls13_server_client_cert_verified(&server),
             "without FIO_MLDSA nothing verifies an mldsa44 client");
  fio_tls13_client_destroy(&client);
  fio_tls13_server_destroy(&server);
  return alert;
}

/** Without FIO_MLDSA, 0x0904 is a known name but no scheme: never offered,
 * accepted, signed or verified. */
FIO_SFUNC void tm_test_disabled_protocol(void) {
  const uint16_t ml = FIO_TLS13_SIGNATURE_MLDSA44,
                 ec = FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256;
  FIO_ASSERT(ml == 0x0904, "the enum value is defined in every build");
  FIO_ASSERT(!fio___tls13_sig_algo_known(ml) &&
                 FIO___TLS13_SIG_MAX == FIO_RSA_MAX_BYTES,
             "without FIO_MLDSA mldsa44 is unknown, sizing is RSA's");
  for (size_t i = 0; i < FIO___TLS13_SIG_ALGOS_COUNT; ++i)
    FIO_ASSERT(fio___tls13_sig_algos[i] != ml, "mldsa44 must not be offered");
  { /* ClientHello offer and CertificateRequest (known-filter) */
    uint8_t random[32] = {1}, x25519_pk[32] = {9};
    static uint8_t ch[4096], cr[256];
    static fio___tls13_client_hello_s parsed;
    int n = fio_tls13_build_client_hello(ch,
                                         sizeof(ch),
                                         random,
                                         "localhost",
                                         x25519_pk,
                                         NULL,
                                         0);
    FIO_ASSERT(
        n > 4 &&
            !fio___tls13_parse_client_hello(&parsed, ch + 4, (size_t)n - 4) &&
            parsed.algo_count == FIO___TLS13_SIG_ALGOS_COUNT,
        "ClientHello build / parse");
    for (size_t i = 0; i < parsed.algo_count; ++i)
      FIO_ASSERT(parsed.algos[i] != ml, "the ClientHello offered mldsa44");
    const uint16_t peer[] = {ml, ec};
    uint8_t ctx[1] = {7};
    n = fio_tls13_build_certificate_request(cr,
                                            sizeof(cr),
                                            FIO_UBUF_INFO2(ctx, 1),
                                            peer,
                                            2);
    fio_tls13_certificate_request_s req;
    FIO_ASSERT(
        n > 4 &&
            !fio_tls13_parse_certificate_request(&req, cr + 4, (size_t)n - 4) &&
            req.algo_count == 1 && req.algos[0] == ec,
        "the known-filter must drop mldsa44 from a peer list");
    FIO_ASSERT(!fio___tls13_sig_select(ml, req.algos, req.algo_count),
               "a filtered peer list never selects mldsa44");
  }
  { /* a directly configured mldsa44 scheme can't sign or verify */
    static uint8_t msg[8 + 2420 + 8], key[2560], sig[2420], der[4096];
    uint8_t th[32] = {0};
    FIO_MEMSET(key, 0x11, sizeof(key));
    int lvl = FIO_LOG_LEVEL_GET();
    FIO_LOG_LEVEL_SET(FIO_LOG_LEVEL_FATAL);
    FIO_ASSERT(fio___tls13_write_certificate_verify(msg,
                                                    sizeof(msg),
                                                    ml,
                                                    FIO_UBUF_INFO2(key, 2560),
                                                    1,
                                                    th,
                                                    32) == -1,
               "without FIO_MLDSA mldsa44 can't sign");
    size_t der_len =
        fio_pem_get_certificate_der(der,
                                    sizeof(der),
                                    fio___test_mldsa_p256_by_ml,
                                    FIO_STRLEN(fio___test_mldsa_p256_by_ml));
    fio_x509_cert_s leaf;
    FIO_ASSERT(der_len && !fio_x509_parse(&leaf, der, der_len), "leaf");
    fio_tls13_client_s cl;
    fio_tls13_client_init(&cl, "localhost");
    FIO_ASSERT(
        fio___tls13_verify_cv_signature(&cl, &leaf, ml, sig, sizeof(sig)),
        "without FIO_MLDSA a client can't verify mldsa44");
    fio_tls13_client_destroy(&cl);
    FIO_LOG_LEVEL_SET(lvl);
  }
  /* configured mldsa44 schemes in handshakes: never selected */
  int done = 0;
  FIO_ASSERT(!tm_disabled_hs(ec, 0, &done) && done == 3,
             "control: a P-256 server completes (state %d)",
             done);
  FIO_ASSERT(tm_disabled_hs(ml, 0, NULL) == FIO_TLS13_ALERT_HANDSHAKE_FAILURE,
             "a server configured for mldsa44 must fail (handshake_failure)");
  FIO_ASSERT(!tm_disabled_hs(ec, ec, &done) && done == 7,
             "control: a P-256 client is verified (state %d)",
             done);
  FIO_ASSERT(tm_disabled_hs(ec, ml, NULL) ==
                 FIO_TLS13_ALERT_CERTIFICATE_REQUIRED,
             "a client configured for mldsa44 sends no certificate");
  fprintf(stderr,
          "* without FIO_MLDSA, mldsa44 is never offered, signed or "
          "verified: OK\n");
}
#endif /* H___FIO_MLDSA___H */

int main(void) {
  tm_files();
#if defined(H___FIO_MLDSA___H)
  tm_test_store();
  tm_test_mismatch();
  tm_test_sni();
  tm_test_errors();
  tm_proto_load();
  tm_test_offers();
  tm_test_cv();
  tm_test_handshake();
  tm_test_framing();
  tm_test_pool();
  tm_test_sha384();
  tm_test_io();
  tm_test_openssl();
#else
  tm_test_disabled();
  tm_test_disabled_protocol();
#endif
  tm_test_public();
  tm_files_unlink();
  return 0;
}
