/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_MLDSA              /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




                              ML-DSA-44 (FIPS 204)
                   Post-Quantum Module-Lattice Digital Signatures




Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_MLDSA) && !defined(H___FIO_MLDSA___H)
#define H___FIO_MLDSA___H

/* *****************************************************************************
ML-DSA-44 Module

Pure ML-DSA-44 (FIPS 204, security category 2). HashML-DSA, ML-DSA-65/87,
external-mu and streaming signing are out of scope.

Dependencies (explicitly selected in `000 dependencies.h`): SHAKE (FIO_SHA3),
the random module (FIO_RAND) and core (fio_secure_zero, buffer views).

**Note**: This implementation has not been audited. Use at your own risk.
***************************************************************************** */

/* *****************************************************************************
ML-DSA-44 Constants
***************************************************************************** */

/** ML-DSA-44 encoded public key length in bytes. */
#define FIO_MLDSA44_PUBLICKEYBYTES 1312
/** ML-DSA-44 encoded secret (private) key length in bytes. */
#define FIO_MLDSA44_SECRETKEYBYTES 2560
/** ML-DSA-44 encoded signature length in bytes. */
#define FIO_MLDSA44_SIGBYTES 2420
/** ML-DSA key generation seed length in bytes. */
#define FIO_MLDSA44_SEEDBYTES 32
/** Maximum ML-DSA context string length in bytes. */
#define FIO_MLDSA_CONTEXT_MAX 255

/** A borrowed, read-only message and context string for ML-DSA. */
typedef struct {
  /** The message (NULL allowed only when its length is zero). */
  fio_ubuf_info_s msg;
  /** The context string, up to FIO_MLDSA_CONTEXT_MAX bytes. */
  fio_ubuf_info_s ctx;
} fio_mldsa_msg_s;

/* *****************************************************************************
ML-DSA-44 Key Generation
***************************************************************************** */

/**
 * Generates an ML-DSA-44 key pair (FIPS 204 Algorithm 1) from a fresh random
 * 32 byte seed (`fio_rand_bytes_secure`, falling back to `fio_rand_bytes`).
 *
 * Returns 0 on success. Returns -1 when an argument is NULL; on failure each
 * non-NULL output is zeroed.
 * `pk` and `sk` must not overlap.
 */
SFUNC int fio_mldsa44_keypair(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                              uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]);

/**
 * Derives an ML-DSA-44 key pair from a 32 byte seed (FIPS 204 Algorithm 6,
 * ML-DSA.KeyGen_internal). The same seed always yields the same key pair.
 *
 * Returns 0 on success. Returns -1 when an argument is NULL; on failure each
 * non-NULL output is zeroed.
 * `pk`, `sk` and `seed` must not overlap. The seed is secret key material.
 */
SFUNC int fio_mldsa44_keypair_derand(
    uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
    uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
    const uint8_t seed[FIO_MLDSA44_SEEDBYTES]);

/**
 * Derives the public key of an ML-DSA-44 expanded secret key (`skEncode`
 * form, 2560 bytes) and checks the key's t0 / tr consistency.
 *
 * Uses the FIPS 204 Algorithm 6 steps on the decoded key: rejects s1 / s2
 * coefficients outside [-2, 2], recomputes t = NTT^-1(ExpandA(rho) o NTT(s1))
 * + s2, (t1, t0') = Power2Round(t) and pk = pkEncode(rho, t1), then requires
 * t0' == t0 and H(pk, 64) == tr.
 *
 * This is not full key validation: K and the originating seed cannot be
 * checked from the expanded key, so a key with a replaced K still passes.
 * When the seed is available, regenerate with `fio_mldsa44_keypair_derand`
 * and compare instead (RFC 9881 Section 8.2).
 *
 * Returns 0 on success. Returns -1 when an argument is NULL or when the key
 * fails a check; on failure a non-NULL `pk` is zeroed. `pk` and `sk` must
 * not overlap.
 */
SFUNC int fio_mldsa44_public_key(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                                 const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]);

/* *****************************************************************************
ML-DSA-44 Signing
***************************************************************************** */

/**
 * Signs the message and context string in `m` with pure ML-DSA-44 (FIPS 204
 * Algorithm 2, hedged: 32 fresh random bytes from `fio_rand_bytes_secure`,
 * falling back to `fio_rand_bytes`).
 *
 * Returns 0 on success. Returns -1 when `sig` or `sk` is NULL, when a view
 * holds a NULL buffer with a non-zero length, when the context exceeds
 * FIO_MLDSA_CONTEXT_MAX bytes, when `sk` holds an s1 / s2 coefficient outside
 * [-2, 2], or when 1024 attempts all fail (practically unreachable). On
 * failure a non-NULL `sig` is zeroed.
 *
 * `sig` must not overlap `sk`, the message or the context. Repeated calls
 * normally produce different (equally valid) signatures for the same input.
 */
SFUNC int fio_mldsa44_sign(uint8_t sig[FIO_MLDSA44_SIGBYTES],
                           const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                           fio_mldsa_msg_s m);

/* *****************************************************************************
ML-DSA-44 Verification
***************************************************************************** */

/**
 * Verifies a pure ML-DSA-44 signature (FIPS 204 Algorithm 3) over the message
 * and context string in `m`.
 *
 * Returns 0 when the signature is valid. Returns -1 ("not verified") when the
 * signature is invalid or malformed, when `sig.len` is not
 * FIO_MLDSA44_SIGBYTES, when `sig.buf` or `pk` is NULL, when a view holds a
 * NULL buffer with a non-zero length, or when the context exceeds
 * FIO_MLDSA_CONTEXT_MAX bytes.
 * -1 is therefore not proof that a signature is invalid.
 *
 * Inputs are only read and may overlap. `pk` must point to a complete public
 * key; its importer checks the wire length.
 */
SFUNC int fio_mldsa44_verify(fio_ubuf_info_s sig,
                             const uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                             fio_mldsa_msg_s m);

/* *****************************************************************************
ML-DSA-44 Parameters (FIPS 204, Table 1) - internal
***************************************************************************** */

#define FIO___MLDSA_N      256
#define FIO___MLDSA_Q      8380417
#define FIO___MLDSA_D      13
#define FIO___MLDSA44_K    4
#define FIO___MLDSA44_L    4
#define FIO___MLDSA44_ETA  2
#define FIO___MLDSA44_TAU  39
#define FIO___MLDSA44_BETA 78
/* gamma1 = 2^17, gamma2 = (q - 1) / 88 */
#define FIO___MLDSA44_GAMMA1_BITS 17
#define FIO___MLDSA44_GAMMA2      ((FIO___MLDSA_Q - 1) / 88)
#define FIO___MLDSA44_OMEGA       80
/* gate G2: complete signing attempts; max nonce 1023 * 4 + 3 < 2^16 */
#define FIO___MLDSA44_MAX_ATTEMPTS 1024
/* lambda / 4 = 32 bytes of commitment hash for lambda = 128 */
#define FIO___MLDSA44_CTILDEBYTES 32

/* FIPS 204 Section 7.2 / Table 2: public sizes follow from the parameters.
 * bitlen(q - 1) = 23, bitlen(2 * eta) = 3. */
FIO_ASSERT_STATIC(FIO_MLDSA44_PUBLICKEYBYTES ==
                      32 + 32 * FIO___MLDSA44_K * (23 - FIO___MLDSA_D),
                  "ML-DSA-44 public key length mismatch");
FIO_ASSERT_STATIC(FIO_MLDSA44_SECRETKEYBYTES ==
                      32 + 32 + 64 +
                          32 * ((FIO___MLDSA44_L + FIO___MLDSA44_K) * 3 +
                                FIO___MLDSA_D * FIO___MLDSA44_K),
                  "ML-DSA-44 secret key length mismatch");
FIO_ASSERT_STATIC(FIO_MLDSA44_SIGBYTES ==
                      FIO___MLDSA44_CTILDEBYTES +
                          FIO___MLDSA44_L * 32 *
                              (1 + FIO___MLDSA44_GAMMA1_BITS) +
                          FIO___MLDSA44_OMEGA + FIO___MLDSA44_K,
                  "ML-DSA-44 signature length mismatch");
FIO_ASSERT_STATIC(FIO___MLDSA44_BETA ==
                      FIO___MLDSA44_TAU * FIO___MLDSA44_ETA,
                  "ML-DSA-44 beta must equal tau * eta");

