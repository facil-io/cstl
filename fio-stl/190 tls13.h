/* ************************************************************************* */
#if !defined(FIO_INCLUDE_FILE) /* Dev test - ignore line */
#define FIO___DEV___           /* Development inclusion - ignore line */
#define FIO_TLS13              /* Development inclusion - ignore line */
#include "./include.h"         /* Development inclusion - ignore line */
#endif                         /* Development inclusion - ignore line */
/* *****************************************************************************




                              TLS 1.3 Implementation
                    Key Schedule (RFC 8446 Section 7) and
                    Record Layer (RFC 8446 Section 5)




Copyright and License: see header file (000 copyright.h) or top of file
***************************************************************************** */
#if defined(FIO_TLS13) && !defined(H___FIO_TLS13___H)
#define H___FIO_TLS13___H

/* *****************************************************************************
TLS 1.3 Key Schedule API

Note: Requires FIO_HKDF (which requires FIO_SHA2).
      Either define FIO_HKDF before FIO_TLS13, or use FIO_CRYPTO to include all
      crypto modules.

Reference: RFC 8446 Section 7.1
***************************************************************************** */

/** SHA-256 hash length (32 bytes). */
#define FIO_TLS13_SHA256_HASH_LEN 32
/** SHA-384 hash length (48 bytes). */
#define FIO_TLS13_SHA384_HASH_LEN 48
/** Maximum hash length supported. */
#define FIO_TLS13_MAX_HASH_LEN 48

/** AES-128-GCM key length. */
#define FIO_TLS13_AES128_KEY_LEN 16
/** AES-256-GCM key length. */
#define FIO_TLS13_AES256_KEY_LEN 32
/** ChaCha20-Poly1305 key length. */
#define FIO_TLS13_CHACHA_KEY_LEN 32
/** IV length for all AEAD ciphers. */
#define FIO_TLS13_IV_LEN 12

/* *****************************************************************************
HKDF-Expand-Label (RFC 8446 Section 7.1)

HKDF-Expand-Label(Secret, Label, Context, Length) =
    HKDF-Expand(Secret, HkdfLabel, Length)

Where HkdfLabel is:
    struct {
        uint16 length = Length;
        opaque label<7..255> = "tls13 " + Label;
        opaque context<0..255> = Context;
    } HkdfLabel;
***************************************************************************** */

/**
 * TLS 1.3 HKDF-Expand-Label function.
 *
 * Derives keying material using the TLS 1.3 specific label format.
 *
 * @param out Output buffer for derived key material
 * @param out_len Desired output length (max 255)
 * @param secret The secret to expand (PRK from HKDF-Extract)
 * @param secret_len Secret length (32 for SHA-256, 48 for SHA-384)
 * @param label The label string (without "tls13 " prefix)
 * @param label_len Label length (max 249 to fit in 255 with prefix)
 * @param context Optional context (transcript hash or empty)
 * @param context_len Context length (max 255)
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_hkdf_expand_label(void *restrict out,
                                      size_t out_len,
                                      const void *restrict secret,
                                      size_t secret_len,
                                      const char *label,
                                      size_t label_len,
                                      const void *restrict context,
                                      size_t context_len,
                                      int use_sha384);

/* *****************************************************************************
Derive-Secret (RFC 8446 Section 7.1)

Derive-Secret(Secret, Label, Messages) =
    HKDF-Expand-Label(Secret, Label, Transcript-Hash(Messages), Hash.length)
***************************************************************************** */

/**
 * TLS 1.3 Derive-Secret function.
 *
 * Derives a secret from a base secret and transcript hash.
 *
 * @param out Output buffer (32 bytes for SHA-256, 48 for SHA-384)
 * @param secret The base secret
 * @param secret_len Secret length
 * @param label The label string (e.g., "c hs traffic")
 * @param label_len Label length
 * @param transcript_hash Hash of handshake messages (or empty hash for "")
 * @param hash_len Hash length (32 or 48)
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_secret(void *restrict out,
                                  const void *restrict secret,
                                  size_t secret_len,
                                  const char *label,
                                  size_t label_len,
                                  const void *restrict transcript_hash,
                                  size_t hash_len,
                                  int use_sha384);

/* *****************************************************************************
Key Schedule Derivation Functions (RFC 8446 Section 7.1)

             0
             |
             v
   PSK ->  HKDF-Extract = Early Secret
             |
             +-----> Derive-Secret(., "ext binder" | "res binder", "")
             |                     = binder_key
             |
             +-----> Derive-Secret(., "c e traffic", ClientHello)
             |                     = client_early_traffic_secret
             |
             +-----> Derive-Secret(., "e exp master", ClientHello)
             |                     = early_exporter_master_secret
             v
       Derive-Secret(., "derived", "")
             |
             v
   (EC)DHE -> HKDF-Extract = Handshake Secret
             |
             +-----> Derive-Secret(., "c hs traffic",
             |                     ClientHello...ServerHello)
             |                     = client_handshake_traffic_secret
             |
             +-----> Derive-Secret(., "s hs traffic",
             |                     ClientHello...ServerHello)
             |                     = server_handshake_traffic_secret
             v
       Derive-Secret(., "derived", "")
             |
             v
   0 -> HKDF-Extract = Master Secret
             |
             +-----> Derive-Secret(., "c ap traffic",
             |                     ClientHello...server Finished)
             |                     = client_application_traffic_secret_0
             |
             +-----> Derive-Secret(., "s ap traffic",
             |                     ClientHello...server Finished)
             |                     = server_application_traffic_secret_0
             |
             +-----> Derive-Secret(., "exp master",
             |                     ClientHello...server Finished)
             |                     = exporter_master_secret
             |
             +-----> Derive-Secret(., "res master",
                                   ClientHello...client Finished)
                                   = resumption_master_secret
***************************************************************************** */

/**
 * Derive the Early Secret from PSK.
 *
 * Early Secret = HKDF-Extract(salt=0, IKM=PSK)
 *
 * @param early_secret Output buffer (32 or 48 bytes)
 * @param psk Pre-shared key (or NULL/zeros for no PSK)
 * @param psk_len PSK length (0 if no PSK)
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_early_secret(void *restrict early_secret,
                                        const void *restrict psk,
                                        size_t psk_len,
                                        int use_sha384);

/**
 * Derive the Handshake Secret from ECDHE shared secret.
 *
 * Handshake Secret = HKDF-Extract(
 *     salt=Derive-Secret(Early Secret, "derived", ""),
 *     IKM=ECDHE shared secret
 * )
 *
 * @param handshake_secret Output buffer (32 or 48 bytes)
 * @param early_secret The early secret (from fio_tls13_derive_early_secret)
 * @param ecdhe_secret The ECDHE shared secret (e.g., from X25519)
 * @param ecdhe_len ECDHE secret length (32 for X25519)
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_handshake_secret(void *restrict handshake_secret,
                                            const void *restrict early_secret,
                                            const void *restrict ecdhe_secret,
                                            size_t ecdhe_len,
                                            int use_sha384);

/**
 * Derive the Master Secret.
 *
 * Master Secret = HKDF-Extract(
 *     salt=Derive-Secret(Handshake Secret, "derived", ""),
 *     IKM=0
 * )
 *
 * @param master_secret Output buffer (32 or 48 bytes)
 * @param handshake_secret The handshake secret
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_master_secret(void *restrict master_secret,
                                         const void *restrict handshake_secret,
                                         int use_sha384);

/* *****************************************************************************
Traffic Key Derivation (RFC 8446 Section 7.3)

[sender]_write_key = HKDF-Expand-Label(Secret, "key", "", key_length)
[sender]_write_iv  = HKDF-Expand-Label(Secret, "iv", "", iv_length)
***************************************************************************** */

/**
 * Derive traffic keys and IV from a traffic secret.
 *
 * @param key Output buffer for write key
 * @param key_len Key length (16 for AES-128, 32 for AES-256/ChaCha20)
 * @param iv Output buffer for write IV (12 bytes)
 * @param traffic_secret The traffic secret (client/server handshake/app)
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_traffic_keys(void *restrict key,
                                        size_t key_len,
                                        void *restrict iv,
                                        const void *restrict traffic_secret,
                                        int use_sha384);

/**
 * Derive the Finished key from a traffic secret.
 *
 * finished_key = HKDF-Expand-Label(BaseKey, "finished", "", Hash.length)
 *
 * @param finished_key Output buffer (32 or 48 bytes)
 * @param traffic_secret The handshake traffic secret
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_derive_finished_key(void *restrict finished_key,
                                        const void *restrict traffic_secret,
                                        int use_sha384);

/**
 * Compute the Finished verify_data.
 *
 * verify_data = HMAC(finished_key, Transcript-Hash(Handshake Context))
 *
 * @param verify_data Output buffer (32 or 48 bytes)
 * @param finished_key The finished key (from fio_tls13_derive_finished_key)
 * @param transcript_hash Hash of handshake messages up to this point
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 */
SFUNC void fio_tls13_compute_finished(void *restrict verify_data,
                                      const void *restrict finished_key,
                                      const void *restrict transcript_hash,
                                      int use_sha384);

/**
 * Update application traffic secret for key update.
 *
 * application_traffic_secret_N+1 =
 *     HKDF-Expand-Label(application_traffic_secret_N, "traffic upd", "",
 * Hash.length)
 *
 * @param new_secret Output buffer (32 or 48 bytes)
 * @param current_secret Current application traffic secret
 * @param use_sha384 If non-zero, use SHA-384; otherwise SHA-256
 * @return 0 on success, -1 on invalid arguments (output untouched)
 */
SFUNC int fio_tls13_update_traffic_secret(void *restrict new_secret,
                                          const void *restrict current_secret,
                                          int use_sha384);

/* *****************************************************************************
TLS 1.3 Record Layer Constants (RFC 8446 Section 5)
***************************************************************************** */

/** TLS record header length (5 bytes) */
#define FIO_TLS13_RECORD_HEADER_LEN 5
/** Maximum plaintext fragment length (2^14 = 16384 bytes) */
#define FIO_TLS13_MAX_PLAINTEXT_LEN 16384
/** Maximum ciphertext length (plaintext + padding + tag) */
#define FIO_TLS13_MAX_CIPHERTEXT_LEN (16384 + 256)
/** AEAD authentication tag length (16 bytes for all TLS 1.3 ciphers) */
#define FIO_TLS13_TAG_LEN 16
/** Legacy TLS version bytes (0x0303 = TLS 1.2) */
#define FIO_TLS13_LEGACY_VERSION_MAJOR 0x03
#define FIO_TLS13_LEGACY_VERSION_MINOR 0x03

/* *****************************************************************************
TLS 1.3 Content Types (RFC 8446 Section 5.1)
***************************************************************************** */

/** TLS 1.3 content types */
typedef enum {
  FIO_TLS13_CONTENT_INVALID = 0,
  FIO_TLS13_CONTENT_CHANGE_CIPHER_SPEC = 20, /* Legacy, ignored in TLS 1.3 */
  FIO_TLS13_CONTENT_ALERT = 21,
  FIO_TLS13_CONTENT_HANDSHAKE = 22,
  FIO_TLS13_CONTENT_APPLICATION_DATA = 23,
} fio_tls13_content_type_e;

/* *****************************************************************************
TLS 1.3 Handshake Message Types (RFC 8446 Section 4)
***************************************************************************** */

/** TLS 1.3 Handshake Message Types */
typedef enum {
  FIO_TLS13_HS_CLIENT_HELLO = 1,
  FIO_TLS13_HS_SERVER_HELLO = 2,
  FIO_TLS13_HS_NEW_SESSION_TICKET = 4,
  FIO_TLS13_HS_END_OF_EARLY_DATA = 5,
  FIO_TLS13_HS_ENCRYPTED_EXTENSIONS = 8,
  FIO_TLS13_HS_CERTIFICATE = 11,
  FIO_TLS13_HS_CERTIFICATE_REQUEST = 13,
  FIO_TLS13_HS_CERTIFICATE_VERIFY = 15,
  FIO_TLS13_HS_FINISHED = 20,
  FIO_TLS13_HS_KEY_UPDATE = 24,
  FIO_TLS13_HS_MESSAGE_HASH = 254,
} fio_tls13_handshake_type_e;

/** TLS 1.3 KeyUpdate Request Types (RFC 8446 Section 4.6.3) */
typedef enum {
  FIO_TLS13_KEY_UPDATE_NOT_REQUESTED = 0,
  FIO_TLS13_KEY_UPDATE_REQUESTED = 1,
} fio_tls13_key_update_request_e;

/** TLS 1.3 Extension Types (RFC 8446 Section 4.2) */
typedef enum {
  FIO_TLS13_EXT_SERVER_NAME = 0,           /* SNI */
  FIO_TLS13_EXT_SUPPORTED_GROUPS = 10,     /* Key exchange groups */
  FIO_TLS13_EXT_SIGNATURE_ALGORITHMS = 13, /* Signature schemes */
  FIO_TLS13_EXT_ALPN = 16, /* Application-Layer Protocol Negotiation */
  FIO_TLS13_EXT_SUPPORTED_VERSIONS = 43, /* TLS version negotiation */
  FIO_TLS13_EXT_COOKIE = 44,             /* Cookie for HRR (RFC 8446 4.2.2) */
  FIO_TLS13_EXT_CERTIFICATE_AUTHORITIES =
      47, /* Acceptable CAs (RFC 8446 4.2.4) */
  FIO_TLS13_EXT_SIGNATURE_ALGORITHMS_CERT = 50, /* Cert chain sig algs */
  FIO_TLS13_EXT_KEY_SHARE = 51,                 /* ECDHE key shares */
} fio_tls13_extension_type_e;

/** TLS 1.3 Cipher Suites (RFC 8446 Section B.4) */
typedef enum {
  FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256 = 0x1301,
  FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384 = 0x1302,
  FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256 = 0x1303,
} fio_tls13_cipher_suite_e;

/** TLS 1.3 Named Groups (RFC 8446 Section 4.2.7, draft-ietf-tls-hybrid-design)
 */
typedef enum {
  FIO_TLS13_GROUP_SECP256R1 = 23, /* P-256 */
  FIO_TLS13_GROUP_SECP384R1 = 24, /* P-384 */
  FIO_TLS13_GROUP_X25519 = 29,    /* Curve25519 */
  FIO_TLS13_GROUP_X25519MLKEM768 =
      0x11ec, /* X25519 + ML-KEM-768 hybrid (PQC) */
} fio_tls13_named_group_e;

/** TLS 1.3 Signature Algorithms (RFC 8446 Section 4.2.3) */
typedef enum {
  FIO_TLS13_SIGNATURE_RSA_PKCS1_SHA256 = 0x0401,
  FIO_TLS13_SIGNATURE_RSA_PKCS1_SHA384 = 0x0501,
  FIO_TLS13_SIGNATURE_RSA_PKCS1_SHA512 = 0x0601,
  FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256 = 0x0403,
  FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384 = 0x0503,
  FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256 = 0x0804,
  FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384 = 0x0805,
  FIO_TLS13_SIGNATURE_ED25519 = 0x0807,
  /** ML-DSA-44 (draft-ietf-tls-mldsa-06); used only with FIO_MLDSA. */
  FIO_TLS13_SIGNATURE_MLDSA44 = 0x0904,
} fio_tls13_signature_algo_e;

/** TLS 1.3 Protocol Version Constants */
#define FIO_TLS13_VERSION_TLS12 0x0303
#define FIO_TLS13_VERSION_TLS13 0x0304

/** HelloRetryRequest magic random value (RFC 8446 Section 4.1.3) */
#define FIO_TLS13_HRR_RANDOM                                                   \
  "\xCF\x21\xAD\x74\xE5\x9A\x61\x11\xBE\x1D\x8C\x02\x1E\x65\xB8\x91"           \
  "\xC2\xA2\x11\x16\x7A\xBB\x8C\x5E\x07\x9E\x09\xE2\xC8\xA8\x33\x9C"

/* *****************************************************************************
TLS 1.3 Parsed Handshake Message Structures
***************************************************************************** */

/** Parsed ServerHello message */
typedef struct {
  uint8_t random[32];    /* Server random */
  uint16_t cipher_suite; /* Selected cipher suite */
  uint8_t
      key_share[1120];    /* Server's key share (max size for X25519MLKEM768) */
  uint16_t key_share_len; /* Length of key share */
  uint16_t key_share_group;   /* Selected group */
  int is_hello_retry_request; /* 1 if HRR */
} fio_tls13_server_hello_s;

/** Parsed EncryptedExtensions message */
typedef struct {
  int has_server_name;      /* Server acknowledged SNI */
  char alpn_selected[256];  /* Selected ALPN protocol (null-terminated) */
  size_t alpn_selected_len; /* Length of selected ALPN protocol */
} fio_tls13_encrypted_extensions_s;

/** Parsed Certificate message (minimal - first cert only) */
typedef struct {
  fio_ubuf_info_s cert; /* First certificate (view into message data) */
} fio_tls13_certificate_s;

/** Parsed CertificateVerify message */
typedef struct {
  fio_ubuf_info_s signature; /* Signature (view into message data) */
  uint16_t signature_algo;
} fio_tls13_certificate_verify_s;

/** Parsed CertificateRequest message (RFC 8446 Section 4.3.2) */
typedef struct {
  fio_ubuf_info_s authorities; /* Raw CA DNs data (view into message) */
  size_t context_len;          /* Context length (0-255) */
  size_t algo_count;           /* Number of signature algorithms */
  size_t cert_algos_count;     /* Number of cert sig algos */
  uint16_t algos[16];          /* Supported schemes offered (first 16) */
  uint16_t cert_algos[16];     /* Cert chain sig algos (optional) */
  uint8_t context[255];        /* Opaque context */
} fio_tls13_certificate_request_s;

/* *****************************************************************************
TLS 1.3 Cipher Suite Types
***************************************************************************** */

/** Supported AEAD cipher types for TLS 1.3 */
typedef enum {
  FIO_TLS13_CIPHER_AES_128_GCM = 0,       /* TLS_AES_128_GCM_SHA256 */
  FIO_TLS13_CIPHER_AES_256_GCM = 1,       /* TLS_AES_256_GCM_SHA384 */
  FIO_TLS13_CIPHER_CHACHA20_POLY1305 = 2, /* TLS_CHACHA20_POLY1305_SHA256 */
} fio_tls13_cipher_type_e;

/* *****************************************************************************
TLS 1.3 Record Structures
***************************************************************************** */

/** TLSPlaintext header structure (RFC 8446 Section 5.1) */
typedef struct {
  uint8_t content_type;      /* ContentType */
  uint8_t legacy_version[2]; /* 0x03, 0x03 (TLS 1.2) */
  uint16_t length;           /* Fragment length (big-endian) */
  /* Fragment follows (up to 2^14 bytes) */
} fio_tls13_plaintext_header_s;

/** TLSCiphertext header structure (RFC 8446 Section 5.2) */
typedef struct {
  uint8_t opaque_type;       /* Always 23 (application_data) */
  uint8_t legacy_version[2]; /* 0x03, 0x03 */
  uint16_t length;           /* Encrypted length + tag (big-endian) */
  /* Encrypted content follows */
} fio_tls13_ciphertext_header_s;

/** Record encryption context (per-direction keys) */
typedef struct {
  uint8_t key[32];          /* Write key (16 or 32 bytes depending on cipher) */
  uint8_t iv[12];           /* Write IV (always 12 bytes) */
  uint64_t sequence_number; /* Per-record sequence number (starts at 0) */
  uint8_t key_len;          /* 16 for AES-128, 32 for AES-256/ChaCha20 */
  uint8_t cipher_type;      /* fio_tls13_cipher_type_e */
} fio_tls13_record_keys_s;

/* *****************************************************************************
TLS 1.3 Record Layer API
***************************************************************************** */

/**
 * Build per-record nonce by XORing sequence number with IV.
 *
 * Per RFC 8446 Section 5.3:
 * - Pad 64-bit sequence number to 12 bytes (big-endian, left-padded with zeros)
 * - XOR with the static IV derived from traffic secret
 *
 * @param nonce Output buffer (must be 12 bytes)
 * @param iv    Static IV from key derivation (12 bytes)
 * @param seq   64-bit sequence number
 */
IFUNC void fio_tls13_build_nonce(uint8_t nonce[12],
                                 const uint8_t iv[12],
                                 uint64_t seq);

/**
 * Parse a TLS record header.
 *
 * @param data         Input buffer containing record data
 * @param data_len     Length of input buffer
 * @param content_type Output: content type from header
 * @param payload_len  Output: payload length from header
 * @return Pointer to payload data, or NULL if incomplete/invalid
 */
SFUNC const uint8_t *fio_tls13_record_parse_header(
    const uint8_t *data,
    size_t data_len,
    fio_tls13_content_type_e *content_type,
    size_t *payload_len);

/**
 * Encrypt a TLS 1.3 record.
 *
 * Per RFC 8446 Section 5.2:
 * - Output format: 5-byte header + encrypted(plaintext + content_type) + tag
 * - AAD is the 5-byte record header
 * - Sequence number is incremented after encryption
 *
 * @param out          Output buffer for encrypted record
 * @param out_capacity Capacity of output buffer
 * @param plaintext    Plaintext data to encrypt
 * @param plaintext_len Length of plaintext
 * @param content_type  Content type (appended to plaintext before encryption)
 * @param keys         Encryption keys (sequence number will be incremented)
 * @return Total output length (header + ciphertext + tag), or -1 on error
 */
SFUNC int fio_tls13_record_encrypt(uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len,
                                   fio_tls13_content_type_e content_type,
                                   fio_tls13_record_keys_s *keys);

/**
 * Decrypt a TLS 1.3 record.
 *
 * Per RFC 8446 Section 5.2:
 * - Input includes 5-byte header
 * - Decrypts and verifies AEAD tag
 * - Scans backwards to find real content type (removes padding)
 * - Sequence number is incremented after successful decryption
 *
 * Note: decryption is performed in-place in the ciphertext buffer, so the
 * ciphertext buffer will be modified. The output buffer only needs to hold
 * the plaintext (not the internal content type byte).
 *
 * @param out          Output buffer for decrypted plaintext
 * @param out_capacity Capacity of output buffer (>= plaintext length)
 * @param content_type Output: actual content type from inner plaintext
 * @param ciphertext   Input ciphertext (includes 5-byte header, modified)
 * @param ciphertext_len Total length including header
 * @param keys         Decryption keys (sequence number will be incremented)
 * @return Plaintext length (excluding padding and content type), or -1 on error
 */
SFUNC int fio_tls13_record_decrypt(uint8_t *out,
                                   size_t out_capacity,
                                   fio_tls13_content_type_e *content_type,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len,
                                   fio_tls13_record_keys_s *keys);

/**
 * Initialize record keys structure.
 *
 * @param keys        Keys structure to initialize
 * @param key         Key material (16 or 32 bytes)
 * @param key_len     Key length (16 for AES-128, 32 for AES-256/ChaCha20)
 * @param iv          IV material (12 bytes)
 * @param cipher_type Cipher type (fio_tls13_cipher_type_e)
 *
 * A key length that doesn't match the cipher (or a NULL key) makes every
 * later fio_tls13_record_encrypt / fio_tls13_record_decrypt call fail.
 */
SFUNC void fio_tls13_record_keys_init(fio_tls13_record_keys_s *keys,
                                      const uint8_t *key,
                                      uint8_t key_len,
                                      const uint8_t iv[12],
                                      fio_tls13_cipher_type_e cipher_type);

/**
 * Clear sensitive key material from memory.
 *
 * @param keys Keys structure to clear
 */
IFUNC void fio_tls13_record_keys_clear(fio_tls13_record_keys_s *keys);

/* *****************************************************************************
TLS 1.3 Handshake Message API (RFC 8446 Section 4)
***************************************************************************** */

/**
 * Parse handshake header, return message type and body pointer.
 *
 * Returns pointer to message body, or NULL on error.
 * Sets msg_type and body_len on success.
 */
SFUNC const uint8_t *fio_tls13_parse_handshake_header(
    const uint8_t *data,
    size_t data_len,
    fio_tls13_handshake_type_e *msg_type,
    size_t *body_len);

/**
 * Write handshake header (4 bytes).
 *
 * Format: HandshakeType (1 byte) + uint24 length (3 bytes)
 */
SFUNC void fio_tls13_write_handshake_header(uint8_t *out,
                                            fio_tls13_handshake_type_e msg_type,
                                            size_t body_len);

/**
 * Build a ClientHello message.
 *
 * Returns: message length on success, -1 on error.
 *
 * Parameters:
 * - out: output buffer
 * - out_capacity: size of output buffer
 * - random: 32-byte client random
 * - server_name: SNI hostname (NULL if not used)
 * - x25519_pubkey: 32-byte X25519 public key
 * - cipher_suites: array of cipher suites to offer
 * - cipher_suite_count: number of cipher suites
 */
SFUNC int fio_tls13_build_client_hello(uint8_t *out,
                                       size_t out_capacity,
                                       const uint8_t random[32],
                                       const char *server_name,
                                       const uint8_t *x25519_pubkey,
                                       const uint16_t *cipher_suites,
                                       size_t cipher_suite_count);

/**
 * Parse ServerHello message.
 *
 * Returns: 0 on success, -1 on error.
 *
 * Note: data should point to the handshake body (after the 4-byte header).
 */
SFUNC int fio_tls13_parse_server_hello(fio_tls13_server_hello_s *out,
                                       const uint8_t *data,
                                       size_t data_len);

/**
 * Parse EncryptedExtensions message.
 *
 * Returns: 0 on success, -1 on error.
 */
SFUNC int fio_tls13_parse_encrypted_extensions(
    fio_tls13_encrypted_extensions_s *out,
    const uint8_t *data,
    size_t data_len);

/**
 * Parse Certificate message (extracts first certificate only).
 *
 * Returns: 0 on success, -1 on error.
 */
SFUNC int fio_tls13_parse_certificate(fio_tls13_certificate_s *out,
                                      const uint8_t *data,
                                      size_t data_len);

/**
 * Parse CertificateVerify message.
 *
 * The signature must end the message exactly (RFC 8446 4.4.3): missing or
 * trailing bytes fail.
 *
 * Returns: 0 on success, -1 on error.
 */
SFUNC int fio_tls13_parse_certificate_verify(
    fio_tls13_certificate_verify_s *out,
    const uint8_t *data,
    size_t data_len);

/**
 * Build Finished message.
 *
 * verify_data = HMAC(finished_key, Transcript-Hash(Handshake Context))
 *
 * Returns: message length on success, -1 on error.
 */
SFUNC int fio_tls13_build_finished(uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *verify_data,
                                   size_t verify_data_len);

/**
 * Parse and verify Finished message.
 *
 * Returns: 0 on success (MAC matches), -1 on error.
 */
SFUNC int fio_tls13_parse_finished(const uint8_t *data,
                                   size_t data_len,
                                   const uint8_t *expected_verify_data,
                                   size_t verify_data_len);

/* *****************************************************************************
TLS 1.3 Alert API (RFC 8446 Section 6)
***************************************************************************** */

/**
 * Build an alert message (unencrypted, for use before handshake keys).
 *
 * Alert format: [level:1][description:1]
 *
 * @param out          Output buffer for alert message (2 bytes minimum)
 * @param out_capacity Capacity of output buffer
 * @param alert_level  Alert level (1=warning, 2=fatal)
 * @param alert_desc   Alert description code
 * @return Alert message length (2), or -1 on error
 */
FIO_IFUNC int fio_tls13_build_alert(uint8_t *out,
                                    size_t out_capacity,
                                    uint8_t alert_level,
                                    uint8_t alert_desc);

/**
 * Build an encrypted alert record.
 *
 * Per RFC 8446 Section 6, alerts are encrypted after handshake keys are
 * established. In TLS 1.3, all alerts except close_notify are effectively
 * fatal and the connection must be closed after sending.
 *
 * @param out          Output buffer for encrypted alert record
 * @param out_capacity Capacity of output buffer
 * @param alert_level  Alert level (1=warning, 2=fatal)
 * @param alert_desc   Alert description code
 * @param keys         Encryption keys (sequence number will be incremented)
 * @return Encrypted record length, or -1 on error
 */
SFUNC int fio_tls13_send_alert(uint8_t *out,
                               size_t out_capacity,
                               uint8_t alert_level,
                               uint8_t alert_desc,
                               fio_tls13_record_keys_s *keys);

/**
 * Build an unencrypted alert record (for use before encryption is enabled).
 *
 * @param out          Output buffer for alert record
 * @param out_capacity Capacity of output buffer
 * @param alert_level  Alert level (1=warning, 2=fatal)
 * @param alert_desc   Alert description code
 * @return Record length (7 bytes: 5 header + 2 alert), or -1 on error
 */
SFUNC int fio_tls13_send_alert_plaintext(uint8_t *out,
                                         size_t out_capacity,
                                         uint8_t alert_level,
                                         uint8_t alert_desc);

/**
 * Get human-readable name for an alert description.
 *
 * @param alert_desc Alert description code
 * @return Static string with alert name
 */
FIO_IFUNC const char *fio_tls13_alert_name(uint8_t alert_desc);

/* Inline implementation: Build alert message */
FIO_IFUNC int fio_tls13_build_alert(uint8_t *out,
                                    size_t out_capacity,
                                    uint8_t alert_level,
                                    uint8_t alert_desc) {
  if (!out || out_capacity < 2)
    return -1;
  out[0] = alert_level;
  out[1] = alert_desc;
  return 2;
}

/* Inline implementation: Get alert name */
FIO_IFUNC const char *fio_tls13_alert_name(uint8_t alert_desc) {
  switch (alert_desc) {
  case 0: return "close_notify";
  case 10: return "unexpected_message";
  case 20: return "bad_record_mac";
  case 22: return "record_overflow";
  case 40: return "handshake_failure";
  case 42: return "bad_certificate";
  case 44: return "certificate_revoked";
  case 45: return "certificate_expired";
  case 46: return "certificate_unknown";
  case 47: return "illegal_parameter";
  case 48: return "unknown_ca";
  case 50: return "decode_error";
  case 51: return "decrypt_error";
  case 70: return "protocol_version";
  case 80: return "internal_error";
  case 109: return "missing_extension";
  case 110: return "unsupported_extension";
  case 112: return "unrecognized_name";
  case 113: return "bad_certificate_status_response";
  case 115: return "unknown_psk_identity";
  case 116: return "certificate_required";
  case 120: return "no_application_protocol";
  default: return "unknown_alert";
  }
}

/* *****************************************************************************
Implementation - possibly externed functions.
***************************************************************************** */
#if defined(FIO_EXTERN_COMPLETE) || !defined(FIO_EXTERN)

/* *****************************************************************************
HKDF-Expand-Label Implementation
***************************************************************************** */

SFUNC int fio_tls13_hkdf_expand_label(void *restrict out,
                                      size_t out_len,
                                      const void *restrict secret,
                                      size_t secret_len,
                                      const char *label,
                                      size_t label_len,
                                      const void *restrict context,
                                      size_t context_len,
                                      int use_sha384) {
  if (!out || !secret || out_len == 0 || out_len > 255)
    return -1;

  /* Clamp label and context lengths */
  if (label_len > 249)
    label_len = 249;
  if (context_len > 255)
    context_len = 255;

  /*
   * HkdfLabel structure:
   *   uint16 length = out_len
   *   opaque label<7..255> = "tls13 " + Label
   *   opaque context<0..255> = Context
   *
   * Encoded as:
   *   [2 bytes: out_len]
   *   [1 byte: label_len + 6]
   *   [6 bytes: "tls13 "]
   *   [label_len bytes: label]
   *   [1 byte: context_len]
   *   [context_len bytes: context]
   */
  uint8_t hkdf_label[2 + 1 + 6 + 249 + 1 + 255];
  size_t hkdf_label_len = 0;

  /* Length (2 bytes, big-endian) */
  hkdf_label[hkdf_label_len++] = (uint8_t)(out_len >> 8);
  hkdf_label[hkdf_label_len++] = (uint8_t)(out_len & 0xFF);

  /* Label length (1 byte) = 6 + label_len */
  hkdf_label[hkdf_label_len++] = (uint8_t)(6 + label_len);

  /* "tls13 " prefix (6 bytes) */
  hkdf_label[hkdf_label_len++] = 't';
  hkdf_label[hkdf_label_len++] = 'l';
  hkdf_label[hkdf_label_len++] = 's';
  hkdf_label[hkdf_label_len++] = '1';
  hkdf_label[hkdf_label_len++] = '3';
  hkdf_label[hkdf_label_len++] = ' ';

  /* Label */
  if (label && label_len > 0) {
    FIO_MEMCPY(hkdf_label + hkdf_label_len, label, label_len);
    hkdf_label_len += label_len;
  }

  /* Context length (1 byte) */
  hkdf_label[hkdf_label_len++] = (uint8_t)context_len;

  /* Context */
  if (context && context_len > 0) {
    FIO_MEMCPY(hkdf_label + hkdf_label_len, context, context_len);
    hkdf_label_len += context_len;
  }

  /* Call HKDF-Expand with the constructed label */
  return fio_hkdf_expand(out,
                         out_len,
                         secret,
                         secret_len,
                         hkdf_label,
                         hkdf_label_len,
                         use_sha384);
}

/* *****************************************************************************
Derive-Secret Implementation
***************************************************************************** */

SFUNC int fio_tls13_derive_secret(void *restrict out,
                                  const void *restrict secret,
                                  size_t secret_len,
                                  const char *label,
                                  size_t label_len,
                                  const void *restrict transcript_hash,
                                  size_t hash_len,
                                  int use_sha384) {
  const size_t out_len = use_sha384 ? 48 : 32;

  /* If no transcript hash provided, use hash of empty string */
  uint8_t empty_hash[48];
  const void *hash_to_use = transcript_hash;
  size_t hash_len_to_use = hash_len;

  if (!transcript_hash || hash_len == 0) {
    /* Hash of empty string */
    if (use_sha384) {
      fio_u512 h = fio_sha384("", 0);
      FIO_MEMCPY(empty_hash, h.u8, 48);
      hash_len_to_use = 48;
    } else {
      fio_u256 h = fio_sha256("", 0);
      fio_memcpy32(empty_hash, h.u8);
      hash_len_to_use = 32;
    }
    hash_to_use = empty_hash;
  }

  return fio_tls13_hkdf_expand_label(out,
                                     out_len,
                                     secret,
                                     secret_len,
                                     label,
                                     label_len,
                                     hash_to_use,
                                     hash_len_to_use,
                                     use_sha384);
}

/* *****************************************************************************
Key Schedule Derivation Implementation
***************************************************************************** */

SFUNC int fio_tls13_derive_early_secret(void *restrict early_secret,
                                        const void *restrict psk,
                                        size_t psk_len,
                                        int use_sha384) {
  const size_t hash_len = use_sha384 ? 48 : 32;

  /* If no PSK, use zeros of hash length */
  uint8_t zero_psk[48] = {0};
  const void *ikm = psk;
  size_t ikm_len = psk_len;

  if (!psk || psk_len == 0) {
    ikm = zero_psk;
    ikm_len = hash_len;
  }

  /* Early Secret = HKDF-Extract(salt=0, IKM=PSK) */
  return fio_hkdf_extract(early_secret, NULL, 0, ikm, ikm_len, use_sha384);
}

SFUNC int fio_tls13_derive_handshake_secret(void *restrict handshake_secret,
                                            const void *restrict early_secret,
                                            const void *restrict ecdhe_secret,
                                            size_t ecdhe_len,
                                            int use_sha384) {
  const size_t hash_len = use_sha384 ? 48 : 32;
  uint8_t derived[48];

  int r;

  /* Derive-Secret(Early Secret, "derived", "") */
  r = fio_tls13_derive_secret(derived,
                              early_secret,
                              hash_len,
                              "derived",
                              7,
                              NULL,
                              0,
                              use_sha384);

  /* Handshake Secret = HKDF-Extract(salt=derived, IKM=ECDHE) */
  if (!r)
    r = fio_hkdf_extract(handshake_secret,
                         derived,
                         hash_len,
                         ecdhe_secret,
                         ecdhe_len,
                         use_sha384);
  fio_secure_zero(derived, sizeof(derived));
  return r;
}

SFUNC int fio_tls13_derive_master_secret(void *restrict master_secret,
                                         const void *restrict handshake_secret,
                                         int use_sha384) {
  const size_t hash_len = use_sha384 ? 48 : 32;
  uint8_t derived[48];
  uint8_t zero_ikm[48] = {0};

  int r;

  /* Derive-Secret(Handshake Secret, "derived", "") */
  r = fio_tls13_derive_secret(derived,
                              handshake_secret,
                              hash_len,
                              "derived",
                              7,
                              NULL,
                              0,
                              use_sha384);

  /* Master Secret = HKDF-Extract(salt=derived, IKM=0) */
  if (!r)
    r = fio_hkdf_extract(master_secret,
                         derived,
                         hash_len,
                         zero_ikm,
                         hash_len,
                         use_sha384);
  fio_secure_zero(derived, sizeof(derived));
  return r;
}

/* *****************************************************************************
Traffic Key Derivation Implementation
***************************************************************************** */

SFUNC int fio_tls13_derive_traffic_keys(void *restrict key,
                                        size_t key_len,
                                        void *restrict iv,
                                        const void *restrict traffic_secret,
                                        int use_sha384) {
  const size_t secret_len = use_sha384 ? 48 : 32;

  /* [sender]_write_key = HKDF-Expand-Label(Secret, "key", "", key_length) */
  if (fio_tls13_hkdf_expand_label(key,
                                  key_len,
                                  traffic_secret,
                                  secret_len,
                                  "key",
                                  3,
                                  NULL,
                                  0,
                                  use_sha384))
    return -1;

  /* [sender]_write_iv = HKDF-Expand-Label(Secret, "iv", "", iv_length) */
  return fio_tls13_hkdf_expand_label(iv,
                                     FIO_TLS13_IV_LEN,
                                     traffic_secret,
                                     secret_len,
                                     "iv",
                                     2,
                                     NULL,
                                     0,
                                     use_sha384);
}

