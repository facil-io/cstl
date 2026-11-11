/* *****************************************************************************
Test for 156 mldsa.h (ML-DSA-44: private building blocks and key generation)

Coverage: modular arithmetic, NTT, rounding / hints, bit packing, key and
signature encodings (including skDecode s1 / s2 range rejection and
HintBitUnpack malformed-input checks) and the FIPS 204 samplers, each checked
against direct implementations of the FIPS 204 algorithm text. The samplers are
cross-checked against one-shot SHAKE output parsed independently; the
fixed-address SampleInBall must equal a direct-index reference.

Key generation: digests cross-checked against OpenSSL 3.6.1 for four seeds
(interoperability, not conformance), determinism, Algorithm 6 re-derived step
by step, structural checks of random key pairs, NULL failure zeroing,
slot wiping and cross-thread contention waiting.

Verification: OpenSSL 3.6.1 signature fixtures (empty, short and 255 byte
contexts, deterministic and hedged), tampering, message / context binding,
well-formed and malformed hints, the z bound, length / NULL / view rules, the
shared mu hashing, scratch contention waiting and concurrent use.

Signing: rnd = 0 reproduces the deterministic OpenSSL fixtures byte for byte;
hedged round trips over context / message boundaries; argument, malformed
key (G1) and attempt-cap (0, > 1024, last permitted attempt) failures
return -1 with the signature zeroed; scratch contention waiting and concurrent
use with verification.
***************************************************************************** */
#include "test-helpers.h"

#define FIO_MLDSA
#define FIO_THREADS
#include FIO_INCLUDE_FILE

/* module parameter macros are undefined at the end of the module */
#define T_N      256
#define T_Q      8380417
#define T_GAMMA1 (1 << 17)
#define T_GAMMA2 ((T_Q - 1) / 88)
#define T_OMEGA  80
#define T_TAU    39

/* *****************************************************************************
Reference helpers (direct FIPS 204 definitions)
***************************************************************************** */

/** x mod q in [0, q) */
FIO_SFUNC int64_t t_modq(int64_t x) {
  x %= T_Q;
  return x < 0 ? x + T_Q : x;
}

FIO_SFUNC int64_t t_powq(int64_t b, uint64_t e) {
  int64_t r = 1;
  b = t_modq(b);
  while (e) {
    if (e & 1)
      r = (r * b) % T_Q;
    b = (b * b) % T_Q;
    e >>= 1;
  }
  return r;
}

FIO_SFUNC unsigned t_brv8(unsigned k) {
  unsigned r = 0;
  for (int i = 0; i < 8; ++i)
    r |= ((k >> i) & 1U) << (7 - i);
  return r;
}

/** Uniform value in [lo, hi]. */
FIO_SFUNC int64_t t_rand_range(int64_t lo, int64_t hi) {
  return lo + (int64_t)(fio_rand64() % (uint64_t)(hi - lo + 1));
}

/** r mod+- alpha: r0 in (-alpha / 2, alpha / 2], r0 = r mod alpha (even a) */
FIO_SFUNC int64_t t_mod_pm(int64_t r, int64_t alpha) {
  int64_t t = r % alpha;
  if (t < 0)
    t += alpha;
  if (t > alpha / 2)
    t -= alpha;
  return t;
}

/** Decompose (Algorithm 36) */
FIO_SFUNC int64_t t_decompose(int64_t *r0, int64_t r) {
  int64_t rp = t_modq(r);
  int64_t a0 = t_mod_pm(rp, 2 * T_GAMMA2);
  if (rp - a0 == T_Q - 1) {
    *r0 = a0 - 1;
    return 0;
  }
  *r0 = a0;
  return (rp - a0) / (2 * T_GAMMA2);
}

FIO_SFUNC int64_t t_highbits(int64_t r) {
  int64_t r0;
  return t_decompose(&r0, r);
}

/** UseHint (Algorithm 40) */
FIO_SFUNC int64_t t_use_hint(int h, int64_t r) {
  const int64_t m = (T_Q - 1) / (2 * T_GAMMA2);
  int64_t r0;
  int64_t r1 = t_decompose(&r0, r);
  if (h && r0 > 0)
    return (r1 + 1) % m;
  if (h && r0 <= 0)
    return (r1 - 1 + m) % m;
  return r1;
}

/** BitPack-style serialization, one bit at a time (Algorithms 16 / 17 / 9):
 * value i occupies bits [i * bits, (i + 1) * bits), least significant first. */
FIO_SFUNC void t_bitpack(uint8_t *out,
                         const int32_t *v,
                         unsigned bits,
                         int32_t b,
                         int sub) {
  FIO_MEMSET(out, 0, (size_t)T_N * bits / 8);
  for (size_t i = 0; i < T_N; ++i) {
    uint32_t x = (uint32_t)(sub ? b - v[i] : v[i]);
    for (unsigned k = 0; k < bits; ++k) {
      size_t bit = i * bits + k;
      out[bit >> 3] |= (uint8_t)(((x >> k) & 1U) << (bit & 7));
    }
  }
}

FIO_SFUNC void t_bitunpack(int32_t *v,
                           const uint8_t *in,
                           unsigned bits,
                           int32_t b,
                           int sub) {
  for (size_t i = 0; i < T_N; ++i) {
    int32_t x = 0;
    for (unsigned k = 0; k < bits; ++k) {
      size_t bit = i * bits + k;
      x |= (int32_t)((in[bit >> 3] >> (bit & 7)) & 1) << k;
    }
    v[i] = sub ? b - x : x;
  }
}

FIO_SFUNC void t_rand_poly(fio___mldsa_poly_s *p, int64_t lo, int64_t hi) {
  for (size_t i = 0; i < T_N; ++i)
    p->c[i] = (int32_t)t_rand_range(lo, hi);
}

FIO_SFUNC int t_poly_eq(const fio___mldsa_poly_s *a,
                        const fio___mldsa_poly_s *b) {
  return !FIO_MEMCMP(a->c, b->c, sizeof(a->c));
}

/* *****************************************************************************
FIPS 204 Appendix B: zetas[k] = 1753^BitRev8(k) mod q (zetas[0] listed as 0)
***************************************************************************** */
static const int32_t t_fips204_zetas[T_N] = {
    0, 4808194, 3765607, 3761513, 5178923, 5496691, 5234739, 5178987,
    7778734, 3542485, 2682288, 2129892, 3764867, 7375178, 557458, 7159240,
    5010068, 4317364, 2663378, 6705802, 4855975, 7946292, 676590, 7044481,
    5152541, 1714295, 2453983, 1460718, 7737789, 4795319, 2815639, 2283733,
    3602218, 3182878, 2740543, 4793971, 5269599, 2101410, 3704823, 1159875,
    394148, 928749, 1095468, 4874037, 2071829, 4361428, 3241972, 2156050,
    3415069, 1759347, 7562881, 4805951, 3756790, 6444618, 6663429, 4430364,
    5483103, 3192354, 556856, 3870317, 2917338, 1853806, 3345963, 1858416,
    3073009, 1277625, 5744944, 3852015, 4183372, 5157610, 5258977, 8106357,
    2508980, 2028118, 1937570, 4564692, 2811291, 5396636, 7270901, 4158088,
    1528066, 482649, 1148858, 5418153, 7814814, 169688, 2462444, 5046034,
    4213992, 4892034, 1987814, 5183169, 1736313, 235407, 5130263, 3258457,
    5801164, 1787943, 5989328, 6125690, 3482206, 4197502, 7080401, 6018354,
    7062739, 2461387, 3035980, 621164, 3901472, 7153756, 2925816, 3374250,
    1356448, 5604662, 2683270, 5601629, 4912752, 2312838, 7727142, 7921254,
    348812, 8052569, 1011223, 6026202, 4561790, 6458164, 6143691, 1744507,
    1753, 6444997, 5720892, 6924527, 2660408, 6600190, 8321269, 2772600,
    1182243, 87208, 636927, 4415111, 4423672, 6084020, 5095502, 4663471,
    8352605, 822541, 1009365, 5926272, 6400920, 1596822, 4423473, 4620952,
    6695264, 4969849, 2678278, 4611469, 4829411, 635956, 8129971, 5925040,
    4234153, 6607829, 2192938, 6653329, 2387513, 4768667, 8111961, 5199961,
    3747250, 2296099, 1239911, 4541938, 3195676, 2642980, 1254190, 8368000,
    2998219, 141835, 8291116, 2513018, 7025525, 613238, 7070156, 6161950,
    7921677, 6458423, 4040196, 4908348, 2039144, 6500539, 7561656, 6201452,
    6757063, 2105286, 6006015, 6346610, 586241, 7200804, 527981, 5637006,
    6903432, 1994046, 2491325, 6987258, 507927, 7192532, 7655613, 6545891,
    5346675, 8041997, 2647994, 3009748, 5767564, 4148469, 749577, 4357667,
    3980599, 2569011, 6764887, 1723229, 1665318, 2028038, 1163598, 5011144,
    3994671, 8368538, 7009900, 3020393, 3363542, 214880, 545376, 7609976,
    3105558, 7277073, 508145, 7826699, 860144, 3430436, 140244, 6866265,
    6195333, 3123762, 2358373, 6187330, 5365997, 6663603, 2926054, 7987710,
    8077412, 3531229, 4405932, 4606686, 1900052, 7598542, 1054478, 7648983
};

/* *****************************************************************************
Modular arithmetic and NTT
***************************************************************************** */

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_arith)(void) {
  const int64_t r32 = (int64_t)(((uint64_t)1 << 32) % T_Q);
  FIO_ASSERT((uint32_t)(58728449UL * (uint32_t)T_Q) == 1U,
             "QINV * q != 1 mod 2^32");
  FIO_ASSERT(t_powq(1753, 256) == T_Q - 1, "1753 is not a 512th root");

  for (unsigned k = 0; k < T_N; ++k) {
    int64_t z = t_modq(fio___mldsa_mont_reduce(fio___mldsa_zetas[k]));
    int64_t want = k ? t_powq(1753, t_brv8(k)) : 0;
    FIO_ASSERT(t_fips204_zetas[k] == want, "Appendix B table typo at %u", k);
    FIO_ASSERT(z == want, "zetas[%u] mismatch", k);
    FIO_ASSERT(fio___mldsa_zetas[k] > -T_Q && fio___mldsa_zetas[k] < T_Q,
               "zetas[%u] out of range",
               k);
  }

  /* mont_reduce: |a| < 2^31 * q -> r = a * 2^-32 mod q, |r| < q */
  const int64_t lim = ((int64_t)1 << 31) * T_Q - 1;
  for (size_t i = 0; i < 200000; ++i) {
    int64_t a = (i < 3) ? (int64_t)i - 1 : t_rand_range(-lim, lim);
    if (i == 3)
      a = lim;
    if (i == 4)
      a = -lim;
    int32_t r = fio___mldsa_mont_reduce(a);
    FIO_ASSERT(r > -T_Q && r < T_Q, "mont_reduce range");
    FIO_ASSERT(t_modq(t_modq(r) * r32) == t_modq(a), "mont_reduce value");
  }

  /* reduce32 / freeze over the documented domain */
  const int64_t rmax = 2147483647LL - (1LL << 22);
  for (size_t i = 0; i < 200000; ++i) {
    int32_t a = (int32_t)t_rand_range(-2147483647LL - 1, rmax);
    if (i == 0)
      a = (int32_t)rmax;
    if (i == 1)
      a = (int32_t)(-2147483647LL - 1);
    int32_t r = fio___mldsa_reduce32(a);
    int32_t f = fio___mldsa_freeze(a);
    FIO_ASSERT(r >= -6283008 && r <= 6283008, "reduce32 range");
    FIO_ASSERT(t_modq(r) == t_modq(a), "reduce32 value");
    FIO_ASSERT(f >= 0 && f < T_Q && f == t_modq(a), "freeze value");
  }
  FIO_ASSERT(fio___mldsa_caddq(-1) == T_Q - 1 && fio___mldsa_caddq(0) == 0 &&
                 fio___mldsa_caddq(T_Q - 1) == T_Q - 1,
             "caddq");
  FIO_ASSERT(fio___mldsa_u2i32(0x80000000UL) == -2147483647 - 1 &&
                 fio___mldsa_u2i32(0xFFFFFFFFUL) == -1 &&
                 fio___mldsa_u2i32(0x7FFFFFFFUL) == 2147483647,
             "u2i32");
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_ntt)(void) {
  static fio___mldsa_poly_s a, b, x, y, r;
  const int64_t r32 = (int64_t)(((uint64_t)1 << 32) % T_Q);
  for (size_t round = 0; round < 32; ++round) {
    t_rand_poly(&a, -(T_Q - 1), T_Q - 1);
    t_rand_poly(&b, -(T_Q - 1), T_Q - 1);
    if (round == 0) { /* extreme coefficients */
      for (size_t i = 0; i < T_N; ++i)
        a.c[i] = b.c[i] = (i & 1) ? T_Q - 1 : -(T_Q - 1);
    }
    /* invNTT(NTT(a)) = a * 2^32 */
    x = a;
    fio___mldsa_ntt(&x);
    for (size_t i = 0; i < T_N; ++i)
      FIO_ASSERT(x.c[i] > -9 * T_Q && x.c[i] < 9 * T_Q, "NTT output bound");
    /* NTT(a)[i] = a(zeta^(2 * BitRev8(i) + 1)) mod q (FIPS 204 eq. 2.1) */
    if (round < 4) {
      for (unsigned i = 0; i < T_N; ++i) {
        const int64_t pt = t_powq(1753, 2 * t_brv8(i) + 1);
        int64_t v = 0;
        for (size_t j = T_N; j--;) /* Horner */
          v = (v * pt + t_modq(a.c[j])) % T_Q;
        FIO_ASSERT(t_modq(x.c[i]) == v, "NTT coordinate %u", i);
      }
    }
    /* reduce into the inverse NTT input domain |y| < q */
    for (size_t i = 0; i < T_N; ++i)
      y.c[i] = fio___mldsa_reduce32(x.c[i]);
    fio___mldsa_invntt_tomont(&y);
    for (size_t i = 0; i < T_N; ++i) {
      FIO_ASSERT(y.c[i] > -T_Q && y.c[i] < T_Q, "invNTT output bound");
      FIO_ASSERT(t_modq(y.c[i]) == t_modq(t_modq(a.c[i]) * r32),
                 "invNTT(NTT(a)) != a * 2^32");
    }
    /* invNTT(NTT(a) o NTT(b)) = a * b in Z_q[X] / (X^256 + 1) */
    y = b;
    fio___mldsa_ntt(&y);
    fio___mldsa_poly_pointwise(&r, &x, &y);
    fio___mldsa_invntt_tomont(&r);
    for (size_t k = 0; k < T_N; ++k) {
      int64_t s = 0;
      for (size_t i = 0; i < T_N; ++i) {
        size_t j = (k - i) & (T_N - 1);
        int64_t t = t_modq(a.c[i]) * t_modq(b.c[j]) % T_Q;
        s += (i <= k) ? t : T_Q - t;
      }
      FIO_ASSERT(t_modq(r.c[k]) == t_modq(s), "NTT product mismatch at %zu", k);
    }
  }
}

