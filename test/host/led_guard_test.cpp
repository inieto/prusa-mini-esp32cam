#include "core/led_guard.hpp"

#include <gtest/gtest.h>

using core::LedGuard;
using core::Millis;

TEST(LedGuard, NeverLitLongerThanFiveSeconds) {
  LedGuard g;
  ASSERT_TRUE(g.turn_on(Millis{1'000}));
  EXPECT_EQ(g.budget(Millis{1'000}), Millis{5'000});
  EXPECT_TRUE(g.turn_on(Millis{5'000}));  // asking again does not extend it
  EXPECT_EQ(g.budget(Millis{5'000}), Millis{1'000});
  EXPECT_EQ(g.budget(Millis{6'000}), Millis{0});
  EXPECT_EQ(g.budget(Millis{60'000}), Millis{0});
}

TEST(LedGuard, RestsTwiceAsLongAsItWasLit) {
  LedGuard g;
  g.turn_on(Millis{0});
  g.turn_off(Millis{5'000});
  EXPECT_EQ(g.wait(Millis{5'000}), Millis{10'000});
  EXPECT_FALSE(g.turn_on(Millis{14'999}));
  EXPECT_FALSE(g.lit());
  EXPECT_TRUE(g.turn_on(Millis{15'000}));
}

TEST(LedGuard, FastTogglingCannotBeatTheLimit) {
  LedGuard g;
  Millis lit{0};
  for (Millis t{0}; t < Millis{600'000}; t += Millis{100}) {  // on and off all the time
    if (g.lit()) {
      lit += Millis{100};
      g.turn_off(t);
    } else {
      g.turn_on(t, Millis{100});
    }
  }
  EXPECT_LE(lit, Millis{600'000 / 3 + 5'000});
}

TEST(LedGuard, AShortFlashNeedsOnlyItsOwnTime) {
  LedGuard g;
  g.turn_on(Millis{0});
  g.turn_off(Millis{2'000});
  EXPECT_FALSE(g.turn_on(Millis{2'000}));
  EXPECT_TRUE(g.turn_on(Millis{2'000}, Millis{2'200}));
}

TEST(LedGuard, TheLongestFlashWorksAtTheShortestInterval) {
  LedGuard g;
  for (Millis t{0}; t < Millis{300'000}; t += Millis{10'000}) {  // 2 s lead + 1.3 s capture
    ASSERT_TRUE(g.turn_on(t, Millis{4'000})) << t.count();
    g.turn_off(t + Millis{3'300});
  }
}
