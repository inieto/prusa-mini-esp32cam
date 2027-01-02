// esp32-camera adapter (OV2640, OV3660, OV5640). Only the task running SnapshotService calls
// capture()/apply(); other tasks use request_settings(), applied before the next capture
// (single owner, ADR-0003).
#pragma once

#include <esp_timer.h>

#include <atomic>
#include <mutex>
#include <optional>
#include <string>

#include "core/frame_pool.hpp"
#include "core/led_guard.hpp"
#include "core/ports.hpp"

namespace device {

class EspCamera final : public core::CameraPort {
 public:
  EspCamera(const core::WallClock& wall, const core::Clock& clock);

  // Starts the driver and detects the sensor. The frame pool is attached afterwards because its
  // slot size depends on the sensor's largest resolution.
  core::Result<void> init(const core::CameraSettings& settings);
  void attach_pool(core::FramePool& pool) { pool_ = &pool; }

  // Valid after init(): "OV2640", "OV3660", ... and the largest resolution we offer for it.
  const std::string& sensor_name() const { return sensor_name_; }
  core::Resolution max_resolution() const { return max_resolution_; }
  // Largest digital zoom (%) at a resolution; 100 when the sensor has no supported windowing.
  uint16_t max_zoom_pct(core::Resolution r) const;
  // Sharpness and denoise exist in the OV3660/OV5640 drivers, not in the OV2640 one.
  bool supports_sharpness() const;
  bool supports(core::Resolution r) const { return r <= max_resolution_; }

  core::Result<core::FrameRef> capture(core::CaptureKind kind = core::CaptureKind::Snapshot) override;
  core::Result<void> apply(const core::CameraSettings& settings) override;
  core::CameraSettings settings() const override;
  void suspend() override;
  core::Result<void> resume() override;

  // Thread-safe: queue new settings for the owning task.
  void request_settings(const core::CameraSettings& settings);
  // Thread-safe: manual light (independent of flash-on-capture). It goes off by itself after
  // LedGuard::kMaxOn; false when it has to rest before lighting up again.
  bool set_light(bool on);
  bool light() const { return light_on_; }
  // Time left before the light goes off by itself, and rest needed before it can go on.
  core::Millis light_time_left() const;
  core::Millis light_rest_left() const;

 private:
  core::Result<void> start_driver(core::Resolution resolution, uint8_t quality);
  void apply_sensor(const core::CameraSettings& settings);
  void set_led_duty(uint8_t percent);
  // Every way of lighting the LED goes through these two (led_mutex_ held).
  bool led_on(uint8_t percent, core::Millis needed);
  void led_off();
  bool begin_flash(const core::CameraSettings& settings);
  void end_flash();
  void cut_led();  // the time is up

  void detect_sensor();
  void apply_framing(const core::CameraSettings& settings);

  core::FramePool* pool_ = nullptr;
  const core::WallClock& wall_;
  const core::Clock& clock_;

  mutable std::mutex mutex_;  // guards pending_ and current_ copies
  core::CameraSettings current_{};
  std::optional<core::CameraSettings> pending_;
  bool driver_started_ = false;
  uint8_t fb_count_ = 2;
  uint8_t sensor_quality_ = 0;  // JPEG quality currently programmed in the sensor

  mutable std::mutex led_mutex_;  // guards the LED pin, led_guard_ and flashing_
  core::LedGuard led_guard_;
  esp_timer_handle_t led_timer_ = nullptr;
  std::atomic<bool> light_on_{false};
  bool flashing_ = false;
  uint32_t sequence_ = 0;
  std::string sensor_name_ = "unknown";
  core::Resolution max_resolution_ = core::Resolution::UXGA;
  uint16_t sensor_pid_ = 0;
  core::Size sensor_size_{1600, 1200};
  // What the sensor currently frames; reset whenever the driver restarts (it reprograms it).
  std::optional<core::SensorWindow> applied_window_;
  core::Resolution applied_resolution_ = core::Resolution::SVGA;
};

}  // namespace device