/* *****************************************************************************
Rounding and hints
***************************************************************************** */

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_rounding)(void) {
  /* exhaustive over [0, q) */
  for (int32_t a = 0; a < T_Q; ++a) {
    int32_t r0, r1;
    int64_t e0, e1;
    r1 = fio___mldsa_power2round(&r0, a);
    e0 = t_mod_pm(a, 1 << 13);
    FIO_ASSERT(r0 == e0 && (int64_t)r1 == (a - e0) >> 13 && r1 >= 0 &&
                   r1 <= 1023,
               "Power2Round(%d)",
               (int)a);
    r1 = fio___mldsa_decompose(&r0, a);
    e1 = t_decompose(&e0, a);
    FIO_ASSERT(r1 == e1 && r0 == e0, "Decompose(%d)", (int)a);
    FIO_ASSERT(fio___mldsa_use_hint(0, a) == e1, "UseHint(0, %d)", (int)a);
    FIO_ASSERT(fio___mldsa_use_hint(1, a) == t_use_hint(1, a),
               "UseHint(1, %d)",
               (int)a);
  }
  /* MakeHint (Algorithm 39) and UseHint(MakeHint(z, r), r) = HighBits(r + z)
   * for |z| <= gamma2 (FIPS 204 Section 7.4). */
  for (size_t i = 0; i < 1000000; ++i) {
    int32_t r = (int32_t)t_rand_range(-(T_Q - 1), T_Q - 1);
    int32_t z = (int32_t)t_rand_range(-T_GAMMA2, T_GAMMA2);
    if (i < 4) { /* wrap-around boundaries */
      static const int32_t rs[4] = {T_Q - 1, 0, T_Q - 1 - T_GAMMA2, T_GAMMA2};
      static const int32_t zs[4] = {T_GAMMA2, -T_GAMMA2, 1, -1};
      r = rs[i];
      z = zs[i];
    }
    int32_t h = fio___mldsa_make_hint(z, r);
    int64_t want = t_highbits(r) != t_highbits((int64_t)r + z);
    FIO_ASSERT(h == want, "MakeHint mismatch");
    FIO_ASSERT(fio___mldsa_use_hint(h, fio___mldsa_freeze(r)) ==
                   t_highbits((int64_t)r + z),
               "UseHint(MakeHint(z, r), r) != HighBits(r + z)");
  }
}

/* *****************************************************************************
Bit packing and encodings
***************************************************************************** */

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_packing)(void) {
  static const struct {
    unsigned bits;
    int32_t b;
    int sub;
    int64_t lo, hi;
  } f[] = {
      {10, 0, 0, 0, 1023},                   /* t1 */
      {6, 0, 0, 0, 43},                      /* w1 */
      {3, 2, 1, -2, 2},                      /* s1 / s2 */
      {13, 1 << 12, 1, -(1 << 12) + 1, 1 << 12}, /* t0 */
      {18, T_GAMMA1, 1, -T_GAMMA1 + 1, T_GAMMA1}, /* z */
  };
  static fio___mldsa_poly_s p, q;
  uint8_t a[576], b[576];
  for (size_t fi = 0; fi < sizeof(f) / sizeof(f[0]); ++fi) {
    const size_t len = (size_t)T_N * f[fi].bits / 8;
    for (size_t round = 0; round < 64; ++round) {
      t_rand_poly(&p, f[fi].lo, f[fi].hi);
      p.c[0] = (int32_t)f[fi].lo;
      p.c[T_N - 1] = (int32_t)f[fi].hi;
      fio___mldsa_pack(a, &p, f[fi].bits, f[fi].b, f[fi].sub);
      t_bitpack(b, p.c, f[fi].bits, f[fi].b, f[fi].sub);
      FIO_ASSERT(!FIO_MEMCMP(a, b, len), "pack bit order (%u)", f[fi].bits);
      fio___mldsa_unpack(&q, a, f[fi].bits, f[fi].b, f[fi].sub);
      FIO_ASSERT(t_poly_eq(&p, &q), "unpack round trip (%u)", f[fi].bits);
      /* every byte string decodes, and re-encodes identically */
      fio_rand_bytes(a, len);
      fio___mldsa_unpack(&q, a, f[fi].bits, f[fi].b, f[fi].sub);
      t_bitunpack(p.c, a, f[fi].bits, f[fi].b, f[fi].sub);
      FIO_ASSERT(t_poly_eq(&p, &q), "unpack bit order (%u)", f[fi].bits);
      fio___mldsa_pack(b, &q, f[fi].bits, f[fi].b, f[fi].sub);
      FIO_ASSERT(!FIO_MEMCMP(a, b, len), "decode-encode (%u)", f[fi].bits);
    }
  }
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_encodings)(void) {
  static fio___mldsa_pk_s pk, pk2;
  static fio___mldsa_sk_s sk, sk2;
  static fio___mldsa_sig_s sg, sg2;
  static uint8_t pkb[FIO_MLDSA44_PUBLICKEYBYTES], pkb2[sizeof(pkb)];
  static uint8_t skb[FIO_MLDSA44_SECRETKEYBYTES], skb2[sizeof(skb)];
  static uint8_t sgb[FIO_MLDSA44_SIGBYTES], sgb2[sizeof(sgb)];
  static fio___mldsa_poly_s w1[4];
  static uint8_t w1b[4 * 192], w1r[192];

  for (size_t round = 0; round < 16; ++round) {
    /* pkEncode / pkDecode */
    fio_rand_bytes(pk.rho, 32);
    for (size_t i = 0; i < 4; ++i)
      t_rand_poly(pk.t1 + i, 0, 1023);
    fio___mldsa_pk_encode(pkb, &pk);
    FIO_ASSERT(!FIO_MEMCMP(pkb, pk.rho, 32), "pk rho position");
    fio___mldsa_pk_decode(&pk2, pkb);
    FIO_ASSERT(!FIO_MEMCMP(&pk, &pk2, sizeof(pk)), "pk round trip");
    fio_rand_bytes(pkb, sizeof(pkb));
    fio___mldsa_pk_decode(&pk2, pkb);
    fio___mldsa_pk_encode(pkb2, &pk2);
    FIO_ASSERT(!FIO_MEMCMP(pkb, pkb2, sizeof(pkb)), "pk decode-encode");

    /* skEncode / skDecode */
    fio_rand_bytes(sk.rho, 32);
    fio_rand_bytes(sk.key, 32);
    fio_rand_bytes(sk.tr, 64);
    for (size_t i = 0; i < 4; ++i) {
      t_rand_poly(sk.s1 + i, -2, 2);
      t_rand_poly(sk.s2 + i, -2, 2);
      t_rand_poly(sk.t0 + i, -(1 << 12) + 1, 1 << 12);
    }
    fio___mldsa_sk_encode(skb, &sk);
    FIO_ASSERT(!FIO_MEMCMP(skb, sk.rho, 32) &&
                   !FIO_MEMCMP(skb + 32, sk.key, 32) &&
                   !FIO_MEMCMP(skb + 64, sk.tr, 64),
               "sk seed positions");
    FIO_ASSERT(!fio___mldsa_sk_decode(&sk2, skb), "valid sk rejected");
    FIO_ASSERT(!FIO_MEMCMP(&sk, &sk2, sizeof(sk)), "sk round trip");

    /* sigEncode / sigDecode, hint weight 0 .. omega */
    const size_t ones = (round == 0) ? T_OMEGA : (size_t)t_rand_range(0, T_OMEGA);
    fio_rand_bytes(sg.c, 32);
    FIO_MEMSET(sg.h, 0, sizeof(sg.h));
    for (size_t i = 0; i < 4; ++i)
      t_rand_poly(sg.z + i, -T_GAMMA1 + 1, T_GAMMA1);
    for (size_t n = 0; n < ones;) {
      size_t at = (size_t)t_rand_range(0, 4 * T_N - 1);
      if (sg.h[at / T_N].c[at % T_N])
        continue;
      sg.h[at / T_N].c[at % T_N] = 1;
      ++n;
    }
    fio___mldsa_sig_encode(sgb, &sg);
    FIO_ASSERT(!FIO_MEMCMP(sgb, sg.c, 32), "sig c position");
    FIO_ASSERT(sgb[sizeof(sgb) - 1] == ones, "hint count byte");
    FIO_ASSERT(!fio___mldsa_sig_decode(&sg2, sgb), "valid sig rejected");
    FIO_ASSERT(!FIO_MEMCMP(&sg, &sg2, sizeof(sg)), "sig round trip");
    fio___mldsa_sig_encode(sgb2, &sg2);
    FIO_ASSERT(!FIO_MEMCMP(sgb, sgb2, sizeof(sgb)), "sig re-encode");

    /* w1Encode = SimpleBitPack(w1, 43) per polynomial */
    for (size_t i = 0; i < 4; ++i)
      t_rand_poly(w1 + i, 0, 43);
    fio___mldsa_w1_encode(w1b, w1);
    for (size_t i = 0; i < 4; ++i) {
      t_bitpack(w1r, w1[i].c, 6, 0, 0);
      FIO_ASSERT(!FIO_MEMCMP(w1b + i * 192, w1r, 192), "w1Encode");
    }
  }

  /* gate G1: packed s1 / s2 values 5, 6, 7 (coefficients -3 .. -5) reject */
  static const size_t slots[][2] = {{0, 0}, {3, 255}, {4, 17}, {7, 255}};
  for (size_t si = 0; si < sizeof(slots) / sizeof(slots[0]); ++si) {
    for (uint32_t v = 0; v < 8; ++v) {
      FIO_MEMCPY(skb2, skb, sizeof(skb));
      const size_t bit = 128 * 8 + slots[si][0] * 768 + slots[si][1] * 3;
      for (unsigned k = 0; k < 3; ++k) {
        const size_t at = bit + k;
        skb2[at >> 3] = (uint8_t)((skb2[at >> 3] & ~(1U << (at & 7))) |
                                  (((v >> k) & 1U) << (at & 7)));
      }
      int r = fio___mldsa_sk_decode(&sk2, skb2);
      FIO_ASSERT(r == ((v >= 5) ? -1 : 0),
                 "skDecode G1 slot %zu value %u",
                 si,
                 (unsigned)v);
    }
  }
  /* t0 accepts every 13-bit pattern */
  FIO_MEMCPY(skb2, skb, sizeof(skb));
  fio_rand_bytes(skb2 + 128 + 8 * 96, 4 * 416);
  FIO_ASSERT(!fio___mldsa_sk_decode(&sk2, skb2), "t0 bits rejected");
  fio_secure_zero(&sk2, sizeof(sk2));
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_hint_unpack)(void) {
  static fio___mldsa_poly_s h[4];
  uint8_t y[T_OMEGA + 4];
#define T_HINT(expect_ok, msg)                                                 \
  FIO_ASSERT((fio___mldsa_hint_unpack(h, y) == 0) == (expect_ok), msg)

  FIO_MEMSET(y, 0, sizeof(y));
  T_HINT(1, "empty hint rejected");
  for (size_t i = 0; i < 4; ++i)
    for (size_t j = 0; j < T_N; ++j)
      FIO_ASSERT(!h[i].c[j], "empty hint not zero");

  /* the same index may repeat across polynomials (First resets) */
  y[0] = 5;
  y[1] = 5;
  y[T_OMEGA + 0] = 1;
  y[T_OMEGA + 1] = y[T_OMEGA + 2] = y[T_OMEGA + 3] = 2;
  T_HINT(1, "per-polynomial ordering rejected");
  FIO_ASSERT(h[0].c[5] == 1 && h[1].c[5] == 1 && !h[2].c[5] && !h[3].c[5],
             "hint positions");

  /* non-increasing indices within one polynomial */
  y[T_OMEGA + 0] = 2;
  T_HINT(0, "repeated index accepted");
  y[0] = 6;
  T_HINT(0, "decreasing index accepted");
  y[0] = 4;
  T_HINT(1, "increasing index rejected");

  /* end below the previous end */
  y[T_OMEGA + 1] = 1;
  T_HINT(0, "decreasing end accepted");
  y[T_OMEGA + 1] = 2;

  /* end above omega */
  y[T_OMEGA + 3] = T_OMEGA + 1;
  T_HINT(0, "end > omega accepted");
  y[T_OMEGA + 3] = 255;
  T_HINT(0, "end 255 accepted");
  y[T_OMEGA + 3] = 2;

  /* nonzero padding after the last index */
  y[2] = 7;
  T_HINT(0, "nonzero padding accepted");
  y[T_OMEGA - 1] = 1;
  y[2] = 0;
  T_HINT(0, "nonzero final padding accepted");
  y[T_OMEGA - 1] = 0;
  T_HINT(1, "restored hint rejected");

  /* exactly omega ones, last polynomial ends at omega */
  for (size_t i = 0; i < T_OMEGA; ++i)
    y[i] = (uint8_t)(i % 20) * 12;
  y[T_OMEGA + 0] = 20;
  y[T_OMEGA + 1] = 40;
  y[T_OMEGA + 2] = 60;
  y[T_OMEGA + 3] = T_OMEGA;
  T_HINT(1, "omega ones rejected");
  {
    uint8_t y2[T_OMEGA + 4];
    fio___mldsa_hint_pack(y2, h);
    FIO_ASSERT(!FIO_MEMCMP(y, y2, sizeof(y)), "hint pack round trip");
  }

  /* sigDecode propagates the hint result */
  {
    static uint8_t sig[FIO_MLDSA44_SIGBYTES];
    static fio___mldsa_sig_s s;
    FIO_MEMSET(sig, 0, sizeof(sig));
    FIO_ASSERT(!fio___mldsa_sig_decode(&s, sig), "zero sig rejected");
    sig[sizeof(sig) - 1] = T_OMEGA + 1;
    FIO_ASSERT(fio___mldsa_sig_decode(&s, sig) == -1, "bad sig hint accepted");
  }
#undef T_HINT
}

/* *****************************************************************************
Samplers, checked against one-shot SHAKE output
***************************************************************************** */

/** RejNTTPoly reference (Algorithms 30 / 14). */
FIO_SFUNC void t_rej_ntt(fio___mldsa_poly_s *a, const uint8_t seed[34]) {
  static uint8_t s[168 * 12];
  size_t j = 0, i = 0;
  fio_shake128(s, sizeof(s), seed, 34);
  while (j < T_N) {
    FIO_ASSERT(i + 3 <= sizeof(s), "reference stream exhausted");
    uint32_t t = (uint32_t)s[i] + ((uint32_t)s[i + 1] << 8) +
                 ((uint32_t)(s[i + 2] & 127) << 16);
    i += 3;
    if (t < T_Q)
      a->c[j++] = (int32_t)t;
  }
}

/** RejBoundedPoly reference for eta = 2 (Algorithms 31 / 15). */
FIO_SFUNC void t_rej_bounded(fio___mldsa_poly_s *a, const uint8_t seed[66]) {
  static uint8_t s[136 * 8];
  size_t j = 0, i = 0;
  fio_shake256(s, sizeof(s), seed, 66);
  while (j < T_N) {
    FIO_ASSERT(i < sizeof(s), "reference stream exhausted");
    int z0 = s[i] % 16, z1 = s[i] / 16;
    ++i;
    if (z0 < 15)
      a->c[j++] = 2 - z0 % 5;
    if (z1 < 15 && j < T_N)
      a->c[j++] = 2 - z1 % 5;
  }
}

/** SampleInBall reference (Algorithm 29) with direct indexing. When `st` is
 * set, counts j == i draws (st[0]), j == 0 draws (st[1]) and rejected draws
 * (st[2]). */
