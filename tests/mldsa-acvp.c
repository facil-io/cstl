/* *****************************************************************************
Test for 156 mldsa.h: NIST ACVP-Server ML-DSA-44 vectors (offline)

Runs the separately noticed NIST fixture `nist-acvp/mldsa44-fixtures.h` (not
covered by the MIT license; terms, provenance and selection rationale in
`tests/nist-acvp/NOTICE.md`). Pinned ACVP-Server FIPS 204 records, pure /
external interface: all 25 keyGen, 5 deterministic and 4 hedged sigGen, 6
sigVer (2 valid, 4 invalid). No network access, no file I/O.

keyGen: keypair_derand(seed) must reproduce the NIST pk and sk (SHA3-256
digests) and public_key(sk) the NIST pk. sigGen: signing with the record rnd
(rnd = 0 for deterministic records) must reproduce the NIST signature digest;
the signature must also verify under public_key(sk). sigVer: verify must match
testPassed; a valid record must stop verifying after a one-byte message change.

The strict parser rejects (2 = structure): wrong token counts, empty tokens,
non-decimal, signed or zero-padded ids, odd / uppercase / non-hex fields, wrong
field lengths or tgIds, rnd outside the hedged group, duplicate tcIds,
unterminated lines, records after the trailer, a missing trailer and a trailer
count mismatch. Any vector mismatch returns 1. Harness controls edit copies of
the fixture text: structure controls must fail with the expected reason,
mismatch controls must fail exactly one record (the edited one is the only
record changed).
***************************************************************************** */
#include "test-helpers.h"

#define FIO_MLDSA
#include FIO_INCLUDE_FILE

#include "nist-acvp/mldsa44-fixtures.h"

/* the largest field is an 8192 byte message */
#define T_FIELDS    5
#define T_FIELD_CAP (1U << 14)
#define T_TOKENS    8
#define T_SEEN_MAX  64

/** Result buckets (pass / total each). */
typedef enum {
  T_KG,  /* keyGen */
  T_SGD, /* sigGen, deterministic (tgId 1) */
  T_SGR, /* sigGen, hedged (tgId 13) */
  T_SVV, /* sigVer, testPassed = true */
  T_SVI, /* sigVer, testPassed = false */
  T_BUCKETS
} t_bucket_e;

/** One pass over the fixture text. */
typedef struct {
  size_t ok[T_BUCKETS];
  size_t all[T_BUCKETS];
  size_t records;
  size_t line;
  size_t seen_len;
  const char *why; /* first structure error */
  unsigned seen[T_SEEN_MAX];
} t_run_s;

static uint8_t t_f[T_FIELDS][T_FIELD_CAP];
static size_t t_fl[T_FIELDS];

/** Joins the fixture pieces into a new, mutable, NUL-terminated string. */
static char *t_join(size_t *len) {
  size_t n = 0;
  char *s;
  for (const char *const *p = fio___test_acvp_mldsa44; *p; ++p)
    n += FIO_STRLEN(*p);
  s = (char *)malloc(n + 1);
  FIO_ASSERT_ALLOC(s);
  *len = n;
  n = 0;
  for (const char *const *p = fio___test_acvp_mldsa44; *p; ++p) {
    size_t l = FIO_STRLEN(*p);
    FIO_MEMCPY(s + n, *p, l);
    n += l;
  }
  s[n] = 0;
  return s;
}

/** First structure error of the current pass. */
static const char *t_why;

/** Records the first structure error; always returns -1. */
static int t_bad(const char *why) {
  if (!t_why)
    t_why = why;
  return -1;
}

/** Splits a NUL-terminated line on single spaces into exactly `want`. */
static int t_split(char *line, char **tok, size_t want) {
  size_t n = 0;
  for (;;) {
    if (n == T_TOKENS)
      return t_bad("token count");
    tok[n++] = line;
    while (*line && *line != ' ')
      ++line;
    if (tok[n - 1] == line)
      return t_bad("empty token");
    if (!*line)
      break;
    *line++ = 0;
  }
  return n == want ? 0 : t_bad("token count");
}

/** Strict decimal id: 1 to 9 digits, no sign, no leading zero. */
static int t_dec(const char *s, unsigned *out) {
  unsigned long v = 0;
  size_t i = 0;
  if (s[0] == '0')
    return t_bad("bad decimal");
  for (; s[i]; ++i) {
    if (s[i] < '0' || s[i] > '9' || i == 9)
      return t_bad("bad decimal");
    v = v * 10 + (unsigned long)(s[i] - '0');
  }
  *out = (unsigned)v;
  return 0;
}