/* *****************************************************************************
ML-DSA-44 Implementation - private core (arithmetic, packing, sampling)

Coefficients are int32_t. Arithmetic right shifts of negative values are
assumed (checked below); no signed overflow and no left shift of a negative
value occurs. Montgomery radix R = 2^32.
***************************************************************************** */
#if defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)

FIO_ASSERT_STATIC((-1 >> 1) == -1 && ((int64_t)-1 >> 1) == -1,
                  "ML-DSA requires arithmetic right shift of signed values");

/** q^-1 mod 2^32 */
#define FIO___MLDSA_QINV 58728449UL
/** 2^64 / 256 mod q: scales the inverse NTT output into Montgomery form. */
#define FIO___MLDSA_INTT_F 41978
/** (q - 1) / (2 * gamma2): number of HighBits values (w1 in [0, 43]) */
#define FIO___MLDSA44_W1_M 44
/* packed bytes per polynomial */
#define FIO___MLDSA_T1_BYTES  320 /* 10 bits */
#define FIO___MLDSA_T0_BYTES  416 /* 13 bits */
#define FIO___MLDSA_ETA_BYTES 96  /* 3 bits */
#define FIO___MLDSA_Z_BYTES   576 /* 18 bits */
#define FIO___MLDSA_W1_BYTES  192 /* 6 bits */

typedef struct {
  int32_t c[FIO___MLDSA_N];
} fio___mldsa_poly_s;

/** Decoded public key (pkDecode, Algorithm 23). */
typedef struct {
  uint8_t rho[32];
  fio___mldsa_poly_s t1[FIO___MLDSA44_K];
} fio___mldsa_pk_s;

/** Decoded secret key (skDecode, Algorithm 25). */
typedef struct {
  uint8_t rho[32];
  uint8_t key[32];
  uint8_t tr[64];
  fio___mldsa_poly_s s1[FIO___MLDSA44_L];
  fio___mldsa_poly_s s2[FIO___MLDSA44_K];
  fio___mldsa_poly_s t0[FIO___MLDSA44_K];
} fio___mldsa_sk_s;

/** Decoded signature (sigDecode, Algorithm 27); h coefficients are 0 / 1. */
typedef struct {
  uint8_t c[FIO___MLDSA44_CTILDEBYTES];
  fio___mldsa_poly_s z[FIO___MLDSA44_L];
  fio___mldsa_poly_s h[FIO___MLDSA44_K];
} fio___mldsa_sig_s;

/* *****************************************************************************
Modular arithmetic
***************************************************************************** */

/** Two's complement bit pattern to int32_t, avoiding implementation-defined
 * conversion. */
FIO_IFUNC int32_t fio___mldsa_u2i32(uint32_t x) {
  return (int32_t)((int64_t)(x & 0x7FFFFFFFUL) - (int64_t)(x & 0x80000000UL));
}

/** For |a| < 2^31 * q returns r = a * 2^-32 mod q with |r| < q. */
FIO_IFUNC int32_t fio___mldsa_mont_reduce(int64_t a) {
  int32_t t = fio___mldsa_u2i32((uint32_t)((uint64_t)a * FIO___MLDSA_QINV));
  return (int32_t)((a - (int64_t)t * FIO___MLDSA_Q) >> 32);
}

/** For a <= 2^31 - 2^22 - 1 returns r = a mod q, -6283008 <= r <= 6283008. */
FIO_IFUNC int32_t fio___mldsa_reduce32(int32_t a) {
  int32_t t = (a + (1 << 22)) >> 23;
  return a - t * FIO___MLDSA_Q;
}

/** Adds q when a is negative (branch-free). */
FIO_IFUNC int32_t fio___mldsa_caddq(int32_t a) {
  return a + ((a >> 31) & FIO___MLDSA_Q);
}

/** Standard representative in [0, q) of a reduce32 operand. */
FIO_IFUNC int32_t fio___mldsa_freeze(int32_t a) {
  return fio___mldsa_caddq(fio___mldsa_reduce32(a));
}

/* *****************************************************************************
NTT (Algorithms 41 / 42); zetas[k] = zeta^BitRev8(k) * 2^32 mod q, centered
***************************************************************************** */

static const int32_t fio___mldsa_zetas[FIO___MLDSA_N] = {
    0,        25847,    -2608894, -518909,  237124,   -777960,  -876248,
    466468,   1826347,  2353451,  -359251,  -2091905, 3119733,  -2884855,
    3111497,  2680103,  2725464,  1024112,  -1079900, 3585928,  -549488,
    -1119584, 2619752,  -2108549, -2118186, -3859737, -1399561, -3277672,
    1757237,  -19422,   4010497,  280005,   2706023,  95776,    3077325,
    3530437,  -1661693, -3592148, -2537516, 3915439,  -3861115, -3043716,
    3574422,  -2867647, 3539968,  -300467,  2348700,  -539299,  -1699267,
    -1643818, 3505694,  -3821735, 3507263,  -2140649, -1600420, 3699596,
    811944,   531354,   954230,   3881043,  3900724,  -2556880, 2071892,
    -2797779, -3930395, -1528703, -3677745, -3041255, -1452451, 3475950,
    2176455,  -1585221, -1257611, 1939314,  -4083598, -1000202, -3190144,
    -3157330, -3632928, 126922,   3412210,  -983419,  2147896,  2715295,
    -2967645, -3693493, -411027,  -2477047, -671102,  -1228525, -22981,
    -1308169, -381987,  1349076,  1852771,  -1430430, -3343383, 264944,
    508951,   3097992,  44288,    -1100098, 904516,   3958618,  -3724342,
    -8578,    1653064,  -3249728, 2389356,  -210977,  759969,   -1316856,
    189548,   -3553272, 3159746,  -1851402, -2409325, -177440,  1315589,
    1341330,  1285669,  -1584928, -812732,  -1439742, -3019102, -3881060,
    -3628969, 3839961,  2091667,  3407706,  2316500,  3817976,  -3342478,
    2244091,  -2446433, -3562462, 266997,   2434439,  -1235728, 3513181,
    -3520352, -3759364, -1197226, -3193378, 900702,   1859098,  909542,
    819034,   495491,   -1613174, -43260,   -522500,  -655327,  -3122442,
    2031748,  3207046,  -3556995, -525098,  -768622,  -3595838, 342297,
    286988,   -2437823, 4108315,  3437287,  -3342277, 1735879,  203044,
    2842341,  2691481,  -2590150, 1265009,  4055324,  1247620,  2486353,
    1595974,  -3767016, 1250494,  2635921,  -3548272, -2994039, 1869119,
    1903435,  -1050970, -1333058, 1237275,  -3318210, -1430225, -451100,
    1312455,  3306115,  -1962642, -1279661, 1917081,  -2546312, -1374803,
    1500165,  777191,   2235880,  3406031,  -542412,  -2831860, -1671176,
    -1846953, -2584293, -3724270, 594136,   -3776993, -2013608, 2432395,
    2454455,  -164721,  1957272,  3369112,  185531,   -1207385, -3183426,
    162844,   1616392,  3014001,  810149,   1652634,  -3694233, -1799107,
    -3038916, 3523897,  3866901,  269760,   2213111,  -975884,  1717735,
    472078,   -426683,  1723600,  -1803090, 1910376,  -1667432, -1104333,
    -260646,  -3833893, -2939036, -2235985, -420899,  -2286327, 183443,
    -976891,  1612842,  -3545687, -554416,  3919660,  -48306,   -1362209,
    3937738,  1400424,  -846154,  1976782};

/** Forward NTT in place. Input |a| < q; output |a| < 9q (not reduced). */
FIO_SFUNC void fio___mldsa_ntt(fio___mldsa_poly_s *p) {
  int32_t *a = p->c;
  size_t k = 0;
  for (size_t len = 128; len > 0; len >>= 1) {
    for (size_t start = 0; start < FIO___MLDSA_N; start += 2 * len) {
      const int64_t zeta = fio___mldsa_zetas[++k];
      for (size_t j = start; j < start + len; ++j) {
        int32_t t = fio___mldsa_mont_reduce(zeta * a[j + len]);
        a[j + len] = a[j] - t;
        a[j] = a[j] + t;
      }
    }
  }
}