FIO_SFUNC void t_sample_in_ball_ref(fio___mldsa_poly_s *p,
                                    const uint8_t ctilde[32],
                                    size_t st[3]) {
  uint8_t h[136 * 4];
  size_t pos = 8;
  fio_shake256(h, sizeof(h), ctilde, 32);
  FIO_MEMSET(p, 0, sizeof(*p));
  for (size_t i = T_N - T_TAU; i < T_N; ++i) {
    size_t j;
    for (;;) {
      FIO_ASSERT(pos < sizeof(h), "reference stream exhausted");
      j = h[pos++];
      if (j <= i)
        break;
      if (st)
        ++st[2];
    }
    if (st) {
      st[0] += (j == i);
      st[1] += (j == 0);
    }
    const size_t sb = i + T_TAU - T_N;
    p->c[i] = p->c[j];
    p->c[j] = ((h[sb >> 3] >> (sb & 7)) & 1) ? -1 : 1;
  }
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_samplers)(void) {
  static fio___mldsa_poly_s a[4][4], p, s1[4], s2[4], y[4];
  uint8_t rho[32], rho64[64], seed[66];

  for (size_t round = 0; round < 8; ++round) {
    /* ExpandA: A[r][s] = RejNTTPoly(rho || s || r) */
    fio_rand_bytes(rho, 32);
    fio___mldsa_expand_a(a, rho);
    FIO_MEMCPY(seed, rho, 32);
    for (size_t r = 0; r < 4; ++r) {
      for (size_t s = 0; s < 4; ++s) {
        seed[32] = (uint8_t)s;
        seed[33] = (uint8_t)r;
        t_rej_ntt(&p, seed);
        FIO_ASSERT(t_poly_eq(&p, &a[r][s]), "ExpandA[%zu][%zu]", r, s);
        for (size_t i = 0; i < T_N; ++i)
          FIO_ASSERT(p.c[i] >= 0 && p.c[i] < T_Q, "RejNTTPoly range");
      }
    }

    /* ExpandS: s1[r] = RBP(rho' || r || 0), s2[r] = RBP(rho' || r + 4 || 0) */
    fio_rand_bytes(rho64, 64);
    fio___mldsa_expand_s(s1, s2, rho64);
    FIO_MEMCPY(seed, rho64, 64);
    seed[65] = 0;
    for (size_t r = 0; r < 8; ++r) {
      seed[64] = (uint8_t)r;
      t_rej_bounded(&p, seed);
      FIO_ASSERT(t_poly_eq(&p, r < 4 ? s1 + r : s2 + (r - 4)), "ExpandS %zu", r);
      for (size_t i = 0; i < T_N; ++i)
        FIO_ASSERT(p.c[i] >= -2 && p.c[i] <= 2, "RejBoundedPoly range");
    }

    /* ExpandMask: y[r] = BitUnpack(H(rho'' || IntegerToBytes(mu + r, 2), 576),
     * gamma1 - 1, gamma1); mu covers 0, a low-byte carry and 4092 (the
     * largest kappa under the 1024 attempt cap, gate G2). */
    static const uint32_t mus[] = {0, 4, 252, 253, 4092};
    const uint32_t mu = mus[round % (sizeof(mus) / sizeof(mus[0]))];
    fio___mldsa_expand_mask(y, rho64, mu);
    for (size_t r = 0; r < 4; ++r) {
      uint8_t v[576];
      seed[64] = (uint8_t)((mu + r) & 255);
      seed[65] = (uint8_t)((mu + r) >> 8);
      fio_shake256(v, sizeof(v), seed, 66);
      t_bitunpack(p.c, v, 18, T_GAMMA1, 1);
      FIO_ASSERT(t_poly_eq(&p, y + r), "ExpandMask mu=%u r=%zu", mu, r);
      for (size_t i = 0; i < T_N; ++i)
        FIO_ASSERT(p.c[i] > -T_GAMMA1 && p.c[i] <= T_GAMMA1,
                   "ExpandMask range");
    }

    /* SampleInBall (Algorithm 29) */
    {
      fio___mldsa_poly_s c;
      t_sample_in_ball_ref(&p, rho, NULL);
      fio___mldsa_sample_in_ball(&c, rho);
      FIO_ASSERT(t_poly_eq(&p, &c), "SampleInBall mismatch");
      size_t weight = 0;
      for (size_t i = 0; i < T_N; ++i) {
        FIO_ASSERT(c.c[i] >= -1 && c.c[i] <= 1, "SampleInBall range");
        weight += (c.c[i] != 0);
      }
      FIO_ASSERT(weight == T_TAU, "SampleInBall weight %zu", weight);
      fio___mldsa_sample_in_ball(&p, rho);
      FIO_ASSERT(t_poly_eq(&p, &c), "SampleInBall not deterministic");
    }
  }
}

/* SampleInBall: the masked (fixed-address) swap must match the direct-index
 * reference on every input; edge draws j == i and j == 0 must be exercised. */
FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_sample_in_ball)(void) {
  fio___mldsa_poly_s p, c;
  uint8_t ct[32];
  size_t st[3] = {0};
  for (size_t round = 0; round < 4098; ++round) {
    if (round < 2)
      FIO_MEMSET(ct, round ? 0xFF : 0, sizeof(ct));
    else
      fio_rand_bytes(ct, sizeof(ct));
    t_sample_in_ball_ref(&p, ct, st);
    fio___mldsa_sample_in_ball(&c, ct);
    FIO_ASSERT(t_poly_eq(&p, &c), "SampleInBall != reference (%zu)", round);
  }
  FIO_ASSERT(st[0] && st[1] && st[2],
             "SampleInBall edge draws not exercised (%zu, %zu, %zu)",
             st[0],
             st[1],
             st[2]);
}

/* *****************************************************************************
Key generation (public API) and the scratch pool
***************************************************************************** */

/* Independent keygen oracle: SHA3-256 digests of the raw pk (1312 B) / sk
 * (2560 B) produced by OpenSSL 3.6.1 (27 Jan 2026). Reproduce per seed:
 *   openssl genpkey -algorithm ML-DSA-44 -pkeyopt hexseed:<seed> -out k.pem
 *   openssl pkey -in k.pem -text -noout  (hex "pub:" / "priv:" blocks)
 * then SHA3-256 of each block's bytes. Generator script and output are kept
 * with the task provenance (signature ledger `oracle/` folder). This is an
 * interoperability cross-check, not a conformance claim. */
static const char *t_kg_oracle[][3] = {
    {"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
     "373c7bf2cac5bd2a6c35933bab0fa1c951f22247e1333383fcb618822080373f",
     "da0665a6d807669d06aeb7010507aa6bd4640641055462e38e37344a274f36a6"},
    {"0000000000000000000000000000000000000000000000000000000000000000",
     "0f3cf699dcd46ec303d7bf35b185988d452dfde433ada2413f1f0604d91c1d6a",
     "389cc952935bd876a4ed2c48b625f530bb9c012ddd8a1d1055e112c089e9fdcf"},
    {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
     "06b606f4ad50678c3c4d48a5f8a859b077cbe0e718e6127956610d3ec80a74b7",
     "80235832f5d14b41cd65a88e2b6865a86f8bde70bcb1691bd34244603f36edc8"},
    {"7c9935a0b07694aa0c6d10e4db6b1add2fd81a25ccb148032dcd739936737f2d",
     "42e51c8ab5de8df35bd209e57656e1e83f41a6c90fa10bc71b95c4f4f2c70a2c",
     "af98fdf9fd9bcf1f44c424a15c54a0dd26073f26bfdb32c19c8cbbcdc3c548ba"},
};

FIO_SFUNC void t_hex(uint8_t *out, const char *hex, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    uint8_t hi = fio_c2i((unsigned char)hex[2 * i]);
    uint8_t lo = fio_c2i((unsigned char)hex[2 * i + 1]);
    FIO_ASSERT(hi < 16 && lo < 16, "bad hex");
    out[i] = (uint8_t)((hi << 4) | lo);
  }
}

FIO_SFUNC int t_all(const void *p, size_t len, uint8_t v) {
  const uint8_t *b = (const uint8_t *)p;
  for (size_t i = 0; i < len; ++i)
    if (b[i] != v)
      return 0;
  return 1;
}

/** Every pool slot is free and all-zero (checks out and releases all four). */
FIO_SFUNC void t_pool_all_zero(void) {
  fio___mldsa_scratch_u *s[4];
  for (size_t i = 0; i < 4; ++i) {
    s[i] = fio___mldsa_scratch_try();
    FIO_ASSERT(s[i], "pool slot %zu not free", i);
    FIO_ASSERT(t_all(s[i], sizeof(*s[i]), 0), "slot %zu not wiped", i);
  }
  FIO_ASSERT(!fio___mldsa_scratch_try(), "pool has more than four slots");
  for (size_t i = 0; i < 4; ++i)
    FIO_ASSERT(!fio___mldsa_scratch_free(s[i]), "slot release failed");
}

/** Structural key pair check (FIPS 204 Algorithms 6, 23, 25), independent of
 * the seed: sk decodes (G1), sk rho = pk rho, tr = H(pk, 64), t1 / t0 in range
 * and NTT(t1 * 2^d + t0 - s2) = ExpandA(rho) o NTT(s1) with direct mod-q
 * arithmetic. Leaves the decoded keys in `dpk` / `dsk`. */
FIO_SFUNC void t_check_key(fio___mldsa_pk_s *dpk,
                           fio___mldsa_sk_s *dsk,
                           const uint8_t *pk,
                           const uint8_t *sk) {
  static fio___mldsa_poly_s a[4][4], s1h[4], t;
  uint8_t tr[64];
  fio___mldsa_pk_decode(dpk, pk);
  FIO_ASSERT(!fio___mldsa_sk_decode(dsk, sk), "keygen sk fails G1 check");
  FIO_ASSERT(!FIO_MEMCMP(dsk->rho, dpk->rho, 32), "sk rho != pk rho");
  fio_shake256(tr, sizeof(tr), pk, FIO_MLDSA44_PUBLICKEYBYTES);
  FIO_ASSERT(!FIO_MEMCMP(dsk->tr, tr, 64), "tr != H(pk, 64)");
  fio___mldsa_expand_a(a, dpk->rho);
  for (size_t j = 0; j < 4; ++j) {
    s1h[j] = dsk->s1[j];
    fio___mldsa_ntt(s1h + j);
  }
  for (size_t i = 0; i < 4; ++i) {
    for (size_t n = 0; n < T_N; ++n) {
      FIO_ASSERT(dpk->t1[i].c[n] >= 0 && dpk->t1[i].c[n] < 1024, "t1 range");
      FIO_ASSERT(dsk->t0[i].c[n] > -(1 << 12) && dsk->t0[i].c[n] <= (1 << 12),
                 "t0 range");
      t.c[n] = (int32_t)t_modq((int64_t)dpk->t1[i].c[n] * (1 << 13) +
                               dsk->t0[i].c[n] - dsk->s2[i].c[n]);
      if (t.c[n] > T_Q / 2)
        t.c[n] -= T_Q; /* NTT input |a| < q */
    }
    fio___mldsa_ntt(&t);
    for (size_t n = 0; n < T_N; ++n) {
      int64_t acc = 0;
      for (size_t j = 0; j < 4; ++j)
        acc += t_modq(a[i][j].c[n]) * t_modq(s1h[j].c[n]) % T_Q;
      FIO_ASSERT(t_modq(t.c[n]) == t_modq(acc), "t != A s1 + s2");
    }
  }
  fio_secure_zero(s1h, sizeof(s1h));
  fio_secure_zero(&t, sizeof(t));
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_keygen)(void) {
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES], pk2[sizeof(pk)];
  static uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES], sk2[sizeof(sk)];
  static fio___mldsa_pk_s dpk;
  static fio___mldsa_sk_s dsk;
  static fio___mldsa_poly_s s1[4], s2[4];
  uint8_t seed[32], h[128], in[34], d[32], want[32];

  /* OpenSSL oracle digests */
  for (size_t v = 0; v < sizeof(t_kg_oracle) / sizeof(t_kg_oracle[0]); ++v) {
    t_hex(seed, t_kg_oracle[v][0], 32);
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk, sk, seed), "keygen failed");
    fio_sha3_256(d, pk, sizeof(pk));
    t_hex(want, t_kg_oracle[v][1], 32);
    FIO_ASSERT(!FIO_MEMCMP(d, want, 32), "pk != OpenSSL oracle (%zu)", v);
    fio_sha3_256(d, sk, sizeof(sk));
    t_hex(want, t_kg_oracle[v][2], 32);
    FIO_ASSERT(!FIO_MEMCMP(d, want, 32), "sk != OpenSSL oracle (%zu)", v);
  }

  for (size_t round = 0; round < 8; ++round) {
    fio_rand_bytes(seed, 32);
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk, sk, seed), "keygen failed");
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk2, sk2, seed), "keygen failed");
    FIO_ASSERT(!FIO_MEMCMP(pk, pk2, sizeof(pk)) &&
                   !FIO_MEMCMP(sk, sk2, sizeof(sk)),
               "keygen not deterministic");
    /* Algorithm 6 seed expansion: rho, K and ExpandS(rho') */
    FIO_MEMCPY(in, seed, 32);
    in[32] = 4;
    in[33] = 4;
    fio_shake256(h, sizeof(h), in, sizeof(in));
    t_check_key(&dpk, &dsk, pk, sk);
    FIO_ASSERT(!FIO_MEMCMP(dpk.rho, h, 32), "rho");
    FIO_ASSERT(!FIO_MEMCMP(dsk.key, h + 96, 32), "K");
    fio___mldsa_expand_s(s1, s2, h + 32);
    FIO_ASSERT(!FIO_MEMCMP(s1, dsk.s1, sizeof(s1)) &&
                   !FIO_MEMCMP(s2, dsk.s2, sizeof(s2)),
               "s1 / s2 != ExpandS(rho')");
  }

  /* random key pairs: each checked structurally (no distinctness claim) */
  FIO_ASSERT(!fio_mldsa44_keypair(pk, sk), "random keygen failed");
  FIO_ASSERT(!fio_mldsa44_keypair(pk2, sk2), "random keygen failed");
  t_check_key(&dpk, &dsk, pk, sk);
  t_check_key(&dpk, &dsk, pk2, sk2);
  fio_secure_zero(&dsk, sizeof(dsk));
  fio_secure_zero(s1, sizeof(s1));
  fio_secure_zero(s2, sizeof(s2));
  t_pool_all_zero();
}

/** One operation resumed after another thread releases a scratch slot. */
typedef struct {
  uint8_t *pk;
  uint8_t *sk;
  uint8_t *sig;
  const uint8_t *seed;
  fio_mldsa_msg_s m;
  volatile size_t ready;
  volatile size_t done;
  int operation; /* 0: seeded keygen, 1: random keygen, 2: public key,
                  * 3: verify, 4: sign */
  int result;
} t_pool_wait_s;

static void *t_pool_wait_thread(void *arg) {
  t_pool_wait_s *c = (t_pool_wait_s *)arg;
  fio_atomic_store(&c->ready, 1);
  switch (c->operation) {
  case 0:
    c->result = fio_mldsa44_keypair_derand(c->pk, c->sk, c->seed);
    break;
  case 1:
    c->result = fio_mldsa44_keypair(c->pk, c->sk);
    break;
  case 2:
    c->result = fio_mldsa44_public_key(c->pk, c->sk);
    break;
  case 3:
    c->result = fio_mldsa44_verify(
        FIO_UBUF_INFO2(c->sig, FIO_MLDSA44_SIGBYTES), c->pk, c->m);
    break;
  case 4:
    c->result = fio_mldsa44_sign(c->sig, c->sk, c->m);
    break;
  }
  fio_atomic_store(&c->done, 1);
  return NULL;
}

/** Holds every slot until the operation is pending, then releases one. */
FIO_SFUNC void t_pool_wait(t_pool_wait_s *c) {
  fio___mldsa_scratch_u *held[4];
  fio_thread_t thread;
  size_t ready, done;
  c->result = -1;
  fio_atomic_store(&c->ready, 0);
  fio_atomic_store(&c->done, 0);
  for (size_t i = 0; i < 4; ++i) {
    held[i] = fio___mldsa_scratch_try();
    FIO_ASSERT(held[i], "holder %zu got no slot", i);
  }
  FIO_ASSERT(!fio___mldsa_scratch_try(), "fifth checkout succeeded");
  FIO_ASSERT(!fio_thread_create(&thread, t_pool_wait_thread, c),
             "thread create");
  do {
    fio_atomic_load(ready, &c->ready);
    if (!ready)
      fio_thread_yield();
  } while (!ready);
  FIO_THREAD_WAIT(10000000); /* let the operation contend for the held slots */
  fio_atomic_load(done, &c->done);
  FIO_ASSERT(!done, "operation %d did not wait for a slot", c->operation);
  fio___mldsa_scratch_release(held[0]);
  fio_thread_join(&thread);
  FIO_ASSERT(!c->result, "operation %d did not resume successfully", c->operation);
  held[0] = fio___mldsa_scratch_try();
  FIO_ASSERT(held[0] && t_all(held[0], sizeof(*held[0]), 0),
             "resumed operation did not wipe its slot");
  for (size_t i = 0; i < 4; ++i)
    FIO_ASSERT(!fio___mldsa_scratch_free(held[i]), "release failed");
  t_pool_all_zero();
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_keygen_failure)(void) {
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES], pk2[sizeof(pk)];
  static uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES], sk2[sizeof(sk)];
  uint8_t seed[32];
  t_pool_wait_s wait = {.pk = pk, .sk = sk, .seed = seed};
  fio_rand_bytes(seed, 32);

  /* NULL arguments: -1, non-NULL outputs zeroed */
