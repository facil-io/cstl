/* Actual opt-in TLS settings and backend state; no reactor or TLS transport. */
#define FIO_SOCK
#define FIO_QUEUE
#define FIO_URL
#define FIO_STR
#define FIO_IMAP_CORE
#include "fio-stl/include.h"
#undef SFUNC
#define SFUNC FIO_SFUNC
#define FIO_IO2_DRAFT_021
#include "experimental/io2/fio-stl/020 io api.h"
#ifndef FIO_MEM_REALLOC_
#define FIO_MEM_REALLOC_ FIO_MEM_REALLOC
#endif
#ifndef FIO_MEM_FREE_
#define FIO_MEM_FREE_ FIO_MEM_FREE
#endif
#ifndef FIO_MEM_REALLOC_ALIGNED_
#define FIO_MEM_REALLOC_ALIGNED_ FIO_MEM_REALLOC_ALIGNED
#endif
#ifndef FIO_MEM_FREE_ALIGNED_
#define FIO_MEM_FREE_ALIGNED_ FIO_MEM_FREE_ALIGNED
#endif
#include "experimental/io2/fio-stl/021 io state.h"

#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);    \
      fflush(stderr);                                                          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#define B(s) ((fio_buf_info_s){.buf = (char *)(s), .len = sizeof(s) - 1})

/* Linkage only: reaching any unfinished reactor boundary fails this test. */
FIO_SFUNC int fio___io2_file_submit(void (*task)(void *, void *), void *arg) {
  (void)task;
  (void)arg;
  CHECK(0);
  return -1;
}
SFUNC void fio_io2_close_now(fio_io2_s *io) {
  (void)io;
  CHECK(0);
}
SFUNC void fio_io2_defer(void (*fn)(void *, void *), void *a, void *b) {
  (void)fn;
  (void)a;
  (void)b;
  CHECK(0);
}

FIO_ASSERT_STATIC(sizeof(fio_io2_tls_cert_s) == 4 * sizeof(const char *),
                  "certificate view has four borrowed string fields");

struct value_s {
  fio_io2_tls_s *tls;
  size_t calls;
  int aliases;
  int populate;
  struct value_s *child;
};
static int marker;
static size_t null_calls;
static void value_close(void *p) {
  struct value_s *v = p;
  if (!v) {
    ++null_calls;
    return;
  }
  CHECK(++v->calls == 1);
  if (v->populate) {
    fio_io2_tls_env_set(v->tls,
                        .type = 91,
                        .name = B("from callback"),
                        .udata = &marker);
    CHECK(fio_io2_tls_env_get(v->tls, .type = 91, .name = B("from callback")) ==
          &marker);
  }
  if (v->child)
    fio_io2_tls_env_set(v->tls,
                        .type = 92,
                        .name = B("added during final drain"),
                        .udata = v->child,
                        .on_close = value_close);
  if (v->aliases) {
    /* Teardown may already have detached either borrowed alias. */
    int rc = fio_io2_tls_env_remove(v->tls, .type = 7, .name = B("alias a"));
    CHECK(rc == 0 || rc == -1);
    rc = fio_io2_tls_env_unset(v->tls, .type = 7, .name = B("alias b"));
    CHECK(rc == 0 || rc == -1);
  }
}