/** Inverse NTT in place, output times 2^32. Input |a| < q; output |a| < q. */
FIO_SFUNC void fio___mldsa_invntt_tomont(fio___mldsa_poly_s *p) {
  int32_t *a = p->c;
  size_t k = FIO___MLDSA_N;
  for (size_t len = 1; len < FIO___MLDSA_N; len <<= 1) {
    for (size_t start = 0; start < FIO___MLDSA_N; start += 2 * len) {
      const int64_t zeta = -(int64_t)fio___mldsa_zetas[--k];
      for (size_t j = start; j < start + len; ++j) {
        int32_t t = a[j];
        a[j] = t + a[j + len];
        a[j + len] = fio___mldsa_mont_reduce(zeta * (t - a[j + len]));
      }
    }
  }
  for (size_t j = 0; j < FIO___MLDSA_N; ++j)
    a[j] = fio___mldsa_mont_reduce((int64_t)FIO___MLDSA_INTT_F * a[j]);
}

/** r = a * b * 2^-32 per coefficient (NTT domain); |a * b| < 2^31 * q. */
FIO_IFUNC void fio___mldsa_poly_pointwise(fio___mldsa_poly_s *r,
                                          const fio___mldsa_poly_s *a,
                                          const fio___mldsa_poly_s *b) {
  for (size_t i = 0; i < FIO___MLDSA_N; ++i)
    r->c[i] = fio___mldsa_mont_reduce((int64_t)a->c[i] * b->c[i]);
}

/* *****************************************************************************
Rounding (Algorithms 35 - 40)
***************************************************************************** */

/** Power2Round for a in [0, q): returns r1, sets r0 in (-2^12, 2^12]. */
FIO_IFUNC int32_t fio___mldsa_power2round(int32_t *r0, int32_t a) {
  int32_t r1 = (a + (1 << (FIO___MLDSA_D - 1)) - 1) >> FIO___MLDSA_D;
  *r0 = a - r1 * (1 << FIO___MLDSA_D);
  return r1;
}

/** Decompose for a in [0, q), gamma2 = (q - 1) / 88, branch-free. Returns
 * r1 in [0, 43] and sets r0 so that a = r1 * 2 * gamma2 + r0 (mod q). */
FIO_IFUNC int32_t fio___mldsa_decompose(int32_t *r0, int32_t a) {
  int32_t r1 = (a + 127) >> 7;
  r1 = (r1 * 11275 + (1 << 23)) >> 24;
  r1 ^= ((43 - r1) >> 31) & r1;
  *r0 = a - r1 * 2 * FIO___MLDSA44_GAMMA2;
  *r0 -= (((FIO___MLDSA_Q - 1) / 2 - *r0) >> 31) & FIO___MLDSA_Q;
  return r1;
}

/** MakeHint (Algorithm 39): 1 if HighBits(r) != HighBits(r + z), else 0.
 * r and r + z must be reduce32 operands (no overflow). Branch-free. */
FIO_IFUNC int32_t fio___mldsa_make_hint(int32_t z, int32_t r) {
  int32_t ignr;
  int32_t r1 = fio___mldsa_decompose(&ignr, fio___mldsa_freeze(r));
  int32_t v1 = fio___mldsa_decompose(&ignr, fio___mldsa_freeze(r + z));
  uint32_t d = (uint32_t)(r1 ^ v1);
  return (int32_t)((d | (0U - d)) >> 31);
}

/** UseHint (Algorithm 40) for r in [0, q); public data only. */
FIO_IFUNC int32_t fio___mldsa_use_hint(int32_t h, int32_t r) {
  int32_t r0;
  int32_t r1 = fio___mldsa_decompose(&r0, r);
  if (!h)
    return r1;
  if (r0 > 0)
    return (r1 == FIO___MLDSA44_W1_M - 1) ? 0 : r1 + 1;
  return (r1 == 0) ? FIO___MLDSA44_W1_M - 1 : r1 - 1;
}

/* *****************************************************************************
Bit packing (Algorithms 16 - 19), little-endian bit order
***************************************************************************** */

/** Packs 256 `bits`-wide values: `b - p[i]` when `sub`, else `p[i]`. */
FIO_SFUNC void fio___mldsa_pack(uint8_t *out,
                                const fio___mldsa_poly_s *p,
                                unsigned bits,
                                int32_t b,
                                int sub) {
  const uint32_t mask = (uint32_t)((1UL << bits) - 1);
  uint64_t acc = 0;
  unsigned n = 0;
  for (size_t i = 0; i < FIO___MLDSA_N; ++i) {
    uint32_t v = (uint32_t)(sub ? b - p->c[i] : p->c[i]) & mask;
    acc |= (uint64_t)v << n;
    n += bits;
    while (n >= 8) {
      *out++ = (uint8_t)acc;
      acc >>= 8;
      n -= 8;
    }
  }
}

/** Unpacks 256 `bits`-wide values: `b - v` when `sub`, else `v`. */
FIO_SFUNC void fio___mldsa_unpack(fio___mldsa_poly_s *p,
                                  const uint8_t *in,
                                  unsigned bits,
                                  int32_t b,
                                  int sub) {
  const uint32_t mask = (uint32_t)((1UL << bits) - 1);
  uint64_t acc = 0;
  unsigned n = 0;
  for (size_t i = 0; i < FIO___MLDSA_N; ++i) {
    while (n < bits) {
      acc |= (uint64_t)(*in++) << n;
      n += 8;
    }
    int32_t v = (int32_t)(acc & mask);
    acc >>= bits;
    n -= bits;
    p->c[i] = sub ? b - v : v;
  }
}

/* *****************************************************************************
Key / signature encoding (Algorithms 20 - 28)
***************************************************************************** */

/** pkEncode (Algorithm 22); t1 coefficients in [0, 1023]. */
FIO_SFUNC void fio___mldsa_pk_encode(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                                     const fio___mldsa_pk_s *k) {
  FIO_MEMCPY(pk, k->rho, 32);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i)
    fio___mldsa_pack(pk + 32 + i * FIO___MLDSA_T1_BYTES, k->t1 + i, 10, 0, 0);
}

/** pkDecode (Algorithm 23); every input decodes in range. */
FIO_SFUNC void fio___mldsa_pk_decode(
    fio___mldsa_pk_s *k,
    const uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES]) {
  FIO_MEMCPY(k->rho, pk, 32);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i)
    fio___mldsa_unpack(k->t1 + i, pk + 32 + i * FIO___MLDSA_T1_BYTES, 10, 0, 0);
}

/** skEncode (Algorithm 24); s1 / s2 in [-2, 2], t0 in (-2^12, 2^12]. */
FIO_SFUNC void fio___mldsa_sk_encode(uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                                     const fio___mldsa_sk_s *k) {
  uint8_t *o = sk;
  FIO_MEMCPY(o, k->rho, 32);
  FIO_MEMCPY(o + 32, k->key, 32);
  FIO_MEMCPY(o + 64, k->tr, 64);
  o += 128;
  for (size_t i = 0; i < FIO___MLDSA44_L; ++i, o += FIO___MLDSA_ETA_BYTES)
    fio___mldsa_pack(o, k->s1 + i, 3, FIO___MLDSA44_ETA, 1);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i, o += FIO___MLDSA_ETA_BYTES)
    fio___mldsa_pack(o, k->s2 + i, 3, FIO___MLDSA44_ETA, 1);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i, o += FIO___MLDSA_T0_BYTES)
    fio___mldsa_pack(o, k->t0 + i, 13, 1 << (FIO___MLDSA_D - 1), 1);
}

/** Returns 1 when a decoded coefficient (range [-5, 2]) is below -eta. */
FIO_IFUNC uint32_t fio___mldsa_eta_bad(const fio___mldsa_poly_s *p) {
  uint32_t bad = 0;
  for (size_t i = 0; i < FIO___MLDSA_N; ++i) /* no early exit */
    bad |= (uint32_t)(p->c[i] + FIO___MLDSA44_ETA);
  return bad >> 31;
}

/** skDecode (Algorithm 25) with malformed s1 / s2 rejection (gate G1).
 * Returns 0, or -1 when a coefficient lies outside [-eta, eta]. The caller
 * wipes `k` in both cases. */