#define T_FILL()                                                               \
  (FIO_MEMSET(pk, 0xAA, sizeof(pk)), FIO_MEMSET(sk, 0xAA, sizeof(sk)))
  T_FILL();
  FIO_ASSERT(fio_mldsa44_keypair_derand(pk, sk, NULL) == -1, "NULL seed");
  FIO_ASSERT(t_all(pk, sizeof(pk), 0) && t_all(sk, sizeof(sk), 0),
             "NULL seed: outputs not zeroed");
  T_FILL();
  FIO_ASSERT(fio_mldsa44_keypair_derand(NULL, sk, seed) == -1, "NULL pk");
  FIO_ASSERT(t_all(sk, sizeof(sk), 0), "NULL pk: sk not zeroed");
  T_FILL();
  FIO_ASSERT(fio_mldsa44_keypair_derand(pk, NULL, seed) == -1, "NULL sk");
  FIO_ASSERT(t_all(pk, sizeof(pk), 0), "NULL sk: pk not zeroed");
  FIO_ASSERT(fio_mldsa44_keypair_derand(NULL, NULL, NULL) == -1, "all NULL");
  T_FILL();
  FIO_ASSERT(fio_mldsa44_keypair(NULL, sk) == -1, "keypair NULL pk");
  FIO_ASSERT(t_all(sk, sizeof(sk), 0), "keypair NULL pk: sk not zeroed");
  T_FILL();
  FIO_ASSERT(fio_mldsa44_keypair(pk, NULL) == -1, "keypair NULL sk");
  FIO_ASSERT(t_all(pk, sizeof(pk), 0), "keypair NULL sk: pk not zeroed");
  FIO_ASSERT(fio_mldsa44_keypair(NULL, NULL) == -1, "keypair all NULL");

  FIO_ASSERT(!fio_mldsa44_keypair_derand(pk2, sk2, seed), "keygen failed");
  T_FILL();
  t_pool_wait(&wait);
  FIO_ASSERT(!FIO_MEMCMP(pk, pk2, sizeof(pk)) &&
                 !FIO_MEMCMP(sk, sk2, sizeof(sk)),
             "resumed keygen differs");
  wait.operation = 1;
  T_FILL();
  t_pool_wait(&wait);
  FIO_ASSERT(!fio_mldsa44_public_key(pk2, sk) &&
                 !FIO_MEMCMP(pk, pk2, sizeof(pk)),
             "resumed random keygen returned an inconsistent key pair");
#undef T_FILL
}

/** Runs fio_mldsa44_public_key on `sk` with `pk` pre-filled; checks the
 * result code, a zeroed `pk` on failure and a wiped, free pool. */
FIO_SFUNC int t_pub(uint8_t *pk, const uint8_t *sk) {
  int r;
  FIO_MEMSET(pk, 0xAA, FIO_MLDSA44_PUBLICKEYBYTES);
  r = fio_mldsa44_public_key(pk, sk);
  FIO_ASSERT(r == 0 || r == -1, "public_key result %d", r);
  if (r)
    FIO_ASSERT(t_all(pk, FIO_MLDSA44_PUBLICKEYBYTES, 0),
               "public_key failure: pk not zeroed");
  t_pool_all_zero();
  return r;
}

/** Copies `sk`, sets byte `off` to `v` and requires public_key to fail. */
FIO_SFUNC void t_pub_bad(const uint8_t *sk,
                         size_t off,
                         unsigned v,
                         const char *msg) {
  static uint8_t bad[FIO_MLDSA44_SECRETKEYBYTES];
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES];
  FIO_MEMCPY(bad, sk, sizeof(bad));
  bad[off] = (uint8_t)v;
  FIO_ASSERT(bad[off] != sk[off], "test mutation is a no-op: %s", msg);
  FIO_ASSERT(t_pub(pk, bad) == -1, "accepted: %s", msg);
  fio_secure_zero(bad, sizeof(bad));
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_public_key)(void) {
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES], pk2[sizeof(pk)];
  static uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES], bad[sizeof(sk)];
  t_pool_wait_s wait = {.pk = pk2, .sk = sk, .operation = 2};
  uint8_t seed[32], d[32], want[32];
  /* skEncode offsets: rho 0, K 32, tr 64, s1 128, s2 512, t0 896 */
  const size_t s1 = 128, s2 = 128 + 4 * 96, t0 = 128 + 8 * 96;

  /* OpenSSL oracle: the keygen sk is byte-identical to OpenSSL's (digest
   * re-checked here); the derived pk must match OpenSSL's pk digest. */
  for (size_t v = 0; v < sizeof(t_kg_oracle) / sizeof(t_kg_oracle[0]); ++v) {
    t_hex(seed, t_kg_oracle[v][0], 32);
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk, sk, seed), "keygen failed");
    fio_sha3_256(d, sk, sizeof(sk));
    t_hex(want, t_kg_oracle[v][2], 32);
    FIO_ASSERT(!FIO_MEMCMP(d, want, 32), "sk != OpenSSL oracle (%zu)", v);
    FIO_ASSERT(!t_pub(pk2, sk), "public_key failed (oracle %zu)", v);
    fio_sha3_256(d, pk2, sizeof(pk2));
    t_hex(want, t_kg_oracle[v][1], 32);
    FIO_ASSERT(!FIO_MEMCMP(d, want, 32), "pk != OpenSSL oracle (%zu)", v);
  }

  /* random key pairs round-trip */
  for (size_t round = 0; round < 8; ++round) {
    FIO_ASSERT(!fio_mldsa44_keypair(pk, sk), "keygen failed");
    FIO_ASSERT(!t_pub(pk2, sk), "public_key failed (round %zu)", round);
    FIO_ASSERT(!FIO_MEMCMP(pk, pk2, sizeof(pk)), "derived pk != keygen pk");
  }

  /* malformed or inconsistent fields (pk / sk from the last round).
   * 3-bit eta fields store v = 2 - c; v in {5, 6, 7} is out of range (G1). */
  t_pub_bad(sk, s1, (sk[s1] & 0xF8U) | 7U, "s1 coefficient -5 (G1)");
  t_pub_bad(sk, s1 + 95, (sk[s1 + 95] & 0x1FU) | 0xA0U, "last s1 coeff -3");
  t_pub_bad(sk, s2, (sk[s2] & 0xF8U) | 5U, "s2 coefficient -3 (G1)");
  t_pub_bad(sk, t0 - 1, (sk[t0 - 1] & 0x1FU) | 0xE0U, "last s2 coeff -5");
  /* in-range s1 / s2 changes break the t0 / tr consistency */
  t_pub_bad(sk, s1, (sk[s1] & 0xF8U) | (((sk[s1] & 7U) + 1U) % 5U), "s1 +1");
  t_pub_bad(sk, s2, (sk[s2] & 0xF8U) | (((sk[s2] & 7U) + 1U) % 5U), "s2 +1");
  t_pub_bad(sk, t0, sk[t0] ^ 1U, "t0 first bit");
  t_pub_bad(sk, sizeof(sk) - 1, sk[sizeof(sk) - 1] ^ 0x80U, "t0 last bit");
  t_pub_bad(sk, 64, sk[64] ^ 1U, "tr first bit");
  t_pub_bad(sk, 127, sk[127] ^ 0x80U, "tr last bit");
  t_pub_bad(sk, 0, sk[0] ^ 1U, "rho first bit");
  t_pub_bad(sk, 31, sk[31] ^ 0x80U, "rho last bit");
  /* G1 alone: s1 / s2 with an out-of-range coefficient but t0 / tr / pk
   * recomputed to match, so only the coefficient check can reject it */
  for (size_t which = 0; which < 3; ++which) { /* 2: unmodified control */
    static fio___mldsa_keygen_s k;
    FIO_ASSERT(!fio___mldsa_sk_decode(&k.sk, sk), "sk decode");
    if (which == 1)
      k.sk.s2[3].c[255] = -5;
    else if (!which)
      k.sk.s1[0].c[0] = -3;
    FIO_MEMCPY(k.pk.rho, k.sk.rho, 32);
    fio___mldsa_keygen_t(&k, k.sk.t0);
    fio___mldsa_pk_encode(pk2, &k.pk);
    fio_shake256(k.sk.tr, 64, pk2, sizeof(pk2));
    fio___mldsa_sk_encode(bad, &k.sk);
    fio_secure_zero(&k, sizeof(k));
    if (which == 2)
      FIO_ASSERT(!t_pub(pk2, bad) && !FIO_MEMCMP(pk, pk2, sizeof(pk)) &&
                     !FIO_MEMCMP(bad, sk, sizeof(sk)),
                 "re-encoded control key rejected or changed");
    else
      FIO_ASSERT(t_pub(pk2, bad) == -1, "accepted a consistent G1-invalid sk");
  }
  /* documented limit: K is not covered by the t0 / tr check */
  FIO_MEMCPY(bad, sk, sizeof(sk));
  bad[32] ^= 1;
  FIO_ASSERT(!t_pub(pk2, bad) && !FIO_MEMCMP(pk, pk2, sizeof(pk)),
             "changed K: expected the same pk (K cannot be checked)");
  FIO_MEMSET(bad, 0, sizeof(bad));
  FIO_ASSERT(t_pub(pk2, bad) == -1, "accepted an all-zero sk");
  FIO_MEMSET(bad, 0xFF, sizeof(bad));
  FIO_ASSERT(t_pub(pk2, bad) == -1, "accepted an all-0xFF sk");

  /* NULL arguments */
  FIO_ASSERT(fio_mldsa44_public_key(NULL, sk) == -1, "NULL pk");
  FIO_ASSERT(fio_mldsa44_public_key(NULL, NULL) == -1, "all NULL");
  FIO_ASSERT(t_pub(pk2, NULL) == -1, "NULL sk");

  FIO_MEMSET(pk2, 0xAA, sizeof(pk2));
  t_pool_wait(&wait);
  FIO_ASSERT(!FIO_MEMCMP(pk, pk2, sizeof(pk)), "resumed public key differs");
  fio_secure_zero(sk, sizeof(sk));
  fio_secure_zero(bad, sizeof(bad));
}

typedef struct {
  const uint8_t *pk;  /* expected */
  const uint8_t *sk;  /* expected */
  const uint8_t *seed;
  size_t ok;
  size_t threads; /* start barrier target */
} t_kg_thread_s;

/** Start barrier: threads begin their keygen loops together. This makes
 * overlapping calls likely; overlap itself is not asserted. */
static volatile size_t t_kg_ready;

static void *t_kg_thread(void *arg) {
  t_kg_thread_s *c = (t_kg_thread_s *)arg;
  uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES];
  uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES];
  size_t ready;
  fio_atomic_add(&t_kg_ready, 1);
  for (;;) {
    fio_atomic_load(ready, &t_kg_ready);
    if (ready >= c->threads)
      break;
    fio_thread_yield();
  }
  for (size_t i = 0; i < 6; ++i) {
    FIO_MEMSET(sk, 0xAA, sizeof(sk));
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk, sk, c->seed),
               "concurrent keygen failed");
    FIO_ASSERT(!FIO_MEMCMP(pk, c->pk, sizeof(pk)) &&
                   !FIO_MEMCMP(sk, c->sk, sizeof(sk)),
               "cross-thread keygen mismatch");
    ++c->ok;
  }
  return NULL;
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_keygen_threads)(void) {
  static uint8_t pk[8][FIO_MLDSA44_PUBLICKEYBYTES];
  static uint8_t sk[8][FIO_MLDSA44_SECRETKEYBYTES];
  uint8_t seeds[8][32];
  t_kg_thread_s c[8];
  fio_thread_t th[8];
  for (size_t i = 0; i < 8; ++i) {
    fio_rand_bytes(seeds[i], 32);
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk[i], sk[i], seeds[i]),
               "keygen failed");
  }
  /* Both four-thread and eight-thread passes must complete every call. */
  for (size_t pass = 0; pass < 2; ++pass) {
    const size_t n = pass ? 8 : 4;
    size_t ok = 0;
    fio_atomic_store(&t_kg_ready, 0);
    for (size_t i = 0; i < n; ++i) {
      FIO_MEMSET(c + i, 0, sizeof(c[i]));
      c[i].pk = pk[i];
      c[i].sk = sk[i];
      c[i].seed = seeds[i];
      c[i].threads = n;
      FIO_ASSERT(!fio_thread_create(th + i, t_kg_thread, c + i),
                 "thread create");
    }
    for (size_t i = 0; i < n; ++i) {
      fio_thread_join(th + i);
      ok += c[i].ok;
    }
    FIO_ASSERT(ok == n * 6, "concurrent keygen pass lost operations");
    t_pool_all_zero();
  }
}

/* *****************************************************************************
Verification (public API)
***************************************************************************** */

/* Independent signature fixtures: raw pure ML-DSA-44 signatures produced by
 * OpenSSL 3.6.1 (27 Jan 2026) for the keygen oracle seeds above, each verified
 * by OpenSSL before embedding. Reproduce (det = rnd 0^32, byte-identical; the
 * hedged one used fresh randomness, so only its recorded bytes are fixed):
 *   openssl genpkey -algorithm ML-DSA-44 -pkeyopt hexseed:<seed> -out k.pem
 *   openssl dgst -sign k.pem [-sigopt hexcontext-string:<ctx hex>]
 *                [-sigopt deterministic:1] -out sig <message file>
 * The generator script, its output and the digests are kept with the task
 * provenance (signature ledger `oracle/sig.sh`, `sig.txt`). This is an
 * interoperability cross-check, not a conformance claim. Each hex string is
 * split in two literals (C99 string length limit). */
