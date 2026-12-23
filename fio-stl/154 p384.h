/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_P384               /* Development inclusion - ignore line */
#define FIO_SHA2               /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




                    Elliptic Curve Cryptography: ECDSA P-384 (secp384r1)




Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_P384) && !defined(H___FIO_P384___H)
#define H___FIO_P384___H

/* *****************************************************************************
P-384 (secp384r1) ECDSA Module

This module provides ECDSA signature verification and signing, key generation,
and ECDH shared-secret derivation for the P-384 curve, including TLS 1.3
certificate chain validation and P-384 certificate keys.

Secret scalars (private keys, nonces) only reach the constant-time base point
comb (key derivation, signing), the constant-time Montgomery ladder (ECDH) and
the branch-free field and scalar arithmetic; verification keeps a
faster variable-time path (public data only).

P-384 curve parameters (NIST FIPS 186-4):
- Prime p = 2^384 - 2^128 - 2^96 + 2^32 - 1
- Order n = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFC7634D81F4372DDF
            581A0DB248B0A77AECEC196ACCC52973
- Curve equation: y^2 = x^3 - 3x + b (mod p)

**Note**: This implementation has not been audited. Use at your own risk.
***************************************************************************** */

/* *****************************************************************************
ECDSA P-384 Verification / Signing API
***************************************************************************** */

/**
 * Verifies an ECDSA P-384 signature.
 *
 * @param sig DER-encoded signature (SEQUENCE { r INTEGER, s INTEGER })
 * @param sig_len Length of signature in bytes
 * @param msg_hash SHA-384 hash of the message (48 bytes)
 * @param pubkey SEC 1 public key: uncompressed (97 bytes: 0x04 || x || y)
 *               or compressed (49 bytes: 0x02/0x03 || x)
 * @param pubkey_len Length of public key (97 or 49)
 * @return 0 on success (valid signature), -1 on failure (invalid signature or
 *         an invalid / off-curve public key)
 */
SFUNC int fio_ecdsa_p384_verify(const uint8_t *sig,
                                size_t sig_len,
                                const uint8_t *msg_hash,
                                const uint8_t *pubkey,
                                size_t pubkey_len);

/**
 * Verifies an ECDSA P-384 signature with raw r,s values.
 *
 * @param r The r component of the signature (48 bytes, big-endian)
 * @param s The s component of the signature (48 bytes, big-endian)
 * @param msg_hash SHA-384 hash of the message (48 bytes)
 * @param pubkey_x X coordinate of public key (48 bytes, big-endian)
 * @param pubkey_y Y coordinate of public key (48 bytes, big-endian)
 * @return 0 on success (valid signature), -1 on failure (invalid signature)
 */
SFUNC int fio_ecdsa_p384_verify_raw(const uint8_t r[48],
                                    const uint8_t s[48],
                                    const uint8_t msg_hash[48],
                                    const uint8_t pubkey_x[48],
                                    const uint8_t pubkey_y[48]);

/**
 * Signs a message hash using ECDSA P-384 (random nonce).
 *
 * @param sig Output: DER-encoded signature (max 104 bytes)
 * @param sig_len Output: actual signature length
 * @param sig_capacity Capacity of signature buffer (must be >= 104)
 * @param msg_hash SHA-384 hash of the message (48 bytes)
 * @param secret_key 48-byte secret key (scalar, big-endian), in [1, n-1]
 * @return 0 on success, -1 on failure (NULL arguments, a small buffer or an
 *         out-of-range secret key)
 */
SFUNC int fio_ecdsa_p384_sign(uint8_t *sig,
                              size_t *sig_len,
                              size_t sig_capacity,
                              const uint8_t msg_hash[48],
                              const uint8_t secret_key[48]);

/**
 * Signs a message hash using ECDSA P-384 (random nonce), returning raw r and s.
 *
 * All buffers are caller-owned and must not overlap. No allocation or shared
 * mutable state; independent calls are thread-safe. Uses the same nonce source
 * and at most 100 attempts as DER signing.
 *
 * @param r Output: 48-byte r component (big-endian)
 * @param s Output: 48-byte s component (big-endian)
 * @param msg_hash SHA-384 hash of the message (48 bytes)
 * @param secret_key 48-byte secret key (scalar, big-endian), in [1, n-1]
 * @return 0 on success, -1 on NULL arguments, an out-of-range secret key or
 *         signing failure; outputs are unchanged on failure. Retrying is safe.
 */
SFUNC int fio_ecdsa_p384_sign_raw(uint8_t r[48],
                                 uint8_t s[48],
                                 const uint8_t msg_hash[48],
                                 const uint8_t secret_key[48]);

/**
 * Derives the P-384 public key for an existing secret key (`Q = d * G`).
 *
 * Uses constant-time base point multiplication.
 *
 * @param public_key Output: 97-byte uncompressed public key (0x04 || x || y)
 * @param secret_key 48-byte secret key (scalar, big-endian), in [1, n-1]
 * @return 0 on success, -1 on NULL arguments or an out-of-range scalar
 *         (`public_key`, when not NULL, is zeroed on failure).
 */
SFUNC int fio_p384_public_key(uint8_t public_key[97],
                              const uint8_t secret_key[48]);

/**
 * Generates a random P-384 keypair.
 *
 * Draws random scalars (secure source, falling back to `fio_rand_bytes`)
 * until one is in [1, n-1], at most 100 draws.
 *
 * @param secret_key Output: 48-byte secret key (scalar, big-endian)
 * @param public_key Output: 97-byte uncompressed public key (0x04 || x || y)
 * @return 0 on success, -1 on NULL arguments or after 100 out-of-range draws
 *         (a broken random source); `secret_key` is then zeroed.
 */
SFUNC int fio_p384_keypair(uint8_t secret_key[48], uint8_t public_key[97]);

/**
 * Computes the P-384 ECDH shared secret using the constant-time scalar ladder.
 *
 * Buffers are caller-owned and must not overlap. No allocation, randomness or
 * shared mutable state; independent calls are thread-safe. The raw output must
 * be passed through a suitable KDF before use as a symmetric key.
 *
 * @param shared_secret Output: 48-byte x-coordinate (big-endian)
 * @param secret_key 48-byte secret scalar (big-endian), in [1, n-1]
 * @param their_public_key SEC 1 peer key: uncompressed (97 bytes) or
 *                         compressed (49 bytes), canonical and on-curve
 * @param their_public_key_len Length of their_public_key (97 or 49)
 * @return 0 on success, -1 on NULL arguments, invalid keys, infinity or an
 *         all-zero result. Output is unchanged for NULL arguments and zeroed
 *         on other failures. Retrying with valid inputs is safe.
 */
SFUNC int fio_p384_shared_secret(uint8_t shared_secret[48],
                                 const uint8_t secret_key[48],
                                 const uint8_t *their_public_key,
                                 size_t their_public_key_len);

/* *****************************************************************************
Implementation - possibly externed functions.
***************************************************************************** */
#if defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)

/* *****************************************************************************
P-384 Field Arithmetic (mod p)

Prime p = 2^384 - 2^128 - 2^96 + 2^32 - 1
       = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
         FFFFFFFF0000000000000000FFFFFFFF

We use 6 x 64-bit limbs in little-endian order.
***************************************************************************** */

/* P-384 prime p in little-endian limbs */
static const uint64_t FIO___P384_P[6] = {
    0x00000000FFFFFFFFULL, /* p[0] */
    0xFFFFFFFF00000000ULL, /* p[1] */
    0xFFFFFFFFFFFFFFFEULL, /* p[2] */
    0xFFFFFFFFFFFFFFFFULL, /* p[3] */
    0xFFFFFFFFFFFFFFFFULL, /* p[4] */
    0xFFFFFFFFFFFFFFFFULL, /* p[5] */
};

/* P-384 curve order n in little-endian limbs */
static const uint64_t FIO___P384_N[6] = {
    0xECEC196ACCC52973ULL, /* n[0] */
    0x581A0DB248B0A77AULL, /* n[1] */
    0xC7634D81F4372DDFULL, /* n[2] */
    0xFFFFFFFFFFFFFFFFULL, /* n[3] */
    0xFFFFFFFFFFFFFFFFULL, /* n[4] */
    0xFFFFFFFFFFFFFFFFULL, /* n[5] */
};

/* P-384 curve parameter b in little-endian limbs */
static const uint64_t FIO___P384_B[6] = {
    0x2A85C8EDD3EC2AEFULL, /* b[0] */
    0xC656398D8A2ED19DULL, /* b[1] */
    0x0314088F5013875AULL, /* b[2] */
    0x181D9C6EFE814112ULL, /* b[3] */
    0x988E056BE3F82D19ULL, /* b[4] */
    0xB3312FA7E23EE7E4ULL, /* b[5] */
};

/* P-384 base point G x-coordinate in little-endian limbs */
static const uint64_t FIO___P384_GX[6] = {
    0x3A545E3872760AB7ULL, /* Gx[0] */
    0x5502F25DBF55296CULL, /* Gx[1] */
    0x59F741E082542A38ULL, /* Gx[2] */
    0x6E1D3B628BA79B98ULL, /* Gx[3] */
    0x8EB1C71EF320AD74ULL, /* Gx[4] */
    0xAA87CA22BE8B0537ULL, /* Gx[5] */
};

/* P-384 base point G y-coordinate in little-endian limbs */
static const uint64_t FIO___P384_GY[6] = {
    0x7A431D7C90EA0E5FULL, /* Gy[0] */
    0x0A60B1CE1D7E819DULL, /* Gy[1] */
    0xE9DA3113B5F0B8C0ULL, /* Gy[2] */
    0xF8F41DBD289A147CULL, /* Gy[3] */
    0x5D9E98BF9292DC29ULL, /* Gy[4] */
    0x3617DE4A96262C6FULL, /* Gy[5] */
};

/* Field element type: 6 x 64-bit limbs in little-endian */
typedef uint64_t fio___p384_fe_s[6];

/* Point in affine coordinates */
typedef struct {
  fio___p384_fe_s x;
  fio___p384_fe_s y;
} fio___p384_point_affine_s;

/* Point in Jacobian coordinates (x = X/Z^2, y = Y/Z^3) */
typedef struct {
  fio___p384_fe_s x;
  fio___p384_fe_s y;
  fio___p384_fe_s z;
} fio___p384_point_jacobian_s;

/* *****************************************************************************
Field Element Operations (mod p)
***************************************************************************** */

/**
 * Value barrier: returns `x`, hiding its value (e.g. a 0 / all-ones mask)
 * from the optimizer so masked selects on secrets are not turned into
 * branches. Empty asm register constraint on GCC/clang; volatile round trip
 * elsewhere.
 */
FIO_IFUNC uint64_t fio___p384_ct_opaque(uint64_t x) {
#if defined(__GNUC__) || defined(__clang__)
  __asm__("" : "+r"(x));
#else
  volatile uint64_t v = x;
  x = v;
#endif
  return x;
}

/** Copy field element: dest = src */
FIO_IFUNC void fio___p384_fe_copy(fio___p384_fe_s dest,
                                  const fio___p384_fe_s src) {
  dest[0] = src[0];
  dest[1] = src[1];
  dest[2] = src[2];
  dest[3] = src[3];
  dest[4] = src[4];
  dest[5] = src[5];
}

/** Set field element to zero */
FIO_IFUNC void fio___p384_fe_zero(fio___p384_fe_s r) {
  r[0] = 0;
  r[1] = 0;
  r[2] = 0;
  r[3] = 0;
  r[4] = 0;
  r[5] = 0;
}

/** Set field element to one */
FIO_IFUNC void fio___p384_fe_one(fio___p384_fe_s r) {
  r[0] = 1;
  r[1] = 0;
  r[2] = 0;
  r[3] = 0;
  r[4] = 0;
  r[5] = 0;
}

/** Public-value check: returns 1 if field element is zero. */
FIO_IFUNC int fio___p384_fe_is_zero(const fio___p384_fe_s a) {
  return (a[0] | a[1] | a[2] | a[3] | a[4] | a[5]) == 0;
}

/** Secret-safe check: returns all-ones if field element is zero, else 0. */
FIO_IFUNC uint64_t fio___p384_fe_ct_is_zero_mask(const fio___p384_fe_s a) {
  uint64_t diff = a[0] | a[1] | a[2] | a[3] | a[4] | a[5];
  return fio___p384_ct_opaque((uint64_t)0 - (uint64_t)fio_ct_false(diff));
}

/** Public-value compare: returns 0 if equal. */
FIO_IFUNC int fio___p384_fe_eq(const fio___p384_fe_s a,
                               const fio___p384_fe_s b) {
  uint64_t diff = (a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]) |
                  (a[3] ^ b[3]) | (a[4] ^ b[4]) | (a[5] ^ b[5]);
  return diff == 0 ? 0 : 1;
}

/** Load 48-byte big-endian number into field element */
FIO_IFUNC void fio___p384_fe_from_bytes(fio___p384_fe_s r,
                                        const uint8_t in[48]) {
  r[5] = fio_buf2u64_be(in);
  r[4] = fio_buf2u64_be(in + 8);
  r[3] = fio_buf2u64_be(in + 16);
  r[2] = fio_buf2u64_be(in + 24);
  r[1] = fio_buf2u64_be(in + 32);
  r[0] = fio_buf2u64_be(in + 40);
}

/** Public-value load: returns -1 (r undefined) if encoding is >= p. */
FIO_IFUNC int fio___p384_fe_from_bytes_canonical(fio___p384_fe_s r,
                                                 const uint8_t in[48]) {
  /* Only the final borrow of r - p matters (set iff r < p); the difference
   * words are discarded (sink keeps GCC's warn_unused_result quiet). */
  uint64_t borrow = 0, diff;
  fio___p384_fe_from_bytes(r, in);
  diff = fio_math_subc64(r[0], FIO___P384_P[0], 0, &borrow);
  diff = fio_math_subc64(r[1], FIO___P384_P[1], borrow, &borrow);
  diff = fio_math_subc64(r[2], FIO___P384_P[2], borrow, &borrow);
  diff = fio_math_subc64(r[3], FIO___P384_P[3], borrow, &borrow);
  diff = fio_math_subc64(r[4], FIO___P384_P[4], borrow, &borrow);
  diff = fio_math_subc64(r[5], FIO___P384_P[5], borrow, &borrow);
  (void)diff;
  return borrow ? 0 : -1; /* borrow means r < p */
}

/** Store field element to 48-byte big-endian output */
FIO_IFUNC void fio___p384_fe_to_bytes(uint8_t out[48],
                                      const fio___p384_fe_s a) {
  fio_u2buf64_be(out, a[5]);
  fio_u2buf64_be(out + 8, a[4]);
  fio_u2buf64_be(out + 16, a[3]);
  fio_u2buf64_be(out + 24, a[2]);
  fio_u2buf64_be(out + 32, a[1]);
  fio_u2buf64_be(out + 40, a[0]);
}

/** Field addition: r = a + b mod p */
FIO_IFUNC void fio___p384_fe_add(fio___p384_fe_s r,
                                 const fio___p384_fe_s a,
                                 const fio___p384_fe_s b) {
  uint64_t c = 0;
  uint64_t t[6];

  /* Add a + b */
  t[0] = fio_math_addc64(a[0], b[0], 0, &c);
  t[1] = fio_math_addc64(a[1], b[1], c, &c);
  t[2] = fio_math_addc64(a[2], b[2], c, &c);
  t[3] = fio_math_addc64(a[3], b[3], c, &c);
  t[4] = fio_math_addc64(a[4], b[4], c, &c);
  t[5] = fio_math_addc64(a[5], b[5], c, &c);

  /* Reduce mod p if needed: subtract p if result >= p */
  uint64_t borrow = 0;
  uint64_t s[6];
  s[0] = fio_math_subc64(t[0], FIO___P384_P[0], 0, &borrow);
  s[1] = fio_math_subc64(t[1], FIO___P384_P[1], borrow, &borrow);
  s[2] = fio_math_subc64(t[2], FIO___P384_P[2], borrow, &borrow);
  s[3] = fio_math_subc64(t[3], FIO___P384_P[3], borrow, &borrow);
  s[4] = fio_math_subc64(t[4], FIO___P384_P[4], borrow, &borrow);
  s[5] = fio_math_subc64(t[5], FIO___P384_P[5], borrow, &borrow);

  /* If carry from addition or no borrow from subtraction, use subtracted value
   */
  uint64_t mask = fio___p384_ct_opaque((uint64_t)0 - (c | (borrow ^ 1)));
  r[0] = (s[0] & mask) | (t[0] & ~mask);
  r[1] = (s[1] & mask) | (t[1] & ~mask);
  r[2] = (s[2] & mask) | (t[2] & ~mask);
  r[3] = (s[3] & mask) | (t[3] & ~mask);
  r[4] = (s[4] & mask) | (t[4] & ~mask);
  r[5] = (s[5] & mask) | (t[5] & ~mask);
}

