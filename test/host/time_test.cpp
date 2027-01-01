#include "core/time.hpp"

#include <gtest/gtest.h>

using namespace core;

namespace {
constexpr int64_t kNewYearsEve = 1'798'844'172'345;  // 2027-01-01 22:56:12.345 UTC
}

TEST(Time, LogStampHasLocalDateTimeAndMillis) {
  LogStamp buffer;
  EXPECT_EQ(format_log_stamp(buffer, kNewYearsEve, -180), "2027-01-01 19:56:12.345 ");
  EXPECT_EQ(format_log_stamp(buffer, kNewYearsEve, 0), "2027-01-01 22:56:12.345 ");
}

TEST(Time, OffsetMovesTheDate) {
  const auto ahead = civil_time(kNewYearsEve, 330);  // 04:26 of the next day
  ASSERT_TRUE(ahead);
  EXPECT_EQ(ahead->day, 2);
  EXPECT_EQ(ahead->hour, 4);
  EXPECT_EQ(ahead->minute, 26);
  const auto behind = civil_time(1'798'761'600'000, -180);  // 2027-01-01 00:00 UTC
  ASSERT_TRUE(behind);
  EXPECT_EQ(behind->year, 2026);
  EXPECT_EQ(behind->month, 12);
  EXPECT_EQ(behind->day, 31);
  EXPECT_EQ(behind->hour, 21);
}

TEST(Time, UnsetClockGivesNoDate) {
  LogStamp buffer;
  EXPECT_FALSE(civil_time(5'000, -180));
  EXPECT_TRUE(format_log_stamp(buffer, 5'000, -180).empty());
}

TEST(Time, FindsTheUptimeInEspLogLines) {
  const std::string_view line = "I (1647) main: hi";
  const size_t n = log_uptime_length(line);
  EXPECT_EQ(std::string(line.substr(0, 1)) + std::string(line.substr(1 + n)), "I main: hi");
  for (std::string_view other : {"", "I", "I (", "I (12", "I () x", "I (1a) x", "Intro (1) x", "x (1) y"}) {
    EXPECT_EQ(log_uptime_length(other), 0u) << other;
  }
}

TEST(Time, PosixTzHasTheInvertedSign) {
  EXPECT_EQ(posix_tz(-180), "LOC3:00");
  EXPECT_EQ(posix_tz(330), "LOC-5:30");
  EXPECT_EQ(posix_tz(0), "LOC0:00");
}

TEST(Time, Validation) {
  EXPECT_EQ(TimeSettings{}.utc_offset_min, -180);
  for (int ok : {-720, -180, 0, 345, 840}) EXPECT_TRUE(valid_utc_offset(ok)) << ok;
  for (int bad : {-735, 855, 7}) EXPECT_FALSE(valid_utc_offset(bad)) << bad;
  EXPECT_TRUE(valid_ntp_server("pool.ntp.org"));
  EXPECT_TRUE(valid_ntp_server("192.168.0.1"));
  for (const char* bad : {"", "a b", "http://x", "x\r\n"}) EXPECT_FALSE(valid_ntp_server(bad)) << bad;
  EXPECT_FALSE(valid_ntp_server(std::string(64, 'a')));
}
