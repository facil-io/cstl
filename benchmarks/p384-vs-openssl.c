/* *****************************************************************************
P-384 performance benchmark (154 p384.h), OpenSSL figures informational

Gating operations (public API only): key pair generation, public key
derivation, signing, and DER verification with uncompressed (97 byte) and
compressed (49 byte) public keys. Inputs are fixed public data shared by every
binary: the RFC 6979 A.2.6 key, SHA-384("sample") and its RFC 6979 signature
(verification rows do identical work in every run). Key generation draws a
random scalar and signing a random nonce on each call, by design. When OpenSSL
is available, the matching libcrypto operations run as informational rows and
cross-check the outputs (OpenSSL verifies our signature, we verify OpenSSL's,
derived keys match).

Each operation runs `P384_BENCH_ROUNDS` rounds (default 7); the first two are
warm-up rounds and are discarded. Per-round iterations are calibrated in the
first warm-up round to about `P384_BENCH_MS` milliseconds (default 100), unless
`P384_BENCH_ITERS` fixes them. Results go to stdout as CSV rows:

  p384bench,v1,<op>,<impl>,<iters>,<rounds>,<median_ns>,<min_ns>,<max_ns>,<cv%>

(nanoseconds per operation over the measured rounds; human output on stderr).
***************************************************************************** */
#include "tests/test-helpers.h"

#define FIO_P384
#define FIO_SHA2
#define FIO_RAND
#define FIO_TIME
#include FIO_INCLUDE_FILE

#include <stdlib.h>

#if HAVE_OPENSSL
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/obj_mac.h>
/* OpenSSL 3.x deprecated EC_KEY; tests/p384.c uses it the same way. */
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#endif

/* *****************************************************************************
Benchmark state (fixed inputs, so every round does identical public work)
***************************************************************************** */

static struct {
  uint8_t sk[48];
  uint8_t pk[97];
  uint8_t comp[49];
  uint8_t hash[48];
  uint8_t sig[104];
  size_t sig_len;
  uint8_t out[104];
  size_t out_len;
  uint8_t out_sk[48];
#if HAVE_OPENSSL
  EC_KEY *ossl_key;
  BIGNUM *ossl_d;
  unsigned char ossl_sig[112];
  unsigned int ossl_sig_len;
#endif
} p384b;

static int p384b_keypair(void) {
  return fio_p384_keypair(p384b.out_sk, p384b.out);
}
static int p384b_public_key(void) {
  return fio_p384_public_key(p384b.out, p384b.sk);
}
static int p384b_sign(void) {
  return fio_ecdsa_p384_sign(p384b.out,
                             &p384b.out_len,
                             sizeof(p384b.out),
                             p384b.hash,
                             p384b.sk);
}
static int p384b_verify_u(void) {
  return fio_ecdsa_p384_verify(p384b.sig,
                               p384b.sig_len,
                               p384b.hash,
                               p384b.pk,
                               97);
}
static int p384b_verify_c(void) {
  return fio_ecdsa_p384_verify(p384b.sig,
                               p384b.sig_len,
                               p384b.hash,
                               p384b.comp,
                               49);
}

#if HAVE_OPENSSL
static int p384b_ossl_keypair(void) {
  EC_KEY *k = EC_KEY_new_by_curve_name(NID_secp384r1);
  int r = (k && EC_KEY_generate_key(k) == 1) ? 0 : -1;
  EC_KEY_free(k);
  return r;
}
static int p384b_ossl_public_key(void) {
  const EC_GROUP *g = EC_KEY_get0_group(p384b.ossl_key);
  EC_POINT *pt = EC_POINT_new(g);
  int r = -1;
  if (pt && EC_POINT_mul(g, pt, p384b.ossl_d, NULL, NULL, NULL) == 1 &&
      EC_POINT_point2oct(g,
                         pt,
                         POINT_CONVERSION_UNCOMPRESSED,
                         p384b.out,
                         97,
                         NULL) == 97)
    r = 0;
  EC_POINT_free(pt);
  return r;
}
static int p384b_ossl_sign(void) {
  unsigned int len = sizeof(p384b.ossl_sig);
  return ECDSA_sign(0, p384b.hash, 48, p384b.ossl_sig, &len, p384b.ossl_key) ==
                 1
             ? 0
             : -1;
}
static int p384b_ossl_verify(void) {
  return ECDSA_verify(0,
                      p384b.hash,
                      48,
                      p384b.sig,
                      (int)p384b.sig_len,
                      p384b.ossl_key) == 1
             ? 0
             : -1;
}
#endif

