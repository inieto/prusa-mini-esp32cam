#include "core/prusa_connect.hpp"

#include <cJSON.h>

#include <array>
#include <cctype>
#include <memory>

#include "core/base64.hpp"

namespace core::connect {
namespace {

struct JsonDeleter {
  void operator()(cJSON* json) const { cJSON_Delete(json); }
};
using JsonPtr = std::unique_ptr<cJSON, JsonDeleter>;

struct SchemeName {
  TriggerScheme scheme;
  std::string_view name;
};

constexpr std::array<SchemeName, 8> kSchemes = {{
    {TriggerScheme::TenSec, "TEN_SEC"},
    {TriggerScheme::ThirtySec, "THIRTY_SEC"},
    {TriggerScheme::SixtySec, "SIXTY_SEC"},
    {TriggerScheme::TenMin, "TEN_MIN"},
    {TriggerScheme::Manual, "MANUAL"},
    {TriggerScheme::EachLayer, "EACH_LAYER"},
    {TriggerScheme::FifthLayer, "FIFTH_LAYER"},
    {TriggerScheme::Gcode, "GCODE"},
}};

std::string_view string_field(const cJSON* object, const char* key) {
  const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
  return cJSON_IsString(item) && item->valuestring ? item->valuestring : std::string_view{};
}

void add_if_set(cJSON* object, const char* key, const std::string& value) {
  if (!value.empty()) cJSON_AddStringToObject(object, key, value.c_str());
}

constexpr size_t kMaxName = 32;
constexpr size_t kMaxFirmwareVersion = 16;
constexpr size_t kMaxHardwareVersion = 32;


// First `max` characters, not bytes: an accented name within the limit must stay whole.
std::string utf8_prefix(std::string_view text, size_t max) {
  size_t end = 0;
  for (size_t count = 0; end < text.size(); ++end) {
    const bool starts_character = (static_cast<unsigned char>(text[end]) & 0xC0) != 0x80;
    if (starts_character && count++ == max) break;
  }
  return std::string(text.substr(0, end));
}

}  // namespace

std::string legacy_fingerprint(const Mac& efuse_mac) {
  std::string id;
  for (uint8_t byte : efuse_mac) id += std::to_string(byte);
  id += " 00:00:00:00:00:00";
  return base64_encode({reinterpret_cast<const uint8_t*>(id.data()), id.size()});
}

bool is_valid_token(std::string_view token) {
  if (token.size() != kTokenLength) return false;
  for (char c : token) {
    if (!std::isalnum(static_cast<unsigned char>(c))) return false;
  }
  return true;
}

bool is_valid_fingerprint(std::string_view fingerprint) {
  if (fingerprint.size() < 16 || fingerprint.size() > 64) return false;
  for (char c : fingerprint) {
    if (c <= ' ' || c > '~') return false;  // printable, no spaces: it goes in a header
  }
  return true;
}

std::optional<TriggerScheme> parse_trigger_scheme(std::string_view text) {
  for (const auto& [scheme, name] : kSchemes) {
    if (name == text) return scheme;
  }
  return std::nullopt;
}

std::optional<Millis> interval_for(TriggerScheme scheme) {
  switch (scheme) {
    case TriggerScheme::TenSec: return Millis{10'000};
    case TriggerScheme::ThirtySec: return Millis{30'000};
    case TriggerScheme::SixtySec: return Millis{60'000};
    case TriggerScheme::TenMin: return Millis{600'000};
    default: return std::nullopt;  // layer/gcode/manual are only for printer-attached cameras
  }
}

Result<RemoteConfig> parse_remote_config(std::string_view body) {
  JsonPtr root(cJSON_ParseWithLength(body.data(), body.size()));
  if (!root || !cJSON_IsObject(root.get())) return fail(Errc::InvalidArgument);

  RemoteConfig remote;
  const cJSON* config = cJSON_GetObjectItemCaseSensitive(root.get(), "config");
  remote.name = std::string(string_field(config, "name"));
  remote.trigger_scheme = std::string(string_field(config, "trigger_scheme"));
  const cJSON* rotation = cJSON_GetObjectItemCaseSensitive(config, "rotation");
  if (cJSON_IsNumber(rotation)) remote.rotation = rotation->valueint;
  return remote;
}

std::string build_info_json(const CameraIdentity& identity, const NetworkSnapshot& network,
                            Size resolution, const RemoteConfig& remote) {
  JsonPtr root(cJSON_CreateObject());
  cJSON* config = cJSON_AddObjectToObject(root.get(), "config");
  add_if_set(config, "name",
             utf8_prefix(remote.name.empty() ? identity.name : remote.name, kMaxName));
  add_if_set(config, "trigger_scheme", remote.trigger_scheme);
  if (remote.rotation) cJSON_AddNumberToObject(config, "rotation", *remote.rotation);

  cJSON* res = cJSON_AddObjectToObject(config, "resolution");
  cJSON_AddNumberToObject(res, "width", resolution.width);
  cJSON_AddNumberToObject(res, "height", resolution.height);

  cJSON* net = cJSON_AddObjectToObject(config, "network_info");
  add_if_set(net, "wifi_mac", network.mac);
  add_if_set(net, "wifi_ipv4", network.ipv4);
  add_if_set(net, "wifi_ssid", network.ssid);

  cJSON* device = cJSON_AddObjectToObject(root.get(), "device");
  cJSON_AddStringToObject(device, "type", "ESP32");
  add_if_set(device, "manufacturer", std::string(identity.manufacturer));
  add_if_set(device, "model", identity.model);
  add_if_set(device, "firmware_version", identity.firmware.substr(0, kMaxFirmwareVersion));
  add_if_set(device, "hardware_version",
             std::string(identity.hardware.substr(0, kMaxHardwareVersion)));

  char* text = cJSON_PrintUnformatted(root.get());
  std::string out = text ? text : "";
  cJSON_free(text);
  return out;
}

Result<InfoResponse> parse_info_response(std::string_view body) {
  const Result<RemoteConfig> remote = parse_remote_config(body);
  if (!remote) return std::unexpected(remote.error());
  return InfoResponse{.trigger_scheme = parse_trigger_scheme(remote->trigger_scheme)};
}

std::string describe_error(std::string_view body) {
  constexpr size_t kMaxLength = 200;
  std::string out;
  JsonPtr root(cJSON_ParseWithLength(body.data(), body.size()));
  if (root && cJSON_IsObject(root.get())) {
    const auto add = [&out](std::string_view separator, std::string_view text) {
      if (text.empty()) return;
      if (!out.empty()) out += separator;
      out += text.substr(0, 60);
    };
    add("", string_field(root.get(), "errorCode"));
    const cJSON* detail =
        cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root.get(), "details"), 0);
    if (detail) {
      add(" ", string_field(detail, "field"));
      add(": ", string_field(detail, "message"));
    } else {
      add(": ", string_field(root.get(), "message"));
    }
    add(", request ", string_field(root.get(), "requestId"));
  }
  if (out.empty()) out = body.substr(0, kMaxLength);
  for (char& c : out) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';  // one log line, always
  }
  return out;
}

}  // namespace core::connect