/** Field subtraction: r = a - b mod p */
FIO_IFUNC void fio___p384_fe_sub(fio___p384_fe_s r,
                                 const fio___p384_fe_s a,
                                 const fio___p384_fe_s b) {
  uint64_t borrow = 0;
  uint64_t t[6];

  /* Subtract a - b */
  t[0] = fio_math_subc64(a[0], b[0], 0, &borrow);
  t[1] = fio_math_subc64(a[1], b[1], borrow, &borrow);
  t[2] = fio_math_subc64(a[2], b[2], borrow, &borrow);
  t[3] = fio_math_subc64(a[3], b[3], borrow, &borrow);
  t[4] = fio_math_subc64(a[4], b[4], borrow, &borrow);
  t[5] = fio_math_subc64(a[5], b[5], borrow, &borrow);

  /* If borrow, add p back */
  uint64_t c = 0;
  uint64_t mask = fio___p384_ct_opaque((uint64_t)0 - borrow);
  uint64_t s[6];
  s[0] = fio_math_addc64(t[0], FIO___P384_P[0] & mask, 0, &c);
  s[1] = fio_math_addc64(t[1], FIO___P384_P[1] & mask, c, &c);
  s[2] = fio_math_addc64(t[2], FIO___P384_P[2] & mask, c, &c);
  s[3] = fio_math_addc64(t[3], FIO___P384_P[3] & mask, c, &c);
  s[4] = fio_math_addc64(t[4], FIO___P384_P[4] & mask, c, &c);
  s[5] = fio_math_addc64(t[5], FIO___P384_P[5] & mask, c, &c);

  r[0] = s[0];
  r[1] = s[1];
  r[2] = s[2];
  r[3] = s[3];
  r[4] = s[4];
  r[5] = s[5];
}

/** Field negation: r = -a mod p */
FIO_IFUNC void fio___p384_fe_neg(fio___p384_fe_s r, const fio___p384_fe_s a) {
  fio___p384_fe_s zero = {0};
  fio___p384_fe_sub(r, zero, a);
}

/**
 * P-384 reduction of a 768-bit value T = L + H * 2^384 (L, H < 2^384), using
 * 64-bit limbs and 2^384 = c (mod p), c = 2^128 + 2^96 - 2^32 + 1, i.e. the
 * limbs {0xFFFFFFFF00000001, 0x00000000FFFFFFFF, 1}.
 *
 * Fixed work, no data-dependent branches (field values may be secret):
 * 1. U = L + H * c                  (U < 2^384 + 2^513, 9 limbs)
 * 2. V = U_lo + U_hi * c            (U_hi < 2^130, so V < 2^384 + 2^259)
 * 3. W = V_lo + carry * c           (carry is 0 or 1; if 1, V_lo < 2^259)
 * 4. W < 2^384 < 2p: one masked subtraction of p.
 * Valid for any 768-bit input.
 */
FIO_SFUNC void fio___p384_fe_reduce(fio___p384_fe_s r, const uint64_t t[12]) {
  const uint64_t c0 = 0xFFFFFFFF00000001ULL, c1 = 0x00000000FFFFFFFFULL;
  uint64_t u[9], v[6], lo, hi, ca, cb, k;

  /* 1. u = L + H * c0 + (H * c1) << 64 + H << 128 */
  k = 0;
  for (int i = 0; i < 6; ++i) {
    lo = fio_math_mulc64(t[6 + i], c0, &hi);
    u[i] = fio_math_addc64(t[i], lo, 0, &ca);
    u[i] = fio_math_addc64(u[i], k, 0, &cb);
    k = hi + ca + cb;
  }
  u[6] = k;
  k = 0;
  for (int i = 0; i < 6; ++i) {
    lo = fio_math_mulc64(t[6 + i], c1, &hi);
    u[i + 1] = fio_math_addc64(u[i + 1], lo, 0, &ca);
    u[i + 1] = fio_math_addc64(u[i + 1], k, 0, &cb);
    k = hi + ca + cb;
  }
  u[7] = k;
  ca = 0;
  for (int i = 0; i < 6; ++i)
    u[i + 2] = fio_math_addc64(u[i + 2], t[6 + i], ca, &ca);
  u[8] = ca;

  /* 2. v = U_lo + U_hi * c, U_hi = {u[6], u[7], u[8]}; carry -> k */
  k = 0;
  for (int i = 0; i < 3; ++i) {
    lo = fio_math_mulc64(u[6 + i], c0, &hi);
    v[i] = fio_math_addc64(u[i], lo, 0, &ca);
    v[i] = fio_math_addc64(v[i], k, 0, &cb);
    k = hi + ca + cb;
  }
  v[3] = fio_math_addc64(u[3], k, 0, &ca);
  v[4] = fio_math_addc64(u[4], 0, ca, &ca);
  v[5] = fio_math_addc64(u[5], 0, ca, &ca);
  uint64_t top = ca;
  k = 0;
  for (int i = 0; i < 3; ++i) {
    lo = fio_math_mulc64(u[6 + i], c1, &hi);
    v[i + 1] = fio_math_addc64(v[i + 1], lo, 0, &ca);
    v[i + 1] = fio_math_addc64(v[i + 1], k, 0, &cb);
    k = hi + ca + cb;
  }
  v[4] = fio_math_addc64(v[4], k, 0, &ca);
  v[5] = fio_math_addc64(v[5], 0, ca, &ca);
  top += ca;
  v[2] = fio_math_addc64(v[2], u[6], 0, &ca);
  v[3] = fio_math_addc64(v[3], u[7], ca, &ca);
  v[4] = fio_math_addc64(v[4], u[8], ca, &ca);
  v[5] = fio_math_addc64(v[5], 0, ca, &ca);
  top += ca; /* 0 or 1 */

  /* 3. fold the carry: v += c & mask (no overflow, see above) */
  {
    const uint64_t m = fio___p384_ct_opaque((uint64_t)0 - top);
    v[0] = fio_math_addc64(v[0], c0 & m, 0, &ca);
    v[1] = fio_math_addc64(v[1], c1 & m, ca, &ca);
    v[2] = fio_math_addc64(v[2], 1 & m, ca, &ca);
    v[3] = fio_math_addc64(v[3], 0, ca, &ca);
    v[4] = fio_math_addc64(v[4], 0, ca, &ca);
    v[5] = fio_math_addc64(v[5], 0, ca, &ca);
  }

  /* 4. Final reduction: v < 2^384 < 2p, so one branchless subtraction. */
  {
    uint64_t borrow = 0;
    uint64_t sub[6];
    sub[0] = fio_math_subc64(v[0], FIO___P384_P[0], 0, &borrow);
    sub[1] = fio_math_subc64(v[1], FIO___P384_P[1], borrow, &borrow);
    sub[2] = fio_math_subc64(v[2], FIO___P384_P[2], borrow, &borrow);
    sub[3] = fio_math_subc64(v[3], FIO___P384_P[3], borrow, &borrow);
    sub[4] = fio_math_subc64(v[4], FIO___P384_P[4], borrow, &borrow);
    sub[5] = fio_math_subc64(v[5], FIO___P384_P[5], borrow, &borrow);
    /* ~0 if v < p */
    const uint64_t keep = fio___p384_ct_opaque((uint64_t)0 - borrow);
    for (int i = 0; i < 6; ++i)
      r[i] = fio_ct_mux64(keep, v[i], sub[i]);
  }
}

/** Field multiplication: r = a * b mod p */
FIO_SFUNC void fio___p384_fe_mul(fio___p384_fe_s r,
                                 const fio___p384_fe_s a,
                                 const fio___p384_fe_s b) {
  uint64_t t[12] = {0};

  /* Schoolbook multiplication to get 768-bit product */
  for (int i = 0; i < 6; ++i) {
    uint64_t carry = 0;
    for (int j = 0; j < 6; ++j) {
      uint64_t hi;
      uint64_t lo = fio_math_mulc64(a[i], b[j], &hi);
      uint64_t c1 = 0, c2 = 0;
      t[i + j] = fio_math_addc64(t[i + j], lo, 0, &c1);
      t[i + j] = fio_math_addc64(t[i + j], carry, 0, &c2);
      carry = hi + c1 + c2;
    }
    t[i + 6] += carry;
  }

  /* Reduce mod p */
  fio___p384_fe_reduce(r, t);
}

/** Field squaring: r = a^2 mod p (fixed work, each cross product once) */
FIO_SFUNC void fio___p384_fe_sqr(fio___p384_fe_s r, const fio___p384_fe_s a) {
  uint64_t t[12] = {0};
  uint64_t c = 0;

  /* Cross products a[i] * a[j], i < j */
  for (int i = 0; i < 5; ++i) {
    uint64_t carry = 0;
    for (int j = i + 1; j < 6; ++j) {
      uint64_t hi;
      uint64_t lo = fio_math_mulc64(a[i], a[j], &hi);
      uint64_t c1 = 0, c2 = 0;
      t[i + j] = fio_math_addc64(t[i + j], lo, 0, &c1);
      t[i + j] = fio_math_addc64(t[i + j], carry, 0, &c2);
      carry = hi + c1 + c2;
    }
    t[i + 6] = carry;
  }
  /* Double them */
  for (int i = 11; i > 0; --i)
    t[i] = (t[i] << 1) | (t[i - 1] >> 63);
  /* Add the squares a[i]^2 */
  for (int i = 0; i < 6; ++i) {
    uint64_t hi;
    uint64_t lo = fio_math_mulc64(a[i], a[i], &hi);
    t[2 * i] = fio_math_addc64(t[2 * i], lo, c, &c);
    t[2 * i + 1] = fio_math_addc64(t[2 * i + 1], hi, c, &c);
  }

  fio___p384_fe_reduce(r, t);
}

/** Repeated squaring: r = a^(2^count) mod p. `count` is public, non-zero. */
FIO_IFUNC void fio___p384_fe_sqr_n(fio___p384_fe_s r,
                                   const fio___p384_fe_s a,
                                   size_t count) {
  fio___p384_fe_sqr(r, a);
  while (--count)
    fio___p384_fe_sqr(r, r);
}

/**
 * Shared prefix of the inversion and square root exponents, whose top 288 bits
 * are 255 ones, a zero and 32 ones. Fixed addition chain.
 *
 * Sets r = a^(2^288 - 2^32 - 1) and x30 = a^(2^30 - 1). No aliasing.
 */
FIO_SFUNC void fio___p384_fe_pow_prefix(fio___p384_fe_s r,
                                        fio___p384_fe_s x30,
                                        const fio___p384_fe_s a) {
  fio___p384_fe_s x2, x3, x15, t; /* xN = a^(2^N - 1) */
  fio___p384_fe_sqr(t, a);
  fio___p384_fe_mul(x2, t, a);
  fio___p384_fe_sqr(t, x2);
  fio___p384_fe_mul(x3, t, a);
  fio___p384_fe_sqr_n(t, x3, 3);
  fio___p384_fe_mul(r, t, x3); /* x6 */
  fio___p384_fe_sqr_n(t, r, 6);
  fio___p384_fe_mul(r, t, r); /* x12 */
  fio___p384_fe_sqr_n(t, r, 3);
  fio___p384_fe_mul(x15, t, x3);
  fio___p384_fe_sqr_n(t, x15, 15);
  fio___p384_fe_mul(x30, t, x15);
  fio___p384_fe_copy(r, x30);
  for (size_t ones = 30; ones < 240; ones <<= 1) { /* x60, x120, x240 */
    fio___p384_fe_sqr_n(t, r, ones);
    fio___p384_fe_mul(r, t, r);
  }
  fio___p384_fe_sqr_n(t, r, 15);
  fio___p384_fe_mul(r, t, x15); /* x255 */
  fio___p384_fe_sqr_n(t, x30, 2);
  fio___p384_fe_mul(x2, t, x2); /* x32 */
  fio___p384_fe_sqr_n(t, r, 33);
  fio___p384_fe_mul(r, t, x2);

  fio_secure_zero(x2, sizeof(x2));
  fio_secure_zero(x3, sizeof(x3));
  fio_secure_zero(x15, sizeof(x15));
  fio_secure_zero(t, sizeof(t));
}

/**
 * Field inversion: r = a^(p-2) mod p (Fermat), zero for a = 0.
 *
 * Fixed addition chain: the operation sequence never depends on `a`.
 * p - 2 is 255 ones, a zero, 32 ones, 64 zeros, 30 ones, a zero and a one.
 */
FIO_SFUNC void fio___p384_fe_inv(fio___p384_fe_s r, const fio___p384_fe_s a) {
  fio___p384_fe_s x30, t;
  fio___p384_fe_pow_prefix(t, x30, a);
  fio___p384_fe_sqr_n(t, t, 94);
  fio___p384_fe_mul(t, t, x30);
  fio___p384_fe_sqr_n(t, t, 2);
  fio___p384_fe_mul(r, t, a);
  fio_secure_zero(x30, sizeof(x30));
  fio_secure_zero(t, sizeof(t));
}

/* *****************************************************************************
Scalar Arithmetic (mod n)
***************************************************************************** */

/** Scalar element type: 6 x 64-bit limbs in little-endian */
typedef uint64_t fio___p384_scalar_s[6];

/** Load 48-byte big-endian number into scalar */
FIO_IFUNC void fio___p384_scalar_from_bytes(fio___p384_scalar_s r,
                                            const uint8_t in[48]) {
  r[5] = fio_buf2u64_be(in);
  r[4] = fio_buf2u64_be(in + 8);
  r[3] = fio_buf2u64_be(in + 16);
  r[2] = fio_buf2u64_be(in + 24);
  r[1] = fio_buf2u64_be(in + 32);
  r[0] = fio_buf2u64_be(in + 40);
}

/** Public-value check: returns 1 if scalar is zero. */
FIO_IFUNC int fio___p384_scalar_is_zero(const fio___p384_scalar_s a) {
  return (a[0] | a[1] | a[2] | a[3] | a[4] | a[5]) == 0;
}

/** Secret-safe check: returns 1 if scalar is zero. */
FIO_IFUNC int fio___p384_scalar_ct_is_zero(const fio___p384_scalar_s a) {
  uint64_t diff = a[0] | a[1] | a[2] | a[3] | a[4] | a[5];
  return (int)fio_ct_false(diff);
}

/** Public-value check: returns 1 if scalar >= n (curve order). */
FIO_IFUNC int fio___p384_scalar_gte_n(const fio___p384_scalar_s a) {
  /* Compare from most significant limb */
  if (a[5] > FIO___P384_N[5])
    return 1;
  if (a[5] < FIO___P384_N[5])
    return 0;
  if (a[4] > FIO___P384_N[4])
    return 1;
  if (a[4] < FIO___P384_N[4])
    return 0;
  if (a[3] > FIO___P384_N[3])
    return 1;
  if (a[3] < FIO___P384_N[3])
    return 0;
  if (a[2] > FIO___P384_N[2])
    return 1;
  if (a[2] < FIO___P384_N[2])
    return 0;
  if (a[1] > FIO___P384_N[1])
    return 1;
  if (a[1] < FIO___P384_N[1])
    return 0;
  if (a[0] >= FIO___P384_N[0])
    return 1;
  return 0;
}

/** Secret-safe check: returns 1 if scalar >= n (curve order). */
FIO_IFUNC int fio___p384_scalar_ct_gte_n(const fio___p384_scalar_s a) {
  uint64_t borrow = 0, ignr;
  ignr = fio_math_subc64(a[0], FIO___P384_N[0], 0, &borrow);
  ignr = fio_math_subc64(a[1], FIO___P384_N[1], borrow, &borrow);
  ignr = fio_math_subc64(a[2], FIO___P384_N[2], borrow, &borrow);
  ignr = fio_math_subc64(a[3], FIO___P384_N[3], borrow, &borrow);
  ignr = fio_math_subc64(a[4], FIO___P384_N[4], borrow, &borrow);
  ignr = fio_math_subc64(a[5], FIO___P384_N[5], borrow, &borrow);
  (void)ignr;
  return (int)(borrow ^ 1);
}

