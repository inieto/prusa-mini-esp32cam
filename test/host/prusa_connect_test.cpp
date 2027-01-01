#include "core/prusa_connect.hpp"

#include <gtest/gtest.h>

#include "core/ports.hpp"

using namespace core::connect;

TEST(PrusaConnect, LegacyFingerprintMatchesDeployedCamera) {
  // Value read from the user's camera running v1.1.2 (MAC F8:B3:B7:A8:45:84).
  EXPECT_EQ(legacy_fingerprint({0xF8, 0xB3, 0xB7, 0xA8, 0x45, 0x84}),
            "MjQ4MTc5MTgzMTY4NjkxMzIgMDA6MDA6MDA6MDA6MDA6MDA=");
}

TEST(PrusaConnect, TokenValidation) {
  EXPECT_TRUE(is_valid_token("RyUXuOLc2N0Ttj572aq5"));
  EXPECT_FALSE(is_valid_token("RyUXuOLc2N0Ttj572aq"));     // 19 chars
  EXPECT_FALSE(is_valid_token("RyUXuOLc2N0Ttj572aq5X"));   // 21 chars
  EXPECT_FALSE(is_valid_token("RyUXuOLc2N0Ttj572a\r\n"));  // header injection
}

TEST(PrusaConnect, FingerprintValidation) {
  EXPECT_TRUE(is_valid_fingerprint("MjQ4MTc5MTgzMTY4NjkxMzIgMDA6MDA6MDA6MDA6MDA6MDA="));
  EXPECT_FALSE(is_valid_fingerprint("short"));
  EXPECT_FALSE(is_valid_fingerprint(std::string(65, 'a')));
  EXPECT_FALSE(is_valid_fingerprint("abcdefghijklmnop\r\nX-Evil: 1"));
}

TEST(PrusaConnect, TriggerSchemes) {
  EXPECT_EQ(parse_trigger_scheme("THIRTY_SEC"), TriggerScheme::ThirtySec);
  EXPECT_EQ(parse_trigger_scheme("bogus"), std::nullopt);
  EXPECT_EQ(interval_for(TriggerScheme::TenSec), core::Millis{10'000});
  EXPECT_EQ(interval_for(TriggerScheme::EachLayer), std::nullopt);
}

TEST(PrusaConnect, InfoJsonMatchesTheCameraServiceSchema) {
  // Exact body: the service rejects unknown keys at any level, so nothing extra may slip in.
  CameraIdentity id{.name = "cam \"1\"", .firmware = "1.2.0", .manufacturer = "M", .model = "X",
                    .hardware = "H"};
  NetworkSnapshot net{.connected = true, .ipv4 = "192.168.0.61", .ssid = "a\\b",
                      .mac = "F8:B3:B7:A8:45:84"};
  EXPECT_EQ(build_info_json(id, net, {800, 600}, {}),
            R"({"config":{"name":"cam \"1\"","resolution":{"width":800,"height":600},)"
            R"("network_info":{"wifi_mac":"F8:B3:B7:A8:45:84","wifi_ipv4":"192.168.0.61",)"
            R"("wifi_ssid":"a\\b"}},"device":{"type":"ESP32","manufacturer":"M","model":"X",)"
            R"("firmware_version":"1.2.0","hardware_version":"H"}})");
}

TEST(PrusaConnect, InfoJsonEchoesWhatTheUserChose) {
  const auto remote = parse_remote_config(
      R"({"config":{"name":"Taller","trigger_scheme":"EACH_LAYER","rotation":90},"device":{"type":null}})");
  ASSERT_TRUE(remote.has_value());
  const std::string json = build_info_json({.name = "host", .firmware = "1"}, {}, {1, 1}, *remote);
  EXPECT_NE(json.find(R"("name":"Taller","trigger_scheme":"EACH_LAYER","rotation":90)"),
            std::string::npos);
}

TEST(PrusaConnect, InfoJsonRespectsLengthLimits) {
  CameraIdentity id{.name = std::string(63, 'n'), .firmware = std::string(31, 'v')};
  const std::string json = build_info_json(id, {}, {1, 1}, {});
  EXPECT_NE(json.find("\"" + std::string(32, 'n') + "\""), std::string::npos);
  EXPECT_NE(json.find("\"" + std::string(16, 'v') + "\""), std::string::npos);
}

TEST(PrusaConnect, LongRemoteNamesAreCutByCharacter) {
  std::string name, expected;
  for (int i = 0; i < 40; ++i) name += "ñ";
  for (int i = 0; i < 32; ++i) expected += "ñ";
  const std::string json = build_info_json({}, {}, {1, 1}, {.name = name});
  EXPECT_NE(json.find("\"" + expected + "\""), std::string::npos);
}

TEST(PrusaConnect, ErrorReplyNamesTheFieldAndTheRequest) {
  EXPECT_EQ(describe_error(R"({"statusCode":422,"message":"Validation failed","errorCode":)"
                           R"("VALIDATION_ERROR","requestId":"ab-1","details":[{"field":)"
                           R"("config.name","message":"too long"}]})"),
            "VALIDATION_ERROR config.name: too long, request ab-1");
  EXPECT_EQ(describe_error(R"({"message":"Camera access denied","errorCode":"FORBIDDEN"})"),
            "FORBIDDEN: Camera access denied");
  EXPECT_EQ(describe_error("<html>\r\n429</html>"), "<html>  429</html>");
  EXPECT_EQ(describe_error(""), "");
}

TEST(PrusaConnect, LargestFrameFitsTheUploadLimit) {
  for (core::Resolution r : core::all_resolutions()) {
    EXPECT_LE(core::max_jpeg_size(r), kMaxSnapshotBytes);
  }
}

TEST(PrusaConnect, RateLimitIsTransientNotARejectedRequest) {
  EXPECT_EQ(core::classify_http_status(429), core::Errc::HttpServer);
  EXPECT_EQ(core::classify_http_status(422), core::Errc::HttpClient);
  EXPECT_EQ(core::classify_http_status(403), core::Errc::Unauthorized);
}

TEST(PrusaConnect, ParsesInfoResponse) {
  auto r = parse_info_response(R"({"config":{"name":"x","trigger_scheme":"SIXTY_SEC"}})");
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r->trigger_scheme, TriggerScheme::SixtySec);

  EXPECT_FALSE(parse_info_response("not json").has_value());
  auto empty = parse_info_response("{}");
  ASSERT_TRUE(empty.has_value());
  EXPECT_EQ(empty->trigger_scheme, std::nullopt);
}