static int t_nib(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  return -1;
}

/** Decodes lowercase hex (or "-" = empty) into slot `i`; `want` 0 = any. */
static int t_hex(size_t i, const char *s, size_t want) {
  size_t n = FIO_STRLEN(s);
  t_fl[i] = 0;
  if (s[0] == '-' && !s[1])
    n = 0;
  else if (n & 1)
    return t_bad("odd hex length");
  else if (n / 2 > T_FIELD_CAP)
    return t_bad("field too long");
  for (size_t k = 0; k < n; k += 2) {
    int hi = t_nib(s[k]), lo = t_nib(s[k + 1]);
    if (hi < 0 || lo < 0)
      return t_bad("bad hex digit");
    t_f[i][k / 2] = (uint8_t)((hi << 4) | lo);
  }
  t_fl[i] = n / 2;
  return (want && t_fl[i] != want) ? t_bad("field length") : 0;
}

static int t_digest_eq(const void *data, size_t len, const uint8_t *want) {
  uint8_t d[32];
  fio_sha3_256(d, data, len);
  return !FIO_MEMCMP(d, want, 32);
}

/** Records a (kind, tcId) pair; fails on duplicates or overflow. */
static int t_seen(t_run_s *r, char kind, unsigned tc) {
  unsigned key = ((unsigned)(unsigned char)kind << 24) | tc;
  for (size_t i = 0; i < r->seen_len; ++i)
    if (r->seen[i] == key)
      return t_bad("duplicate tcId");
  if (r->seen_len == T_SEEN_MAX)
    return t_bad("too many records");
  r->seen[r->seen_len++] = key;
  return 0;
}

/** K tg tc seed H(pk) H(sk) */
static int t_keygen(char **tok) {
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES], pk2[sizeof(pk)];
  static uint8_t sk[FIO_MLDSA44_SECRETKEYBYTES];
  if (t_hex(0, tok[3], 32) || t_hex(1, tok[4], 32) || t_hex(2, tok[5], 32))
    return -1;
  return !fio_mldsa44_keypair_derand(pk, sk, t_f[0]) &&
         t_digest_eq(pk, sizeof(pk), t_f[1]) &&
         t_digest_eq(sk, sizeof(sk), t_f[2]) &&
         !fio_mldsa44_public_key(pk2, sk) &&
         t_digest_eq(pk2, sizeof(pk2), t_f[1]);
}

/** S tg tc sk msg ctx rnd|- H(sig) */
static int t_siggen(char **tok, unsigned tg) {
  static uint8_t pk[FIO_MLDSA44_PUBLICKEYBYTES], sig[FIO_MLDSA44_SIGBYTES];
  static const uint8_t zero[32] = {0};
  fio_mldsa_msg_s m;
  if (t_hex(0, tok[3], FIO_MLDSA44_SECRETKEYBYTES) || t_hex(1, tok[4], 0) ||
      t_hex(2, tok[5], 0) || t_hex(3, tok[6], 0) || t_hex(4, tok[7], 32))
    return -1;
  if (t_fl[3] != (tg == 13 ? 32U : 0U))
    return t_bad("rnd presence"); /* rnd only (and always) when hedged */
  m.msg = FIO_UBUF_INFO2(t_f[1], t_fl[1]);
  m.ctx = FIO_UBUF_INFO2(t_f[2], t_fl[2]);
  return !fio___mldsa_sign(sig,
                           t_f[0],
                           m,
                           t_fl[3] ? t_f[3] : zero,
                           1024,
                           NULL) &&
         t_digest_eq(sig, sizeof(sig), t_f[4]) &&
         !fio_mldsa44_public_key(pk, t_f[0]) &&
         !fio_mldsa44_verify(FIO_UBUF_INFO2(sig, sizeof(sig)), pk, m);
}