/** Secret-safe conditional scalar subtraction: a = cond ? a - n : a. */
FIO_IFUNC void fio___p384_scalar_sub_n_if(fio___p384_scalar_s a,
                                          uint64_t cond) {
  uint64_t borrow = 0;
  uint64_t s[6];
  const uint64_t mask = fio___p384_ct_opaque((uint64_t)0 - (cond & 1));
  s[0] = fio_math_subc64(a[0], FIO___P384_N[0], 0, &borrow);
  s[1] = fio_math_subc64(a[1], FIO___P384_N[1], borrow, &borrow);
  s[2] = fio_math_subc64(a[2], FIO___P384_N[2], borrow, &borrow);
  s[3] = fio_math_subc64(a[3], FIO___P384_N[3], borrow, &borrow);
  s[4] = fio_math_subc64(a[4], FIO___P384_N[4], borrow, &borrow);
  s[5] = fio_math_subc64(a[5], FIO___P384_N[5], borrow, &borrow);
  for (int i = 0; i < 6; ++i)
    a[i] = fio_ct_mux64(mask, s[i], a[i]);
}

/** Barrett constant: mu = floor(2^768 / n), little-endian 64-bit limbs. */
static const uint64_t FIO___P384_N_MU[7] = {
    0x1313E695333AD68DULL,
    0xA7E5F24DB74F5885ULL,
    0x389CB27E0BC8D220ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000000ULL,
    0x0000000000000001ULL,
};

/**
 * Secret-safe scalar reduction: r = t mod n, for any t < 2^768.
 *
 * Barrett reduction (HAC 14.42, b = 2^64, k = 6) with fixed work and no
 * secret-dependent branches or memory access (replaces the variable-time
 * long division previously used here).
 */
FIO_SFUNC void fio___p384_scalar_reduce(fio___p384_scalar_s r,
                                        const uint64_t t[12]) {
  /* not `static`: C requires constant initializers for static storage */
  const uint64_t n7[7] = {FIO___P384_N[0],
                          FIO___P384_N[1],
                          FIO___P384_N[2],
                          FIO___P384_N[3],
                          FIO___P384_N[4],
                          FIO___P384_N[5],
                          0};
  uint64_t q[14], rr[7], s[7] = {0};
  /* q3 = floor(floor(t / 2^320) * mu / 2^448) -> q[7..13] */
  fio_math_mul(q, t + 5, FIO___P384_N_MU, 7);
  /* s = (q3 * n) mod 2^448 (truncated schoolbook) */
  for (size_t i = 0; i < 7; ++i) {
    uint64_t carry = 0;
    for (size_t j = 0; i + j < 7; ++j) {
      uint64_t hi, c1 = 0, c2 = 0;
      const uint64_t lo = fio_math_mulc64(q[7 + i], n7[j], &hi);
      s[i + j] = fio_math_addc64(s[i + j], lo, 0, &c1);
      s[i + j] = fio_math_addc64(s[i + j], carry, 0, &c2);
      carry = hi + c1 + c2;
    }
  }
  /* rr = (t mod 2^448) - s (mod 2^448); 0 <= rr < 3n */
  const uint64_t ignored_borrow = fio_math_sub(rr, t, s, 7);
  (void)ignored_borrow;
  /* at most two conditional subtractions of n */
  for (size_t round = 0; round < 2; ++round) {
    const uint64_t borrow = fio_math_sub(s, rr, n7, 7);
    /* all ones when rr >= n */
    const uint64_t mask = fio___p384_ct_opaque(borrow - 1);
    for (size_t i = 0; i < 7; ++i)
      rr[i] = fio_ct_mux64(mask, s[i], rr[i]);
  }
  r[0] = rr[0];
  r[1] = rr[1];
  r[2] = rr[2];
  r[3] = rr[3];
  r[4] = rr[4];
  r[5] = rr[5];
}

/** Scalar multiplication: r = a * b mod n (secret-safe, fixed work). */
FIO_SFUNC void fio___p384_scalar_mul(fio___p384_scalar_s r,
                                     const fio___p384_scalar_s a,
                                     const fio___p384_scalar_s b) {
  uint64_t t[12];
  fio_math_mul(t, a, b, 6);
  fio___p384_scalar_reduce(r, t);
}

/**
 * Scalar inversion: r = a^(n-2) mod n (Fermat).
 *
 * Fixed 4-bit windows over the public exponent n - 2: the operation sequence
 * and the table indexes never depend on `a` (may be a secret nonce).
 */
FIO_SFUNC void fio___p384_scalar_inv(fio___p384_scalar_s r,
                                     const fio___p384_scalar_s a) {
  /* the low half of n - 2 (the high 192 bits are all ones) */
  static const uint64_t nm2[3] = {
      0xECEC196ACCC52971ULL,
      0x581A0DB248B0A77AULL,
      0xC7634D81F4372DDFULL,
  };
  fio___p384_scalar_s pow[16]; /* pow[i] = a^i, pow[0] is unused */
  fio___p384_scalar_s t, x64;

  FIO_MEMCPY(pow[1], a, sizeof(pow[1]));
  for (size_t i = 2; i < 16; ++i)
    fio___p384_scalar_mul(pow[i], pow[i - 1], pow[1]);

  /* t = a^(2^64 - 1), then a^(2^192 - 1) */
  FIO_MEMCPY(t, pow[15], sizeof(t));
  for (size_t ones = 4; ones < 64; ones <<= 1) {
    FIO_MEMCPY(x64, t, sizeof(t));
    for (size_t i = 0; i < ones; ++i)
      fio___p384_scalar_mul(t, t, t);
    fio___p384_scalar_mul(t, t, x64);
  }
  FIO_MEMCPY(x64, t, sizeof(t));
  for (size_t round = 0; round < 2; ++round) {
    for (size_t i = 0; i < 64; ++i)
      fio___p384_scalar_mul(t, t, t);
    fio___p384_scalar_mul(t, t, x64);
  }

  for (size_t i = 48; i--;) {
    const size_t digit = (size_t)(nm2[i >> 4] >> ((i & 15) << 2)) & 15;
    for (size_t j = 0; j < 4; ++j)
      fio___p384_scalar_mul(t, t, t);
    if (digit) /* public exponent */
      fio___p384_scalar_mul(t, t, pow[digit]);
  }
  FIO_MEMCPY(r, t, sizeof(t));

  fio_secure_zero(pow, sizeof(pow));
  fio_secure_zero(t, sizeof(t));
  fio_secure_zero(x64, sizeof(x64));
}

/* *****************************************************************************
Point Operations (Jacobian Coordinates)
***************************************************************************** */

/** Check if point is at infinity (Z = 0) */
FIO_IFUNC int fio___p384_point_is_infinity(
    const fio___p384_point_jacobian_s *p) {
  return fio___p384_fe_is_zero(p->z);
}

/** Set point to infinity */
FIO_IFUNC void fio___p384_point_set_infinity(fio___p384_point_jacobian_s *p) {
  fio___p384_fe_one(p->x);
  fio___p384_fe_one(p->y);
  fio___p384_fe_zero(p->z);
}

/** Convert affine point to Jacobian */
FIO_IFUNC void fio___p384_point_to_jacobian(
    fio___p384_point_jacobian_s *j,
    const fio___p384_point_affine_s *a) {
  fio___p384_fe_copy(j->x, a->x);
  fio___p384_fe_copy(j->y, a->y);
  fio___p384_fe_one(j->z);
}

/** Convert Jacobian point to affine (x = X/Z^2, y = Y/Z^3)
 * Infinity has no affine form: it yields (0,0), which is NOT a curve point.
 * Callers must check fio___p384_point_is_infinity() first. */
FIO_SFUNC void fio___p384_point_to_affine(
    fio___p384_point_affine_s *a,
    const fio___p384_point_jacobian_s *j) {
  fio___p384_fe_s z_inv, z_inv2, z_inv3;

  /* Inverting Z = 0 yields zero with this fixed-exponent inversion, so
   * infinity maps to (0, 0) with no branch on (possibly secret) Z. */
  fio___p384_fe_inv(z_inv, j->z);
  fio___p384_fe_sqr(z_inv2, z_inv);
  fio___p384_fe_mul(z_inv3, z_inv2, z_inv);

  fio___p384_fe_mul(a->x, j->x, z_inv2);
  fio___p384_fe_mul(a->y, j->y, z_inv3);

  fio_secure_zero(z_inv, sizeof(z_inv));
  fio_secure_zero(z_inv2, sizeof(z_inv2));
  fio_secure_zero(z_inv3, sizeof(z_inv3));
}

/**
 * Point doubling in Jacobian coordinates (variable time: public points only;
 * secret scalars use fio___p384_point_double_ct).
 * Uses the formula from "Guide to Elliptic Curve Cryptography" (Hankerson et
 * al.)
 *
 * For P-384 where a = -3:
 * lambda = 3(X - Z^2)(X + Z^2)
 * X' = lambda^2 - 2S where S = 4XY^2
 * Y' = lambda(S - X') - 8Y^4
 * Z' = 2YZ
 */
FIO_SFUNC void fio___p384_point_double(fio___p384_point_jacobian_s *r,
                                       const fio___p384_point_jacobian_s *p) {
  if (fio___p384_point_is_infinity(p)) {
    fio___p384_point_set_infinity(r);
    return;
  }

  fio___p384_fe_s t1, t2, t3, t4, t5, yz;

  /* Save Y*Z early to handle aliasing (r == p) */
  fio___p384_fe_mul(yz, p->y, p->z);

  /* t1 = Z^2 */
  fio___p384_fe_sqr(t1, p->z);

  /* t2 = X - Z^2 */
  fio___p384_fe_sub(t2, p->x, t1);

  /* t3 = X + Z^2 */
  fio___p384_fe_add(t3, p->x, t1);

  /* t2 = (X - Z^2)(X + Z^2) = X^2 - Z^4 */
  fio___p384_fe_mul(t2, t2, t3);

  /* t2 = 3(X^2 - Z^4) = lambda (since a = -3, this equals 3X^2 + aZ^4) */
  fio___p384_fe_add(t3, t2, t2);
  fio___p384_fe_add(t2, t3, t2);

  /* t4 = Y^2 */
  fio___p384_fe_sqr(t4, p->y);

  /* t5 = XY^2 */
  fio___p384_fe_mul(t5, p->x, t4);

  /* t5 = 4XY^2 = S */
  fio___p384_fe_add(t5, t5, t5);
  fio___p384_fe_add(t5, t5, t5);

  /* t3 = lambda^2 */
  fio___p384_fe_sqr(t3, t2);

  /* X' = lambda^2 - 2S */
  fio___p384_fe_sub(r->x, t3, t5);
  fio___p384_fe_sub(r->x, r->x, t5);

  /* t4 = Y^4 */
  fio___p384_fe_sqr(t4, t4);

  /* t4 = 8Y^4 */
  fio___p384_fe_add(t4, t4, t4);
  fio___p384_fe_add(t4, t4, t4);
  fio___p384_fe_add(t4, t4, t4);

  /* t5 = S - X' */
  fio___p384_fe_sub(t5, t5, r->x);

  /* Y' = lambda(S - X') - 8Y^4 */
  fio___p384_fe_mul(r->y, t2, t5);
  fio___p384_fe_sub(r->y, r->y, t4);

  /* Z' = 2YZ (using pre-computed value to handle aliasing) */
  fio___p384_fe_add(r->z, yz, yz);
}

/**
 * Point addition in Jacobian coordinates.
 * r = p + q where p is Jacobian and q is affine.
 *
 * Mixed addition is faster than full Jacobian addition.
 *
 * Variable time (branches on the operands): public points only; secret
 * scalars use fio___p384_point_add_mixed_ct.
 */
FIO_SFUNC void fio___p384_point_add_mixed(fio___p384_point_jacobian_s *r,
                                          const fio___p384_point_jacobian_s *p,
                                          const fio___p384_point_affine_s *q) {
  if (fio___p384_point_is_infinity(p)) {
    fio___p384_point_to_jacobian(r, q);
    return;
  }

  fio___p384_fe_s t1, t2, t3, t4, t5, t6;

  /* t1 = Z1^2 */
  fio___p384_fe_sqr(t1, p->z);

  /* t2 = Z1^3 */
  fio___p384_fe_mul(t2, t1, p->z);

  /* t3 = X2*Z1^2 */
  fio___p384_fe_mul(t3, q->x, t1);

  /* t4 = Y2*Z1^3 */
  fio___p384_fe_mul(t4, q->y, t2);

  /* t3 = X2*Z1^2 - X1 = H */
  fio___p384_fe_sub(t3, t3, p->x);

  /* t4 = Y2*Z1^3 - Y1 = R */
  fio___p384_fe_sub(t4, t4, p->y);

  /* Check if points are equal or opposite */
  if (fio___p384_fe_is_zero(t3)) {
    if (fio___p384_fe_is_zero(t4)) {
      /* Points are equal - double */
      fio___p384_point_double(r, p);
      return;
    } else {
      /* Points are opposite - result is infinity */
      fio___p384_point_set_infinity(r);
      return;
    }
  }

  /* t5 = H^2 */
  fio___p384_fe_sqr(t5, t3);

  /* t6 = H^3 */
  fio___p384_fe_mul(t6, t5, t3);

  /* t1 = X1*H^2 */
  fio___p384_fe_mul(t1, p->x, t5);

  /* t2 = Y1*H^3 (compute early to handle r == p aliasing) */
  fio___p384_fe_mul(t2, p->y, t6);

  /* Z3 = Z1*H (compute early to handle r == p aliasing) */
  fio___p384_fe_mul(r->z, p->z, t3);

  /* X3 = R^2 - H^3 - 2*X1*H^2 */
  fio___p384_fe_sqr(r->x, t4);
  fio___p384_fe_sub(r->x, r->x, t6);
  fio___p384_fe_sub(r->x, r->x, t1);
  fio___p384_fe_sub(r->x, r->x, t1);

  /* t1 = X1*H^2 - X3 */
  fio___p384_fe_sub(t1, t1, r->x);

  /* Y3 = R(X1*H^2 - X3) - Y1*H^3 */
  fio___p384_fe_mul(r->y, t4, t1);
  fio___p384_fe_sub(r->y, r->y, t2);
}

/**
 * Constant-time conditional swap of two Jacobian points.
 * swap must be exactly 0 or 1.
 */
FIO_IFUNC void fio___p384_point_cswap(fio___p384_point_jacobian_s *a,
                                      fio___p384_point_jacobian_s *b,
                                      uint64_t swap) {
  /* 0x000...0 or 0xFFF...F */
  const uint64_t mask = fio___p384_ct_opaque((uint64_t)0 - swap);
  for (int i = 0; i < 6; ++i) {
    uint64_t tmp = mask & (a->x[i] ^ b->x[i]);
    a->x[i] ^= tmp;
    b->x[i] ^= tmp;
    tmp = mask & (a->y[i] ^ b->y[i]);
    a->y[i] ^= tmp;
    b->y[i] ^= tmp;
    tmp = mask & (a->z[i] ^ b->z[i]);
    a->z[i] ^= tmp;
    b->z[i] ^= tmp;
  }
}

/**
 * Constant-time point doubling (same formula as fio___p384_point_double).
 *
 * The infinity case (Z = 0) is selected with masks, never branched on.
 */
