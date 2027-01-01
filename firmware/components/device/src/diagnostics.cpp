#include "device/diagnostics.hpp"

#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <nvs.h>

#include <esp_system.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/log_tail.hpp"
#include "core/time.hpp"
#include "device/clocks.hpp"

namespace device {
namespace {

// ---- log ring buffer ----
char* g_ring = nullptr;
size_t g_capacity = 0;
size_t g_head = 0;  // next write position
bool g_wrapped = false;
uint64_t g_total = 0;  // bytes ever written, for incremental readers (SD log)
portMUX_TYPE g_ring_lock = portMUX_INITIALIZER_UNLOCKED;
vprintf_like_t g_previous = nullptr;

// Last 6 KB of log in RTC slow memory: not initialised at boot, so it still holds the previous
// run's text after a panic, watchdog or software reset (ADR-0017).
RTC_NOINIT_ATTR core::LogTail::Storage g_rtc_storage;
core::LogTail g_rtc_tail{g_rtc_storage};
// Copy taken once at boot, in PSRAM: internal RAM is the scarce one.
char* g_previous_log = nullptr;
size_t g_previous_size = 0;

bool g_line_start = true;  // the WiFi library prints one line in several calls

// Call with g_ring_lock held.
void store(std::string_view text) {
  for (char c : text) {
    g_ring[g_head] = c;
    if (++g_head == g_capacity) {
      g_head = 0;
      g_wrapped = true;
    }
  }
  g_total += text.size();
  g_rtc_tail.append(text);
}

int tee_vprintf(const char* fmt, va_list args) {
  char line[256];
  va_list copy;
  va_copy(copy, args);
  int n = std::vsnprintf(line, sizeof line, fmt, copy);
  va_end(copy);
  if (n > 0 && g_ring) {
    if (n >= static_cast<int>(sizeof line)) {  // cut: keep the next line on its own
      n = sizeof line - 1;
      line[n - 1] = '\n';
    }
    core::LogStamp buffer;
    const std::string_view stamp = core::format_log_stamp(buffer, unix_ms(), utc_offset());
    portENTER_CRITICAL(&g_ring_lock);
    std::string_view text{line, static_cast<size_t>(n)};
    if (g_line_start && !stamp.empty()) {
      store(stamp);
      if (const size_t uptime = core::log_uptime_length(text); uptime > 0) {
        store(text.substr(0, 1));
        text.remove_prefix(1 + uptime);
      }
    }
    store(text);
    g_line_start = line[n - 1] == '\n';
    portEXIT_CRITICAL(&g_ring_lock);
  }
  return g_previous ? g_previous(fmt, args) : std::vprintf(fmt, args);
}

// ---- reset history ----
constexpr uint32_t kUptimeMagic = 0x5EC0A11D;
RTC_NOINIT_ATTR uint32_t g_uptime_magic;
RTC_NOINIT_ATTR uint32_t g_uptime_s;

struct StoredRecord {
  char reason[40];
  uint32_t uptime_s;
};
constexpr size_t kHistory = 8;

}  // namespace

void install_log_buffer(size_t capacity) {
  // After a power-on (which includes the board's reset button: it cuts the chip's supply) RTC
  // memory holds random bits; any other reset keeps it.
  const bool trust = esp_reset_reason() != ESP_RST_POWERON;
  const std::string previous = g_rtc_tail.take_previous(trust);
  if (!previous.empty()) {
    g_previous_log = static_cast<char*>(heap_caps_malloc(previous.size(), MALLOC_CAP_SPIRAM));
    if (g_previous_log) {
      std::memcpy(g_previous_log, previous.data(), previous.size());
      g_previous_size = previous.size();
    }
  }
  g_ring = static_cast<char*>(heap_caps_calloc(1, capacity, MALLOC_CAP_SPIRAM));
  if (!g_ring) return;
  g_capacity = capacity;
  g_previous = esp_log_set_vprintf(tee_vprintf);
}

std::string_view previous_log() { return {g_previous_log, g_previous_size}; }

std::string log_snapshot() {
  std::string out;
  if (!g_ring) return out;
  out.reserve(g_capacity);
  // Copy in two steps to keep the critical section short and allocation-free.
  std::string tmp(g_capacity, '\0');
  size_t head;
  bool wrapped;
  portENTER_CRITICAL(&g_ring_lock);
  std::memcpy(tmp.data(), g_ring, g_capacity);
  head = g_head;
  wrapped = g_wrapped;
  portEXIT_CRITICAL(&g_ring_lock);
  if (wrapped) {
    out.append(tmp, head, std::string::npos);
    const size_t first_line = out.find('\n');  // drop the partial oldest line
    out.erase(0, first_line == std::string::npos ? 0 : first_line + 1);
  }
  out.append(tmp, 0, head);
  return out;
}

std::string log_read_since(uint64_t& cursor) {
  std::string out;
  if (!g_ring) return out;
  portENTER_CRITICAL(&g_ring_lock);
  const uint64_t total = g_total;
  const uint64_t oldest = total > g_capacity ? total - g_capacity : 0;
  const uint64_t from = std::max(cursor, oldest);
  const size_t len = static_cast<size_t>(total - from);
  portEXIT_CRITICAL(&g_ring_lock);
  if (len == 0) {
    cursor = total;
    return out;
  }
  out.resize(len);  // allocate outside the critical section
  portENTER_CRITICAL(&g_ring_lock);
  // Re-read: more may have been written; copy exactly [from, from + len) if still in the ring.
  const uint64_t now_oldest = g_total > g_capacity ? g_total - g_capacity : 0;
  if (from >= now_oldest) {
    size_t pos = static_cast<size_t>(from % g_capacity);
    for (size_t i = 0; i < len; ++i) {
      out[i] = g_ring[pos];
      if (++pos == g_capacity) pos = 0;
    }
  } else {
    out.clear();  // overwritten while we allocated: skip, next call resumes at the oldest data
  }
  portEXIT_CRITICAL(&g_ring_lock);
  cursor = from + len;
  return out;
}

void note_uptime(uint32_t seconds) {
  g_uptime_s = seconds;
  g_uptime_magic = kUptimeMagic;
}

void record_boot(std::string_view reason) {
  const uint32_t previous_uptime = g_uptime_magic == kUptimeMagic ? g_uptime_s : 0;
  note_uptime(0);

  StoredRecord records[kHistory] = {};
  nvs_handle_t h;
  if (nvs_open("sys", NVS_READWRITE, &h) != ESP_OK) return;
  size_t len = sizeof records;
  if (nvs_get_blob(h, "resets", records, &len) != ESP_OK || len != sizeof records) {
    std::memset(records, 0, sizeof records);
  }
  std::memmove(&records[1], &records[0], sizeof(StoredRecord) * (kHistory - 1));
  std::snprintf(records[0].reason, sizeof records[0].reason, "%.*s",
                static_cast<int>(reason.size()), reason.data());
  records[0].uptime_s = previous_uptime;
  nvs_set_blob(h, "resets", records, sizeof records);
  nvs_commit(h);
  nvs_close(h);
}

std::vector<ResetRecord> reset_history() {
  std::vector<ResetRecord> out;
  StoredRecord records[kHistory] = {};
  nvs_handle_t h;
  if (nvs_open("sys", NVS_READONLY, &h) != ESP_OK) return out;
  size_t len = sizeof records;
  const bool ok = nvs_get_blob(h, "resets", records, &len) == ESP_OK && len == sizeof records;
  nvs_close(h);
  if (!ok) return out;
  for (const auto& r : records) {
    if (r.reason[0] == '\0') break;
    out.push_back({std::string(r.reason, strnlen(r.reason, sizeof r.reason)), r.uptime_s});
  }
  return out;
}

}  // namespace device