FIO_SFUNC int fio___mldsa_sk_decode(
    fio___mldsa_sk_s *k,
    const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]) {
  const uint8_t *in = sk;
  uint32_t bad = 0;
  FIO_MEMCPY(k->rho, in, 32);
  FIO_MEMCPY(k->key, in + 32, 32);
  FIO_MEMCPY(k->tr, in + 64, 64);
  in += 128;
  for (size_t i = 0; i < FIO___MLDSA44_L; ++i, in += FIO___MLDSA_ETA_BYTES) {
    fio___mldsa_unpack(k->s1 + i, in, 3, FIO___MLDSA44_ETA, 1);
    bad |= fio___mldsa_eta_bad(k->s1 + i);
  }
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i, in += FIO___MLDSA_ETA_BYTES) {
    fio___mldsa_unpack(k->s2 + i, in, 3, FIO___MLDSA44_ETA, 1);
    bad |= fio___mldsa_eta_bad(k->s2 + i);
  }
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i, in += FIO___MLDSA_T0_BYTES)
    fio___mldsa_unpack(k->t0 + i, in, 13, 1 << (FIO___MLDSA_D - 1), 1);
  return 0 - (int)bad;
}

/** HintBitPack (Algorithm 20) into omega + k bytes. Writes at most omega
 * indices (signing rejects hints with more than omega ones). */
FIO_SFUNC void fio___mldsa_hint_pack(
    uint8_t y[FIO___MLDSA44_OMEGA + FIO___MLDSA44_K],
    const fio___mldsa_poly_s h[FIO___MLDSA44_K]) {
  size_t idx = 0;
  FIO_MEMSET(y, 0, FIO___MLDSA44_OMEGA + FIO___MLDSA44_K);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    for (size_t j = 0; j < FIO___MLDSA_N; ++j) {
      if (h[i].c[j] && idx < FIO___MLDSA44_OMEGA)
        y[idx++] = (uint8_t)j;
    }
    y[FIO___MLDSA44_OMEGA + i] = (uint8_t)idx;
  }
}

/** HintBitUnpack (Algorithm 21). Returns 0, or -1 for malformed input. */
FIO_SFUNC int fio___mldsa_hint_unpack(
    fio___mldsa_poly_s h[FIO___MLDSA44_K],
    const uint8_t y[FIO___MLDSA44_OMEGA + FIO___MLDSA44_K]) {
  size_t idx = 0;
  FIO_MEMSET(h, 0, sizeof(*h) * FIO___MLDSA44_K);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    const size_t end = y[FIO___MLDSA44_OMEGA + i];
    if (end < idx || end > FIO___MLDSA44_OMEGA)
      return -1;
    const size_t first = idx;
    for (; idx < end; ++idx) {
      if (idx > first && y[idx - 1] >= y[idx])
        return -1;
      h[i].c[y[idx]] = 1;
    }
  }
  for (; idx < FIO___MLDSA44_OMEGA; ++idx)
    if (y[idx])
      return -1;
  return 0;
}

/** sigEncode (Algorithm 26); z in [-gamma1 + 1, gamma1], h with <= omega
 * ones. */
FIO_SFUNC void fio___mldsa_sig_encode(uint8_t sig[FIO_MLDSA44_SIGBYTES],
                                      const fio___mldsa_sig_s *s) {
  uint8_t *o = sig + FIO___MLDSA44_CTILDEBYTES;
  FIO_MEMCPY(sig, s->c, FIO___MLDSA44_CTILDEBYTES);
  for (size_t i = 0; i < FIO___MLDSA44_L; ++i, o += FIO___MLDSA_Z_BYTES)
    fio___mldsa_pack(o,
                     s->z + i,
                     FIO___MLDSA44_GAMMA1_BITS + 1,
                     (int32_t)1 << FIO___MLDSA44_GAMMA1_BITS,
                     1);
  fio___mldsa_hint_pack(o, s->h);
}

/** sigDecode (Algorithm 27). Returns 0, or -1 for a malformed hint. */
FIO_SFUNC int fio___mldsa_sig_decode(fio___mldsa_sig_s *s,
                                     const uint8_t sig[FIO_MLDSA44_SIGBYTES]) {
  const uint8_t *in = sig + FIO___MLDSA44_CTILDEBYTES;
  FIO_MEMCPY(s->c, sig, FIO___MLDSA44_CTILDEBYTES);
  for (size_t i = 0; i < FIO___MLDSA44_L; ++i, in += FIO___MLDSA_Z_BYTES)
    fio___mldsa_unpack(s->z + i,
                       in,
                       FIO___MLDSA44_GAMMA1_BITS + 1,
                       (int32_t)1 << FIO___MLDSA44_GAMMA1_BITS,
                       1);
  return fio___mldsa_hint_unpack(s->h, in);
}

/** w1Encode (Algorithm 28); w1 coefficients in [0, 43]. */
FIO_SFUNC void fio___mldsa_w1_encode(
    uint8_t out[FIO___MLDSA44_K * FIO___MLDSA_W1_BYTES],
    const fio___mldsa_poly_s w1[FIO___MLDSA44_K]) {
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i)
    fio___mldsa_pack(out + i * FIO___MLDSA_W1_BYTES, w1 + i, 6, 0, 0);
}

/* *****************************************************************************
Sampling (Algorithms 29 - 34). Streaming samplers are uncapped (gate G2).
Samplers with secret or attempt-dependent input wipe XOF state and buffers.
***************************************************************************** */

/** RejNTTPoly (Algorithm 30) on the 34 byte seed rho || s || r (public). */
FIO_SFUNC void fio___mldsa_rej_ntt_poly(fio___mldsa_poly_s *a,
                                        const uint8_t seed[34]) {
  uint8_t buf[168]; /* SHAKE128 rate, a multiple of 3 */
  fio_sha3_s h = fio_shake128_init();
  size_t j = 0;
  fio_shake_consume(&h, seed, 34);
  while (j < FIO___MLDSA_N) {
    fio_shake_squeeze(&h, buf, sizeof(buf));
    for (size_t i = 0; i < sizeof(buf) && j < FIO___MLDSA_N; i += 3) {
      uint32_t t = (uint32_t)buf[i] | ((uint32_t)buf[i + 1] << 8) |
                   ((uint32_t)(buf[i + 2] & 0x7F) << 16);
      if (t < FIO___MLDSA_Q)
        a->c[j++] = (int32_t)t;
    }
  }
}

/** ExpandA (Algorithm 32): A[r][s] = RejNTTPoly(rho || s || r). */
FIO_SFUNC void fio___mldsa_expand_a(
    fio___mldsa_poly_s a[FIO___MLDSA44_K][FIO___MLDSA44_L],
    const uint8_t rho[32]) {
  uint8_t seed[34];
  FIO_MEMCPY(seed, rho, 32);
  for (size_t r = 0; r < FIO___MLDSA44_K; ++r) {
    for (size_t s = 0; s < FIO___MLDSA44_L; ++s) {
      seed[32] = (uint8_t)s;
      seed[33] = (uint8_t)r;
      fio___mldsa_rej_ntt_poly(&a[r][s], seed);
    }
  }
}

/** RejBoundedPoly (Algorithm 31) for eta = 2 on a 66 byte secret seed. */
FIO_SFUNC void fio___mldsa_rej_bounded_poly(fio___mldsa_poly_s *a,
                                            const uint8_t seed[66]) {
  uint8_t buf[136]; /* SHAKE256 rate */
  fio_sha3_s h = fio_shake256_init();
  size_t j = 0;
  fio_shake_consume(&h, seed, 66);
  while (j < FIO___MLDSA_N) {
    fio_shake_squeeze(&h, buf, sizeof(buf));
    for (size_t i = 0; i < sizeof(buf) && j < FIO___MLDSA_N; ++i) {
      /* CoeffFromHalfByte (Algorithm 15): b < 15 -> 2 - (b mod 5) */
      uint32_t z0 = buf[i] & 15U;
      uint32_t z1 = (uint32_t)buf[i] >> 4;
      if (z0 < 15)
        a->c[j++] = 2 - (int32_t)(z0 - 5 * ((z0 * 205) >> 10));
      if (z1 < 15 && j < FIO___MLDSA_N)
        a->c[j++] = 2 - (int32_t)(z1 - 5 * ((z1 * 205) >> 10));
    }
  }
  fio_secure_zero(buf, sizeof(buf));
  fio_secure_zero(&h, sizeof(h));
}

