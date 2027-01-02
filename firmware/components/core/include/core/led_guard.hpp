// Keeps the flash LED from overheating: it has no heat sink and melted on a board left on. It may
// stay lit 5 s at most, and then rests twice as long as it was lit, so repeated use cannot add up
// to the same heat. Pure: the caller drives the pin.
#pragma once

#include "core/time.hpp"

namespace core {

class LedGuard {
 public:
  static constexpr Millis kMaxOn{5'000};
  static constexpr int kRestFactor = 2;

  // Light time left right now: shrinks while lit, recovers while off.
  Millis budget(Millis now) const;
  // Rest still needed before `needed` of light is available; zero when it already is.
  Millis wait(Millis now, Millis needed = kMaxOn) const;

  // False (and nothing changes) if less than `needed` is available. While already lit it only
  // reports true: asking again never extends the time.
  bool turn_on(Millis now, Millis needed = kMaxOn);
  void turn_off(Millis now);
  bool lit() const { return lit_; }

 private:
  Millis budget_ = kMaxOn;  // as of since_
  Millis since_{0};
  bool lit_ = false;
};

}  // namespace core