FIO_SFUNC void fio___p384_point_double_ct(
    fio___p384_point_jacobian_s *r,
    const fio___p384_point_jacobian_s *p) {
  fio___p384_fe_s t1, t2, t3, t4, t5, yz;
  fio___p384_point_jacobian_s generic, candidate;

  fio___p384_fe_mul(yz, p->y, p->z); /* YZ (aliasing safe) */
  fio___p384_fe_sqr(t1, p->z);       /* Z^2 */
  fio___p384_fe_sub(t2, p->x, t1);   /* X - Z^2 */
  fio___p384_fe_add(t3, p->x, t1);   /* X + Z^2 */
  fio___p384_fe_mul(t2, t2, t3);     /* X^2 - Z^4 */
  fio___p384_fe_add(t3, t2, t2);     /* lambda = 3(...) */
  fio___p384_fe_add(t2, t3, t2);
  fio___p384_fe_sqr(t4, p->y);     /* Y^2 */
  fio___p384_fe_mul(t5, p->x, t4); /* XY^2 */
  fio___p384_fe_add(t5, t5, t5);   /* S = 4XY^2 */
  fio___p384_fe_add(t5, t5, t5);
  fio___p384_fe_sqr(t3, t2);            /* lambda^2 */
  fio___p384_fe_sub(generic.x, t3, t5); /* X' = lambda^2 - 2S */
  fio___p384_fe_sub(generic.x, generic.x, t5);
  fio___p384_fe_sqr(t4, t4);     /* Y^4 */
  fio___p384_fe_add(t4, t4, t4); /* 8Y^4 */
  fio___p384_fe_add(t4, t4, t4);
  fio___p384_fe_add(t4, t4, t4);
  fio___p384_fe_sub(t5, t5, generic.x); /* S - X' */
  fio___p384_fe_mul(generic.y, t2, t5); /* Y' */
  fio___p384_fe_sub(generic.y, generic.y, t4);
  fio___p384_fe_add(generic.z, yz, yz); /* Z' = 2YZ */

  /* Select infinity for an infinity input without branching on p->z. */
  const uint64_t inf = fio___p384_fe_ct_is_zero_mask(p->z) & 1;
  fio___p384_point_set_infinity(&candidate);
  *r = generic;
  fio___p384_point_cswap(r, &candidate, inf);

  fio_secure_zero(t1, sizeof(t1));
  fio_secure_zero(t2, sizeof(t2));
  fio_secure_zero(t3, sizeof(t3));
  fio_secure_zero(t4, sizeof(t4));
  fio_secure_zero(t5, sizeof(t5));
  fio_secure_zero(yz, sizeof(yz));
  fio_secure_zero(&generic, sizeof(generic));
  fio_secure_zero(&candidate, sizeof(candidate));
}

/**
 * Constant-time mixed addition r = p + q (p Jacobian, q affine, q != O).
 *
 * Computes the generic sum, the doubling and the infinity / q results
 * unconditionally and selects the right one with masks:
 * - p infinity: q
 * - H == 0 and R == 0 (p == q): 2p
 * - H == 0 and R != 0 (p == -q): infinity
 * - otherwise: the generic mixed-add result
 */
FIO_SFUNC void fio___p384_point_add_mixed_ct(
    fio___p384_point_jacobian_s *r,
    const fio___p384_point_jacobian_s *p,
    const fio___p384_point_affine_s *q) {
  fio___p384_fe_s t1, t2, t3, t4, t5, t6;
  fio___p384_point_jacobian_s generic, selected, candidate;

  fio___p384_fe_sqr(t1, p->z);            /* Z1^2 */
  fio___p384_fe_mul(t2, t1, p->z);        /* Z1^3 */
  fio___p384_fe_mul(t3, q->x, t1);        /* X2 Z1^2 */
  fio___p384_fe_mul(t4, q->y, t2);        /* Y2 Z1^3 */
  fio___p384_fe_sub(t3, t3, p->x);        /* H */
  fio___p384_fe_sub(t4, t4, p->y);        /* R */
  fio___p384_fe_sqr(t5, t3);              /* H^2 */
  fio___p384_fe_mul(t6, t5, t3);          /* H^3 */
  fio___p384_fe_mul(t1, p->x, t5);        /* X1 H^2 */
  fio___p384_fe_mul(t2, p->y, t6);        /* Y1 H^3 */
  fio___p384_fe_mul(generic.z, p->z, t3); /* Z3 = Z1 H */
  fio___p384_fe_sqr(generic.x, t4);       /* X3 = R^2 - H^3 - 2X1H^2 */
  fio___p384_fe_sub(generic.x, generic.x, t6);
  fio___p384_fe_sub(generic.x, generic.x, t1);
  fio___p384_fe_sub(generic.x, generic.x, t1);
  fio___p384_fe_sub(t1, t1, generic.x); /* X1 H^2 - X3 */
  fio___p384_fe_mul(generic.y, t4, t1); /* Y3 */
  fio___p384_fe_sub(generic.y, generic.y, t2);

  const uint64_t p_inf = fio___p384_fe_ct_is_zero_mask(p->z);
  const uint64_t h_zero = fio___p384_fe_ct_is_zero_mask(t3);
  const uint64_t r_zero = fio___p384_fe_ct_is_zero_mask(t4);
  const uint64_t equal = ~p_inf & h_zero & r_zero;
  const uint64_t opposite = ~p_inf & h_zero & ~r_zero;

  selected = generic;
  fio___p384_point_set_infinity(&candidate);
  fio___p384_point_cswap(&selected, &candidate, opposite & 1);
  fio___p384_point_double_ct(&candidate, p);
  fio___p384_point_cswap(&selected, &candidate, equal & 1);
  fio___p384_point_to_jacobian(&candidate, q);
  fio___p384_point_cswap(&selected, &candidate, p_inf & 1);
  *r = selected;

  fio_secure_zero(t1, sizeof(t1));
  fio_secure_zero(t2, sizeof(t2));
  fio_secure_zero(t3, sizeof(t3));
  fio_secure_zero(t4, sizeof(t4));
  fio_secure_zero(t5, sizeof(t5));
  fio_secure_zero(t6, sizeof(t6));
  fio_secure_zero(&generic, sizeof(generic));
  fio_secure_zero(&selected, sizeof(selected));
  fio_secure_zero(&candidate, sizeof(candidate));
}

/**
 * Scalar multiplication: r = k * P (constant-time Montgomery ladder).
 *
 * Use this for secret scalars (private keys, nonces). Ported from P-256:
 * R[0] = infinity, R[1] = P, then for every one of the 384 scalar bits (MSB
 * first, leading zeros included):
 *
 *   b = bit i of k
 *   cswap(R[0], R[1], b)
 *   D = 2 * R[0]
 *   R[1] = D + (b ? -P : P)     (equals old R[0] + old R[1])
 *   R[0] = D
 *   cswap(R[0], R[1], b)
 *
 * After the first cswap R[1] = R[0] + P (b = 0) or R[0] - P (b = 1), so the
 * ladder sum R[0] + R[1] is 2 * R[0] +/- P: one constant-time double and one
 * constant-time mixed add per bit, with the sign of P selected by masks. No
 * branch or memory index depends on k; the exceptional cases (infinity,
 * doubling) are handled by mask selection inside the point operations.
 */
FIO_SFUNC void fio___p384_point_mul(fio___p384_point_jacobian_s *r,
                                    const fio___p384_scalar_s k,
                                    const fio___p384_point_affine_s *p) {
  fio___p384_point_affine_s p_sel;
  fio___p384_fe_s p_neg_y;
  fio___p384_point_jacobian_s r0, r1, d;

  fio___p384_fe_neg(p_neg_y, p->y);
  fio___p384_fe_copy(p_sel.x, p->x);
  fio___p384_point_set_infinity(&r0);
  fio___p384_point_to_jacobian(&r1, p);

  for (int i = 383; i >= 0; --i) {
    const uint64_t b = (k[i >> 6] >> (i & 63)) & 1ULL;
    const uint64_t bmask = fio___p384_ct_opaque((uint64_t)0 - b);
    fio___p384_point_cswap(&r0, &r1, b);
    fio___p384_point_double_ct(&d, &r0);
    for (int j = 0; j < 6; ++j)
      p_sel.y[j] = fio_ct_mux64(bmask, p_neg_y[j], p->y[j]);
    fio___p384_point_add_mixed_ct(&r1, &d, &p_sel);
    r0 = d;
    fio___p384_point_cswap(&r0, &r1, b);
  }

  *r = r0;

  fio_secure_zero(&p_sel, sizeof(p_sel));
  fio_secure_zero(p_neg_y, sizeof(p_neg_y));
  fio_secure_zero(&r0, sizeof(r0));
  fio_secure_zero(&r1, sizeof(r1));
  fio_secure_zero(&d, sizeof(d));
}

/**
 * Scalar multiplication: r = k * P (variable-time double-and-add).
 *
 * NOT constant time: public scalars / points only (tests and diagnostics);
 * secret scalars must use fio___p384_point_mul.
 */
FIO_SFUNC void fio___p384_point_mul_vartime(
    fio___p384_point_jacobian_s *r,
    const fio___p384_scalar_s k,
    const fio___p384_point_affine_s *p) {
  fio___p384_point_set_infinity(r);

  /* Find the highest set bit */
  int start_bit = 383;
  while (start_bit >= 0) {
    int limb = start_bit / 64;
    int bit = start_bit % 64;
    if (k[limb] & (1ULL << bit))
      break;
    --start_bit;
  }

  if (start_bit < 0)
    return; /* k = 0 */

  /* Double-and-add from MSB to LSB */
  for (int i = start_bit; i >= 0; --i) {
    fio___p384_point_double(r, r);

    int limb = i / 64;
    int bit = i % 64;
    if (k[limb] & (1ULL << bit)) {
      fio___p384_point_add_mixed(r, r, p);
    }
  }
}

/* *****************************************************************************
Constant-Time Base Point Multiplication (signed comb, complete formulas)
***************************************************************************** */

/** Point in homogeneous coordinates (x = X/Z, y = Y/Z), infinity is (0:Y:0) */
typedef struct {
  fio___p384_fe_s x;
  fio___p384_fe_s y;
  fio___p384_fe_s z;
} fio___p384_point_homogeneous_s;

/**
 * Multiples of the base point:
 * [j][m] = 2^(192j) * (2^160 + sum(i < 5, (bit i of m ? 1 : -1) * 2^(32i))) * G
 */