/** ExpandS (Algorithm 33) from the 64 byte secret seed rho'. */
FIO_SFUNC void fio___mldsa_expand_s(fio___mldsa_poly_s s1[FIO___MLDSA44_L],
                                    fio___mldsa_poly_s s2[FIO___MLDSA44_K],
                                    const uint8_t rho_prime[64]) {
  uint8_t seed[66];
  FIO_MEMCPY(seed, rho_prime, 64);
  seed[65] = 0;
  for (size_t r = 0; r < FIO___MLDSA44_L; ++r) {
    seed[64] = (uint8_t)r;
    fio___mldsa_rej_bounded_poly(s1 + r, seed);
  }
  for (size_t r = 0; r < FIO___MLDSA44_K; ++r) {
    seed[64] = (uint8_t)(r + FIO___MLDSA44_L);
    fio___mldsa_rej_bounded_poly(s2 + r, seed);
  }
  fio_secure_zero(seed, sizeof(seed));
}

/** ExpandMask (Algorithm 34): y[r] from rho'' || IntegerToBytes(mu + r, 2).
 * Callers keep mu + l - 1 < 2^16 (gate G2: mu <= 4092). */
FIO_SFUNC void fio___mldsa_expand_mask(fio___mldsa_poly_s y[FIO___MLDSA44_L],
                                       const uint8_t rho_pp[64],
                                       uint32_t mu) {
  uint8_t seed[66];
  uint8_t buf[FIO___MLDSA_Z_BYTES];
  FIO_MEMCPY(seed, rho_pp, 64);
  for (size_t r = 0; r < FIO___MLDSA44_L; ++r) {
    const uint32_t n = mu + (uint32_t)r;
    fio_sha3_s h = fio_shake256_init();
    seed[64] = (uint8_t)n;
    seed[65] = (uint8_t)(n >> 8);
    fio_shake_consume(&h, seed, sizeof(seed));
    fio_shake_squeeze(&h, buf, sizeof(buf));
    fio_secure_zero(&h, sizeof(h));
    fio___mldsa_unpack(y + r,
                       buf,
                       FIO___MLDSA44_GAMMA1_BITS + 1,
                       (int32_t)1 << FIO___MLDSA44_GAMMA1_BITS,
                       1);
    fio_secure_zero(buf, sizeof(buf));
  }
  fio_secure_zero(seed, sizeof(seed));
}

/** Returns -1 when a == b, else 0 (branch-free; a, b < 2^31). */
FIO_IFUNC int32_t fio___mldsa_eq_mask(size_t a, size_t b) {
  return -(int32_t)(((uint32_t)(a ^ b) - 1U) >> 31);
}

/** SampleInBall (Algorithm 29): tau = 39 coefficients of +-1. Rejecting
 * j > i is part of the standard. The swap c[i] = c[j], c[j] = sign scans
 * c[0..i] with masks, so no memory address depends on j. */
FIO_SFUNC void fio___mldsa_sample_in_ball(
    fio___mldsa_poly_s *c,
    const uint8_t ctilde[FIO___MLDSA44_CTILDEBYTES]) {
  uint8_t buf[136]; /* SHAKE256 rate */
  fio_sha3_s h = fio_shake256_init();
  uint64_t signs;
  size_t pos = 8;
  fio_shake_consume(&h, ctilde, FIO___MLDSA44_CTILDEBYTES);
  fio_shake_squeeze(&h, buf, sizeof(buf));
  signs = fio_buf2u64_le(buf);
  FIO_MEMSET(c, 0, sizeof(*c));
  for (size_t i = FIO___MLDSA_N - FIO___MLDSA44_TAU; i < FIO___MLDSA_N; ++i) {
    const int32_t sign = 1 - 2 * (int32_t)(signs & 1);
    int32_t cj = 0;
    size_t j;
    do {
      if (pos == sizeof(buf)) {
        fio_shake_squeeze(&h, buf, sizeof(buf));
        pos = 0;
      }
      j = buf[pos++];
    } while (j > i);
    for (size_t k = 0; k <= i; ++k) /* cj = c[j]; c[i] is still 0 */
      cj |= c->c[k] & fio___mldsa_eq_mask(k, j);
    c->c[i] = cj;
    for (size_t k = 0; k <= i; ++k) { /* c[j] = sign */
      const int32_t m = fio___mldsa_eq_mask(k, j);
      c->c[k] = (c->c[k] & ~m) | (sign & m);
    }
    signs >>= 1;
  }
  fio_secure_zero(buf, sizeof(buf));
  fio_secure_zero(&h, sizeof(h));
  fio_secure_zero(&signs, sizeof(signs));
}

/* *****************************************************************************
Scratch pool: four static slots per translation unit, one checkout per
operation, wiped before every release (gate G3).
***************************************************************************** */

/** Key generation working set. */
typedef struct {
  fio___mldsa_poly_s a[FIO___MLDSA44_K][FIO___MLDSA44_L]; /* A, then A o s1 */
  fio___mldsa_poly_s s1_hat[FIO___MLDSA44_L];
  fio___mldsa_pk_s pk; /* rho, t1 */
  fio___mldsa_sk_s sk; /* rho, K, tr, s1, s2, t (then t0) */
  fio___mldsa_poly_s t0[FIO___MLDSA44_K]; /* public_key: recomputed t0 */
  uint8_t in[FIO_MLDSA44_SEEDBYTES + 2];  /* xi || k || l */
  uint8_t h[128];                        /* rho || rho' || K */
} fio___mldsa_keygen_s;

/** Verification working set (public data only). */
typedef struct {
  fio___mldsa_poly_s a[FIO___MLDSA44_K][FIO___MLDSA44_L]; /* A, then A o z */
  fio___mldsa_pk_s pk;   /* rho, t1, then NTT(c) o NTT(t1 * 2^d) */
  fio___mldsa_sig_s sig; /* c~, z (then NTT(z)), h */
  fio___mldsa_poly_s c;  /* c, then NTT(c) */
  fio___mldsa_poly_s w[FIO___MLDSA44_K]; /* w'Approx, then w1' */
  uint8_t tr[64];
  uint8_t mu[64];
  uint8_t w1[FIO___MLDSA44_K * FIO___MLDSA_W1_BYTES];
  uint8_t c2[FIO___MLDSA44_CTILDEBYTES]; /* c~' */
} fio___mldsa_verify_s;

/** One signing attempt's data, wiped as a unit after every attempt. */
typedef struct {
  fio___mldsa_poly_s y[FIO___MLDSA44_L];
  fio___mldsa_poly_s w[FIO___MLDSA44_K]; /* w, then w - cs2 */
  fio___mldsa_poly_s t[FIO___MLDSA44_K]; /* w1, cs2, ct0 */
  fio___mldsa_poly_s c;                  /* NTT(c) */
  fio___mldsa_sig_s sig;                 /* c~, z (first NTT(y)), h */
  uint8_t w1[FIO___MLDSA44_K * FIO___MLDSA_W1_BYTES];
} fio___mldsa_attempt_s;

/** Signing working set. */
typedef struct {
  fio___mldsa_poly_s a[FIO___MLDSA44_K][FIO___MLDSA44_L]; /* A (public) */
  fio___mldsa_sk_s sk; /* rho, K, tr, then NTT(s1), NTT(s2), NTT(t0) */
  fio___mldsa_attempt_s at;
  uint8_t in[128]; /* K || rnd || mu */
  uint8_t rho_pp[64];
} fio___mldsa_sign_s;

/** Per-operation scratch views (one slot holds any of them). */
typedef union {
  fio___mldsa_keygen_s kg;
  fio___mldsa_verify_s vf;
  fio___mldsa_sign_s sg;
} fio___mldsa_scratch_u;

/* Signing is the largest view: it stores A for all attempts. */
FIO_ASSERT_STATIC(sizeof(fio___mldsa_scratch_u) ==
                      sizeof(fio___mldsa_sign_s),
                  "ML-DSA signing view sizes the scratch slot");
FIO_ASSERT_STATIC(sizeof(fio___mldsa_sign_s) <= 51296,
                  "ML-DSA scratch slot grew beyond its measured 51,296 B");

