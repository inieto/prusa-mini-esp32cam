#include "core/time.hpp"

#include <cstdio>
#include <cstdlib>

namespace core {
namespace {

constexpr int64_t kFirstPlausibleMs = 1'704'067'200'000;  // 2024-01-01: older means "never set"

bool is_alnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

}  // namespace

bool valid_utc_offset(int minutes) {
  return minutes >= -12 * 60 && minutes <= 14 * 60 && minutes % 15 == 0;
}

bool valid_ntp_server(std::string_view server) {
  if (server.empty() || server.size() > 63) return false;
  for (char c : server) {
    if (!is_alnum(c) && c != '-' && c != '.') return false;
  }
  return true;
}

std::string posix_tz(int utc_offset_min) {
  const int a = std::abs(utc_offset_min);
  char out[40];
  std::snprintf(out, sizeof out, "LOC%s%d:%02d", utc_offset_min > 0 ? "-" : "", a / 60, a % 60);
  return out;
}

std::optional<CivilTime> civil_time(int64_t unix_ms, int utc_offset_min) {
  if (unix_ms < kFirstPlausibleMs) return std::nullopt;
  using namespace std::chrono;
  const sys_seconds local{seconds{unix_ms / 1000 + int64_t{utc_offset_min} * 60}};
  const sys_days day = floor<days>(local);
  const year_month_day date{day};
  const hh_mm_ss time{local - day};
  return CivilTime{static_cast<uint16_t>(static_cast<int>(date.year())),
                   static_cast<uint8_t>(static_cast<unsigned>(date.month())),
                   static_cast<uint8_t>(static_cast<unsigned>(date.day())),
                   static_cast<uint8_t>(time.hours().count()),
                   static_cast<uint8_t>(time.minutes().count()),
                   static_cast<uint8_t>(time.seconds().count())};
}

std::string_view format_log_stamp(LogStamp& out, int64_t unix_ms, int utc_offset_min) {
  const auto t = civil_time(unix_ms, utc_offset_min);
  if (!t) return {};
  const int n = std::snprintf(out, sizeof out, "%04u-%02u-%02u %02u:%02u:%02u.%03u ", t->year,
                              t->month, t->day, t->hour, t->minute, t->second,
                              static_cast<unsigned>(unix_ms % 1000));
  return {out, n > 0 && static_cast<size_t>(n) < sizeof out ? static_cast<size_t>(n) : 0};
}

size_t log_uptime_length(std::string_view line) {
  if (line.size() < 2 || std::string_view{"EWIDV"}.find(line[0]) == std::string_view::npos ||
      !line.substr(1).starts_with(" (")) {
    return 0;
  }
  size_t i = 3;
  while (i < line.size() && line[i] >= '0' && line[i] <= '9') ++i;
  if (i == 3 || i >= line.size() || line[i] != ')') return 0;
  return i;  // " (1647)"
}

}  // namespace core
