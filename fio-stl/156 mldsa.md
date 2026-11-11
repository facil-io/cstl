# ML-DSA-44

```c
#define FIO_MLDSA
#include "fio-stl.h"
```

ML-DSA is the FIPS 204 module-lattice digital signature algorithm. This module targets pure ML-DSA-44 (security category 2). HashML-DSA, ML-DSA-65/87, external-mu and streaming signing are out of scope.

Selecting `FIO_MLDSA` also selects SHAKE (`FIO_SHA3`) and the random module (`FIO_RAND`). It is also part of the `FIO_CRYPTO` bundle.

**Status:** this revision provides the ML-DSA-44 sizes, the message view type, key generation, signing and verification.

Key generation, deterministic-mode signatures (internal test hook) and signature verification in both directions have been cross-checked against OpenSSL.

During development, the implementation also passed all 70 pinned NIST ACVP-Server ML-DSA-44 pure-mode vectors (keyGen, deterministic and hedged sigGen, sigVer) and the pinned Wycheproof ML-DSA-44 sign and verify vectors. The `tests/mldsa-acvp` unit test re-checks 40 of the ACVP records offline (all 25 keyGen, 9 sigGen and 6 sigVer records). They come from a separately noticed NIST fixture in `tests/nist-acvp/`, which is test-only and not covered by the MIT license; see its `NOTICE.md`. The Wycheproof vectors are not shipped.

This is not a CAVP/CMVP validation, conformance or broad interoperability claim, and no constant-time or timing guarantee is made.

**Resources:** no heap memory.
- The static scratch pool is four 51,328-byte slots plus pool state per translation unit. On the tested 64-bit layouts (arm64, x86-64) this measured 205,376 bytes; the exact size depends on the ABI and alignment.
- Approximate stack use beyond the caller's frame was observed at about 3.4 KB for signing, 2.6 KB for verification and 2.0 KB for key generation (gcc and clang, -O0/-O3, arm64 and x86-64). These are observations on the tested configurations, not guarantees. `fio_mldsa44_public_key` was not measured by the stack probe; its static frames on macOS arm64 clang -O3 are 1,392 B plus 1,808 B for the shared derivation helper, plus SHAKE.
- Add the stack frames of the system RNG and `memcpy`/`memset`.

**Security note:** this implementation has not been independently audited.

## ML-DSA-44 Sizes

```c
#define FIO_MLDSA44_PUBLICKEYBYTES 1312
#define FIO_MLDSA44_SECRETKEYBYTES 2560
#define FIO_MLDSA44_SIGBYTES       2420
#define FIO_MLDSA44_SEEDBYTES      32
#define FIO_MLDSA_CONTEXT_MAX      255
```

Parameters: `n = 256`, `q = 8380417`, `d = 13`, `k = 4`, `l = 4`, `eta = 2`, `tau = 39`, `gamma1 = 2^17`, `gamma2 = (q - 1) / 88`, `omega = 80`.

## `fio_mldsa_msg_s`

```c
typedef struct {
  fio_ubuf_info_s msg;
  fio_ubuf_info_s ctx;
} fio_mldsa_msg_s;
```

A borrowed message and context string. Both views are read-only for the duration of a call. A view's buffer may be `NULL` only when its length is zero, so a zeroed struct means an empty message with an empty context. The context string may hold at most `FIO_MLDSA_CONTEXT_MAX` bytes.

## Key Generation

Key generation uses no heap memory. Its working set lives in one of four static scratch slots per translation unit (about 50 KiB each, sized by signing; about 200 KiB in total). A slot is checked out for the duration of one call and wiped before it is released.

Cleanup scope: the seed copy, SHAKE states, polynomial and product arrays and the scratch slot are wiped with `fio_secure_zero`. Small scalar, register and spill copies are not comprehensively erased, and caller-owned buffers (the seed passed to `fio_mldsa44_keypair_derand`, the returned `sk`) remain the caller's responsibility.

#### `fio_mldsa44_keypair`

```c
int fio_mldsa44_keypair(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                        uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]);
```

Generates a key pair (FIPS 204 Algorithm 1) from a fresh random 32 byte seed. The seed comes from `fio_rand_bytes_secure`, falling back to `fio_rand_bytes` if the secure source fails.

Returns `0` on success. Returns `-1` when an argument is `NULL`; on failure each non-`NULL` output is zeroed. `pk` and `sk` must not overlap.

#### `fio_mldsa44_keypair_derand`

```c
int fio_mldsa44_keypair_derand(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                               uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                               const uint8_t seed[FIO_MLDSA44_SEEDBYTES]);
```

Derives a key pair from a 32 byte seed (FIPS 204 Algorithm 6, `ML-DSA.KeyGen_internal`). The same seed always yields the same key pair. The seed is secret key material and should be protected like the secret key.

