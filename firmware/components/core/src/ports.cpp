#include "core/ports.hpp"

namespace core {

Errc classify_http_status(int status) {
  if (status == 401 || status == 403) return Errc::Unauthorized;
  // 429: too many uploads per minute. Like a 5xx, waiting fixes it; the request itself is fine.
  if (status == 429) return Errc::HttpServer;
  if (status >= 500 && status <= 599) return Errc::HttpServer;
  return Errc::HttpClient;  // other 4xx, and anything unexpected (1xx/3xx)
}

}  // namespace core