SFUNC int fio_tls13_derive_finished_key(void *restrict finished_key,
                                        const void *restrict traffic_secret,
                                        int use_sha384) {
  const size_t hash_len = use_sha384 ? 48 : 32;

  /* finished_key = HKDF-Expand-Label(BaseKey, "finished", "", Hash.length) */
  return fio_tls13_hkdf_expand_label(finished_key,
                                     hash_len,
                                     traffic_secret,
                                     hash_len,
                                     "finished",
                                     8,
                                     NULL,
                                     0,
                                     use_sha384);
}

SFUNC void fio_tls13_compute_finished(void *restrict verify_data,
                                      const void *restrict finished_key,
                                      const void *restrict transcript_hash,
                                      int use_sha384) {
  /* verify_data = HMAC(finished_key, Transcript-Hash) */
  if (use_sha384) {
    fio_u512 hmac = fio_sha384_hmac(finished_key, 48, transcript_hash, 48);
    FIO_MEMCPY(verify_data, hmac.u8, 48);
  } else {
    fio_u256 hmac = fio_sha256_hmac(finished_key, 32, transcript_hash, 32);
    fio_memcpy32(verify_data, hmac.u8);
  }
}

SFUNC int fio_tls13_update_traffic_secret(void *restrict new_secret,
                                          const void *restrict current_secret,
                                          int use_sha384) {
  const size_t hash_len = use_sha384 ? 48 : 32;

  /* new_secret = HKDF-Expand-Label(current, "traffic upd", "", Hash.length) */
  return fio_tls13_hkdf_expand_label(new_secret,
                                     hash_len,
                                     current_secret,
                                     hash_len,
                                     "traffic upd",
                                     11,
                                     NULL,
                                     0,
                                     use_sha384);
}

/* *****************************************************************************
KeyUpdate Message Handling (RFC 8446 Section 4.6.3)

KeyUpdate is a post-handshake message used to update traffic keys.
Long-lived connections (HTTP/2, WebSocket) use this to stay within
cryptographic limits.

Upon receiving KeyUpdate, endpoint MUST:
1. Update its receiving keys immediately
2. If request_update is update_requested:
   - Send own KeyUpdate with update_not_requested before next Application Data
3. Encrypt the KeyUpdate response with the old sending keys
4. Then update sending keys
***************************************************************************** */

/**
 * Build a KeyUpdate message.
 *
 * @param out Output buffer for the handshake message (not encrypted)
 * @param out_capacity Capacity of output buffer
 * @param request_update 0 = update_not_requested, 1 = update_requested
 * @return Message length on success (5 bytes), -1 on error
 */
SFUNC int fio_tls13_build_key_update(uint8_t *out,
                                     size_t out_capacity,
                                     int request_update);

/**
 * Parse a KeyUpdate message.
 *
 * @param data Pointer to handshake message body (after 4-byte header)
 * @param data_len Length of message body (should be 1)
 * @param request_update Output: 0 = update_not_requested, 1 = update_requested
 * @return 0 on success, -1 on error
 */
SFUNC int fio_tls13_parse_key_update(const uint8_t *data,
                                     size_t data_len,
                                     int *request_update);

/**
 * Process a received KeyUpdate and update receiving keys.
 *
 * This function:
 * 1. Parses the KeyUpdate message
 * 2. Derives the new receiving traffic secret
 * 3. Updates the receiving keys (key, IV, resets sequence number to 0)
 * 4. Sets key_update_pending flag if response is requested
 *
 * @param traffic_secret Current receiving traffic secret (will be updated)
 * @param keys Receiving keys structure (will be updated)
 * @param data KeyUpdate message body (1 byte)
 * @param data_len Length of message body
 * @param key_update_pending Output: set to 1 if response needed
 * @param use_sha384 1 for SHA-384, 0 for SHA-256
 * @param key_len Key length (16 for AES-128, 32 for AES-256/ChaCha20)
 * @param cipher_type Cipher type for new keys
 * @return 0 on success, -1 on error
 */
SFUNC int fio_tls13_process_key_update(uint8_t *traffic_secret,
                                       fio_tls13_record_keys_s *keys,
                                       const uint8_t *data,
                                       size_t data_len,
                                       uint8_t *key_update_pending,
                                       int use_sha384,
                                       size_t key_len,
                                       fio_tls13_cipher_type_e cipher_type);

/**
 * Send KeyUpdate response and update sending keys.
 *
 * This function should be called before sending Application Data when
 * key_update_pending is set. It:
 * 1. Builds KeyUpdate message with update_not_requested
 * 2. Encrypts it with the OLD sending keys
 * 3. Derives the new sending traffic secret
 * 4. Updates the sending keys (key, IV, resets sequence number to 0)
 * 5. Clears key_update_pending flag
 *
 * @param out Output buffer for encrypted KeyUpdate record
 * @param out_capacity Capacity of output buffer
 * @param traffic_secret Current sending traffic secret (will be updated)
 * @param keys Sending keys structure (will be updated, used for encryption)
 * @param key_update_pending Pointer to pending flag (will be cleared)
 * @param use_sha384 1 for SHA-384, 0 for SHA-256
 * @param key_len Key length (16 for AES-128, 32 for AES-256/ChaCha20)
 * @param cipher_type Cipher type for new keys
 * @return Encrypted record length on success, -1 on error
 */
SFUNC int fio_tls13_send_key_update_response(
    uint8_t *out,
    size_t out_capacity,
    uint8_t *traffic_secret,
    fio_tls13_record_keys_s *keys,
    uint8_t *key_update_pending,
    int use_sha384,
    size_t key_len,
    fio_tls13_cipher_type_e cipher_type);

/* *****************************************************************************
KeyUpdate Implementation (RFC 8446 Section 4.6.3)
***************************************************************************** */

/* Build a KeyUpdate message */
SFUNC int fio_tls13_build_key_update(uint8_t *out,
                                     size_t out_capacity,
                                     int request_update) {
  if (!out || out_capacity < 5)
    return -1;

  /* Validate request_update value */
  if (request_update != FIO_TLS13_KEY_UPDATE_NOT_REQUESTED &&
      request_update != FIO_TLS13_KEY_UPDATE_REQUESTED)
    return -1;

  /* KeyUpdate message format:
   * HandshakeType (1 byte) = 24 (key_update)
   * Length (3 bytes) = 1
   * KeyUpdateRequest (1 byte) = 0 or 1 */
  out[0] = FIO_TLS13_HS_KEY_UPDATE;
  out[1] = 0;
  out[2] = 0;
  out[3] = 1; /* Body length = 1 byte */
  out[4] = (uint8_t)request_update;

  return 5;
}

/* Parse a KeyUpdate message */
SFUNC int fio_tls13_parse_key_update(const uint8_t *data,
                                     size_t data_len,
                                     int *request_update) {
  if (!data || !request_update)
    return -1;

  /* KeyUpdate body is exactly 1 byte */
  if (data_len != 1)
    return -1;

  uint8_t req = data[0];

  /* Validate request_update value per RFC 8446 */
  if (req != FIO_TLS13_KEY_UPDATE_NOT_REQUESTED &&
      req != FIO_TLS13_KEY_UPDATE_REQUESTED)
    return -1;

  *request_update = (int)req;
  return 0;
}

/* Process a received KeyUpdate and update receiving keys */
SFUNC int fio_tls13_process_key_update(uint8_t *traffic_secret,
                                       fio_tls13_record_keys_s *keys,
                                       const uint8_t *data,
                                       size_t data_len,
                                       uint8_t *key_update_pending,
                                       int use_sha384,
                                       size_t key_len,
                                       fio_tls13_cipher_type_e cipher_type) {
  if (!traffic_secret || !keys || !data || !key_update_pending)
    return -1;

  /* Parse the KeyUpdate message */
  int request_update;
  if (fio_tls13_parse_key_update(data, data_len, &request_update) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: failed to parse message");
    return -1;
  }

  size_t hash_len = use_sha384 ? 48 : 32;

  /* Derive new receiving traffic secret */
  uint8_t new_secret[48];
  uint8_t new_key[32];
  uint8_t new_iv[12];
  if (key_len > sizeof(new_key) ||
      fio_tls13_update_traffic_secret(new_secret, traffic_secret, use_sha384) ||
      fio_tls13_derive_traffic_keys(new_key,
                                    key_len,
                                    new_iv,
                                    new_secret,
                                    use_sha384)) {
    fio_secure_zero(new_secret, sizeof(new_secret));
    fio_secure_zero(new_key, sizeof(new_key));
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: key derivation failed");
    return -1;
  }

  /* Copy new secret back to caller's buffer (new receiving keys derived) */
  FIO_MEMCPY(traffic_secret, new_secret, hash_len);

  /* Update receiving keys and reset sequence number */
  fio_tls13_record_keys_init(keys,
                             new_key,
                             (uint8_t)key_len,
                             new_iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(new_secret, sizeof(new_secret));
  fio_secure_zero(new_key, sizeof(new_key));
  fio_secure_zero(new_iv, sizeof(new_iv));

  /* Set pending flag if response is requested */
  if (request_update == FIO_TLS13_KEY_UPDATE_REQUESTED) {
    *key_update_pending = 1;
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: received with update_requested, "
                   "response pending");
  } else {
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: received with update_not_requested");
  }

  return 0;
}

/* Send KeyUpdate response and update sending keys */
SFUNC int fio_tls13_send_key_update_response(
    uint8_t *out,
    size_t out_capacity,
    uint8_t *traffic_secret,
    fio_tls13_record_keys_s *keys,
    uint8_t *key_update_pending,
    int use_sha384,
    size_t key_len,
    fio_tls13_cipher_type_e cipher_type) {
  if (!out || !traffic_secret || !keys || !key_update_pending)
    return -1;

  /* Build KeyUpdate message with update_not_requested */
  uint8_t ku_msg[5];
  int ku_len = fio_tls13_build_key_update(ku_msg,
                                          sizeof(ku_msg),
                                          FIO_TLS13_KEY_UPDATE_NOT_REQUESTED);
  if (ku_len < 0)
    return -1;

  /* Encrypt with OLD sending keys (before updating) */
  int enc_len = fio_tls13_record_encrypt(out,
                                         out_capacity,
                                         ku_msg,
                                         (size_t)ku_len,
                                         FIO_TLS13_CONTENT_HANDSHAKE,
                                         keys);
  if (enc_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: failed to encrypt response");
    return -1;
  }

  /* Now update sending keys */
  size_t hash_len = use_sha384 ? 48 : 32;

  /* Derive new sending traffic secret */
  uint8_t new_secret[48];
  uint8_t new_key[32];
  uint8_t new_iv[12];
  if (key_len > sizeof(new_key) ||
      fio_tls13_update_traffic_secret(new_secret, traffic_secret, use_sha384) ||
      fio_tls13_derive_traffic_keys(new_key,
                                    key_len,
                                    new_iv,
                                    new_secret,
                                    use_sha384)) {
    fio_secure_zero(new_secret, sizeof(new_secret));
    fio_secure_zero(new_key, sizeof(new_key));
    FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: key derivation failed");
    return -1;
  }

  /* Copy new secret back to caller's buffer (new sending keys derived) */
  FIO_MEMCPY(traffic_secret, new_secret, hash_len);

  /* Update sending keys and reset sequence number */
  fio_tls13_record_keys_init(keys,
                             new_key,
                             (uint8_t)key_len,
                             new_iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(new_secret, sizeof(new_secret));
  fio_secure_zero(new_key, sizeof(new_key));
  fio_secure_zero(new_iv, sizeof(new_iv));

  /* Clear pending flag */
  *key_update_pending = 0;

  FIO_LOG_DEBUG2("TLS 1.3 KeyUpdate: sent response, updated sending keys");

  return enc_len;
}

/* *****************************************************************************
TLS 1.3 Record Layer Implementation (RFC 8446 Section 5)
***************************************************************************** */

/* Build per-record nonce: sequence_number XOR iv */
IFUNC void fio_tls13_build_nonce(uint8_t nonce[12],
                                 const uint8_t iv[12],
                                 uint64_t seq) {
  /* Copy IV to nonce */
  FIO_MEMCPY(nonce, iv, 12);

  /* XOR sequence number into rightmost 8 bytes (big-endian)
   * Sequence number is padded to 12 bytes with leading zeros,
   * so we only XOR the last 8 bytes */
  nonce[4] ^= (uint8_t)(seq >> 56);
  nonce[5] ^= (uint8_t)(seq >> 48);
  nonce[6] ^= (uint8_t)(seq >> 40);
  nonce[7] ^= (uint8_t)(seq >> 32);
  nonce[8] ^= (uint8_t)(seq >> 24);
  nonce[9] ^= (uint8_t)(seq >> 16);
  nonce[10] ^= (uint8_t)(seq >> 8);
  nonce[11] ^= (uint8_t)(seq);
}

/* Parse record header */
SFUNC const uint8_t *fio_tls13_record_parse_header(
    const uint8_t *data,
    size_t data_len,
    fio_tls13_content_type_e *content_type,
    size_t *payload_len) {
  /* Need at least header */
  if (!data || data_len < FIO_TLS13_RECORD_HEADER_LEN)
    return NULL;

  /* Extract content type */
  uint8_t ct = data[0];

  /* Validate content type */
  if (ct != FIO_TLS13_CONTENT_CHANGE_CIPHER_SPEC &&
      ct != FIO_TLS13_CONTENT_ALERT && ct != FIO_TLS13_CONTENT_HANDSHAKE &&
      ct != FIO_TLS13_CONTENT_APPLICATION_DATA) {
    return NULL;
  }

  /* Extract length (big-endian) */
  uint16_t len = fio_buf2u16_be(data + 3);

  /* Validate length (RFC 8446 §5.1: max 2^14 + 256 = 16640 bytes) */
  if (len > FIO_TLS13_MAX_CIPHERTEXT_LEN) {
    FIO_LOG_DEBUG2("TLS 1.3: ciphertext too large (%u > %d), record_overflow",
                   (unsigned)len,
                   FIO_TLS13_MAX_CIPHERTEXT_LEN);
    return NULL;
  }

  /* Check if we have complete record */
  if (data_len < (size_t)(FIO_TLS13_RECORD_HEADER_LEN + len))
    return NULL;

  if (content_type)
    *content_type = (fio_tls13_content_type_e)ct;
  if (payload_len)
    *payload_len = len;

  return data + FIO_TLS13_RECORD_HEADER_LEN;
}

/* Initialize record keys */
SFUNC void fio_tls13_record_keys_init(fio_tls13_record_keys_s *keys,
                                      const uint8_t *key,
                                      uint8_t key_len,
                                      const uint8_t iv[12],
                                      fio_tls13_cipher_type_e cipher_type) {
  if (!keys)
    return;

  FIO_MEMSET(keys, 0, sizeof(*keys));

  /* Validate and copy key */
  if (key && key_len > 0) {
    uint8_t copy_len = (key_len > 32) ? 32 : key_len;
    FIO_MEMCPY(keys->key, key, copy_len);
    keys->key_len = copy_len;
  }

  /* Copy IV */
  if (iv)
    FIO_MEMCPY(keys->iv, iv, FIO_TLS13_IV_LEN);

  keys->cipher_type = (uint8_t)cipher_type;
  keys->sequence_number = 0;
}

/* Clear sensitive key material */
IFUNC void fio_tls13_record_keys_clear(fio_tls13_record_keys_s *keys) {
  if (keys)
    fio_secure_zero(keys, sizeof(*keys));
}

/* Internal: key length required by a cipher (0 for unknown ciphers) */
FIO_IFUNC uint8_t fio___tls13_cipher_key_len(fio_tls13_cipher_type_e c) {
  return c == FIO_TLS13_CIPHER_AES_128_GCM ? 16
         : (c == FIO_TLS13_CIPHER_AES_256_GCM ||
            c == FIO_TLS13_CIPHER_CHACHA20_POLY1305)
             ? 32
             : 0;
}

/* Internal: AEAD encrypt using appropriate cipher */
FIO_SFUNC int fio___tls13_aead_encrypt(uint8_t *ciphertext,
                                       uint8_t *tag,
                                       const uint8_t *plaintext,
                                       size_t plaintext_len,
                                       const uint8_t *aad,
                                       size_t aad_len,
                                       const uint8_t *key,
                                       uint8_t key_len,
                                       const uint8_t *nonce,
                                       fio_tls13_cipher_type_e cipher_type) {
  /* Refuse keys inconsistent with the cipher (e.g. a short key) */
  if (key_len != fio___tls13_cipher_key_len(cipher_type))
    return -1;
  /* Copy plaintext to ciphertext buffer (in-place encryption) */
  if (plaintext != ciphertext && plaintext_len > 0)
    FIO_MEMCPY(ciphertext, plaintext, plaintext_len);

  switch (cipher_type) {
  case FIO_TLS13_CIPHER_AES_128_GCM:
    return fio_aes128_gcm_enc(tag,
                              ciphertext,
                              plaintext_len,
                              aad,
                              aad_len,
                              key,
                              nonce);

  case FIO_TLS13_CIPHER_AES_256_GCM:
    return fio_aes256_gcm_enc(tag,
                              ciphertext,
                              plaintext_len,
                              aad,
                              aad_len,
                              key,
                              nonce);

  case FIO_TLS13_CIPHER_CHACHA20_POLY1305:
    return fio_chacha20_poly1305_enc(tag,
                                     ciphertext,
                                     plaintext_len,
                                     aad,
                                     aad_len,
                                     key,
                                     nonce);

  default: return -1;
  }
}

/* Internal: AEAD decrypt using appropriate cipher */
FIO_SFUNC int fio___tls13_aead_decrypt(uint8_t *plaintext,
                                       const uint8_t *tag,
                                       const uint8_t *ciphertext,
                                       size_t ciphertext_len,
                                       const uint8_t *aad,
                                       size_t aad_len,
                                       const uint8_t *key,
                                       uint8_t key_len,
                                       const uint8_t *nonce,
                                       fio_tls13_cipher_type_e cipher_type) {
  /* Refuse keys inconsistent with the cipher (e.g. a short key) */
  if (key_len != fio___tls13_cipher_key_len(cipher_type))
    return -1;
  /* Copy ciphertext to plaintext buffer (in-place decryption) */
  if (ciphertext != plaintext && ciphertext_len > 0)
    FIO_MEMCPY(plaintext, ciphertext, ciphertext_len);

  /* Need mutable tag for the decrypt functions */
  uint8_t tag_copy[FIO_TLS13_TAG_LEN];
  FIO_MEMCPY(tag_copy, tag, FIO_TLS13_TAG_LEN);

  int ret = -1;
  switch (cipher_type) {
  case FIO_TLS13_CIPHER_AES_128_GCM:
    ret = fio_aes128_gcm_dec(tag_copy,
                             plaintext,
                             ciphertext_len,
                             aad,
                             aad_len,
                             key,
                             nonce);
    break;

  case FIO_TLS13_CIPHER_AES_256_GCM:
    ret = fio_aes256_gcm_dec(tag_copy,
                             plaintext,
                             ciphertext_len,
                             aad,
                             aad_len,
                             key,
                             nonce);
    break;

  case FIO_TLS13_CIPHER_CHACHA20_POLY1305:
    ret = fio_chacha20_poly1305_dec(tag_copy,
                                    plaintext,
                                    ciphertext_len,
                                    aad,
                                    aad_len,
                                    key,
                                    nonce);
    break;

  default: ret = -1; break;
  }

  fio_secure_zero(tag_copy, sizeof(tag_copy));
  return ret;
}

/* Encrypt a TLS 1.3 record */
SFUNC int fio_tls13_record_encrypt(uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len,
                                   fio_tls13_content_type_e content_type,
                                   fio_tls13_record_keys_s *keys) {
  /* Never wrap the sequence number (nonce reuse): require a KeyUpdate. */
  if (!out || !keys || (!plaintext && plaintext_len) ||
      keys->sequence_number == UINT64_MAX)
    return -1;

  /* Validate plaintext length (RFC 8446 §5.1: max 2^14 = 16384 bytes) */
  if (plaintext_len > FIO_TLS13_MAX_PLAINTEXT_LEN) {
    FIO_LOG_DEBUG2("TLS 1.3: plaintext too large (%zu > %d), record_overflow",
                   plaintext_len,
                   FIO_TLS13_MAX_PLAINTEXT_LEN);
    return -1;
  }

  /* Calculate output size:
   * header(5) + plaintext + content_type(1) + tag(16) */
  size_t inner_len = plaintext_len + 1; /* plaintext + content_type byte */
  size_t total_len =
      FIO_TLS13_RECORD_HEADER_LEN + inner_len + FIO_TLS13_TAG_LEN;

  if (out_capacity < total_len)
    return -1;

  /* Build record header (this becomes the AAD) */
  uint8_t *header = out;
  header[0] = FIO_TLS13_CONTENT_APPLICATION_DATA; /* opaque_type always 23 */
  header[1] = FIO_TLS13_LEGACY_VERSION_MAJOR;
  header[2] = FIO_TLS13_LEGACY_VERSION_MINOR;
  fio_u2buf16_be(header + 3, (uint16_t)(inner_len + FIO_TLS13_TAG_LEN));

  /* Prepare inner plaintext: plaintext || content_type */
  uint8_t *ct_out = out + FIO_TLS13_RECORD_HEADER_LEN;

  /* Copy plaintext if provided */
  if (plaintext && plaintext_len > 0)
    FIO_MEMCPY(ct_out, plaintext, plaintext_len);

  /* Append content type */
  ct_out[plaintext_len] = (uint8_t)content_type;

  /* Build nonce */
  uint8_t nonce[FIO_TLS13_IV_LEN];
  fio_tls13_build_nonce(nonce, keys->iv, keys->sequence_number);

  /* Tag goes after ciphertext */
  uint8_t *tag = ct_out + inner_len;

  /* Encrypt with AAD = record header */
  int ret =
      fio___tls13_aead_encrypt(ct_out,
                               tag,
                               ct_out,
                               inner_len,
                               header,
                               FIO_TLS13_RECORD_HEADER_LEN,
                               keys->key,
                               keys->key_len,
                               nonce,
                               (fio_tls13_cipher_type_e)keys->cipher_type);

  /* Note: nonce is not secret (derived from IV and sequence number which
   * remain in memory), so no need to zero it for security. */

  if (ret != 0)
    return -1;

  /* Increment sequence number */
  ++keys->sequence_number;

  return (int)total_len;
}

/* Decrypt a TLS 1.3 record */
SFUNC int fio_tls13_record_decrypt(uint8_t *out,
                                   size_t out_capacity,
                                   fio_tls13_content_type_e *content_type,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len,
                                   fio_tls13_record_keys_s *keys) {
  if (!out || !ciphertext || !keys || !content_type ||
      keys->sequence_number == UINT64_MAX)
    return -1;

  /* Parse header */
  fio_tls13_content_type_e outer_type;
  size_t payload_len;
  const uint8_t *payload = fio_tls13_record_parse_header(ciphertext,
                                                         ciphertext_len,
                                                         &outer_type,
                                                         &payload_len);
  if (!payload)
    return -1;

  /* For encrypted records, outer type must be application_data */
  if (outer_type != FIO_TLS13_CONTENT_APPLICATION_DATA)
    return -1;

  /* Payload must include at least tag + 1 byte (content type) */
  if (payload_len < FIO_TLS13_TAG_LEN + 1)
    return -1;

  /* Calculate inner ciphertext length (excluding tag) */
  size_t inner_ct_len = payload_len - FIO_TLS13_TAG_LEN;

  /* The plaintext length (excluding padding and the content type byte) is
   * only known after decryption; `out_capacity` is enforced before copying.
   * AEAD decryption is performed in-place in the ciphertext buffer. */
  if (inner_ct_len == 0)
    return -1;

  /* Extract tag (last 16 bytes of payload) */
  const uint8_t *tag = payload + inner_ct_len;

  /* Build nonce */
  uint8_t nonce[FIO_TLS13_IV_LEN];
  fio_tls13_build_nonce(nonce, keys->iv, keys->sequence_number);

  /* AAD is the 5-byte record header */
  const uint8_t *aad = ciphertext;

  /* Decrypt in-place in the ciphertext buffer to avoid requiring the caller
   * to allocate space for the internal content type byte. The ciphertext
   * buffer is a receive buffer that gets consumed after decryption. */
  uint8_t *dec_buf = (uint8_t *)(uintptr_t)payload;
  int ret =
      fio___tls13_aead_decrypt(dec_buf,
                               tag,
                               payload,
                               inner_ct_len,
                               aad,
                               FIO_TLS13_RECORD_HEADER_LEN,
                               keys->key,
                               keys->key_len,
                               nonce,
                               (fio_tls13_cipher_type_e)keys->cipher_type);

  /* Note: nonce is not secret (derived from IV and sequence number which
   * remain in memory), so no need to zero it for security. */

  if (ret != 0)
    return -1;

  /* Scan backwards to find real content type (skip zero padding)
   * Per RFC 8446: zeros are optional padding, real content type is
   * the last non-zero byte */
  size_t pt_len = inner_ct_len;
  while (pt_len > 0 && dec_buf[pt_len - 1] == 0)
    --pt_len;

  /* Must have at least the content type byte (RFC 8446 §5.4) */
  if (pt_len == 0) {
    FIO_LOG_DEBUG2("TLS 1.3: no content type in decrypted record, "
                   "unexpected_message");
    return -1;
  }

  /* Last non-zero byte is the content type */
  uint8_t inner_type = dec_buf[pt_len - 1];
  --pt_len; /* Exclude content type from plaintext length */

  /* Validate content type */
  if (inner_type != FIO_TLS13_CONTENT_ALERT &&
      inner_type != FIO_TLS13_CONTENT_HANDSHAKE &&
      inner_type != FIO_TLS13_CONTENT_APPLICATION_DATA) {
    /* Zero out decrypted data */
    fio_secure_zero(dec_buf, inner_ct_len);
    return -1;
  }

  /* Enforce the caller's actual output capacity (padding may vary) */
  if (pt_len > out_capacity) {
    fio_secure_zero(dec_buf, inner_ct_len);
    return -1;
  }

  /* Copy plaintext to output buffer (memmove: `out` may alias the record) */
  if (pt_len > 0)
    FIO_MEMMOVE(out, dec_buf, pt_len);

  *content_type = (fio_tls13_content_type_e)inner_type;

  /* Increment sequence number */
  ++keys->sequence_number;

  return (int)pt_len;
}

/* *****************************************************************************
TLS 1.3 Alert Sending Implementation (RFC 8446 Section 6)
***************************************************************************** */

/* Build an encrypted alert record */
SFUNC int fio_tls13_send_alert(uint8_t *out,
                               size_t out_capacity,
                               uint8_t alert_level,
                               uint8_t alert_desc,
                               fio_tls13_record_keys_s *keys) {
  if (!out || !keys)
    return -1;

  /* Alert message is 2 bytes: level + description */
  uint8_t alert_data[2];
  alert_data[0] = alert_level;
  alert_data[1] = alert_desc;

  FIO_LOG_DEBUG2("TLS 1.3: Sending alert: %s (level=%d, desc=%d)",
                 fio_tls13_alert_name(alert_desc),
                 alert_level,
                 alert_desc);

  /* Encrypt the alert as an alert record */
  return fio_tls13_record_encrypt(out,
                                  out_capacity,
                                  alert_data,
                                  2,
                                  FIO_TLS13_CONTENT_ALERT,
                                  keys);
}

/* Build an unencrypted alert record */
SFUNC int fio_tls13_send_alert_plaintext(uint8_t *out,
                                         size_t out_capacity,
                                         uint8_t alert_level,
                                         uint8_t alert_desc) {
  if (!out || out_capacity < 7)
    return -1;

  FIO_LOG_DEBUG2("TLS 1.3: Sending plaintext alert: %s (level=%d, desc=%d)",
                 fio_tls13_alert_name(alert_desc),
                 alert_level,
                 alert_desc);

  /* Record header: type(1) + version(2) + length(2) */
  out[0] = FIO_TLS13_CONTENT_ALERT;
  out[1] = FIO_TLS13_LEGACY_VERSION_MAJOR;
  out[2] = FIO_TLS13_LEGACY_VERSION_MINOR;
  out[3] = 0;
  out[4] = 2; /* Alert is 2 bytes */

  /* Alert message: level(1) + description(1) */
  out[5] = alert_level;
  out[6] = alert_desc;

  return 7;
}

/* *****************************************************************************
TLS 1.3 Handshake Message Implementation (RFC 8446 Section 4)
***************************************************************************** */

/* Internal: Write uint16 big-endian */
FIO_SFUNC void fio___tls13_write_u16(uint8_t *out, uint16_t val) {
  out[0] = (uint8_t)(val >> 8);
  out[1] = (uint8_t)(val & 0xFF);
}

/* Internal: Read uint16 big-endian */
FIO_SFUNC uint16_t fio___tls13_read_u16(const uint8_t *data) {
  return (uint16_t)((data[0] << 8) | data[1]);
}

/* Internal: Write uint24 big-endian */
FIO_SFUNC void fio___tls13_write_u24(uint8_t *out, uint32_t val) {
  out[0] = (uint8_t)((val >> 16) & 0xFF);
  out[1] = (uint8_t)((val >> 8) & 0xFF);
  out[2] = (uint8_t)(val & 0xFF);
}

/* Internal: Read uint24 big-endian */
FIO_SFUNC uint32_t fio___tls13_read_u24(const uint8_t *data) {
  return ((uint32_t)data[0] << 16) | ((uint32_t)data[1] << 8) |
         (uint32_t)data[2];
}

/* Parse handshake header */
SFUNC const uint8_t *fio_tls13_parse_handshake_header(
    const uint8_t *data,
    size_t data_len,
    fio_tls13_handshake_type_e *msg_type,
    size_t *body_len) {
  /* Handshake header is 4 bytes: type(1) + length(3) */
  if (!data || data_len < 4)
    return NULL;

  uint8_t type = data[0];
  uint32_t len = fio___tls13_read_u24(data + 1);

  /* Validate we have complete message */
  if (data_len < 4 + len)
    return NULL;

  if (msg_type)
    *msg_type = (fio_tls13_handshake_type_e)type;
  if (body_len)
    *body_len = len;

  return data + 4;
}

/* Write handshake header */
SFUNC void fio_tls13_write_handshake_header(uint8_t *out,
                                            fio_tls13_handshake_type_e msg_type,
                                            size_t body_len) {
  if (!out)
    return;
  out[0] = (uint8_t)msg_type;
  fio___tls13_write_u24(out + 1, (uint32_t)body_len);
}

/* *****************************************************************************
ClientHello Building Implementation
***************************************************************************** */

/* Internal: Write SNI extension */
FIO_SFUNC size_t fio___tls13_write_ext_sni(uint8_t *out,
                                           const char *server_name) {
  if (!server_name)
    return 0;

  size_t name_len = 0;
  int has_colon = 0, has_name_char = 0;
  while (server_name[name_len] && name_len < 255) {
    const char c = (char)(server_name[name_len] | 32);
    has_colon |= (server_name[name_len] == ':');
    has_name_char |= (c >= 'a' && c <= 'z');
    ++name_len;
  }
  /* RFC 6066: SNI carries DNS host names only, never IP literals (the name is
   * still used for certificate verification against iPAddress SANs). */
  if (name_len == 0 || has_colon || !has_name_char)
    return 0;

  uint8_t *p = out;

  /* Extension type: server_name (0) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SERVER_NAME);
  p += 2;

  /* Extension data length: list_len(2) + entry_type(1) + name_len(2) + name */
  uint16_t ext_len = (uint16_t)(2 + 1 + 2 + name_len);
  fio___tls13_write_u16(p, ext_len);
  p += 2;

  /* Server name list length */
  fio___tls13_write_u16(p, (uint16_t)(1 + 2 + name_len));
  p += 2;

  /* Name type: host_name (0) */
  *p++ = 0;

  /* Host name length */
  fio___tls13_write_u16(p, (uint16_t)name_len);
  p += 2;

  /* Host name */
  FIO_MEMCPY(p, server_name, name_len);
  p += name_len;

  return (size_t)(p - out);
}

/* Internal: Write supported_versions extension (client) */
FIO_SFUNC size_t fio___tls13_write_ext_supported_versions(uint8_t *out) {
  uint8_t *p = out;

  /* Extension type: supported_versions (43) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SUPPORTED_VERSIONS);
  p += 2;

  /* Extension data length: versions_len(1) + version(2) */
  fio___tls13_write_u16(p, 3);
  p += 2;

  /* Versions length (1 version = 2 bytes) */
  *p++ = 2;

  /* TLS 1.3 (0x0304) */
  fio___tls13_write_u16(p, FIO_TLS13_VERSION_TLS13);
  p += 2;

  return (size_t)(p - out);
}

/* Internal: Write supported_groups extension */
FIO_SFUNC size_t fio___tls13_write_ext_supported_groups(uint8_t *out,
                                                        int include_hybrid) {
  uint8_t *p = out;

  /* Extension type: supported_groups (10) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SUPPORTED_GROUPS);
  p += 2;

  /* Extension data length: groups_len(2) + groups(2 each) */
  /* We support: x25519mlkem768 (if enabled), x25519, secp256r1 */
  int group_count = include_hybrid ? 3 : 2;
  fio___tls13_write_u16(p, (uint16_t)(2 + group_count * 2));
  p += 2;

  /* Groups length */
  fio___tls13_write_u16(p, (uint16_t)(group_count * 2));
  p += 2;

  /* X25519MLKEM768 (preferred if PQC enabled - post-quantum) */
  if (include_hybrid) {
    fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519MLKEM768);
    p += 2;
  }

  /* x25519 (classical preferred, fallback if PQC not supported) */
  fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519);
  p += 2;

  /* secp256r1 (fallback) */
  fio___tls13_write_u16(p, FIO_TLS13_GROUP_SECP256R1);
  p += 2;

  return (size_t)(p - out);
}

/* Logs a per-process configuration problem once as a warning (later
 * occurrences at DEBUG2) so that every connection doesn't flood the log.
 * The per-callsite flag is claimed with atomic OR: exactly one
 * caller sees 0 and emits the warning. */
#define FIO___TLS13_LOG_CONFIG(...)                                            \
  do {                                                                         \
    static unsigned fio___tls13_logged;                                        \
    if (fio_atomic_or(&fio___tls13_logged, 1U)) {                              \
      FIO_LOG_DEBUG2(__VA_ARGS__);                                             \
    } else {                                                                   \
      FIO_LOG_WARNING(__VA_ARGS__);                                            \
    }                                                                          \
  } while (0)

/* Signature schemes we verify (client and server side, RFC 8446 4.2.3):
 * every CertificateVerify scheme we accept, plus rsa_pkcs1_* which are
 * accepted only for certificate signatures (rejected in CertificateVerify).
 * We send no `signature_algorithms_cert`, so this list also names the
 * certificate signatures we accept; mldsa44 covers both uses
 * (draft-ietf-tls-mldsa-06 Section 3). */
static const uint16_t fio___tls13_sig_algos[] = {
    FIO_TLS13_SIGNATURE_ED25519,
    FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256,
    FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384,
    FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256,
    FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384,
    FIO_TLS13_SIGNATURE_RSA_PKCS1_SHA256,
    FIO_TLS13_SIGNATURE_RSA_PKCS1_SHA384,
#if defined(H___FIO_MLDSA___H)
    FIO_TLS13_SIGNATURE_MLDSA44,
#endif
};
#define FIO___TLS13_SIG_ALGOS_COUNT                                            \
  (sizeof(fio___tls13_sig_algos) / sizeof(fio___tls13_sig_algos[0]))
/* ClientHello scratch buffers reserve 32 bytes for this extension. */
FIO_ASSERT_STATIC(6 + 2 * FIO___TLS13_SIG_ALGOS_COUNT <= 32,
                  "TLS 1.3 signature_algorithms extension too long");

/* Internal: 1 if `scheme` is one of `fio___tls13_sig_algos`. Peer lists are
 * filtered with it, so unknown schemes can't crowd ours out of the fixed
 * 16-entry storage. */
FIO_IFUNC int fio___tls13_sig_algo_known(uint16_t scheme) {
  for (size_t i = 0; i < FIO___TLS13_SIG_ALGOS_COUNT; ++i)
    if (fio___tls13_sig_algos[i] == scheme)
      return 1;
  return 0;
}

/* Internal: the CertificateVerify scheme for a local key, honouring the
 * peer's `signature_algorithms` (RFC 8446 4.4.2.2 / 4.4.3).
 *
 * `key_algo` is the scheme configured for the key and names its type. An EC,
 * Ed25519 or ML-DSA-44 key has exactly one TLS 1.3 scheme (P-256: 0x0403,
 * P-384: 0x0503, Ed25519: 0x0807, ML-DSA-44: 0x0904); an RSA key signs RSA-PSS
 * (rsae) with SHA-256 or SHA-384, the configured hash preferred. Returns the
 * scheme, or 0 if the peer accepts none of them. */
FIO_SFUNC uint16_t fio___tls13_sig_select(uint16_t key_algo,
                                          const uint16_t *peer,
                                          size_t peer_count) {
  uint16_t candidates[2] = {key_algo, 0};
  if (key_algo == FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256)
    candidates[1] = FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384;
  else if (key_algo == FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384)
    candidates[1] = FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256;
  if (!key_algo || !peer)
    return 0;
  for (size_t c = 0; c < 2 && candidates[c]; ++c)
    for (size_t i = 0; i < peer_count; ++i)
      if (peer[i] == candidates[c])
        return candidates[c];
  return 0;
}