/** V tg tc pk msg ctx sig 1|0 */
static int t_sigver(char **tok, int *expect) {
  fio_mldsa_msg_s m;
  int got;
  if (t_hex(0, tok[3], FIO_MLDSA44_PUBLICKEYBYTES) || t_hex(1, tok[4], 0) ||
      t_hex(2, tok[5], 0) || t_hex(3, tok[6], 0))
    return -1;
  if (tok[7][1] || (tok[7][0] != '0' && tok[7][0] != '1'))
    return t_bad("bad verdict");
  *expect = tok[7][0] == '1';
  if (*expect && !t_fl[1])
    return t_bad("valid record without message");
  m.msg = FIO_UBUF_INFO2(t_f[1], t_fl[1]);
  m.ctx = FIO_UBUF_INFO2(t_f[2], t_fl[2]);
  got = !fio_mldsa44_verify(FIO_UBUF_INFO2(t_f[3], t_fl[3]), t_f[0], m);
  if (got != *expect)
    return 0;
  if (*expect) { /* control: a valid record depends on its message */
    t_f[1][t_fl[1] - 1] ^= 1;
    got = !fio_mldsa44_verify(FIO_UBUF_INFO2(t_f[3], t_fl[3]), t_f[0], m);
    t_f[1][t_fl[1] - 1] ^= 1;
    return !got;
  }
  return 1;
}

/** Parses and runs `text` (modified in place): 0 pass, 1 mismatch, 2 bad. */
static int t_run(char *text, size_t len, t_run_s *r) {
  char *end = text + len, *tok[T_TOKENS];
  int trailer = 0, mismatch = 0;
  FIO_MEMSET(r, 0, sizeof(*r));
  t_why = NULL;
  while (text < end) {
    char *nl = (char *)FIO_MEMCHR(text, '\n', (size_t)(end - text));
    char *line = text;
    unsigned tg = 0, tc = 0;
    int pass = -1, expect = 0;
    t_bucket_e b = T_BUCKETS;
    ++r->line;
    if (!nl) {
      t_bad("unterminated");
      break;
    }
    *nl = 0;
    text = nl + 1;
    if (trailer) {
      t_bad("after trailer");
      break;
    }
    if (!line[0] || line[1] != ' ') {
      t_bad("bad record tag");
      break;
    }
    if (line[0] == 'E') {
      if (t_split(line, tok, 2) || t_dec(tok[1], &tc))
        break;
      if (tc != r->records) {
        t_bad("trailer count");
        break;
      }
      trailer = 1;
      continue;
    }
    if (line[0] != 'K' && line[0] != 'S' && line[0] != 'V') {
      t_bad("unknown record type");
      break;
    }
    if (t_split(line, tok, line[0] == 'K' ? 6 : 8) || t_dec(tok[1], &tg) ||
        t_dec(tok[2], &tc) || t_seen(r, line[0], tc))
      break;
    if (line[0] == 'K' && tg == 1)
      b = T_KG, pass = t_keygen(tok);
    else if (line[0] == 'S' && (tg == 1 || tg == 13))
      b = tg == 1 ? T_SGD : T_SGR, pass = t_siggen(tok, tg);
    else if (line[0] == 'V' && tg == 1)
      pass = t_sigver(tok, &expect), b = expect ? T_SVV : T_SVI;
    else
      t_bad("unknown tgId");
    if (pass < 0)
      break;
    ++r->records;
    ++r->all[b];
    r->ok[b] += (size_t)pass;
    if (!pass) {
      mismatch = 1;
      FIO_LOG_DEBUG2("mismatch: %c tgId %u tcId %u", line[0], tg, tc);
    }
  }
  if (!t_why && !trailer)
    t_bad("missing trailer");
  r->why = t_why;
  return t_why ? 2 : mismatch;
}

/* *****************************************************************************
Harness controls: mutate a fresh copy, expect a result class
***************************************************************************** */

/** Returns the start of token `n` of the first line that begins with `pre`. */
static char *t_token(char *text, const char *pre, size_t n) {
  size_t pl = FIO_STRLEN(pre);
  char *p = text;
  while (p && FIO_MEMCMP(p, pre, pl)) {
    p = strchr(p, '\n');
    p = p ? p + 1 : NULL;
  }
  FIO_ASSERT(p, "control anchor missing: %s", pre);
  while (n--) {
    p = strchr(p, ' ');
    FIO_ASSERT(p, "control token missing: %s", pre);
    ++p;
  }
  return p;
}

typedef enum {
  T_FLIP,     /* replace the hex digit by another one */
  T_SET,      /* overwrite one character */
  T_DELETE,   /* delete one character */
  T_INSERT,   /* insert a string */
  T_TRUNCATE, /* end the text here */
} t_edit_e;

