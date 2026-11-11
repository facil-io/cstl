/** Regression: fd access remains safe after HTTP connection detachment. */
#define FIO_HTTP
#include "test-helpers.h"

int main(void) {
  fio_http_s *h = fio_http_new();
  fio___http_connection_s c = {0};
  FIO_ASSERT(h, "HTTP handle allocation failed");
  FIO_ASSERT(fio___http_controller_get_fd(h) == (int)FIO_SOCKET_INVALID,
             "An unattached HTTP handle must return an invalid fd");
  fio_http_cdata_set(h, &c);
  FIO_ASSERT(fio___http_controller_get_fd(h) == (int)FIO_SOCKET_INVALID,
             "A detached HTTP handle must return an invalid fd");
  fio_http_cdata_set(h, NULL);
  fio_http_free(h);
  FIO_ASSERT(fio_io_fd(NULL) == FIO_SOCKET_INVALID,
             "NULL IO must return an invalid fd");
  return 0;
}