/* Internal: Write algos extension */
FIO_SFUNC size_t fio___tls13_write_ext_signature_algorithms(uint8_t *out) {
  uint8_t *p = out;

  /* Extension type: algos (13) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SIGNATURE_ALGORITHMS);
  p += 2;

  const uint16_t *algos = fio___tls13_sig_algos;
  size_t algo_count = FIO___TLS13_SIG_ALGOS_COUNT;

  /* Extension data length: algos_len(2) + algos */
  fio___tls13_write_u16(p, (uint16_t)(2 + algo_count * 2));
  p += 2;

  /* Algorithms length */
  fio___tls13_write_u16(p, (uint16_t)(algo_count * 2));
  p += 2;

  /* Write algorithms */
  for (size_t i = 0; i < algo_count; ++i) {
    fio___tls13_write_u16(p, algos[i]);
    p += 2;
  }

  return (size_t)(p - out);
}

/* Internal: Write key_share extension (client) - X25519 only */
FIO_SFUNC size_t fio___tls13_write_ext_key_share(uint8_t *out,
                                                 const uint8_t *x25519_pubkey) {
  if (!x25519_pubkey)
    return 0;

  uint8_t *p = out;

  /* Extension type: key_share (51) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_KEY_SHARE);
  p += 2;

  /* Extension data length: entries_len(2) + entry */
  /* Entry: group(2) + key_len(2) + key(32) = 36 bytes */
  fio___tls13_write_u16(p, 2 + 36);
  p += 2;

  /* Client key share entries length */
  fio___tls13_write_u16(p, 36);
  p += 2;

  /* Key share entry: x25519 */
  fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519);
  p += 2;

  /* Key length (32 for x25519) */
  fio___tls13_write_u16(p, 32);
  p += 2;

  /* Public key */
  fio_memcpy32(p, x25519_pubkey);
  p += 32;

  return (size_t)(p - out);
}

/* Internal: Write key_share extension with X25519MLKEM768 hybrid (client)
 * Per draft-ietf-tls-hybrid-design:
 * - Hybrid public key is ML-KEM-768_ek (1184) || X25519_pk (32) = 1216 bytes
 * - We send BOTH hybrid and X25519 key shares for maximum compatibility
 */
FIO_SFUNC size_t
fio___tls13_write_ext_key_share_hybrid(uint8_t *out,
                                       const uint8_t *hybrid_pubkey,
                                       const uint8_t *x25519_pubkey) {
  if (!hybrid_pubkey || !x25519_pubkey)
    return 0;

  uint8_t *p = out;

  /* Extension type: key_share (51) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_KEY_SHARE);
  p += 2;

  /* Calculate total key share entries length:
   * Entry 1 (X25519MLKEM768): group(2) + key_len(2) + key(1216) = 1220 bytes
   * Entry 2 (X25519): group(2) + key_len(2) + key(32) = 36 bytes
   * Total entries: 1256 bytes
   */
  uint16_t entries_len = (2 + 2 + 1216) + (2 + 2 + 32);

  /* Extension data length: entries_len(2) + entries */
  fio___tls13_write_u16(p, (uint16_t)(2 + entries_len));
  p += 2;

  /* Client key share entries length */
  fio___tls13_write_u16(p, entries_len);
  p += 2;

  /* Key share entry 1: X25519MLKEM768 (preferred) */
  fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519MLKEM768);
  p += 2;
  fio___tls13_write_u16(p, 1216); /* hybrid public key length */
  p += 2;
  FIO_MEMCPY(p, hybrid_pubkey, 1216);
  p += 1216;

  /* Key share entry 2: X25519 (fallback for servers without PQC) */
  fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519);
  p += 2;
  fio___tls13_write_u16(p, 32);
  p += 2;
  fio_memcpy32(p, x25519_pubkey);
  p += 32;

  return (size_t)(p - out);
}

/* *****************************************************************************
ALPN Extension Building/Parsing (RFC 7301)

ALPN allows client and server to negotiate application protocol over TLS.
Essential for HTTP/2 ("h2"), gRPC, and other protocols sharing port 443.

Client sends in ClientHello:
  struct {
    ProtocolName protocol_name_list<2..2^16-1>;
  } ProtocolNameList;

  struct {
    opaque ProtocolName<1..2^8-1>;
  } ProtocolName;

Server responds in EncryptedExtensions with single selected protocol.
***************************************************************************** */

/**
 * Internal: Write ALPN extension for ClientHello.
 *
 * Converts comma-separated protocol list to wire format.
 * Example: "h2,http/1.1" -> [2,"h2"][8,"http/1.1"]
 *
 * @param out       Output buffer
 * @param protocols Comma-separated protocol list (e.g., "h2,http/1.1")
 * @return Number of bytes written, or 0 if no protocols
 */
FIO_SFUNC size_t fio___tls13_write_ext_alpn(uint8_t *out,
                                            const char *protocols) {
  if (!protocols || !protocols[0])
    return 0;

  uint8_t *p = out;

  /* Extension type: ALPN (16) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_ALPN);
  p += 2;

  /* Skip extension length and list length for now */
  uint8_t *ext_len_ptr = p;
  p += 2;
  uint8_t *list_len_ptr = p;
  p += 2;
  uint8_t *list_start = p;

  /* Parse comma-separated protocols and write each one */
  const char *proto_start = protocols;
  while (*proto_start) {
    /* Find end of this protocol name */
    const char *proto_end = proto_start;
    while (*proto_end && *proto_end != ',')
      ++proto_end;

    size_t proto_len = (size_t)(proto_end - proto_start);
    if (proto_len > 0 && proto_len < 256) {
      /* Write length-prefixed protocol name */
      *p++ = (uint8_t)proto_len;
      FIO_MEMCPY(p, proto_start, proto_len);
      p += proto_len;
    }

    /* Skip comma if present */
    if (*proto_end == ',')
      proto_start = proto_end + 1;
    else
      break;
  }

  /* Calculate and write lengths */
  size_t list_len = (size_t)(p - list_start);
  if (list_len == 0)
    return 0; /* No valid protocols */

  fio___tls13_write_u16(list_len_ptr, (uint16_t)list_len);
  fio___tls13_write_u16(ext_len_ptr, (uint16_t)(list_len + 2));

  return (size_t)(p - out);
}

/**
 * Internal: Parse ALPN extension from ClientHello.
 *
 * Extracts protocol names from wire format into parsed structure.
 *
 * @param data     Extension data (after type and length)
 * @param data_len Length of extension data
 * @param protos   Output: array of protocol name pointers
 * @param lens     Output: array of protocol name lengths
 * @param max_count Maximum number of protocols to extract
 * @return Number of protocols extracted, or -1 on error
 */
FIO_SFUNC int fio___tls13_parse_alpn_extension(const uint8_t *data,
                                               size_t data_len,
                                               fio_buf_info_s *protos,
                                               size_t max_count) {
  if (!data || data_len < 2 || !protos)
    return -1;

  /* Read protocol name list length */
  uint16_t list_len = fio___tls13_read_u16(data);
  if ((size_t)list_len + 2 > data_len)
    return -1;

  const uint8_t *p = data + 2;
  const uint8_t *end = p + list_len;
  size_t count = 0;

  while (p < end && count < max_count) {
    if (p + 1 > end)
      break;
    uint8_t proto_len = *p++;
    if (proto_len == 0 || p + proto_len > end)
      break;

    protos[count].buf = (char *)p;
    protos[count].len = proto_len;
    ++count;
    p += proto_len;
  }

  return (int)count;
}

/**
 * Internal: Build ALPN extension for EncryptedExtensions (server response).
 *
 * Server responds with single selected protocol.
 *
 * @param out          Output buffer
 * @param selected     Selected protocol name
 * @param selected_len Length of selected protocol name
 * @return Number of bytes written
 */
FIO_SFUNC size_t fio___tls13_build_alpn_response(uint8_t *out,
                                                 const char *selected,
                                                 size_t selected_len) {
  if (!out || !selected || selected_len == 0 || selected_len > 255)
    return 0;

  uint8_t *p = out;

  /* Extension type: ALPN (16) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_ALPN);
  p += 2;

  /* Extension length: list_len(2) + proto_len(1) + proto */
  fio___tls13_write_u16(p, (uint16_t)(2 + 1 + selected_len));
  p += 2;

  /* Protocol name list length: proto_len(1) + proto */
  fio___tls13_write_u16(p, (uint16_t)(1 + selected_len));
  p += 2;

  /* Selected protocol (length-prefixed) */
  *p++ = (uint8_t)selected_len;
  FIO_MEMCPY(p, selected, selected_len);
  p += selected_len;

  return (size_t)(p - out);
}

/**
 * Internal: Parse ALPN response from EncryptedExtensions.
 *
 * @param data         Extension data (after type and length)
 * @param data_len     Length of extension data
 * @param selected     Output: selected protocol name
 * @param selected_len Output: length of selected protocol
 * @param max_len      Maximum length for selected buffer
 * @return 0 on success, -1 on error
 */
FIO_SFUNC int fio___tls13_parse_alpn_response(const uint8_t *data,
                                              size_t data_len,
                                              char *selected,
                                              size_t *selected_len,
                                              size_t max_len) {
  if (!data || data_len < 3 || !selected || !selected_len)
    return -1;

  /* Read protocol name list length */
  uint16_t list_len = fio___tls13_read_u16(data);
  if ((size_t)list_len + 2 > data_len || list_len < 2)
    return -1;

  /* Read single protocol */
  uint8_t proto_len = data[2];
  if (proto_len == 0 || proto_len + 1 > list_len)
    return -1;
  if (proto_len >= max_len)
    return -1;

  FIO_MEMCPY(selected, data + 3, proto_len);
  selected[proto_len] = '\0';
  *selected_len = proto_len;

  return 0;
}

/**
 * Internal: Select ALPN protocol from client's offer.
 *
 * Server selects first matching protocol from its supported list.
 *
 * @param client_protos   Array of client protocol name pointers
 * @param client_lens     Array of client protocol name lengths
 * @param client_count    Number of client protocols
 * @param server_protos   Server's supported protocols (comma-separated)
 * @param selected        Output: selected protocol name
 * @param selected_len    Output: length of selected protocol
 * @param max_len         Maximum length for selected buffer
 * @return 0 on success, -1 if no match
 */
FIO_SFUNC int fio___tls13_select_alpn(const fio_buf_info_s *client_protos,
                                      size_t client_count,
                                      const char *server_protos,
                                      char *selected,
                                      size_t *selected_len,
                                      size_t max_len) {
  if (!client_protos || client_count == 0)
    return -1;
  if (!server_protos || !server_protos[0])
    return -1;
  if (!selected || !selected_len)
    return -1;

  /* Parse server's comma-separated list and find first match */
  const char *srv_start = server_protos;
  while (*srv_start) {
    /* Find end of this server protocol */
    const char *srv_end = srv_start;
    while (*srv_end && *srv_end != ',')
      ++srv_end;
    size_t srv_len = (size_t)(srv_end - srv_start);

    /* Check against each client protocol */
    for (size_t i = 0; i < client_count; ++i) {
      if (client_protos[i].len == srv_len &&
          FIO_MEMCMP(client_protos[i].buf, srv_start, srv_len) == 0) {
        /* Match found */
        if (srv_len >= max_len)
          return -1;
        FIO_MEMCPY(selected, srv_start, srv_len);
        selected[srv_len] = '\0';
        *selected_len = srv_len;
        return 0;
      }
    }

    /* Move to next server protocol */
    if (*srv_end == ',')
      srv_start = srv_end + 1;
    else
      break;
  }

  return -1; /* No match */
}

/* Build ClientHello message */
SFUNC int fio_tls13_build_client_hello(uint8_t *out,
                                       size_t out_capacity,
                                       const uint8_t random[32],
                                       const char *server_name,
                                       const uint8_t *x25519_pubkey,
                                       const uint16_t *cipher_suites,
                                       size_t cipher_suite_count) {
  if (!out || !random || out_capacity < 256)
    return -1;

  /* Default cipher suites if none provided */
  static const uint16_t default_suites[] = {
      FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256,
      FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256,
      FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384};
  if (!cipher_suites || cipher_suite_count == 0) {
    cipher_suites = default_suites;
    cipher_suite_count = 3;
  }

  /* Extensions are built in a bounded scratch buffer first:
   * SNI (<= 264) + versions (7) + groups (<= 16) + algos (<= 32) +
   * key_share (42) always fit in 512 bytes. */
  uint8_t ext[512];
  uint8_t *e = ext;
  e += fio___tls13_write_ext_sni(e, server_name);
  e += fio___tls13_write_ext_supported_versions(e);
  /* supported_groups extension (no hybrid in standalone function) */
  e += fio___tls13_write_ext_supported_groups(e, 0);
  e += fio___tls13_write_ext_signature_algorithms(e);
  if (x25519_pubkey)
    e += fio___tls13_write_ext_key_share(e, x25519_pubkey);
  size_t ext_len = (size_t)(e - ext);

  /* Check output capacity before writing anything:
   * header(4) + version(2) + random(32) + session_id(1) + suites(2 + 2n) +
   * compression(2) + extensions(2 + ext_len) */
  if (cipher_suite_count > (out_capacity >> 1))
    return -1;
  size_t total_len =
      4 + 2 + 32 + 1 + 2 + (cipher_suite_count << 1) + 2 + 2 + ext_len;
  if (total_len > out_capacity || total_len > FIO_TLS13_MAX_PLAINTEXT_LEN)
    return -1;

  uint8_t *p = out + 4; /* Skip handshake header for now */

  /* Legacy version: TLS 1.2 (0x0303) */
  fio___tls13_write_u16(p, FIO_TLS13_VERSION_TLS12);
  p += 2;

  /* Random (32 bytes) */
  fio_memcpy32(p, random);
  p += 32;

  /* Legacy session ID (empty for TLS 1.3) */
  *p++ = 0;

  /* Cipher suites */
  fio___tls13_write_u16(p, (uint16_t)(cipher_suite_count * 2));
  p += 2;
  for (size_t i = 0; i < cipher_suite_count; ++i) {
    fio___tls13_write_u16(p, cipher_suites[i]);
    p += 2;
  }

  /* Legacy compression methods (only null) */
  *p++ = 1; /* Length */
  *p++ = 0; /* null compression */

  /* Extensions */
  fio___tls13_write_u16(p, (uint16_t)ext_len);
  p += 2;
  FIO_MEMCPY(p, ext, ext_len);

  /* Write handshake header */
  fio_tls13_write_handshake_header(out,
                                   FIO_TLS13_HS_CLIENT_HELLO,
                                   total_len - 4);

  return (int)total_len;
}

/* *****************************************************************************
ServerHello Parsing Implementation
***************************************************************************** */

/* HelloRetryRequest random value */
static const uint8_t fio___tls13_hrr_random[32] = {
    0xCF, 0x21, 0xAD, 0x74, 0xE5, 0x9A, 0x61, 0x11, 0xBE, 0x1D, 0x8C,
    0x02, 0x1E, 0x65, 0xB8, 0x91, 0xC2, 0xA2, 0x11, 0x16, 0x7A, 0xBB,
    0x8C, 0x5E, 0x07, 0x9E, 0x09, 0xE2, 0xC8, 0xA8, 0x33, 0x9C};

/* Parse ServerHello message */
SFUNC int fio_tls13_parse_server_hello(fio_tls13_server_hello_s *out,
                                       const uint8_t *data,
                                       size_t data_len) {
  if (!out || !data)
    return -1;

  FIO_MEMSET(out, 0, sizeof(*out));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Minimum ServerHello: version(2) + random(32) + session_id_len(1) +
   * cipher_suite(2) + compression(1) = 38 bytes */
  if (data_len < 38)
    return -1;

  /* Legacy version (should be 0x0303) */
  uint16_t version = fio___tls13_read_u16(p);
  p += 2;
  if (version != FIO_TLS13_VERSION_TLS12)
    return -1;

  /* Random (32 bytes) */
  fio_memcpy32(out->random, p);
  p += 32;

  /* Check for HelloRetryRequest */
  out->is_hello_retry_request =
      (FIO_MEMCMP(out->random, fio___tls13_hrr_random, 32) == 0);

  /* Legacy session ID (echo of client's, skip it) */
  uint8_t session_id_len = *p++;
  if (p + session_id_len > end)
    return -1;
  p += session_id_len;

  /* Cipher suite */
  if (p + 2 > end)
    return -1;
  out->cipher_suite = fio___tls13_read_u16(p);
  p += 2;

  /* Legacy compression method (must be 0) */
  if (p + 1 > end)
    return -1;
  if (*p++ != 0)
    return -1;

  /* Extensions (TLS 1.3 requires supported_versions, RFC 8446 4.2.1) */
  if (p + 2 > end)
    return -1;

  int has_supported_versions = 0;
  uint16_t ext_len = fio___tls13_read_u16(p);
  p += 2;

  if (p + ext_len > end)
    return -1;

  const uint8_t *ext_end = p + ext_len;

  /* Parse extensions */
  while (p + 4 <= ext_end) {
    uint16_t ext_type = fio___tls13_read_u16(p);
    p += 2;
    uint16_t ext_data_len = fio___tls13_read_u16(p);
    p += 2;

    if (p + ext_data_len > ext_end)
      return -1;

    switch (ext_type) {
    case FIO_TLS13_EXT_KEY_SHARE:
      /* In ServerHello: group(2) + key_len(2) + key
       * In HelloRetryRequest: just group(2) per RFC 8446 Section 4.2.8
       * Key sizes: X25519=32, P-256=65, X25519MLKEM768=1120 */
      if (ext_data_len >= 2) {
        out->key_share_group = fio___tls13_read_u16(p);
        if (ext_data_len >= 4) {
          /* Normal ServerHello with full key share */
          uint16_t key_len = fio___tls13_read_u16(p + 2);
          if (key_len <= sizeof(out->key_share) &&
              ext_data_len >= 4 + key_len) {
            FIO_MEMCPY(out->key_share, p + 4, key_len);
            out->key_share_len = key_len;
          }
        }
        /* If ext_data_len == 2, it's HRR with just the group */
      }
      break;

    case FIO_TLS13_EXT_SUPPORTED_VERSIONS:
      /* supported_versions in ServerHello: just the selected version (2 bytes)
       */
      if (ext_data_len != 2 || has_supported_versions ||
          fio___tls13_read_u16(p) != FIO_TLS13_VERSION_TLS13)
        return -1; /* Must be exactly TLS 1.3 */
      has_supported_versions = 1;
      break;

    default:
      /* Ignore unknown extensions */
      break;
    }

    p += ext_data_len;
  }

  return has_supported_versions ? 0 : -1;
}

/* *****************************************************************************
EncryptedExtensions Parsing Implementation
***************************************************************************** */

SFUNC int fio_tls13_parse_encrypted_extensions(
    fio_tls13_encrypted_extensions_s *out,
    const uint8_t *data,
    size_t data_len) {
  if (!out || !data)
    return -1;

  FIO_MEMSET(out, 0, sizeof(*out));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Extensions length */
  if (p + 2 > end)
    return -1;

  uint16_t ext_len = fio___tls13_read_u16(p);
  p += 2;

  if (p + ext_len > end)
    return -1;

  const uint8_t *ext_end = p + ext_len;

  /* Parse extensions */
  while (p + 4 <= ext_end) {
    uint16_t ext_type = fio___tls13_read_u16(p);
    p += 2;
    uint16_t ext_data_len = fio___tls13_read_u16(p);
    p += 2;

    if (p + ext_data_len > ext_end)
      return -1;

    switch (ext_type) {
    case FIO_TLS13_EXT_SERVER_NAME:
      /* Server acknowledged SNI (empty extension) */
      out->has_server_name = 1;
      break;

    case FIO_TLS13_EXT_ALPN:
      /* ALPN response - server selected protocol */
      if (fio___tls13_parse_alpn_response(p,
                                          ext_data_len,
                                          out->alpn_selected,
                                          &out->alpn_selected_len,
                                          sizeof(out->alpn_selected)) == 0) {
        FIO_LOG_DEBUG2("TLS 1.3: Server selected ALPN: %s", out->alpn_selected);
      }
      break;

    default:
      /* Ignore other extensions */
      break;
    }

    p += ext_data_len;
  }

  return 0;
}

/* *****************************************************************************
Certificate Parsing Implementation
***************************************************************************** */

SFUNC int fio_tls13_parse_certificate(fio_tls13_certificate_s *out,
                                      const uint8_t *data,
                                      size_t data_len) {
  if (!out || !data)
    return -1;

  FIO_MEMSET(out, 0, sizeof(*out));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Certificate request context length (should be 0 for server cert) */
  if (p + 1 > end)
    return -1;
  uint8_t ctx_len = *p++;
  if (p + ctx_len > end)
    return -1;
  p += ctx_len;

  /* Certificate list length (3 bytes) */
  if (p + 3 > end)
    return -1;
  uint32_t list_len = fio___tls13_read_u24(p);
  p += 3;

  if (p + list_len > end)
    return -1;

  /* Parse first certificate entry */
  if (list_len < 3)
    return -1;

  /* Certificate data length (3 bytes) */
  uint32_t cert_len = fio___tls13_read_u24(p);
  p += 3;

  if (p + cert_len > end)
    return -1;

  /* Store pointer to first certificate */
  out->cert.buf = (unsigned char *)p;
  out->cert.len = cert_len;

  return 0;
}

/* *****************************************************************************
CertificateVerify Parsing Implementation
***************************************************************************** */

SFUNC int fio_tls13_parse_certificate_verify(
    fio_tls13_certificate_verify_s *out,
    const uint8_t *data,
    size_t data_len) {
  if (!out || !data)
    return -1;

  FIO_MEMSET(out, 0, sizeof(*out));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Signature algorithm (2 bytes) */
  if (p + 2 > end)
    return -1;
  out->signature_algo = fio___tls13_read_u16(p);
  p += 2;

  /* Signature length (2 bytes) */
  if (p + 2 > end)
    return -1;
  uint16_t sig_len = fio___tls13_read_u16(p);
  p += 2;

  /* Signature data: exactly the rest of the message */
  if ((size_t)(end - p) != sig_len)
    return -1;
  out->signature.buf = (unsigned char *)p;
  out->signature.len = sig_len;

  return 0;
}

/* *****************************************************************************
CertificateRequest Parsing/Building Implementation (RFC 8446 Section 4.3.2)

CertificateRequest is sent by the server to request client authentication.
Format:
  struct {
    opaque context<0..2^8-1>;
    Extension extensions<2..2^16-1>;
  } CertificateRequest;

Required extension: algos (13)
Optional extensions: authorities.buf (47), cert_algos
(50)
***************************************************************************** */

/**
 * Parse CertificateRequest message.
 *
 * `out->algos` keeps the first 16 `signature_algorithms` entries this
 * implementation supports, in the peer's order; other schemes are skipped.
 *
 * @param out      Output structure for parsed data
 * @param data     Message body (after handshake header)
 * @param data_len Length of message body
 * @return 0 on success, -1 on error
 */
SFUNC int fio_tls13_parse_certificate_request(
    fio_tls13_certificate_request_s *out,
    const uint8_t *data,
    size_t data_len);

/**
 * Build CertificateRequest message.
 *
 * @param out          Output buffer
 * @param out_capacity Capacity of output buffer
 * @param context      Certificate request context (random bytes, up to 255)
 * @param signature_algos     Signature algorithms to accept
 * @param signature_algo_count Number of signature algorithms
 * @return Message length on success, -1 on error
 */
SFUNC int fio_tls13_build_certificate_request(uint8_t *out,
                                              size_t out_capacity,
                                              fio_ubuf_info_s context,
                                              const uint16_t *signature_algos,
                                              size_t signature_algo_count);

/**
 * Returns an output capacity sufficient for every `fio_tls13_server_process`
 * and `fio_tls13_client_process` call of an endpoint presenting `chain`
 * (`count` DER certificates, leaf first; `count` may be 0).
 *
 * The encrypted handshake flight (EncryptedExtensions, CertificateRequest,
 * Certificate, CertificateVerify, Finished) is split into records of at most
 * 16 KiB of plaintext, so its size grows with the chain. Smaller buffers make
 * a handshake that sends a long chain fail.
 */
SFUNC size_t fio_tls13_flight_size(const fio_ubuf_info_s *chain, size_t count);

/* CertificateRequest parsing implementation */
SFUNC int fio_tls13_parse_certificate_request(
    fio_tls13_certificate_request_s *out,
    const uint8_t *data,
    size_t data_len) {
  if (!out || !data)
    return -1;

  FIO_MEMSET(out, 0, sizeof(*out));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Certificate request context length (1 byte) */
  if (p + 1 > end)
    return -1;
  uint8_t ctx_len = *p++;
  if (p + ctx_len > end)
    return -1;

  /* Copy context */
  out->context_len = ctx_len;
  if (ctx_len > 0)
    FIO_MEMCPY(out->context, p, ctx_len);
  p += ctx_len;

  /* Extensions length (2 bytes) */
  if (p + 2 > end)
    return -1;
  uint16_t ext_len = fio___tls13_read_u16(p);
  p += 2;
  if (p + ext_len > end)
    return -1;

  const uint8_t *ext_end = p + ext_len;
  int has_sig_algs = 0;

  /* Parse extensions */
  while (p + 4 <= ext_end) {
    uint16_t ext_type = fio___tls13_read_u16(p);
    p += 2;
    uint16_t ext_data_len = fio___tls13_read_u16(p);
    p += 2;

    if (p + ext_data_len > ext_end)
      return -1;

    switch (ext_type) {
    case FIO_TLS13_EXT_SIGNATURE_ALGORITHMS: {
      /* algos extension (REQUIRED) */
      if (ext_data_len < 2)
        break;
      uint16_t algos_len = fio___tls13_read_u16(p);
      if (algos_len + 2 > ext_data_len || algos_len % 2 != 0)
        break;
      const uint8_t *algos = p + 2;
      size_t count = 0;
      /* keep the first 16 schemes we support (peer lists can be longer) */
      for (size_t i = 0; i < (size_t)(algos_len / 2) && count < 16; ++i) {
        uint16_t scheme = fio___tls13_read_u16(algos + i * 2);
        if (fio___tls13_sig_algo_known(scheme))
          out->algos[count++] = scheme;
      }
      out->algo_count = count;
      has_sig_algs = 1;
      break;
    }

    case FIO_TLS13_EXT_SIGNATURE_ALGORITHMS_CERT: {
      /* cert_algos extension (optional) */
      if (ext_data_len < 2)
        break;
      uint16_t algos_len = fio___tls13_read_u16(p);
      if (algos_len + 2 > ext_data_len || algos_len % 2 != 0)
        break;
      const uint8_t *algos = p + 2;
      size_t count = algos_len / 2;
      if (count > 16)
        count = 16;
      for (size_t i = 0; i < count; ++i)
        out->cert_algos[i] = fio___tls13_read_u16(algos + i * 2);
      out->cert_algos_count = count;
      break;
    }

    case FIO_TLS13_EXT_CERTIFICATE_AUTHORITIES: {
      /* authorities.buf extension (optional) */
      if (ext_data_len < 2)
        break;
      uint16_t cas_len = fio___tls13_read_u16(p);
      if (cas_len + 2 > ext_data_len)
        break;
      out->authorities.buf = (unsigned char *)(p + 2);
      out->authorities.len = cas_len;
      break;
    }

    default:
      /* Ignore unknown extensions */
      break;
    }

    p += ext_data_len;
  }

  /* algos extension is REQUIRED per RFC 8446 */
  if (!has_sig_algs) {
    FIO_LOG_DEBUG2("TLS 1.3: CertificateRequest missing algos");
    return -1;
  }

  return 0;
}

/* CertificateRequest building implementation */
SFUNC int fio_tls13_build_certificate_request(uint8_t *out,
                                              size_t out_capacity,
                                              fio_ubuf_info_s context,
                                              const uint16_t *signature_algos,
                                              size_t signature_algo_count) {
  if (!out || !signature_algos || signature_algo_count == 0)
    return -1;
  if (context.len > 255)
    return -1;

  /* Calculate size:
   * handshake_header(4) + ctx_len(1) + ctx + ext_len(2) +
   * sig_algs_ext: type(2) + len(2) + algos_len(2) +
   * algos(signature_algo_count*2) */
  size_t sig_algs_ext_len = 2 + 2 + 2 + signature_algo_count * 2;
  size_t body_len = 1 + context.len + 2 + sig_algs_ext_len;
  size_t total_len = 4 + body_len;

  if (out_capacity < total_len)
    return -1;

  uint8_t *p = out;

  /* Handshake header */
  fio_tls13_write_handshake_header(p,
                                   FIO_TLS13_HS_CERTIFICATE_REQUEST,
                                   body_len);
  p += 4;

  /* Certificate request context */
  *p++ = (uint8_t)context.len;
  if (context.len > 0 && context.buf) {
    FIO_MEMCPY(p, context.buf, context.len);
    p += context.len;
  }

  /* Extensions length */
  fio___tls13_write_u16(p, (uint16_t)sig_algs_ext_len);
  p += 2;

  /* algos extension */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SIGNATURE_ALGORITHMS);
  p += 2;
  fio___tls13_write_u16(p, (uint16_t)(2 + signature_algo_count * 2));
  p += 2;
  fio___tls13_write_u16(p, (uint16_t)(signature_algo_count * 2));
  p += 2;
  for (size_t i = 0; i < signature_algo_count; ++i) {
    fio___tls13_write_u16(p, signature_algos[i]);
    p += 2;
  }

  return (int)total_len;
}

/* *****************************************************************************
Finished Message Implementation
***************************************************************************** */

SFUNC int fio_tls13_build_finished(uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *verify_data,
                                   size_t verify_data_len) {
  if (!out || !verify_data)
    return -1;

  /* Finished message: handshake header (4) + verify_data */
  size_t total_len = 4 + verify_data_len;
  if (out_capacity < total_len)
    return -1;

  /* Write handshake header */
  fio_tls13_write_handshake_header(out, FIO_TLS13_HS_FINISHED, verify_data_len);

  /* Write verify_data */
  FIO_MEMCPY(out + 4, verify_data, verify_data_len);

  return (int)total_len;
}

SFUNC int fio_tls13_parse_finished(const uint8_t *data,
                                   size_t data_len,
                                   const uint8_t *expected_verify_data,
                                   size_t verify_data_len) {
  if (!data || !expected_verify_data)
    return -1;

  /* Data should be exactly verify_data_len bytes */
  if (data_len != verify_data_len)
    return -1;

  /* Constant-time comparison */
  uint8_t diff = 0;
  for (size_t i = 0; i < verify_data_len; ++i)
    diff |= data[i] ^ expected_verify_data[i];

  return (diff == 0) ? 0 : -1;
}

/* *****************************************************************************




                        TLS 1.3 Client Handshake State Machine
                              (RFC 8446 Section 4)




***************************************************************************** */

/* *****************************************************************************
TLS 1.3 Alert Codes (RFC 8446 Section 6)
***************************************************************************** */

/** TLS 1.3 Alert Levels */
typedef enum {
  FIO_TLS13_ALERT_LEVEL_WARNING = 1,
  FIO_TLS13_ALERT_LEVEL_FATAL = 2,
} fio_tls13_alert_level_e;

/** TLS 1.3 Alert Descriptions */
typedef enum {
  FIO_TLS13_ALERT_CLOSE_NOTIFY = 0,
  FIO_TLS13_ALERT_UNEXPECTED_MESSAGE = 10,
  FIO_TLS13_ALERT_BAD_RECORD_MAC = 20,
  FIO_TLS13_ALERT_RECORD_OVERFLOW = 22,
  FIO_TLS13_ALERT_HANDSHAKE_FAILURE = 40,
  FIO_TLS13_ALERT_BAD_CERTIFICATE = 42,
  FIO_TLS13_ALERT_CERTIFICATE_REVOKED = 44,
  FIO_TLS13_ALERT_CERTIFICATE_EXPIRED = 45,
  FIO_TLS13_ALERT_CERTIFICATE_UNKNOWN = 46,
  FIO_TLS13_ALERT_ILLEGAL_PARAMETER = 47,
  FIO_TLS13_ALERT_UNKNOWN_CA = 48,
  FIO_TLS13_ALERT_DECODE_ERROR = 50,
  FIO_TLS13_ALERT_DECRYPT_ERROR = 51,
  FIO_TLS13_ALERT_PROTOCOL_VERSION = 70,
  FIO_TLS13_ALERT_INTERNAL_ERROR = 80,
  FIO_TLS13_ALERT_MISSING_EXTENSION = 109,
  FIO_TLS13_ALERT_UNSUPPORTED_EXTENSION = 110,
  FIO_TLS13_ALERT_UNRECOGNIZED_NAME = 112,
  FIO_TLS13_ALERT_BAD_CERTIFICATE_STATUS_RESPONSE = 113,
  FIO_TLS13_ALERT_UNKNOWN_PSK_IDENTITY = 115,
  FIO_TLS13_ALERT_CERTIFICATE_REQUIRED = 116,
  FIO_TLS13_ALERT_NO_APPLICATION_PROTOCOL = 120,
} fio_tls13_alert_description_e;

/* *****************************************************************************
TLS 1.3 Client State Machine
***************************************************************************** */

/** TLS 1.3 Client Handshake States */
typedef enum {
  FIO_TLS13_STATE_START = 0, /* Initial state */
  FIO_TLS13_STATE_WAIT_SH,   /* Sent ClientHello, waiting for ServerHello */
  FIO_TLS13_STATE_WAIT_SH2,  /* Sent ClientHello2 after HRR, waiting for SH */
  FIO_TLS13_STATE_WAIT_EE,   /* Received ServerHello, waiting for EE */
  FIO_TLS13_STATE_WAIT_CERT_CR,  /* Waiting for Certificate or CertRequest */
  FIO_TLS13_STATE_WAIT_CERT,     /* Waiting for Certificate */
  FIO_TLS13_STATE_WAIT_CV,       /* Waiting for CertificateVerify */
  FIO_TLS13_STATE_WAIT_FINISHED, /* Waiting for server Finished */
  FIO_TLS13_STATE_CONNECTED,     /* Handshake complete */
  FIO_TLS13_STATE_ERROR,         /* Error state */
} fio_tls13_client_state_e;

#ifndef FIO_TLS13_MAX_HANDSHAKE_MSG
/** Largest accepted handshake message body (reassembled across records). */
#define FIO_TLS13_MAX_HANDSHAKE_MSG 65536
#endif

/** Handshake message reassembly buffer (private, owned by the endpoint). */
typedef struct {
  uint8_t *buf;
  size_t len;
  size_t cap;
} fio___tls13_hs_buf_s;

/** TLS 1.3 Client Context */
/** Certificate chain: DER views + optional owned storage (received chains).
 * Private type - used only as a member of the connection structs. */
typedef struct {
  uint8_t *buf; /* Owned storage, NULL when views are external */
  size_t buf_len;
  size_t buf_cap;
  size_t count;              /* Number of certificates */
  fio_ubuf_info_s certs[10]; /* DER views */
} fio___tls13_cert_chain_s;