static const fio___p384_point_affine_s FIO___P384_G_COMB[2][32] = {
    {
        {{0x5723A1D859E857A1ULL, 0x785FBAA4A4A5E979ULL, 0x79932AA88F61F6E1ULL,
          0x1643498866B385F0ULL, 0xFD10F657EF8B111EULL, 0x25D49DB940BF0D41ULL},
         {0xD2A32DDBA7757A32ULL, 0x8896E7BCE6B2EB96ULL, 0xFB630DD4C14A2356ULL,
          0xE2D05DA40A51BBF3ULL, 0x686033FFCE304284ULL, 0xA564F121AB6D6CF0ULL}},
        {{0xDBCAD06E378489ABULL, 0x7DDDCCEF8723C770ULL, 0xDBA68EFFDF6CB3C9ULL,
          0x599361B34B7AD998ULL, 0x7D2190119D958BC6ULL, 0xEA60DAC17D6F34CDULL},
         {0x12749DDA39EA0F39ULL, 0x7935ABE2DB5BE163ULL, 0x0689E11BC89023C3ULL,
          0x26D085D06AC5378EULL, 0x85ADE7658243BB5CULL, 0x74036354EF61E9A7ULL}},
        {{0xFA17AB0DA771AF80ULL, 0x1E1948880A75AF97ULL, 0x46BC738330BD6165ULL,
          0xF0A378CD132F31CDULL, 0x8F8FDEC85D66AC85ULL, 0x5339DE6977AE8582ULL},
         {0x8927C3EBB4E3C7ECULL, 0x0E5631C90C1D6FE0ULL, 0x47119A824EACDFB5ULL,
          0xBD6022A6252F67F8ULL, 0xD3245A80E762F543ULL, 0x5B45C2C200D07438ULL}},
        {{0xC13BA2DF1F54CED8ULL, 0x3D11B6519847D72CULL, 0x37E18DB104AEB178ULL,
          0x4FC856D9F298E50CULL, 0x9E9F2F77C840F992ULL, 0x8DAF338B0A9E5BD0ULL},
         {0x5DD61A5A48586B21ULL, 0xDA75C616D6DDCA33ULL, 0x1003864CB970CDF1ULL,
          0x843FD3F39F32D976ULL, 0x1E40D71CD2B3A06BULL, 0xD78C706824271C36ULL}},
        {{0x6B9BCBCA20583802ULL, 0x26340B1971B97F6CULL, 0xB41CC1B3582E8C31ULL,
          0x1C9BBE4B6D665097ULL, 0x13C7BD2AF4564D7CULL, 0x3108E8670873EA7CULL},
         {0xAFE165CB5E5A07BDULL, 0xE79BFBC3A9E1C766ULL, 0x6F726199718B28DCULL,
          0x9849C3796E101323ULL, 0x6593C1AB24C03185ULL, 0xE9C7C9F7CA4AA5D7ULL}},
        {{0x4FBFB2DB7E83C334ULL, 0xC5D6BA678361B3CEULL, 0xE8112733C7786B16ULL,
          0x928BC71000AB9E87ULL, 0x26D976A9AA65EE0AULL, 0x4E54D4D4F58901BAULL},
         {0xAE47206511FBC766ULL, 0xF5819F30DE8DFF4FULL, 0xEF8A88A7972396ABULL,
          0xE36B292639597A68ULL, 0x5CB66304C6E69020ULL, 0xB37CE293F42AAF9CULL}},
        {{0x288FA9011988D2E1ULL, 0x3B6BDDD16AF50D7DULL, 0xC6EBB9683FA6A765ULL,
          0x21F18A02F91E1133ULL, 0x11808FE39A21B910ULL, 0xBEAB5CAB7A61AB41ULL},
         {0x4CA1AEBBC6097B98ULL, 0xA44BD5DF80F646A2ULL, 0xEDD5C728608E5E6FULL,
          0xDE61686E98919821ULL, 0xE35BB4D0FDC781A8ULL, 0x70219682BE9EF618ULL}},
        {{0x14BF80CCF967E066ULL, 0x99435EC3A44ACE83ULL, 0xC6CC845B8767121DULL,
          0xDE51C1E1EBD1EEA9ULL, 0x09F31CE64352C5C3ULL, 0xD9AF0AF74ECC2D20ULL},
         {0x2A74054A304F3386ULL, 0x6AFF19E7226E44B2ULL, 0x32C0EE5FFC8C5002ULL,
          0x80D60D53E9F9CDF5ULL, 0x3955FFD320926FFDULL, 0x8FAECFE3A5F6C30FULL}},
        {{0x0AA30070E58D1ADCULL, 0xE87389DB6E61762AULL, 0xE9305C7BED3401F3ULL,
          0x4EDAB03763DA5863ULL, 0x380BDB298931BDEEULL, 0xF5C08107F1026475ULL},
         {0x62DEED22DD6F502CULL, 0x9A993E8BEA289535ULL, 0x1153F9523910A66EULL,
          0x429D32C84D0A0D92ULL, 0x84FBAD659781F5FFULL, 0x8C946DE44D1E63ACULL}},
        {{0x2F98DB2868F5F31FULL, 0xB00367622E814A76ULL, 0xC42B0959DDD8A17BULL,
          0x2EE320DA9B5B99D6ULL, 0x7055C9784E1C8A3BULL, 0x1122C09C6CC57935ULL},
         {0x85DA8EA99BF0507AULL, 0x7C47BA87EDBC9A41ULL, 0x95FA28986380FC35ULL,
          0xB8740D72FF1A604DULL, 0x8894ED078C76BF24ULL, 0x8EF1DA3059DCBCEAULL}},
        {{0x547C668E142266AAULL, 0x9380F6F14BECC17AULL, 0xE6A1BCB0A7E02B2FULL,
          0x882669EBF79EE6E0ULL, 0x971004DDEC0C0945ULL, 0x7BA748E90F822CDDULL},
         {0x8C2CFF889E65B5AEULL, 0xEC4382FFD0D22130ULL, 0xDCE663BC0C336216ULL,
          0xBF91A83D7E171B7DULL, 0x985DF0FFA0B59C7FULL, 0x8277946F085E6B61ULL}},
        {{0x04030BB64B95479AULL, 0x6F4FA3D2BC7C2EBEULL, 0x5A4E11CC36DFDEBAULL,
          0x15BD6A2D3CF58053ULL, 0x67017CC0454D4B90ULL, 0x026B4D5AD7E2E2CFULL},
         {0x7499517D50B5D267ULL, 0x30E64562F3B829CBULL, 0x972E2CE250F19C32ULL,
          0x1E2F4DB0B9683295ULL, 0x5480ABC144423775ULL, 0x2019A2646A0A99F9ULL}},
        {{0x9DF6E59291FA00BDULL, 0x591692DBDCC970C4ULL, 0xAD9CD87DA18023FAULL,
          0xBA7C97F4FBA40839ULL, 0x748C88EE4C405064ULL, 0x953908B781FA42ACULL},
         {0x9B809737C0963D60ULL, 0x794E62234A5F989BULL, 0x948B8DFFC233A363ULL,
          0x31604C8D6FD8499DULL, 0xAC8672003B2736F4ULL, 0xFE14912E4A5FCEC4ULL}},
        {{0x10193D4701E37CAEULL, 0xAA122B7B50CF7A82ULL, 0x1716748F2A427A04ULL,
          0xBB53B34A5766E0E3ULL, 0x14761BBCE6C6DB77ULL, 0x30F5974359759409ULL},
         {0x788BDA66CE96D69DULL, 0xEFA09E2444C2AFE9ULL, 0x07FE74BB84D5FAFEULL,
          0xEE560F57B608F080ULL, 0xAEC9DF6A485A2376ULL, 0x8B60DB08F5E9967AULL}},
        {{0xD9E8C19F04532177ULL, 0x297CB66206B01DA5ULL, 0x7CB11DACB51F6E3EULL,
          0x669BEA17B43E2C73ULL, 0xA68043ACE27ECFECULL, 0x31951D5A4A1B2302ULL},
         {0x4EE133F2BCE8F56DULL, 0x3B2CFCC54C084DA1ULL, 0x78892595F2CAFAF1ULL,
          0x415C1D01F802CC38ULL, 0xA92A8B1D852F39CDULL, 0x3B7176CF6EDB17C5ULL}},
        {{0xBB2CCEC862535D7DULL, 0x6ADCFCC86F48B834ULL, 0xF9F5CEB3575CD5F3ULL,
          0x1DE55C29CE639DCCULL, 0xA78006680B9E2C49ULL, 0x3B1B4ACAE1B13FAFULL},
         {0x3E64BC72895CDEA9ULL, 0x7B9A3ED5CFFCABA1ULL, 0x036C465C794C2909ULL,
          0xF210B8DC046E7AF9ULL, 0x01423CCC3E11EE3AULL, 0x9D07D1FE327A6CA6ULL}},
        {{0xB644A53AC923E10BULL, 0x8302C8579953BCB9ULL, 0x318C4BCE68A87B73ULL,
          0x4775D0FE35F0C934ULL, 0x61A9ABE91EF35121ULL, 0x877D3FEA60D9B0B1ULL},
         {0xB56795E60F6DABC3ULL, 0xC5A54AA32B880EE5ULL, 0x41F438DEF26CE859ULL,
          0x9F0A18CF7DD6FB09ULL, 0xC114F45162261491ULL, 0x0D5F19BD9C70BBB2ULL}},
        {{0x751A0273300A64ADULL, 0x5912E36422423730ULL, 0xB0DF72E7A0D4AA6AULL,
          0xF43AAD65E8BA8780ULL, 0xE6E71EA4A756B003ULL, 0x47E0C9D1FC3B5064ULL},
         {0x53A627901BDEA823ULL, 0x5E90EC00B1038969ULL, 0xAAEF526F46E1E174ULL,
          0x8D1E25FD08AB2D66ULL, 0x27D2E5AA41F94E58ULL, 0xC63BABD6255EB27BULL}},
        {{0x0401D551C516948EULL, 0x4477118C18A0E13EULL, 0x218A4E26DB570C5AULL,
          0xDA9800EB15FB10B7ULL, 0xC23D0716A93F2A18ULL, 0xD05456094F714B1AULL},
         {0x1EA17DDCAA90CE12ULL, 0x592DF06F8C7ECD12ULL, 0x25E619EB89A53DD3ULL,
          0xD5C4CE374282DEE3ULL, 0xF315CA997055F9B4ULL, 0x1B992C3C5ED37BC7ULL}},
        {{0xC881C2BE1DD4FD74ULL, 0x995109F878B42370ULL, 0xB90632C2B5D0E4E3ULL,
          0xB3DD5E1C24BF885EULL, 0x8EE2919EFCC39A38ULL, 0x9104E27E0AF2BA8AULL},
         {0x27E2B33EF76F649CULL, 0x60E4E3894D179B81ULL, 0xA1152ED646B5256FULL,
          0xFC971AE2268D0274ULL, 0x6DA61A6F08E9AAA3ULL, 0xB7AC0E71C62E6442ULL}},
        {{0x3AA65029F5A1681FULL, 0xC6A96A67AA58C803ULL, 0xA334978BCC755968ULL,
          0x5F4CDBE6027C407FULL, 0xAA89663BD8A7F5DBULL, 0x5E68A1332CE09662ULL},
         {0x57E9AF9ADA2927EDULL, 0x2C050DBB11E6F596ULL, 0x86FB6AE386C5A9F8ULL,
          0xED3767071BA2663EULL, 0xC10E707D23F8BEEDULL, 0x5911C9478AC5CF1FULL}},
        {{0xD4D76100A95D6735ULL, 0xFB40EB9970A0BF52ULL, 0xA6F42D2925BED068ULL,
          0x5B58E19C59DB2492ULL, 0xEC31463B07806DF8ULL, 0x6937E9BB33470A52ULL},
         {0xA2D6B7FD44D18B24ULL, 0xE3FAD5242AA90125ULL, 0x2435D6A2F473FA58ULL,
          0xF39AD212944200B8ULL, 0xCF452BBCECDF366DULL, 0x08C4D22153508DE4ULL}},
        {{0x771A57CDB9749E98ULL, 0xDC21B21104885102ULL, 0xA93207037F966CC5ULL,
          0x2351C0F5F3E0A1E0ULL, 0x6F7430858F62589BULL, 0xAA5A59DB69A89129ULL},
         {0x35347590D3BB7675ULL, 0xDCAA914F492869C3ULL, 0x7E64FC59D24E4DA0ULL,
          0x3627E7754376C7E6ULL, 0xCD08847228F0503EULL, 0x869A4327843A16F0ULL}},
        {{0x3F4B0A010A9427BBULL, 0xE03F38AA16C62819ULL, 0x7223E7756766F5A0ULL,
          0x2C60661937E614E5ULL, 0x5AC5D3368FA3ABBFULL, 0x93D4480476E085E0ULL},
         {0x1590203DCDA8A80DULL, 0xC07DA4CF12E95816ULL, 0x86AA85167DB43874ULL,
          0x6B103041DEEAE615ULL, 0x6D8B2019987A2EC5ULL, 0x5EFEEDF66CDCA436ULL}},
        {{0x0B301990E1622633ULL, 0x122A09F95780A5F1ULL, 0x82857C13CE2449A5ULL,
          0x58F67739FD1860E6ULL, 0xB187DA891E1B778DULL, 0x6BCAEA84EBBD4B61ULL},
         {0x77DF2AA4C6DA64E5ULL, 0x97843C4D36BAF3CBULL, 0x6A8E76BF91080873ULL,
          0x28188B08C631F4E5ULL, 0x49F04AF1DF52296CULL, 0x9F3C881E63A0AD41ULL}},
        {{0x3D57C3E40E741CDCULL, 0x418DA246B3A1DC73ULL, 0x843B386A398ADFF4ULL,
          0xC2BABCB2605128A8ULL, 0x36672D5D84628051ULL, 0x6665C0CAA48C5259ULL},
         {0xE9E997F3AF5C91B4ULL, 0x5ED493E9023BC610ULL, 0x3AF7CD80918D4005ULL,
          0x78F534E1BF77B80BULL, 0x24FA0467E703F945ULL, 0xBEACE9465275EEC8ULL}},
        {{0x22C9EDE92534839EULL, 0x83B2CDA796E52682ULL, 0x66D27F4709AE353DULL,
          0xE31E7ADB00E5724CULL, 0x612B14119530971DULL, 0x5060DFF3582A419FULL},
         {0xDEE8047DC9D70203ULL, 0xEF2DDE1B5692DF91ULL, 0x3865ABB3FEB9C4EFULL,
          0xD2B8CE631B75BE16ULL, 0x83C80293933714ADULL, 0x08B1F43A09C1EDBCULL}},
        {{0xEFF488F4691E9B17ULL, 0x7D8BD82406CE062FULL, 0xE0F723B33BF38D70ULL,
          0xCC86891571232801ULL, 0x3DFA64E0360AD461ULL, 0x1155F7B329538676ULL},
         {0x8F7CDEEDA393E71CULL, 0x1F0F0FAD7C414369ULL, 0x78B9B382F4964E2EULL,
          0xC76D58A8920792CBULL, 0x2DBB9D7B6E6E62A4ULL, 0x990BCCC5A7ED9369ULL}},
        {{0x05D881A85EAC7F71ULL, 0xA03BAA768C69D1EFULL, 0xC7F0BB4E32659CB7ULL,
          0xDD3919876E44EF5EULL, 0x7DF733A24CC7A6BBULL, 0x4398F7E548D37BD8ULL},
         {0xC05082BEB6FA891AULL, 0xD1D0EC0B79880FCEULL, 0x89AD3465DBC39626ULL,
          0xEF3B100E8953FEA9ULL, 0xF1212F65CB1881FEULL, 0x7035A728AB59E8F4ULL}},
        {{0x2D3FE1F01752D1AEULL, 0x32B6B189538E05C9ULL, 0x1CF20ED9C8B764AEULL,
          0xBD8852C3BBFE676DULL, 0xFFA5654712F87E07ULL, 0xD5B2A2241F55E850ULL},
         {0xE40EF62DC4E95A1EULL, 0x327B835957041876ULL, 0xD2DBBDFA7982C23DULL,
          0x8F5F787E0E25BA12ULL, 0xE505915AC8C1DE98ULL, 0xED4E09FB2D5C3B58ULL}},
        {{0x5C7DDA6381874790ULL, 0x15ABA4C3016A6C10ULL, 0x15266DAE67051D1BULL,
          0x22835AE2DE566B32ULL, 0xCF48A3EE2538C1B6ULL, 0xDFE391A13200B34EULL},
         {0x317514BC2FA8D24CULL, 0x5986E2D43B0A2D12ULL, 0x69E643DDFC17307CULL,
          0xBEE19427979B024DULL, 0x323569C2469B9957ULL, 0x199C59DE1B1C9921ULL}},
        {{0x73119F1A9EEA3770ULL, 0x175581578214880AULL, 0xA7A1C32801894B68ULL,
          0x74BB487AA80AB30AULL, 0x67364205EBB5B70FULL, 0x50362E4854C38132ULL},
         {0x138E08842301C5B9ULL, 0x8428F474E8E9D33DULL, 0xADB264950FDCDD02ULL,
          0x15337809EF67CB99ULL, 0x3536BF6FEF68B83AULL, 0xC9D50BBE80EC1CA1ULL}},
    },
    {
        {{0x09BFE2078D613445ULL, 0x35856083E300AF07ULL, 0x766E655C9FEE3FCDULL,
          0x8E640E3354FF1AC3ULL, 0x27D12B9B4320B562ULL, 0x25FF287120AA9A1AULL},
         {0x1038C187DB46282CULL, 0x377EDEA6CCB7B00BULL, 0xEE47775B0BC50E40ULL,
          0xA16AE029F6A0E753ULL, 0x2066E0C14602C954ULL, 0xDB220AA2AB056D8CULL}},
        {{0xA29CA2C165CE9474ULL, 0x5C10A914861FC805ULL, 0x45D4FE3716D0D216ULL,
          0xFAB81D37B41A2BA8ULL, 0x6A6934E3B88C1502ULL, 0xEFA2F6CBDAA1963DULL},
         {0x4A4C52886A683601ULL, 0xC233FCE5874A0C8BULL, 0xC6D50F1F632A920CULL,
          0xB4C7DC12C43761EDULL, 0x2A0F60D8083EA8F5ULL, 0x702FCBF8569C3AB0ULL}},
        {{0xADAD5C4EB7333CBCULL, 0xA5A653374441624AULL, 0x1D757C041D116A1CULL,
          0xC576036F6087ECD3ULL, 0x666374F0E8AC7DF8ULL, 0xF09E09E633480019ULL},
         {0x09CE17383FF73AF4ULL, 0xE6064B1118558E70ULL, 0x41632DB3405CFA57ULL,
          0x7FDB92B9426D8952ULL, 0x6CD43E48EF9CCDADULL, 0x7EA550793D7DF22CULL}},
        {{0x27E91C0DD748F08EULL, 0xD4231BFE7D2F657BULL, 0x00BA09C683585722ULL,
          0xE070B3755C20E671ULL, 0x083E49D4393BFEA6ULL, 0x8270920DA04CD33DULL},
         {0x7EFB7320C239AE44ULL, 0x76C61F29D5D0C889ULL, 0x2DBB06E25055A844ULL,
          0xEE4A882822DFDC0CULL, 0xF484B35B0D75E4CAULL, 0x8C0008FF803FC155ULL}},
        {{0x554DAF4E621CC4BEULL, 0xC74CB662F1AB946EULL, 0x3D77255252065D6DULL,
          0x3F302B29D6043D47ULL, 0x9BC0A394D577F5F6ULL, 0x4A365DCCF0147C3FULL},
         {0x896B91177B1704F4ULL, 0x63143DFDC2CDB912ULL, 0x047171E632082AC0ULL,
          0x6D6E1132F1E41474ULL, 0xCA673B537E817470ULL, 0x6944370869D1FC19ULL}},
        {{0xD0D2E4B4F53B168FULL, 0xB234FB40E6D92C0AULL, 0xD4C14B96364A8E3EULL,
          0x9017B40101A83F0CULL, 0xCB698EC0D5D9FC86ULL, 0xF45261841C83014BULL},
         {0x755E23A351899B29ULL, 0x91DE74CED6F4306FULL, 0xF68EE3A0F84D404BULL,
          0x302CC10DB110D5C2ULL, 0x4805E9828D2AD5A1ULL, 0xAAC324CB62C0C57FULL}},
        {{0xCA69FBA1FCDF0676ULL, 0xFCB27029E346039AULL, 0xCD44BE94E5FFC86CULL,
          0x9E19E6EAC1979D1FULL, 0xD17123D6060557C1ULL, 0xBC1E5E86AF334D7CULL},
         {0xEB08071BB440BD5FULL, 0x3DBE5B26194DFD9CULL, 0x55204AD4A259974DULL,
          0x0BE40AA0B488E403ULL, 0xBE7A6F7536208911ULL, 0xA67F4ADBA82C619CULL}},
        {{0x1BD01683373B027CULL, 0xAC84842934AFC3D5ULL, 0x8AE8D8CEBFE5CF93ULL,
          0xE65F9FF40751A4E0ULL, 0x8E6EBBF33C1DF8E4ULL, 0x0FEDDDF420A52D0BULL},
         {0x8E33E3B8E5C7C6BFULL, 0x6BD7E94E7C4F2F10ULL, 0xBD0BF783FEB4F4A3ULL,
          0x15AE135A4176A691ULL, 0xD2E13D58339EF7CCULL, 0xAE79274A32179E24ULL}},
        {{0x0E1F9A5C56F4A3E3ULL, 0xA46D0124B480E2F5ULL, 0x564B9689EC02E51FULL,
          0xAB430B52B051B32FULL, 0x62F34486869E8A8EULL, 0x8B3844DAB0DA8B4AULL},
         {0xFA0D3969601688DEULL, 0x285B4AE1074A8E2DULL, 0x8C5454FF6ADDB1E0ULL,
          0x298BC25709353FB4ULL, 0x9A1C462E77907EBEULL, 0xEF3EECDD1D70816BULL}},
        {{0xE92896EEE6C59F61ULL, 0x0902231763012ECAULL, 0xF5568F82B9125204ULL,
          0xDF412BCC41ED077FULL, 0xC0E3C7FF100AC2C6ULL, 0xF8FE99EB4F92BDC3ULL},
         {0xC089CCACA32273A5ULL, 0x2786E274D482359AULL, 0x5DB4C781090F5FACULL,
          0xAD778A2178625F96ULL, 0x381C79B4C36C159EULL, 0xA18096444B099DD5ULL}},
        {{0xAF9ED37FFA1E659FULL, 0x17F904E52DA7CC42ULL, 0xF51F1F343DB3FD4FULL,
          0xB5B760877446A2E9ULL, 0x6671EBAA02201547ULL, 0x7D44354886FD0ED0ULL},
         {0xC92D2B8ABA7C7A7DULL, 0x255485FBBFEF8D3EULL, 0x33BAE4BE22392155ULL,
          0x2439785C1788C3A1ULL, 0xA5C96619892D3141ULL, 0x46E6BD04C10C6E3FULL}},
        {{0x75338732CA927EEDULL, 0xFBA5F9DE08EEB38EULL, 0xD86CAB3124065ED4ULL,
          0x7F82C3836FFA9E3CULL, 0x39D85B4E7B78995BULL, 0x6FB92E4FDCC908F0ULL},
         {0x627979644E31C68BULL, 0xE8C7BCEEFC98BAD3ULL, 0xCC7769CB75B35D5AULL,
          0xB6880BF961FFDE5BULL, 0xE2B1D0BFF9E147A1ULL, 0xFBAFA320B8B685D2ULL}},
        {{0x6F8C366CF3F71688ULL, 0x4CAD38F74EA7D072ULL, 0xC09B9855C5363A1DULL,
          0xA29233E7434706BCULL, 0x4549FB250BD3B5FBULL, 0x8D6AA3B5305CC931ULL},
         {0x1F7073781C110A10ULL, 0x7C1B6B54C65AEF96ULL, 0x28C2E869257BF9E7ULL,
          0x892C2B4C0D1988F9ULL, 0x8B162D144E0F55BDULL, 0x69FA44ACD39AD4EFULL}},
        {{0xE3A80231657FF611ULL, 0xFE166E58AFD67464ULL, 0x36877CB997840009ULL,
          0x91EC1BD754904E61ULL, 0x49FE485A9A788037ULL, 0x5C6AAD215EF4535AULL},
         {0xDBFCBD02541219FAULL, 0x8AD72ADD5C13D24BULL, 0x0F29D0F664D68CA6ULL,
          0x6A8D8556617A045AULL, 0xA3DE59B95444D858ULL, 0x75376D00047CB9F7ULL}},
        {{0x5008E4DBB2FC0534ULL, 0x536278F1C5975EEAULL, 0x0E150D84FFB9D3C3ULL,
          0xDCF8114A0246D8CFULL, 0xAAFA9A6585E871E8ULL, 0x0456DF28A9D94423ULL},
         {0xABC9A789C0F93710ULL, 0xE4131E1C8EFB1FD3ULL, 0xE4034F5006956E97ULL,
          0x3F63FDD878F212C0ULL, 0xC94762E0C565032BULL, 0xFFE47B33B1C26016ULL}},
        {{0xB14C0FE0AEB022B0ULL, 0xE05E027B3385BD28ULL, 0x74A9C5D15D09EF25ULL,
          0xBDE8F0553FE5EDACULL, 0x2379A336E0636958ULL, 0xFD304262E4D12C9EULL},
         {0x0DCD9514E629597BULL, 0x37E4E2B3EAFCB16DULL, 0xC65D3177D4EBC2E7ULL,
          0x395D16F3951E5BADULL, 0x698A1B8AF59472ADULL, 0xB6CC60CB1023B21AULL}},
        {{0xB8EE11F5D66C3F58ULL, 0x8D59C7865541A8EBULL, 0x03B3FB013E78EF6AULL,
          0xD50A1C9808E9716EULL, 0x1E76BB2E68F2DDF9ULL, 0x93BE8AF25CCE8FE6ULL},
         {0x7F0574D13B8A8405ULL, 0x056675646E5AD449ULL, 0x316BE64CA6289BE4ULL,
          0xC3B5E48E6310F7D2ULL, 0x213AB441BA366904ULL, 0xEF5676E4785D7623ULL}},
        {{0x8719B294FBCCE3FAULL, 0x1D349D242C33BFDCULL, 0x2C3A8F932B32D337ULL,
          0x34CD6AABBB912A2DULL, 0x1F255D10ED8DB09DULL, 0x09DC22816A3FD6E4ULL},
         {0xE6F7A68FD5827857ULL, 0xA9C1F2F120B62A20ULL, 0x62D0DD8B0DFC8328ULL,
          0x2F6D2F89E03851B7ULL, 0x3567266E78B5A868ULL, 0xA0D7322205BF00AAULL}},
        {{0x4D96D76CE487C983ULL, 0xC2BFACD8AB445FF4ULL, 0x7AFB9F4692C4AF2BULL,
          0x9757D65B52F9CB3BULL, 0xBBA968AD77D9CFBFULL, 0x49CCB4A66CE33C3BULL},
         {0x326AAC9D574B9063ULL, 0x57A46188D99676BFULL, 0xA9DF28D229218E41ULL,
          0x85610B2958C7D2F3ULL, 0xBF3EEF977DE1EAB4ULL, 0x61F1AE6F569628B3ULL}},
        {{0x3532BE3061E3AE24ULL, 0x1210FA0D2CCEDEC3ULL, 0xA7CDE7E4D37CB4D9ULL,
          0x50EC48B1BE76EE9CULL, 0x872C628A1B140FFDULL, 0x4BEA5D05E36C9124ULL},
         {0x58F5BDE1230F5271ULL, 0x12E77926C9E5B399ULL, 0x749AFB98271F8320ULL,
          0x156CF3324740B4FAULL, 0x5BA83E6037D031E6ULL, 0xADE940BA5D99C76EULL}},
        {{0xEDD1C6C40578A458ULL, 0xA6E15AC7AD33BACFULL, 0x0B3598FDA45CFD14ULL,
          0x824560ED00A94FEDULL, 0xECABD56385E3C820ULL, 0x6B150F9E53CB3977ULL},
         {0xCABC29548D9ABEA1ULL, 0xFE9E6C6990C7398CULL, 0x6DA691ED9DF2F6B4ULL,
          0xEAB87F3B708836E0ULL, 0xFC16C692B6DF274BULL, 0x18978120667AE098ULL}},
        {{0x8591B01ABEFCC26AULL, 0x88E31160BF95E75BULL, 0x14395D9601680320ULL,
          0x7A435BAC7B1B4E80ULL, 0xF19DFCD6288BB99FULL, 0x1FB7DE441E05253AULL},
         {0xD26F1A448EDD41F9ULL, 0xB4A8C0DF320FEFF8ULL, 0x4DB2626D949B8D3EULL,
          0xE8180518CE078BF4ULL, 0xC5D8DB2B2451E77DULL, 0xFC69954C2DD5AC78ULL}},
        {{0xA014364B9B44248DULL, 0x69BFB9A98D2CCD11ULL, 0x136F72E1EF57DDBDULL,
          0x0C320C4155CB046AULL, 0x6786A0D1A7921D1DULL, 0x8CAA390CE7CFADAFULL},
         {0x1221D454BBEFEED1ULL, 0x2EDDDEC4FA143993ULL, 0xAA1D5089A1D88186ULL,
          0x906BCDE451AA662CULL, 0x6D2E72B904972853ULL, 0x6CFFF641167E051BULL}},
        {{0x7F028F8ECBE223F6ULL, 0xB70BC9586EC69290ULL, 0x0D7DD47773F23851ULL,
          0x6D533209A7810E9EULL, 0x6AFEACB390CCDE48ULL, 0x8FA0D4EB3DAA6EDDULL},
         {0xBB248800AAB9A299ULL, 0x180D300908399982ULL, 0x44A8B5D6D4888CA9ULL,
          0x627EBFD76C8A1F72ULL, 0x1DA1DB79F6BA5DCBULL, 0x54DFEBEDCB71C82EULL}},
        {{0xA33E01CE0567F152ULL, 0x6B1675B00C5372E4ULL, 0x27F03F8606081B2CULL,
          0x77FB0C686AA86723ULL, 0xE2C823319EF1D7D9ULL, 0xE3A5C0DE126F6ECCULL},
         {0x061BA8A10D387DEAULL, 0xFDCADDF48002A4EFULL, 0x63D9398DCACF7320ULL,
          0xE2EAD18E6921E1F8ULL, 0x7D4AF2D331135A7DULL, 0x89048292527B9C2DULL}},
        {{0xD2072866DB6B90ECULL, 0xE74F880165D747C3ULL, 0x07C058B24EB9BD06ULL,
          0xB3D0803FC2793D83ULL, 0x79EAE11A80795C73ULL, 0x6476B8FE8C9FDCEEULL},
         {0xC30F000E908D2CE3ULL, 0x05B87B70A56FF4F6ULL, 0xECB9C9B045CE6F39ULL,
          0x6C1A5F7A68635FE8ULL, 0x3E2E0CD929C463BDULL, 0xAF3AEEDE817B4F50ULL}},
        {{0xC633801D77EB0A61ULL, 0x09E92DA97ABD6244ULL, 0x79568B4913167DDCULL,
          0x04A2F681CF4F5C90ULL, 0x8B7599EB6DFECEE0ULL, 0x884EF41E26D7D3DFULL},
         {0x286AB97081073393ULL, 0x31F4B063528A1786ULL, 0x86C1E1B63C108AA3ULL,
          0xADFBAF3F4681FFE1ULL, 0xDDE6FFA8F3296C32ULL, 0xE72A507346E358FEULL}},
        {{0x3C61B207BB337FBEULL, 0x5873F7CFA1429CF3ULL, 0x11DD6990E9A989EEULL,
          0x10D3044FD1CDA10BULL, 0x86ECC4EDFCBA9032ULL, 0xFB84FCBE754858FDULL},
         {0x8DBF94A5DE564AD4ULL, 0x5A09711E3F29439BULL, 0xE455A8628E918F0FULL,
          0x492DE468B80AF522ULL, 0xAF6B4A75ED380511ULL, 0xD1A58879108F2762ULL}},
        {{0x97086CE2E0D351E0ULL, 0xEBF57B751C228C1EULL, 0x16FACDDC82579C45ULL,
          0xD452F9289448C824ULL, 0xBFA20DA3CDD2A77DULL, 0xDF044C0C67FD5526ULL},
         {0x7A18FE3C40909BAFULL, 0x9642A799184B1D77ULL, 0x43990A9A0B6D6AF6ULL,
          0x45A11A3A105012E2ULL, 0x4515C97AFC804FECULL, 0x96D36047962B3E91ULL}},
        {{0x05F5E9615260D37CULL, 0x150BA6F4640A10C8ULL, 0x5B9B6E459B07F6E9ULL,
          0x1C7E9016AD3BDF07ULL, 0x3EF6033F7D64850AULL, 0x468CC3161FF782D9ULL},
         {0x022EF9E4DAFB7D62ULL, 0x46F914C2B33BE2AFULL, 0x1E706770DB343CC6ULL,
          0x7A1B47D827944EF1ULL, 0x8EC3126B655F3C53ULL, 0x81BE94D52DB30DCBULL}},
        {{0x19126C538C5FFA99ULL, 0xE344C2E5778A555CULL, 0x4A885E6A30E49545ULL,
          0xE117566BF9D1102DULL, 0xAF2A47B1A07861E4ULL, 0x15A69CBF5644DDD9ULL},
         {0xBEB76797B9B360B2ULL, 0xB052BBEF8E86E536ULL, 0x06C04A0EF6128545ULL,
          0x943220F1BBF6DD93ULL, 0xA21EAFED70FFA375ULL, 0x2C71798218342EC9ULL}},
        {{0xA473A3637A2894C3ULL, 0xE4DB0FB8E0895307ULL, 0x399496271E8DA724ULL,
          0xB8528A7B46C7612EULL, 0xE84966B13C2330E5ULL, 0x950AAD21C7B62A21ULL},
         {0x35DB596A41589642ULL, 0xA093276683C29482ULL, 0xC4A4BC4CD45D1151ULL,
          0xB99B8AAC88F40FE5ULL, 0xE2801938AFA68334ULL, 0x535B337C3CB66955ULL}},
    },
};