/** One harness control: edit at token `token` + `at` of line `pre`. */
typedef struct {
  const char *name;
  const char *pre; /* NULL: the last character of the text */
  size_t token;
  size_t at;
  t_edit_e op;
  const char *arg;
  int want;        /* expected t_run result */
  const char *why; /* expected structure error (want 2) */
} t_control_s;

/** Applies one edit to a fresh copy, runs it and checks the result class. */
static void t_control(t_control_s c) {
  size_t len, pos;
  char *s = t_join(&len);
  t_run_s r;
  int got;
  pos = c.pre ? (size_t)(t_token(s, c.pre, c.token) + c.at - s) : len - 1;
  switch (c.op) {
  case T_FLIP: s[pos] = (char)(s[pos] == '0' ? '1' : '0'); break;
  case T_SET: s[pos] = c.arg[0]; break;
  case T_DELETE:
    FIO_MEMMOVE(s + pos, s + pos + 1, len - pos);
    --len;
    break;
  case T_INSERT: {
    size_t al = FIO_STRLEN(c.arg);
    char *n = (char *)malloc(len + al + 1);
    FIO_ASSERT_ALLOC(n);
    FIO_MEMCPY(n, s, pos);
    FIO_MEMCPY(n + pos, c.arg, al);
    FIO_MEMCPY(n + pos + al, s + pos, len - pos + 1);
    free(s);
    s = n;
    len += al;
    break;
  }
  case T_TRUNCATE: len = pos; break;
  }
  got = t_run(s, len, &r);
  FIO_ASSERT(got == c.want &&
                 (c.why ? (r.why && !strcmp(r.why, c.why)) : !r.why),
             "control %s: result %d (%s), expected %d (%s)",
             c.name,
             got,
             r.why ? r.why : "-",
             c.want,
             c.why ? c.why : "-");
  if (got == 1) { /* a mismatch control must fail exactly one record */
    size_t failed = 0;
    for (size_t i = 0; i < T_BUCKETS; ++i)
      failed += r.all[i] - r.ok[i];
    FIO_ASSERT(failed == 1 && r.records == 40,
               "control %s: %zu failed of %zu records",
               c.name,
               failed,
               r.records);
  }
  free(s);
}