/* empty (det), SHA3-256 b133eb5687c518c66a52bd5dc8b0889ef903c6b5b367e3de2cc01e08ba7960b1 */
static const char *t_sig_empty[2] = {
    "a8e4c5bc03d2e3e3bdb8e1aa2f71a8acfefe7618fd580168b59586afeba17ac8"
    "468631f3182c5dbaa8dd4d30f65c6179cd226502b0ec7585a58a41c927e9179e"
    "983b609ee82d10050923599664b64b6601e862d98c59e150baddd53b81734ea6"
    "be08f4fe4b10839291214e3159bc583956702be394d02b59b7ab1aa29a20ded9"
    "0f6be70630ae47de2f359f8c5277e60839993fb0aee61ba51ba366ca5084e667"
    "f2f280cadd65cea0052120499795e9300967d807d9144002081f308488b8c762"
    "954c865c6b20722ef466d5361a5a18ce3bf6c3248706269237fd5a22c1b20570"
    "3ef7a6983fd5ccd89fc53973f274fac956aa6b9a1ad7d73d9c011f3fd4eeebf8"
    "5d911bdd21d974b8757fbae22405806c0272e680683eba8253f55575cde258e8"
    "e638aac8d0f8dc133df37896b2965157963662246b5dc11043e0851c64626bad"
    "9b891e5329dd47cbd5c2093686d381d6c6a7813cd19ab90dd70f9b48ce202971"
    "62dcac9b2b8600c1a62e20ecde557c054d0a48c60f0fa91ad88bcd6505bc00dd"
    "c8caccfbfc924eaa0c387a1a814ced7c83423ae3679bbcaf1777a2c7cae5c05c"
    "dfe1ca1b3e3933dcb8739347e8889385411572d3a4390727ac942c57fb374cd2"
    "69bc4bb2e80571503f81ea39686d2e14bbef62fedbdeab51946e719b4cb29585"
    "621d162e0fa4fa5a924ee89a3600c2f8629c25f6c529d61cccf35e04350063c2"
    "34da6b877cffd14b3420428ec067eb0d73f84a46f3f10af3160862e8dedf2bba"
    "233c8d9682adab4071468901014269971aeba4790b23c894c7031f0cc2b92155"
    "6a4d33200cba79bf0d8a87e6f484ec455d2f664941c2015a334a2e1251585742"
    "1c087e5ef2aaa0af969eadb6601c79e5b7bab32c79a5556abab727084a372629"
    "72dcea3d405368367dde07caa1ef8e50164f2130b66560d3aa96cead8c9f1dcc"
    "a9754d7f6d29878fdbaf44f5a7f0369403fc0e523f3ff5882f830e8ce92710f7"
    "6b464635e9ea0dbdc787428bee4281f5f087f91f276d121c6cc46d2dd8a85ca9"
    "b457d6a243fbb8c5e79ab2c64e68c9bceda41538ac250e360e526d4c09a905ff"
    "a0b724c9d10d0870160fe466095bec657e77be348e509d55202dbc34dedacf8f"
    "f2b94c99fcc767e3f27b5b39648ba4e787d74ca9b20492afe47063e42828cea4"
    "e62317bbc9c37e9278a50839d100a6db9a68c0a549d20f2eca684463401807fa"
    "eb5c364d743c4fd3338228826862be015e1cf48bfd1230ec336452989ce48861"
    "49a9f81cccc4b74a7758fb5a5b3265aeacd69503b4c7834b15694d093a292927"
    "0e9e777adbe0893f103fedf620ec384668879e0b2366c630fa0ed23898f4046e"
    "417fe7d4d5b036756131c70a30298e6c6b8db91536d2182ada3d61b58566d99b"
    "3df9c180c810944f205384b497ffa344bc1c6a8cd2d50646946e1cdc3db3289b"
    "434ed3ff9044494a5f73255923f6bf7d46960e166c1a2e7d8e006b20555bb44f"
    "92a0fafc25db4e9118d94fa4b0b077ffbf88b2b64ed545c98b2f0524b25d6716"
    "fce82060de04f15d380256c065a153260a897b26256f8083cb0c4469a710e76d"
    "5a05468b8a37a5d733bad76b7c9699e063ad26e70cb84d120ea17c53f9192f32"
    "bacbc82f922db1a324a6f5cde2bc015d1c877c9f3d384cd202561de2385b6329"
    "3fce2eac5b9293e642312a19d7b403b6b79dfc353efa37a4a68277943fb95d68",
    "e5ce6a2e4685f42c1f73f07917bb2c1825bc114c0108ddac1f00bbe1e4eb2991"
    "12f9c144c37f0cd1d7c27b06192d274b7e492bcbdc5401bb4b4fe79dce243086"
    "f1457a3eb2e0dae98c48d61203f4a0cf96f05224d69d68632d7f9f88eb8e907f"
    "3860ade88f0265fff90aca83472f66ab0291ef5542212ebde8f468412eea476d"
    "6bbe30e16178893a612df4e86c2d34ca7c15b9aadcd3f0ca6214fb947697eeef"
    "efa41383588d6a64aad99d1452a8af4150b13a9f8da1cefa2c425a6c1e877aed"
    "6bbc0c317c590f22153275afabf3b024ed35703b6cdd17d43029beb396a3c323"
    "da024ee74c405e6a2c913e30e1c372212fe39a70f00c8a89a36b2ffc9dba7b35"
    "8332e740f592917895e436f5e68943fa4de2c114aad7f6d5c879d18b38713c90"
    "d3865f1e67a218c490fc3579c3640431e7d638333c99edf4f1783697c9a10563"
    "8a45908afb19a8139dc1501335ebad4894ffcbf0c37dad1ef848ad99c0fe3bbb"
    "ea06bad166066f555d7263c7eb7ea37d03aed2e57c5f746cc0da6c8094434cdb"
    "57c6bd854a0ca2443a4ca67aaba814106f376b022a712cabd4821802d1a0a7f3"
    "46e3c36ce6d8b4848d9165255645d77cd4e0eaadc3d998172f03fe4e40f4c5a8"
    "17b9bd9f8331c83c7a78f51d8775a2536c07453a8becce2b6204715d381e06e2"
    "64f4221eea1101a53b94eaba206739ee14ee250ffab3de5c2b05daec78d2476e"
    "8c60ca014fd8a77df3ad21797021ac536bf3d9aa7ac7903d8323b55b9f8d8b53"
    "4119ef6291ca16b77ec8c954429b79097cf5019972b48cfdb43f76bd2a857445"
    "2d45f34d9154630c5764adee9d6725f2ad4ce24a6ac66e888c51bae83474c462"
    "1b0fad70eba3007073485a282ab6b505887118fe075cf2847fbef40c8cc11e04"
    "9b6b7c9cc4561fa2e39fb500234e1f7e39c51bc98ad325f6898472ef1d314ab4"
    "9e1fd6ade1a419894b97f48e161c065d335163df40a418e6ec28a48c224eb097"
    "292977de5b47ba71f5955369f51affbb678e8c97e9f827726975ec19a1398eaf"
    "f41fe520e1358099a44b581839ebea31c86cfb81cf6886f8662af1b6a977df49"
    "0fded391fc6915909fc53b17d540e7f9cbe504b79e68f81f531938d44456ce55"
    "053913d15fab85d6a612ad76a799966211ffc3674be63a5906e3fe18ba74e016"
    "a5a1fe8b4d5f18f69a9787bdce0052bb7288b63c5a3cb96ee4d0248e0d31b0c8"
    "9a1803c45631cd9f16a7085d8248519fc88bcdf5ca84461df0c8a3b9dc4988c1"
    "8bbefcf2aa4da5d9cc8ba76c84dc26d0b7e72a10246478dd58212101049f69fe"
    "a3159a426dca9f4731b5879683b0fd1c4c9956b7909e4522b42fcdc62fca3236"
    "deefcb609a5653b62b28c613ded37792aa18dbb2b7ffe95a7ae63c25fb27bc14"
    "42fb4f85db3122bf2f80b2db5663e5b03e69bb89a9d9f665c50812bb5224ef46"
    "aefd8db339d7a057b0ab00ca27b512cc99dd3140617ef80e073c73486724e295"
    "3ad746ee73623b4e6b476b47b3206607d3bb2cb5d78c3b1b058cc25cef0ddf2a"
    "5241183e001b7251415f08d1860d13c3988557b2969604a2a8919cc225c13d45"
    "05060720242e6a707a8c97b5bacae8f1073a4f5a6f7ccaced3d5dff404263248"
    "5b6994fc050b101c31365884909aafc7f1f4f5fafc0000000000000000000000"
    "00000000000000000000000000000000101c2435",
};
/* ctx2 (det), SHA3-256 dfb47ea4f86aff3ba81dd73c30b05316293397a1e3d1d76cf441999f2fb572cd */
static const char *t_sig_ctx2[2] = {
    "8381a981a06b1869e27c9100c2faadcc8c11f628e08209508072a4100621be65"
    "5b6e01d3c01bff21c3cea8d0c728f1504acc88e9ee813798d42181871335fb6a"
    "36d0925b382e18619ec72296280e4a3465a2f13f6f289239cc8233881201f0ba"
    "9509a25ec2474a4fe917a8a28aef842060854384dbd9125e1c3eef84a5b6a2f6"
    "ed84924d62015d4d8e7c8d993c72b2c449757747821a12dcf0bd8c2f80e131e5"
    "e5739b5238b6095c7a071975186c05505a2ad27180b3b0083b6c15ec2b6b86d1"
    "64eeddfcd97fe22d7cbd18f3605cabc3dbb16bf962b9935b9beeb92e9841b3ce"
    "e031a9a770a267073a8c95295a226f1418eff4b69aff755616854cfbe4b71c1a"
    "d991ddec653dff2380a0afc1cd68c4ac1342473393c7660e65d404100caf9975"
    "a459a32715ce0004277073d1c360f0225a6d102e9fd8b3da5a30b118b6b9de79"
    "ab95ba80a8720e263cf9df7937da8937b28867e1b33484f9c701377b44a20a3f"
    "ed1a3c29ac668fbc3ef2beb1bb20522c8d12ce6cf8a8ed374c7c18d6abca022e"
    "530dc8e6201e6eedb0a113e64325c0ac77506ae4e3f215a686756c67a00e9110"
    "0db2a12f4f16c4acedc40b5a0d122c590fff4d5d4a5ce24cebe0503bd0edb69d"
    "cae32eb0c3b0e6d6e335bfbb80caa635e42621d39980e3f58dd012f9e426fad7"
    "222671ef0231cc1a91f32d22d2b88f200713280af92b3b030230c2c0cec254f6"
    "625df5247b3797e33e23e5140452211ea1f303c42fcd99e3042b32d0b4f0b3c3"
    "c757c1a607c7d6510af485587c99921ea239b550d107295767254f49b8b902af"
    "16efe0d30a92a1ee22c51a293e74911499342f7742ddd4c32b8d691e408c1ce4"
    "d8a3c86aaddfcc51e360c1a645ae13050b412fb6472a008731b6c083bd92a094"
    "64919889fc71ffd1dd244dea98a4c83b8daaf3855bc2abf373780928093c82d1"
    "3437645b15ba18b2c439561c7f282056ae76f1e8add84925d26077c36d09ea67"
    "d5233678ef13c165e5551405acbc864ad355ecf422655fca8ad029fc59eb1ac9"
    "75f533853cd01caf6d41b03a4b2cc82c9afefc99be7489fa48263d996aa56061"
    "c3f33c06c9da357fbe423208ab328b08f926c5a5bbfda5693d6a48694d76d85a"
    "e557b2dac003934ccbfabe7a64ec59429c6db39e45f62d4a495ff1b30d42fa93"
    "1dd768187bdb7b879bc41ac3542ef513c0193d1c7fda195b9731c272b11e2d7b"
    "be1a9cf40705373545a4d174e8390f22a1e5ea20a38ee7010ccf2baa99f7eb2e"
    "2016cddd7ad7e94c68752126de90d1295f2a70a995ff6c9b4ca108bda95d16ca"
    "2ef04ab70926a9d897b5579c5a00f8452a18dbc9d407bae341dac38e7d3c1c90"
    "98c954501229fb712a3f3c189775837583fdde3621962ef55b4830bd67490e7b"
    "005839ad302a3ac18ffa2533df863ea4839237e24316def4dc3e83fc23da378e"
    "bb2d04e216351bcf5ef548e6a4277d487e99f68f75de24cd2eb8a9e2374b8e1e"
    "14c6e7b0f426b352b6e9fa96348236b5b71eb0a056b9c69a5b9003bf3b84b965"
    "fa52a3412d27cac6615215cfa522499ebe4e002e7d01218fec9a888c926aed44"
    "f2ccb913fba94f74eb4054d978dbee155df9119351ca4758d6f41dfe333cf1a2"
    "b44a1a2e5b82c95cebb77ea40618ba6491b79a7173fafc1e1847de1768906ed7"
    "5950a1359926184891cfde4aa82ec79b038719d1f2794c1c14b76514fb7ad74c",
    "020e441673e35fe7368e34763a46c4aad8029d54200f6c64dc5694d922f975c7"
    "7cc76f792d55a1621ab0c608d97e862f0c0d5dae2df20d1708391b5469826fc7"
    "79f25dbb6bbe10f0e8bfc2d6d646a90bf7d8bc8ad65d5e76ccf3e398144477bd"
    "aa3a77da37fb420048789587514fe8d7d49b7294384fb6d514d39ceb955b441b"
    "5924e2f0745649feae2a9f487b65c2849e15c13f3d16d809a6ae412ff5e9d04c"
    "669faafcb50340936214f38d36f11a4b64c23e758b3df828835edab6b74ce4e7"
    "735e80dd5556c2bad6039abb982f88e1674145773665bcb05af8e8555cba91fc"
    "45a1a5b66a5a97dd6d28d40e81693e626af3ddb6bf8c2c8a05259ce51946371e"
    "9041ac27ff7275f8624f1839dfea3d60d9bfd5abd1fc9ef3bc50fcc1a1e2637c"
    "f823dfd16fbfbdd5859bd0f48154e84c22fc227bb9e255c0a4496a9fb705df20"
    "5cf7adea693821633f338038445768bbaac8e3f6084a350d1845319cced97543"
    "221025a48e7026d26460f41b47d0b54d06513b9298728458d94a66326b117723"
    "af709c979168d13844e6435f67d13b9d78929396ec3ed518f2f7aab97169104f"
    "3d1ac0a58d115134dfc1d524e9a7eaf7a80849c54ec2f8a7821555a287c83eb8"
    "964bcf8ea8fb32f9ed4d832802b42aa8591eebc12b42b994d36187f93e7d664d"
    "8c4d9981952a3b4c17af38e747835b8f6d0a9244547eb1bbd9dee74e5749e132"
    "daa353512965ea98f04ed6033a14917404a1d2831f6e2781b4c2b93d7e0225d5"
    "aeb827693df6f2f41844c707940179ffc3024be802d6f77e5c749c8b47221c6d"
    "cef5e9b8c72bfdea2e9a3451d1df90ce53e253745e3f0d790588238f7ffe9927"
    "03e1c9155c7e91032fda99dfc26a803bee85479f17cb497a620ab3c13176e1b1"
    "9a27a63d671aa07b166e74275ee13a62e199cf159d71c8355214b9ffbbcbd1b0"
    "a480fe0caa732c74c21b520f75f2ca452f3e855529d21c2aceb90b110ca03239"
    "86c666d57491d2676257c0688ef492159f2f051266e326b7d7730df358bd14ac"
    "d8e3a6af7b5cd06f54eba35d6f3b19da59b9a0835d0bc03c429db533941c1e24"
    "5827a19980e7b2b18cd0dd8980006699ec750eb135c23bb506403f9f841217d2"
    "36762073f7e8c5eb1f04df5794d055d32b44f4d4f9c4f1087d27c3a089d17dd1"
    "a9c5c7dbbc15b61b096c4baba9ee2b5bc4ac7522759752070ee1539aadc195e5"
    "6db95e6f9e6d423ccab3799759fb13a51b404a3015f8f819b0880643ff5ae84c"
    "c86d291150d1841db5dcd5b6413cd0080b8d02d3621b7ed68afdd83cb592a0e8"
    "5601e8a702f3f78b8ec083ae7a59585443b3141d4bfe137eeeff0be6f82ea476"
    "e69b49b108a14a007356f9900858528ca846cc9f63ce38ef72fa0377a74ab429"
    "1499add7d217ce12b34f90651cea1af6cc4c0887d53a10497364b33a9c932644"
    "8e72b20f2f529ea61ec123123340444898111c592a90e31cac8846834c8d1ecd"
    "788a05ef134631abc4098d013f4acc6e936340851637889c458635444eb669b3"
    "cd11c655ad53ebbffe3ba4e89bc5020a69820ce0c65eb4028ff9b8fa5cba56e3"
    "05082b355b727e8a8f9297abbcbfecf2021b1d2b2e39449197a4b0c2d1e1f7fd"
    "0b0e111e20243d4246588aa7a9b3b4d0e4ecf31928424c73a9afb7cacdfd0000"
    "000000000000000000000000000000001020333e",
};
/* ctxmax (det), SHA3-256 898d5edbd8d0bfc813104881cc33e46a2799febb28c5f115a81568c1c789ed59 */
static const char *t_sig_ctxmax[2] = {
    "98a71f221aba2b76e95acfc4f40481599c6bdf58217e43616f2c5348d1d14574"
    "a6c34a2782a3d0c4081b44fa13de15c6a688dcf85f6911ca224d0c867d3336a9"
    "46373cd95609eb58155b1690f2cb36ead9de27b147d8c44cdcab195980f06783"
    "f56bd1dfffe72e3ab1f15492f3e7c8a232cd26d4fea7baec73e71489032c6e10"
    "4c0a16f2a1cb83e2e95ee90a86ad01d91cd8ba3f791aedc9f7073f18a5ad6920"
    "054fb3332dd01f11b857a831882d570670f5eb6d48bd4ce97e3cd36ba101bd93"
    "c26229c47ecaad8b77c0b804d21c19f3353c1fae59e0d534597c0e27d414c58c"
    "07773dff44fdda03318e20b9854d4d5d8448f299ad379b4bc1870f8b542682cd"
    "751452f49e1984e509a34016c32df69997211676ed341610d48f023bff78b961"
    "b31682127f5c9b67451aa2168fc68942a7cb9afcca72d751b46b5221efa4806e"
    "fb0ec5e15489c2a88e308314abba0c94d295c60cab77990550ad13810e3c358d"
    "719b48fe9c3c3c0f41c873aca4a1039e9327b51383ad9645e7e0634bc6947e89"
    "81a34671d2ef7b91081fa99444b96c6acc82fd3609216fea5f4dc6655fc33b96"
    "b99a7c8f5a72cbc1d5b901c90c884618afc8bd321038060f79d6592a256e1d74"
    "e881a132c2dcbf641d2a2b99d94a2003cf2ce53c03e8242f25127ef22b75ef5c"
    "772f0deb9389b7e018823a77af4215e3de4d1b14eb218a40dba02e67c9f8e123"
    "5da68ee332aa7631a133d4cff1536efde77166efea457d46d1569a97af7c7e1a"
    "67c0371ecf711edd11fff98a621c9de81c6dd1ff7024354811e9fd54eb08d20b"
    "bae21af9c8d449541ef1d9dce252c8c2e7fb7a9e7f560163c9c74fadbcd94181"
    "0cf7e1b609c345b19684707ba799c083d5322dc864d18f97e4cccdba16db321c"
    "3c022a08f4c58eb9621dfece619b5f811f7f5d8775a2bcb0bf811a6a0ceb8f83"
    "196daa343b41db907f4dc7634575c3127a5883c3e2f6509abe29244b3514c882"
    "afe8f8dd352a40012f9db8cc9cc22b5c7d2cc7f21f4c69c8206ab722ab0c805a"
    "a1ac639ee6530e373206c1a877ccf9885e9211f6bc37e126a11ee2043c1b5fd1"
    "40cd65b3aa76568f6e9d8939c475eb998536b2e9cbca572f1cd07b2868fff52f"
    "72778ed174fbd08437c0a155b962df2beea4e8825fc56e4ccc3d217372c81163"
    "e89debeff9d10db1297cf3cf1d91b2ce72a2d31b7354c941008acd7af26fde3c"
    "b14139503df379b3b53c0abc74a07636b112073c7d18eb2eeeb862ecff937142"
    "068093664d85b59b01850e68ebc55f31d845cb731a6cdcc0cefdd31f1575aeef"
    "fe3dad1c996551ea5db28339762e6bc7e24e6a33cfcf8d2406b217099eeacb5c"
    "93d85a75bfd9d68fd43e18c728df4c219b7b9f432696319eda30900aa4af8b5d"
    "b8c17ad8aa63e92fdf4197e760fecc0c8e0ddc0220603afe118cc01735e93ef5"
    "64be6b93e0620f9792810e0e944fdc76ba42a12ee54bb88564aae8d9c9ed8eaa"
    "3603f1ccdc78cdb3c7b94c3a2c6af40f90240937339b31874255b67414db8082"
    "195daf8ac1d6aeaf966e06cc96525b6a0ec23db3defbaf93ff0fd871e8181f6d"
    "49740f927cb4fddbac2fcde7e00e2190c6cb7237f974fff46d4cb51c61c51793"
    "c892041e9c9a2757cbec6bb4f793c18997b8b618c704d759130fe263eaa1be39"
    "07a04fdb30966ee6c2a1a6e31e6e83dfc292b54b262166d48e793523277a9bfa",
    "ce9f63952ec3ebe3e0212ece427ae54e47ce87008e2d01164de0ef78ff69c15f"
    "e2aada0bbafdb357d897368d0f7c9ec3114a816c2dc401d6546a73b83f7e101d"
    "e4f51d05256c68a20a36f10017938da036902b9c0c6c8ac7b43c707c2d4a2b5d"
    "0d2176216fc037e4be04615855f0036d7a5edf1b1993fbae2149138f964767de"
    "0dda3057928cfb216697540897653aad8e01230a718d6553c8c3bce27e03049a"
    "f8d3f31bc6d6c4fb4ebf6f4291a3242cdef8dcffa8158000a8c82afe869ebbdd"
    "11392a54b3b3ece628fade045901d8a7aa9b67442b6ec8dfef8b9ba5824d2c3f"
    "24986a9d1c6bf98ecb0fd928ea689631a045454d5034b68d56b4a5a0d6a4601e"
    "d88664901919e9054aa5ca4afff28518e6b331cace3de541a3ca068577ff6161"
    "bc76ca4604fdf79e09a4004f59d719e98e58d33258f252438220bcbf8919e9ee"
    "ba6f384c279979b3a20eb6fb642efa6e954e55f297c6c69a387c8ea906883323"
    "00673e237b12d158c341d5bf9915996f8052d7be4f7fb1e9fb2a1d635e6e2f13"
    "23a2faddbbdc381a403363157ba5327033d15040f5085e9189036525fe7ccbf4"
    "aa4eadd721693d64167060bd9ca05734ff449435b334e5bd0511a2d24703656b"
    "3a70f9b8a8280bb669941c458f85c87410d5631075742715008318bbacd6ea33"
    "24b05825bd763618c8bd058c3505a96ea776381a728c69ccc171f0084912e654"
    "35c3b6a1aa1e5c434649ae16ddbaea8074334ddfb64287be302e5d97a9e861ff"
    "9c3d57a8331de1f4a965909bac2b1407b2cc475d746484f83a0d62fa5bce5151"
    "d5986c18f1a17e9a43734cf5d81fe8d43bff02c51613c1ed6dd4928a81b9a898"
    "a536fa59866fd525da301e22c28b5acaf2bd3df9c599e386205c302edcdb9ce3"
    "b1cda7d8d2789eb8d4a1d9555553534d6ca962b0fd475920345ee2d71021d76b"
    "68d9cedc6db93f7360e912230483991f41dbc536b2bac6f3d8476a927fad60a1"
    "3cd004654289f0b014218af0f6cb125c342db7bdef587c206440ea1f59b50fd7"
    "c48ff637a3ea065aa786a32188fc3bf50d2a76bcade4aa83cf2132c24db5dbcb"
    "cbfe372538014b8d53beddf299c7de2e8b11d18cb3900d75f928e9e5c5687c62"
    "60907bcb2c2c23da56b20d9d8396061a3cf9943cd2706145604fac9ec3b32993"
    "b1e53e7214902dba3f44c08b561c103a39b81d0c0b09a204f17da57d09d3392b"
    "d113f6573e1946c304162296cff2047ce380cd99a26143a0ef9c14eaca8a1d9e"
    "6b0ae9b0b08aa0aadc4bdca0b3bc5f84b4c36225eb9d332f4843bda46c55ef84"
    "743b57740506df1d92b93ecb43c36ed7b3969dd2eaa361dc2911b43b7df3edca"
    "7e541c160523bcb7c2534a3098d74bc296135339c3d5994b128e64eb67cca52b"
    "87eb962541b094c310ff1e6bed68c88697da98b16762a8e2f0ccf2f71d0c0854"
    "b4178e7ce371be8e4a9df8f61d22de4759853d146ead8d0a3bd3e14d74e849cc"
    "ad5c8ee2c609ab7eb0dfa651e52560265fbaeeaa3ceb9176829388385a9e3167"
    "1bddd35376c19468f951b3a1fa5fa002458f431d7f099ff8691ef2527907b7e1"
    "03142a667d7f838e98a1adbde1e4ff11475c8489939eaabacef3404255577080"
    "81878ab9c3c8c9f91f213f576569738a919ca5b5bbbfd1e0e8eaf40000000000"
    "000000000000000000000000000000000f1a283b",
};
/* hedged (hedged), SHA3-256 f1c6653330a9a4fdd6ca90df94bbd1ffb40d3bbd38517621e7728b9a84b44fcc */
static const char *t_sig_hedged[2] = {
    "8cfa0891e40640f054eef67a1aa33805ef7ca12f4b7fd98784e24496fedd920e"
    "0e58133234d33b3ef1c652afeade189f2bad439330c629946215e57e871a6647"
    "4345799326ac17214029f26d70f3426a8882f006f4a9564652e4523c87bb7a69"
    "6384764e1f5ae804839e110d2906a744cd933563b6aa50f5c2a053d6234c4c03"
    "19f3b0f70a0bccbca5fb9b2901a9a13a29b22f686a5635b3467a1e1d4f204a4d"
    "a5bc5f767122c5004bbf82467fd9401b3573d2c11e4153cd127190b636cc6e61"
    "e407c8567dd6d68bd25f1b78673b11182d56c24414b2329e4bc997f53d3c5868"
    "7965270eca2539b25c1184839d5f84943b13ac60c12429548c7ee5fdc6aba89f"
    "9cdedb67faeb473b7897ee5f18e3d5d5a667a653b7ee6ef31b8c1a842b36cc2d"
    "4a5a3420f025fb647a1240e40b83820b15ca5d7dfb541f174b0a96973005fb61"
    "46b33828a7669c61e3deb198b6877163515f55709d7cb724bf34eb8337bed5ab"
    "b295a8c30dc19074621fc55c364189e30a2c09cc31df125dc8f4a2af1b998ae6"
    "9e1165f382fb26fdbfff5833df78cc61bcc4c17f2526305d0d2fb045109a7593"
    "41a3dd17a7a26cc87be76a9fd53b9340e8047a73d705740963146f137322a214"
    "e915bfa06d79bf739d6549e8804cebd43aa98a75a031c6261d30744f7fa28c53"
    "731046fd24ca06637d5028e0b68f13ccf18fb928069396f534fe70e2fa5de0e1"
    "ccf5bd9e649c9957251e9d20b5608dad8c596b4e9c385bb85f29f7a9d9a55491"
    "0eab31ec9516f96f04cc8179000d2aa0256d43303b9c3897abe812013a18ec8d"
    "2ec32ce736289d4e6bd58f3142a34926a71705637ff1ccbe46ae3ad5b7466bc3"
    "2ba4e16807af6cf1427305bfa52a920d71baa0166fbafcff23e567661c609836"
    "53fdf1c0c034682433b0a635910792c50f852c0a682d926949efb5121d862208"
    "24991e6181eb5ba81c281179abda723b77a95e6ebfa87a6803af601e722ac03a"
    "3e106076a1d796466f49e31865bc60f491c076a0c38ce04d57c1fd3b4762323f"
    "38bb49e7b5be42e25fadb465e7182d312efbbf66361c13f9ca4d9107223f349f"
    "b07d3c1e5ad29a917e24fb8a69ef9d6a2c4ed319e01e7a8d4860abcb2f631eec"
    "e40f31204da2123a4cd22858af485c8e4db98de88af73c886b1f830af446fef6"
    "b8333673949e2d78ee3b6014e2bb9a89e366bca909037ab6d51f1be33f5548d6"
    "cbea44b3f745b37f6d43ac597df5c6e5970685065fd18511a33df34a4fe5980c"
    "6f549e6710877e825430d3586b8744aaa49cf04daf67b3f08c7c65491341758e"
    "b051e517ebb0cea2d9ec1ee0e860902098b27b80a01a4b07320b47b513fbafea"
    "950cbe591f2cbdc2ad28ddab1126d72482d44d745e8b775b8878a91296b072ed"
    "c83d19614c3a29c557d1fd37a071b72e967536c4d1cdf296a04bac66ff17b996"
    "93395b0bc3c3104411df37e679d0d1e16d8c9cb3f16bd9d1d7b45843bb806d94"
    "670aeae878c4e98e3a4560689f96debf4960ab6676fb3cd82be169584e86e7dd"
    "0a7db3a2772ee7e031088d28dbb2719fa3456ea41b6afa6439db8f9e70fd4ed5"
    "0e97889737a65a4ffb28e2ef32b62a4ce81a4cf591c30c935fb155139ad8267e"
    "f9f54b65a784f063880aace41434ff2fbc97b3268318ef45e55f61f0dcfbd63c"
    "827ac985b164e37bed1ae84d66c403be365727a8cfd14df91d8750ddc9d7e3ec",
    "e66ca94df09caaa625a1720a4b481b7515dc472937d3cf422084dfbf77555c44"
    "8a012c7c4c98c5ed0a4307efefd42bf3459a90b15c83a0b9b815c45c7b3911e7"
    "df5805494b873df1a0ebbae309b2f93b944d8e73d4b9ff14a00e89ebb8a94ccb"
    "773c5706f403327b0598490735e65b28104d942e740870042168b0fb0bdc2b98"
    "99b039350137d3c3844bdce8f02526a048bd3d783ae0f60973b92ca8f5fb1e37"
    "94de388cd4eb65c2a81a6e0d37b901471ed467f3a358c9f4c5936c31e4fc70d3"
    "0c39a17adc3aeaa294db89ed2d2e4f2fbc21c1614fb8907735aa25232f46b238"
    "c5fdec981d0349ddb235fcc83cdc820e9aff497694e79b91f6bcd44885f7eaaa"
    "5c33c1506bd9a8ddf5c8722c8c877408dcd9073eaac2004cc1440b48fc44aab2"
    "368db400c23f47b0a124410ae8cf595c06f9222dfe9adcb58bc624a2e2a17043"
    "f01a4fdfffd8bfbf5766002f16618425d3c9168d7cbcc343ba9e5dd9394572db"
    "4a5604d76a4407f8ce82fc1d299ba3350b253c0326e0eb9a516af3ee78645ee1"
    "f6a50e5d51c7f41232eb3c810571e6da38875945ad135763b695dd0358256bde"
    "2e4d41b694ec4a624c0a790e67d598bc83fb1c7a2db8426ea4a5f66122cccd1b"
    "0a07407d9ce53119de44baed8307a21cbfb07f0a350261f67f14391c68e83ca9"
    "e059b1140df60608deec2ac68f60f40adac331b88cf64f178a9a05b09672be02"
    "bb24d162cc644b1276a52de1bb742ed55dc39f8224f7355c2cb6d55003d03fe3"
    "23add648be58f79d08a158e1fc644ca29e4d23838e45228e17711c4968755a86"
    "73d2af5e731d461ec2846dc8135fe18358e89711b45f90d73c7583c72d56e0fd"
    "933e7964a3bfa65d5c085ceb5f8ff2d0bcd71fbf2ed0df377aa47c2dba6fb342"
    "e8497dfe01dcdd6e126f5b086ed5fc68518c08d3b447ddbd914a4ecc118c2632"
    "ce4e4e733d259d118c6d0f28b4fc2d10bcf1830965d6c892c3628b6c7b67b582"
    "d8233770dbef6b2fbc451619da4d7d260a691463ceb6ea009d3ac938e372c5b3"
    "4cbc1c4ce628432f322fc4da39f77dc74357a76686de6139d70e35f980178a34"
    "75ca79dcfbd79ae5313a4e08d3e3a9be6e9c9343c8cab19deff95fe65daa8a43"
    "c81b39481be2248f20bc9defd35cde115f135ad84d03cb587e8079c8f9fa50f9"
    "754c4d097c663bfcb8d039d262c20466cf55f8749fec1da03ff1a5aa61b4ee49"
    "c98c8008df7a87c5698e768994f0dcce2d358186b01f2068879b2eed2e4e01a0"
    "8cfe2b8019e089b45c3fd28414aee47d24b81927cf5a61c38ac35960294b4a86"
    "a447da444cd22e83cfd029b3abfa0ba1f83ed872d5e2c173c951a5d53ed218c1"
    "7e81e64e75a410e6e88ea1e8bdbeed7950e28eaf06de1b40b9a8e176bd97fafc"
    "b0af732146cab04777fcfa1a937b362e560c4f0aab304bef865e8ce3b0037798"
    "843ae834f399a16c0dc1781273c844b891c80c3d4e0049b041c0e68e96b6ec2c"
    "f7764554ee8f978dc830f61f7e416623bcd562a8066db45cddf2d938b9463a5c"
    "e4d10ff5eddb6400c98fbea0192fcc01b1a7d4de4f488d474e8e182f94f65404"
    "4a4c5051808c94999cb2b9bac3dd071f2537676d9d9eb8d4dae9feff04061437"
    "4954667582a1bbc8cad7e2eef1f7f9080e17224b628d97add0d9f2f600000000"
    "000000000000000000000000000000000e1c2f3c",
};

