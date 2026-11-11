/* Standalone FIO_MLDSA selects only its direct dependencies (SHAKE, RNG,
 * core), never the FIO_CRYPTO bundle. */
#define FIO_MLDSA
#include "fio-stl/include.h"

#if !defined(H___FIO_MLDSA___H)
#error "FIO_MLDSA must include the ML-DSA module"
#endif
#if !defined(H___FIO_SHA3___H)
#error "FIO_MLDSA must select FIO_SHA3"
#endif
#if !defined(H___FIO_RAND_H)
#error "FIO_MLDSA must select FIO_RAND"
#endif

#if defined(H___FIO_MLKEM___H) || defined(H___FIO_X509___H) ||                 \
    defined(H___FIO_TLS13___H) || defined(H___FIO_PEM___H) ||                  \
    defined(H___FIO_DER___H) || defined(H___FIO_RSA___H) ||                    \
    defined(H___FIO_P256___H) || defined(H___FIO_P384___H) ||                  \
    defined(H___FIO_ED25519___H) || defined(H___FIO_AES___H) ||                \
    defined(H___FIO_CHACHA___H) || defined(H___FIO_SHA1___H) ||                \
    defined(H___FIO_SHA2___H) || defined(H___FIO_BLAKE2___H) ||                \
    defined(H___FIO_OTP___H) || defined(H___FIO_SECRET___H)
#error "standalone FIO_MLDSA must not pull in the FIO_CRYPTO bundle"
#endif

#if defined(FIO_MLDSA)
#error "FIO_MLDSA selection macro must be consumed by the module"
#endif

FIO_ASSERT_STATIC(sizeof(fio_mldsa_msg_s) == 2 * sizeof(fio_ubuf_info_s),
                  "fio_mldsa_msg_s holds exactly a message and a context view");
FIO_ASSERT_STATIC(FIO_MLDSA44_PUBLICKEYBYTES == 1312 &&
                      FIO_MLDSA44_SECRETKEYBYTES == 2560 &&
                      FIO_MLDSA44_SIGBYTES == 2420 &&
                      FIO_MLDSA44_SEEDBYTES == 32 &&
                      FIO_MLDSA_CONTEXT_MAX == 255,
                  "ML-DSA-44 sizes (FIPS 204 Table 2)");

int main(void) {
  /* a zeroed message struct denotes an empty message and empty context */
  fio_mldsa_msg_s m = {{0}, {0}};
  return (int)(m.msg.len | m.ctx.len);
}