FIO_SFUNC void FIO_NAME_TEST(stl, mldsa_acvp)(void) {
  size_t len;
  char *s = t_join(&len);
  t_run_s r;
  int rc = t_run(s, len, &r);
  free(s);
  FIO_ASSERT(rc == 0,
             "NIST ACVP ML-DSA-44 fixture: result %d (%s)",
             rc,
             r.why ? r.why : "vector mismatch");
  FIO_ASSERT(r.records == 40 && r.ok[T_KG] == 25 && r.all[T_KG] == 25 &&
                 r.ok[T_SGD] == 5 && r.all[T_SGD] == 5 && r.ok[T_SGR] == 4 &&
                 r.all[T_SGR] == 4 && r.ok[T_SVV] == 2 && r.all[T_SVV] == 2 &&
                 r.ok[T_SVI] == 4 && r.all[T_SVI] == 4,
             "NIST ACVP ML-DSA-44 fixture: unexpected record counts");
  fprintf(stderr,
          "* NIST ACVP ML-DSA-44: keyGen %zu/%zu, sigGen det %zu/%zu, "
          "sigGen hedged %zu/%zu, sigVer %zu/%zu (records %zu)\n",
          r.ok[T_KG],
          r.all[T_KG],
          r.ok[T_SGD],
          r.all[T_SGD],
          r.ok[T_SGR],
          r.all[T_SGR],
          r.ok[T_SVV] + r.ok[T_SVI],
          r.all[T_SVV] + r.all[T_SVI],
          r.records);

  {
    static const t_control_s controls[] = {
        /* vector mismatches -> 1 */
        {"keyGen pk digest", "K 1 1 ", 4, 0, T_FLIP, NULL, 1, NULL},
        {"keyGen sk digest", "K 1 25 ", 5, 0, T_FLIP, NULL, 1, NULL},
        {"keyGen seed", "K 1 13 ", 3, 31, T_FLIP, NULL, 1, NULL},
        {"sigGen det message", "S 1 2 ", 4, 0, T_FLIP, NULL, 1, NULL},
        {"sigGen det context", "S 1 12 ", 5, 9, T_FLIP, NULL, 1, NULL},
        {"sigGen det sig digest", "S 1 15 ", 7, 63, T_FLIP, NULL, 1, NULL},
        {"sigGen hedged rnd", "S 13 188 ", 6, 0, T_FLIP, NULL, 1, NULL},
        {"sigGen hedged sk", "S 13 189 ", 3, 100, T_FLIP, NULL, 1, NULL},
        {"sigVer valid verdict", "V 1 3 ", 7, 0, T_SET, "0", 1, NULL},
        {"sigVer invalid verdict", "V 1 11 ", 7, 0, T_SET, "1", 1, NULL},
        {"sigVer valid signature", "V 1 7 ", 6, 40, T_FLIP, NULL, 1, NULL},
        /* structure errors -> 2 */
        {"trailer count", "E ", 1, 0, T_SET, "3", 2, "trailer count"},
        {"missing trailer", "E ", 0, 0, T_TRUNCATE, NULL, 2, "missing trailer"},
        {"after trailer", "E ", 1, 2, T_INSERT, "\nE 40", 2, "after trailer"},
        {"unknown tag", "K 1 2 ", 0, 0, T_SET, "Z", 2, "unknown record type"},
        {"long tag", "K 1 2 ", 0, 1, T_SET, "K", 2, "bad record tag"},
        {"empty line", "K 1 2 ", 0, 0, T_INSERT, "\n", 2, "bad record tag"},
        {"odd hex", "K 1 3 ", 3, 0, T_DELETE, NULL, 2, "odd hex length"},
        {"uppercase hex", "K 1 4 ", 3, 0, T_SET, "A", 2, "bad hex digit"},
        {"non-hex digit", "K 1 4 ", 3, 5, T_SET, "g", 2, "bad hex digit"},
        {"long seed", "K 1 5 ", 3, 0, T_INSERT, "00", 2, "field length"},
        {"long digest", "K 1 5 ", 4, 0, T_INSERT, "00", 2, "field length"},
        {"extra token", "K 1 6 ", 3, 0, T_INSERT, "00 ", 2, "token count"},
        {"missing token", "S 1 6 ", 6, 0, T_DELETE, NULL, 2, "empty token"},
        {"empty token", "K 1 7 ", 3, 0, T_INSERT, " ", 2, "empty token"},
        {"duplicate tcId", "K 1 9 ", 2, 0, T_SET, "8", 2, "duplicate tcId"},
        {"zero-padded tcId", "K 1 9 ", 2, 0, T_INSERT, "0", 2, "bad decimal"},
        {"signed tgId", "K 1 9 ", 1, 0, T_INSERT, "+", 2, "bad decimal"},
        {"keyGen tgId", "K 1 10 ", 1, 0, T_SET, "2", 2, "unknown tgId"},
        {"sigGen tgId", "S 1 6 ", 1, 0, T_SET, "2", 2, "unknown tgId"},
        {"sigVer tgId", "V 1 6 ", 1, 0, T_SET, "2", 2, "unknown tgId"},
        {"det rnd", "S 13 182 ", 1, 1, T_DELETE, NULL, 2, "rnd presence"},
        {"hedged no rnd", "S 1 8 ", 1, 1, T_INSERT, "3", 2, "rnd presence"},
        {"long sigGen sk", "S 1 2 ", 3, 0, T_INSERT, "00", 2, "field length"},
        {"long sigVer pk", "V 1 4 ", 3, 0, T_INSERT, "00", 2, "field length"},
        {"bad verdict", "V 1 6 ", 7, 0, T_SET, "2", 2, "bad verdict"},
        {"no newline", NULL, 0, 0, T_TRUNCATE, NULL, 2, "unterminated"},
    };
    size_t n = sizeof(controls) / sizeof(controls[0]), structure = 0;
    for (size_t i = 0; i < n; ++i) {
      t_control(controls[i]);
      structure += controls[i].want == 2;
    }
    fprintf(stderr,
            "* harness controls: %zu/%zu (mismatch %zu, structure %zu)\n",
            n,
            n,
            n - structure,
            structure);
  }
}

int main(void) {
  FIO_NAME_TEST(stl, mldsa_acvp)();
  return 0;
}