Returns `0` on success. Returns `-1` when an argument is `NULL`; on failure each non-`NULL` output is zeroed. `pk`, `sk` and `seed` must not overlap.

Example:

```c
uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES];
uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES];
if (fio_mldsa44_keypair(pk, sk))
  return -1; /* NULL argument */
/* ... */
fio_secure_zero(sk, sizeof(sk));
```

#### `fio_mldsa44_public_key`

```c
int fio_mldsa44_public_key(uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                           const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES]);
```

Derives the public key of an expanded secret key (the 2560 byte `skEncode` form, also called `expandedKey` in RFC 9881) and checks the key's t0 / tr consistency. It applies the FIPS 204 Algorithm 6 steps to the decoded key:

- rejects s1 / s2 coefficients outside [-2, 2];
- recomputes t = NTT⁻¹(ExpandA(ρ) ∘ NTT(s1)) + s2 and (t1, t0′) = Power2Round(t);
- encodes pk = pkEncode(ρ, t1);
- requires t0′ to equal the stored t0 and H(pk, 64) to equal the stored tr.

This is **not** full key validation. K and the originating seed cannot be checked from the expanded key, so a key with a replaced K still passes. When the seed is available, regenerate the key with `fio_mldsa44_keypair_derand` and compare it instead (RFC 9881 Section 8.2).

Returns `0` on success. Returns `-1` when an argument is `NULL` or when the key fails a check; on failure a non-`NULL` `pk` is zeroed. `pk` and `sk` must not overlap. Uses one scratch slot and no heap memory; the slot is wiped before release. The comparisons run over all fields without early exit, and the call makes one final validity decision.

## Signing

Signing uses one scratch slot from the same four-slot pool and no heap memory. Each attempt is wiped after rejection and the whole slot is wiped before release.

Cleanup scope: the decoded and NTT-transformed secret key, K, the random bytes, ρ″, SHAKE states and per-attempt data are wiped with `fio_secure_zero`. Small scalar, register and spill copies are not comprehensively erased; the caller's `sk` remains the caller's responsibility.

#### `fio_mldsa44_sign`

```c
int fio_mldsa44_sign(uint8_t sig[FIO_MLDSA44_SIGBYTES],
                     const uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES],
                     fio_mldsa_msg_s m);
```

Signs the message and context string in `m` with pure ML-DSA-44 (FIPS 204 Algorithm 2), hedged: 32 fresh random bytes come from `fio_rand_bytes_secure`, falling back to `fio_rand_bytes`. Repeated calls normally produce different, equally valid signatures.

Returns `0` on success. Returns `-1` when `sig` or `sk` is `NULL`, when a view holds a `NULL` buffer with a non-zero length, when the context is longer than `FIO_MLDSA_CONTEXT_MAX`, when `sk` holds an s1 / s2 coefficient outside [-2, 2], or when 1024 attempts all fail (practically unreachable). On failure a non-`NULL` `sig` is zeroed.

`sig` must not overlap `sk`, the message or the context. The secret key is not checked against its public key.

Example:

```c
uint8_t sig[FIO_MLDSA44_SIGBYTES];
fio_mldsa_msg_s m = {.msg = FIO_UBUF_INFO2((unsigned char *)data, len)};
if (fio_mldsa44_sign(sig, sk, m))
  return -1; /* bad argument, malformed sk or signing attempt limit */
```

## Verification

Verification reads only public data (public key, signature, message and context). It uses one scratch slot from the same four-slot pool as key generation and wipes it before release.

#### `fio_mldsa44_verify`

```c
int fio_mldsa44_verify(fio_ubuf_info_s sig,
                       const uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES],
                       fio_mldsa_msg_s m);
```

Verifies a pure ML-DSA-44 signature (FIPS 204 Algorithm 3) over the message and context string in `m`. The signature view must hold exactly `FIO_MLDSA44_SIGBYTES` bytes; the length is checked here, so a wire buffer can be passed as is.

Returns `0` when the signature is valid. Returns `-1` ("not verified") when the signature is invalid or malformed, when `sig.len` is wrong, when `sig.buf` or `pk` is `NULL`, when a view holds a `NULL` buffer with a non-zero length, or when the context is longer than `FIO_MLDSA_CONTEXT_MAX`. A `-1` result is therefore not proof that a signature is invalid.

Inputs are only read and may overlap. `pk` must point to a complete public key; the code that imports it checks its wire length.

Example:

```c
fio_mldsa_msg_s m = {.msg = FIO_UBUF_INFO2((unsigned char *)data, len)};
if (fio_mldsa44_verify(FIO_UBUF_INFO2(sig, sig_len), pk, m))
  return -1; /* not verified */
```