typedef struct {
  /* State */
  fio_tls13_client_state_e state;

  /* Negotiated parameters */
  uint16_t cipher_suite; /* Selected cipher suite */
  int use_sha384;        /* 0 = SHA-256, 1 = SHA-384 */

  /* Key material */
  uint8_t client_random[32];
  uint8_t x25519_private_key[32];
  uint8_t x25519_public_key[32];
  uint8_t shared_secret[64]; /* ECDHE shared secret (32 for X25519, 64 for
                                hybrid) */
  size_t shared_secret_len;  /* 32 for X25519/P-256, 64 for X25519MLKEM768 */

  /* X25519MLKEM768 hybrid key material (post-quantum) */
  uint8_t hybrid_private_key[2432]; /* ML-KEM-768_dk[2400] || X25519_sk[32] */
  uint8_t hybrid_public_key[1216];  /* ML-KEM-768_ek[1184] || X25519_pk[32] */
  uint8_t use_hybrid;               /* 1 if X25519MLKEM768 is enabled */

  /* Secrets (derived during handshake) - up to SHA-384 size */
  uint8_t early_secret[48];
  uint8_t handshake_secret[48];
  uint8_t master_secret[48];
  uint8_t client_handshake_traffic_secret[48];
  uint8_t server_handshake_traffic_secret[48];
  uint8_t client_app_traffic_secret[48];
  uint8_t server_app_traffic_secret[48];

  /* Traffic keys */
  fio_tls13_record_keys_s client_handshake_keys;
  fio_tls13_record_keys_s server_handshake_keys;
  fio_tls13_record_keys_s client_app_keys;
  fio_tls13_record_keys_s server_app_keys;

  /* Transcript hash (running hash of all handshake messages) */
  fio_sha256_s transcript_sha256; /* For SHA-256 cipher suites */
  fio_sha512_s transcript_sha384; /* For SHA-384 cipher suites */

  /* Peer (server) certificate and proof of possession (views) */
  fio_ubuf_info_s peer_cert;      /* Leaf certificate */
  fio_ubuf_info_s peer_signature; /* CertificateVerify signature */
  uint16_t peer_signature_algo;   /* CertificateVerify algorithm */

  /* Error info */
  uint8_t alert_level;
  uint8_t alert_description;
  uint8_t peer_closed; /* authenticated close_notify received */

  /* Configuration */
  const char *server_name; /* SNI hostname */

  /* Certificate verification configuration */
  void *trust_store;        /* fio_x509_trust_store_s* - NULL to skip chain */
  uint8_t skip_cert_verify; /* 1 to skip all certificate verification */
  uint8_t cert_verified;    /* 1 if CertificateVerify was validated */
  uint8_t chain_verified;   /* 1 if certificate chain was validated */
  int16_t cert_error;       /* Certificate error code (fio_x509_error_e) */

  /* Peer certificate chain (views + owned storage) */
  fio___tls13_cert_chain_s peer_chain;

  /* HelloRetryRequest handling (RFC 8446 Section 4.1.4) */
  struct {
    fio_ubuf_info_s cookie;       /* Cookie from HRR (owned, if any) */
    uint16_t selected_group;      /* Group selected by server in HRR */
    uint16_t cipher_suite;        /* Cipher suite selected in HRR */
    uint8_t received;             /* 1 if HRR was received (detect second) */
    uint8_t p256_private_key[32]; /* P-256 private key (for HRR fallback) */
    uint8_t p256_public_key[65];  /* P-256 public key (uncompressed) */
  } hrr;

  /* ALPN (Application-Layer Protocol Negotiation - RFC 7301) */
  struct {
    size_t offered_len;  /* Length of offered protocols string */
    size_t selected_len; /* Length of selected protocol */
    char offered[256];   /* Client's offered protocols (comma-separated) */
    char selected[256];  /* Server's selected protocol (null-terminated) */
  } alpn;

  /* Client Certificate Authentication (RFC 8446 Section 4.4.2) */
  struct {
    fio_ubuf_info_s cert;         /* Client's end-entity certificate (DER) */
    fio_ubuf_info_s private_key;  /* Client's private key */
    const fio_ubuf_info_s *chain; /* Full chain (leaf first) or NULL */
    size_t chain_count;           /* Number of certificates in `chain` */
    size_t context_len;           /* CertificateRequest context length */
    size_t algo_count;            /* Number of accepted sig algos */
    uint16_t algos[16];           /* Server's schemes we support (first 16) */
    uint16_t signature_algo;      /* Signing algorithm (signature scheme) */
    uint8_t requested;            /* 1 if CertificateRequest received */
    uint8_t public_key[65];       /* Public key for P-256 (65 bytes) */
    uint8_t context[255];         /* Context from CertificateRequest */
  } auth;

  /* Partial handshake message spanning records (RFC 8446 Section 5.1) */
  fio___tls13_hs_buf_s hs_buf;

  /* Internal flags */
  uint8_t encrypted_read;     /* 1 if reading encrypted records */
  uint8_t encrypted_write;    /* 1 if writing encrypted records */
  uint8_t key_update_pending; /* 1 if KeyUpdate response needed (RFC 8446 4.6.3)
                               */
} fio_tls13_client_s;

/* *****************************************************************************
TLS 1.3 Client API
***************************************************************************** */

/**
 * Initialize client context.
 *
 * @param client      Client context to initialize
 * @param server_name SNI hostname (can be NULL)
 */
SFUNC void fio_tls13_client_init(fio_tls13_client_s *client,
                                 const char *server_name);

/**
 * Clean up client context (zeroes secrets).
 *
 * @param client Client context to destroy
 */
SFUNC void fio_tls13_client_destroy(fio_tls13_client_s *client);

/**
 * Set trust store for certificate chain verification.
 *
 * When set, the client will verify the server's certificate chain against
 * the provided trust store. If NULL (default), chain verification is skipped.
 *
 * Note: Requires FIO_X509 module. The trust_store pointer must point to a
 * valid fio_x509_trust_store_s structure.
 *
 * @param client      Client context
 * @param trust_store Trust store for root CAs (NULL to skip chain verification)
 */
FIO_IFUNC void fio_tls13_client_set_trust_store(fio_tls13_client_s *client,
                                                void *trust_store);

/**
 * Skip all certificate verification (insecure).
 *
 * When enabled, the client will NOT verify:
 * - CertificateVerify signature
 * - Certificate chain
 * - Hostname matching
 *
 * WARNING: This is insecure and should only be used for testing or when
 * certificate verification is handled externally.
 *
 * @param client Client context
 * @param skip   1 to skip verification, 0 to enable (default)
 */
FIO_IFUNC void fio_tls13_client_skip_verification(fio_tls13_client_s *client,
                                                  int skip);

/**
 * Get the last certificate verification error.
 *
 * @param client Client context
 * @return Error code (0 = OK, negative = error)
 */
FIO_IFUNC int fio_tls13_client_get_cert_error(fio_tls13_client_s *client);

/**
 * Check if certificate verification was successful.
 *
 * @param client Client context
 * @return 1 if verified, 0 if not verified or skipped
 */
FIO_IFUNC int fio_tls13_client_is_cert_verified(fio_tls13_client_s *client);

/**
 * Generate ClientHello message and start handshake.
 *
 * @param client       Client context
 * @param out          Output buffer for ClientHello record
 * @param out_capacity Capacity of output buffer
 * @return Message length on success, -1 on error
 */
SFUNC int fio_tls13_client_start(fio_tls13_client_s *client,
                                 uint8_t *out,
                                 size_t out_capacity);

/**
 * Process incoming TLS record(s).
 *
 * May generate response data in out buffer.
 *
 * @param client       Client context
 * @param in           Input buffer containing TLS record(s)
 * @param in_len       Length of input data
 * @param out          Output buffer for response
 * @param out_capacity Capacity of output buffer
 * @param out_len      Output: response length (0 if no response needed)
 * @return Number of bytes consumed, or -1 on error
 */
SFUNC int fio_tls13_client_process(fio_tls13_client_s *client,
                                   const uint8_t *in,
                                   size_t in_len,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   size_t *out_len);

/**
 * Encrypt application data for sending.
 *
 * If the peer requested a KeyUpdate, the KeyUpdate response record is written
 * first (RFC 8446 4.6.3) and the returned length covers both records.
 *
 * @param client       Client context
 * @param out          Output buffer for encrypted record
 * @param out_capacity Capacity of output buffer
 * @param plaintext    Plaintext data to encrypt
 * @param plaintext_len Length of plaintext
 * @return Encrypted record length, or -1 on error
 */
SFUNC int fio_tls13_client_encrypt(fio_tls13_client_s *client,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len);

/**
 * Decrypt received application data.
 *
 * @param client         Client context
 * @param out            Output buffer for decrypted data
 * @param out_capacity   Capacity of output buffer
 * @param ciphertext     Encrypted record (including header)
 * @param ciphertext_len Length of encrypted record
 * @return Plaintext length, or -1 on error
 */
SFUNC int fio_tls13_client_decrypt(fio_tls13_client_s *client,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len);

/**
 * Check if handshake is complete.
 */
FIO_IFUNC int fio_tls13_client_is_connected(fio_tls13_client_s *client) {
  return client && client->state == FIO_TLS13_STATE_CONNECTED;
}

/**
 * Check if in error state.
 */
FIO_IFUNC int fio_tls13_client_is_error(fio_tls13_client_s *client) {
  return client && client->state == FIO_TLS13_STATE_ERROR;
}

/**
 * Get current state name (for debugging).
 */
FIO_IFUNC const char *fio_tls13_client_state_name(fio_tls13_client_s *client) {
  if (!client)
    return "NULL";
  switch (client->state) {
  case FIO_TLS13_STATE_START: return "START";
  case FIO_TLS13_STATE_WAIT_SH: return "WAIT_SH";
  case FIO_TLS13_STATE_WAIT_SH2: return "WAIT_SH2";
  case FIO_TLS13_STATE_WAIT_EE: return "WAIT_EE";
  case FIO_TLS13_STATE_WAIT_CERT_CR: return "WAIT_CERT_CR";
  case FIO_TLS13_STATE_WAIT_CERT: return "WAIT_CERT";
  case FIO_TLS13_STATE_WAIT_CV: return "WAIT_CV";
  case FIO_TLS13_STATE_WAIT_FINISHED: return "WAIT_FINISHED";
  case FIO_TLS13_STATE_CONNECTED: return "CONNECTED";
  case FIO_TLS13_STATE_ERROR: return "ERROR";
  default: return "UNKNOWN";
  }
}

/**
 * Set trust store for certificate chain verification.
 */
FIO_IFUNC void fio_tls13_client_set_trust_store(fio_tls13_client_s *client,
                                                void *trust_store) {
  if (client)
    client->trust_store = trust_store;
}

/**
 * Skip all certificate verification (insecure).
 */
FIO_IFUNC void fio_tls13_client_skip_verification(fio_tls13_client_s *client,
                                                  int skip) {
  if (client)
    client->skip_cert_verify = (uint8_t)(skip != 0);
}

/**
 * Get the last certificate verification error.
 */
FIO_IFUNC int fio_tls13_client_get_cert_error(fio_tls13_client_s *client) {
  return client ? (int)client->cert_error : -1;
}

/**
 * Check if certificate verification was successful.
 */
FIO_IFUNC int fio_tls13_client_is_cert_verified(fio_tls13_client_s *client) {
  return client ? (!client->skip_cert_verify && client->cert_verified &&
                   client->chain_verified)
                : 0;
}

/**
 * Set ALPN protocols for client (comma-separated list).
 *
 * Example: "h2,http/1.1" offers HTTP/2 first, then HTTP/1.1
 *
 * @param client    Client context
 * @param protocols Comma-separated list of protocols (e.g., "h2,http/1.1")
 */
FIO_IFUNC void fio_tls13_client_alpn_set(fio_tls13_client_s *client,
                                         const char *protocols) {
  if (!client)
    return;
  if (!protocols || !protocols[0]) {
    client->alpn.offered[0] = '\0';
    client->alpn.offered_len = 0;
    return;
  }
  size_t len = 0;
  while (protocols[len] && len < sizeof(client->alpn.offered) - 1)
    ++len;
  FIO_MEMCPY(client->alpn.offered, protocols, len);
  client->alpn.offered[len] = '\0';
  client->alpn.offered_len = len;
}

/**
 * Get negotiated ALPN protocol after handshake.
 *
 * @param client Client context
 * @return Selected protocol string, or NULL if none negotiated
 */
FIO_IFUNC const char *fio_tls13_client_alpn_get(fio_tls13_client_s *client) {
  if (!client || client->alpn.selected_len == 0)
    return NULL;
  return client->alpn.selected;
}

/**
 * Set client certificate for mutual TLS (mTLS) authentication.
 *
 * When the server requests client authentication (CertificateRequest),
 * the client will send this certificate and sign with the private key. The
 * signature scheme is chosen from the server's `signature_algorithms` like
 * the server's own (EC, Ed25519 and ML-DSA-44 keys have one scheme each,
 * RSA keys sign RSA-PSS (rsae) with SHA-256 or SHA-384, `algo`'s hash
 * preferred). If the server accepts none, the client sends an empty
 * Certificate instead (RFC 8446 4.4.2.3).
 *
 * Sends only `cert`; use `fio_tls13_client_set_cert_chain` to also send
 * intermediate certificates. The data is referenced, not copied, and must
 * remain valid for the lifetime of the client context.
 *
 * @param client      Client context
 * @param cert        DER-encoded client certificate
 * @param private_key Private key in the `fio_tls13_server_set_private_key`
 *                    format (Ed25519: 32 byte seed, P-256: 32 byte scalar,
 *                    P-384: 48 byte scalar, RSA: length-prefixed
 *                    `[n_len:4][n][d_len:4][d]...`, ML-DSA-44: 2560 byte
 *                    expanded secret key)
 * @param algo        Signature scheme naming the key type
 *                    (FIO_TLS13_SIGNATURE_ED25519,
 *                    FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256,
 *                    FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384,
 *                    FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256 / _SHA384,
 *                    FIO_TLS13_SIGNATURE_MLDSA44 with FIO_MLDSA)
 */
FIO_IFUNC void fio_tls13_client_set_cert(fio_tls13_client_s *client,
                                         fio_ubuf_info_s cert,
                                         fio_ubuf_info_s private_key,
                                         fio_tls13_signature_algo_e algo) {
  if (!client)
    return;
  client->auth.cert = cert;
  client->auth.chain = NULL;
  client->auth.chain_count = 0;
  client->auth.private_key = private_key;
  client->auth.signature_algo = (uint16_t)algo;
}

/**
 * Set a client certificate chain for mutual TLS (mTLS) authentication.
 *
 * Like `fio_tls13_client_set_cert`, but sends the whole chain (end-entity
 * certificate first, then intermediates), so a server trusting only the root
 * can build the path. The array, the certificates and the key are referenced,
 * not copied, and must remain valid for the lifetime of the client context.
 *
 * @param client      Client context
 * @param chain       DER-encoded certificates, end-entity first
 * @param count       Number of certificates (0 clears the certificate)
 * @param private_key Private key of `chain[0]` (see
 *                    `fio_tls13_client_set_cert`)
 * @param algo        Signature scheme naming the key type
 */
FIO_IFUNC void fio_tls13_client_set_cert_chain(
    fio_tls13_client_s *client,
    const fio_ubuf_info_s *chain,
    size_t count,
    fio_ubuf_info_s private_key,
    fio_tls13_signature_algo_e algo) {
  if (!client)
    return;
  if (!chain)
    count = 0;
  fio_tls13_client_set_cert(client,
                            count ? chain[0] : (fio_ubuf_info_s){0},
                            private_key,
                            algo);
  client->auth.chain = count ? chain : NULL;
  client->auth.chain_count = count;
}

/**
 * Set client P-256 public key for ECDSA signing.
 *
 * Optional: the handshake signs with the private key alone and only stores
 * this value (P-384 and Ed25519 keys need no public key here).
 * The public key is the uncompressed point (65 bytes: 0x04 || x || y).
 *
 * @param client     Client context
 * @param public_key P-256 public key (65 bytes uncompressed)
 */
FIO_IFUNC void fio_tls13_client_set_public_key(fio_tls13_client_s *client,
                                               const uint8_t *public_key) {
  if (!client || !public_key)
    return;
  FIO_MEMCPY(client->auth.public_key, public_key, 65);
}

/**
 * Check if server requested client certificate.
 *
 * @param client Client context
 * @return 1 if CertificateRequest was received, 0 otherwise
 */
FIO_IFUNC int fio_tls13_client_cert_requested(fio_tls13_client_s *client) {
  return client ? client->auth.requested : 0;
}

/* *****************************************************************************
TLS 1.3 Certificate / CertificateVerify Building (client and server)

Both endpoints authenticate the same way (RFC 8446 Section 4.4.2, 4.4.3): a
Certificate message carrying the chain and a CertificateVerify signing the
transcript hash. Only the certificate_request_context and the CertificateVerify
context string differ.
***************************************************************************** */

/**
 * Internal: Parse the RSA private key format of
 * `fio_tls13_server_set_private_key` / `fio_tls13_client_set_cert`.
 *
 * The minimum format is:
 *   [n_len:4][n:n_len][d_len:4][d:d_len]
 *
 * An extended format may append, in order:
 *   [e_len:4][e:e_len][p_len:4][p:p_len][q_len:4][q:q_len]
 *   [dP_len:4][dP:dP_len][dQ_len:4][dQ:dQ_len][qInv_len:4][qInv:qInv_len]
 *
 * Missing optional fields are left as NULL / zero length.
 */
FIO_SFUNC int fio___tls13_parse_rsa_private_key(fio_rsa_privkey_s *key,
                                                const uint8_t *pk,
                                                size_t pk_len) {
  const uint8_t *start = pk;

  if (!key || !pk || pk_len < 8)
    return -1;

  FIO_MEMSET(key, 0, sizeof(*key));

  uint32_t n_len = ((uint32_t)pk[0] << 24) | ((uint32_t)pk[1] << 16) |
                   ((uint32_t)pk[2] << 8) | pk[3];
  pk += 4;
  if (n_len > FIO_RSA_MAX_BYTES || n_len < 256)
    return -1;
  if ((size_t)(pk - start) + n_len + 4 > pk_len)
    return -1;
  key->n = pk;
  key->n_len = n_len;
  pk += n_len;

  uint32_t d_len = ((uint32_t)pk[0] << 24) | ((uint32_t)pk[1] << 16) |
                   ((uint32_t)pk[2] << 8) | pk[3];
  pk += 4;
  if (d_len > FIO_RSA_MAX_BYTES)
    return -1;
  if ((size_t)(pk - start) + d_len > pk_len)
    return -1;
  key->d = pk;
  key->d_len = d_len;
  pk += d_len;

  /* Optional fields.  Each is [len:4][data:len]; if the buffer ends here the
   * field is absent and the remaining code leaves the pointer NULL. */
  const uint8_t **fields[] =
      {&key->e, &key->p, &key->q, &key->dP, &key->dQ, &key->qInv};
  size_t *lens[] = {&key->e_len,
                    &key->p_len,
                    &key->q_len,
                    &key->dP_len,
                    &key->dQ_len,
                    &key->qInv_len};
  for (size_t i = 0; i < 6; ++i) {
    if ((size_t)(pk - start) + 4 > pk_len)
      break;
    uint32_t len = ((uint32_t)pk[0] << 24) | ((uint32_t)pk[1] << 16) |
                   ((uint32_t)pk[2] << 8) | pk[3];
    pk += 4;
    if (len > FIO_RSA_MAX_BYTES)
      return -1;
    if ((size_t)(pk - start) + len > pk_len)
      return -1;
    *fields[i] = pk;
    *lens[i] = len;
    pk += len;
  }

  return 0;
}

/**
 * Internal: Write a Certificate message (RFC 8446 Section 4.4.2).
 *
 * `ctx` is the certificate_request_context (empty for the server). `count`
 * may be 0: an empty list (a client declining authentication).
 *
 * @return Message length on success, -1 on error
 */
FIO_SFUNC int fio___tls13_write_certificate(uint8_t *out,
                                            size_t out_capacity,
                                            const uint8_t *ctx,
                                            size_t ctx_len,
                                            const fio_ubuf_info_s *chain,
                                            size_t count) {
  if (!out || ctx_len > 255 || (ctx_len && !ctx) || (count && !chain))
    return -1;

  /* list entry: cert_len(3) + cert + extensions(2) */
  size_t list_len = 0;
  for (size_t i = 0; i < count; ++i) {
    if (!chain[i].buf || !chain[i].len || chain[i].len > out_capacity)
      return -1;
    list_len += 3 + chain[i].len + 2;
  }
  size_t body_len = 1 + ctx_len + 3 + list_len;
  if (out_capacity < 4 + body_len)
    return -1;

  uint8_t *p = out;
  fio_tls13_write_handshake_header(p, FIO_TLS13_HS_CERTIFICATE, body_len);
  p += 4;
  *p++ = (uint8_t)ctx_len;
  if (ctx_len) {
    FIO_MEMCPY(p, ctx, ctx_len);
    p += ctx_len;
  }
  fio___tls13_write_u24(p, (uint32_t)list_len);
  p += 3;
  for (size_t i = 0; i < count; ++i) {
    fio___tls13_write_u24(p, (uint32_t)chain[i].len);
    p += 3;
    FIO_MEMCPY(p, chain[i].buf, chain[i].len);
    p += chain[i].len;
    *p++ = 0; /* extensions (empty) */
    *p++ = 0;
  }
  return (int)(4 + body_len);
}

/* Largest ServerHello (X25519MLKEM768 key share) */
#define FIO___TLS13_SERVER_HELLO_MAX 1536
/* Largest CertificateVerify signature: RSA-4096 or ML-DSA-44 (2420 bytes). */
#if defined(H___FIO_MLDSA___H)
#define FIO___TLS13_SIG_MAX                                                    \
  (FIO_MLDSA44_SIGBYTES > FIO_RSA_MAX_BYTES ? FIO_MLDSA44_SIGBYTES             \
                                            : FIO_RSA_MAX_BYTES)
#else
#define FIO___TLS13_SIG_MAX FIO_RSA_MAX_BYTES
#endif
/* Handshake bytes of a flight besides the Certificate message: its
 * EncryptedExtensions (ALPN), CertificateRequest, CertificateVerify (largest
 * signature: FIO___TLS13_SIG_MAX) and Finished. */
#define FIO___TLS13_FLIGHT_EXTRA (1024 + FIO___TLS13_SIG_MAX)
/* EncryptedExtensions (<= 300 bytes: ALPN <= 262), CertificateRequest
 * (32 byte context, every scheme we accept), the CertificateVerify header
 * and Finished fit beside the largest signature. Additive (small constants):
 * a subtraction would wrap when FLIGHT_EXTRA < SIG_MAX. */
FIO_ASSERT_STATIC(300 + (4 + 1 + 32 + 2 + 6 + 2 * FIO___TLS13_SIG_ALGOS_COUNT) +
                          (4 + 2 + 2) + (4 + FIO_TLS13_MAX_HASH_LEN) +
                          FIO___TLS13_SIG_MAX <=
                      FIO___TLS13_FLIGHT_EXTRA,
                  "TLS 1.3 flight slack too small");
/* Flights up to this size are built on the stack (no allocation). */
#define FIO___TLS13_FLIGHT_STACK 8192

/* Internal: plaintext capacity for a flight carrying `chain` (a Certificate
 * message with a context of up to 255 bytes, plus FIO___TLS13_FLIGHT_EXTRA).
 */
FIO_SFUNC size_t fio___tls13_flight_plain_cap(const fio_ubuf_info_s *chain,
                                              size_t count) {
  size_t r = 4 + 1 + 255 + 3 + FIO___TLS13_FLIGHT_EXTRA;
  for (size_t i = 0; chain && i < count; ++i)
    r += 3 + chain[i].len + 2;
  return r;
}

SFUNC size_t fio_tls13_flight_size(const fio_ubuf_info_s *chain, size_t count) {
  size_t plain = fio___tls13_flight_plain_cap(chain, count);
  size_t records =
      (plain + FIO_TLS13_MAX_PLAINTEXT_LEN - 1) / FIO_TLS13_MAX_PLAINTEXT_LEN;
  /* ServerHello record + CCS record + encrypted records (header, content
   * type, tag) */
  return FIO_TLS13_RECORD_HEADER_LEN + FIO___TLS13_SERVER_HELLO_MAX + 6 +
         plain +
         records * (FIO_TLS13_RECORD_HEADER_LEN + 1 + FIO_TLS13_TAG_LEN);
}

/* Internal: a flight's plaintext buffer - `stack` when `cap` fits in it,
 * otherwise allocated (NULL on failure). */
FIO_SFUNC uint8_t *fio___tls13_flight_new(uint8_t *stack, size_t cap) {
  if (cap <= FIO___TLS13_FLIGHT_STACK)
    return stack;
  return (uint8_t *)FIO_MEM_REALLOC(NULL, 0, cap, 0);
}

/* Internal: wipes a flight's plaintext buffer (`used` bytes), freeing it if
 * it was allocated. */
FIO_SFUNC void fio___tls13_flight_free(uint8_t *buf,
                                       uint8_t *stack,
                                       size_t cap,
                                       size_t used) {
  if (!buf)
    return;
  fio_secure_zero(buf, used);
  if (buf != stack)
    FIO_MEM_FREE(buf, cap);
  (void)cap; /* unused by some allocators */
}

/**
 * Internal: Encrypt a flight of handshake messages, splitting it into records
 * of at most FIO_TLS13_MAX_PLAINTEXT_LEN bytes (RFC 8446 Section 5.1:
 * handshake messages may span records).
 *
 * @return Bytes written on success, -1 on error
 */
FIO_SFUNC int fio___tls13_encrypt_flight(uint8_t *out,
                                         size_t out_capacity,
                                         const uint8_t *msgs,
                                         size_t len,
                                         fio_tls13_record_keys_s *keys) {
  size_t offset = 0;
  if (!len)
    return -1;
  while (len) {
    size_t n = len;
    if (n > FIO_TLS13_MAX_PLAINTEXT_LEN)
      n = FIO_TLS13_MAX_PLAINTEXT_LEN;
    int enc = fio_tls13_record_encrypt(out + offset,
                                       out_capacity - offset,
                                       msgs,
                                       n,
                                       FIO_TLS13_CONTENT_HANDSHAKE,
                                       keys);
    if (enc < 0)
      return -1;
    offset += (size_t)enc;
    msgs += n;
    len -= n;
  }
  if (offset > (size_t)0x7FFFFFFF)
    return -1;
  return (int)offset;
}

/**
 * Internal: Write a CertificateVerify message (RFC 8446 Section 4.4.3).
 *
 * Signs `0x20 * 64 || context string || 0x00 || transcript_hash` with `key`
 * (in the `fio_tls13_server_set_private_key` format) using `scheme`, which
 * the caller selected (`fio___tls13_sig_select`).
 *
 * @param is_server 1 for the server's context string, 0 for the client's
 * @return Message length on success, -1 on error
 */
FIO_SFUNC int fio___tls13_write_certificate_verify(
    uint8_t *out,
    size_t out_capacity,
    uint16_t scheme,
    fio_ubuf_info_s key,
    int is_server,
    const uint8_t *transcript_hash,
    size_t hash_len) {
  static const char context_str[2][34] = {"TLS 1.3, client CertificateVerify",
                                          "TLS 1.3, server CertificateVerify"};
  const char *role = is_server ? "Server" : "Client";
  if (!out || !key.buf || !key.len || !transcript_hash ||
      hash_len > FIO_TLS13_MAX_HASH_LEN)
    return -1;

  uint8_t content[64 + 33 + 1 + FIO_TLS13_MAX_HASH_LEN];
  size_t content_len = 64 + 33 + 1 + hash_len;
  FIO_MEMSET(content, 0x20, 64);
  FIO_MEMCPY(content + 64, context_str[!!is_server], 33);
  content[64 + 33] = 0x00;
  FIO_MEMCPY(content + 64 + 33 + 1, transcript_hash, hash_len);

  uint8_t signature[FIO_RSA_MAX_BYTES]; /* largest on the stack: RSA-4096 */
  uint8_t *sig = signature;
  size_t sig_cap = sizeof(signature);
  size_t sig_len = 0;
  int r = -1;

  switch (scheme) {
  case FIO_TLS13_SIGNATURE_ED25519: {
    if (key.len != 32)
      break;
    /* Ed25519 signs directly over the content */
    uint8_t ed_public_key[32];
    fio_ed25519_public_key(ed_public_key, key.buf);
    fio_ed25519_sign(signature, content, content_len, key.buf, ed_public_key);
    sig_len = 64;
    r = 0;
    break;
  }
  case FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256: {
    if (key.len != 32)
      break;
    fio_u256 msg_hash = fio_sha256(content, content_len);
    r = fio_ecdsa_p256_sign(signature,
                            &sig_len,
                            sizeof(signature),
                            msg_hash.u8,
                            key.buf);
    break;
  }
  case FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384: {
    if (key.len != 48)
      break;
    fio_u512 msg_hash = fio_sha384(content, content_len);
    r = fio_ecdsa_p384_sign(signature,
                            &sig_len,
                            sizeof(signature),
                            msg_hash.u8,
                            key.buf);
    break;
  }
#if defined(H___FIO_RSA___H)
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256: /* fall through */
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384: {
    fio_rsa_privkey_s rsa_key;
    if (fio___tls13_parse_rsa_private_key(&rsa_key, key.buf, key.len)) {
      FIO_LOG_DEBUG2("TLS 1.3 %s: RSA private key parsing failed", role);
      break;
    }
    uint8_t msg_hash[48];
    size_t msg_hash_len = 32;
    fio_rsa_hash_e hash_alg = FIO_RSA_HASH_SHA256;
    if (scheme == FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384) {
      fio_u512 h = fio_sha384(content, content_len);
      FIO_MEMCPY(msg_hash, h.u8, 48);
      msg_hash_len = 48;
      hash_alg = FIO_RSA_HASH_SHA384;
    } else {
      fio_u256 h = fio_sha256(content, content_len);
      FIO_MEMCPY(msg_hash, h.u8, 32);
    }
    r = fio_rsa_sign_pss(signature,
                         &sig_len,
                         msg_hash,
                         msg_hash_len,
                         hash_alg,
                         &rsa_key);
    break;
  }
#endif /* H___FIO_RSA___H */
#if defined(H___FIO_MLDSA___H)
  case FIO_TLS13_SIGNATURE_MLDSA44: {
    /* Pure ML-DSA-44 (FIPS 204 Algorithm 2) over the content with an empty
     * context (draft-ietf-tls-mldsa-06 Section 3). The 2420 byte signature
     * is written in place, after the header, rather than on the stack. */
    if (key.len != FIO_MLDSA44_SECRETKEYBYTES ||
        out_capacity < 8 + FIO_MLDSA44_SIGBYTES)
      break;
    sig = out + 8;
    sig_cap = FIO_MLDSA44_SIGBYTES;
    r = fio_mldsa44_sign(
        sig,
        key.buf,
        (fio_mldsa_msg_s){.msg = FIO_UBUF_INFO2(content, content_len)});
    sig_len = FIO_MLDSA44_SIGBYTES;
    break;
  }
#endif /* H___FIO_MLDSA___H */
  default: break;
  }
  /* scheme(2) + sig_len(2) + sig */
  size_t body_len = 2 + 2 + sig_len;
  if (r || !sig_len || sig_len > sig_cap || out_capacity < 4 + body_len) {
    FIO_LOG_DEBUG2("TLS 1.3 %s: CertificateVerify signing failed "
                   "(scheme 0x%04x, key length %zu)",
                   role,
                   scheme,
                   key.len);
    fio_secure_zero(signature, sizeof(signature));
    return -1;
  }
  uint8_t *p = out;
  fio_tls13_write_handshake_header(p,
                                   FIO_TLS13_HS_CERTIFICATE_VERIFY,
                                   body_len);
  p += 4;
  fio___tls13_write_u16(p, scheme);
  p += 2;
  fio___tls13_write_u16(p, (uint16_t)sig_len);
  p += 2;
  if (sig != p)
    FIO_MEMCPY(p, sig, sig_len);
  fio_secure_zero(signature, sizeof(signature));

  FIO_LOG_DEBUG2("TLS 1.3 %s: CertificateVerify scheme=0x%04x sig_len=%zu",
                 role,
                 scheme,
                 sig_len);
  return (int)(4 + body_len);
}

/* *****************************************************************************
TLS 1.3 Client Implementation
***************************************************************************** */

/* Internal: Update transcript hash with handshake message */
FIO_SFUNC void fio___tls13_transcript_update(fio_tls13_client_s *client,
                                             const uint8_t *data,
                                             size_t len) {
  /* The hash function is only known once the ServerHello cipher selection
   * has been processed - feed BOTH transcripts until then (the ClientHello
   * and the ServerHello itself precede the selection). */
  if (!client->cipher_suite) {
    fio_sha256_consume(&client->transcript_sha256, data, len);
    fio_sha384_consume(&client->transcript_sha384, data, len);
    return;
  }
  if (client->use_sha384)
    fio_sha384_consume(&client->transcript_sha384, data, len);
  else
    fio_sha256_consume(&client->transcript_sha256, data, len);
}

/* Internal: Get current transcript hash (non-destructive copy) */
FIO_SFUNC void fio___tls13_transcript_hash(fio_tls13_client_s *client,
                                           uint8_t *out) {
  if (client->use_sha384) {
    fio_sha512_s copy = client->transcript_sha384;
    fio_u512 h = fio_sha384_finalize(&copy);
    FIO_MEMCPY(out, h.u8, 48);
  } else {
    fio_sha256_s copy = client->transcript_sha256;
    fio_u256 h = fio_sha256_finalize(&copy);
    fio_memcpy32(out, h.u8);
  }
}

/**
 * Internal: Replace transcript with message_hash for HelloRetryRequest.
 *
 * Per RFC 8446 Section 4.4.1:
 * When the server responds with HelloRetryRequest, the transcript hash
 * is replaced with a special construct:
 *
 *   Transcript-Hash(ClientHello1, HelloRetryRequest, ... Mn) =
 *     Hash(message_hash ||        // special message
 *          HelloRetryRequest ||   // the HRR message
 *          ... Mn)
 *
 * Where message_hash is:
 *   struct {
 *     HandshakeType msg_type = message_hash (254);
 *     uint24 length = Hash.length;
 *     opaque hash[Hash.length];  // Hash(ClientHello1)
 *   }
 *
 * This function:
 * 1. Gets the current transcript hash (Hash(ClientHello1))
 * 2. Reinitializes the transcript hash
 * 3. Updates it with the message_hash construct
 */
FIO_SFUNC void fio___tls13_transcript_replace_with_message_hash(
    fio_tls13_client_s *client) {
  size_t hash_len = client->use_sha384 ? 48 : 32;

  /* Get Hash(ClientHello1) */
  uint8_t ch1_hash[48];
  fio___tls13_transcript_hash(client, ch1_hash);

  /* Build message_hash construct:
   * msg_type (1 byte) = 254 (message_hash)
   * length (3 bytes) = hash_len
   * hash (hash_len bytes) */
  uint8_t message_hash[4 + 48];
  message_hash[0] = FIO_TLS13_HS_MESSAGE_HASH; /* 254 */
  message_hash[1] = 0;
  message_hash[2] = 0;
  message_hash[3] = (uint8_t)hash_len;
  FIO_MEMCPY(message_hash + 4, ch1_hash, hash_len);

  /* Reinitialize transcript hash and update with message_hash */
  if (client->use_sha384) {
    client->transcript_sha384 = fio_sha384_init();
    fio_sha384_consume(&client->transcript_sha384, message_hash, 4 + hash_len);
  } else {
    client->transcript_sha256 = fio_sha256_init();
    fio_sha256_consume(&client->transcript_sha256, message_hash, 4 + hash_len);
  }

  FIO_LOG_DEBUG2("TLS 1.3: Replaced transcript with message_hash for HRR");
}

/* Internal: Get hash length for current cipher suite */
FIO_SFUNC size_t fio___tls13_hash_len(fio_tls13_client_s *client) {
  return client->use_sha384 ? 48 : 32;
}

/* Internal: Get key length for current cipher suite */
FIO_SFUNC size_t fio___tls13_key_len(fio_tls13_client_s *client) {
  switch (client->cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256: return 16;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384: return 32;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256: return 32;
  default: return 16;
  }
}

/* Internal: Get cipher type for current cipher suite */
FIO_SFUNC fio_tls13_cipher_type_e
fio___tls13_cipher_type(fio_tls13_client_s *client) {
  switch (client->cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256:
    return FIO_TLS13_CIPHER_AES_128_GCM;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384:
    return FIO_TLS13_CIPHER_AES_256_GCM;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256:
    return FIO_TLS13_CIPHER_CHACHA20_POLY1305;
  default: return FIO_TLS13_CIPHER_AES_128_GCM;
  }
}

/* Internal: Set error state with alert */
FIO_SFUNC void fio___tls13_set_error(fio_tls13_client_s *client,
                                     uint8_t alert_level,
                                     uint8_t alert_description) {
  client->state = FIO_TLS13_STATE_ERROR;
  client->alert_level = alert_level;
  client->alert_description = alert_description;
}

/* Internal: Build TLSPlaintext record header */
FIO_SFUNC void fio___tls13_write_record_header(uint8_t *out,
                                               fio_tls13_content_type_e type,
                                               uint16_t length) {
  out[0] = (uint8_t)type;
  out[1] = FIO_TLS13_LEGACY_VERSION_MAJOR;
  out[2] = FIO_TLS13_LEGACY_VERSION_MINOR;
  out[3] = (uint8_t)(length >> 8);
  out[4] = (uint8_t)(length & 0xFF);
}

