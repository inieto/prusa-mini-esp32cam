// WiFi station with automatic reconnection, setup access point, mDNS and SNTP.
//
// If WiFi credentials exist but the station cannot connect for kFallbackDelay (wrong password,
// router gone, weak signal), the setup AP is brought up as well so the camera can be
// reconfigured without a serial cable. The station keeps retrying in the background, more
// slowly so the AP stays usable; once it connects and no client is on the AP, the AP is closed.
#pragma once

#include <esp_event.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/ports.hpp"
#include "device/settings_store.hpp"

namespace device {

struct ScanResult {
  std::string ssid;
  int8_t rssi;
  uint8_t channel;
  std::string_view auth;
};

class Network final : public core::NetworkInfo {
 public:
  // Starts STA if credentials exist, otherwise the setup AP "PrusaCam-XXXX" on 192.168.4.1.
  core::Result<void> start(const WifiCredentials& wifi, const std::string& ap_password);

  bool connected() const override { return connected_; }
  core::connect::NetworkSnapshot current() const override;
  bool setup_ap_active() const { return ap_active_; }
  bool station_configured() const { return have_sta_; }
  int ap_client_count() const;
  std::string mac_string() const;
  core::connect::Mac efuse_mac() const;

  void reconnect();  // drop and re-associate (recovery ladder step 2)
  void set_tx_power(uint8_t dbm);  // applies at once, no reconnect needed
  void set_ntp_server(const std::string& server);  // (re)starts SNTP and queries it at once
  // Uptime at the last answer from NTP in this run; empty if it has not answered yet.
  static std::optional<core::Millis> ntp_synced_at();
  std::vector<ScanResult> scan();  // blocking, ~2-3 s

 private:
  static void on_event(void* arg, esp_event_base_t base, int32_t id, void* data);
  static void on_fallback_timer(void* arg);
  static void on_retry_timer(void* arg);
  static void on_ap_close_timer(void* arg);
  void start_services(const std::string& hostname);
  void start_ap(bool keep_sta);
  void arm_fallback();
  void log_disconnect(const wifi_event_sta_disconnected_t& ev);

  std::atomic<bool> connected_{false};
  std::atomic<bool> ap_active_{false};
  bool have_sta_ = false;
  std::atomic<bool> fallback_ap_{false};  // AP raised because the station could not connect
  uint32_t failures_ = 0;                 // consecutive failed connection attempts
  std::string ap_password_;
  esp_timer_handle_t fallback_timer_ = nullptr;
  esp_timer_handle_t retry_timer_ = nullptr;
  esp_timer_handle_t ap_close_timer_ = nullptr;
  mutable std::mutex mutex_;
  std::string ip_;
  std::string ssid_;
  std::string ntp_server_;  // lwIP keeps a pointer to it, not a copy
};

class EspSystem final : public core::SystemControl {
 public:
  explicit EspSystem(Network& network) : network_(network) {}
  void reconnect_wifi() override { network_.reconnect(); }
  void reboot(core::RebootReason reason) override;

 private:
  Network& network_;
};

// Reason for the previous reset, combining esp_reset_reason() with our own requested reboots.
std::string_view last_reset_reason();

// Per-device secret for the setup AP, generated once from the hardware RNG and kept in NVS.
std::string setup_ap_password();

}  // namespace device
