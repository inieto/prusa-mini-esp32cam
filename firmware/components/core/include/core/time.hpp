// Time abstractions. Monotonic time drives all policies; wall time is only for labels.
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace core {

using Millis = std::chrono::milliseconds;  // monotonic, since boot

struct Clock {
  virtual ~Clock() = default;
  virtual Millis now() const = 0;
};

struct CivilTime {
  uint16_t year;
  uint8_t month, day, hour, minute, second;  // month 1-12
};

struct WallClock {
  virtual ~WallClock() = default;
  // In the configured time zone. Empty until NTP has synchronised at least once.
  virtual std::optional<CivilTime> local_now() const = 0;
};

struct TimeSettings {
  std::string ntp_server = "pool.ntp.org";  // geo-balanced, so the default suits any country
  // A fixed offset, without daylight saving rules: enough for labels, and no TZ database.
  int16_t utc_offset_min = -3 * 60;
  friend bool operator==(const TimeSettings&, const TimeSettings&) = default;
};
bool valid_utc_offset(int minutes);               // UTC-12:00 .. UTC+14:00, quarter hours
bool valid_ntp_server(std::string_view server);  // host name or IPv4 address

// POSIX TZ value for the C library, which FATFS uses to date files. Its sign is inverted.
std::string posix_tz(int utc_offset_min);

// Wall time at `unix_ms`; empty while the clock has clearly not been set.
std::optional<CivilTime> civil_time(int64_t unix_ms, int utc_offset_min);

// "2027-01-01 19:56:12.345 ", the prefix of every log line. Runs in the log hook, so it neither
// allocates nor locks. Returns an empty view while the clock has not been set.
using LogStamp = char[40];
std::string_view format_log_stamp(LogStamp& out, int64_t unix_ms, int utc_offset_min);

// ESP-IDF lines start with "I (1647) tag: ", the uptime in ms: redundant next to a date. Returns
// how many characters to skip after the level letter, 0 if the line does not look like that.
size_t log_uptime_length(std::string_view line);

}  // namespace core
