#pragma once

#include "core/time.hpp"

namespace device {

struct EspClock final : core::Clock {
  core::Millis now() const override;
};

struct EspWallClock final : core::WallClock {
  std::optional<core::CivilTime> local_now() const override;
};

// Time zone shared by the wall clock and the log hook (which cannot take locks).
void set_utc_offset(int minutes);
int utc_offset();
int64_t unix_ms();  // near 0 until NTP sets the clock; it survives software resets

// Seeds and secrets come from the ESP32 hardware RNG (RF thermal noise + ring oscillator).
// The core's xorshift is only used for backoff jitter, seeded from here.
uint32_t hardware_random();

}  // namespace device