static void env_test(void) {
  fio_io2_tls_s *tls = fio_io2_tls_new();
  CHECK(tls);
  fio_io2_tls_s *dup = fio_io2_tls_dup(tls);
  CHECK(dup == tls);
  struct value_s a = {0}, b = {0}, c = {0}, ignored = {0};
  struct value_s final_child = {0};
  struct value_s owner = {.tls = tls,
                          .aliases = 1,
                          .populate = 1,
                          .child = &final_child};
  struct value_s replaced = {.tls = tls, .populate = 1};
  char binary[] = {'a', 0, 'b', 0};
  char different[] = {'a', 0, 'c', 0};
  FIO_ASSERT_STATIC(sizeof(binary) == 4, "binary key is exactly four bytes");
  fio_buf_info_s key = {.buf = binary, .len = sizeof(binary)};
  fio_buf_info_s other = {.buf = different, .len = sizeof(different)};
  fio_io2_tls_env_set(tls,
                      .type = 1,
                      .name = key,
                      .udata = &a,
                      .on_close = value_close);
  fio_io2_tls_env_set(tls,
                      .type = 2,
                      .name = key,
                      .udata = &b,
                      .on_close = value_close);
  CHECK(fio_io2_tls_env_get(dup, .type = 1, .name = key) == &a);
  CHECK(fio_io2_tls_env_get(tls, .type = 2, .name = key) == &b);
  CHECK(!fio_io2_tls_env_get(tls, .type = 1, .name = other));
  CHECK(!fio_io2_tls_env_get(tls, .type = 1, .name = B("a")));
  CHECK(!fio_io2_tls_env_get(tls, .type = 3, .name = key));

  /* A non-const key larger than the inline-key optimization must be copied. */
  char long_key[192], saved[192];
  FIO_MEMSET(long_key, 'k', sizeof(long_key));
  long_key[80] = 0;
  FIO_MEMCPY(saved, long_key, sizeof(saved));
  fio_io2_tls_env_set(
      tls,
      .name = ((fio_buf_info_s){.buf = long_key, .len = sizeof(long_key)}),
      .udata = &c,
      .on_close = value_close);
  FIO_MEMSET(long_key, 'x', sizeof(long_key));
  CHECK(fio_io2_tls_env_get(
            tls,
            .name = ((fio_buf_info_s){.buf = saved, .len = sizeof(saved)})) ==
        &c);
  fio_io2_tls_env_set(tls,
                      .name = B("Case"),
                      .udata = &marker,
                      .const_name = 1);
  CHECK(fio_io2_tls_env_get(tls, .name = B("Case")) == &marker);
  CHECK(!fio_io2_tls_env_get(tls, .name = B("case")));

  fio_io2_tls_env_set(tls,
                      .name = B("replace"),
                      .udata = &replaced,
                      .on_close = value_close);
  fio_io2_tls_env_set(tls, .name = B("replace"), .udata = &marker);
  CHECK(replaced.calls == 1);
  CHECK(fio_io2_tls_env_get(tls, .name = B("replace")) == &marker);
  CHECK(!fio_io2_tls_env_unset(tls, .type = 1, .name = key));
  CHECK(!a.calls && !fio_io2_tls_env_get(tls, .type = 1, .name = key));
  CHECK(fio_io2_tls_env_unset(tls, .type = 1, .name = key) == -1);
  CHECK(!fio_io2_tls_env_remove(tls, .type = 2, .name = key));
  CHECK(b.calls == 1);
  CHECK(fio_io2_tls_env_remove(tls, .type = 2, .name = key) == -1);

  fio_io2_tls_env_set(tls, .name = B("ignored"));
  CHECK(fio_io2_tls_env_unset(tls, .name = B("ignored")) == -1);
  fio_io2_tls_env_set(tls, .name = B("null value"), .on_close = value_close);
  CHECK(!fio_io2_tls_env_remove(tls, .name = B("null value")));
  CHECK(null_calls == 1);
  fio_io2_tls_env_set(NULL,
                      .name = B("not global"),
                      .udata = &ignored,
                      .on_close = value_close);
  CHECK(ignored.calls == 1);
  CHECK(!fio_io2_tls_env_get(NULL, .name = B("not global")));
  CHECK(!fio_io2_env_get(NULL, .name = B("not global")));
  CHECK(fio_io2_tls_env_unset(NULL, .name = B("not global")) == -1);
  CHECK(fio_io2_tls_env_remove(NULL, .name = B("not global")) == -1);

  /* Invalid ranges reject without touching bytes and consume set ownership. */
  fio_buf_info_s invalid[] = {
    {.buf = NULL, .len = 1},
#if SIZE_MAX > UINT32_MAX
    {.buf = binary, .len = (size_t)UINT32_MAX + 1},
#endif
  };
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    struct value_s rejected = {0};
    fio_io2_tls_env_set(tls,
                        .name = invalid[i],
                        .udata = &rejected,
                        .on_close = value_close);
    CHECK(rejected.calls == 1);
    CHECK(!fio_io2_tls_env_get(tls, .name = invalid[i]));
    CHECK(fio_io2_tls_env_remove(tls, .name = invalid[i]) == -1);
    CHECK(fio_io2_tls_env_unset(tls, .name = invalid[i]) == -1);
  }

  /* One owner, caller-owned aliases: no implicit backend tags/refcounts. */
  fio_io2_tls_env_set(tls,
                      .type = 7,
                      .name = B("owner"),
                      .udata = &owner,
                      .on_close = value_close);
  fio_io2_tls_env_set(tls, .type = 7, .name = B("alias a"), .udata = &owner);
  fio_io2_tls_env_set(tls, .type = 7, .name = B("alias b"), .udata = &owner);
  /* Four-byte numeric config indices can chain to the same backend owner. */
  uint32_t index = 0;
  fio_buf_info_s index_key = {.buf = (char *)&index, .len = sizeof(index)};
  FIO_ASSERT_STATIC(sizeof(index) == 4, "config index alias uses four bytes");
  fio_io2_tls_env_set(tls, .type = 8, .name = index_key, .udata = &owner);
  index = 1;
  fio_io2_tls_env_set(tls, .type = 8, .name = index_key, .udata = &owner);
  for (index = 0; index < 2; ++index)
    CHECK(fio_io2_tls_env_get(tls, .type = 8, .name = index_key) == &owner);
  fio_io2_tls_free(tls);
  CHECK(!owner.calls && !c.calls);
  CHECK(fio_io2_tls_env_get(dup, .type = 7, .name = B("owner")) == &owner);
  fio_io2_tls_free(dup);
  CHECK(owner.calls == 1 && c.calls == 1 && b.calls == 1);
  CHECK(final_child.calls == 1);
  CHECK(!a.calls);
  value_close(&a); /* unset transferred cleanup back to the caller. */
  fio_io2_tls_free(NULL);
  /* Teardown ownership does not depend on alias registration order. */
  tls = fio_io2_tls_new();
  struct value_s late_owner = {.tls = tls, .aliases = 1};
  fio_io2_tls_env_set(tls,
                      .type = 7,
                      .name = B("alias a"),
                      .udata = &late_owner);
  fio_io2_tls_env_set(tls,
                      .type = 7,
                      .name = B("alias b"),
                      .udata = &late_owner);
  fio_io2_tls_env_set(tls,
                      .type = 7,
                      .name = B("owner"),
                      .udata = &late_owner,
                      .on_close = value_close);
  fio_io2_tls_free(tls);
  CHECK(late_owner.calls == 1);
}

