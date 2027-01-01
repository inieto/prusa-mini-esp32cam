#include "device/clocks.hpp"

#include <esp_random.h>
#include <esp_timer.h>

#include <sys/time.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <ctime>

namespace device {
namespace {
std::atomic<int> g_utc_offset{core::TimeSettings{}.utc_offset_min};
}  // namespace

core::Millis EspClock::now() const { return core::Millis{esp_timer_get_time() / 1000}; }

void set_utc_offset(int minutes) {
  g_utc_offset = minutes;
  setenv("TZ", core::posix_tz(minutes).c_str(), 1);  // only for FATFS file dates
  tzset();
}
int utc_offset() { return g_utc_offset; }

int64_t unix_ms() {
  timeval tv{};
  gettimeofday(&tv, nullptr);
  return int64_t{tv.tv_sec} * 1000 + tv.tv_usec / 1000;
}

std::optional<core::CivilTime> EspWallClock::local_now() const {
  return core::civil_time(unix_ms(), utc_offset());
}

uint32_t hardware_random() { return esp_random(); }

}  // namespace device