FIO_STATIC_SAFE_ALLOC_DEF(fio___mldsa_scratch, fio___mldsa_scratch_u, 1, 4)

/** Waits for one of the four scratch slots. */
FIO_SFUNC fio___mldsa_scratch_u *fio___mldsa_scratch_acquire(void) {
  fio___mldsa_scratch_u *slot;
  while (!(slot = fio___mldsa_scratch_try()))
    FIO_THREAD_RESCHEDULE();
  return slot;
}

/** Wipes a scratch slot and returns it to the pool. */
FIO_SFUNC void fio___mldsa_scratch_release(fio___mldsa_scratch_u *s) {
  fio_secure_zero(s, sizeof(*s));
  (void)fio___mldsa_scratch_free(s);
}

/* *****************************************************************************
Key generation (Algorithms 1 and 6)
***************************************************************************** */

/** Zeroes the non-NULL key outputs of a failed call; returns -1. */
FIO_SFUNC int fio___mldsa_keypair_fail(uint8_t *pk, uint8_t *sk) {
  if (pk)
    FIO_MEMSET(pk, 0, FIO_MLDSA44_PUBLICKEYBYTES);
  if (sk)
    FIO_MEMSET(sk, 0, FIO_MLDSA44_SECRETKEYBYTES);
  return -1;
}

/** Algorithm 6 lines 5 - 6 on `k->pk.rho`, `k->sk.s1` and `k->sk.s2`:
 * t = NTT^-1(A o NTT(s1)) + s2, (t1, t0) = Power2Round(t). Writes t1 to
 * `k->pk.t1` and t0 to `t0` (`k->sk.t0` for keygen, `k->t0` for the
 * public_key check). Wipes the product and NTT(s1) arrays at their last use. */
FIO_SFUNC void fio___mldsa_keygen_t(fio___mldsa_keygen_s *k,
                                    fio___mldsa_poly_s t0[FIO___MLDSA44_K]) {
  /* t = NTT^-1(A o NTT(s1)) + s2, accumulated in t0 */
  fio___mldsa_expand_a(k->a, k->pk.rho);
  for (size_t j = 0; j < FIO___MLDSA44_L; ++j) {
    k->s1_hat[j] = k->sk.s1[j];
    fio___mldsa_ntt(k->s1_hat + j);
  }
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    int32_t *t = t0[i].c;
    for (size_t j = 0; j < FIO___MLDSA44_L; ++j)
      fio___mldsa_poly_pointwise(&k->a[i][j], &k->a[i][j], k->s1_hat + j);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) /* |sum| < 4q */
      t[n] = fio___mldsa_reduce32(k->a[i][0].c[n] + k->a[i][1].c[n] +
                                  k->a[i][2].c[n] + k->a[i][3].c[n]);
    fio_secure_zero(k->a[i], sizeof(k->a[i])); /* row of A o NTT(s1) */
  }
  fio_secure_zero(k->s1_hat, sizeof(k->s1_hat)); /* last use: final row */
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    int32_t *t = t0[i].c;
    fio___mldsa_invntt_tomont(t0 + i);
    /* (t1, t0) = Power2Round(t); t0 overwrites t in place */
    for (size_t n = 0; n < FIO___MLDSA_N; ++n)
      k->pk.t1[i].c[n] = fio___mldsa_power2round(
          t + n,
          fio___mldsa_freeze(t[n] + k->sk.s2[i].c[n]));
  }
}

/** ML-DSA.KeyGen_internal (Algorithm 6) on a checked-out slot whose
 * `kg.in[0..31]` already holds xi. Wipes the slot's seed buffers and
 * transformed / product arrays at their last use, then the whole slot, and
 * releases it (gate G3; small scalar / register copies are not covered). */
FIO_SFUNC void fio___mldsa_keygen_slot(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                                       uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                                       fio___mldsa_scratch_u *slot) {
  fio___mldsa_keygen_s *k = &slot->kg;

  /* (rho, rho', K) = H(xi || k || l, 128); xi is wiped right after */
  k->in[FIO_MLDSA44_SEEDBYTES] = FIO___MLDSA44_K;
  k->in[FIO_MLDSA44_SEEDBYTES + 1] = FIO___MLDSA44_L;
  fio_shake256(k->h, sizeof(k->h), k->in, sizeof(k->in));
  fio_secure_zero(k->in, sizeof(k->in));
  FIO_MEMCPY(k->pk.rho, k->h, 32);
  FIO_MEMCPY(k->sk.rho, k->h, 32);
  FIO_MEMCPY(k->sk.key, k->h + 96, 32);
  fio_secure_zero(k->h + 96, 32);
  fio___mldsa_expand_s(k->sk.s1, k->sk.s2, k->h + 32);
  fio_secure_zero(k->h, sizeof(k->h));

  fio___mldsa_keygen_t(k, k->sk.t0);

  /* pk = pkEncode(rho, t1); tr = H(pk, 64); sk = skEncode(...) */
  fio___mldsa_pk_encode(pk, &k->pk);
  fio_shake256(k->sk.tr, sizeof(k->sk.tr), pk, FIO_MLDSA44_PUBLICKEYBYTES);
  fio___mldsa_sk_encode(sk, &k->sk);
  /* sk encoding is the last use of K, s1, s2 and t0: wipe the whole slot */
  fio___mldsa_scratch_release(slot);
}

SFUNC int fio_mldsa44_keypair_derand(
    uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
    uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
    const uint8_t seed[FIO_MLDSA44_SEEDBYTES]) {
  fio___mldsa_scratch_u *slot;
  if (!pk || !sk || !seed)
    return fio___mldsa_keypair_fail(pk, sk);
  slot = fio___mldsa_scratch_acquire();
  FIO_MEMCPY(slot->kg.in, seed, FIO_MLDSA44_SEEDBYTES); /* borrowed seed */
  fio___mldsa_keygen_slot(pk, sk, slot);
  return 0;
}

SFUNC int fio_mldsa44_keypair(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                              uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]) {
  fio___mldsa_scratch_u *slot;
  if (!pk || !sk)
    return fio___mldsa_keypair_fail(pk, sk);
  slot = fio___mldsa_scratch_acquire();
  /* xi is drawn straight into the slot and wiped right after H(xi || k || l) */
  if (fio_rand_bytes_secure(slot->kg.in, FIO_MLDSA44_SEEDBYTES))
    fio_rand_bytes(slot->kg.in, FIO_MLDSA44_SEEDBYTES);
  fio___mldsa_keygen_slot(pk, sk, slot);
  return 0;
}

/* *****************************************************************************
Public key derivation with t0 / tr consistency check (Algorithm 6 steps on a
decoded secret key)
***************************************************************************** */

SFUNC int fio_mldsa44_public_key(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                                 const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]) {
  fio___mldsa_scratch_u *slot;
  fio___mldsa_keygen_s *k;
  uint32_t bad, diff = 0;
  volatile uint32_t verdict;
  if (!pk)
    return -1;
  if (!sk)
    goto fail;
  slot = fio___mldsa_scratch_acquire();
  k = &slot->kg;
  /* G1 result is folded into `bad`; the work below runs either way */
  bad = (uint32_t)fio___mldsa_sk_decode(&k->sk, sk) & 1U;
  FIO_MEMCPY(k->pk.rho, k->sk.rho, 32);
  fio___mldsa_keygen_t(k, k->t0); /* supplied t0 stays in k->sk.t0 */
  fio___mldsa_pk_encode(pk, &k->pk);
  fio_shake256(k->h, 64, pk, FIO_MLDSA44_PUBLICKEYBYTES);
  /* fixed-work aggregate comparisons (no early exit) */
  for (size_t i = 0; i < 64; ++i)
    diff |= (uint32_t)(k->h[i] ^ k->sk.tr[i]);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i)
    for (size_t n = 0; n < FIO___MLDSA_N; ++n)
      diff |= (uint32_t)(k->t0[i].c[n] ^ k->sk.t0[i].c[n]);
  bad |= (diff | (0U - diff)) >> 31;
  /* commit the verdict before the wipe. In the reviewed builds this kept the
   * comparisons (and their operands) from being scheduled after the release
   * into stack spills; observed codegen only, not a language guarantee */
  verdict = bad;
  FIO_COMPILER_GUARD;
  fio___mldsa_scratch_release(slot); /* s1, s2, t0, K, products */
  if (!verdict)                      /* the single validity branch */
    return 0;