static void sni_test(void) {
  fio_io2_tls_s *tls = fio_io2_tls_new();
  CHECK(tls);
  struct value_s first = {0}, old = {0}, exact = {0}, wildcard = {0};
  struct value_s fallback = {0}, second_type = {0};
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 10,
                             .name = B("first.test"),
                             .udata = &first,
                             .on_close = value_close));
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 10,
                             .name = B("*.Example.COM"),
                             .udata = &wildcard,
                             .on_close = value_close));
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 10,
                             .name = B("WWW.Example.Com"),
                             .udata = &old,
                             .on_close = value_close));
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 10,
                             .name = B("www.EXAMPLE.com"),
                             .udata = &exact,
                             .on_close = value_close));
  CHECK(old.calls == 1 && !exact.calls);
#define FIND(n) fio_io2_tls_sni_find(tls, .type = 10, .name = B(n))
  CHECK(FIND("www.example.com") == &exact);
  CHECK(FIND("WWW.EXAMPLE.COM") == &exact);
  CHECK(FIND("mail.example.com") == &wildcard);
  CHECK(FIND("a.example.com") == &wildcard);
  const char raw_name[] =
      {'a', '.', 'e', 'x', 'a', 'm', 'p', 'l', 'e', '.', 'c', 'o', 'm'};
  CHECK(fio_io2_tls_sni_find(
            tls,
            .type = 10,
            .name = ((fio_buf_info_s){.buf = (char *)raw_name,
                                      .len = sizeof(raw_name)})) == &wildcard);
  CHECK(FIND("averylongsingleleftlabel.example.com") == &wildcard);
  CHECK(FIND("mail.example.com.") == &first);
  CHECK(FIND("deep.mail.example.com") == &first);
  CHECK(FIND("example.com") == &first);
  CHECK(FIND("unmatched.test") == &first);
  CHECK(FIND("*.example.com") == &first); /* queries are not patterns */
  CHECK(!fio_io2_tls_sni_find(tls, .type = 11, .name = B("www.example.com")));
  CHECK(fio_io2_tls_env_get(tls, .type = 10, .name = B("www.example.com")) ==
        &exact);
  CHECK(!fio_io2_tls_env_get(tls, .type = 10, .name = B("WWW.EXAMPLE.COM")));
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 10,
                             .udata = &fallback,
                             .on_close = value_close));
  CHECK(!fio_io2_tls_sni_add(tls,
                             .type = 11,
                             .name = B("only.test"),
                             .udata = &second_type,
                             .on_close = value_close));
  CHECK(FIND("www.example.com") == &exact);
  CHECK(FIND("other.example.com") == &wildcard);
  CHECK(FIND("deep.other.example.com") == &fallback);
  CHECK(FIND("example.com") == &fallback);
  CHECK(FIND("mail.example.com.") == &fallback);
  CHECK(FIND("") == &fallback);
  CHECK(FIND("bad\0name") == &fallback);
  CHECK(FIND("bad\nname") == &fallback);
  CHECK(FIND("bad\200name") == &fallback);
  CHECK(FIND("*.example.com") == &fallback);
  CHECK(fio_io2_tls_sni_find(tls, .type = 11, .name = B("www.example.com")) ==
        &second_type);
  CHECK(!fio_io2_tls_sni_find(NULL, .type = 10, .name = B("www.example.com")));
  /* Fallback walks the shared env, skipping NULL values, not a hidden SNI map.
   */
  fio_io2_tls_env_set(tls,
                      .type = 13,
                      .name = B("null first"),
                      .on_close = value_close);
  fio_io2_tls_env_set(tls,
                      .type = 13,
                      .name = B("Generic Backend"),
                      .udata = &marker);
  fio_io2_tls_env_set(tls, .type = 13, .name = B("later"), .udata = &first);
  CHECK(fio_io2_tls_sni_find(tls, .type = 13, .name = B("unknown.test")) ==
        &marker);
  CHECK(!fio_io2_tls_sni_find(tls, .type = 14, .name = B("unknown.test")));

  char max_name[256];
  FIO_MEMSET(max_name, 'a', sizeof(max_name));
  CHECK(!fio_io2_tls_sni_add(
      tls,
      .type = 12,
      .name = ((fio_buf_info_s){.buf = max_name, .len = 255}),
      .udata = &marker));
  FIO_MEMSET(max_name, 'A', sizeof(max_name));
  CHECK(fio_io2_tls_sni_find(
            tls,
            .type = 12,
            .name = ((fio_buf_info_s){.buf = max_name, .len = 255})) ==
        &marker);
  CHECK(fio_io2_tls_sni_find(
            tls,
            .type = 10,
            .name = ((fio_buf_info_s){.buf = max_name, .len = 256})) ==
        &fallback);
  CHECK(fio_io2_tls_sni_find(
            tls,
            .type = 10,
            .name = ((fio_buf_info_s){.buf = NULL, .len = 1})) == &fallback);
  const fio_buf_info_s bad[] = {B("*"),
                                B("*."),
                                B("a*.test"),
                                B("*.*.test"),
                                B("a b"),
                                B("a\0b"),
                                B("a\nb"),
                                B("a\177b"),
                                B("a\200b"),
                                {.buf = NULL, .len = 1},
                                {.buf = max_name, .len = sizeof(max_name)}};
  for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    struct value_s rejected = {0};
    CHECK(fio_io2_tls_sni_add(tls,
                              .type = 10,
                              .name = bad[i],
                              .udata = &rejected,
                              .on_close = value_close) == -1);
    CHECK(rejected.calls == 1);
  }
  struct value_s rejected = {0};
  CHECK(fio_io2_tls_sni_add(NULL,
                            .name = B("valid.test"),
                            .udata = &rejected,
                            .on_close = value_close) == -1);
  CHECK(rejected.calls == 1);
  fio_io2_tls_s *dup = fio_io2_tls_dup(tls);
  fio_io2_tls_free(tls);
  CHECK(!first.calls && !wildcard.calls && !exact.calls && !fallback.calls);
  CHECK(fio_io2_tls_sni_find(dup, .type = 10, .name = B("WWW.example.com")) ==
        &exact);
  fio_io2_tls_free(dup);
  CHECK(first.calls == 1 && wildcard.calls == 1 && exact.calls == 1);
  CHECK(fallback.calls == 1 && second_type.calls == 1 && old.calls == 1);