/* Internal: Derive handshake keys after ServerHello */
FIO_SFUNC int fio___tls13_derive_handshake_keys(fio_tls13_client_s *client) {
  int use_sha384 = client->use_sha384;
  size_t hash_len = fio___tls13_hash_len(client);
  size_t key_len = fio___tls13_key_len(client);
  fio_tls13_cipher_type_e cipher_type = fio___tls13_cipher_type(client);

  /* Get transcript hash at ServerHello */
  uint8_t transcript_hash[48];
  fio___tls13_transcript_hash(client, transcript_hash);

  /* Derive early secret (no PSK) */
  int r =
      fio_tls13_derive_early_secret(client->early_secret, NULL, 0, use_sha384);

  /* Derive handshake secret
   * Note: shared_secret_len is 32 for X25519/P-256, 64 for X25519MLKEM768 */
  r |= fio_tls13_derive_handshake_secret(client->handshake_secret,
                                         client->early_secret,
                                         client->shared_secret,
                                         client->shared_secret_len,
                                         use_sha384);

  /* Derive client handshake traffic secret */
  r |= fio_tls13_derive_secret(client->client_handshake_traffic_secret,
                               client->handshake_secret,
                               hash_len,
                               "c hs traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive server handshake traffic secret */
  r |= fio_tls13_derive_secret(client->server_handshake_traffic_secret,
                               client->handshake_secret,
                               hash_len,
                               "s hs traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive client handshake keys */
  uint8_t key[32], iv[12];
  if (r ||
      fio_tls13_derive_traffic_keys(key,
                                    key_len,
                                    iv,
                                    client->client_handshake_traffic_secret,
                                    use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&client->client_handshake_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Derive server handshake keys */
  if (r ||
      fio_tls13_derive_traffic_keys(key,
                                    key_len,
                                    iv,
                                    client->server_handshake_traffic_secret,
                                    use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&client->server_handshake_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  return 0;

fail:
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  FIO_LOG_DEBUG2("TLS 1.3: key schedule derivation failed");
  return -1;
}

/* Internal: Derive application keys after server Finished */
FIO_SFUNC int fio___tls13_derive_app_keys(fio_tls13_client_s *client) {
  int use_sha384 = client->use_sha384;
  size_t hash_len = fio___tls13_hash_len(client);
  size_t key_len = fio___tls13_key_len(client);
  fio_tls13_cipher_type_e cipher_type = fio___tls13_cipher_type(client);

  /* Get transcript hash at server Finished */
  uint8_t transcript_hash[48];
  fio___tls13_transcript_hash(client, transcript_hash);

  /* Derive master secret */
  int r = fio_tls13_derive_master_secret(client->master_secret,
                                         client->handshake_secret,
                                         use_sha384);

  /* Derive client application traffic secret */
  r |= fio_tls13_derive_secret(client->client_app_traffic_secret,
                               client->master_secret,
                               hash_len,
                               "c ap traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive server application traffic secret */
  r |= fio_tls13_derive_secret(client->server_app_traffic_secret,
                               client->master_secret,
                               hash_len,
                               "s ap traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive client application keys */
  uint8_t key[32], iv[12];
  if (r || fio_tls13_derive_traffic_keys(key,
                                         key_len,
                                         iv,
                                         client->client_app_traffic_secret,
                                         use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&client->client_app_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Derive server application keys */
  if (r || fio_tls13_derive_traffic_keys(key,
                                         key_len,
                                         iv,
                                         client->server_app_traffic_secret,
                                         use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&client->server_app_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  return 0;

fail:
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  FIO_LOG_DEBUG2("TLS 1.3: key schedule derivation failed");
  return -1;
}

/* Internal: Build client Finished message */
FIO_SFUNC int fio___tls13_build_client_finished(fio_tls13_client_s *client,
                                                uint8_t *out,
                                                size_t out_capacity) {
  int use_sha384 = client->use_sha384;
  size_t hash_len = fio___tls13_hash_len(client);

  /* Need space for handshake header (4) + verify_data */
  if (out_capacity < 4 + hash_len)
    return -1;

  /* Get transcript hash */
  uint8_t transcript_hash[48];
  fio___tls13_transcript_hash(client, transcript_hash);

  /* Derive finished key from client handshake traffic secret */
  uint8_t finished_key[48];
  if (fio_tls13_derive_finished_key(finished_key,
                                    client->client_handshake_traffic_secret,
                                    use_sha384))
    return -1;

  /* Compute verify_data */
  uint8_t verify_data[48];
  fio_tls13_compute_finished(verify_data,
                             finished_key,
                             transcript_hash,
                             use_sha384);

  /* Build Finished message */
  int len = fio_tls13_build_finished(out, out_capacity, verify_data, hash_len);

  /* Clear sensitive data */
  fio_secure_zero(finished_key, sizeof(finished_key));

  return len;
}

/* *****************************************************************************
Client Certificate Authentication - Certificate and CertificateVerify Building
(RFC 8446 Section 4.4.2, 4.4.3)

When the server sends CertificateRequest, the client responds with:
1. Certificate message (may be empty if no cert available)
2. CertificateVerify message (only if Certificate is not empty)
3. Finished message

The signature context for client CertificateVerify is:
  0x20 * 64 || "TLS 1.3, client CertificateVerify" || 0x00 || Hash(transcript)
***************************************************************************** */

/**
 * Internal: the client's certificate chain (end-entity first), or NULL with
 * `*count == 0` when none is configured.
 */
FIO_IFUNC const fio_ubuf_info_s *fio___tls13_client_chain(
    fio_tls13_client_s *client,
    size_t *count) {
  *count = 0;
  if (client->auth.chain && client->auth.chain_count &&
      client->auth.chain[0].buf && client->auth.chain[0].len) {
    *count = client->auth.chain_count;
    return client->auth.chain;
  }
  if (client->auth.cert.buf && client->auth.cert.len) {
    *count = 1;
    return &client->auth.cert;
  }
  return NULL;
}

/**
 * Internal: Build client Certificate message.
 *
 * Sends the configured chain, or an empty certificate list if the client has
 * no certificate configured or `with_cert` is 0 (the server accepts none of
 * the key's signature schemes, RFC 8446 4.4.2.3). The context echoes the
 * server's CertificateRequest.
 *
 * @param client       Client context
 * @param out          Output buffer
 * @param out_capacity Capacity of output buffer
 * @param with_cert    0 to send an empty certificate list
 * @return Message length on success, -1 on error
 */
FIO_SFUNC int fio___tls13_build_client_certificate(fio_tls13_client_s *client,
                                                   uint8_t *out,
                                                   size_t out_capacity,
                                                   int with_cert) {
  if (!client || !out)
    return -1;
  size_t count = 0;
  const fio_ubuf_info_s *chain = fio___tls13_client_chain(client, &count);
  if (!with_cert)
    count = 0;
  FIO_LOG_DEBUG2("TLS 1.3 Client: Building Certificate message (%zu certs)",
                 count);
  return fio___tls13_write_certificate(out,
                                       out_capacity,
                                       client->auth.context,
                                       client->auth.context_len,
                                       chain,
                                       count);
}

/**
 * Internal: Build client CertificateVerify message.
 *
 * Signs the transcript hash with the client's private key.
 * Only called if client sent a non-empty Certificate.
 *
 * @param client       Client context
 * @param out          Output buffer
 * @param out_capacity Capacity of output buffer
 * @param scheme       Signature scheme (selected by `fio___tls13_sig_select`)
 * @return Message length on success, -1 on error
 */
FIO_SFUNC int fio___tls13_build_client_certificate_verify(
    fio_tls13_client_s *client,
    uint8_t *out,
    size_t out_capacity,
    uint16_t scheme) {
  if (!client || !out)
    return -1;
  uint8_t transcript_hash[FIO_TLS13_MAX_HASH_LEN];
  fio___tls13_transcript_hash(client, transcript_hash);
  return fio___tls13_write_certificate_verify(out,
                                              out_capacity,
                                              scheme,
                                              client->auth.private_key,
                                              0,
                                              transcript_hash,
                                              fio___tls13_hash_len(client));
}

/**
 * Internal: Process CertificateRequest message from server.
 *
 * Stores the context and accepted signature algorithms for later use
 * when building client Certificate and CertificateVerify.
 *
 * @param client   Client context
 * @param data     Message body (after handshake header)
 * @param data_len Length of message body
 * @return 0 on success, -1 on error
 */
FIO_SFUNC int fio___tls13_process_certificate_request(
    fio_tls13_client_s *client,
    const uint8_t *data,
    size_t data_len) {
  fio_tls13_certificate_request_s cr;
  if (fio_tls13_parse_certificate_request(&cr, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Store context (must be echoed in client Certificate) */
  client->auth.context_len = cr.context_len;
  if (cr.context_len > 0) {
    FIO_MEMCPY(client->auth.context, cr.context, cr.context_len);
  }

  /* Store accepted signature algorithms */
  client->auth.algo_count = cr.algo_count;
  for (size_t i = 0; i < cr.algo_count && i < 16; ++i)
    client->auth.algos[i] = cr.algos[i];

  client->auth.requested = 1;

  FIO_LOG_DEBUG2("TLS 1.3 Client: CertificateRequest received (ctx_len=%zu, "
                 "signature_algos=%zu)",
                 cr.context_len,
                 cr.algo_count);

  return 0;
}

/* Internal: Verify server Finished message */
FIO_SFUNC int fio___tls13_verify_server_finished(fio_tls13_client_s *client,
                                                 const uint8_t *verify_data,
                                                 size_t verify_data_len) {
  int use_sha384 = client->use_sha384;
  size_t hash_len = fio___tls13_hash_len(client);

  if (verify_data_len != hash_len)
    return -1;

  /* Get transcript hash (before Finished message) */
  uint8_t transcript_hash[48];
  fio___tls13_transcript_hash(client, transcript_hash);

  /* Derive finished key from server handshake traffic secret */
  uint8_t finished_key[48];
  if (fio_tls13_derive_finished_key(finished_key,
                                    client->server_handshake_traffic_secret,
                                    use_sha384))
    return -1;

  /* Compute expected verify_data */
  uint8_t expected[48];
  fio_tls13_compute_finished(expected,
                             finished_key,
                             transcript_hash,
                             use_sha384);

  /* Constant-time comparison */
  uint8_t diff = 0;
  for (size_t i = 0; i < hash_len; ++i)
    diff |= verify_data[i] ^ expected[i];

  /* Clear sensitive data */
  fio_secure_zero(finished_key, sizeof(finished_key));
  fio_secure_zero(expected, sizeof(expected));

  return diff ? -1 : 0;
}

/**
 * Internal: Handle HelloRetryRequest (RFC 8446 Section 4.1.4)
 *
 * Returns: 1 if HRR was handled and ClientHello2 should be sent,
 *          0 if not HRR (normal ServerHello),
 *         -1 on error
 *
 * When HRR is received:
 * 1. Verify this is the first HRR (second HRR is an error)
 * 2. Verify the selected group is one we offered but sent no share for
 * 3. Verify this would change our ClientHello (else illegal_parameter);
 *    a cookie-only HRR (no key_share) is a legal change
 * 4. Store cookie if present
 * 5. Update transcript hash with special message_hash format
 * 6. Generate new key share for selected group
 * 7. Set state to indicate retry needed
 */
FIO_SFUNC int fio___tls13_handle_hello_retry_request(
    fio_tls13_client_s *client,
    const fio_tls13_server_hello_s *sh,
    const uint8_t *hrr_msg,
    size_t hrr_msg_len) {
  const uint8_t *cookie = NULL;
  size_t cookie_len = 0;
  /* RFC 8446 Section 4.1.4: Client MUST abort with unexpected_message
   * if it receives a second HelloRetryRequest */
  if (client->hrr.received) {
    FIO_LOG_DEBUG2("TLS 1.3: Received second HelloRetryRequest - aborting");
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  /* Validate cipher suite (same logic as normal ServerHello) */
  client->cipher_suite = sh->cipher_suite;
  switch (sh->cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256: client->use_sha384 = 0; break;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256:
    client->use_sha384 = 0;
    break;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384: client->use_sha384 = 1; break;
  default:
    FIO_LOG_DEBUG2("TLS 1.3 HRR: Unsupported cipher suite 0x%04x",
                   sh->cipher_suite);
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* Locate the cookie extension. Extension framing was already validated by
   * fio_tls13_parse_server_hello, so only the cookie body is checked here. */
  {
    const uint8_t *p = hrr_msg + 4; /* Skip handshake header */
    const uint8_t *end = hrr_msg + hrr_msg_len;
    const uint8_t *ext_end;
    if (p + 35 > end)
      goto decode_error;
    p += 2 + 32;         /* version + random */
    p += 1 + (size_t)*p; /* legacy_session_id */
    if (p + 5 > end)
      goto decode_error;
    p += 2 + 1; /* cipher_suite + compression */
    ext_end = p + 2 + fio___tls13_read_u16(p);
    p += 2;
    if (ext_end > end)
      goto decode_error;
    while (p + 4 <= ext_end) {
      uint16_t ext_type = fio___tls13_read_u16(p);
      size_t ext_data_len = fio___tls13_read_u16(p + 2);
      p += 4;
      if (p + ext_data_len > ext_end)
        goto decode_error;
      if (ext_type == FIO_TLS13_EXT_COOKIE) {
        /* opaque cookie<1..2^16-1> filling the extension exactly */
        if (cookie)
          goto illegal_parameter; /* duplicate extension */
        if (ext_data_len < 3 ||
            (size_t)fio___tls13_read_u16(p) != ext_data_len - 2)
          goto decode_error;
        cookie = p + 2;
        cookie_len = ext_data_len - 2;
      }
      p += ext_data_len;
    }
  }

  /* RFC 8446 Section 4.1.4: the selected group MUST be one we offered in
   * supported_groups and MUST NOT be one we already sent a share for; an HRR
   * that would not change the ClientHello is an illegal_parameter. */
  switch (sh->key_share_group) {
  case 0: /* cookie-only HRR: the ClientHello changes by adding the cookie */
    if (!cookie)
      goto illegal_parameter;
    break;
  case FIO_TLS13_GROUP_SECP256R1: break; /* offered, no share sent in CH1 */
  default:
    /* X25519 (always sent), X25519MLKEM768 (sent if offered, else not
     * offered) or a group we never offered. */
    FIO_LOG_DEBUG2("TLS 1.3 HRR: Server selected illegal group 0x%04x",
                   sh->key_share_group);
    goto illegal_parameter;
  }

  if (cookie) {
    uint8_t *buf = (uint8_t *)FIO_MEM_REALLOC(NULL, 0, cookie_len, 0);
    if (!buf) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    FIO_MEMCPY(buf, cookie, cookie_len);
    client->hrr.cookie.buf = buf;
    client->hrr.cookie.len = cookie_len;
    FIO_LOG_DEBUG2("TLS 1.3 HRR: Stored cookie (%zu bytes)", cookie_len);
  }

  /* Store selection; ServerHello2 MUST match it (RFC 8446 Section 4.1.4) */
  client->hrr.selected_group = sh->key_share_group;
  client->hrr.cipher_suite = sh->cipher_suite;
  client->hrr.received = 1;

  /* Update transcript hash with special message_hash format
   * Per RFC 8446 Section 4.4.1 */
  fio___tls13_transcript_replace_with_message_hash(client);

  /* Now update transcript with the HRR message */
  fio___tls13_transcript_update(client, hrr_msg, hrr_msg_len);

  /* Generate new key share for selected group */
  if (sh->key_share_group == FIO_TLS13_GROUP_SECP256R1) {
#if defined(H___FIO_P256___H)
    /* Generate P-256 keypair */
    if (fio_p256_keypair(client->hrr.p256_private_key,
                         client->hrr.p256_public_key)) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    FIO_LOG_DEBUG2("TLS 1.3 HRR: Generated P-256 key share");
#else
    FIO_LOG_DEBUG2("TLS 1.3 HRR: P-256 not available");
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
#endif
  }

  FIO_LOG_DEBUG2("TLS 1.3: HelloRetryRequest handled, will send ClientHello2");
  return 1; /* Indicate HRR was handled, need to send ClientHello2 */

decode_error:
  fio___tls13_set_error(client,
                        FIO_TLS13_ALERT_LEVEL_FATAL,
                        FIO_TLS13_ALERT_DECODE_ERROR);
  return -1;
illegal_parameter:
  fio___tls13_set_error(client,
                        FIO_TLS13_ALERT_LEVEL_FATAL,
                        FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
  return -1;
}

/* Internal: Process ServerHello */
FIO_SFUNC int fio___tls13_process_server_hello(fio_tls13_client_s *client,
                                               const uint8_t *data,
                                               size_t data_len) {
  fio_tls13_server_hello_s sh;
  if (fio_tls13_parse_server_hello(&sh, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Check for HelloRetryRequest */
  if (sh.is_hello_retry_request) {
    /* Return special value to indicate HRR handling needed */
    return 2; /* Will be handled by caller with full message */
  }

  /* Validate cipher suite */
  client->cipher_suite = sh.cipher_suite;
  switch (sh.cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256: client->use_sha384 = 0; break;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256:
    client->use_sha384 = 0;
    break;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384: client->use_sha384 = 1; break;
  default:
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* RFC 8446 Section 4.1.4: after an HRR, ServerHello2 MUST use the HRR's
   * cipher suite and (if the HRR selected one) key share group. A group is
   * only acceptable if we sent a share for it. */
  if (client->hrr.received &&
      (sh.cipher_suite != client->hrr.cipher_suite ||
       (client->hrr.selected_group &&
        sh.key_share_group != client->hrr.selected_group))) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
  }
  if (sh.key_share_group == FIO_TLS13_GROUP_SECP256R1
          ? client->hrr.selected_group != FIO_TLS13_GROUP_SECP256R1
          : (sh.key_share_group == FIO_TLS13_GROUP_X25519MLKEM768 &&
             !client->use_hybrid)) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
  }

  /* Validate key share - support X25519MLKEM768, X25519, and P-256 */
  if (sh.key_share_group == FIO_TLS13_GROUP_X25519MLKEM768 &&
      sh.key_share_len == 1120) {
#if defined(H___FIO_MLKEM___H)
    /* X25519MLKEM768 hybrid - server's key share is (IETF, ML-KEM first):
     * ML-KEM-768_ciphertext (1088) || X25519_ephemeral_pk (32) = 1120 bytes
     * Decapsulate to get 64-byte shared secret */
    if (fio_x25519mlkem768_decaps(client->shared_secret,
                                  sh.key_share,
                                  client->hybrid_private_key) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    client->shared_secret_len = 64;
    FIO_LOG_DEBUG2("TLS 1.3: X25519MLKEM768 hybrid key exchange completed");
#else
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
#endif
  } else if (sh.key_share_group == FIO_TLS13_GROUP_X25519 &&
             sh.key_share_len == 32) {
    /* X25519 - compute shared secret */
    if (fio_x25519_shared_secret(client->shared_secret,
                                 client->x25519_private_key,
                                 sh.key_share) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    client->shared_secret_len = 32;
  } else if (sh.key_share_group == FIO_TLS13_GROUP_SECP256R1 &&
             sh.key_share_len == 65) {
#if defined(H___FIO_P256___H)
    /* P-256 - compute shared secret (after HRR) */
    if (fio_p256_shared_secret(client->shared_secret,
                               client->hrr.p256_private_key,
                               sh.key_share,
                               sh.key_share_len) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    client->shared_secret_len = 32;
#else
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
#endif
  } else {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
  }

  /* Derive handshake keys */
  if (fio___tls13_derive_handshake_keys(client) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }

  /* Switch to encrypted mode for reading */
  client->encrypted_read = 1;

  return 0;
}

/* Internal: Process EncryptedExtensions */
FIO_SFUNC int fio___tls13_process_encrypted_extensions(
    fio_tls13_client_s *client,
    const uint8_t *data,
    size_t data_len) {
  fio_tls13_encrypted_extensions_s ee;
  if (fio_tls13_parse_encrypted_extensions(&ee, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Store selected ALPN protocol if present - it MUST be one we offered
   * (RFC 7301 Section 3.2). */
  if (ee.alpn_selected_len > 0) {
    int offered = 0;
    const char *pos = client->alpn.offered;
    const char *const end = pos + client->alpn.offered_len;
    while (pos < end && !offered) {
      const char *next = pos;
      while (next < end && *next != ',')
        ++next;
      offered = ((size_t)(next - pos) == ee.alpn_selected_len &&
                 !FIO_MEMCMP(pos, ee.alpn_selected, ee.alpn_selected_len));
      pos = next + 1;
    }
    if (!offered) {
      FIO_LOG_DEBUG2("TLS 1.3 Client: server selected an unoffered ALPN");
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    size_t copy_len = ee.alpn_selected_len;
    if (copy_len >= sizeof(client->alpn.selected))
      copy_len = sizeof(client->alpn.selected) - 1;
    FIO_MEMCPY(client->alpn.selected, ee.alpn_selected, copy_len);
    client->alpn.selected[copy_len] = '\0';
    client->alpn.selected_len = copy_len;
    FIO_LOG_DEBUG2("TLS 1.3 Client: ALPN negotiated: %s",
                   client->alpn.selected);
  }

  return 0;
}

/* Internal: Process Certificate
 * Copies certificate data to a persistent buffer so pointers remain valid
 * after the decryption buffer is reused for subsequent records. */
FIO_SFUNC int fio___tls13_process_certificate(fio_tls13_client_s *client,
                                              const uint8_t *data,
                                              size_t data_len) {
  fio_tls13_certificate_s cert;
  if (fio_tls13_parse_certificate(&cert, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Reset certificate chain */
  client->peer_chain.count = 0;
  client->peer_chain.buf_len = 0;

  /* Parse certificate chain structure */
  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Skip context (validated by fio_tls13_parse_certificate) */
  p += 1 + (size_t)*p;

  /* Parse certificate_list length (3 bytes) */
  size_t list_len = ((size_t)p[0] << 16) | ((size_t)p[1] << 8) | p[2];
  p += 3;
  const uint8_t *list_end = p + list_len;

  /* First pass: validate the whole list and size the first 10 entries.
   * Malformed entries or trailing data are a decode_error (RFC 8446 4.4.2):
   * the list is authenticated data, so no partial / prefix acceptance.
   * Entries beyond the 10 stored ones are validated but not kept. */
  size_t total_cert_size = 0;
  size_t cert_count = 0;
  const uint8_t *scan = p;
  int malformed = (list_end != end); /* trailing data after the list */
  while (!malformed && scan < list_end) {
    size_t left = (size_t)(list_end - scan);
    size_t cert_len =
        left < 3 ? 0
                 : ((size_t)scan[0] << 16) | ((size_t)scan[1] << 8) | scan[2];
    if (cert_len == 0 || cert_len + 5 > left) {
      malformed = 1;
      break;
    }
    size_t ext_len = ((size_t)scan[3 + cert_len] << 8) | scan[3 + cert_len + 1];
    if (ext_len > left - 5 - cert_len) {
      malformed = 1;
      break;
    }
    if (cert_count < 10)
      total_cert_size += cert_len;
    ++cert_count;
    scan += 5 + cert_len + ext_len;
  }
  if (malformed)
    cert_count = 0; /* rejected below */

  /* RFC 8446 Section 4.4.2: Server Certificate message MUST contain at least
   * one certificate. Empty certificate list is a decode_error. */
  if (total_cert_size == 0 || cert_count == 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Allocate or reallocate buffer if needed */
  if (total_cert_size > client->peer_chain.buf_cap) {
    if (client->peer_chain.buf)
      FIO_MEM_FREE(client->peer_chain.buf, client->peer_chain.buf_cap);
    client->peer_chain.buf =
        (uint8_t *)FIO_MEM_REALLOC(NULL, 0, total_cert_size, 0);
    if (!client->peer_chain.buf) {
      client->peer_chain.buf_cap = 0;
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    client->peer_chain.buf_cap = total_cert_size;
  }

  /* Second pass: copy certificate data to persistent buffer */
  uint8_t *buf_ptr = client->peer_chain.buf;
  while (p < list_end && client->peer_chain.count < 10) {
    if (p + 3 > list_end)
      break;
    size_t cert_len = ((size_t)p[0] << 16) | ((size_t)p[1] << 8) | p[2];
    p += 3;
    if (cert_len == 0 || p + cert_len > list_end)
      break;

    /* Copy certificate data to persistent buffer */
    FIO_MEMCPY(buf_ptr, p, cert_len);
    client->peer_chain.certs[client->peer_chain.count].buf = buf_ptr;
    client->peer_chain.certs[client->peer_chain.count].len = cert_len;
    ++client->peer_chain.count;
    buf_ptr += cert_len;
    p += cert_len;

    /* Skip extensions */
    if (p + 2 > list_end)
      break;
    size_t ext_len = ((size_t)p[0] << 8) | p[1];
    p += 2;
    if (p + ext_len > list_end)
      break;
    p += ext_len;
  }

  client->peer_chain.buf_len = (size_t)(buf_ptr - client->peer_chain.buf);

  /* Update peer_cert to point to first certificate in persistent buffer */
  if (client->peer_chain.count > 0) {
    client->peer_cert.buf = client->peer_chain.certs[0].buf;
    client->peer_cert.len = client->peer_chain.certs[0].len;
  }

  FIO_LOG_DEBUG2("TLS 1.3: Received %zu certificates in chain (%zu bytes)",
                 client->peer_chain.count,
                 client->peer_chain.buf_len);
  return 0;
}

#if defined(H___FIO_X509___H) && defined(H___FIO_MLDSA___H)
/* Internal: verifies an mldsa44 CertificateVerify signature over `content`
 * (both peers): the leaf key must be ML-DSA-44 and the signature exactly
 * 2420 bytes; pure ML-DSA-44 (FIPS 204 Algorithm 3), empty context
 * (draft-ietf-tls-mldsa-06 Section 3). Returns 0 when valid, else -1. */
FIO_SFUNC int fio___tls13_mldsa44_cv_verify(const fio_x509_cert_s *leaf,
                                            const uint8_t *sig,
                                            size_t sig_len,
                                            const uint8_t *content,
                                            size_t content_len) {
  if (leaf->key_algo != FIO_X509_KEY_MLDSA44 ||
      leaf->pubkey.mldsa44.key.len != FIO_MLDSA44_PUBLICKEYBYTES ||
      !leaf->pubkey.mldsa44.key.buf || sig_len != FIO_MLDSA44_SIGBYTES) {
    FIO_LOG_DEBUG2("TLS 1.3: ML-DSA-44 signature/key mismatch");
    return -1;
  }
  return fio_mldsa44_verify(
      FIO_UBUF_INFO2((uint8_t *)sig, sig_len),
      leaf->pubkey.mldsa44.key.buf,
      (fio_mldsa_msg_s){.msg =
                            FIO_UBUF_INFO2((uint8_t *)content, content_len)});
}
#endif /* H___FIO_X509___H && H___FIO_MLDSA___H */

#if defined(H___FIO_X509___H) && defined(H___FIO_RSA___H)
/* Internal: Verify CertificateVerify signature per RFC 8446 Section 4.4.3
 * NOTE: Requires FIO_X509 and FIO_RSA modules to be included. */
FIO_SFUNC int fio___tls13_verify_cv_signature(fio_tls13_client_s *client,
                                              const fio_x509_cert_s *cert,
                                              uint16_t sig_scheme,
                                              const uint8_t *signature,
                                              size_t sig_len) {
  /* Build signed content: 64 spaces + context string + 0x00 + transcript hash
   * Per RFC 8446 Section 4.4.3:
   *   "The content that is covered ... is the hash output ...
   *    Specifically, the content consists of:
   *    - A string of 64 0x20 (space) bytes
   *    - The context string
   *    - A single 0 byte
   *    - The content to be signed"
   */
  static const char context_server[] = "TLS 1.3, server CertificateVerify";
  const size_t context_len = sizeof(context_server) - 1; /* 33 bytes */
  size_t hash_len = fio___tls13_hash_len(client);

  /* Total: 64 + 33 + 1 + hash_len = 98 or 114 bytes */
  uint8_t signed_content[64 + 33 + 1 + FIO_TLS13_MAX_HASH_LEN];
  size_t signed_content_len = 64 + context_len + 1 + hash_len;

  /* 64 spaces */
  FIO_MEMSET(signed_content, 0x20, 64);
  /* Context string */
  FIO_MEMCPY(signed_content + 64, context_server, context_len);
  /* Zero byte separator */
  signed_content[64 + context_len] = 0x00;
  /* Transcript hash (current state before CertificateVerify is added) */
  fio___tls13_transcript_hash(client, signed_content + 64 + context_len + 1);

  /* Hash the signed content for signature verification */
  uint8_t content_hash[FIO_TLS13_MAX_HASH_LEN];
  fio_rsa_hash_e rsa_hash_alg;
  size_t expected_hash_len;

  /* Determine hash algorithm from signature scheme */
  switch (sig_scheme) {
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256:
  case FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256: {
    fio_sha256_s sha = fio_sha256_init();
    fio_sha256_consume(&sha, signed_content, signed_content_len);
    fio_u256 h = fio_sha256_finalize(&sha);
    fio_memcpy32(content_hash, h.u8);
    expected_hash_len = 32;
    rsa_hash_alg = FIO_RSA_HASH_SHA256;
    break;
  }
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384:
  case FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384: {
    fio_u512 h = fio_sha384(signed_content, signed_content_len);
    FIO_MEMCPY(content_hash, h.u8, 48);
    expected_hash_len = 48;
    rsa_hash_alg = FIO_RSA_HASH_SHA384;
    break;
  }
  case FIO_TLS13_SIGNATURE_ED25519:
#if defined(H___FIO_MLDSA___H)
  case FIO_TLS13_SIGNATURE_MLDSA44:
#endif
    /* Ed25519 and ML-DSA do not pre-hash the message */
    expected_hash_len = 0;
    rsa_hash_alg = FIO_RSA_HASH_SHA256; /* unused */
    break;
  default:
    FIO_LOG_DEBUG2("TLS 1.3: Unsupported signature scheme: 0x%04X", sig_scheme);
    return -1;
  }

  /* Verify signature based on algorithm and key type */
  switch (sig_scheme) {
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256:
  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384: {
    /* RSA-PSS verification - required for TLS 1.3 */
    if (cert->key_algo != FIO_X509_KEY_RSA) {
      FIO_LOG_DEBUG2("TLS 1.3: Certificate key type mismatch for RSA-PSS");
      return -1;
    }
    /* Build RSA public key structure */
    fio_rsa_pubkey_s pubkey;
    FIO_MEMSET(&pubkey, 0, sizeof(pubkey));
    pubkey.n = cert->pubkey.rsa.n.buf;
    pubkey.n_len = cert->pubkey.rsa.n.len;
    pubkey.e = cert->pubkey.rsa.e.buf;
    pubkey.e_len = cert->pubkey.rsa.e.len;

    if (fio_rsa_verify_pss(signature,
                           sig_len,
                           content_hash,
                           expected_hash_len,
                           rsa_hash_alg,
                           &pubkey) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3: RSA-PSS signature verification failed");
      return -1;
    }
    break;
  }
  /* RSA PKCS#1 v1.5 is forbidden for CertificateVerify (RFC 8446 4.2.3);
   * it may only be offered for certificate signatures. */
  case FIO_TLS13_SIGNATURE_ED25519: {
    /* Ed25519 - sign directly over the content (no pre-hashing) */
    if (cert->key_algo != FIO_X509_KEY_ED25519) {
      FIO_LOG_DEBUG2("TLS 1.3: Certificate key type mismatch for Ed25519");
      return -1;
    }
    if (sig_len != 64) {
      FIO_LOG_DEBUG2("TLS 1.3: Invalid Ed25519 signature length: %zu", sig_len);
      return -1;
    }
    if (fio_ed25519_verify(signature,
                           signed_content,
                           signed_content_len,
                           cert->pubkey.ed25519.key.buf) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3: Ed25519 signature verification failed");
      return -1;
    }
    break;
  }
  case FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256: {
#if defined(H___FIO_P256___H)
    /* ECDSA P-256 with SHA-256 */
    if (cert->key_algo != FIO_X509_KEY_ECDSA_P256) {
      FIO_LOG_DEBUG2("TLS 1.3: Certificate key type mismatch for ECDSA P-256");
      return -1;
    }
    if (!cert->pubkey.ecdsa.point.buf) { /* 65 or 33 bytes: verify checks */
      FIO_LOG_DEBUG2("TLS 1.3: Invalid ECDSA P-256 public key");
      return -1;
    }
    if (fio_ecdsa_p256_verify(signature,
                              sig_len,
                              content_hash,
                              cert->pubkey.ecdsa.point.buf,
                              cert->pubkey.ecdsa.point.len) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3: ECDSA P-256 signature verification failed");
      return -1;
    }
    break;
#else
    FIO_LOG_DEBUG2("TLS 1.3: ECDSA P-256 not available (FIO_P256 not defined)");
    return -1;
#endif
  }
  case FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384: {
#if defined(H___FIO_P384___H)
    /* ECDSA P-384 with SHA-384 */
    if (cert->key_algo != FIO_X509_KEY_ECDSA_P384) {
      FIO_LOG_DEBUG2("TLS 1.3: Certificate key type mismatch for ECDSA P-384");
      return -1;
    }
    if (!cert->pubkey.ecdsa.point.buf) { /* 97 or 49 bytes: verify checks */
      FIO_LOG_DEBUG2("TLS 1.3: Invalid ECDSA P-384 public key");
      return -1;
    }
    if (fio_ecdsa_p384_verify(signature,
                              sig_len,
                              content_hash,
                              cert->pubkey.ecdsa.point.buf,
                              cert->pubkey.ecdsa.point.len) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3: ECDSA P-384 signature verification failed");
      return -1;
    }
    break;
#else
    FIO_LOG_DEBUG2("TLS 1.3: ECDSA P-384 not available (FIO_P384 not defined)");
    return -1;
#endif
  }
#if defined(H___FIO_MLDSA___H)
  case FIO_TLS13_SIGNATURE_MLDSA44:
    if (fio___tls13_mldsa44_cv_verify(cert,
                                      signature,
                                      sig_len,
                                      signed_content,
                                      signed_content_len)) {
      FIO_LOG_DEBUG2("TLS 1.3: ML-DSA-44 signature verification failed");
      return -1;
    }
    break;
#endif
  default: return -1;
  }

  FIO_LOG_DEBUG2("TLS 1.3: CertificateVerify signature verified successfully");
  return 0;
}
#endif /* H___FIO_X509___H && H___FIO_RSA___H */

/* Internal: Process CertificateVerify */
FIO_SFUNC int fio___tls13_process_certificate_verify(fio_tls13_client_s *client,
                                                     const uint8_t *data,
                                                     size_t data_len) {
  fio_tls13_certificate_verify_s cv;
  if (fio_tls13_parse_certificate_verify(&cv, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Store signature info */
  client->peer_signature.buf = cv.signature.buf;
  client->peer_signature.len = cv.signature.len;
  client->peer_signature_algo = cv.signature_algo;

  /* Skip verification if explicitly disabled */
  if (client->skip_cert_verify) {
    FIO_LOG_DEBUG2("TLS 1.3: Skipping CertificateVerify (insecure mode)");
    client->cert_verified = 1;
    return 0;
  }

#if defined(H___FIO_X509___H) && defined(H___FIO_RSA___H)
  /* Must have at least one certificate to verify against */
  if (client->peer_chain.count == 0) {
    FIO_LOG_DEBUG2("TLS 1.3: No certificates received for CV verification");
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_CERTIFICATE_REQUIRED);
    return -1;
  }

  /* Parse the end-entity certificate to get the public key */
  fio_x509_cert_s cert;
  if (fio_x509_parse(&cert,
                     client->peer_chain.certs[0].buf,
                     client->peer_chain.certs[0].len) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3: Failed to parse server certificate for CV");
    client->cert_error = FIO_X509_ERR_PARSE;
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_BAD_CERTIFICATE);
    return -1;
  }

  /* Verify the CertificateVerify signature */
  if (fio___tls13_verify_cv_signature(client,
                                      &cert,
                                      cv.signature_algo,
                                      cv.signature.buf,
                                      cv.signature.len) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3: CertificateVerify signature invalid");
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECRYPT_ERROR);
    return -1;
  }

  client->cert_verified = 1;
#else
  /* X509/RSA modules not available - cannot verify signature.
   * Require explicit opt-in via skip_cert_verify to proceed. */
  if (!client->skip_cert_verify) {
    FIO___TLS13_LOG_CONFIG(
        "TLS 1.3: X509/RSA modules unavailable - cannot verify "
        "CertificateVerify signature. Set skip_cert_verify=1 to "
        "disable verification (insecure).");
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }
  FIO_LOG_DEBUG2("TLS 1.3: X509/RSA modules unavailable, skipping CV verify "
                 "(insecure mode)");
  client->cert_verified = 1;
#endif /* H___FIO_X509___H && H___FIO_RSA___H */
  return 0;
}

#if defined(H___FIO_X509___H)
/* Internal: Verify certificate chain (call after CertificateVerify succeeds)
 * NOTE: Requires FIO_X509 module to be included. */
FIO_SFUNC int fio___tls13_verify_certificate_chain(fio_tls13_client_s *client) {
  /* Skip if no chain or verification disabled */
  if (client->skip_cert_verify) {
    FIO_LOG_DEBUG2("TLS 1.3: Skipping chain verification (insecure mode)");
    client->chain_verified = 1;
    return 0;
  }

  /* Must have at least one certificate */
  if (client->peer_chain.count == 0) {
    FIO_LOG_DEBUG2("TLS 1.3: No certificates to verify");
    client->cert_error = FIO_X509_ERR_EMPTY_CHAIN;
    return -1;
  }

  /* Get current timestamp for validity checking */
  int64_t current_time = (int64_t)fio_time_real().tv_sec;

  /* Use x509 chain verification if trust store is provided */
  if (client->trust_store != NULL) {
    int result = fio_x509_verify_chain_purpose(
        client->peer_chain.certs,
        client->peer_chain.count,
        client->server_name,
        current_time,
        (fio_x509_trust_store_s *)client->trust_store,
        FIO_X509_PURPOSE_SERVER);
    if (result != FIO_X509_OK) {
      FIO_LOG_DEBUG2("TLS 1.3: Chain verification failed: %s",
                     fio_x509_error_str(result));
      client->cert_error = (int16_t)result;
      return -1;
    }
    client->chain_verified = 1;
    FIO_LOG_DEBUG2("TLS 1.3: Certificate chain verified successfully");
    return 0;
  }

  /* No trust store and skip_cert_verify not set: fail securely.
   * Without a trust store we cannot authenticate the server — accepting the
   * certificate would allow a MITM attacker to present any cert that passes
   * hostname/validity checks.  Require explicit opt-in via skip_cert_verify. */
  FIO___TLS13_LOG_CONFIG("TLS 1.3: No trust store configured — cannot verify "
                         "certificate chain. Add CA certificates via "
                         "fio_io_tls_trust_add() or set skip_cert_verify=1 to "
                         "disable verification (insecure).");
  client->cert_error = FIO_X509_ERR_NO_TRUST_ANCHOR;
  return -1;
}
#else
/* X509 module not available - stub function */
FIO_SFUNC int fio___tls13_verify_certificate_chain(fio_tls13_client_s *client) {
  /* No X509 module - cannot verify chain.
   * Require explicit opt-in via skip_cert_verify to proceed. */
  if (!client->skip_cert_verify) {
    FIO___TLS13_LOG_CONFIG(
        "TLS 1.3: X509 module unavailable — cannot verify "
        "certificate chain. Set skip_cert_verify=1 to disable "
        "verification (insecure).");
    return -1;
  }
  FIO_LOG_DEBUG2("TLS 1.3: X509 module unavailable, skipping chain verify "
                 "(insecure mode)");
  client->chain_verified = 1;
  (void)client;
  return 0;
}
#endif /* H___FIO_X509___H */

/* Internal: Process Finished */
FIO_SFUNC int fio___tls13_process_finished(fio_tls13_client_s *client,
                                           const uint8_t *data,
                                           size_t data_len) {
  /* Verify server Finished */
  if (fio___tls13_verify_server_finished(client, data, data_len) != 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECRYPT_ERROR);
    return -1;
  }

  return 0;
}

/* Internal: Build the client's final flight (Certificate and
 * CertificateVerify when requested, Finished) into `hs_msgs`, updating the
 * transcript. Returns its length or -1 (error set). */
FIO_SFUNC int fio___tls13_client_build_flight(fio_tls13_client_s *client,
                                              uint8_t *hs_msgs,
                                              size_t cap) {
  size_t hs_msgs_len = 0;

  /* If server requested client certificate, send Certificate and
   * CertificateVerify before Finished (RFC 8446 Section 4.4) */
  if (client->auth.requested) {
    /* The key's scheme must be one the server accepts; otherwise send
     * an empty Certificate and let the server decide (RFC 8446
     * 4.4.2.3) rather than sign with a scheme it would reject. */
    uint16_t scheme = 0;
    size_t chain_count = 0;
    if (fio___tls13_client_chain(client, &chain_count)) {
      scheme = fio___tls13_sig_select(client->auth.signature_algo,
                                      client->auth.algos,
                                      client->auth.algo_count);
      if (!scheme)
        FIO_LOG_DEBUG2("TLS 1.3 Client: server accepts no signature "
                       "scheme of the client key (0x%04x), sending no "
                       "certificate",
                       client->auth.signature_algo);
    }
    /* Build client Certificate */
    int cert_len = fio___tls13_build_client_certificate(client,
                                                        hs_msgs + hs_msgs_len,
                                                        cap - hs_msgs_len,
                                                        scheme != 0);
    if (cert_len < 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    fio___tls13_transcript_update(client,
                                  hs_msgs + hs_msgs_len,
                                  (size_t)cert_len);
    hs_msgs_len += (size_t)cert_len;

    /* Build client CertificateVerify (only if we sent a certificate) */
    if (scheme) {
      int cv_len =
          fio___tls13_build_client_certificate_verify(client,
                                                      hs_msgs + hs_msgs_len,
                                                      cap - hs_msgs_len,
                                                      scheme);
      if (cv_len < 0) {
        fio___tls13_set_error(client,
                              FIO_TLS13_ALERT_LEVEL_FATAL,
                              FIO_TLS13_ALERT_INTERNAL_ERROR);
        return -1;
      }
      fio___tls13_transcript_update(client,
                                    hs_msgs + hs_msgs_len,
                                    (size_t)cv_len);
      hs_msgs_len += (size_t)cv_len;
    }
  }

  /* Build client Finished */
  int finished_len = fio___tls13_build_client_finished(client,
                                                       hs_msgs + hs_msgs_len,
                                                       cap - hs_msgs_len);
  if (finished_len < 0) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_transcript_update(client,
                                hs_msgs + hs_msgs_len,
                                (size_t)finished_len);
  hs_msgs_len += (size_t)finished_len;
  return (int)hs_msgs_len;
}

/* Internal: Process a single handshake message */
FIO_SFUNC int fio___tls13_process_handshake_message(fio_tls13_client_s *client,
                                                    const uint8_t *msg,
                                                    size_t msg_len,
                                                    uint8_t *out,
                                                    size_t out_capacity,
                                                    size_t *out_len) {
  fio_tls13_handshake_type_e msg_type;
  size_t body_len;
  const uint8_t *body =
      fio_tls13_parse_handshake_header(msg, msg_len, &msg_type, &body_len);

  if (!body) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  *out_len = 0;

  switch (client->state) {
  case FIO_TLS13_STATE_WAIT_SH:
  case FIO_TLS13_STATE_WAIT_SH2: {
    fio_tls13_server_hello_s sh;
    if (msg_type != FIO_TLS13_HS_SERVER_HELLO) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    /* Parse ServerHello to check if it's an HRR */
    if (fio_tls13_parse_server_hello(&sh, body, body_len) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_DECODE_ERROR);
      return -1;
    }

    if (sh.is_hello_retry_request) {
      /* HelloRetryRequest - handle specially (updates transcript internally) */
      if (fio___tls13_handle_hello_retry_request(client,
                                                 &sh,
                                                 msg,
                                                 4 + body_len) != 1) {
        return -1; /* Error already set */
      }
      /* Need to send ClientHello2 - return special value */
      return 2;
    }

    /* Normal ServerHello - update transcript FIRST, then process */
    fio___tls13_transcript_update(client, msg, 4 + body_len);
    if (fio___tls13_process_server_hello(client, body, body_len) != 0)
      return -1;
    client->state = FIO_TLS13_STATE_WAIT_EE;
    break;
  }

  case FIO_TLS13_STATE_WAIT_EE:
    if (msg_type != FIO_TLS13_HS_ENCRYPTED_EXTENSIONS) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    fio___tls13_transcript_update(client, msg, 4 + body_len);
    if (fio___tls13_process_encrypted_extensions(client, body, body_len) != 0)
      return -1;
    client->state = FIO_TLS13_STATE_WAIT_CERT_CR;
    break;

  case FIO_TLS13_STATE_WAIT_CERT_CR:
    if (msg_type == FIO_TLS13_HS_CERTIFICATE_REQUEST) {
      /* CertificateRequest - process and store for later response */
      fio___tls13_transcript_update(client, msg, 4 + body_len);
      if (fio___tls13_process_certificate_request(client, body, body_len) != 0)
        return -1;
      client->state = FIO_TLS13_STATE_WAIT_CERT;
    } else if (msg_type == FIO_TLS13_HS_CERTIFICATE) {
      fio___tls13_transcript_update(client, msg, 4 + body_len);
      if (fio___tls13_process_certificate(client, body, body_len) != 0)
        return -1;
      client->state = FIO_TLS13_STATE_WAIT_CV;
    } else {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    break;

  case FIO_TLS13_STATE_WAIT_CERT:
    if (msg_type != FIO_TLS13_HS_CERTIFICATE) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    fio___tls13_transcript_update(client, msg, 4 + body_len);
    if (fio___tls13_process_certificate(client, body, body_len) != 0)
      return -1;
    client->state = FIO_TLS13_STATE_WAIT_CV;
    break;

  case FIO_TLS13_STATE_WAIT_CV:
    if (msg_type != FIO_TLS13_HS_CERTIFICATE_VERIFY) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    /* Process CertificateVerify BEFORE updating transcript (signature covers
     * transcript up to but not including CertificateVerify) */
    if (fio___tls13_process_certificate_verify(client, body, body_len) != 0)
      return -1;
    /* Now update transcript with CertificateVerify */
    fio___tls13_transcript_update(client, msg, 4 + body_len);
    /* Verify certificate chain after CertificateVerify signature is valid */
    if (fio___tls13_verify_certificate_chain(client) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_BAD_CERTIFICATE);
      return -1;
    }
    client->state = FIO_TLS13_STATE_WAIT_FINISHED;
    break;

  case FIO_TLS13_STATE_WAIT_FINISHED:
    if (msg_type != FIO_TLS13_HS_FINISHED) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    /* Verify server Finished BEFORE updating transcript */
    if (fio___tls13_process_finished(client, body, body_len) != 0)
      return -1;
    /* Now update transcript with server Finished */
    fio___tls13_transcript_update(client, msg, 4 + body_len);

    /* Derive application keys */
    if (fio___tls13_derive_app_keys(client) != 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }

    /* Build client response messages, sized from the certificate chain */
    {
      uint8_t stack[FIO___TLS13_FLIGHT_STACK];
      size_t chain_count = 0;
      const fio_ubuf_info_s *chain =
          fio___tls13_client_chain(client, &chain_count);
      size_t cap = fio___tls13_flight_plain_cap(chain, chain_count);
      uint8_t *hs_msgs = fio___tls13_flight_new(stack, cap);
      if (!hs_msgs) {
        fio___tls13_set_error(client,
                              FIO_TLS13_ALERT_LEVEL_FATAL,
                              FIO_TLS13_ALERT_INTERNAL_ERROR);
        return -1;
      }
      int hs_len = fio___tls13_client_build_flight(client, hs_msgs, cap);
      int enc_len = -1;
      if (hs_len >= 0) {
        enc_len = fio___tls13_encrypt_flight(out,
                                             out_capacity,
                                             hs_msgs,
                                             (size_t)hs_len,
                                             &client->client_handshake_keys);
        if (enc_len < 0)
          fio___tls13_set_error(client,
                                FIO_TLS13_ALERT_LEVEL_FATAL,
                                FIO_TLS13_ALERT_INTERNAL_ERROR);
      }
      fio___tls13_flight_free(hs_msgs,
                              stack,
                              cap,
                              hs_len > 0 ? (size_t)hs_len : 0);
      if (enc_len < 0)
        return -1;
      *out_len = (size_t)enc_len;
    }

    /* Switch to encrypted mode for writing */
    client->encrypted_write = 1;
    client->state = FIO_TLS13_STATE_CONNECTED;
    break;

  default:
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  return 0;
}

/* *****************************************************************************
TLS 1.3 Handshake Message Reassembly (RFC 8446 Section 5.1)
***************************************************************************** */

/* Internal: frees the reassembly buffer (wiping it). */
FIO_SFUNC void fio___tls13_hs_buf_free(fio___tls13_hs_buf_s *b) {
  if (b->buf) {
    fio_secure_zero(b->buf, b->cap);
    FIO_MEM_FREE(b->buf, b->cap);
  }
  *b = (fio___tls13_hs_buf_s){0};
}

/**
 * Internal: prepares one record's handshake plaintext for message parsing.
 *
 * If a partial message is buffered, `*data`/`*len` are appended to it and
 * replaced by the buffer. Returns -1 on allocation failure.
 */
FIO_SFUNC int fio___tls13_hs_buf_input(fio___tls13_hs_buf_s *b,
                                       const uint8_t **data,
                                       size_t *len) {
  if (!b->len)
    return 0;
  size_t need = b->len + *len;
  if (need > b->cap) {
    uint8_t *tmp = (uint8_t *)FIO_MEM_REALLOC(NULL, 0, need, 0);
    if (!tmp)
      return -1;
    FIO_MEMCPY(tmp, b->buf, b->len);
    fio_secure_zero(b->buf, b->cap);
    FIO_MEM_FREE(b->buf, b->cap);
    b->buf = tmp;
    b->cap = need;
  }
  FIO_MEMCPY(b->buf + b->len, *data, *len);
  b->len = need;
  *data = b->buf;
  *len = need;
  return 0;
}

/**
 * Internal: returns the length of the complete handshake message at `data`,
 * 0 if more data is needed, or -1 if the declared length exceeds
 * FIO_TLS13_MAX_HANDSHAKE_MSG.
 */
FIO_IFUNC int64_t fio___tls13_hs_msg_len(const uint8_t *data, size_t len) {
  if (len < 4)
    return 0;
  size_t body = fio___tls13_read_u24(data + 1);
  if (body > FIO_TLS13_MAX_HANDSHAKE_MSG)
    return -1;
  return (body + 4 <= len) ? (int64_t)(body + 4) : 0;
}

/**
 * Internal: keeps the unprocessed tail `data[offset..len)` (a partial message)
 * for the next record; frees the buffer when nothing remains.
 * Returns -1 on allocation failure.
 */
FIO_SFUNC int fio___tls13_hs_buf_keep(fio___tls13_hs_buf_s *b,
                                      const uint8_t *data,
                                      size_t len,
                                      size_t offset) {
  size_t rem = len - offset;
  if (!rem) {
    fio___tls13_hs_buf_free(b);
    return 0;
  }
  if (data == b->buf) {
    FIO_MEMMOVE(b->buf, b->buf + offset, rem);
    b->len = rem;
    return 0;
  }
  if (rem > b->cap) {
    fio___tls13_hs_buf_free(b);
    b->buf = (uint8_t *)FIO_MEM_REALLOC(NULL, 0, rem, 0);
    if (!b->buf)
      return -1;
    b->cap = rem;
  }
  FIO_MEMCPY(b->buf, data + offset, rem);
  b->len = rem;
  return 0;
}

/* *****************************************************************************
TLS 1.3 Client HelloRetryRequest - ClientHello2 Building
***************************************************************************** */

/**
 * Internal: Build the client's ClientHello record (initial or after HRR).
 *
 * ClientHello2 (RFC 8446 Section 4.1.2) is identical to ClientHello1 except:
 * - key_share holds a single KeyShareEntry for the HRR-selected group (or is
 *   unchanged when the HRR carried no key_share, e.g. a cookie-only HRR)
 * - a cookie extension echoes the HRR cookie (if any)
 *
 * The record is written to `out` only when it fits; the transcript is updated
 * only after a successful build.
 *
 * Returns: Total record length on success, -1 on error
 */
FIO_SFUNC int fio___tls13_build_client_hello_record(fio_tls13_client_s *client,
                                                    uint8_t *out,
                                                    size_t out_capacity) {
  static const uint16_t cipher_suites[] = {
      FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256,
      FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256,
      FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384};
  const size_t suites_len = sizeof(cipher_suites);
  const uint16_t hrr_group =
      client->hrr.received ? client->hrr.selected_group : 0;
  const size_t cookie_len = (client->hrr.received && client->hrr.cookie.buf)
                                ? client->hrr.cookie.len
                                : 0;

  /* Extensions except the cookie, bounded: SNI (max 264) + versions (7) +
   * groups (max 12) + algos (max 32) + ALPN (max 262) + key_share (max 1262) */
  uint8_t ext[2048];
  uint8_t *e = ext;
  e += fio___tls13_write_ext_sni(e, client->server_name);
  e += fio___tls13_write_ext_supported_versions(e);
  e += fio___tls13_write_ext_supported_groups(e, client->use_hybrid);
  e += fio___tls13_write_ext_signature_algorithms(e);
  if (client->alpn.offered_len && client->alpn.offered[0])
    e += fio___tls13_write_ext_alpn(e, client->alpn.offered);
  if (hrr_group == FIO_TLS13_GROUP_SECP256R1) {
#if defined(H___FIO_P256___H)
    /* P-256: entries_len(2) + group(2) + key_len(2) + key(65) */
    fio___tls13_write_u16(e, FIO_TLS13_EXT_KEY_SHARE);
    fio___tls13_write_u16(e + 2, 2 + 69);
    fio___tls13_write_u16(e + 4, 69);
    fio___tls13_write_u16(e + 6, FIO_TLS13_GROUP_SECP256R1);
    fio___tls13_write_u16(e + 8, 65);
    FIO_MEMCPY(e + 10, client->hrr.p256_public_key, 65);
    e += 10 + 65;
#else
    return -1;
#endif
  } else if (hrr_group) {
    FIO_LOG_DEBUG2("TLS 1.3 CH2: Unsupported group 0x%04x", hrr_group);
    return -1;
  } else if (client->use_hybrid) {
    e += fio___tls13_write_ext_key_share_hybrid(e,
                                                client->hybrid_public_key,
                                                client->x25519_public_key);
  } else {
    e += fio___tls13_write_ext_key_share(e, client->x25519_public_key);
  }
  size_t ext_len = (size_t)(e - ext);
  size_t ext_total = ext_len + (cookie_len ? 6 + cookie_len : 0);

  /* header(4) + version(2) + random(32) + session_id(1) + suites(2 + n) +
   * compression(2) + extensions(2 + ext_total) */
  size_t ch_len = 4 + 2 + 32 + 1 + 2 + suites_len + 2 + 2 + ext_total;
  size_t total_len = FIO_TLS13_RECORD_HEADER_LEN + ch_len;
  if (ch_len > FIO_TLS13_MAX_PLAINTEXT_LEN || total_len > out_capacity) {
    FIO_LOG_DEBUG2("TLS 1.3: ClientHello (%zu bytes) exceeds capacity",
                   total_len);
    return -1;
  }

  fio___tls13_write_record_header(out,
                                  FIO_TLS13_CONTENT_HANDSHAKE,
                                  (uint16_t)ch_len);
  uint8_t *const ch_msg = out + FIO_TLS13_RECORD_HEADER_LEN;
  fio_tls13_write_handshake_header(ch_msg,
                                   FIO_TLS13_HS_CLIENT_HELLO,
                                   ch_len - 4);
  uint8_t *p = ch_msg + 4;
  fio___tls13_write_u16(p, FIO_TLS13_VERSION_TLS12); /* legacy_version */
  p += 2;
  fio_memcpy32(p, client->client_random); /* CH2 reuses the same random */
  p += 32;
  *p++ = 0; /* empty legacy_session_id */
  fio___tls13_write_u16(p, (uint16_t)suites_len);
  p += 2;
  for (size_t i = 0; i < sizeof(cipher_suites) / sizeof(cipher_suites[0]);
       ++i) {
    fio___tls13_write_u16(p, cipher_suites[i]);
    p += 2;
  }
  *p++ = 1; /* compression methods: null only */
  *p++ = 0;
  fio___tls13_write_u16(p, (uint16_t)ext_total);
  p += 2;
  FIO_MEMCPY(p, ext, ext_len);
  p += ext_len;
  if (cookie_len) {
    /* cookie extension (RFC 8446 Section 4.2.2) */
    fio___tls13_write_u16(p, FIO_TLS13_EXT_COOKIE);
    fio___tls13_write_u16(p + 2, (uint16_t)(2 + cookie_len));
    fio___tls13_write_u16(p + 4, (uint16_t)cookie_len);
    FIO_MEMCPY(p + 6, client->hrr.cookie.buf, cookie_len);
  }

  fio___tls13_transcript_update(client, ch_msg, ch_len);
  return (int)total_len;
}

/* *****************************************************************************
TLS 1.3 Client Public API Implementation
***************************************************************************** */

SFUNC void fio_tls13_client_init(fio_tls13_client_s *client,
                                 const char *server_name) {
  if (!client)
    return;

  FIO_MEMSET(client, 0, sizeof(*client));
  client->state = FIO_TLS13_STATE_START;
  client->server_name = server_name;
  client->shared_secret_len = 32; /* Default for X25519/P-256 */

  /* Initialize transcript hashes */
  client->transcript_sha256 = fio_sha256_init();
  client->transcript_sha384 = fio_sha384_init();

  /* Generate random and X25519 keypair */
  if (fio_rand_bytes_secure(client->client_random, 32))
    fio_rand_bytes(client->client_random, 32);
  fio_x25519_keypair(client->x25519_private_key, client->x25519_public_key);

#if defined(H___FIO_MLKEM___H)
  /* Generate X25519MLKEM768 hybrid keypair for post-quantum protection */
  if (fio_x25519mlkem768_keypair(client->hybrid_public_key,
                                 client->hybrid_private_key) == 0) {
    client->use_hybrid = 1;
    FIO_LOG_DEBUG2("TLS 1.3: X25519MLKEM768 hybrid key generated");
  }
#endif
}

SFUNC void fio_tls13_client_destroy(fio_tls13_client_s *client) {
  if (!client)
    return;

  /* Free certificate data buffer */
  if (client->peer_chain.buf) {
    FIO_MEM_FREE(client->peer_chain.buf, client->peer_chain.buf_cap);
    client->peer_chain.buf = NULL;
    client->peer_chain.buf_len = 0;
    client->peer_chain.buf_cap = 0;
  }

  /* Free HRR cookie if allocated */
  if (client->hrr.cookie.buf) {
    FIO_MEM_FREE(client->hrr.cookie.buf, client->hrr.cookie.len);
    client->hrr.cookie.buf = NULL;
    client->hrr.cookie.len = 0;
  }
  fio___tls13_hs_buf_free(&client->hs_buf);

  /* Clear all sensitive data */
  fio_secure_zero(client->x25519_private_key, 32);
  fio_secure_zero(client->hrr.p256_private_key, 32);
  fio_secure_zero(client->shared_secret, 64);
  fio_secure_zero(client->hybrid_private_key, 2432);
  fio_secure_zero(client->hybrid_public_key, 1216);
  fio_secure_zero(client->early_secret, 48);
  fio_secure_zero(client->handshake_secret, 48);
  fio_secure_zero(client->master_secret, 48);
  fio_secure_zero(client->client_handshake_traffic_secret, 48);
  fio_secure_zero(client->server_handshake_traffic_secret, 48);
  fio_secure_zero(client->client_app_traffic_secret, 48);
  fio_secure_zero(client->server_app_traffic_secret, 48);

  fio_tls13_record_keys_clear(&client->client_handshake_keys);
  fio_tls13_record_keys_clear(&client->server_handshake_keys);
  fio_tls13_record_keys_clear(&client->client_app_keys);
  fio_tls13_record_keys_clear(&client->server_app_keys);

  FIO_MEMSET(client, 0, sizeof(*client));
}

SFUNC int fio_tls13_client_start(fio_tls13_client_s *client,
                                 uint8_t *out,
                                 size_t out_capacity) {
  if (!client || !out || client->state != FIO_TLS13_STATE_START)
    return -1;
  int len = fio___tls13_build_client_hello_record(client, out, out_capacity);
  if (len < 0)
    return -1;
  client->state = FIO_TLS13_STATE_WAIT_SH;
  return len;
}

SFUNC int fio_tls13_client_process(fio_tls13_client_s *client,
                                   const uint8_t *in,
                                   size_t in_len,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   size_t *out_len) {
  if (!client || !in || !out || !out_len)
    return -1;

  if (client->state == FIO_TLS13_STATE_ERROR ||
      client->state == FIO_TLS13_STATE_CONNECTED)
    return -1;

  *out_len = 0;

  /* Parse record header */
  fio_tls13_content_type_e content_type;
  size_t payload_len;
  const uint8_t *payload =
      fio_tls13_record_parse_header(in, in_len, &content_type, &payload_len);

  if (!payload)
    return 0; /* Need more data */

  size_t record_len = FIO_TLS13_RECORD_HEADER_LEN + payload_len;

  /* Handle Change Cipher Spec (ignore in TLS 1.3) */
  if (content_type == FIO_TLS13_CONTENT_CHANGE_CIPHER_SPEC) {
    return (int)record_len;
  }

  /* Decrypt if in encrypted mode */
  uint8_t decrypted[FIO_TLS13_MAX_PLAINTEXT_LEN + 256];
  const uint8_t *hs_data = payload;
  size_t hs_len = payload_len;

  if (client->encrypted_read) {
    if (content_type != FIO_TLS13_CONTENT_APPLICATION_DATA) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    fio_tls13_content_type_e inner_type;
    int dec_len = fio_tls13_record_decrypt(decrypted,
                                           sizeof(decrypted),
                                           &inner_type,
                                           in,
                                           record_len,
                                           &client->server_handshake_keys);
    if (dec_len < 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_BAD_RECORD_MAC);
      return -1;
    }

    if (inner_type != FIO_TLS13_CONTENT_HANDSHAKE) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    hs_data = decrypted;
    hs_len = (size_t)dec_len;
  } else {
    if (content_type != FIO_TLS13_CONTENT_HANDSHAKE) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
  }

  /* Process handshake messages: a record may hold several messages and a
   * message may span records (bounded reassembly, RFC 8446 Section 5.1). */
  if (fio___tls13_hs_buf_input(&client->hs_buf, &hs_data, &hs_len)) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  size_t offset = 0;
  for (;;) {
    int64_t msg_total =
        fio___tls13_hs_msg_len(hs_data + offset, hs_len - offset);
    if (msg_total < 0) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_DECODE_ERROR);
      return -1;
    }
    if (!msg_total)
      break; /* need more data (partial message is buffered below) */
    size_t msg_total_len = (size_t)msg_total;
    const uint8_t read_keys = client->encrypted_read;

    /* Process this handshake message */
    size_t msg_out_len = 0;
    int process_result =
        fio___tls13_process_handshake_message(client,
                                              hs_data + offset,
                                              msg_total_len,
                                              out + *out_len,
                                              out_capacity - *out_len,
                                              &msg_out_len);

    if (process_result == 2) {
      /* HelloRetryRequest received - need to send ClientHello2 */
      int ch2_len =
          fio___tls13_build_client_hello_record(client,
                                                out + *out_len,
                                                out_capacity - *out_len);
      if (ch2_len < 0) {
        fio___tls13_set_error(client,
                              FIO_TLS13_ALERT_LEVEL_FATAL,
                              FIO_TLS13_ALERT_INTERNAL_ERROR);
        return -1;
      }
      *out_len += (size_t)ch2_len;
      client->state = FIO_TLS13_STATE_WAIT_SH2;
    } else if (process_result != 0) {
      return -1;
    } else {
      *out_len += msg_out_len;
    }
    offset += msg_total_len;

    /* HRR, ServerHello and Finished precede a new flight or key change, so
     * they MUST end the record (RFC 8446 Section 5.1). */
    if (offset != hs_len &&
        (process_result == 2 || client->encrypted_read != read_keys ||
         client->state == FIO_TLS13_STATE_CONNECTED)) {
      fio___tls13_set_error(client,
                            FIO_TLS13_ALERT_LEVEL_FATAL,
                            FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
  }
  if (fio___tls13_hs_buf_keep(&client->hs_buf, hs_data, hs_len, offset)) {
    fio___tls13_set_error(client,
                          FIO_TLS13_ALERT_LEVEL_FATAL,
                          FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }

  return (int)record_len;
}

SFUNC int fio_tls13_client_encrypt(fio_tls13_client_s *client,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len) {
  if (!client || !out)
    return -1;

  if (client->state != FIO_TLS13_STATE_CONNECTED)
    return -1;

  /* RFC 8446 4.6.3: a requested KeyUpdate response precedes application
   * data (encrypted under the old sending keys, then keys are rotated). */
  size_t ku_len = 0;
  if (client->key_update_pending) {
    /* Both records must fit, so the response is never emitted alone:
     * KeyUpdate record (5 + 5 + 1 + 16) + data record (5 + n + 1 + 16) */
    if (plaintext_len > FIO_TLS13_MAX_PLAINTEXT_LEN ||
        out_capacity < plaintext_len + 49)
      return -1;
    int r =
        fio_tls13_send_key_update_response(out,
                                           out_capacity,
                                           client->client_app_traffic_secret,
                                           &client->client_app_keys,
                                           &client->key_update_pending,
                                           client->use_sha384,
                                           fio___tls13_key_len(client),
                                           fio___tls13_cipher_type(client));
    if (r < 0)
      return -1;
    ku_len = (size_t)r;
  }

  int r = fio_tls13_record_encrypt(out + ku_len,
                                   out_capacity - ku_len,
                                   plaintext,
                                   plaintext_len,
                                   FIO_TLS13_CONTENT_APPLICATION_DATA,
                                   &client->client_app_keys);
  return r < 0 ? -1 : (int)ku_len + r;
}

/**
 * Internal: process the post-handshake messages of one decrypted handshake
 * record (RFC 8446 Section 4.6), for either endpoint.
 *
 * Every message is processed; each must be complete within the record (no
 * cross-record reassembly after the handshake). KeyUpdate bodies must be
 * exactly 1 byte and, since a key change follows, KeyUpdate must end the
 * record (RFC 8446 Section 5.1). NewSessionTicket is ignored (client only).
 * Anything else is an unexpected_message.
 *
 * Returns 0 on success, -1 on error (the connection must be failed).
 */
FIO_SFUNC int fio___tls13_post_handshake(const uint8_t *msg,
                                         size_t len,
                                         int is_client,
                                         uint8_t *peer_traffic_secret,
                                         fio_tls13_record_keys_s *peer_keys,
                                         uint8_t *key_update_pending,
                                         int use_sha384,
                                         size_t key_len,
                                         fio_tls13_cipher_type_e cipher_type) {
  while (len) { /* an empty record is ignored (harmless, lenient) */
    if (len < 4)
      return -1;
    size_t body_len =
        ((size_t)msg[1] << 16) | ((size_t)msg[2] << 8) | (size_t)msg[3];
    if (body_len > len - 4)
      return -1; /* truncated / fragmented message */
    switch (msg[0]) {
    case FIO_TLS13_HS_KEY_UPDATE:
      if (body_len != 1 || len != 5)
        return -1; /* bad length, or data after a key change */
      if (fio_tls13_process_key_update(peer_traffic_secret,
                                       peer_keys,
                                       msg + 4,
                                       1,
                                       key_update_pending,
                                       use_sha384,
                                       key_len,
                                       cipher_type) != 0) {
        FIO_LOG_DEBUG2("TLS 1.3: KeyUpdate processing failed");
        return -1;
      }
      break;
    case FIO_TLS13_HS_NEW_SESSION_TICKET:
      if (!is_client)
        return -1;
      FIO_LOG_DEBUG2("TLS 1.3 Client: Received NewSessionTicket (ignored)");
      break;
    default:
      FIO_LOG_DEBUG2("TLS 1.3: unexpected post-handshake message %d",
                     (int)msg[0]);
      return -1;
    }
    msg += 4 + body_len;
    len -= 4 + body_len;
  }
  return 0;
}

SFUNC int fio_tls13_client_decrypt(fio_tls13_client_s *client,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len) {
  if (!client || !out || !ciphertext)
    return -1;

  if (client->state != FIO_TLS13_STATE_CONNECTED)
    return -1;

  fio_tls13_content_type_e content_type;
  int dec_len = fio_tls13_record_decrypt(out,
                                         out_capacity,
                                         &content_type,
                                         ciphertext,
                                         ciphertext_len,
                                         &client->server_app_keys);

  if (dec_len < 0)
    return -1;

  /* Handle post-handshake messages (e.g., NewSessionTicket, KeyUpdate)
   * Per RFC 8446 Section 4.6, these are encrypted with application
   * traffic keys but have handshake content type. */
  if (content_type == FIO_TLS13_CONTENT_HANDSHAKE) {
    if (fio___tls13_post_handshake(out,
                                   (size_t)dec_len,
                                   1,
                                   client->server_app_traffic_secret,
                                   &client->server_app_keys,
                                   &client->key_update_pending,
                                   client->use_sha384,
                                   fio___tls13_key_len(client),
                                   fio___tls13_cipher_type(client)))
      return -1;
    return 0; /* no app data, try next record */
  }

  /* Handle alerts */
  if (content_type == FIO_TLS13_CONTENT_ALERT) {
    if (dec_len >= 2) {
      FIO_LOG_DEBUG2("TLS 1.3: Received alert: level=%d, desc=%d",
                     out[0],
                     out[1]);
      if (!out[1]) {
        client->peer_closed = 1;
        return 0;
      }
    }
    return -1;
  }

  /* Only return application data */
  if (content_type != FIO_TLS13_CONTENT_APPLICATION_DATA)
    return -1;

  return dec_len;
}

/* *****************************************************************************




                        TLS 1.3 Server Handshake State Machine
                              (RFC 8446 Section 4)




***************************************************************************** */

/* *****************************************************************************
TLS 1.3 Server State Machine
***************************************************************************** */

/** TLS 1.3 Server Handshake States (RFC 8446 Section 2) */
typedef enum {
  FIO_TLS13_SERVER_STATE_START = 0,    /* Initial state, waiting for CH */
  FIO_TLS13_SERVER_STATE_RECVD_CH,     /* Received ClientHello, parsing */
  FIO_TLS13_SERVER_STATE_NEGOTIATED,   /* Negotiated params, building SH */
  FIO_TLS13_SERVER_STATE_WAIT_FLIGHT2, /* Sent SH..Fin, waiting for client */
  FIO_TLS13_SERVER_STATE_WAIT_CLIENT_CERT, /* Waiting for client Certificate */
  FIO_TLS13_SERVER_STATE_WAIT_CERT_VERIFY, /* Waiting for client CertVerify */
  FIO_TLS13_SERVER_STATE_WAIT_FINISHED,    /* Waiting for client Finished */
  FIO_TLS13_SERVER_STATE_CONNECTED,        /* Handshake complete */
  FIO_TLS13_SERVER_STATE_ERROR,            /* Error state */
} fio_tls13_server_state_e;

/** Parsed ClientHello message */
typedef struct {
  fio_ubuf_info_s server_name;      /* SNI hostname (view into data) */
  int server_name_invalid;          /* SNI host_name > 255 bytes or has NUL */
  fio_buf_info_s alpn_protocols[8]; /* ALPN protocol names (views) */
  size_t cipher_suite_count;        /* Number of cipher suites */
  size_t supported_group_count;     /* Number of groups */
  size_t algo_count;                /* Number of signature algorithms */
  size_t key_share_len;             /* Total key share data length */
  size_t key_share_count;           /* Number of key shares */
  size_t alpn_protocol_count;       /* Number of ALPN protocols */
  int has_supported_versions;       /* 1 if TLS 1.3 supported */
  uint16_t cipher_suites[16];       /* Offered cipher suites */
  uint16_t supported_groups[8];     /* Offered key exchange groups */
  uint16_t algos[16];               /* Offered schemes we support (<= 16) */
  uint16_t key_share_groups[4];     /* Groups for key shares */
  uint16_t key_share_offsets[4];    /* Offsets into key_shares */
  uint16_t key_share_lens[4];       /* Lengths of each key share */
  uint8_t legacy_session_id_len;    /* Length of legacy session ID */
  uint8_t random[32];               /* Client random */
  uint8_t legacy_session_id[32];    /* Legacy session ID (for middlebox) */
  uint8_t key_shares[2560]; /* Key share data (1216*2 + margin for hybrid) */
} fio___tls13_client_hello_s;

/** TLS 1.3 Server Context */
typedef struct fio_tls13_server_s {
  /* State */
  fio_tls13_server_state_e state;

  /* Negotiated parameters */
  uint16_t cipher_suite;    /* Selected cipher suite */
  uint16_t key_share_group; /* Selected key exchange group */
  uint16_t signature_algo;  /* Selected signature algorithm */
  int use_sha384;           /* 0 = SHA-256, 1 = SHA-384 */

  /* Key material */
  uint8_t server_random[32];
  uint8_t x25519_private_key[32];
  uint8_t x25519_public_key[32];
  uint8_t
      hybrid_ciphertext[1120]; /* X25519MLKEM768 ciphertext for ServerHello */
  uint8_t shared_secret[64];   /* ECDHE shared secret (32 for X25519, 64 for
                                  hybrid) */
  size_t shared_secret_len;    /* 32 for X25519/P-256, 64 for X25519MLKEM768 */

  /* Secrets (derived during handshake) - up to SHA-384 size */
  uint8_t early_secret[48];
  uint8_t handshake_secret[48];
  uint8_t master_secret[48];
  uint8_t client_handshake_traffic_secret[48];
  uint8_t server_handshake_traffic_secret[48];
  uint8_t client_app_traffic_secret[48];
  uint8_t server_app_traffic_secret[48];

  /* Traffic keys */
  fio_tls13_record_keys_s client_handshake_keys;
  fio_tls13_record_keys_s server_handshake_keys;
  fio_tls13_record_keys_s client_app_keys;
  fio_tls13_record_keys_s server_app_keys;

  /* Transcript hash (running hash of all handshake messages) */
  fio_sha256_s transcript_sha256; /* For SHA-256 cipher suites */
  fio_sha512_s transcript_sha384; /* For SHA-384 cipher suites */

  /* Server credentials (not owned) */
  struct {
    const fio_ubuf_info_s *chain; /* Certificate chain views */
    size_t chain_count;           /* Number of certificates */
    fio_ubuf_info_s private_key;  /* Private key (Ed25519, P-256, or RSA) */
    uint16_t signature_algo;      /* Signing algorithm (signature scheme) */
    uint8_t public_key[65];       /* P-256 public key (0x04 || x || y) */
  } credentials;

  /* Optional certificate selection (SNI), see fio_tls13_server_on_hello */
  int (*on_hello)(struct fio_tls13_server_s *server,
                  const char *sni,
                  size_t sni_len,
                  void *udata);
  void *on_hello_udata;

  /* Client info (from ClientHello) */
  size_t peer_sni_len;           /* SNI length */
  char peer_sni[256];            /* Client's SNI hostname */
  uint8_t legacy_session_id_len; /* Length of legacy session ID */
  uint8_t legacy_session_id[32]; /* Client's legacy session ID (to echo) */

  /* ALPN (Application-Layer Protocol Negotiation) */
  struct {
    const fio_buf_info_s *list; /* Server's supported ALPN protocols */
    size_t list_count;          /* Number of supported protocols */
    size_t selected_len;        /* Selected ALPN protocol length */
    size_t supported_len;       /* Length of supported protocols string */
    char selected[256];         /* Selected ALPN protocol name */
    char supported[256];        /* Server's supported protocols (comma-sep) */
  } alpn;

  /* Error info and authenticated peer shutdown state. */
  uint8_t alert_level;
  uint8_t alert_description;
  uint8_t peer_closed; /* received an authenticated close_notify */

  /* Client Certificate Authentication (RFC 8446 Section 4.3.2, 4.4.2, 4.4.3) */
  struct {
    fio___tls13_cert_chain_s chain; /* Client's chain (views + owned buf) */
    void *trust_store;              /* fio_x509_trust_store_s* or NULL */
    size_t context_len;             /* CertRequest context length */
    uint8_t require;                /* 0=none, 1=optional, 2=required */
    uint8_t received;               /* 1 if client sent Certificate */
    uint8_t verified;               /* 1 if client cert verified */
    uint8_t context[32];            /* Random context for CertRequest */
  } peer_auth;

  /* Partial handshake message spanning records (RFC 8446 Section 5.1) */
  fio___tls13_hs_buf_s hs_buf;

  /* Internal flags */
  uint8_t encrypted_read;     /* 1 if reading encrypted records */
  uint8_t encrypted_write;    /* 1 if writing encrypted records */
  uint8_t key_update_pending; /* 1 if KeyUpdate response needed (RFC 8446 4.6.3)
                               */
} fio_tls13_server_s;

/* *****************************************************************************
TLS 1.3 Server API
***************************************************************************** */

/**
 * Initialize server context.
 *
 * @param server Server context to initialize
 */
SFUNC void fio_tls13_server_init(fio_tls13_server_s *server);

/**
 * Clean up server context (zeroes secrets).
 *
 * @param server Server context to destroy
 */
SFUNC void fio_tls13_server_destroy(fio_tls13_server_s *server);

/**
 * Set certificate chain for server authentication.
 *
 * The chain array and the certificate data it points to must remain valid
 * for the lifetime of the server context (views are stored, not copied).
 *
 * @param server Server context
 * @param chain  Array of DER-encoded certificate views
 * @param count  Number of certificates (first is end-entity)
 */
SFUNC void fio_tls13_server_set_cert_chain(fio_tls13_server_s *server,
                                           const fio_ubuf_info_s *chain,
                                           size_t count);

/**
 * Set private key for server authentication.
 *
 * `algo` names the key type; the CertificateVerify scheme is chosen per
 * handshake from the client's `signature_algorithms`: EC, Ed25519 and
 * ML-DSA-44 keys have one scheme each, RSA keys sign RSA-PSS (rsae) with
 * SHA-256 or SHA-384 (`algo`'s hash preferred). A client accepting none fails
 * the handshake.
 *
 * @param server Server context
 * @param key    Private key data (Ed25519: 32 byte seed, P-256: 32 byte
 *               scalar, P-384: 48 byte scalar, RSA: length-prefixed
 *               `[n_len:4][n][d_len:4][d]`, optionally followed by
 *               `e, p, q, dP, dQ, qInv` in the same form, ML-DSA-44: 2560
 *               byte expanded secret key)
 * @param algo   Signature scheme (FIO_TLS13_SIGNATURE_ED25519,
 *               FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256,
 *               FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384,
 *               FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256 / _SHA384,
 *               FIO_TLS13_SIGNATURE_MLDSA44 with FIO_MLDSA)
 */
SFUNC void fio_tls13_server_set_private_key(fio_tls13_server_s *server,
                                            fio_ubuf_info_s key,
                                            fio_tls13_signature_algo_e algo);

/**
 * Sets a callback for selecting the server's credentials (e.g., by SNI).
 *
 * `on_hello` runs once per handshake, after the ClientHello is parsed and
 * before signature algorithm selection, with the client's SNI host name
 * (`sni` is NULL and `sni_len` 0 when absent). It may call
 * `fio_tls13_server_set_cert_chain` / `fio_tls13_server_set_private_key` (and
 * set `credentials.public_key` for P-256). A non-zero return aborts the
 * handshake with a `handshake_failure` alert.
 *
 * ClientHello SNI host names longer than 255 bytes or containing a NUL byte
 * always abort the handshake with an `unrecognized_name` alert.
 */
SFUNC void fio_tls13_server_on_hello(fio_tls13_server_s *server,
                                     int (*on_hello)(fio_tls13_server_s *server,
                                                     const char *sni,
                                                     size_t sni_len,
                                                     void *udata),
                                     void *udata);

/**
 * Set a trust store for client certificate verification.
 *
 * The trust_store pointer should point to a valid fio_x509_trust_store_s
 * structure. This is only used when client certificate authentication is
 * required.
 *
 * @param server      Server context
 * @param trust_store Trust store for client cert chain verification, or NULL
 */
FIO_IFUNC void fio_tls13_server_set_trust_store(fio_tls13_server_s *server,
                                                void *trust_store);

/**
 * Process incoming TLS record(s).
 *
 * May generate response data in out buffer.
 *
 * @param server       Server context
 * @param in           Input buffer containing TLS record(s)
 * @param in_len       Length of input data
 * @param out          Output buffer for response
 * @param out_capacity Capacity of output buffer
 * @param out_len      Output: response length (0 if no response needed)
 * @return Number of bytes consumed, or -1 on error
 */
SFUNC int fio_tls13_server_process(fio_tls13_server_s *server,
                                   const uint8_t *in,
                                   size_t in_len,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   size_t *out_len);

/**
 * Encrypt application data for sending.
 *
 * If the peer requested a KeyUpdate, the KeyUpdate response record is written
 * first (RFC 8446 4.6.3) and the returned length covers both records.
 *
 * @param server       Server context
 * @param out          Output buffer for encrypted record
 * @param out_capacity Capacity of output buffer
 * @param plaintext    Plaintext data to encrypt
 * @param plaintext_len Length of plaintext
 * @return Encrypted record length, or -1 on error
 */
SFUNC int fio_tls13_server_encrypt(fio_tls13_server_s *server,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len);

/**
 * Decrypt received application data.
 *
 * @param server         Server context
 * @param out            Output buffer for decrypted data
 * @param out_capacity   Capacity of output buffer
 * @param ciphertext     Encrypted record (including header)
 * @param ciphertext_len Length of encrypted record
 * @return Plaintext length, or -1 on error
 */
SFUNC int fio_tls13_server_decrypt(fio_tls13_server_s *server,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len);

/**
 * Check if handshake is complete.
 */
FIO_IFUNC int fio_tls13_server_is_connected(fio_tls13_server_s *server) {
  return server && server->state == FIO_TLS13_SERVER_STATE_CONNECTED;
}

/**
 * Check if in error state.
 */
FIO_IFUNC int fio_tls13_server_is_error(fio_tls13_server_s *server) {
  return server && server->state == FIO_TLS13_SERVER_STATE_ERROR;
}

/**
 * Get current state name (for debugging).
 */
FIO_IFUNC const char *fio_tls13_server_state_name(fio_tls13_server_s *server) {
  if (!server)
    return "NULL";
  switch (server->state) {
  case FIO_TLS13_SERVER_STATE_START: return "START";
  case FIO_TLS13_SERVER_STATE_RECVD_CH: return "RECVD_CH";
  case FIO_TLS13_SERVER_STATE_NEGOTIATED: return "NEGOTIATED";
  case FIO_TLS13_SERVER_STATE_WAIT_FLIGHT2: return "WAIT_FLIGHT2";
  case FIO_TLS13_SERVER_STATE_WAIT_CLIENT_CERT: return "WAIT_CLIENT_CERT";
  case FIO_TLS13_SERVER_STATE_WAIT_CERT_VERIFY: return "WAIT_CERT_VERIFY";
  case FIO_TLS13_SERVER_STATE_WAIT_FINISHED: return "WAIT_FINISHED";
  case FIO_TLS13_SERVER_STATE_CONNECTED: return "CONNECTED";
  case FIO_TLS13_SERVER_STATE_ERROR: return "ERROR";
  default: return "UNKNOWN";
  }
}

/**
 * Get client's SNI hostname.
 */
FIO_IFUNC const char *fio_tls13_server_get_sni(fio_tls13_server_s *server) {
  return (server && server->peer_sni_len > 0) ? server->peer_sni : NULL;
}

/**
 * Set ALPN protocols for server (comma-separated list).
 *
 * Server will select first matching protocol from client's offer.
 * Example: "h2,http/1.1" prefers HTTP/2, falls back to HTTP/1.1
 *
 * @param server    Server context
 * @param protocols Comma-separated list of protocols (e.g., "h2,http/1.1")
 */
FIO_IFUNC void fio_tls13_server_alpn_set(fio_tls13_server_s *server,
                                         const char *protocols) {
  if (!server)
    return;
  if (!protocols || !protocols[0]) {
    server->alpn.supported[0] = '\0';
    server->alpn.supported_len = 0;
    return;
  }
  size_t len = 0;
  while (protocols[len] && len < sizeof(server->alpn.supported) - 1)
    ++len;
  FIO_MEMCPY(server->alpn.supported, protocols, len);
  server->alpn.supported[len] = '\0';
  server->alpn.supported_len = len;
}

/**
 * Get negotiated ALPN protocol after handshake.
 *
 * @param server Server context
 * @return Selected protocol string, or NULL if none negotiated
 */
FIO_IFUNC const char *fio_tls13_server_alpn_get(fio_tls13_server_s *server) {
  if (!server || server->alpn.selected_len == 0)
    return NULL;
  return server->alpn.selected;
}

/**
 * Require client certificate authentication (mutual TLS / mTLS).
 *
 * When enabled, the server will send CertificateRequest after
 * EncryptedExtensions, and expect the client to send Certificate
 * and CertificateVerify messages.
 *
 * @param server Server context
 * @param mode   0=none (default), 1=optional, 2=required
 */
FIO_IFUNC void fio_tls13_server_require_client_cert(fio_tls13_server_s *server,
                                                    int mode) {
  if (!server)
    return;
  server->peer_auth.require = (uint8_t)(mode & 0x03);
}

/**
 * Set a trust store for client certificate verification.
 */
FIO_IFUNC void fio_tls13_server_set_trust_store(fio_tls13_server_s *server,
                                                void *trust_store) {
  if (!server)
    return;
  server->peer_auth.trust_store = trust_store;
}

/**
 * Check if client provided a certificate.
 *
 * @param server Server context
 * @return 1 if client sent a certificate, 0 otherwise
 */
FIO_IFUNC int fio_tls13_server_client_cert_received(
    fio_tls13_server_s *server) {
  return server ? server->peer_auth.received : 0;
}

/**
 * Check if client certificate was verified successfully.
 *
 * @param server Server context
 * @return 1 if client certificate was verified, 0 otherwise
 */
FIO_IFUNC int fio_tls13_server_client_cert_verified(
    fio_tls13_server_s *server) {
  return server ? server->peer_auth.verified : 0;
}

/**
 * Get client's certificate (first in chain).
 *
 * @param server Server context
 * @return Certificate view (empty buffer if none)
 */
FIO_IFUNC fio_ubuf_info_s
fio_tls13_server_get_client_cert(fio_tls13_server_s *server) {
  if (!server || server->peer_auth.chain.count == 0)
    return (fio_ubuf_info_s){0};
  return server->peer_auth.chain.certs[0];
}

/* *****************************************************************************
TLS 1.3 Server Implementation - Internal Helpers
***************************************************************************** */

/* Internal: Update transcript hash with handshake message */
FIO_SFUNC void fio___tls13_server_transcript_update(fio_tls13_server_s *server,
                                                    const uint8_t *data,
                                                    size_t len) {
  if (server->use_sha384)
    fio_sha384_consume(&server->transcript_sha384, data, len);
  else
    fio_sha256_consume(&server->transcript_sha256, data, len);
}

/* Internal: Get current transcript hash (non-destructive copy) */
FIO_SFUNC void fio___tls13_server_transcript_hash(fio_tls13_server_s *server,
                                                  uint8_t *out) {
  if (server->use_sha384) {
    fio_sha512_s copy = server->transcript_sha384;
    fio_u512 h = fio_sha384_finalize(&copy);
    FIO_MEMCPY(out, h.u8, 48);
  } else {
    fio_sha256_s copy = server->transcript_sha256;
    fio_u256 h = fio_sha256_finalize(&copy);
    fio_memcpy32(out, h.u8);
  }
}

/* Internal: Get hash length for current cipher suite */
FIO_SFUNC size_t fio___tls13_server_hash_len(fio_tls13_server_s *server) {
  return server->use_sha384 ? 48 : 32;
}

/* Internal: Get key length for current cipher suite */
FIO_SFUNC size_t fio___tls13_server_key_len(fio_tls13_server_s *server) {
  switch (server->cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256: return 16;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384: return 32;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256: return 32;
  default: return 16;
  }
}

/* Internal: Get cipher type for current cipher suite */
FIO_SFUNC fio_tls13_cipher_type_e
fio___tls13_server_cipher_type(fio_tls13_server_s *server) {
  switch (server->cipher_suite) {
  case FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256:
    return FIO_TLS13_CIPHER_AES_128_GCM;
  case FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384:
    return FIO_TLS13_CIPHER_AES_256_GCM;
  case FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256:
    return FIO_TLS13_CIPHER_CHACHA20_POLY1305;
  default: return FIO_TLS13_CIPHER_AES_128_GCM;
  }
}

/* Internal: Set error state with alert */
FIO_SFUNC void fio___tls13_server_set_error(fio_tls13_server_s *server,
                                            uint8_t alert_level,
                                            uint8_t alert_description) {
  server->state = FIO_TLS13_SERVER_STATE_ERROR;
  server->alert_level = alert_level;
  server->alert_description = alert_description;
}

/* *****************************************************************************
TLS 1.3 Server Implementation - ClientHello Parsing
***************************************************************************** */

/* Internal: Parse ClientHello extensions */
FIO_SFUNC int fio___tls13_parse_ch_extensions(fio___tls13_client_hello_s *ch,
                                              const uint8_t *data,
                                              size_t data_len) {
  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  while (p + 4 <= end) {
    uint16_t ext_type = fio___tls13_read_u16(p);
    p += 2;
    uint16_t ext_len = fio___tls13_read_u16(p);
    p += 2;

    if (p + ext_len > end)
      return -1;

    const uint8_t *ext_data = p;
    p += ext_len;

    switch (ext_type) {
    case FIO_TLS13_EXT_SERVER_NAME: {
      /* SNI extension */
      if (ext_len < 5)
        break;
      uint16_t list_len = fio___tls13_read_u16(ext_data);
      if (list_len + 2 > ext_len)
        break;
      const uint8_t *list = ext_data + 2;
      const uint8_t *list_end = list + list_len;
      while (list + 3 <= list_end) {
        uint8_t name_type = list[0];
        uint16_t name_len = fio___tls13_read_u16(list + 1);
        list += 3;
        if (list + name_len > list_end)
          break;
        if (name_type == 0) { /* host_name */
          ch->server_name.buf = (unsigned char *)list;
          ch->server_name.len = name_len;
          /* RFC 6066: DNS host names (<= 255 bytes, never a NUL byte) */
          ch->server_name_invalid =
              (name_len > 255 || FIO_MEMCHR(list, 0, name_len) != NULL);
          break;
        }
        list += name_len;
      }
      break;
    }

    case FIO_TLS13_EXT_SUPPORTED_GROUPS: {
      /* Supported groups extension */
      if (ext_len < 2)
        break;
      uint16_t groups_len = fio___tls13_read_u16(ext_data);
      if (groups_len + 2 > ext_len || groups_len % 2 != 0)
        break;
      const uint8_t *groups = ext_data + 2;
      size_t count = groups_len / 2;
      if (count > 8)
        count = 8;
      for (size_t i = 0; i < count; ++i)
        ch->supported_groups[i] = fio___tls13_read_u16(groups + i * 2);
      ch->supported_group_count = count;
      break;
    }

    case FIO_TLS13_EXT_SIGNATURE_ALGORITHMS: {
      /* Signature algorithms extension */
      if (ext_len < 2)
        break;
      uint16_t algos_len = fio___tls13_read_u16(ext_data);
      if (algos_len + 2 > ext_len || algos_len % 2 != 0)
        break;
      const uint8_t *algos = ext_data + 2;
      size_t count = 0;
      /* keep the first 16 schemes we support (peer lists can be longer) */
      for (size_t i = 0; i < (size_t)(algos_len / 2) && count < 16; ++i) {
        uint16_t scheme = fio___tls13_read_u16(algos + i * 2);
        if (fio___tls13_sig_algo_known(scheme))
          ch->algos[count++] = scheme;
      }
      ch->algo_count = count;
      break;
    }

    case FIO_TLS13_EXT_SUPPORTED_VERSIONS: {
      /* Supported versions extension (client format) */
      if (ext_len < 1)
        break;
      uint8_t versions_len = ext_data[0];
      if (versions_len + 1 > ext_len || versions_len % 2 != 0)
        break;
      const uint8_t *versions = ext_data + 1;
      for (size_t i = 0; i < versions_len / 2; ++i) {
        uint16_t ver = fio___tls13_read_u16(versions + i * 2);
        if (ver == FIO_TLS13_VERSION_TLS13) {
          ch->has_supported_versions = 1;
          break;
        }
      }
      break;
    }

    case FIO_TLS13_EXT_KEY_SHARE: {
      /* Key share extension (client format) */
      if (ext_len < 2)
        break;
      uint16_t shares_len = fio___tls13_read_u16(ext_data);
      if (shares_len + 2 > ext_len)
        break;
      const uint8_t *shares = ext_data + 2;
      const uint8_t *shares_end = shares + shares_len;
      size_t offset = 0;
      while (shares + 4 <= shares_end && ch->key_share_count < 4) {
        uint16_t group = fio___tls13_read_u16(shares);
        uint16_t key_len = fio___tls13_read_u16(shares + 2);
        shares += 4;
        if (shares + key_len > shares_end)
          break;
        if (offset + key_len <= sizeof(ch->key_shares)) {
          ch->key_share_groups[ch->key_share_count] = group;
          ch->key_share_offsets[ch->key_share_count] = (uint16_t)offset;
          ch->key_share_lens[ch->key_share_count] = key_len;
          FIO_MEMCPY(ch->key_shares + offset, shares, key_len);
          offset += key_len;
          ++ch->key_share_count;
        }
        shares += key_len;
      }
      ch->key_share_len = offset;
      break;
    }

    case FIO_TLS13_EXT_ALPN: {
      /* ALPN extension (RFC 7301) */
      int count = fio___tls13_parse_alpn_extension(ext_data,
                                                   ext_len,
                                                   ch->alpn_protocols,
                                                   8);
      if (count > 0)
        ch->alpn_protocol_count = (size_t)count;
      break;
    }

    default:
      /* Ignore unknown extensions */
      break;
    }
  }

  return 0;
}

/* Internal: Parse ClientHello message */
FIO_SFUNC int fio___tls13_parse_client_hello(fio___tls13_client_hello_s *ch,
                                             const uint8_t *data,
                                             size_t data_len) {
  if (!ch || !data)
    return -1;

  FIO_MEMSET(ch, 0, sizeof(*ch));

  const uint8_t *p = data;
  const uint8_t *end = data + data_len;

  /* Minimum ClientHello: version(2) + random(32) + session_id_len(1) +
   * cipher_suites_len(2) + cipher_suite(2) + compression_len(1) +
   * compression(1) = 41 bytes */
  if (data_len < 41)
    return -1;

  /* Legacy version (should be 0x0303 for TLS 1.3) */
  uint16_t version = fio___tls13_read_u16(p);
  p += 2;
  if (version != FIO_TLS13_VERSION_TLS12)
    return -1;

  /* Random (32 bytes) */
  fio_memcpy32(ch->random, p);
  p += 32;

  /* Legacy session ID (must be echoed in ServerHello for middlebox compat) */
  uint8_t session_id_len = *p++;
  if (p + session_id_len > end || session_id_len > 32)
    return -1;
  ch->legacy_session_id_len = session_id_len;
  if (session_id_len > 0)
    FIO_MEMCPY(ch->legacy_session_id, p, session_id_len);
  p += session_id_len;

  /* Cipher suites */
  if (p + 2 > end)
    return -1;
  uint16_t cs_len = fio___tls13_read_u16(p);
  p += 2;
  if (p + cs_len > end || cs_len % 2 != 0)
    return -1;
  size_t cs_count = cs_len / 2;
  if (cs_count > 16)
    cs_count = 16;
  for (size_t i = 0; i < cs_count; ++i)
    ch->cipher_suites[i] = fio___tls13_read_u16(p + i * 2);
  ch->cipher_suite_count = cs_count;
  p += cs_len;

  /* Legacy compression methods */
  if (p + 1 > end)
    return -1;
  uint8_t comp_len = *p++;
  if (p + comp_len > end)
    return -1;
  p += comp_len;

  /* Extensions */
  if (p + 2 > end)
    return 0; /* No extensions, but valid */

  uint16_t ext_len = fio___tls13_read_u16(p);
  p += 2;
  if (p + ext_len > end)
    return -1;

  return fio___tls13_parse_ch_extensions(ch, p, ext_len);
}

/* *****************************************************************************
TLS 1.3 Server Implementation - Negotiation
***************************************************************************** */

/* Internal: Select cipher suite from client's offer */
FIO_SFUNC int fio___tls13_server_select_cipher(
    fio_tls13_server_s *server,
    const fio___tls13_client_hello_s *ch) {
  /* Server preference order */
  static const uint16_t preferred[] = {
      FIO_TLS13_CIPHER_SUITE_AES_128_GCM_SHA256,
      FIO_TLS13_CIPHER_SUITE_CHACHA20_POLY1305_SHA256,
      FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384,
  };

  for (size_t i = 0; i < sizeof(preferred) / sizeof(preferred[0]); ++i) {
    for (size_t j = 0; j < ch->cipher_suite_count; ++j) {
      if (ch->cipher_suites[j] == preferred[i]) {
        server->cipher_suite = preferred[i];
        server->use_sha384 =
            (preferred[i] == FIO_TLS13_CIPHER_SUITE_AES_256_GCM_SHA384);
        return 0;
      }
    }
  }

  return -1; /* No common cipher suite */
}

/* Internal: Select key share group from client's offer */
FIO_SFUNC int fio___tls13_server_select_key_share(
    fio_tls13_server_s *server,
    const fio___tls13_client_hello_s *ch,
    const uint8_t **client_key_share,
    size_t *client_key_share_len) {
  /* Prefer X25519MLKEM768 (post-quantum hybrid) if available */
#if defined(H___FIO_MLKEM___H)
  for (size_t i = 0; i < ch->key_share_count; ++i) {
    if (ch->key_share_groups[i] == FIO_TLS13_GROUP_X25519MLKEM768 &&
        ch->key_share_lens[i] == 1216) {
      server->key_share_group = FIO_TLS13_GROUP_X25519MLKEM768;
      *client_key_share = ch->key_shares + ch->key_share_offsets[i];
      *client_key_share_len = 1216;
      return 0;
    }
  }
#endif

  /* Fall back to X25519 (classical) */
  for (size_t i = 0; i < ch->key_share_count; ++i) {
    if (ch->key_share_groups[i] == FIO_TLS13_GROUP_X25519 &&
        ch->key_share_lens[i] == 32) {
      server->key_share_group = FIO_TLS13_GROUP_X25519;
      *client_key_share = ch->key_shares + ch->key_share_offsets[i];
      *client_key_share_len = 32;
      return 0;
    }
  }

  return -1; /* No supported key share */
}

/* Internal: Select the CertificateVerify scheme for the server's key type,
 * honouring the client's signature_algorithms. */
FIO_SFUNC int fio___tls13_server_select_signature(
    fio_tls13_server_s *server,
    const fio___tls13_client_hello_s *ch) {
  server->signature_algo =
      fio___tls13_sig_select(server->credentials.signature_algo,
                             ch->algos,
                             ch->algo_count);
  return server->signature_algo ? 0 : -1;
}

/* *****************************************************************************
TLS 1.3 Server Implementation - Message Building
***************************************************************************** */

/* Internal: Build ServerHello message */
FIO_SFUNC int fio___tls13_build_server_hello(fio_tls13_server_s *server,
                                             uint8_t *out,
                                             size_t out_capacity) {
  /* Check buffer capacity based on key share group:
   * - X25519MLKEM768 needs ~1200 bytes (1120 byte key share)
   * - X25519 needs ~100 bytes (32 byte key share) */
  size_t min_capacity =
      (server->key_share_group == FIO_TLS13_GROUP_X25519MLKEM768) ? 1280 : 256;
  if (out_capacity < min_capacity)
    return -1;

  uint8_t *p = out + 4; /* Skip handshake header */
  uint8_t *start = p;

  /* Legacy version: TLS 1.2 (0x0303) */
  fio___tls13_write_u16(p, FIO_TLS13_VERSION_TLS12);
  p += 2;

  /* Server random (32 bytes) */
  fio_memcpy32(p, server->server_random);
  p += 32;

  /* Legacy session ID (echo client's for middlebox compatibility) */
  *p++ = server->legacy_session_id_len;
  if (server->legacy_session_id_len > 0) {
    FIO_MEMCPY(p, server->legacy_session_id, server->legacy_session_id_len);
    p += server->legacy_session_id_len;
  }

  /* Cipher suite */
  fio___tls13_write_u16(p, server->cipher_suite);
  p += 2;

  /* Legacy compression method: null */
  *p++ = 0;

  /* Extensions */
  uint8_t *ext_len_ptr = p;
  p += 2;
  uint8_t *ext_start = p;

  /* supported_versions extension (required for TLS 1.3) */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_SUPPORTED_VERSIONS);
  p += 2;
  fio___tls13_write_u16(p, 2); /* Extension length */
  p += 2;
  fio___tls13_write_u16(p, FIO_TLS13_VERSION_TLS13);
  p += 2;

  /* key_share extension */
  fio___tls13_write_u16(p, FIO_TLS13_EXT_KEY_SHARE);
  p += 2;

  if (server->key_share_group == FIO_TLS13_GROUP_X25519MLKEM768) {
    /* X25519MLKEM768: 1120-byte ciphertext */
    fio___tls13_write_u16(p, 1124); /* group(2) + len(2) + ct(1120) */
    p += 2;
    fio___tls13_write_u16(p, FIO_TLS13_GROUP_X25519MLKEM768);
    p += 2;
    fio___tls13_write_u16(p, 1120); /* Ciphertext length */
    p += 2;
    FIO_MEMCPY(p, server->hybrid_ciphertext, 1120);
    p += 1120;
  } else {
    /* X25519: 32-byte public key */
    fio___tls13_write_u16(p, 36); /* group(2) + len(2) + key(32) */
    p += 2;
    fio___tls13_write_u16(p, server->key_share_group);
    p += 2;
    fio___tls13_write_u16(p, 32); /* X25519 key length */
    p += 2;
    fio_memcpy32(p, server->x25519_public_key);
    p += 32;
  }

  /* Write extensions length */
  fio___tls13_write_u16(ext_len_ptr, (uint16_t)(p - ext_start));

  /* Write handshake header */
  size_t body_len = (size_t)(p - start);
  fio_tls13_write_handshake_header(out, FIO_TLS13_HS_SERVER_HELLO, body_len);

  return (int)(4 + body_len);
}

/* Internal: Build EncryptedExtensions message */
FIO_SFUNC int fio___tls13_build_encrypted_extensions(fio_tls13_server_s *server,
                                                     uint8_t *out,
                                                     size_t out_capacity) {
  /* header(4) + extensions length(2) + ALPN extension (7 + name) */
  if (out_capacity < 6 + (server->alpn.selected_len > 0
                              ? 7 + (size_t)server->alpn.selected_len
                              : 0))
    return -1;

  uint8_t *p = out + 4; /* Skip handshake header */
  uint8_t *ext_len_ptr = p;
  p += 2; /* Skip extensions length */
  uint8_t *ext_start = p;

  /* ALPN extension if protocol was negotiated */
  if (server->alpn.selected_len > 0) {
    p += fio___tls13_build_alpn_response(p,
                                         server->alpn.selected,
                                         server->alpn.selected_len);
    FIO_LOG_DEBUG2("TLS 1.3 Server: Including ALPN in EE: %s",
                   server->alpn.selected);
  }

  /* Write extensions length */
  size_t ext_len = (size_t)(p - ext_start);
  fio___tls13_write_u16(ext_len_ptr, (uint16_t)ext_len);

  /* Write handshake header */
  size_t body_len = 2 + ext_len; /* ext_len(2) + extensions */
  fio_tls13_write_handshake_header(out,
                                   FIO_TLS13_HS_ENCRYPTED_EXTENSIONS,
                                   body_len);

  return (int)(4 + body_len);
}

/* Internal: Build Certificate message */
FIO_SFUNC int fio___tls13_build_certificate(fio_tls13_server_s *server,
                                            uint8_t *out,
                                            size_t out_capacity) {
  if (!server->credentials.chain || server->credentials.chain_count == 0)
    return -1;
  return fio___tls13_write_certificate(out,
                                       out_capacity,
                                       NULL,
                                       0,
                                       server->credentials.chain,
                                       server->credentials.chain_count);
}

/* Internal: Build CertificateVerify message (scheme selected per client) */
FIO_SFUNC int fio___tls13_build_certificate_verify(fio_tls13_server_s *server,
                                                   uint8_t *out,
                                                   size_t out_capacity) {
  uint8_t transcript_hash[FIO_TLS13_MAX_HASH_LEN];
  fio___tls13_server_transcript_hash(server, transcript_hash);
  return fio___tls13_write_certificate_verify(
      out,
      out_capacity,
      server->signature_algo,
      server->credentials.private_key,
      1,
      transcript_hash,
      fio___tls13_server_hash_len(server));
}

/* Internal: Build server Finished message */
FIO_SFUNC int fio___tls13_build_server_finished(fio_tls13_server_s *server,
                                                uint8_t *out,
                                                size_t out_capacity) {
  int use_sha384 = server->use_sha384;
  size_t hash_len = fio___tls13_server_hash_len(server);

  if (out_capacity < 4 + hash_len)
    return -1;

  /* Get transcript hash */
  uint8_t transcript_hash[48];
  fio___tls13_server_transcript_hash(server, transcript_hash);

  /* Derive finished key from server handshake traffic secret */
  uint8_t finished_key[48];
  if (fio_tls13_derive_finished_key(finished_key,
                                    server->server_handshake_traffic_secret,
                                    use_sha384))
    return -1;

  /* Compute verify_data */
  uint8_t verify_data[48];
  fio_tls13_compute_finished(verify_data,
                             finished_key,
                             transcript_hash,
                             use_sha384);

  /* Build Finished message */
  int len = fio_tls13_build_finished(out, out_capacity, verify_data, hash_len);

  /* Clear sensitive data */
  fio_secure_zero(finished_key, sizeof(finished_key));

  return len;
}

/* *****************************************************************************
TLS 1.3 Server Implementation - Key Derivation
***************************************************************************** */

/* Internal: Derive handshake keys after ServerHello */
FIO_SFUNC int fio___tls13_server_derive_handshake_keys(
    fio_tls13_server_s *server) {
  int use_sha384 = server->use_sha384;
  size_t hash_len = fio___tls13_server_hash_len(server);
  size_t key_len = fio___tls13_server_key_len(server);
  fio_tls13_cipher_type_e cipher_type = fio___tls13_server_cipher_type(server);

  /* Get transcript hash at ServerHello */
  uint8_t transcript_hash[48];
  fio___tls13_server_transcript_hash(server, transcript_hash);

  /* Derive early secret (no PSK) */
  int r =
      fio_tls13_derive_early_secret(server->early_secret, NULL, 0, use_sha384);

  /* Derive handshake secret
   * Note: shared_secret_len is 32 for X25519, 64 for X25519MLKEM768 */
  r |= fio_tls13_derive_handshake_secret(server->handshake_secret,
                                         server->early_secret,
                                         server->shared_secret,
                                         server->shared_secret_len,
                                         use_sha384);

  /* Derive client handshake traffic secret */
  r |= fio_tls13_derive_secret(server->client_handshake_traffic_secret,
                               server->handshake_secret,
                               hash_len,
                               "c hs traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive server handshake traffic secret */
  r |= fio_tls13_derive_secret(server->server_handshake_traffic_secret,
                               server->handshake_secret,
                               hash_len,
                               "s hs traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive client handshake keys */
  uint8_t key[32], iv[12];
  if (r ||
      fio_tls13_derive_traffic_keys(key,
                                    key_len,
                                    iv,
                                    server->client_handshake_traffic_secret,
                                    use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&server->client_handshake_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Derive server handshake keys */
  if (r ||
      fio_tls13_derive_traffic_keys(key,
                                    key_len,
                                    iv,
                                    server->server_handshake_traffic_secret,
                                    use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&server->server_handshake_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  return 0;

fail:
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  FIO_LOG_DEBUG2("TLS 1.3: key schedule derivation failed");
  return -1;
}

/* Internal: Derive application keys after server Finished */
FIO_SFUNC int fio___tls13_server_derive_app_keys(fio_tls13_server_s *server) {
  int use_sha384 = server->use_sha384;
  size_t hash_len = fio___tls13_server_hash_len(server);
  size_t key_len = fio___tls13_server_key_len(server);
  fio_tls13_cipher_type_e cipher_type = fio___tls13_server_cipher_type(server);

  /* Get transcript hash at server Finished */
  uint8_t transcript_hash[48];
  fio___tls13_server_transcript_hash(server, transcript_hash);

  /* Derive master secret */
  int r = fio_tls13_derive_master_secret(server->master_secret,
                                         server->handshake_secret,
                                         use_sha384);

  /* Derive client application traffic secret */
  r |= fio_tls13_derive_secret(server->client_app_traffic_secret,
                               server->master_secret,
                               hash_len,
                               "c ap traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive server application traffic secret */
  r |= fio_tls13_derive_secret(server->server_app_traffic_secret,
                               server->master_secret,
                               hash_len,
                               "s ap traffic",
                               12,
                               transcript_hash,
                               hash_len,
                               use_sha384);

  /* Derive client application keys */
  uint8_t key[32], iv[12];
  if (r || fio_tls13_derive_traffic_keys(key,
                                         key_len,
                                         iv,
                                         server->client_app_traffic_secret,
                                         use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&server->client_app_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Derive server application keys */
  if (r || fio_tls13_derive_traffic_keys(key,
                                         key_len,
                                         iv,
                                         server->server_app_traffic_secret,
                                         use_sha384))
    goto fail;
  fio_tls13_record_keys_init(&server->server_app_keys,
                             key,
                             (uint8_t)key_len,
                             iv,
                             cipher_type);

  /* Clear temporary key material */
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  return 0;

fail:
  fio_secure_zero(key, sizeof(key));
  fio_secure_zero(iv, sizeof(iv));
  FIO_LOG_DEBUG2("TLS 1.3: key schedule derivation failed");
  return -1;
}

/* *****************************************************************************
TLS 1.3 Server Implementation - Handshake Processing
***************************************************************************** */

/* Internal: Verify client Finished message */
FIO_SFUNC int fio___tls13_server_verify_client_finished(
    fio_tls13_server_s *server,
    const uint8_t *verify_data,
    size_t verify_data_len) {
  int use_sha384 = server->use_sha384;
  size_t hash_len = fio___tls13_server_hash_len(server);

  if (verify_data_len != hash_len)
    return -1;

  /* Get transcript hash (before Finished message) */
  uint8_t transcript_hash[48];
  fio___tls13_server_transcript_hash(server, transcript_hash);

  /* Derive finished key from client handshake traffic secret */
  uint8_t finished_key[48];
  if (fio_tls13_derive_finished_key(finished_key,
                                    server->client_handshake_traffic_secret,
                                    use_sha384))
    return -1;

  /* Compute expected verify_data */
  uint8_t expected[48];
  fio_tls13_compute_finished(expected,
                             finished_key,
                             transcript_hash,
                             use_sha384);

  /* Constant-time comparison */
  uint8_t diff = 0;
  for (size_t i = 0; i < hash_len; ++i)
    diff |= verify_data[i] ^ expected[i];

  /* Clear sensitive data */
  fio_secure_zero(finished_key, sizeof(finished_key));
  fio_secure_zero(expected, sizeof(expected));

  return diff ? -1 : 0;
}

/* Internal: Build the server's encrypted flight (EncryptedExtensions,
 * CertificateRequest, Certificate, CertificateVerify, Finished) into
 * `hs_msgs`, updating the transcript. Returns its length or -1 (error set). */
FIO_SFUNC int fio___tls13_server_build_flight(fio_tls13_server_s *server,
                                              uint8_t *hs_msgs,
                                              size_t cap) {
  size_t hs_msgs_len = 0;

  /* EncryptedExtensions */
  int ee_len = fio___tls13_build_encrypted_extensions(server,
                                                      hs_msgs + hs_msgs_len,
                                                      cap - hs_msgs_len);
  if (ee_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: EncryptedExtensions build failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_server_transcript_update(server,
                                       hs_msgs + hs_msgs_len,
                                       (size_t)ee_len);
  hs_msgs_len += (size_t)ee_len;

  /* CertificateRequest (if client auth is required/optional) */
  if (server->peer_auth.require > 0) {
    /* Generate random context for CertificateRequest */
    if (fio_rand_bytes_secure(server->peer_auth.context, 32))
      fio_rand_bytes(server->peer_auth.context, 32);
    server->peer_auth.context_len = 32;

    /* Signature algorithms we accept from clients (same list we offer) */
    const uint16_t *signature_algos = fio___tls13_sig_algos;
    size_t signature_algo_count = FIO___TLS13_SIG_ALGOS_COUNT;

    int cr_len = fio_tls13_build_certificate_request(
        hs_msgs + hs_msgs_len,
        cap - hs_msgs_len,
        FIO_UBUF_INFO2(server->peer_auth.context,
                       server->peer_auth.context_len),
        signature_algos,
        signature_algo_count);
    if (cr_len < 0) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: CertificateRequest build failed");
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    fio___tls13_server_transcript_update(server,
                                         hs_msgs + hs_msgs_len,
                                         (size_t)cr_len);
    hs_msgs_len += (size_t)cr_len;
    FIO_LOG_DEBUG2("TLS 1.3 Server: CertificateRequest sent (mode=%d)",
                   server->peer_auth.require);
  }

  /* Certificate */
  int cert_len = fio___tls13_build_certificate(server,
                                               hs_msgs + hs_msgs_len,
                                               cap - hs_msgs_len);
  if (cert_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: Certificate build failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_server_transcript_update(server,
                                       hs_msgs + hs_msgs_len,
                                       (size_t)cert_len);
  hs_msgs_len += (size_t)cert_len;

  /* CertificateVerify */
  int cv_len = fio___tls13_build_certificate_verify(server,
                                                    hs_msgs + hs_msgs_len,
                                                    cap - hs_msgs_len);
  if (cv_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: CertificateVerify build failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_server_transcript_update(server,
                                       hs_msgs + hs_msgs_len,
                                       (size_t)cv_len);
  hs_msgs_len += (size_t)cv_len;

  /* Server Finished */
  int fin_len = fio___tls13_build_server_finished(server,
                                                  hs_msgs + hs_msgs_len,
                                                  cap - hs_msgs_len);
  if (fin_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: Finished build failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_server_transcript_update(server,
                                       hs_msgs + hs_msgs_len,
                                       (size_t)fin_len);
  hs_msgs_len += (size_t)fin_len;

  return (int)hs_msgs_len;
}

/* Internal: Process ClientHello and generate server flight */
FIO_SFUNC int fio___tls13_server_process_client_hello(
    fio_tls13_server_s *server,
    const uint8_t *ch_msg,
    size_t ch_msg_len,
    uint8_t *out,
    size_t out_capacity,
    size_t *out_len) {
  /* Parse ClientHello */
  fio___tls13_client_hello_s ch;
  if (fio___tls13_parse_client_hello(&ch, ch_msg + 4, ch_msg_len - 4) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: ClientHello parse failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  FIO_LOG_DDEBUG("TLS 1.3 Server: ClientHello ciphers=%zu sigs=%zu keys=%zu",
                 ch.cipher_suite_count,
                 ch.algo_count,
                 ch.key_share_count);

  /* Verify TLS 1.3 is supported */
  if (!ch.has_supported_versions) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: client does not support TLS 1.3");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_PROTOCOL_VERSION);
    return -1;
  }

  /* Store SNI (malformed names are rejected, as OpenSSL does) */
  if (ch.server_name_invalid) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: malformed SNI host name");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNRECOGNIZED_NAME);
    return -1;
  }
  if (ch.server_name.buf && ch.server_name.len > 0) {
    size_t copy_len = ch.server_name.len;
    if (copy_len >= sizeof(server->peer_sni))
      copy_len = sizeof(server->peer_sni) - 1;
    FIO_MEMCPY(server->peer_sni, ch.server_name.buf, copy_len);
    server->peer_sni[copy_len] = '\0';
    server->peer_sni_len = copy_len;
  }

  /* Select credentials (e.g., certificate by SNI) */
  if (server->on_hello && server->on_hello(server,
                                           fio_tls13_server_get_sni(server),
                                           server->peer_sni_len,
                                           server->on_hello_udata)) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: credential selection failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* Store legacy session ID (must echo in ServerHello for middlebox compat) */
  server->legacy_session_id_len = ch.legacy_session_id_len;
  if (ch.legacy_session_id_len > 0) {
    FIO_MEMCPY(server->legacy_session_id,
               ch.legacy_session_id,
               ch.legacy_session_id_len);
  }

  /* ALPN negotiation (RFC 7301) */
  if (ch.alpn_protocol_count > 0 && server->alpn.supported_len > 0) {
    /* Client offered ALPN and server has supported protocols configured */
    if (fio___tls13_select_alpn(ch.alpn_protocols,
                                ch.alpn_protocol_count,
                                server->alpn.supported,
                                server->alpn.selected,
                                &server->alpn.selected_len,
                                sizeof(server->alpn.selected)) == 0) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: ALPN selected: %s",
                     server->alpn.selected);
    } else {
      /* No matching protocol - RFC 7301 says server SHOULD send alert */
      FIO_LOG_DEBUG2("TLS 1.3 Server: ALPN no match, client offered %zu protos",
                     ch.alpn_protocol_count);
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_NO_APPLICATION_PROTOCOL);
      return -1;
    }
  } else if (ch.alpn_protocol_count > 0) {
    /* Client offered ALPN but server has no protocols configured - ignore */
    FIO_LOG_DDEBUG(
        "TLS 1.3 Server: client offered ALPN but server unconfigured");
  }

  /* Select cipher suite */
  if (fio___tls13_server_select_cipher(server, &ch) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: no common cipher suite");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* Select key share */
  const uint8_t *client_key_share;
  size_t client_key_share_len;
  if (fio___tls13_server_select_key_share(server,
                                          &ch,
                                          &client_key_share,
                                          &client_key_share_len) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: no common key share group");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* Select signature algorithm */
  if (fio___tls13_server_select_signature(server, &ch) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: sig algorithm mismatch (key=0x%04x)",
                   server->credentials.signature_algo);
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_HANDSHAKE_FAILURE);
    return -1;
  }

  /* Generate server random */
  if (fio_rand_bytes_secure(server->server_random, 32))
    fio_rand_bytes(server->server_random, 32);

  /* Compute shared secret based on selected key share group */
  if (server->key_share_group == FIO_TLS13_GROUP_X25519MLKEM768) {
#if defined(H___FIO_MLKEM___H)
    /* X25519MLKEM768: Encapsulate to client's public key (IETF, ML-KEM first)
     * client_key_share is 1216 bytes: ML-KEM-768_ek[1184] || X25519_pk[32]
     * Server generates ciphertext (1120 bytes) and shared secret (64 bytes) */
    if (fio_x25519mlkem768_encaps(server->hybrid_ciphertext,
                                  server->shared_secret,
                                  client_key_share) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: X25519MLKEM768 encapsulation failed");
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    server->shared_secret_len = 64;
    FIO_LOG_DEBUG2("TLS 1.3 Server: X25519MLKEM768 hybrid key exchange");
#else
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
#endif
  } else {
    /* X25519: Generate keypair and compute shared secret */
    fio_x25519_keypair(server->x25519_private_key, server->x25519_public_key);
    if (fio_x25519_shared_secret(server->shared_secret,
                                 server->x25519_private_key,
                                 client_key_share) != 0) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: ECDHE shared secret failed");
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
      return -1;
    }
    server->shared_secret_len = 32;
  }

  /* Update transcript with ClientHello */
  fio___tls13_server_transcript_update(server, ch_msg, ch_msg_len);

  /* Build ServerHello (needs 1280+ bytes for X25519MLKEM768) */
  uint8_t sh_msg[FIO___TLS13_SERVER_HELLO_MAX];
  int sh_len = fio___tls13_build_server_hello(server, sh_msg, sizeof(sh_msg));
  if (sh_len < 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: ServerHello build failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }

  /* Update transcript with ServerHello */
  fio___tls13_server_transcript_update(server, sh_msg, (size_t)sh_len);

  /* Derive handshake keys */
  if (fio___tls13_server_derive_handshake_keys(server) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: handshake key derivation failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }

  /* Build output: ServerHello record + CCS + encrypted handshake records */
  size_t offset = 0;

  /* ServerHello record (plaintext) and CCS */
  if (5 + (size_t)sh_len + 6 > out_capacity) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: output buffer too small (%zu bytes)",
                   out_capacity);
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_INTERNAL_ERROR);
    return -1;
  }
  fio___tls13_write_record_header(out + offset,
                                  FIO_TLS13_CONTENT_HANDSHAKE,
                                  (uint16_t)sh_len);
  offset += 5;
  FIO_MEMCPY(out + offset, sh_msg, (size_t)sh_len);
  offset += (size_t)sh_len;

  /* Change Cipher Spec (for middlebox compatibility, RFC 8446 Section 5) */
  out[offset++] = FIO_TLS13_CONTENT_CHANGE_CIPHER_SPEC;
  out[offset++] = 0x03;
  out[offset++] = 0x03; /* Legacy version TLS 1.2 */
  out[offset++] = 0x00;
  out[offset++] = 0x01; /* Length: 1 byte */
  out[offset++] = 0x01; /* CCS message: 1 */

  {
    /* Encrypted handshake messages, sized from the certificate chain */
    uint8_t stack[FIO___TLS13_FLIGHT_STACK];
    size_t cap = fio___tls13_flight_plain_cap(server->credentials.chain,
                                              server->credentials.chain_count);
    uint8_t *hs_msgs = fio___tls13_flight_new(stack, cap);
    int hs_len = -1, enc_len = -1;
    if (!hs_msgs) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: flight allocation failed");
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    hs_len = fio___tls13_server_build_flight(server, hs_msgs, cap);
    if (hs_len >= 0) {
      /* Derive application keys (after server Finished is in transcript) */
      if (fio___tls13_server_derive_app_keys(server) != 0) {
        FIO_LOG_DEBUG2("TLS 1.3 Server: app key derivation failed");
        fio___tls13_server_set_error(server,
                                     FIO_TLS13_ALERT_LEVEL_FATAL,
                                     FIO_TLS13_ALERT_INTERNAL_ERROR);
      } else {
        enc_len = fio___tls13_encrypt_flight(out + offset,
                                             out_capacity - offset,
                                             hs_msgs,
                                             (size_t)hs_len,
                                             &server->server_handshake_keys);
        if (enc_len < 0) {
          FIO_LOG_DEBUG2("TLS 1.3 Server: handshake encryption failed "
                         "(flight %d bytes, output capacity %zu)",
                         hs_len,
                         out_capacity);
          fio___tls13_server_set_error(server,
                                       FIO_TLS13_ALERT_LEVEL_FATAL,
                                       FIO_TLS13_ALERT_INTERNAL_ERROR);
        }
      }
    }
    fio___tls13_flight_free(hs_msgs,
                            stack,
                            cap,
                            hs_len > 0 ? (size_t)hs_len : 0);
    if (enc_len < 0)
      return -1;
    offset += (size_t)enc_len;
  }

  *out_len = offset;
  server->encrypted_read = 1;
  server->encrypted_write = 1;

  /* If client auth is enabled, wait for Certificate first */
  if (server->peer_auth.require > 0)
    server->state = FIO_TLS13_SERVER_STATE_WAIT_CLIENT_CERT;
  else
    server->state = FIO_TLS13_SERVER_STATE_WAIT_FINISHED;

  return 0;
}

/* Internal: Process client Certificate message (RFC 8446 Section 4.4.2) */
FIO_SFUNC int fio___tls13_server_process_client_certificate(
    fio_tls13_server_s *server,
    const uint8_t *cert_msg,
    size_t cert_msg_len) {
  /* Parse handshake header */
  fio_tls13_handshake_type_e msg_type;
  size_t body_len;
  const uint8_t *body = fio_tls13_parse_handshake_header(cert_msg,
                                                         cert_msg_len,
                                                         &msg_type,
                                                         &body_len);

  if (!body || msg_type != FIO_TLS13_HS_CERTIFICATE) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  /* Certificate message format (RFC 8446 Section 4.4.2):
   *   opaque context<0..2^8-1>;
   *   CertificateEntry certificate_list<0..2^24-1>;
   *
   * CertificateEntry:
   *   opaque cert_data<1..2^24-1>;
   *   Extension extensions<0..2^16-1>;
   */
  if (body_len < 1) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  size_t pos = 0;

  /* context length */
  uint8_t ctx_len = body[pos++];
  if (pos + ctx_len > body_len) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Verify context matches what we sent */
  if (ctx_len != server->peer_auth.context_len ||
      (ctx_len > 0 &&
       FIO_MEMCMP(body + pos, server->peer_auth.context, ctx_len) != 0)) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: context mismatch");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
  }
  pos += ctx_len;

  /* certificate_list length (3 bytes) */
  if (pos + 3 > body_len) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }
  uint32_t list_len = ((uint32_t)body[pos] << 16) |
                      ((uint32_t)body[pos + 1] << 8) | body[pos + 2];
  pos += 3;

  if (pos + list_len != body_len) { /* truncated or trailing data */
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  /* Empty certificate list? */
  if (list_len == 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: client sent empty certificate");
    server->peer_auth.received = 0;
    server->peer_auth.chain.count = 0;

    /* If client cert is required, this is an error */
    if (server->peer_auth.require == 2) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_CERTIFICATE_REQUIRED);
      return -1;
    }

    /* Update transcript and move to WAIT_FINISHED */
    fio___tls13_server_transcript_update(server, cert_msg, cert_msg_len);
    server->state = FIO_TLS13_SERVER_STATE_WAIT_FINISHED;
    return 0;
  }

  /* Allocate buffer for certificate data if needed */
  if (server->peer_auth.chain.buf_cap < list_len) {
    if (server->peer_auth.chain.buf)
      FIO_MEM_FREE(server->peer_auth.chain.buf,
                   server->peer_auth.chain.buf_cap);
    server->peer_auth.chain.buf =
        (uint8_t *)FIO_MEM_REALLOC(NULL, 0, list_len, 0);
    if (!server->peer_auth.chain.buf) {
      server->peer_auth.chain.buf_cap = 0;
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    server->peer_auth.chain.buf_cap = list_len;
  }

  /* Copy certificate data to persistent buffer */
  FIO_MEMCPY(server->peer_auth.chain.buf, body + pos, list_len);
  server->peer_auth.chain.buf_len = list_len;

  /* Parse certificate entries. The whole list must be well formed
   * (authenticated data: no prefix acceptance, RFC 8446 4.4.2); entries
   * beyond the 10 stored ones are validated but not kept. */
  const uint8_t *const list = server->peer_auth.chain.buf;
  size_t list_pos = 0;
  server->peer_auth.chain.count = 0;

  int malformed = 0;
  while (list_pos < list_len) {
    /* cert_data<1..2^24-1> followed by extensions<0..2^16-1> */
    size_t left = list_len - list_pos;
    size_t cert_len = left < 3 ? 0
                               : ((size_t)list[list_pos] << 16) |
                                     ((size_t)list[list_pos + 1] << 8) |
                                     list[list_pos + 2];
    if (!cert_len || cert_len + 5 > left) {
      malformed = 1;
      break;
    }
    size_t ext_len = ((size_t)list[list_pos + 3 + cert_len] << 8) |
                     list[list_pos + 4 + cert_len];
    if (ext_len > left - 5 - cert_len) {
      malformed = 1;
      break;
    }

    /* Store pointer to certificate in our buffer */
    if (server->peer_auth.chain.count < 10) {
      server->peer_auth.chain.certs[server->peer_auth.chain.count].buf =
          server->peer_auth.chain.buf + list_pos + 3;
      server->peer_auth.chain.certs[server->peer_auth.chain.count].len =
          cert_len;
      server->peer_auth.chain.count++;
    }
    list_pos += 5 + cert_len + ext_len;
  }

  if (malformed || server->peer_auth.chain.count == 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: failed to parse client certificate chain");
    server->peer_auth.chain.count = 0;
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  server->peer_auth.received = 1;
  FIO_LOG_DEBUG2("TLS 1.3 Server: received %zu client certificate(s)",
                 server->peer_auth.chain.count);

  /* Update transcript with Certificate message */
  fio___tls13_server_transcript_update(server, cert_msg, cert_msg_len);

  /* Move to WAIT_CERT_VERIFY state */
  server->state = FIO_TLS13_SERVER_STATE_WAIT_CERT_VERIFY;
  return 0;
}

/* Internal: Verify client CertificateVerify message (RFC 8446 Section 4.4.3) */
FIO_SFUNC int fio___tls13_server_verify_client_certificate_verify(
    fio_tls13_server_s *server,
    const uint8_t *cv_msg,
    size_t cv_msg_len) {
  /* Parse handshake header */
  fio_tls13_handshake_type_e msg_type;
  size_t body_len;
  const uint8_t *body = fio_tls13_parse_handshake_header(cv_msg,
                                                         cv_msg_len,
                                                         &msg_type,
                                                         &body_len);

  if (!body || msg_type != FIO_TLS13_HS_CERTIFICATE_VERIFY) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  /* CertificateVerify format:
   *   SignatureScheme algorithm;  (2 bytes)
   *   opaque signature<0..2^16-1>;
   */
  if (body_len < 4) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  uint16_t sig_scheme = ((uint16_t)body[0] << 8) | body[1];
  uint16_t sig_len = ((uint16_t)body[2] << 8) | body[3];

  /* the signature must end the message exactly */
  if (4 + (size_t)sig_len != body_len) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECODE_ERROR);
    return -1;
  }

  const uint8_t *signature = body + 4;

  /* Build the signed content (RFC 8446 Section 4.4.3):
   * - 64 spaces (0x20)
   * - Context string: "TLS 1.3, client CertificateVerify"
   * - Single 0 byte separator
   * - Transcript hash
   */
  uint8_t signed_content[64 + 33 + 1 + 48]; /* max size with SHA-384 */
  size_t hash_len = server->use_sha384 ? 48 : 32;
  size_t signed_content_len = 64 + 33 + 1 + hash_len;

  FIO_MEMSET(signed_content, 0x20, 64);
  FIO_MEMCPY(signed_content + 64, "TLS 1.3, client CertificateVerify", 33);
  signed_content[64 + 33] = 0;

  /* Get transcript hash (up to but not including CertificateVerify) */
  fio___tls13_server_transcript_hash(server, signed_content + 64 + 33 + 1);

  /* Verify signature based on scheme */
  int verified = 0;

#if defined(H___FIO_X509___H)
  /* Parse the leaf client certificate to obtain the public key. */
  fio_x509_cert_s leaf;
  if (fio_x509_parse(&leaf,
                     server->peer_auth.chain.certs[0].buf,
                     server->peer_auth.chain.certs[0].len) != 0) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: failed to parse client certificate");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_BAD_CERTIFICATE);
    return -1;
  }

  /* Verify the certificate chain against the trust store if configured. */
  if (server->peer_auth.trust_store) {
    fio_x509_trust_store_s *trust =
        (fio_x509_trust_store_s *)server->peer_auth.trust_store;
    int v = fio_x509_verify_chain_purpose(server->peer_auth.chain.certs,
                                          server->peer_auth.chain.count,
                                          NULL,
                                          (int64_t)fio_time_real().tv_sec,
                                          trust,
                                          FIO_X509_PURPOSE_CLIENT);
    if (v != 0) {
      FIO_LOG_DEBUG2(
          "TLS 1.3 Server: client cert chain verification failed (%d)",
          v);
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_BAD_CERTIFICATE);
      return -1;
    }
  } else {
    /* Fail closed: without a trust store the certificate cannot be
     * authenticated (any self-signed certificate would pass). */
    FIO_LOG_DEBUG2("TLS 1.3 Server: no trust store for client certificate");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNKNOWN_CA);
    return -1;
  }

  switch (sig_scheme) {
  case FIO_TLS13_SIGNATURE_ED25519: {
    if (sig_len != 64 || leaf.key_algo != FIO_X509_KEY_ED25519) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: Ed25519 signature/key mismatch");
      break;
    }
    if (fio_ed25519_verify(signature,
                           signed_content,
                           signed_content_len,
                           leaf.pubkey.ed25519.key.buf) == 0)
      verified = 1;
    break;
  }

  case FIO_TLS13_SIGNATURE_ECDSA_SECP256R1_SHA256: {
    if (leaf.key_algo != FIO_X509_KEY_ECDSA_P256) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: ECDSA P-256 key type mismatch");
      break;
    }
    fio_u256 msg_hash = fio_sha256(signed_content, signed_content_len);
    if (fio_ecdsa_p256_verify(signature,
                              sig_len,
                              msg_hash.u8,
                              leaf.pubkey.ecdsa.point.buf,
                              leaf.pubkey.ecdsa.point.len) == 0)
      verified = 1;
    break;
  }

  case FIO_TLS13_SIGNATURE_ECDSA_SECP384R1_SHA384: {
    if (leaf.key_algo != FIO_X509_KEY_ECDSA_P384) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: ECDSA P-384 key type mismatch");
      break;
    }
    fio_u512 msg_hash = fio_sha384(signed_content, signed_content_len);
    if (fio_ecdsa_p384_verify(signature,
                              sig_len,
                              msg_hash.u8,
                              leaf.pubkey.ecdsa.point.buf,
                              leaf.pubkey.ecdsa.point.len) == 0)
      verified = 1;
    break;
  }

  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA256: {
    if (leaf.key_algo != FIO_X509_KEY_RSA) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: RSA key type mismatch");
      break;
    }
    fio_rsa_pubkey_s key = {
        .n = leaf.pubkey.rsa.n.buf,
        .n_len = leaf.pubkey.rsa.n.len,
        .e = leaf.pubkey.rsa.e.buf,
        .e_len = leaf.pubkey.rsa.e.len,
    };
    fio_u256 msg_hash = fio_sha256(signed_content, signed_content_len);
    if (fio_rsa_verify_pss(signature,
                           sig_len,
                           msg_hash.u8,
                           32,
                           FIO_RSA_HASH_SHA256,
                           &key) == 0)
      verified = 1;
    break;
  }

  case FIO_TLS13_SIGNATURE_RSA_PSS_RSAE_SHA384: {
    if (leaf.key_algo != FIO_X509_KEY_RSA) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: RSA key type mismatch");
      break;
    }
    fio_rsa_pubkey_s key = {
        .n = leaf.pubkey.rsa.n.buf,
        .n_len = leaf.pubkey.rsa.n.len,
        .e = leaf.pubkey.rsa.e.buf,
        .e_len = leaf.pubkey.rsa.e.len,
    };
    fio_u512 msg_hash = fio_sha384(signed_content, signed_content_len);
    if (fio_rsa_verify_pss(signature,
                           sig_len,
                           msg_hash.u8,
                           48,
                           FIO_RSA_HASH_SHA384,
                           &key) == 0)
      verified = 1;
    break;
  }

#if defined(H___FIO_MLDSA___H)
  case FIO_TLS13_SIGNATURE_MLDSA44:
    verified = !fio___tls13_mldsa44_cv_verify(&leaf,
                                              signature,
                                              sig_len,
                                              signed_content,
                                              signed_content_len);
    break;
#endif

  default:
    FIO_LOG_DEBUG2("TLS 1.3 Server: unsupported signature scheme: 0x%04x",
                   sig_scheme);
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_ILLEGAL_PARAMETER);
    return -1;
  }
#else
  (void)sig_scheme;
  (void)sig_len;
  (void)signature;
  (void)signed_content;
  (void)signed_content_len;
  FIO_LOG_DEBUG2(
      "TLS 1.3 Server: client certificate verification requires X509 "
      "module");
  fio___tls13_server_set_error(server,
                               FIO_TLS13_ALERT_LEVEL_FATAL,
                               FIO_TLS13_ALERT_INTERNAL_ERROR);
  return -1;
#endif

  if (!verified) {
    FIO_LOG_DEBUG2("TLS 1.3 Server: client CertificateVerify failed");
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECRYPT_ERROR);
    return -1;
  }

  server->peer_auth.verified = 1;
  FIO_LOG_DEBUG2("TLS 1.3 Server: client CertificateVerify verified "
                 "(scheme=0x%04x)",
                 sig_scheme);

  /* Update transcript with CertificateVerify message */
  fio___tls13_server_transcript_update(server, cv_msg, cv_msg_len);

  /* Move to WAIT_FINISHED state */
  server->state = FIO_TLS13_SERVER_STATE_WAIT_FINISHED;
  return 0;
}

/* Internal: Process client Finished message */
FIO_SFUNC int fio___tls13_server_process_client_finished(
    fio_tls13_server_s *server,
    const uint8_t *fin_msg,
    size_t fin_msg_len) {
  /* Parse Finished message */
  fio_tls13_handshake_type_e msg_type;
  size_t body_len;
  const uint8_t *body = fio_tls13_parse_handshake_header(fin_msg,
                                                         fin_msg_len,
                                                         &msg_type,
                                                         &body_len);

  if (!body || msg_type != FIO_TLS13_HS_FINISHED) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  /* Verify client Finished */
  if (fio___tls13_server_verify_client_finished(server, body, body_len) != 0) {
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_DECRYPT_ERROR);
    return -1;
  }

  /* Update transcript with client Finished */
  fio___tls13_server_transcript_update(server, fin_msg, fin_msg_len);

  server->state = FIO_TLS13_SERVER_STATE_CONNECTED;
  return 0;
}

/* *****************************************************************************
TLS 1.3 Server Public API Implementation
***************************************************************************** */

SFUNC void fio_tls13_server_init(fio_tls13_server_s *server) {
  if (!server)
    return;

  FIO_MEMSET(server, 0, sizeof(*server));
  server->state = FIO_TLS13_SERVER_STATE_START;

  /* Initialize transcript hashes */
  server->transcript_sha256 = fio_sha256_init();
  server->transcript_sha384 = fio_sha384_init();

  /* Default to Ed25519 if no key type set */
  server->credentials.signature_algo = FIO_TLS13_SIGNATURE_ED25519;
}

SFUNC void fio_tls13_server_destroy(fio_tls13_server_s *server) {
  if (!server)
    return;

  /* Clear all sensitive data */
  fio_secure_zero(server->x25519_private_key, 32);
  fio_secure_zero(server->hybrid_ciphertext, 1120);
  fio_secure_zero(server->shared_secret, 64);
  fio_secure_zero(server->early_secret, 48);
  fio_secure_zero(server->handshake_secret, 48);
  fio_secure_zero(server->master_secret, 48);
  fio_secure_zero(server->client_handshake_traffic_secret, 48);
  fio_secure_zero(server->server_handshake_traffic_secret, 48);
  fio_secure_zero(server->client_app_traffic_secret, 48);
  fio_secure_zero(server->server_app_traffic_secret, 48);

  fio_tls13_record_keys_clear(&server->client_handshake_keys);
  fio_tls13_record_keys_clear(&server->server_handshake_keys);
  fio_tls13_record_keys_clear(&server->client_app_keys);
  fio_tls13_record_keys_clear(&server->server_app_keys);

  /* Free client certificate data buffer */
  if (server->peer_auth.chain.buf) {
    FIO_MEM_FREE(server->peer_auth.chain.buf, server->peer_auth.chain.buf_cap);
    server->peer_auth.chain.buf = NULL;
    server->peer_auth.chain.buf_cap = 0;
    server->peer_auth.chain.buf_len = 0;
  }
  fio___tls13_hs_buf_free(&server->hs_buf);

  FIO_MEMSET(server, 0, sizeof(*server));
}

SFUNC void fio_tls13_server_set_cert_chain(fio_tls13_server_s *server,
                                           const fio_ubuf_info_s *chain,
                                           size_t count) {
  if (!server)
    return;
  server->credentials.chain = chain;
  server->credentials.chain_count = count;
}

SFUNC void fio_tls13_server_set_private_key(fio_tls13_server_s *server,
                                            fio_ubuf_info_s key,
                                            fio_tls13_signature_algo_e algo) {
  if (!server)
    return;
  server->credentials.private_key = key;
  server->credentials.signature_algo = (uint16_t)algo;
}

SFUNC void fio_tls13_server_on_hello(fio_tls13_server_s *server,
                                     int (*on_hello)(fio_tls13_server_s *server,
                                                     const char *sni,
                                                     size_t sni_len,
                                                     void *udata),
                                     void *udata) {
  if (!server)
    return;
  server->on_hello = on_hello;
  server->on_hello_udata = udata;
}

SFUNC int fio_tls13_server_process(fio_tls13_server_s *server,
                                   const uint8_t *in,
                                   size_t in_len,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   size_t *out_len) {
  if (!server || !in || !out || !out_len)
    return -1;

  if (server->state == FIO_TLS13_SERVER_STATE_ERROR ||
      server->state == FIO_TLS13_SERVER_STATE_CONNECTED)
    return -1;

  *out_len = 0;

  /* Parse record header */
  fio_tls13_content_type_e content_type;
  size_t payload_len;
  const uint8_t *payload =
      fio_tls13_record_parse_header(in, in_len, &content_type, &payload_len);

  if (!payload)
    return 0; /* Need more data */

  size_t record_len = FIO_TLS13_RECORD_HEADER_LEN + payload_len;

  /* Handle Change Cipher Spec (ignore in TLS 1.3) */
  if (content_type == FIO_TLS13_CONTENT_CHANGE_CIPHER_SPEC)
    return (int)record_len;

  /* Process based on state */
  switch (server->state) {
  case FIO_TLS13_SERVER_STATE_START: {
    /* Expecting ClientHello */
    if (content_type != FIO_TLS13_CONTENT_HANDSHAKE) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    /* The ClientHello may span records (RFC 8446 Section 5.1) */
    const uint8_t *hs = payload;
    size_t hs_len = payload_len;
    if (fio___tls13_hs_buf_input(&server->hs_buf, &hs, &hs_len)) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    if (hs_len && hs[0] != FIO_TLS13_HS_CLIENT_HELLO) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }
    int64_t ch_len = fio___tls13_hs_msg_len(hs, hs_len);
    if (ch_len < 0) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_DECODE_ERROR);
      return -1;
    }
    if (!ch_len) { /* incomplete ClientHello: buffer it */
      if (fio___tls13_hs_buf_keep(&server->hs_buf, hs, hs_len, 0)) {
        fio___tls13_server_set_error(server,
                                     FIO_TLS13_ALERT_LEVEL_FATAL,
                                     FIO_TLS13_ALERT_INTERNAL_ERROR);
        return -1;
      }
      return (int)record_len;
    }
    /* Our flight (and a key change) follows: ClientHello must end the record */
    if ((size_t)ch_len != hs_len) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    /* Process ClientHello and generate server flight */
    int ch_r = fio___tls13_server_process_client_hello(server,
                                                       hs,
                                                       hs_len,
                                                       out,
                                                       out_capacity,
                                                       out_len);
    fio___tls13_hs_buf_free(&server->hs_buf);
    if (ch_r != 0)
      return -1;
    FIO_LOG_DEBUG2("TLS 1.3 Server: ClientHello processed, sent ServerHello");
    break;
  }

  case FIO_TLS13_SERVER_STATE_WAIT_CLIENT_CERT:
  case FIO_TLS13_SERVER_STATE_WAIT_CERT_VERIFY:
  case FIO_TLS13_SERVER_STATE_WAIT_FINISHED: {
    /* Expecting encrypted client handshake messages.
     * Client may send Certificate + CertificateVerify + Finished in one
     * record, so we need to process all messages in a loop. */
    if (content_type != FIO_TLS13_CONTENT_APPLICATION_DATA) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    /* Decrypt */
    uint8_t decrypted[FIO_TLS13_MAX_PLAINTEXT_LEN + 256];
    fio_tls13_content_type_e inner_type;
    int dec_len = fio_tls13_record_decrypt(decrypted,
                                           sizeof(decrypted),
                                           &inner_type,
                                           in,
                                           record_len,
                                           &server->client_handshake_keys);
    if (dec_len < 0) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: client handshake decryption failed");
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_BAD_RECORD_MAC);
      return -1;
    }

    if (inner_type == FIO_TLS13_CONTENT_ALERT && dec_len >= 2) {
      FIO_LOG_DEBUG2("TLS 1.3 Server: alert level=%d desc=%d",
                     decrypted[0],
                     decrypted[1]);
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   decrypted[1]);
      return -1;
    }
    if (inner_type != FIO_TLS13_CONTENT_HANDSHAKE) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
      return -1;
    }

    /* Process all handshake messages; a message may span records (bounded
     * reassembly, RFC 8446 Section 5.1). */
    const uint8_t *hs = decrypted;
    size_t hs_len = (size_t)dec_len;
    if (fio___tls13_hs_buf_input(&server->hs_buf, &hs, &hs_len)) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    size_t hs_offset = 0;
    for (;;) {
      int64_t msg_total =
          fio___tls13_hs_msg_len(hs + hs_offset, hs_len - hs_offset);
      if (msg_total < 0) {
        fio___tls13_server_set_error(server,
                                     FIO_TLS13_ALERT_LEVEL_FATAL,
                                     FIO_TLS13_ALERT_DECODE_ERROR);
        return -1;
      }
      if (!msg_total)
        break; /* need more data (partial message is buffered below) */
      size_t total_msg_len = (size_t)msg_total;
      const uint8_t *msg_data = hs + hs_offset;
      uint8_t msg_type = msg_data[0];

      switch (server->state) {
      case FIO_TLS13_SERVER_STATE_WAIT_CLIENT_CERT:
        if (msg_type != FIO_TLS13_HS_CERTIFICATE) {
          FIO_LOG_DEBUG2("TLS 1.3 Server: expected Certificate, got %d",
                         msg_type);
          fio___tls13_server_set_error(server,
                                       FIO_TLS13_ALERT_LEVEL_FATAL,
                                       FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
          return -1;
        }
        if (fio___tls13_server_process_client_certificate(server,
                                                          msg_data,
                                                          total_msg_len) != 0) {
          return -1;
        }
        break;

      case FIO_TLS13_SERVER_STATE_WAIT_CERT_VERIFY:
        if (msg_type != FIO_TLS13_HS_CERTIFICATE_VERIFY) {
          FIO_LOG_DEBUG2("TLS 1.3 Server: expected CertificateVerify, got %d",
                         msg_type);
          fio___tls13_server_set_error(server,
                                       FIO_TLS13_ALERT_LEVEL_FATAL,
                                       FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
          return -1;
        }
        if (fio___tls13_server_verify_client_certificate_verify(
                server,
                msg_data,
                total_msg_len) != 0) {
          return -1;
        }
        break;

      case FIO_TLS13_SERVER_STATE_WAIT_FINISHED:
        if (msg_type != FIO_TLS13_HS_FINISHED) {
          FIO_LOG_DEBUG2("TLS 1.3 Server: expected Finished, got %d", msg_type);
          fio___tls13_server_set_error(server,
                                       FIO_TLS13_ALERT_LEVEL_FATAL,
                                       FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
          return -1;
        }
        if (fio___tls13_server_process_client_finished(server,
                                                       msg_data,
                                                       total_msg_len) != 0) {
          return -1;
        }
        FIO_LOG_DEBUG2("TLS 1.3 Server: handshake complete");
        break;

      default: break;
      }

      hs_offset += total_msg_len;
      /* Finished precedes a key change: it MUST end the record */
      if (server->state == FIO_TLS13_SERVER_STATE_CONNECTED &&
          hs_offset != hs_len) {
        fio___tls13_server_set_error(server,
                                     FIO_TLS13_ALERT_LEVEL_FATAL,
                                     FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
        return -1;
      }
    }
    if (fio___tls13_hs_buf_keep(&server->hs_buf, hs, hs_len, hs_offset)) {
      fio___tls13_server_set_error(server,
                                   FIO_TLS13_ALERT_LEVEL_FATAL,
                                   FIO_TLS13_ALERT_INTERNAL_ERROR);
      return -1;
    }
    break;
  }

  default:
    fio___tls13_server_set_error(server,
                                 FIO_TLS13_ALERT_LEVEL_FATAL,
                                 FIO_TLS13_ALERT_UNEXPECTED_MESSAGE);
    return -1;
  }

  return (int)record_len;
}

SFUNC int fio_tls13_server_encrypt(fio_tls13_server_s *server,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *plaintext,
                                   size_t plaintext_len) {
  if (!server || !out)
    return -1;

  if (server->state != FIO_TLS13_SERVER_STATE_CONNECTED)
    return -1;

  /* RFC 8446 4.6.3: a requested KeyUpdate response precedes application
   * data (encrypted under the old sending keys, then keys are rotated). */
  size_t ku_len = 0;
  if (server->key_update_pending) {
    /* Both records must fit, so the response is never emitted alone:
     * KeyUpdate record (5 + 5 + 1 + 16) + data record (5 + n + 1 + 16) */
    if (plaintext_len > FIO_TLS13_MAX_PLAINTEXT_LEN ||
        out_capacity < plaintext_len + 49)
      return -1;
    int r = fio_tls13_send_key_update_response(
        out,
        out_capacity,
        server->server_app_traffic_secret,
        &server->server_app_keys,
        &server->key_update_pending,
        server->use_sha384,
        fio___tls13_server_key_len(server),
        fio___tls13_server_cipher_type(server));
    if (r < 0)
      return -1;
    ku_len = (size_t)r;
  }

  int r = fio_tls13_record_encrypt(out + ku_len,
                                   out_capacity - ku_len,
                                   plaintext,
                                   plaintext_len,
                                   FIO_TLS13_CONTENT_APPLICATION_DATA,
                                   &server->server_app_keys);
  return r < 0 ? -1 : (int)ku_len + r;
}

SFUNC int fio_tls13_server_decrypt(fio_tls13_server_s *server,
                                   uint8_t *out,
                                   size_t out_capacity,
                                   const uint8_t *ciphertext,
                                   size_t ciphertext_len) {
  if (!server || !out || !ciphertext)
    return -1;

  if (server->state != FIO_TLS13_SERVER_STATE_CONNECTED)
    return -1;

  fio_tls13_content_type_e content_type;
  int dec_len = fio_tls13_record_decrypt(out,
                                         out_capacity,
                                         &content_type,
                                         ciphertext,
                                         ciphertext_len,
                                         &server->client_app_keys);

  if (dec_len < 0)
    return -1;

  /* Handle post-handshake messages (e.g., KeyUpdate)
   * Per RFC 8446 Section 4.6, these are encrypted with application
   * traffic keys but have handshake content type. */
  if (content_type == FIO_TLS13_CONTENT_HANDSHAKE) {
    if (fio___tls13_post_handshake(out,
                                   (size_t)dec_len,
                                   0,
                                   server->client_app_traffic_secret,
                                   &server->client_app_keys,
                                   &server->key_update_pending,
                                   server->use_sha384,
                                   fio___tls13_server_key_len(server),
                                   fio___tls13_server_cipher_type(server)))
      return -1;
    return 0; /* no app data, try next record */
  }

  /* Handle alerts */
  if (content_type == FIO_TLS13_CONTENT_ALERT) {
    if (dec_len >= 2) {
      uint8_t level = out[0];
      uint8_t desc = out[1];
      FIO_LOG_DEBUG2("TLS 1.3 Server: Received alert: level=%d, desc=%d",
                     level,
                     desc);
      (void)level; /* if unused by logger */
      /* Distinguish EOF from empty application and post-handshake records. */
      if (desc == 0) {
        server->peer_closed = 1;
        return 0;
      }
    }
    return -1;
  }

  /* Only return application data */
  if (content_type != FIO_TLS13_CONTENT_APPLICATION_DATA)
    return -1;

  return dec_len;
}

/* *****************************************************************************
Module Cleanup
***************************************************************************** */
#endif /* FIO_EXTERN_COMPLETE */
#endif /* FIO_TLS13 */
#undef FIO_TLS13
