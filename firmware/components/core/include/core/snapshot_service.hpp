// Use case: keep PrusaConnect fed with fresh snapshots, recovering from failures without
// hurting the local network. Runs in a single task; the public "request" methods are safe to
// call from other tasks (e.g. the HTTP server).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>

#include "core/backoff.hpp"
#include "core/ports.hpp"
#include "core/printer.hpp"
#include "core/recovery.hpp"
#include "core/scheduler.hpp"

namespace core {

enum class ConnectState : uint8_t {
  NotConfigured,  // no token/fingerprint yet
  Starting,       // configured, first exchange pending
  Online,         // last exchange succeeded
  TokenRejected,  // 401/403: user must fix the token
  Rejected,       // other 4xx
  ServerError,    // 5xx
  Offline,        // server unreachable (DNS/TCP/TLS/timeout)
};

std::string_view to_string(ConnectState state);

struct ServiceStatus {
  ConnectState state = ConnectState::NotConfigured;
  uint32_t uploads_ok = 0;
  uint32_t uploads_failed = 0;
  uint32_t capture_failures = 0;
  std::optional<Millis> last_upload_ok_at;
  std::optional<Error> last_error;
  std::optional<Millis> interval;  // empty = manual
  std::optional<Millis> next_capture_at;
  Millis without_network_success{0};
  bool uploads_paused = false;  // "only while printing" and the printer is idle
};

class SnapshotService {
 public:
  struct Deps {
    CameraPort& camera;
    ConnectApi& connect;
    NetworkInfo& network;
    SystemControl& system;
    const Clock& clock;
    Log& log;
  };

  struct Options {
    std::optional<Millis> default_interval{30'000};
    Millis info_refresh{60 * 60'000};
    Backoff::Params info_backoff{.initial = Millis{60'000}, .max = Millis{30 * 60'000}};
    Millis min_upload_gap{10'000};  // the service takes 6 uploads per minute
    Millis capture_retry{5'000};
    Millis token_rejected_retry{5 * 60'000};
    Backoff::Params backoff{};
    ConnectivityRecovery::Params recovery{};
    uint32_t seed = 1;
  };

  SnapshotService(Deps deps, Options options, connect::CameraIdentity identity);

  // Wiring, before the owning task starts (not thread-safe). Observers see every scheduled
  // capture, uploaded or not. Up to kMaxObservers.
  void add_observer(FrameObserver& observer);
  static constexpr size_t kMaxObservers = 4;
  void set_printer(const PrinterInfo* printer) { printer_ = printer; }

  // Thread-safe: upload to PrusaConnect only while the printer is busy (PrintActivity rules).
  // Frames are still captured on schedule for the web UI and the timelapse.
  void set_upload_only_while_printing(bool on) { only_while_printing_ = on; }

  // Thread-safe: tell PrusaConnect the camera's rotation instead of keeping the value it has.
  // Switching it off removes the value we sent.
  void set_report_rotation(bool on) {
    if (report_rotation_.exchange(on) != on) clear_rotation_ = !on;
  }

  // Drive from the owning task roughly once per second.
  void tick();

  // Owning task only: a flash-less capture (Still for Refresh, Preview for the live view) that
  // becomes the latest frame without uploads or observers. Errors are not counted: a busy pool
  // just means the stream skips a frame.
  void capture_preview(CaptureKind kind = CaptureKind::Preview);

  // Thread-safe requests.
  void request_snapshot() { snapshot_requested_ = true; }
  void request_info_sync() { info_requested_ = true; }
  // A fresh local frame for the web UI (no upload): served by the owning task within ~100 ms.
  void request_preview() { preview_requested_ = true; }
  bool consume_preview_request() { return preview_requested_.exchange(false); }
  // Stops the camera and every exchange with PrusaConnect (e.g. while flash is being rewritten).
  // The owning task does it on its next tick: wait for paused().
  void request_pause(bool on) { pause_requested_ = on; }
  bool paused() const { return paused_; }
  FrameRef latest_frame() const;
  ServiceStatus status() const;

 private:
  // What PrusaConnect was last told and can change at run time.
  struct Reported {
    Resolution resolution;
    std::string ipv4, ssid;
    std::optional<int> rotation;  // empty = not ours to report
    bool operator==(const Reported&) const = default;
  };

  void run_recovery(Millis now);
  void apply_pause(Millis now);
  std::optional<int> own_rotation() const;
  void resync_if_changed(bool online);
  void sync_info(Millis now);
  void take_and_publish(Millis now);
  void record_failure(Millis now, Error error);
  void set_state(ConnectState state);

  Deps deps_;
  Options options_;
  connect::CameraIdentity identity_;

  SnapshotScheduler scheduler_;
  Backoff backoff_;
  Backoff info_backoff_;
  ConnectivityRecovery recovery_;
  std::optional<Millis> next_info_at_;  // empty = sync as soon as possible
  std::optional<Reported> reported_;    // empty until a sync succeeds
  bool was_online_ = false;
  std::optional<Millis> last_upload_at_;  // attempts, successful or not
  std::array<FrameObserver*, kMaxObservers> observers_{};
  size_t observer_count_ = 0;

  const PrinterInfo* printer_ = nullptr;
  PrintActivity activity_;
  std::atomic<bool> only_while_printing_{false};
  std::atomic<bool> report_rotation_{false};
  std::atomic<bool> clear_rotation_{false};
  std::atomic<bool> snapshot_requested_{false};
  std::atomic<bool> info_requested_{false};
  std::atomic<bool> preview_requested_{false};
  std::atomic<bool> pause_requested_{false};
  std::atomic<bool> paused_{false};

  mutable std::mutex mutex_;  // guards status_ and latest_
  ServiceStatus status_;
  FrameRef latest_;
};

}  // namespace core