/**
 * Constant-time doubling, r = 2p. Complete: valid for every point, including
 * infinity (Renes-Costello-Batina 2016, algorithm 6, a = -3).
 */
FIO_SFUNC void fio___p384_point_double_complete(
    fio___p384_point_homogeneous_s *r,
    const fio___p384_point_homogeneous_s *p) {
  fio___p384_fe_s t0, t1, t2, t3, x, y, z;

  fio___p384_fe_sqr(t0, p->x);
  fio___p384_fe_sqr(t1, p->y);
  fio___p384_fe_sqr(t2, p->z);
  fio___p384_fe_mul(t3, p->x, p->y);
  fio___p384_fe_add(t3, t3, t3); /* 2XY */
  fio___p384_fe_mul(z, p->x, p->z);
  fio___p384_fe_add(z, z, z); /* 2XZ */
  fio___p384_fe_mul(y, FIO___P384_B, t2);
  fio___p384_fe_sub(y, y, z);
  fio___p384_fe_add(x, y, y);
  fio___p384_fe_add(y, x, y); /* 3(bZ^2 - 2XZ) */
  fio___p384_fe_sub(x, t1, y);
  fio___p384_fe_add(y, t1, y);
  fio___p384_fe_mul(y, x, y);
  fio___p384_fe_mul(x, x, t3);
  fio___p384_fe_add(t3, t2, t2);
  fio___p384_fe_add(t2, t2, t3); /* 3Z^2 */
  fio___p384_fe_mul(z, FIO___P384_B, z);
  fio___p384_fe_sub(z, z, t2);
  fio___p384_fe_sub(z, z, t0);
  fio___p384_fe_add(t3, z, z);
  fio___p384_fe_add(z, z, t3); /* 3(2bXZ - 3Z^2 - X^2) */
  fio___p384_fe_add(t3, t0, t0);
  fio___p384_fe_add(t0, t3, t0);
  fio___p384_fe_sub(t0, t0, t2); /* 3X^2 - 3Z^2 */
  fio___p384_fe_mul(t0, t0, z);
  fio___p384_fe_add(y, y, t0);
  fio___p384_fe_mul(t0, p->y, p->z);
  fio___p384_fe_add(t0, t0, t0); /* 2YZ */
  fio___p384_fe_mul(z, t0, z);
  fio___p384_fe_sub(r->x, x, z);
  fio___p384_fe_copy(r->y, y);
  fio___p384_fe_mul(z, t0, t1);
  fio___p384_fe_add(z, z, z);
  fio___p384_fe_add(r->z, z, z); /* 8Y^3 Z */

  fio_secure_zero(t0, sizeof(t0));
  fio_secure_zero(t1, sizeof(t1));
  fio_secure_zero(t2, sizeof(t2));
  fio_secure_zero(t3, sizeof(t3));
  fio_secure_zero(x, sizeof(x));
  fio_secure_zero(y, sizeof(y));
  fio_secure_zero(z, sizeof(z));
}

/**
 * Constant-time mixed addition, r = p + q. Complete: valid for every p
 * (infinity, q and -q included) and every affine q, with no special cases
 * (Renes-Costello-Batina 2016, algorithm 5, a = -3).
 */
FIO_SFUNC void fio___p384_point_add_mixed_complete(
    fio___p384_point_homogeneous_s *r,
    const fio___p384_point_homogeneous_s *p,
    const fio___p384_point_affine_s *q) {
  fio___p384_fe_s t0, t1, t2, t3, t4, x, y, z;

  fio___p384_fe_mul(t0, p->x, q->x);
  fio___p384_fe_mul(t1, p->y, q->y);
  fio___p384_fe_add(t3, q->x, q->y);
  fio___p384_fe_add(t4, p->x, p->y);
  fio___p384_fe_mul(t3, t3, t4);
  fio___p384_fe_add(t4, t0, t1);
  fio___p384_fe_sub(t3, t3, t4); /* X1 Y2 + X2 Y1 */
  fio___p384_fe_mul(t4, q->y, p->z);
  fio___p384_fe_add(t4, t4, p->y); /* Y2 Z1 + Y1 */
  fio___p384_fe_mul(y, q->x, p->z);
  fio___p384_fe_add(y, y, p->x); /* X2 Z1 + X1 */
  fio___p384_fe_mul(z, FIO___P384_B, p->z);
  fio___p384_fe_sub(x, y, z);
  fio___p384_fe_add(z, x, x);
  fio___p384_fe_add(x, x, z);
  fio___p384_fe_sub(z, t1, x);
  fio___p384_fe_add(x, t1, x);
  fio___p384_fe_mul(y, FIO___P384_B, y);
  fio___p384_fe_add(t1, p->z, p->z);
  fio___p384_fe_add(t2, t1, p->z); /* 3 Z1 */
  fio___p384_fe_sub(y, y, t2);
  fio___p384_fe_sub(y, y, t0);
  fio___p384_fe_add(t1, y, y);
  fio___p384_fe_add(y, t1, y);
  fio___p384_fe_add(t1, t0, t0);
  fio___p384_fe_add(t0, t1, t0);
  fio___p384_fe_sub(t0, t0, t2); /* 3 X1 X2 - 3 Z1 */
  fio___p384_fe_mul(t1, t4, y);
  fio___p384_fe_mul(t2, t0, y);
  fio___p384_fe_mul(y, x, z);
  fio___p384_fe_add(r->y, y, t2);
  fio___p384_fe_mul(x, t3, x);
  fio___p384_fe_sub(r->x, x, t1);
  fio___p384_fe_mul(z, t4, z);
  fio___p384_fe_mul(t1, t3, t0);
  fio___p384_fe_add(r->z, z, t1);

  fio_secure_zero(t0, sizeof(t0));
  fio_secure_zero(t1, sizeof(t1));
  fio_secure_zero(t2, sizeof(t2));
  fio_secure_zero(t3, sizeof(t3));
  fio_secure_zero(t4, sizeof(t4));
  fio_secure_zero(x, sizeof(x));
  fio_secure_zero(y, sizeof(y));
  fio_secure_zero(z, sizeof(z));
}

