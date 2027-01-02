#include "core/led_guard.hpp"

#include <algorithm>

namespace core {

Millis LedGuard::budget(Millis now) const {
  const Millis elapsed = std::max(now - since_, Millis{0});
  return lit_ ? std::max(budget_ - elapsed, Millis{0})
              : std::min(budget_ + elapsed / kRestFactor, kMaxOn);
}

Millis LedGuard::wait(Millis now, Millis needed) const {
  return std::max((std::min(needed, kMaxOn) - budget(now)) * kRestFactor, Millis{0});
}

bool LedGuard::turn_on(Millis now, Millis needed) {
  if (lit_) return true;
  if (wait(now, needed) > Millis{0}) return false;
  budget_ = budget(now);
  since_ = now;
  lit_ = true;
  return true;
}

void LedGuard::turn_off(Millis now) {
  if (!lit_) return;
  budget_ = budget(now);
  since_ = now;
  lit_ = false;
}

}  // namespace core