/* *****************************************************************************
Measurement
***************************************************************************** */

typedef struct {
  const char *op;
  const char *impl;
  int (*fn)(void);
} p384b_case_s;

static size_t p384b_env(const char *name, size_t dflt) {
  const char *v = getenv(name);
  if (!v || !*v)
    return dflt;
  size_t r = (size_t)strtoull(v, NULL, 10);
  return r ? r : dflt;
}

static int p384b_cmp(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

#define P384B_MAX_ROUNDS 64

static void p384b_run(const p384b_case_s *c,
                      size_t rounds,
                      size_t fixed_iters,
                      size_t target_ms) {
  double ns[P384B_MAX_ROUNDS];
  size_t iters = fixed_iters ? fixed_iters : 1;
  size_t measured = 0;
  for (size_t round = 0; round < rounds; ++round) {
    int failed = 0;
    if (!round && !fixed_iters) { /* calibrate during the first warm-up */
      int64_t start = fio_time_nano();
      int64_t limit = (int64_t)target_ms * 1000000;
      iters = 0;
      do {
        failed |= c->fn();
        ++iters;
      } while (fio_time_nano() - start < limit);
      if (iters < 8)
        iters = 8;
      FIO_ASSERT(!failed, "P-384 benchmark: %s/%s failed", c->impl, c->op);
      continue;
    }
    int64_t start = fio_time_nano();
    for (size_t i = 0; i < iters; ++i)
      failed |= c->fn();
    int64_t elapsed = fio_time_nano() - start;
    FIO_ASSERT(!failed, "P-384 benchmark: %s/%s failed", c->impl, c->op);
    if (round >= 2)
      ns[measured++] = (double)elapsed / (double)iters;
  }
  double sorted[P384B_MAX_ROUNDS], mean = 0, var = 0;
  FIO_MEMCPY(sorted, ns, sizeof(double) * measured);
  qsort(sorted, measured, sizeof(double), p384b_cmp);
  for (size_t i = 0; i < measured; ++i)
    mean += ns[i];
  mean /= (double)measured;
  for (size_t i = 0; i < measured; ++i)
    var += (ns[i] - mean) * (ns[i] - mean);
  var /= (double)(measured > 1 ? measured - 1 : 1);
  double median = (measured & 1) ? sorted[measured / 2]
                                 : (sorted[measured / 2 - 1] +
                                    sorted[measured / 2]) /
                                       2.0;
  double cv = mean > 0 ? 100.0 * sqrt(var) / mean : 0;
  fprintf(stderr,
          "  %-8s %-12s %10.0f ns/op  (%8.1f op/s, CV %.2f%%, %zu x %zu)\n",
          c->impl,
          c->op,
          median,
          1e9 / median,
          cv,
          measured,
          iters);
  fprintf(stdout,
          "p384bench,v1,%s,%s,%zu,%zu,%.0f,%.0f,%.0f,%.2f\n",
          c->op,
          c->impl,
          iters,
          measured,
          median,
          sorted[0],
          sorted[measured - 1],
          cv);
  fflush(stdout);
}

/* *****************************************************************************
Setup and cross-checks
***************************************************************************** */

/* RFC 6979 A.2.6: private key, public key, SHA-384("sample") and the DER
 * signature for it (same values as tests/p384.c). */
static const uint8_t p384b_rfc_sk[48] = {
    0x6B, 0x9D, 0x3D, 0xAD, 0x2E, 0x1B, 0x8C, 0x1C, 0x05, 0xB1, 0x98, 0x75,
    0xB6, 0x65, 0x9F, 0x4D, 0xE2, 0x3C, 0x3B, 0x66, 0x7B, 0xF2, 0x97, 0xBA,
    0x9A, 0xA4, 0x77, 0x40, 0x78, 0x71, 0x37, 0xD8, 0x96, 0xD5, 0x72, 0x4E,
    0x4C, 0x70, 0xA8, 0x25, 0xF8, 0x72, 0xC9, 0xEA, 0x60, 0xD2, 0xED, 0xF5};
static const uint8_t p384b_rfc_pk[97] = {
    0x04, 0xec, 0x3a, 0x4e, 0x41, 0x5b, 0x4e, 0x19, 0xa4, 0x56, 0x86,
    0x18, 0x02, 0x9f, 0x42, 0x7f, 0xa5, 0xda, 0x9a, 0x8b, 0xc4, 0xae,
    0x92, 0xe0, 0x2e, 0x06, 0xaa, 0xe5, 0x28, 0x6b, 0x30, 0x0c, 0x64,
    0xde, 0xf8, 0xf0, 0xea, 0x90, 0x55, 0x86, 0x60, 0x64, 0xa2, 0x54,
    0x51, 0x54, 0x80, 0xbc, 0x13, 0x80, 0x15, 0xd9, 0xb7, 0x2d, 0x7d,
    0x57, 0x24, 0x4e, 0xa8, 0xef, 0x9a, 0xc0, 0xc6, 0x21, 0x89, 0x67,
    0x08, 0xa5, 0x93, 0x67, 0xf9, 0xdf, 0xb9, 0xf5, 0x4c, 0xa8, 0x4b,
    0x3f, 0x1c, 0x9d, 0xb1, 0x28, 0x8b, 0x23, 0x1c, 0x3a, 0xe0, 0xd4,
    0xfe, 0x73, 0x44, 0xfd, 0x25, 0x33, 0x26, 0x47, 0x20};
static const uint8_t p384b_rfc_hash[48] = {
    0x9a, 0x90, 0x83, 0x50, 0x5b, 0xc9, 0x22, 0x76, 0xae, 0xc4, 0xbe, 0x31,
    0x26, 0x96, 0xef, 0x7b, 0xf3, 0xbf, 0x60, 0x3f, 0x4b, 0xbd, 0x38, 0x11,
    0x96, 0xa0, 0x29, 0xf3, 0x40, 0x58, 0x53, 0x12, 0x31, 0x3b, 0xca, 0x4a,
    0x9b, 0x5b, 0x89, 0x0e, 0xfe, 0xe4, 0x2c, 0x77, 0xb1, 0xee, 0x25, 0xfe};
static const uint8_t p384b_rfc_sig[104] = {
    0x30, 0x66, 0x02, 0x31, 0x00, 0x94, 0xed, 0xbb, 0x92, 0xa5, 0xec, 0xb8,
    0xaa, 0xd4, 0x73, 0x6e, 0x56, 0xc6, 0x91, 0x91, 0x6b, 0x3f, 0x88, 0x14,
    0x06, 0x66, 0xce, 0x9f, 0xa7, 0x3d, 0x64, 0xc4, 0xea, 0x95, 0xad, 0x13,
    0x3c, 0x81, 0xa6, 0x48, 0x15, 0x2e, 0x44, 0xac, 0xf9, 0x6e, 0x36, 0xdd,
    0x1e, 0x80, 0xfa, 0xbe, 0x46, 0x02, 0x31, 0x00, 0x99, 0xef, 0x4a, 0xeb,
    0x15, 0xf1, 0x78, 0xce, 0xa1, 0xfe, 0x40, 0xdb, 0x26, 0x03, 0x13, 0x8f,
    0x13, 0x0e, 0x74, 0x0a, 0x19, 0x62, 0x45, 0x26, 0x20, 0x3b, 0x63, 0x51,
    0xd0, 0xa3, 0xa9, 0x4f, 0xa3, 0x29, 0xc1, 0x45, 0x78, 0x6e, 0x67, 0x9e,
    0x7b, 0x82, 0xc7, 0x1a, 0x38, 0x62, 0x8a, 0xc8};

static void p384b_setup(void) {
  FIO_MEMCPY(p384b.sk, p384b_rfc_sk, 48);
  FIO_MEMCPY(p384b.pk, p384b_rfc_pk, 97);
  FIO_MEMCPY(p384b.hash, p384b_rfc_hash, 48);
  FIO_MEMCPY(p384b.sig, p384b_rfc_sig, 104);
  p384b.sig_len = 104;
  p384b.comp[0] = (uint8_t)(0x02 | (p384b.pk[96] & 1));
  FIO_MEMCPY(p384b.comp + 1, p384b.pk + 1, 48);
  FIO_ASSERT(!fio_p384_public_key(p384b.out, p384b.sk) &&
                 !FIO_MEMCMP(p384b.out, p384b.pk, 97),
             "P-384 RFC 6979 public key derivation failed");
  FIO_ASSERT(!p384b_verify_u() && !p384b_verify_c(),
             "P-384 RFC 6979 signature should verify");
  FIO_ASSERT(!p384b_sign() && !fio_ecdsa_p384_verify(p384b.out,
                                                     p384b.out_len,
                                                     p384b.hash,
                                                     p384b.pk,
                                                     97),
             "P-384 sign / verify setup failed");
#if HAVE_OPENSSL
  { /* OpenSSL holds the same key: it must accept our key and signature */
    p384b.ossl_key = EC_KEY_new_by_curve_name(NID_secp384r1);
    const EC_GROUP *g = p384b.ossl_key ? EC_KEY_get0_group(p384b.ossl_key)
                                       : NULL;
    EC_POINT *pt = g ? EC_POINT_new(g) : NULL;
    p384b.ossl_d = BN_bin2bn(p384b.sk, 48, NULL);
    FIO_ASSERT(pt && p384b.ossl_d &&
                   EC_POINT_oct2point(g, pt, p384b.pk, 97, NULL) == 1 &&
                   EC_KEY_set_private_key(p384b.ossl_key, p384b.ossl_d) == 1 &&
                   EC_KEY_set_public_key(p384b.ossl_key, pt) == 1 &&
                   EC_KEY_check_key(p384b.ossl_key) == 1,
               "OpenSSL rejected the P-384 benchmark key");
    EC_POINT_free(pt);
    FIO_ASSERT(!p384b_ossl_verify(), "OpenSSL rejected the RFC signature");
    FIO_ASSERT(ECDSA_verify(0,
                            p384b.hash,
                            48,
                            p384b.out,
                            (int)p384b.out_len,
                            p384b.ossl_key) == 1,
               "OpenSSL rejected our fresh P-384 signature");
    FIO_ASSERT(!p384b_ossl_public_key() && !FIO_MEMCMP(p384b.out, p384b.pk, 97),
               "OpenSSL derived a different P-384 public key");
    unsigned int len = sizeof(p384b.ossl_sig);
    FIO_ASSERT(ECDSA_sign(0,
                          p384b.hash,
                          48,
                          p384b.ossl_sig,
                          &len,
                          p384b.ossl_key) == 1 &&
                   !fio_ecdsa_p384_verify(p384b.ossl_sig,
                                          len,
                                          p384b.hash,
                                          p384b.comp,
                                          49),
               "P-384 failed to verify an OpenSSL signature");
  }
#endif
}

int main(void) {
  size_t rounds = p384b_env("P384_BENCH_ROUNDS", 7);
  size_t fixed_iters = p384b_env("P384_BENCH_ITERS", 0);
  size_t target_ms = p384b_env("P384_BENCH_MS", 100);
  if (rounds < 3)
    rounds = 3;
  if (rounds > P384B_MAX_ROUNDS)
    rounds = P384B_MAX_ROUNDS;
  static const p384b_case_s cases[] = {
      {"keypair", "fio", p384b_keypair},
      {"public_key", "fio", p384b_public_key},
      {"sign", "fio", p384b_sign},
      {"verify_u", "fio", p384b_verify_u},
      {"verify_c", "fio", p384b_verify_c},
#if HAVE_OPENSSL
      {"keypair", "openssl", p384b_ossl_keypair},
      {"public_key", "openssl", p384b_ossl_public_key},
      {"sign", "openssl", p384b_ossl_sign},
      {"verify_u", "openssl", p384b_ossl_verify},
#endif
  };
  p384b_setup();
  fprintf(stderr,
          "P-384 benchmark: %zu rounds (2 warm-up), %s iterations\n",
          rounds,
          fixed_iters ? "fixed" : "calibrated");
#if defined(__VERSION__)
  fprintf(stdout, "p384bench-meta,v1,compiler,\"%s\"\n", __VERSION__);
#endif
#if HAVE_OPENSSL
  fprintf(stdout,
          "p384bench-meta,v1,openssl,\"%s\"\n",
          OpenSSL_version(OPENSSL_VERSION));
#else
  fprintf(stdout, "p384bench-meta,v1,openssl,none\n");
#endif
  fprintf(stdout, "p384bench-meta,v1,workload,rfc6979-a26-sample\n");
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    p384b_run(cases + i, rounds, fixed_iters, target_ms);
#if HAVE_OPENSSL
  BN_free(p384b.ossl_d);
  EC_KEY_free(p384b.ossl_key);
#endif
  fio_secure_zero(&p384b, sizeof(p384b));
  return 0;
}