/**
 * Recodes k (0 <= k <= n) for the comb, constant-time.
 *
 * With k' = k (k odd) or n - k (k even), k' is odd and equals
 * sum(i < 384, (bit i of d ? 1 : -1) * 2^i) for d = (k' >> 1) | 2^383, so no
 * comb digit is ever zero. Returns 1 if k' = n - k (negate the result).
 */
FIO_SFUNC uint64_t fio___p384_comb_recode(uint64_t d[6],
                                          const fio___p384_scalar_s k) {
  const uint64_t even = (k[0] & 1) ^ 1;
  const uint64_t mask = fio___p384_ct_opaque((uint64_t)0 - even);
  uint64_t t[6], borrow = 0;
  for (int i = 0; i < 6; ++i)
    t[i] = fio_math_subc64(FIO___P384_N[i], k[i], borrow, &borrow);
  for (int i = 0; i < 6; ++i)
    t[i] = fio_ct_mux64(mask, t[i], k[i]);
  for (int i = 0; i < 5; ++i)
    d[i] = (t[i] >> 1) | (t[i + 1] << 63);
  d[5] = (t[5] >> 1) | (1ULL << 63);
  fio_secure_zero(t, sizeof(t));
  return even;
}

/**
 * Collects the comb digit of block j (0..1) at column c (0..31), constant-time.
 * Returns the table index and sets `neg` to 1 if the entry must be negated.
 */
FIO_IFUNC uint64_t fio___p384_comb_digit(uint64_t *neg,
                                         const uint64_t d[6],
                                         size_t j,
                                         size_t c) {
  uint64_t v = 0;
  for (size_t i = 0; i < 6; ++i) {
    const size_t bit = (((j * 6) + i) << 5) + c;
    v |= ((d[bit >> 6] >> (bit & 63)) & 1) << i;
  }
  *neg = (v >> 5) ^ 1;
  return (v ^ ((uint64_t)0 - *neg)) & 31; /* negative: complement the index */
}

/**
 * Base point multiplication: r = k * G, 0 <= k <= n (constant-time).
 *
 * Use this for secret scalars. Signed comb: 32 columns, two table points each.
 * Every lookup reads the whole block and selects with masks, and the complete
 * formulas have no exceptional cases, so no branch or address depends on k.
 */
FIO_SFUNC void fio___p384_point_mul_base(fio___p384_point_jacobian_s *r,
                                         const fio___p384_scalar_s k) {
  uint64_t d[6];
  fio___p384_point_homogeneous_s acc;
  fio___p384_point_affine_s q;
  fio___p384_fe_s neg_y;
  const uint64_t flip = fio___p384_comb_recode(d, k);

  fio___p384_fe_zero(acc.x);
  fio___p384_fe_one(acc.y);
  fio___p384_fe_zero(acc.z);

  for (size_t c = 32; c--;) {
    if (c != 31)
      fio___p384_point_double_complete(&acc, &acc);
    for (size_t j = 0; j < 2; ++j) {
      uint64_t neg;
      const uint64_t index = fio___p384_comb_digit(&neg, d, j, c);
      FIO_MEMSET(&q, 0, sizeof(q));
      for (uint64_t m = 0; m < 32; ++m) {
        const fio___p384_point_affine_s *e = FIO___P384_G_COMB[j] + m;
        const uint64_t mask = fio___p384_ct_opaque(
            (uint64_t)0 - (uint64_t)fio_ct_false(m ^ index));
        for (int i = 0; i < 6; ++i) {
          q.x[i] |= e->x[i] & mask;
          q.y[i] |= e->y[i] & mask;
        }
      }
      const uint64_t nmask = fio___p384_ct_opaque((uint64_t)0 - (neg ^ flip));
      fio___p384_fe_neg(neg_y, q.y);
      for (int i = 0; i < 6; ++i)
        q.y[i] = fio_ct_mux64(nmask, neg_y[i], q.y[i]);
      fio___p384_point_add_mixed_complete(&acc, &acc, &q);
    }
  }

  /* (X:Y:Z) homogeneous is (XZ : YZ^2 : Z) Jacobian, infinity keeps Z = 0 */
  fio___p384_fe_mul(r->x, acc.x, acc.z);
  fio___p384_fe_sqr(neg_y, acc.z);
  fio___p384_fe_mul(r->y, acc.y, neg_y);
  fio___p384_fe_copy(r->z, acc.z);

  fio_secure_zero(d, sizeof(d));
  fio_secure_zero(&acc, sizeof(acc));
  fio_secure_zero(&q, sizeof(q));
  fio_secure_zero(neg_y, sizeof(neg_y));
}

/* *****************************************************************************
Variable-Time Double Scalar Multiplication (public values only)
***************************************************************************** */

/** Jacobian addition: r = p + q (variable time: public points only). */
FIO_SFUNC void fio___p384_point_add(fio___p384_point_jacobian_s *r,
                                    const fio___p384_point_jacobian_s *p,
                                    const fio___p384_point_jacobian_s *q) {
  if (fio___p384_point_is_infinity(p)) {
    *r = *q;
    return;
  }
  if (fio___p384_point_is_infinity(q)) {
    *r = *p;
    return;
  }

  fio___p384_fe_s z1z1, z2z2, u1, s1, h, rr, hh, hhh, v, z;
  fio___p384_fe_sqr(z1z1, p->z);
  fio___p384_fe_sqr(z2z2, q->z);
  fio___p384_fe_mul(u1, p->x, z2z2);
  fio___p384_fe_mul(h, q->x, z1z1);
  fio___p384_fe_sub(h, h, u1); /* H = X2 Z1^2 - X1 Z2^2 */
  fio___p384_fe_mul(s1, p->y, z2z2);
  fio___p384_fe_mul(s1, s1, q->z);
  fio___p384_fe_mul(rr, q->y, z1z1);
  fio___p384_fe_mul(rr, rr, p->z);
  fio___p384_fe_sub(rr, rr, s1); /* R = Y2 Z1^3 - Y1 Z2^3 */

  if (fio___p384_fe_is_zero(h)) {
    if (fio___p384_fe_is_zero(rr))
      fio___p384_point_double(r, p);
    else
      fio___p384_point_set_infinity(r);
    return;
  }

  fio___p384_fe_sqr(hh, h);
  fio___p384_fe_mul(hhh, hh, h);
  fio___p384_fe_mul(v, u1, hh);
  fio___p384_fe_mul(z, p->z, q->z);
  fio___p384_fe_mul(r->z, z, h);
  fio___p384_fe_sqr(r->x, rr); /* X3 = R^2 - H^3 - 2V */
  fio___p384_fe_sub(r->x, r->x, hhh);
  fio___p384_fe_sub(r->x, r->x, v);
  fio___p384_fe_sub(r->x, r->x, v);
  fio___p384_fe_sub(v, v, r->x); /* Y3 = R(V - X3) - S1 H^3 */
  fio___p384_fe_mul(v, rr, v);
  fio___p384_fe_mul(s1, s1, hhh);
  fio___p384_fe_sub(r->y, v, s1);
}

/** Width-5 NAF of a public scalar: digits are 0 or odd, in -15..15. */
FIO_SFUNC void fio___p384_scalar_wnaf(int8_t naf[385],
                                      const fio___p384_scalar_s k) {
  uint64_t carry = 0;
  FIO_MEMSET(naf, 0, 385);
  for (size_t i = 0; i < 385;) {
    uint64_t w = 0;
    for (size_t b = i; b < i + 5 && b < 384; ++b)
      w |= ((k[b >> 6] >> (b & 63)) & 1) << (b - i);
    if ((w & 1) == carry) {
      ++i;
      continue;
    }
    w += carry;
    carry = w >> 4;
    naf[i] = (int8_t)((int)w - (int)(carry << 5));
    i += 5;
  }
}

/**
 * Double scalar multiplication: r = u1*G + u2*Q
 *
 * NOT constant time: public values only (signature verification).
 * Width-5 NAF for Q; the base point comb shares the last 32 doublings.
 */
FIO_SFUNC void fio___p384_point_mul2(fio___p384_point_jacobian_s *r,
                                     const fio___p384_scalar_s u1,
                                     const fio___p384_scalar_s u2,
                                     const fio___p384_point_affine_s *q) {
  fio___p384_point_jacobian_s odd[8], q2; /* odd[i] = (2i + 1) * Q */
  int8_t naf[385];
  uint64_t d[6];
  const uint64_t flip = fio___p384_comb_recode(d, u1);

  fio___p384_point_to_jacobian(odd, q);
  fio___p384_point_double(&q2, odd);
  for (size_t i = 1; i < 8; ++i)
    fio___p384_point_add(odd + i, odd + i - 1, &q2);
  fio___p384_scalar_wnaf(naf, u2);

  fio___p384_point_set_infinity(r);
  for (size_t i = 385; i--;) {
    fio___p384_point_double(r, r);
    if (naf[i] > 0) {
      fio___p384_point_add(r, r, odd + (naf[i] >> 1));
    } else if (naf[i]) {
      fio___p384_point_jacobian_s t = odd[(-naf[i]) >> 1];
      fio___p384_fe_neg(t.y, t.y);
      fio___p384_point_add(r, r, &t);
    }
    for (size_t j = 0; i < 32 && j < 2; ++j) {
      uint64_t neg;
      const uint64_t index = fio___p384_comb_digit(&neg, d, j, i);
      fio___p384_point_affine_s t = FIO___P384_G_COMB[j][index];
      if (neg ^ flip)
        fio___p384_fe_neg(t.y, t.y);
      fio___p384_point_add_mixed(r, r, &t);
    }
  }
}

/* *****************************************************************************
DER Signature Parsing
***************************************************************************** */

/**
 * Parse one strict DER INTEGER (short-form length, positive, minimal, at most
 * 48 value bytes), right-aligned into `out`. Advances `*pp`.
 *
 * Returns 0 on success, -1 on error.
 */
FIO_SFUNC int fio___p384_parse_der_integer(uint8_t out[48],
                                           const uint8_t **pp,
                                           const uint8_t *end) {
  const uint8_t *p = *pp;
  if ((size_t)(end - p) < 2 || p[0] != 0x02)
    return -1;
  size_t len = p[1];
  p += 2;
  if (!len || len > 49 || len > (size_t)(end - p))
    return -1;
  if (p[0] & 0x80) /* negative */
    return -1;
  if (p[0] == 0x00 && len > 1) {
    if (!(p[1] & 0x80)) /* non-minimal leading zero */
      return -1;
    ++p;
    --len;
  }
  if (len > 48)
    return -1;
  FIO_MEMSET(out, 0, 48);
  FIO_MEMCPY(out + (48 - len), p, len);
  *pp = p + len;
  return 0;
}

/**
 * Parse strict DER-encoded ECDSA signature for P-384.
 * Format: SEQUENCE { r INTEGER, s INTEGER }, with no trailing data.
 *
 * Intentionally strict (unlike the lenient `der.h`, which this does not use):
 * every mainstream signer emits canonical DER and mainstream verifiers reject
 * anything else, so leniency gains no interoperability; it would only let one
 * (r, s) have many encodings (CVE-2014-8275 style malleability, e.g. of
 * certificate fingerprints). The API reports no consumed length, so trailing
 * data is an error. Negative INTEGERs are different values, not encodings.
 *
 * Returns 0 on success, -1 on error.
 */
FIO_SFUNC int fio___p384_parse_der_signature(uint8_t r[48],
                                             uint8_t s[48],
                                             const uint8_t *sig,
                                             size_t sig_len) {
  /* max content is 2 * (2 + 49) = 102 bytes, so DER requires short form */
  if (!sig || sig_len < 8 || sig_len > 104)
    return -1;
  if (sig[0] != 0x30 || (size_t)sig[1] != sig_len - 2)
    return -1;
  const uint8_t *p = sig + 2;
  const uint8_t *end = sig + sig_len;
  if (fio___p384_parse_der_integer(r, &p, end) ||
      fio___p384_parse_der_integer(s, &p, end) || p != end)
    return -1;
  return 0;
}

/* *****************************************************************************
ECDSA Verification
***************************************************************************** */

/** Validate an affine public point whose coordinates are already canonical. */
FIO_SFUNC int fio___p384_point_validate(const fio___p384_point_affine_s *q) {
  fio___p384_fe_s y2, x3, t;
  fio___p384_fe_sqr(y2, q->y);
  fio___p384_fe_sqr(t, q->x);
  fio___p384_fe_mul(x3, t, q->x);
  fio___p384_fe_sub(t, x3, q->x);
  fio___p384_fe_sub(t, t, q->x);
  fio___p384_fe_sub(t, t, q->x);
  fio___p384_fe_add(t, t, FIO___P384_B);
  return fio___p384_fe_eq(y2, t) ? -1 : 0;
}

SFUNC int fio_ecdsa_p384_verify_raw(const uint8_t r_bytes[48],
                                    const uint8_t s_bytes[48],
                                    const uint8_t msg_hash[48],
                                    const uint8_t pubkey_x[48],
                                    const uint8_t pubkey_y[48]) {
  fio___p384_scalar_s r, s, e;
  fio___p384_point_affine_s q;

  /* Load signature components */
  fio___p384_scalar_from_bytes(r, r_bytes);
  fio___p384_scalar_from_bytes(s, s_bytes);

  /* Verify r, s are in [1, n-1] */
  if (fio___p384_scalar_is_zero(r) || fio___p384_scalar_gte_n(r))
    return -1;
  if (fio___p384_scalar_is_zero(s) || fio___p384_scalar_gte_n(s))
    return -1;

  /* Load message hash as scalar e */
  fio___p384_scalar_from_bytes(e, msg_hash);

  /* Reduce e mod n if needed */
  if (fio___p384_scalar_gte_n(e)) {
    uint64_t borrow = 0;
    e[0] = fio_math_subc64(e[0], FIO___P384_N[0], 0, &borrow);
    e[1] = fio_math_subc64(e[1], FIO___P384_N[1], borrow, &borrow);
    e[2] = fio_math_subc64(e[2], FIO___P384_N[2], borrow, &borrow);
    e[3] = fio_math_subc64(e[3], FIO___P384_N[3], borrow, &borrow);
    e[4] = fio_math_subc64(e[4], FIO___P384_N[4], borrow, &borrow);
    e[5] = fio_math_subc64(e[5], FIO___P384_N[5], borrow, &borrow);
  }

  /* Load public key point Q (coordinates must be canonical: < p) */
  if (fio___p384_fe_from_bytes_canonical(q.x, pubkey_x) ||
      fio___p384_fe_from_bytes_canonical(q.y, pubkey_y))
    return -1;

  if (fio___p384_point_validate(&q))
    return -1;

  /* Compute w = s^(-1) mod n */
  fio___p384_scalar_s w;
  fio___p384_scalar_inv(w, s);

  /* Compute u1 = e * w mod n */
  fio___p384_scalar_s u1;
  fio___p384_scalar_mul(u1, e, w);

  /* Compute u2 = r * w mod n */
  fio___p384_scalar_s u2;
  fio___p384_scalar_mul(u2, r, w);

  /* Compute R = u1*G + u2*Q */
  fio___p384_point_jacobian_s R_jac;
  fio___p384_point_mul2(&R_jac, u1, u2, &q);

  /* If R is infinity, reject */
  if (fio___p384_point_is_infinity(&R_jac))
    return -1;

  /* Accept iff R.x mod n == r, i.e. R.x is r or r + n (R.x < p < 2n). Compare
   * X == x * Z^2 rather than inverting Z. */
  fio___p384_fe_s zz, x;
  fio___p384_fe_sqr(zz, R_jac.z);
  fio___p384_fe_mul(x, r, zz); /* r < n < p: a canonical field element */
  if (!fio___p384_fe_eq(x, R_jac.x))
    return 0;

  uint64_t carry = 0, borrow = 0;
  for (int i = 0; i < 6; ++i)
    r[i] = fio_math_addc64(r[i], FIO___P384_N[i], carry, &carry);
  for (int i = 0; i < 6; ++i)
    x[i] = fio_math_subc64(r[i], FIO___P384_P[i], borrow, &borrow);
  if (carry || !borrow) /* r + n >= p: not a field element */
    return -1;
  fio___p384_fe_mul(x, r, zz);
  return fio___p384_fe_eq(x, R_jac.x) ? -1 : 0;
}