fail:
  FIO_MEMSET(pk, 0, FIO_MLDSA44_PUBLICKEYBYTES);
  return -1;
}

/* *****************************************************************************
Message representative (Algorithms 2 / 3 with 7 / 8), shared by sign / verify
***************************************************************************** */

/** Returns non-zero when a message or context view is unusable: a NULL buffer
 * with a non-zero length, or a context longer than FIO_MLDSA_CONTEXT_MAX. */
FIO_IFUNC int fio___mldsa_msg_bad(fio_mldsa_msg_s m) {
  return m.ctx.len > FIO_MLDSA_CONTEXT_MAX || (m.ctx.len && !m.ctx.buf) ||
         (m.msg.len && !m.msg.buf);
}

/** mu = H(tr || IntegerToBytes(0, 1) || IntegerToBytes(|ctx|, 1) || ctx || M,
 * 64) for pure ML-DSA; the caller checked `fio___mldsa_msg_bad`. Control flow
 * depends only on the lengths. Signing will feed secret messages here, so the
 * SHAKE state is wiped. */
FIO_SFUNC void fio___mldsa_mu(uint8_t mu[64],
                              const uint8_t tr[64],
                              fio_mldsa_msg_s m) {
  const uint8_t prefix[2] = {0, (uint8_t)m.ctx.len};
  fio_sha3_s h = fio_shake256_init();
  fio_shake_consume(&h, tr, 64);
  fio_shake_consume(&h, prefix, sizeof(prefix));
  fio_shake_consume(&h, m.ctx.buf, m.ctx.len);
  fio_shake_consume(&h, m.msg.buf, m.msg.len);
  fio_shake_squeeze(&h, mu, 64);
  fio_secure_zero(&h, sizeof(h));
}

/* *****************************************************************************
Verification (Algorithms 3 and 8). All inputs are public: rejections may exit
early and the hint / norm checks may branch.
***************************************************************************** */

/** Returns 1 when every z coefficient satisfies |z| < gamma1 - beta. */
FIO_SFUNC int fio___mldsa_z_ok(const fio___mldsa_poly_s z[FIO___MLDSA44_L]) {
  const int32_t bound =
      ((int32_t)1 << FIO___MLDSA44_GAMMA1_BITS) - FIO___MLDSA44_BETA;
  for (size_t i = 0; i < FIO___MLDSA44_L; ++i)
    for (size_t n = 0; n < FIO___MLDSA_N; ++n)
      if (z[i].c[n] >= bound || z[i].c[n] <= -bound)
        return 0;
  return 1;
}

/** ML-DSA.Verify_internal (Algorithm 8) with mu computed from `m`. Returns 0
 * when the signature is valid, else -1. */
FIO_SFUNC int fio___mldsa_verify_slot(
    fio___mldsa_verify_s *v,
    const uint8_t sig[FIO_MLDSA44_SIGBYTES],
    const uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
    fio_mldsa_msg_s m) {
  fio_sha3_s h;
  uint8_t diff = 0;
  if (fio___mldsa_sig_decode(&v->sig, sig) || !fio___mldsa_z_ok(v->sig.z))
    return -1;
  fio___mldsa_pk_decode(&v->pk, pk);
  fio___mldsa_expand_a(v->a, v->pk.rho);
  fio_shake256(v->tr, sizeof(v->tr), pk, FIO_MLDSA44_PUBLICKEYBYTES);
  fio___mldsa_mu(v->mu, v->tr, m);
  fio___mldsa_sample_in_ball(&v->c, v->sig.c);
  fio___mldsa_ntt(&v->c);
  for (size_t j = 0; j < FIO___MLDSA44_L; ++j)
    fio___mldsa_ntt(v->sig.z + j);

  /* w'Approx = NTT^-1(A o NTT(z) - NTT(c) o NTT(t1 * 2^d)); w1' = UseHint */
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    int32_t *ct = v->pk.t1[i].c;
    int32_t *w = v->w[i].c;
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) /* t1 < 2^10: no overflow */
      ct[n] *= (int32_t)1 << FIO___MLDSA_D;
    fio___mldsa_ntt(v->pk.t1 + i);
    fio___mldsa_poly_pointwise(v->pk.t1 + i, v->pk.t1 + i, &v->c);
    for (size_t j = 0; j < FIO___MLDSA44_L; ++j)
      fio___mldsa_poly_pointwise(&v->a[i][j], &v->a[i][j], v->sig.z + j);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) /* |sum| < 5q */
      w[n] = fio___mldsa_reduce32(v->a[i][0].c[n] + v->a[i][1].c[n] +
                                  v->a[i][2].c[n] + v->a[i][3].c[n] - ct[n]);
    fio___mldsa_invntt_tomont(v->w + i);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n)
      w[n] = fio___mldsa_use_hint(v->sig.h[i].c[n], fio___mldsa_freeze(w[n]));
  }

  /* c~' = H(mu || w1Encode(w1'), lambda / 4) */
  fio___mldsa_w1_encode(v->w1, v->w);
  h = fio_shake256_init();
  fio_shake_consume(&h, v->mu, sizeof(v->mu));
  fio_shake_consume(&h, v->w1, sizeof(v->w1));
  fio_shake_squeeze(&h, v->c2, sizeof(v->c2));
  for (size_t i = 0; i < FIO___MLDSA44_CTILDEBYTES; ++i)
    diff |= (uint8_t)(v->c2[i] ^ v->sig.c[i]);
  return 0 - (diff != 0);
}

SFUNC int fio_mldsa44_verify(fio_ubuf_info_s sig,
                             const uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                             fio_mldsa_msg_s m) {
  fio___mldsa_scratch_u *slot;
  int r;
  if (!sig.buf || sig.len != FIO_MLDSA44_SIGBYTES || !pk ||
      fio___mldsa_msg_bad(m))
    return -1;
  slot = fio___mldsa_scratch_acquire();
  r = fio___mldsa_verify_slot(&slot->vf, sig.buf, pk, m);
  fio___mldsa_scratch_release(slot);
  return r;
}

/* *****************************************************************************
Signing (Algorithms 2 and 7). The rejection decision of each attempt is
required by the standard and reveals the attempt count. All four rejection
conditions are folded into one flag without early exits and tested by a
single branch; standardized sampling (SampleInBall, ExpandMask) keeps its own
control flow. The hint is serialized only after acceptance.
***************************************************************************** */

/** Returns 1 when |a| >= bound (branch-free; |a| < 2^30, bound > 0). */
FIO_IFUNC uint32_t fio___mldsa_abs_ge(int32_t a, int32_t bound) {
  const int32_t m = a >> 31;
  return (uint32_t)((bound - 1) - ((a ^ m) - m)) >> 31;
}

/** One attempt of the Algorithm 7 loop with ExpandMask nonce `kappa`. Leaves
 * c~, z and h in `s->at.sig` and returns 0 when the attempt is accepted, else
 * a non-zero rejection flag. */
