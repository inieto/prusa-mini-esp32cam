// Prusa Camera Service API (camera-service.prusa3d.com/docs, ADR-0018), the way into
// PrusaConnect: pure encoding/decoding.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/camera_settings.hpp"
#include "core/error.hpp"
#include "core/time.hpp"

namespace core::connect {

inline constexpr std::string_view kDefaultHost = "camera-service.prusa3d.com";
inline constexpr std::string_view kSnapshotPath = "/v1/snapshot";
inline constexpr std::string_view kInfoPath = "/v1/camera-info";
inline constexpr size_t kTokenLength = 20;
inline constexpr size_t kMaxSnapshotBytes = 1'000'000;  // larger uploads get 413

using Mac = std::array<uint8_t, 6>;

// Fingerprint exactly as Prusa-Firmware-ESP32-Cam v1.1.2 computes it. That firmware read the
// MAC before WiFi started, so it always embedded "00:00:00:00:00:00"; reproducing it keeps
// cameras already registered in PrusaConnect working after migration.
std::string legacy_fingerprint(const Mac& efuse_mac);

bool is_valid_token(std::string_view token);
bool is_valid_fingerprint(std::string_view fingerprint);  // 16..64 chars per the API

enum class TriggerScheme : uint8_t {
  TenSec, ThirtySec, SixtySec, TenMin, Manual, EachLayer, FifthLayer, Gcode,
};

std::optional<TriggerScheme> parse_trigger_scheme(std::string_view text);
// Interval to honour for a scheme; empty for schemes an OTHER camera cannot follow.
std::optional<Millis> interval_for(TriggerScheme scheme);

struct CameraIdentity {
  std::string name;
  std::string firmware;
  std::string_view manufacturer = "PrusaCam byClaude";
  std::string model = "ESP32-CAM AI Thinker";  // with the detected sensor, see main.cpp
  std::string_view hardware = "ESP32-CAM AI Thinker";
};

struct NetworkSnapshot {
  bool connected = false;
  std::string ipv4;
  std::string ssid;
  std::string mac;  // "AA:BB:CC:DD:EE:FF"
  int8_t rssi = 0;
};

// What the user may have chosen in PrusaConnect. A PUT replaces the whole config and an omitted
// trigger_scheme falls back to THIRTY_SEC, so these must be read first and echoed untouched.
struct RemoteConfig {
  std::string name;
  std::string trigger_scheme;  // raw: also schemes this firmware cannot follow
  std::optional<int> rotation;
};

Result<RemoteConfig> parse_remote_config(std::string_view body);  // GET /v1/camera-info

// Body for PUT /v1/camera-info. The service rejects unknown keys and out-of-range lengths (422).
std::string build_info_json(const CameraIdentity& identity, const NetworkSnapshot& network,
                            Size resolution, const RemoteConfig& remote);

struct InfoResponse {
  std::optional<TriggerScheme> trigger_scheme;
};

Result<InfoResponse> parse_info_response(std::string_view body);

// One log line from an error reply: code, first offending field and request id (what Prusa support
// asks for). The upload gateway answers without JSON: then, the start of the body as it is.
std::string describe_error(std::string_view body);

}  // namespace core::connect