/**
 * Decompress a compressed P-384 point (49 bytes: 0x02/0x03 || x), SEC 1
 * section 2.3.4. Computes y from x using y^2 = x^3 - 3x + b and selects the
 * root whose parity matches the prefix.
 *
 * Rejects any other prefix (incl. the identity `0x00` and the hybrid forms
 * `0x06` / `0x07`, which RFC 5480 forbids), a non-canonical x (x >= p) and an
 * x with no curve point (y^2 is not a square). The result is on the curve.
 * (No point has y = 0: the group order is odd, so both prefixes are valid.)
 *
 * Public values only (not constant time).
 *
 * @return 0 on success, -1 on failure
 */
FIO_SFUNC int fio___p384_point_decompress(fio___p384_point_affine_s *p,
                                          const uint8_t compressed[49]) {
  const uint8_t prefix = compressed[0];
  if (prefix != 0x02 && prefix != 0x03)
    return -1;

  /* Load x coordinate (must be canonical: x < p) */
  if (fio___p384_fe_from_bytes_canonical(p->x, compressed + 1))
    return -1;

  /* y^2 = x^3 - 3x + b */
  fio___p384_fe_s y2, t, y, x30;
  fio___p384_fe_sqr(t, p->x);
  fio___p384_fe_mul(t, t, p->x);
  fio___p384_fe_sub(t, t, p->x);
  fio___p384_fe_sub(t, t, p->x);
  fio___p384_fe_sub(t, t, p->x);
  fio___p384_fe_add(y2, t, FIO___P384_B);

  /* p = 3 (mod 4), so y = y2^((p+1)/4): 255 ones, a zero, 32 ones, 63 zeros,
   * a one and 30 zeros */
  fio___p384_fe_pow_prefix(y, x30, y2);
  fio___p384_fe_sqr_n(y, y, 64);
  fio___p384_fe_mul(y, y, y2);
  fio___p384_fe_sqr_n(y, y, 30);

  /* y^2 must equal y2, otherwise x is not on the curve */
  fio___p384_fe_sqr(t, y);
  if (fio___p384_fe_eq(t, y2) != 0)
    return -1;

  /* Select the root with the parity requested by the prefix */
  if ((y[0] & 1) != (uint64_t)(prefix & 1))
    fio___p384_fe_neg(p->y, y);
  else
    fio___p384_fe_copy(p->y, y);
  return 0;
}

SFUNC int fio_ecdsa_p384_verify(const uint8_t *sig,
                                size_t sig_len,
                                const uint8_t *msg_hash,
                                const uint8_t *pubkey,
                                size_t pubkey_len) {
  if (!sig || !msg_hash || !pubkey)
    return -1;

  /* SEC 1 public key: 0x04 || x || y (97 bytes) or 0x02/0x03 || x (49 bytes).
   * verify_raw checks the coordinates are canonical and on the curve. */
  const uint8_t *qx, *qy;
  uint8_t xy[96];
  if (pubkey_len == 97 && pubkey[0] == 0x04) {
    qx = pubkey + 1;
    qy = pubkey + 49;
  } else if (pubkey_len == 49) {
    fio___p384_point_affine_s q;
    if (fio___p384_point_decompress(&q, pubkey))
      return -1;
    fio___p384_fe_to_bytes(xy, q.x);
    fio___p384_fe_to_bytes(xy + 48, q.y);
    qx = xy;
    qy = xy + 48;
  } else {
    return -1;
  }

  /* Parse DER signature */
  uint8_t r[48], s[48];
  if (fio___p384_parse_der_signature(r, s, sig, sig_len) != 0)
    return -1;

  /* Verify */
  return fio_ecdsa_p384_verify_raw(r, s, msg_hash, qx, qy);
}

/* *****************************************************************************
ECDSA P-384 Signing Implementation
***************************************************************************** */

/**
 * Encode a 48-byte integer as DER INTEGER (handles leading zero for positive).
 * Returns number of bytes written (at most 51). Public output values only.
 */
FIO_SFUNC size_t fio___p384_encode_der_integer(uint8_t *out,
                                               const uint8_t val[48]) {
  /* Skip leading zeros */
  size_t start = 0;
  while (start < 47 && val[start] == 0)
    ++start;

  /* Need leading zero if high bit is set (to keep positive) */
  int need_zero = (val[start] & 0x80) != 0;
  size_t len = 48 - start + (need_zero ? 1 : 0);

  out[0] = 0x02; /* INTEGER tag */
  out[1] = (uint8_t)len;
  size_t offset = 2;
  if (need_zero)
    out[offset++] = 0x00;
  FIO_MEMCPY(out + offset, val + start, 48 - start);

  return 2 + len;
}

/** Store a scalar as 48 big-endian bytes. */
FIO_IFUNC void fio___p384_scalar_to_bytes(uint8_t out[48],
                                          const fio___p384_scalar_s a) {
  fio___p384_fe_to_bytes(out, a);
}

SFUNC int fio_ecdsa_p384_sign_raw(uint8_t r[48],
                                 uint8_t s[48],
                                 const uint8_t msg_hash[48],
                                 const uint8_t secret_key[48]) {
  if (!r || !s || !msg_hash || !secret_key)
    return -1;

  int rc = -1;
  fio___p384_scalar_s d = {0}, e = {0}, k = {0}, k_inv = {0};
  fio___p384_scalar_s r_scalar = {0}, s_scalar = {0}, tmp = {0};
  fio___p384_point_affine_s R_aff = {0};
  fio___p384_point_jacobian_s R_jac = {0};
  uint8_t k_bytes[48] = {0};
  uint8_t r_bytes[48] = {0}, s_bytes[48] = {0};

#define FIO___P384_SIGN_CLEAR_ATTEMPT()                                        \
  do {                                                                         \
    fio_secure_zero(k, sizeof(k));                                             \
    fio_secure_zero(k_inv, sizeof(k_inv));                                     \
    fio_secure_zero(r_scalar, sizeof(r_scalar));                               \
    fio_secure_zero(s_scalar, sizeof(s_scalar));                               \
    fio_secure_zero(tmp, sizeof(tmp));                                         \
    fio_secure_zero(k_bytes, sizeof(k_bytes));                                 \
    fio_secure_zero(r_bytes, sizeof(r_bytes));                                 \
    fio_secure_zero(s_bytes, sizeof(s_bytes));                                 \
    fio_secure_zero(&R_jac, sizeof(R_jac));                                    \
    fio_secure_zero(&R_aff, sizeof(R_aff));                                    \
  } while (0)

  /* Load secret key as scalar d */
  fio___p384_scalar_from_bytes(d, secret_key);

  /* Validate d: 0 < d < n */
  if (fio___p384_scalar_ct_is_zero(d) | fio___p384_scalar_ct_gte_n(d))
    goto cleanup;

  /* Load message hash as scalar e (public); reduce mod n if needed */
  fio___p384_scalar_from_bytes(e, msg_hash);
  fio___p384_scalar_sub_n_if(e, (uint64_t)fio___p384_scalar_gte_n(e));

  /* Generate random k and compute signature. */
  for (int attempts = 0; attempts < 100; ++attempts) {
    /* Generate random nonce k in the valid scalar range 0 < k < n.
     * Rejections consume an attempt, bounding total draws (stuck RNG). */
    if (fio_rand_bytes_secure(k_bytes, 48))
      fio_rand_bytes(k_bytes, 48);
    fio___p384_scalar_from_bytes(k, k_bytes);
    if (fio___p384_scalar_ct_is_zero(k) | fio___p384_scalar_ct_gte_n(k)) {
      FIO___P384_SIGN_CLEAR_ATTEMPT();
      continue;
    }

    /* Compute R = k * G (constant-time comb) */
    fio___p384_point_mul_base(&R_jac, k);

    if (fio___p384_point_is_infinity(&R_jac)) {
      FIO___P384_SIGN_CLEAR_ATTEMPT();
      continue;
    }

    /* Convert R to affine */
    fio___p384_point_to_affine(&R_aff, &R_jac);

    /* r = R.x mod n */
    fio___p384_fe_to_bytes(r_bytes, R_aff.x);
    fio___p384_scalar_from_bytes(r_scalar, r_bytes);

    /* Reduce r mod n if needed. R.x < p < 2n, so one subtract is enough. */
    fio___p384_scalar_sub_n_if(r_scalar,
                               (uint64_t)fio___p384_scalar_ct_gte_n(r_scalar));

    if (fio___p384_scalar_ct_is_zero(r_scalar)) {
      FIO___P384_SIGN_CLEAR_ATTEMPT();
      continue;
    }

    /* Compute s = k^(-1) * (e + r*d) mod n */
    fio___p384_scalar_mul(tmp, r_scalar, d);

    uint64_t carry = 0;
    tmp[0] = fio_math_addc64(tmp[0], e[0], 0, &carry);
    tmp[1] = fio_math_addc64(tmp[1], e[1], carry, &carry);
    tmp[2] = fio_math_addc64(tmp[2], e[2], carry, &carry);
    tmp[3] = fio_math_addc64(tmp[3], e[3], carry, &carry);
    tmp[4] = fio_math_addc64(tmp[4], e[4], carry, &carry);
    tmp[5] = fio_math_addc64(tmp[5], e[5], carry, &carry);

    /* e and r*d are each < n, so one subtract is enough. */
    fio___p384_scalar_sub_n_if(tmp,
                               carry |
                                   (uint64_t)fio___p384_scalar_ct_gte_n(tmp));

    fio___p384_scalar_inv(k_inv, k);
    fio___p384_scalar_mul(s_scalar, k_inv, tmp);

    if (fio___p384_scalar_ct_is_zero(s_scalar)) {
      FIO___P384_SIGN_CLEAR_ATTEMPT();
      continue;
    }

    fio___p384_scalar_to_bytes(r_bytes, r_scalar);
    fio___p384_scalar_to_bytes(s_bytes, s_scalar);

    FIO_MEMCPY(r, r_bytes, 48);
    FIO_MEMCPY(s, s_bytes, 48);
    rc = 0;
    goto cleanup;
  }

cleanup:
  fio_secure_zero(d, sizeof(d));
  fio_secure_zero(e, sizeof(e));
  FIO___P384_SIGN_CLEAR_ATTEMPT();
#undef FIO___P384_SIGN_CLEAR_ATTEMPT
  return rc;
}

SFUNC int fio_ecdsa_p384_sign(uint8_t *sig,
                              size_t *sig_len,
                              size_t sig_capacity,
                              const uint8_t msg_hash[48],
                              const uint8_t secret_key[48]) {
  if (!sig || !sig_len || !msg_hash || !secret_key || sig_capacity < 104)
    return -1;

  uint8_t r[48] = {0}, s[48] = {0};
  uint8_t r_der[51] = {0}, s_der[51] = {0};
  int rc = fio_ecdsa_p384_sign_raw(r, s, msg_hash, secret_key);
  if (!rc) {
    size_t r_len = fio___p384_encode_der_integer(r_der, r);
    size_t s_len = fio___p384_encode_der_integer(s_der, s);
    sig[0] = 0x30;
    sig[1] = (uint8_t)(r_len + s_len); /* <= 102: short form */
    FIO_MEMCPY(sig + 2, r_der, r_len);
    FIO_MEMCPY(sig + 2 + r_len, s_der, s_len);
    *sig_len = 2 + r_len + s_len;
  }
  fio_secure_zero(r, sizeof(r));
  fio_secure_zero(s, sizeof(s));
  fio_secure_zero(r_der, sizeof(r_der));
  fio_secure_zero(s_der, sizeof(s_der));
  return rc;
}

/* *****************************************************************************
P-384 Key Derivation / Generation / ECDH
***************************************************************************** */

SFUNC int fio_p384_public_key(uint8_t public_key[97],
                              const uint8_t secret_key[48]) {
  if (!public_key)
    return -1;
  if (!secret_key) {
    FIO_MEMSET(public_key, 0, 97);
    return -1;
  }

  int rc = -1;
  fio___p384_scalar_s k = {0};
  fio___p384_point_affine_s pub_aff = {0};
  fio___p384_point_jacobian_s pub_jac = {0};

  /* Load and validate the secret scalar: 0 < k < n */
  fio___p384_scalar_from_bytes(k, secret_key);
  if (fio___p384_scalar_ct_is_zero(k) | fio___p384_scalar_ct_gte_n(k)) {
    FIO_MEMSET(public_key, 0, 97);
    goto cleanup;
  }

  /* Compute public key = k * G (constant-time comb) */
  fio___p384_point_mul_base(&pub_jac, k);
  fio___p384_point_to_affine(&pub_aff, &pub_jac);

  /* Serialize: 0x04 || x || y */
  public_key[0] = 0x04;
  fio___p384_fe_to_bytes(public_key + 1, pub_aff.x);
  fio___p384_fe_to_bytes(public_key + 49, pub_aff.y);
  rc = 0;

cleanup:
  fio_secure_zero(k, sizeof(k));
  fio_secure_zero(&pub_jac, sizeof(pub_jac));
  fio_secure_zero(&pub_aff, sizeof(pub_aff));
  return rc;
}

SFUNC int fio_p384_keypair(uint8_t secret_key[48], uint8_t public_key[97]) {
  if (!secret_key || !public_key)
    return -1;

  /* Draw random scalars until 0 < k < n (bounded number of draws). */
  for (int attempts = 0; attempts < 100; ++attempts) {
    if (fio_rand_bytes_secure(secret_key, 48))
      fio_rand_bytes(secret_key, 48);
    if (!fio_p384_public_key(public_key, secret_key))
      return 0;
  }
  fio_secure_zero(secret_key, 48);
  return -1;
}

SFUNC int fio_p384_shared_secret(uint8_t shared_secret[48],
                                 const uint8_t secret_key[48],
                                 const uint8_t *their_public_key,
                                 size_t their_public_key_len) {
  if (!shared_secret || !secret_key || !their_public_key)
    return -1;

  int rc = -1;
  fio___p384_point_affine_s their_point = {0}, result_aff = {0};
  fio___p384_point_jacobian_s result_jac = {0};
  fio___p384_scalar_s k = {0};

  if (their_public_key_len == 97) {
    if (their_public_key[0] != 0x04)
      goto cleanup;
    if (fio___p384_fe_from_bytes_canonical(their_point.x,
                                           their_public_key + 1) ||
        fio___p384_fe_from_bytes_canonical(their_point.y,
                                           their_public_key + 49))
      goto cleanup;
  } else if (their_public_key_len == 49) {
    if (fio___p384_point_decompress(&their_point, their_public_key))
      goto cleanup;
  } else {
    goto cleanup;
  }
  if (fio___p384_point_validate(&their_point))
    goto cleanup;

  fio___p384_scalar_from_bytes(k, secret_key);
  if (fio___p384_scalar_ct_is_zero(k) | fio___p384_scalar_ct_gte_n(k))
    goto cleanup;

  fio___p384_point_mul(&result_jac, k, &their_point);
  if (fio___p384_point_is_infinity(&result_jac))
    goto cleanup;
  fio___p384_point_to_affine(&result_aff, &result_jac);
  fio___p384_fe_to_bytes(shared_secret, result_aff.x);

  uint8_t zero_check = 0;
  for (size_t i = 0; i < 48; ++i)
    zero_check |= shared_secret[i];
  rc = zero_check ? 0 : -1;

cleanup:
  if (rc)
    fio_secure_zero(shared_secret, 48);
  fio_secure_zero(k, sizeof(k));
  fio_secure_zero(&their_point, sizeof(their_point));
  fio_secure_zero(&result_jac, sizeof(result_jac));
  fio_secure_zero(&result_aff, sizeof(result_aff));
  return rc;
}

/* *****************************************************************************
Cleanup
***************************************************************************** */

#endif /* FIO_EXTERN_COMPLETE */
#undef FIO_P384
#endif /* FIO_P384 */