/** A fixture: key seed (t_kg_oracle row), signature, and the message / context
 * byte patterns (i * mul + add) & 255 used by `oracle/sig.sh`. */
typedef struct {
  const char *const *sig;
  size_t kg;
  size_t ctx_len, ctx_mul, ctx_add;
  size_t msg_len, msg_mul, msg_add;
} t_sig_fixture_s;

static const t_sig_fixture_s t_sig_fixtures[] = {
    {t_sig_empty, 0, 0, 0, 0, 0, 0, 0},       /* ctx "", msg "" */
    {t_sig_ctx2, 0, 2, 255, 0, 3, 1, 0x61},   /* ctx 00ff, msg "abc" */
    {t_sig_ctxmax, 2, 255, 1, 0, 1000, 7, 3}, /* ctx 255 B, msg 1000 B */
    {t_sig_hedged, 3, 2, 3, 0x66, 33, 13, 5}, /* ctx "fi", hedged */
};
#define T_SIG_FIXTURES (sizeof(t_sig_fixtures) / sizeof(t_sig_fixtures[0]))

/** Loaded fixture: key pair, signature and message / context buffers. */
typedef struct {
  uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES];
  uint8_t sig[FIO_MLDSA44_SIGBYTES + 1]; /* + 1: over-length view */
  uint8_t msg[1001];
  uint8_t ctx[256];
  uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES];
  fio_mldsa_msg_s m;
} t_sig_case_s;

