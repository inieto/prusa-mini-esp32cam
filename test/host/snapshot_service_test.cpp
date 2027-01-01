#include "core/snapshot_service.hpp"

#include <gtest/gtest.h>

#include "fakes.hpp"

using core::ConnectState;
using core::Errc;
using core::Error;
using core::Millis;
using core::RebootReason;

namespace {

constexpr Millis kSec{1'000};
constexpr Millis kMin{60'000};

class SnapshotServiceTest : public ::testing::Test {
 protected:
  fakes::PoolStorage storage{3, 64};
  core::FramePool pool{storage.spans};
  fakes::ManualClock clock;
  fakes::FakeCamera camera{pool};
  fakes::FakeConnect connect;
  fakes::FakeNetwork network;
  fakes::FakeSystem system;
  fakes::CapturingLog log;

  core::SnapshotService make(core::SnapshotService::Options options = {}) {
    options.backoff.jitter_pct = 0;  // deterministic delays in assertions
    options.info_backoff.jitter_pct = 0;
    return core::SnapshotService({camera, connect, network, system, clock, log}, options,
                                 {.name = "cam", .firmware = "test"});
  }

  // Advance the clock one second at a time, ticking like the device task does.
  void run(core::SnapshotService& s, Millis duration) {
    for (Millis t{0}; t < duration; t += kSec) {
      s.tick();
      clock.advance(kSec);
    }
  }
};

TEST_F(SnapshotServiceTest, UploadsImmediatelyThenEveryInterval) {
  auto s = make({.default_interval = 30 * kSec});
  run(s, 61 * kSec);  // t = 0, 30, 60
  EXPECT_EQ(connect.uploads, 3u);
  EXPECT_EQ(s.status().state, ConnectState::Online);
  EXPECT_EQ(s.status().uploads_ok, 3u);
  EXPECT_TRUE(s.latest_frame());
}

TEST_F(SnapshotServiceTest, ObserversSeeEveryScheduledFrameEvenOffline) {
  struct Counter : core::FrameObserver {
    uint32_t frames = 0;
    void on_frame(const core::FrameRef& f) override { frames += f ? 1 : 0; }
  } counter;
  network.up = false;  // timelapse must keep recording while PrusaConnect is unreachable
  auto s = make({.default_interval = 30 * kSec});
  s.add_observer(counter);
  run(s, 61 * kSec);
  EXPECT_EQ(counter.frames, 3u);
  EXPECT_EQ(connect.uploads, 0u);
}

TEST_F(SnapshotServiceTest, UploadsOnlyWhilePrintingWithoutTriggeringRecovery) {
  struct Printer : core::PrinterInfo {
    core::PrinterPhase phase = core::PrinterPhase::Idle;
    core::PrinterJob job() const override { return {.phase = phase}; }
  } printer;
  auto s = make({.default_interval = 30 * kSec});
  s.set_printer(&printer);
  s.set_upload_only_while_printing(true);
  run(s, 2 * 60 * kMin);  // two idle hours
  EXPECT_EQ(connect.uploads, 0u);
  EXPECT_TRUE(s.status().uploads_paused);
  EXPECT_TRUE(system.reboots.empty());
  EXPECT_EQ(system.reconnects, 0u);
  EXPECT_TRUE(s.latest_frame());  // still capturing for the UI and the timelapse

  printer.phase = core::PrinterPhase::Printing;
  run(s, 61 * kSec);
  EXPECT_GE(connect.uploads, 2u);
  EXPECT_FALSE(s.status().uploads_paused);
}

TEST_F(SnapshotServiceTest, PreviewsUpdateTheLatestFrameWithoutUploadsOrObservers) {
  struct Counter : core::FrameObserver {
    uint32_t frames = 0;
    void on_frame(const core::FrameRef&) override { ++frames; }
  } counter;
  auto s = make({.default_interval = 30 * kSec});
  s.add_observer(counter);
  run(s, 1 * kSec);  // first scheduled capture
  const uint32_t uploads = connect.uploads;
  for (int i = 0; i < 10; ++i) s.capture_preview();
  EXPECT_EQ(camera.previews, 10u);
  EXPECT_EQ(connect.uploads, uploads);
  EXPECT_EQ(counter.frames, 1u);
  EXPECT_EQ(s.status().capture_failures, 0u);
  ASSERT_TRUE(s.latest_frame());
}

TEST_F(SnapshotServiceTest, FollowsTriggerSchemeFromPrusaConnect) {
  connect.info_results.push_back(std::string(R"({"config":{"trigger_scheme":"TEN_SEC"}})"));
  auto s = make({.default_interval = 60 * kSec});
  run(s, 31 * kSec);  // 0, 10, 20, 30
  EXPECT_EQ(connect.uploads, 4u);
  EXPECT_EQ(s.status().interval, 10 * kSec);
}

TEST_F(SnapshotServiceTest, InfoKeepsTheUsersTriggerScheme) {
  connect.remote_info = std::string(R"({"config":{"trigger_scheme":"TEN_MIN"}})");
  auto s = make();
  run(s, kSec);
  ASSERT_EQ(connect.info_bodies.size(), 1u);
  EXPECT_NE(connect.info_bodies[0].find(R"("trigger_scheme":"TEN_MIN")"), std::string::npos);
}

TEST_F(SnapshotServiceTest, NothingIsWrittenWhenTheCurrentInfoCannotBeRead) {
  connect.remote_info = std::unexpected(Error{Errc::HttpServer, 500});
  auto s = make();
  run(s, 5 * kMin);
  EXPECT_TRUE(connect.info_bodies.empty()) << "a blind PUT would reset the user's interval";
  EXPECT_GT(connect.uploads, 0u);
}

TEST_F(SnapshotServiceTest, BackendErrorsBackOffButNeverTouchWifi) {
  for (int i = 0; i < 100; ++i) connect.upload_results.push_back(Error{Errc::HttpServer, 503});
  auto s = make({.default_interval = 10 * kSec});
  run(s, 60 * kMin);
  EXPECT_EQ(s.status().state, ConnectState::ServerError);
  EXPECT_EQ(system.reconnects, 0u) << "the server answered: WiFi is healthy (fixes B1)";
  EXPECT_TRUE(system.reboots.empty());
  EXPECT_LT(connect.uploads, 25u) << "backoff must throttle retries";
}

TEST_F(SnapshotServiceTest, TransportOutageEscalatesReconnectThenReboot) {
  for (int i = 0; i < 1000; ++i) connect.upload_results.push_back(Error{Errc::Transport});
  connect.info_results.push_back(std::string("{}"));  // info ok at t=0 sets the baseline
  for (int i = 0; i < 1000; ++i) connect.info_results.push_back(std::unexpected(Error{Errc::Transport}));
  auto s = make({.default_interval = 10 * kSec});

  run(s, 4 * kMin);
  EXPECT_EQ(system.reconnects, 0u);
  run(s, 2 * kMin);
  EXPECT_EQ(system.reconnects, 1u);
  EXPECT_TRUE(system.reboots.empty());
  run(s, 25 * kMin);
  ASSERT_FALSE(system.reboots.empty());
  EXPECT_EQ(system.reboots.front(), RebootReason::ConnectivityLost);
  EXPECT_EQ(s.status().state, ConnectState::Offline);
}

TEST_F(SnapshotServiceTest, RejectedTokenStopsHammeringAndReports) {
  for (int i = 0; i < 100; ++i) connect.upload_results.push_back(Error{Errc::Unauthorized, 401});
  auto s = make({.default_interval = 10 * kSec});
  run(s, 10 * kMin + kSec);
  EXPECT_EQ(s.status().state, ConnectState::TokenRejected);
  EXPECT_EQ(connect.uploads, 3u);  // t = 0, 5 min, 10 min
  EXPECT_TRUE(system.reboots.empty());
}

TEST_F(SnapshotServiceTest, WifiDownForLongRebootsEventually) {
  auto s = make({.default_interval = 10 * kSec});
  run(s, 2 * kSec);
  network.up = false;
  run(s, 29 * kMin);
  EXPECT_TRUE(system.reboots.empty());
  run(s, 2 * kMin);
  EXPECT_FALSE(system.reboots.empty());
}

TEST_F(SnapshotServiceTest, NotConfiguredNeverUploadsNorReboots) {
  connect.is_configured = false;
  auto s = make();
  run(s, 2 * 60 * kMin);
  EXPECT_EQ(connect.uploads, 0u);
  EXPECT_TRUE(connect.info_bodies.empty());
  EXPECT_TRUE(system.reboots.empty());
  EXPECT_EQ(s.status().state, ConnectState::NotConfigured);
}

TEST_F(SnapshotServiceTest, CaptureFailureRetriesSoonWithoutUploading) {
  camera.failures.push_back(Error{Errc::Timeout});
  auto s = make({.default_interval = 30 * kSec});
  run(s, 6 * kSec);  // fail at 0, retry at 5
  EXPECT_EQ(camera.captures, 2u);
  EXPECT_EQ(connect.uploads, 1u);
  EXPECT_EQ(s.status().capture_failures, 1u);
}

TEST_F(SnapshotServiceTest, ManualRequestCapturesWithoutWaitingForInterval) {
  auto s = make({.default_interval = 60 * kSec});
  run(s, 2 * kSec);
  run(s, 10 * kSec);
  s.request_snapshot();
  run(s, kSec);
  EXPECT_EQ(connect.uploads, 2u);
}

TEST_F(SnapshotServiceTest, ManualRequestsStayUnderTheUploadRateLimit) {
  auto s = make({.default_interval = 60 * kSec});
  for (int i = 0; i < 60; ++i) {  // a tap every second for a minute
    s.request_snapshot();
    run(s, kSec);
  }
  EXPECT_EQ(connect.uploads, 6u);
}

TEST_F(SnapshotServiceTest, InfoIsSentAgainWhenTheResolutionOrTheAddressChange) {
  auto s = make();
  run(s, 5 * kSec);
  ASSERT_EQ(connect.info_bodies.size(), 1u);
  camera.current.resolution = core::Resolution::VGA;
  run(s, 5 * kSec);
  ASSERT_EQ(connect.info_bodies.size(), 2u);
  EXPECT_NE(connect.info_bodies[1].find(R"("width":640)"), std::string::npos);

  for (const char* ip : {"192.168.0.61", "192.168.0.99"}) {  // same address first: nothing to say
    network.up = false;
    run(s, 2 * kSec);
    network.up = true;
    network.ip = ip;
    run(s, 5 * kSec);
  }
  ASSERT_EQ(connect.info_bodies.size(), 3u);
  EXPECT_NE(connect.info_bodies[2].find("192.168.0.99"), std::string::npos);
}

TEST_F(SnapshotServiceTest, RotationIsReportedOnlyWhenSwitchedOn) {
  connect.remote_info = std::string(R"({"config":{"rotation":180}})");
  camera.current.rotation = core::Rotation::Deg90;
  auto s = make();
  s.set_report_rotation(false);  // as stored at boot: nothing of ours to remove
  const auto last_has = [&](const char* text) {
    return connect.info_bodies.back().find(text) != std::string::npos;
  };
  run(s, kSec);
  EXPECT_TRUE(last_has(R"("rotation":180)"));  // echoed

  s.set_report_rotation(true);
  run(s, kSec);
  EXPECT_TRUE(last_has(R"("rotation":90)"));
  camera.current.rotation = core::Rotation::Deg270;
  run(s, kSec);
  EXPECT_TRUE(last_has(R"("rotation":270)"));
  ASSERT_EQ(connect.info_bodies.size(), 3u);

  s.set_report_rotation(false);
  run(s, kSec);
  ASSERT_EQ(connect.info_bodies.size(), 4u);
  EXPECT_FALSE(last_has("rotation"));  // removed once, then PrusaConnect's own value rules again
  s.request_info_sync();
  run(s, kSec);
  EXPECT_TRUE(last_has(R"("rotation":180)"));
}

TEST_F(SnapshotServiceTest, InfoRetriesBackOff) {
  connect.remote_info = std::unexpected(Error{Errc::HttpServer, 500});
  auto s = make();
  run(s, 7 * kMin + kSec);  // t = 0, 1, 3, 7 min
  EXPECT_EQ(connect.info_reads, 4u);
  s.request_info_sync();  // a new token must not wait for the backoff
  run(s, kSec);
  EXPECT_EQ(connect.info_reads, 5u);
}

TEST_F(SnapshotServiceTest, PauseStopsTheCameraAndUploadsWithoutTriggeringRecovery) {
  auto s = make({.default_interval = 10 * kSec});
  run(s, kSec);
  s.request_pause(true);
  EXPECT_FALSE(s.paused());  // only the owning task may stop the camera
  run(s, 40 * kMin);
  s.capture_preview();
  EXPECT_TRUE(s.paused());
  EXPECT_TRUE(camera.suspended);
  EXPECT_EQ(connect.uploads, 1u);
  EXPECT_EQ(camera.captures, 1u);
  EXPECT_TRUE(system.reboots.empty());

  s.request_pause(false);
  run(s, kSec);
  EXPECT_FALSE(camera.suspended);
  EXPECT_EQ(connect.uploads, 2u);
}

TEST_F(SnapshotServiceTest, InfoIsRefreshedHourly) {
  auto s = make();
  run(s, 2 * 60 * kMin + kSec);
  EXPECT_EQ(connect.info_bodies.size(), 3u);  // t = 0, 1 h, 2 h
}

}  // namespace