FIO_SFUNC uint32_t fio___mldsa_sign_attempt(fio___mldsa_sign_s *s,
                                            uint32_t kappa) {
  fio___mldsa_attempt_s *at = &s->at;
  const uint8_t *mu = s->in + 64;
  uint32_t bad = 0, hints = 0;
  fio_sha3_s h;

  /* y = ExpandMask(rho'', kappa); w = NTT^-1(A o NTT(y)) */
  fio___mldsa_expand_mask(at->y, s->rho_pp, kappa);
  for (size_t j = 0; j < FIO___MLDSA44_L; ++j) {
    at->sig.z[j] = at->y[j];
    fio___mldsa_ntt(at->sig.z + j);
  }
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    int32_t *w = at->w[i].c;
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) { /* |sum| < 4q */
      int32_t acc = 0;
      for (size_t j = 0; j < FIO___MLDSA44_L; ++j)
        acc += fio___mldsa_mont_reduce((int64_t)s->a[i][j].c[n] *
                                       at->sig.z[j].c[n]);
      w[n] = fio___mldsa_reduce32(acc);
    }
    fio___mldsa_invntt_tomont(at->w + i);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) { /* w1 = HighBits(w) */
      int32_t r0;
      w[n] = fio___mldsa_freeze(w[n]);
      at->t[i].c[n] = fio___mldsa_decompose(&r0, w[n]);
    }
  }

  /* c~ = H(mu || w1Encode(w1), lambda / 4); c = SampleInBall(c~) */
  fio___mldsa_w1_encode(at->w1, at->t);
  h = fio_shake256_init();
  fio_shake_consume(&h, mu, 64);
  fio_shake_consume(&h, at->w1, sizeof(at->w1));
  fio_shake_squeeze(&h, at->sig.c, FIO___MLDSA44_CTILDEBYTES);
  fio_secure_zero(&h, sizeof(h));
  fio___mldsa_sample_in_ball(&at->c, at->sig.c);
  fio___mldsa_ntt(&at->c);

  /* z = y + <<c s1>>; reduce32 yields the exact value (|z| < q / 4) */
  for (size_t j = 0; j < FIO___MLDSA44_L; ++j) {
    int32_t *z = at->sig.z[j].c;
    fio___mldsa_poly_pointwise(at->sig.z + j, &at->c, s->sk.s1 + j);
    fio___mldsa_invntt_tomont(at->sig.z + j);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) {
      z[n] = fio___mldsa_reduce32(z[n] + at->y[j].c[n]);
      bad |= fio___mldsa_abs_ge(z[n],
                                ((int32_t)1 << FIO___MLDSA44_GAMMA1_BITS) -
                                    FIO___MLDSA44_BETA);
    }
  }

  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    int32_t *w = at->w[i].c;
    int32_t *t = at->t[i].c;
    /* r0 = LowBits(w - <<c s2>>); w keeps w - c s2 in [0, q) */
    fio___mldsa_poly_pointwise(at->t + i, &at->c, s->sk.s2 + i);
    fio___mldsa_invntt_tomont(at->t + i);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) {
      int32_t r0;
      w[n] = fio___mldsa_freeze(w[n] - t[n]);
      (void)fio___mldsa_decompose(&r0, w[n]);
      bad |= fio___mldsa_abs_ge(r0, FIO___MLDSA44_GAMMA2 - FIO___MLDSA44_BETA);
    }
    /* ct0 = <<c t0>> (exact after reduce32); h = MakeHint(-ct0, w-cs2+ct0) */
    fio___mldsa_poly_pointwise(at->t + i, &at->c, s->sk.t0 + i);
    fio___mldsa_invntt_tomont(at->t + i);
    for (size_t n = 0; n < FIO___MLDSA_N; ++n) {
      const int32_t ct0 = fio___mldsa_reduce32(t[n]);
      const int32_t hint = fio___mldsa_make_hint(-ct0, w[n] + ct0);
      bad |= fio___mldsa_abs_ge(ct0, FIO___MLDSA44_GAMMA2);
      at->sig.h[i].c[n] = hint;
      hints += (uint32_t)hint;
    }
  }
  bad |= (uint32_t)(FIO___MLDSA44_OMEGA - hints) >> 31; /* #h > omega */
  return bad;
}

/** ML-DSA.Sign_internal (Algorithm 7) on a checked-out slot whose
 * `sg.in[32..63]` holds rnd. Runs at most `cap` (1 to 1024) complete
 * attempts and writes `sig` on success. Wipes K / rnd and each attempt's data
 * at their last use, then the whole slot, and releases it (gate G3). Returns
 * 0, or -1 with `sig` zeroed (G1-invalid key or no accepted attempt).
 * `*attempts` (when not NULL) receives the number of attempts run. */
FIO_SFUNC int fio___mldsa_sign_slot(
    uint8_t sig[FIO_MLDSA44_SIGBYTES],
    const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
    fio_mldsa_msg_s m,
    fio___mldsa_scratch_u *slot,
    size_t cap,
    size_t *attempts) {
  fio___mldsa_sign_s *s = &slot->sg;
  size_t n = 0;
  int r = -1;
  if (fio___mldsa_sk_decode(&s->sk, sk))
    goto finish;
  for (size_t j = 0; j < FIO___MLDSA44_L; ++j)
    fio___mldsa_ntt(s->sk.s1 + j);
  for (size_t i = 0; i < FIO___MLDSA44_K; ++i) {
    fio___mldsa_ntt(s->sk.s2 + i);
    fio___mldsa_ntt(s->sk.t0 + i);
  }
  fio___mldsa_expand_a(s->a, s->sk.rho);

  /* mu = H(tr || M', 64); rho'' = H(K || rnd || mu, 64) */
  fio___mldsa_mu(s->in + 64, s->sk.tr, m);
  FIO_MEMCPY(s->in, s->sk.key, 32);
  fio_shake256(s->rho_pp, sizeof(s->rho_pp), s->in, sizeof(s->in));
  fio_secure_zero(s->in, 64);                    /* K || rnd */
  fio_secure_zero(s->sk.key, sizeof(s->sk.key)); /* last use of K */

  while (n < cap) {
    const uint32_t bad =
        fio___mldsa_sign_attempt(s, (uint32_t)n * FIO___MLDSA44_L);
    ++n;
    if (!bad) {
      fio___mldsa_sig_encode(sig, &s->at.sig); /* accepted: now public */
      r = 0;
      break;
    }
    fio_secure_zero(&s->at, sizeof(s->at)); /* rejected attempt */
  }

finish:
  if (r)
    FIO_MEMSET(sig, 0, FIO_MLDSA44_SIGBYTES);
  if (attempts)
    *attempts = n;
  fio___mldsa_scratch_release(slot); /* NTT(s), NTT(t0), rho'', mu, ... */
  return r;
}

/** Signing entry point: `rnd` NULL draws fresh randomness (public API);
 * tests pass a fixed rnd and a smaller `cap`. `cap` must be 1 to 1024; 0 or a
 * larger value fails (-1, `sig` zeroed) without an attempt. */
FIO_SFUNC int fio___mldsa_sign(uint8_t *sig,
                               const uint8_t *sk,
                               fio_mldsa_msg_s m,
                               const uint8_t *rnd,
                               size_t cap,
                               size_t *attempts) {
  fio___mldsa_scratch_u *slot;
  if (attempts)
    *attempts = 0;
  if (!sig)
    return -1;
  if (!sk || fio___mldsa_msg_bad(m) || !cap || cap > FIO___MLDSA44_MAX_ATTEMPTS)
    goto fail;
  slot = fio___mldsa_scratch_acquire();
  if (rnd)
    FIO_MEMCPY(slot->sg.in + 32, rnd, 32);
  else if (fio_rand_bytes_secure(slot->sg.in + 32, 32))
    fio_rand_bytes(slot->sg.in + 32, 32);
  return fio___mldsa_sign_slot(sig, sk, m, slot, cap, attempts);
fail:
  FIO_MEMSET(sig, 0, FIO_MLDSA44_SIGBYTES);
  return -1;
}

SFUNC int fio_mldsa44_sign(uint8_t sig[FIO_MLDSA44_SIGBYTES],
                           const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                           fio_mldsa_msg_s m) {
  return fio___mldsa_sign(sig, sk, m, NULL, FIO___MLDSA44_MAX_ATTEMPTS, NULL);
}

#endif /* FIO_EXTERN_COMPLETE || !FIO_EXTERN */

/* *****************************************************************************
Cleanup
***************************************************************************** */
#undef FIO___MLDSA_N
#undef FIO___MLDSA_Q
#undef FIO___MLDSA_D
#undef FIO___MLDSA44_K
#undef FIO___MLDSA44_L
#undef FIO___MLDSA44_ETA
#undef FIO___MLDSA44_TAU
#undef FIO___MLDSA44_BETA
#undef FIO___MLDSA44_GAMMA1_BITS
#undef FIO___MLDSA44_GAMMA2
#undef FIO___MLDSA44_OMEGA
#undef FIO___MLDSA44_MAX_ATTEMPTS
#undef FIO___MLDSA44_CTILDEBYTES
#undef FIO___MLDSA_QINV
#undef FIO___MLDSA_INTT_F
#undef FIO___MLDSA44_W1_M
#undef FIO___MLDSA_T1_BYTES
#undef FIO___MLDSA_T0_BYTES
#undef FIO___MLDSA_ETA_BYTES
#undef FIO___MLDSA_Z_BYTES
#undef FIO___MLDSA_W1_BYTES
#undef FIO_MLDSA
#endif /* FIO_MLDSA */