FIO_SFUNC void t_pattern(uint8_t *out, size_t len, size_t mul, size_t add) {
  for (size_t i = 0; i < len; ++i)
    out[i] = (uint8_t)((i * mul + add) & 255);
}

/** A buffer view (no compound literal: the test also builds as C++). */
FIO_SFUNC fio_ubuf_info_s t_ub(const void *buf, size_t len) {
  fio_ubuf_info_s r;
  r.len = len;
  r.buf = (unsigned char *)buf;
  return r;
}

FIO_SFUNC void t_sig_load(t_sig_case_s *c, size_t i) {
  const t_sig_fixture_s *f = t_sig_fixtures + i;
  uint8_t seed[32];
  size_t half = 0;
  FIO_MEMSET(c, 0, sizeof(*c));
  t_hex(seed, t_kg_oracle[f->kg][0], 32);
  FIO_ASSERT(!fio_mldsa44_keypair_derand(c->pk, c->sk, seed), "keygen failed");
  while (f->sig[0][2 * half])
    ++half;
  t_hex(c->sig, f->sig[0], half);
  t_hex(c->sig + half, f->sig[1], FIO_MLDSA44_SIGBYTES - half);
  FIO_ASSERT(!f->sig[1][2 * (FIO_MLDSA44_SIGBYTES - half)],
             "fixture %zu length",
             i);
  t_pattern(c->msg, f->msg_len, f->msg_mul, f->msg_add);
  t_pattern(c->ctx, f->ctx_len, f->ctx_mul, f->ctx_add);
  c->m.msg = t_ub(f->msg_len ? c->msg : NULL, f->msg_len);
  c->m.ctx = t_ub(f->ctx_len ? c->ctx : NULL, f->ctx_len);
}

FIO_SFUNC int t_vf(const t_sig_case_s *c, size_t sig_len, fio_mldsa_msg_s m) {
  return fio_mldsa44_verify(t_ub(c->sig, sig_len), c->pk, m);
}

/** Flips bit `bit` of `buf[at]`, checks that verification fails, restores. */
#define T_FLIP(buf, at, bit, msg_)                                             \
  do {                                                                         \
    (buf)[at] ^= (uint8_t)(1U << (bit));                                       \
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, c->m) == -1,                      \
               "fixture %zu: %s accepted",                                     \
               i,                                                              \
               msg_);                                                          \
    (buf)[at] ^= (uint8_t)(1U << (bit));                                       \
  } while (0)

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_verify)(void) {
  static t_sig_case_s cs, copy;
  static fio___mldsa_sig_s s;
  static uint8_t re[FIO_MLDSA44_SIGBYTES];
  t_sig_case_s *c = &cs;
  const size_t hint_at = FIO_MLDSA44_SIGBYTES - (T_OMEGA + 4);

  for (size_t i = 0; i < T_SIG_FIXTURES; ++i) {
    size_t ones = 0;
    t_sig_load(c, i);
    copy = cs;
    FIO_ASSERT(!t_vf(c, FIO_MLDSA44_SIGBYTES, c->m),
               "OpenSSL fixture %zu not verified",
               i);
    FIO_ASSERT(!FIO_MEMCMP(&copy, &cs, sizeof(cs)), "verify wrote its inputs");
    /* the fixture decodes canonically and carries hints */
    FIO_ASSERT(!fio___mldsa_sig_decode(&s, c->sig), "fixture hint malformed");
    fio___mldsa_sig_encode(re, &s);
    FIO_ASSERT(!FIO_MEMCMP(re, c->sig, sizeof(re)), "sig re-encode differs");
    for (size_t k = 0; k < 4; ++k)
      for (size_t n = 0; n < T_N; ++n)
        ones += (size_t)s.h[k].c[n];
    FIO_ASSERT(ones && ones == c->sig[FIO_MLDSA44_SIGBYTES - 1],
               "fixture %zu: hint count %zu",
               i,
               ones);

    /* tampering: c~, z (first / last byte), pk (rho / t1) */
    T_FLIP(c->sig, 0, 0, "c~ flip");
    T_FLIP(c->sig, 31, 7, "c~ flip (last byte)");
    T_FLIP(c->sig, 32, 0, "z flip");
    T_FLIP(c->sig, hint_at - 1, 3, "z flip (last byte)");
    T_FLIP(c->pk, 0, 0, "pk rho flip");
    T_FLIP(c->pk, FIO_MLDSA44_PUBLICKEYBYTES - 1, 1, "pk t1 flip");
    /* a different, well-formed hint: move the first index of polynomial 0
     * to the next position (still strictly increasing) */
    {
      const size_t end0 = c->sig[hint_at + T_OMEGA];
      const uint8_t save = c->sig[hint_at];
      const size_t limit = end0 > 1 ? c->sig[hint_at + 1] : T_N;
      if (end0 && save + 1U < limit) {
        c->sig[hint_at] = (uint8_t)(save + 1);
        FIO_ASSERT(!fio___mldsa_sig_decode(&s, c->sig), "moved hint invalid");
        FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, c->m) == -1,
                   "fixture %zu: moved hint accepted",
                   i);
        c->sig[hint_at] = save;
      }
    }
    /* malformed hints (rejected by sigDecode): count > omega, nonzero
     * padding, repeated index */
    {
      uint8_t save[T_OMEGA + 4];
      FIO_MEMCPY(save, c->sig + hint_at, sizeof(save));
      c->sig[FIO_MLDSA44_SIGBYTES - 1] = T_OMEGA + 1;
      FIO_ASSERT(fio___mldsa_sig_decode(&s, c->sig) == -1 &&
                     t_vf(c, FIO_MLDSA44_SIGBYTES, c->m) == -1,
                 "hint count > omega accepted");
      FIO_MEMCPY(c->sig + hint_at, save, sizeof(save));
      if (ones < T_OMEGA) {
        c->sig[hint_at + T_OMEGA - 1] = 1;
        FIO_ASSERT(fio___mldsa_sig_decode(&s, c->sig) == -1 &&
                       t_vf(c, FIO_MLDSA44_SIGBYTES, c->m) == -1,
                   "nonzero hint padding accepted");
        FIO_MEMCPY(c->sig + hint_at, save, sizeof(save));
      }
      if (c->sig[hint_at + T_OMEGA] > 1) {
        c->sig[hint_at + 1] = c->sig[hint_at];
        FIO_ASSERT(fio___mldsa_sig_decode(&s, c->sig) == -1 &&
                       t_vf(c, FIO_MLDSA44_SIGBYTES, c->m) == -1,
                   "repeated hint index accepted");
        FIO_MEMCPY(c->sig + hint_at, save, sizeof(save));
      }
    }
    /* z with |z| = gamma1 - beta, re-encoded (decodes, fails the bound) */
    FIO_ASSERT(!fio___mldsa_sig_decode(&s, c->sig), "decode");
    s.z[1].c[7] = T_GAMMA1 - 78;
    fio___mldsa_sig_encode(re, &s);
    FIO_ASSERT(fio_mldsa44_verify(t_ub(re, sizeof(re)), c->pk, c->m) == -1,
               "z out of range accepted");
    /* message and context binding */
    {
      fio_mldsa_msg_s m = c->m;
      m.msg.len = c->m.msg.len + 1;
      m.msg.buf = c->msg;
      FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "longer msg accepted");
      m = c->m;
      m.ctx.len = c->m.ctx.len ? c->m.ctx.len - 1 : 1;
      m.ctx.buf = c->ctx;
      FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "other ctx accepted");
      m.msg = c->m.ctx; /* context bytes are not message bytes */
      m.ctx = c->m.msg;
      if (c->m.msg.len <= 255 && (c->m.msg.len || c->m.ctx.len))
        FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1,
                   "msg / ctx swap accepted");
      if (c->m.msg.len)
        T_FLIP(c->msg, c->m.msg.len - 1, 0, "msg flip");
      if (c->m.ctx.len)
        T_FLIP(c->ctx, 0, 5, "ctx flip");
    }
    /* signature length boundary */
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES - 1, c->m) == -1, "short sig");
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES + 1, c->m) == -1, "long sig");
    FIO_ASSERT(t_vf(c, 0, c->m) == -1, "empty sig");
    FIO_ASSERT(!t_vf(c, FIO_MLDSA44_SIGBYTES, c->m), "fixture %zu lost", i);
    FIO_ASSERT(!FIO_MEMCMP(&copy, &cs, sizeof(cs)), "inputs not restored");
  }

  /* empty views: NULL and non-NULL zero-length buffers are the same input */
  t_sig_load(c, 0);
  {
    fio_mldsa_msg_s m;
    FIO_MEMSET(&m, 0, sizeof(m));
    FIO_ASSERT(!t_vf(c, FIO_MLDSA44_SIGBYTES, m), "zeroed msg struct");
    m.msg = t_ub(c->msg, 0);
    m.ctx = t_ub(c->ctx, 0);
    FIO_ASSERT(!t_vf(c, FIO_MLDSA44_SIGBYTES, m), "empty non-NULL views");
    /* NULL buffer with a length, context too long */
    m.msg = t_ub(NULL, 1);
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "NULL msg, len 1");
    m.msg = t_ub(NULL, 0);
    m.ctx = t_ub(NULL, 1);
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "NULL ctx, len 1");
    m.ctx = t_ub(c->ctx, 256);
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "ctx 256 accepted");
    /* NULL signature / key */
    FIO_ASSERT(
        fio_mldsa44_verify(t_ub(NULL, FIO_MLDSA44_SIGBYTES), c->pk, c->m) == -1,
        "NULL sig");
    FIO_ASSERT(fio_mldsa44_verify(t_ub(c->sig, FIO_MLDSA44_SIGBYTES),
                                  NULL,
                                  c->m) == -1,
               "NULL pk");
    /* overlapping inputs are read-only: msg view over the signature */
    m.ctx = t_ub(NULL, 0);
    m.msg = t_ub(c->sig, FIO_MLDSA44_SIGBYTES);
    copy = cs;
    FIO_ASSERT(t_vf(c, FIO_MLDSA44_SIGBYTES, m) == -1, "overlap accepted");
    FIO_ASSERT(!FIO_MEMCMP(&copy, &cs, sizeof(cs)), "overlap wrote input");
  }
  t_pool_all_zero();
}
#undef T_FLIP

/** |z| < gamma1 - beta boundaries and the shared mu hashing. */
FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_verify_parts)(void) {
  static fio___mldsa_poly_s z[4];
  const int32_t b = T_GAMMA1 - 78; /* gamma1 - beta */
  FIO_MEMSET(z, 0, sizeof(z));
  FIO_ASSERT(fio___mldsa_z_ok(z), "zero z rejected");
  for (size_t i = 0; i < 4; ++i) {
    const size_t n = (i * 97 + 255) & 255;
    z[i].c[n] = b - 1;
    FIO_ASSERT(fio___mldsa_z_ok(z), "gamma1 - beta - 1 rejected");
    z[i].c[n] = 1 - b;
    FIO_ASSERT(fio___mldsa_z_ok(z), "-(gamma1 - beta - 1) rejected");
    z[i].c[n] = b;
    FIO_ASSERT(!fio___mldsa_z_ok(z), "gamma1 - beta accepted");
    z[i].c[n] = -b;
    FIO_ASSERT(!fio___mldsa_z_ok(z), "-(gamma1 - beta) accepted");
    z[i].c[n] = T_GAMMA1;
    FIO_ASSERT(!fio___mldsa_z_ok(z), "gamma1 accepted");
    z[i].c[n] = 1 - T_GAMMA1;
    FIO_ASSERT(!fio___mldsa_z_ok(z), "1 - gamma1 accepted");
    z[i].c[n] = 0;
  }
  /* mu = H(tr || 0 || |ctx| || ctx || M, 64), from one contiguous input */
  {
    uint8_t tr[64], in[64 + 2 + 255 + 40], mu[64], want[64];
    fio_mldsa_msg_s m;
    fio_rand_bytes(tr, sizeof(tr));
    for (size_t cl = 0; cl < 256; cl += 51) {
      const size_t ml = cl % 40;
      FIO_MEMCPY(in, tr, 64);
      in[64] = 0;
      in[65] = (uint8_t)cl;
      fio_rand_bytes(in + 66, cl + ml);
      m.ctx = t_ub(in + 66, cl);
      m.msg = t_ub(in + 66 + cl, ml);
      fio___mldsa_mu(mu, tr, m);
      fio_shake256(want, 64, in, 66 + cl + ml);
      FIO_ASSERT(!FIO_MEMCMP(mu, want, 64), "mu mismatch (ctx %zu)", cl);
    }
  }
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_verify_pool)(void) {
  static t_sig_case_s c;
  t_pool_wait_s wait = {.pk = c.pk, .sig = c.sig, .operation = 3};
  t_sig_load(&c, 1);
  wait.m = c.m;
  t_pool_wait(&wait);
}