#undef FIND
}

static int string_same(const char *a, const char *b) {
  return (!a || !b) ? a == b : !strcmp(a, b);
}
static void cert_same(fio_io2_tls_cert_s a, fio_io2_tls_cert_s b) {
  CHECK(string_same(a.server_name, b.server_name));
  CHECK(string_same(a.public_cert_file, b.public_cert_file));
  CHECK(string_same(a.private_key_file, b.private_key_file));
  CHECK(string_same(a.pk_password, b.pk_password));
}
struct visit_s {
  size_t certs, alpns, trusts;
};
static int each_cert(fio_io2_tls_each_s *args,
                     const char *name,
                     const char *cert,
                     const char *key,
                     const char *password) {
  struct visit_s *v = args->udata;
  fio_io2_tls_cert_s got;
  CHECK(!fio_io2_tls_cert(args->tls, v->certs, &got));
  cert_same(got, (fio_io2_tls_cert_s){name, cert, key, password});
  fio_io2_tls_env_set(args->tls,
                      .type = 31,
                      .name = B("certificate backend"),
                      .udata = &marker);
  ++v->certs;
  return 0;
}
static void selected(fio_io2_s *io) {
  (void)io;
  CHECK(0);
}
static int each_alpn(fio_io2_tls_each_s *args,
                     const char *name,
                     void (*on_selected)(fio_io2_s *)) {
  struct visit_s *v = args->udata;
  CHECK(string_same(name, "h2") && on_selected == selected);
  fio_io2_tls_env_set(args->tls,
                      .type = 31,
                      .name = B("alpn backend"),
                      .udata = &marker);
  ++v->alpns;
  return 0;
}
static int each_trust(fio_io2_tls_each_s *args, const char *file) {
  struct visit_s *v = args->udata;
  CHECK(string_same(file, "trust.pem"));
  fio_io2_tls_env_set(args->tls,
                      .type = 31,
                      .name = B("trust backend"),
                      .udata = &marker);
  ++v->trusts;
  return 0;
}
static int each_cert_stop(fio_io2_tls_each_s *args,
                          const char *name,
                          const char *cert,
                          const char *key,
                          const char *password) {
  (void)name;
  (void)cert;
  (void)key;
  (void)password;
  size_t *visits = args->udata;
  ++*visits;
  fio_io2_tls_env_set(args->tls,
                      .type = 31,
                      .name = B("stopped backend"),
                      .udata = &marker);
  return 1;
}
static void cert_failed(const fio_io2_tls_s *tls, size_t index) {
  fio_io2_tls_cert_s got = {"dirty", "dirty", "dirty", "dirty"};
  CHECK(fio_io2_tls_cert(tls, index, &got) == -1);
  CHECK(!got.server_name && !got.public_cert_file && !got.private_key_file &&
        !got.pk_password);
}
static void cert_test(void) {
  fio_io2_tls_s *tls = fio_io2_tls_new();
  CHECK(tls);
  CHECK(fio_io2_tls_cert_find(NULL, "name", 4) == SIZE_MAX);
  CHECK(fio_io2_tls_cert_find(tls, "name", 4) == SIZE_MAX);
  cert_failed(NULL, 0);
  cert_failed(tls, 0);
  CHECK(fio_io2_tls_cert(tls, 0, NULL) == -1);
  fio_io2_tls_cert_s expected[] = {
      {"www.example.com", "replacement.pem", "replacement.key", "new secret"},
      {"*.example.com", "wild.pem", "wild.key", NULL},
      {NULL, "default.pem", "default.key", NULL},
      {"last.test", "last.pem", "last.key", "last secret"},
  };
  CHECK(fio_io2_tls_cert_add(tls,
                             "WWW.Example.Com",
                             "old.pem",
                             "old.key",
                             "old secret") == tls);
  CHECK(fio_io2_tls_cert_find(tls, "unknown", 7) == 0);
  for (size_t i = 1; i < sizeof(expected) / sizeof(*expected); ++i)
    CHECK(
        fio_io2_tls_cert_add(tls,
                             i == 1 ? "*.Example.Com" : expected[i].server_name,
                             expected[i].public_cert_file,
                             expected[i].private_key_file,
                             expected[i].pk_password) == tls);
  CHECK(fio_io2_tls_cert_add(tls,
                             expected[0].server_name,
                             expected[0].public_cert_file,
                             expected[0].private_key_file,
                             expected[0].pk_password) == tls);
  CHECK(fio_io2_tls_cert_count(tls) == 4);
  for (size_t i = 0; i < sizeof(expected) / sizeof(*expected); ++i) {
    fio_io2_tls_cert_s got;
    CHECK(!fio_io2_tls_cert(tls, i, &got));
    cert_same(got, expected[i]); /* Builder stores lowercased server names. */
  }
  cert_failed(tls, 4);
  cert_failed(tls, SIZE_MAX);
#define CERT_FIND(s) fio_io2_tls_cert_find(tls, (s), sizeof(s) - 1)
  CHECK(CERT_FIND("www.example.com") == 0);
  CHECK(CERT_FIND("WWW.EXAMPLE.COM") == 0);
  CHECK(CERT_FIND("mail.example.com") == 1);
  CHECK(CERT_FIND("deep.mail.example.com") == 2);
  CHECK(CERT_FIND("example.com") == 2);
  CHECK(CERT_FIND("unknown.test") == 2);
  CHECK(CERT_FIND("LAST.TEST") == 3);
  CHECK(CERT_FIND("") == 2);
  CHECK(CERT_FIND("bad\0name") == 2);
  CHECK(CERT_FIND("*.example.com") == 2);
  CHECK(fio_io2_tls_cert_find(tls, NULL, 0) == 2);
  CHECK(fio_io2_tls_cert_find(tls, NULL, 1) == 2);
  char long_name[256];
  FIO_MEMSET(long_name, 'a', sizeof(long_name));
  CHECK(fio_io2_tls_cert_find(tls, long_name, sizeof(long_name)) == 2);
#undef CERT_FIND
  CHECK(fio_io2_tls_alpn_add(tls, "h2", selected) == tls);
  CHECK(fio_io2_tls_trust_add(tls, "trust.pem") == tls);
  size_t stopped = 0;
  CHECK(fio_io2_tls_each(tls, .udata = &stopped, .each_cert = each_cert_stop) ==
        -1);
  CHECK(stopped == 1);
  CHECK(fio_io2_tls_env_get(tls, .type = 31, .name = B("stopped backend")) ==
        &marker);
  struct visit_s visits = {0};
  CHECK(!fio_io2_tls_each(tls,
                          .udata = &visits,
                          .each_cert = each_cert,
                          .each_alpn = each_alpn,
                          .each_trust = each_trust));
  CHECK(visits.certs == 4 && visits.alpns == 1 && visits.trusts == 1);
  CHECK(fio_io2_tls_env_get(tls,
                            .type = 31,
                            .name = B("certificate backend")) == &marker);
  CHECK(fio_io2_tls_env_get(tls, .type = 31, .name = B("alpn backend")) ==
        &marker);
  CHECK(fio_io2_tls_env_get(tls, .type = 31, .name = B("trust backend")) ==
        &marker);
  fio_io2_tls_s *dup = fio_io2_tls_dup(tls);
  fio_io2_tls_free(tls);
  fio_io2_tls_cert_s got;
  CHECK(!fio_io2_tls_cert(dup, 3, &got));
  cert_same(got, expected[3]);
  CHECK(fio_io2_tls_alpn_add(dup, "http/1.1", NULL) == dup);
  CHECK(!fio_io2_tls_alpn_select(dup, "http/1.1", 8, NULL));
  fio_io2_tls_free(dup);
}

int main(void) {
  env_test();
  sni_test();
  cert_test();
  puts(
      "io2 TLS environments, SNI selection and certificate config views: PASS");
  return 0;
}