typedef struct {
  const t_sig_case_s *c;
  size_t ok;
  size_t threads; /* start barrier target */
} t_vf_thread_s;

static void *t_vf_thread(void *arg) {
  t_vf_thread_s *v = (t_vf_thread_s *)arg;
  size_t ready;
  fio_atomic_add(&t_kg_ready, 1);
  for (;;) {
    fio_atomic_load(ready, &t_kg_ready);
    if (ready >= v->threads)
      break;
    fio_thread_yield();
  }
  for (size_t i = 0; i < 6; ++i) {
    for (size_t f = 0; f < T_SIG_FIXTURES; ++f) {
      FIO_ASSERT(!t_vf(v->c + f, FIO_MLDSA44_SIGBYTES, v->c[f].m),
                 "concurrent verify failed");
      ++v->ok;
    }
  }
  return NULL;
}

/** Concurrent verification alone (4 threads), then mixed with key generation
 * (4 verify + 4 keygen threads); every call must succeed. */
FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_verify_threads)(void) {
  static t_sig_case_s cs[T_SIG_FIXTURES];
  static uint8_t pk[4][FIO_MLDSA44_PUBLICKEYBYTES];
  static uint8_t sk[4][FIO_MLDSA44_SECRETKEYBYTES];
  uint8_t seeds[4][32];
  t_vf_thread_s v[4];
  t_kg_thread_s k[4];
  fio_thread_t th[8];
  for (size_t f = 0; f < T_SIG_FIXTURES; ++f)
    t_sig_load(cs + f, f);
  for (size_t i = 0; i < 4; ++i) {
    fio_rand_bytes(seeds[i], 32);
    FIO_ASSERT(!fio_mldsa44_keypair_derand(pk[i], sk[i], seeds[i]),
               "keygen failed");
  }
  for (size_t pass = 0; pass < 2; ++pass) {
    const size_t n = pass ? 8 : 4;
    size_t ok = 0;
    fio_atomic_store(&t_kg_ready, 0);
    for (size_t i = 0; i < 4; ++i) {
      FIO_MEMSET(v + i, 0, sizeof(v[i]));
      v[i].c = cs;
      v[i].threads = n;
      FIO_ASSERT(!fio_thread_create(th + i, t_vf_thread, v + i),
                 "thread create");
      if (!pass)
        continue;
      FIO_MEMSET(k + i, 0, sizeof(k[i]));
      k[i].pk = pk[i];
      k[i].sk = sk[i];
      k[i].seed = seeds[i];
      k[i].threads = n;
      FIO_ASSERT(!fio_thread_create(th + 4 + i, t_kg_thread, k + i),
                 "thread create");
    }
    for (size_t i = 0; i < n; ++i)
      fio_thread_join(th + i);
    for (size_t i = 0; i < 4; ++i)
      ok += v[i].ok + (pass ? k[i].ok : 0);
    FIO_ASSERT(ok == 4 * 6 * T_SIG_FIXTURES + (pass ? 4 * 6 : 0),
               "concurrent verify pass lost operations");
    t_pool_all_zero();
  }
}

/* *****************************************************************************
Signing (public API and the private fixed-rnd / attempt-cap entry point)
***************************************************************************** */

/** Fills `sig`, runs `expr` and checks -1 with `sig` zeroed. */
#define T_SIGN_FAIL(sig, expr, msg_)                                           \
  do {                                                                         \
    FIO_MEMSET((sig), 0xAA, FIO_MLDSA44_SIGBYTES);                             \
    FIO_ASSERT((expr) == -1, "%s: not -1", msg_);                              \
    FIO_ASSERT(t_all((sig), FIO_MLDSA44_SIGBYTES, 0),                          \
               "%s: sig not zeroed",                                           \
               msg_);                                                          \
  } while (0)

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_sign)(void) {
  static t_sig_case_s cs;
  static uint8_t sig[FIO_MLDSA44_SIGBYTES], sig2[FIO_MLDSA44_SIGBYTES];
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES];
  static uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES], sk2[sizeof(sk)];
  static uint8_t msg[1001], ctx[256];
  static const uint8_t zero[32] = {0};
  const size_t ctx_lens[] = {0, 1, 255};
  const size_t msg_lens[] = {0, 1, 1000};
  fio_mldsa_msg_s m;
  size_t att;

  /* rnd = 0^32 reproduces the deterministic OpenSSL fixtures (0 .. 2) */
  for (size_t i = 0; i < 3; ++i) {
    t_sig_load(&cs, i);
    FIO_MEMSET(sig, 0xAA, sizeof(sig));
    FIO_ASSERT(!fio___mldsa_sign(sig, cs.sk, cs.m, zero, 1024, &att),
               "fixture %zu: signing failed",
               i);
    FIO_ASSERT(att >= 1 && att <= 1024, "attempt count %zu", att);
    FIO_ASSERT(!FIO_MEMCMP(sig, cs.sig, sizeof(sig)),
               "fixture %zu: signature != OpenSSL deterministic signature",
               i);
  }
  /* the hedged fixture's key signs hedged; both signatures verify */
  t_sig_load(&cs, 3);
  FIO_ASSERT(!fio_mldsa44_sign(sig, cs.sk, cs.m), "hedged signing failed");
  FIO_ASSERT(!fio_mldsa44_verify(t_ub(sig, sizeof(sig)), cs.pk, cs.m),
             "hedged signature not verified");

  /* round trips over context / message boundaries (fresh key pair) */
  FIO_ASSERT(!fio_mldsa44_keypair(pk, sk), "keygen failed");
  for (size_t ci = 0; ci < 3; ++ci) {
    for (size_t mi = 0; mi < 3; ++mi) {
      const size_t cl = ctx_lens[ci], ml = msg_lens[mi];
      fio_rand_bytes(ctx, cl);
      fio_rand_bytes(msg, ml);
      m.ctx = t_ub(cl ? ctx : NULL, cl);
      m.msg = t_ub(ml ? msg : NULL, ml);
      FIO_ASSERT(!fio_mldsa44_sign(sig, sk, m), "sign (%zu, %zu)", cl, ml);
      FIO_ASSERT(!fio_mldsa44_verify(t_ub(sig, sizeof(sig)), pk, m),
                 "round trip (%zu, %zu) not verified",
                 cl,
                 ml);
      m.msg = t_ub(msg, ml + 1); /* one more message byte */
      FIO_ASSERT(fio_mldsa44_verify(t_ub(sig, sizeof(sig)), pk, m) == -1,
                 "longer message accepted");
      m.msg = t_ub(ml ? msg : NULL, ml);
      m.ctx = t_ub(ctx, cl ? cl - 1 : 1); /* another context */
      FIO_ASSERT(fio_mldsa44_verify(t_ub(sig, sizeof(sig)), pk, m) == -1,
                 "other context accepted");
    }
  }
  /* empty non-NULL views equal NULL views; fixed rnd is deterministic */
  m.msg = t_ub(msg, 0);
  m.ctx = t_ub(ctx, 0);
  FIO_ASSERT(!fio___mldsa_sign(sig, sk, m, zero, 1024, NULL), "sign failed");
  FIO_MEMSET(&m, 0, sizeof(m));
  FIO_ASSERT(!fio___mldsa_sign(sig2, sk, m, zero, 1024, NULL), "sign failed");
  FIO_ASSERT(!FIO_MEMCMP(sig, sig2, sizeof(sig)), "empty views differ");

  /* argument failures: -1, non-NULL sig zeroed */
  FIO_ASSERT(fio_mldsa44_sign(NULL, sk, m) == -1, "NULL sig");
  FIO_ASSERT(fio_mldsa44_sign(NULL, NULL, m) == -1, "NULL sig and sk");
  T_SIGN_FAIL(sig, fio_mldsa44_sign(sig, NULL, m), "NULL sk");
  m.ctx = t_ub(ctx, 256);
  T_SIGN_FAIL(sig, fio_mldsa44_sign(sig, sk, m), "ctx 256");
  m.ctx = t_ub(NULL, 1);
  T_SIGN_FAIL(sig, fio_mldsa44_sign(sig, sk, m), "NULL ctx, len 1");
  m.ctx = t_ub(NULL, 0);
  m.msg = t_ub(NULL, 1);
  T_SIGN_FAIL(sig, fio_mldsa44_sign(sig, sk, m), "NULL msg, len 1");
  m.msg = t_ub(NULL, 0);

  /* malformed secret keys (G1): coefficient 2 - v for 3-bit v; v > 4 bad */
  {
    const size_t at[] = {128, 128 + 4 * 96 + 95}; /* s1[0].c[0], s2[0].c[255] */
    const unsigned shift[] = {0, 5};
    for (size_t k = 0; k < 2; ++k) {
      for (unsigned v = 4; v < 8; ++v) {
        FIO_MEMCPY(sk2, sk, sizeof(sk));
        sk2[at[k]] =
            (uint8_t)((sk2[at[k]] & ~(7U << shift[k])) | (v << shift[k]));
        if (v == 4) { /* -2 is in range: signs (with a key not matching pk) */
          FIO_ASSERT(!fio_mldsa44_sign(sig, sk2, m), "eta = -2 rejected");
          continue;
        }
        T_SIGN_FAIL(sig,
                    fio___mldsa_sign(sig, sk2, m, zero, 1024, &att),
                    "malformed sk");
        FIO_ASSERT(!att, "malformed sk ran %zu attempts", att);
      }
    }
  }

  /* attempt cap: 0 and > 1024 fail without an attempt */
  T_SIGN_FAIL(sig, fio___mldsa_sign(sig, sk, m, zero, 0, &att), "cap 0");
  FIO_ASSERT(!att, "cap 0 ran attempts");
  T_SIGN_FAIL(sig, fio___mldsa_sign(sig, sk, m, zero, 1025, &att), "cap 1025");
  FIO_ASSERT(!att, "cap 1025 ran attempts");
  /* a message whose rnd = 0 signature needs at least two attempts: cap - 1
   * fails (zeroed), success on the last permitted attempt counts */
  {
    size_t need = 0;
    m.msg = t_ub(msg, 1);
    for (unsigned b = 0; b < 256 && need < 2; ++b) {
      msg[0] = (uint8_t)b;
      FIO_ASSERT(!fio___mldsa_sign(sig2, sk, m, zero, 1024, &need), "sign");
    }
    FIO_ASSERT(need >= 2, "no multi-attempt signature in 256 messages");
    T_SIGN_FAIL(sig,
                fio___mldsa_sign(sig, sk, m, zero, need - 1, &att),
                "cap below the needed attempts");
    FIO_ASSERT(att == need - 1, "ran %zu of %zu attempts", att, need - 1);
    t_pool_all_zero();
    FIO_ASSERT(!fio___mldsa_sign(sig, sk, m, zero, need, &att) && att == need,
               "last permitted attempt not accepted");
    FIO_ASSERT(!FIO_MEMCMP(sig, sig2, sizeof(sig)), "capped signature differs");
    FIO_ASSERT(!fio_mldsa44_verify(t_ub(sig, sizeof(sig)), pk, m),
               "capped signature not verified");
  }
  fio_secure_zero(sk, sizeof(sk));
  fio_secure_zero(sk2, sizeof(sk2));
  t_pool_all_zero();
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_sign_pool)(void) {
  static t_sig_case_s c;
  static uint8_t sig[FIO_MLDSA44_SIGBYTES];
  t_pool_wait_s wait = {.sk = c.sk, .sig = sig, .operation = 4};
  t_sig_load(&c, 1);
  wait.m = c.m;
  FIO_MEMSET(sig, 0xAA, sizeof(sig));
  t_pool_wait(&wait);
  FIO_ASSERT(!fio_mldsa44_verify(t_ub(sig, sizeof(sig)), c.pk, c.m),
             "resumed signature not verified");
  t_pool_all_zero();
}

typedef struct {
  const t_sig_case_s *c;
  size_t ok;
  size_t threads; /* start barrier target */
} t_sg_thread_s;

/** Signs each fixture's message with its key, then verifies the result. */
static void *t_sg_thread(void *arg) {
  t_sg_thread_s *v = (t_sg_thread_s *)arg;
  uint8_t sig[FIO_MLDSA44_SIGBYTES];
  size_t ready;
  fio_atomic_add(&t_kg_ready, 1);
  for (;;) {
    fio_atomic_load(ready, &t_kg_ready);
    if (ready >= v->threads)
      break;
    fio_thread_yield();
  }
  for (size_t f = 0; f < T_SIG_FIXTURES; ++f) {
    const t_sig_case_s *c = v->c + f;
    FIO_MEMSET(sig, 0xAA, sizeof(sig));
    FIO_ASSERT(!fio_mldsa44_sign(sig, c->sk, c->m),
               "concurrent signing failed");
    FIO_ASSERT(!fio_mldsa44_verify(t_ub(sig, sizeof(sig)), c->pk, c->m),
               "concurrent signature not verified");
    ++v->ok;
  }
  return NULL;
}

/** Concurrent signing (4 threads), then mixed with verification
 * (4 sign + 4 verify threads); every call must succeed. */
FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_sign_threads)(void) {
  static t_sig_case_s cs[T_SIG_FIXTURES];
  t_sg_thread_s s[4];
  t_vf_thread_s v[4];
  fio_thread_t th[8];
  for (size_t f = 0; f < T_SIG_FIXTURES; ++f)
    t_sig_load(cs + f, f);
  for (size_t pass = 0; pass < 2; ++pass) {
    const size_t n = pass ? 8 : 4;
    size_t ok = 0;
    fio_atomic_store(&t_kg_ready, 0);
    for (size_t i = 0; i < 4; ++i) {
      FIO_MEMSET(s + i, 0, sizeof(s[i]));
      s[i].c = cs;
      s[i].threads = n;
      FIO_ASSERT(!fio_thread_create(th + i, t_sg_thread, s + i),
                 "thread create");
      if (!pass)
        continue;
      FIO_MEMSET(v + i, 0, sizeof(v[i]));
      v[i].c = cs;
      v[i].threads = n;
      FIO_ASSERT(!fio_thread_create(th + 4 + i, t_vf_thread, v + i),
                 "thread create");
    }
    for (size_t i = 0; i < n; ++i)
      fio_thread_join(th + i);
    for (size_t i = 0; i < 4; ++i)
      ok += s[i].ok + (pass ? v[i].ok : 0);
    FIO_ASSERT(ok == 4 * T_SIG_FIXTURES * (pass ? 7 : 1),
               "concurrent sign pass lost operations");
    t_pool_all_zero();
  }
}
#undef T_SIGN_FAIL

int main(void) {
  FIO_NAME_TEST(stl, mldsa_arith)();
  FIO_NAME_TEST(stl, mldsa_ntt)();
  FIO_NAME_TEST(stl, mldsa_rounding)();
  FIO_NAME_TEST(stl, mldsa_packing)();
  FIO_NAME_TEST(stl, mldsa_encodings)();
  FIO_NAME_TEST(stl, mldsa_hint_unpack)();
  FIO_NAME_TEST(stl, mldsa_samplers)();
  FIO_NAME_TEST(stl, mldsa_sample_in_ball)();
  FIO_NAME_TEST(stl, mldsa_keygen)();
  FIO_NAME_TEST(stl, mldsa_keygen_failure)();
  FIO_NAME_TEST(stl, mldsa_public_key)();
  FIO_NAME_TEST(stl, mldsa_keygen_threads)();
  FIO_NAME_TEST(stl, mldsa_verify_parts)();
  FIO_NAME_TEST(stl, mldsa_verify)();
  FIO_NAME_TEST(stl, mldsa_verify_pool)();
  FIO_NAME_TEST(stl, mldsa_verify_threads)();
  FIO_NAME_TEST(stl, mldsa_sign)();
  FIO_NAME_TEST(stl, mldsa_sign_pool)();
  FIO_NAME_TEST(stl, mldsa_sign_threads)();
  return 0;
}
