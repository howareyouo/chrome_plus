#include "scrollpersonality.h"

#include <gtest/gtest.h>

namespace {

TEST(ImpulseProgress, StartsAndEndsAtTheEnds) {
  EXPECT_DOUBLE_EQ(ImpulseProgress(0.0, 2.6), 0.0);
  EXPECT_DOUBLE_EQ(ImpulseProgress(1.0, 2.6), 1.0);
}

TEST(ImpulseProgress, RunsAheadOfALineEarlyOn) {
  // The curve being ahead of a straight line early is what reads as a flick
  // that settles, rather than a slide that stops.
  EXPECT_GT(ImpulseProgress(0.5, 2.6), 0.7);
  EXPECT_LT(ImpulseProgress(0.5, 2.6), 1.0);
}

TEST(ImpulseProgress, NeverGoesBackwards) {
  double previous = 0.0;
  for (int step = 1; step <= 100; ++step) {
    const double progress =
        ImpulseProgress(static_cast<double>(step) / 100, 2.6);
    EXPECT_GE(progress, previous);
    previous = progress;
  }
}

TEST(ImpulseProgress, FramesAddUpToTheDistance) {
  // A frame is the difference between two steps of the curve, so the frames of
  // one animation have to add up to the distance asked for, or the page drifts.
  constexpr double kDistance = 240.0;
  constexpr int kFrames = 60;
  double sum = 0.0;
  double previous = 0.0;
  for (int frame = 1; frame <= kFrames; ++frame) {
    const double progress =
        ImpulseProgress(static_cast<double>(frame) / kFrames, 2.6);
    sum += kDistance * (progress - previous);
    previous = progress;
  }
  EXPECT_NEAR(sum, kDistance, 1e-9);
}

TEST(BiasDelta, LeavesOtherStepsAlone) {
  EXPECT_EQ(BiasDelta(0), 0);
  EXPECT_EQ(BiasDelta(17), 17);
  EXPECT_EQ(BiasDelta(-17), -17);
  EXPECT_EQ(BiasDelta(119), 119);
}

TEST(BiasDelta, MovesWholeNotchesOffTheNotch) {
  EXPECT_EQ(BiasDelta(kWheelDelta), kWheelDelta + 1);
  EXPECT_EQ(BiasDelta(-kWheelDelta), -kWheelDelta - 1);
  EXPECT_EQ(BiasDelta(2 * kWheelDelta), 2 * kWheelDelta + 1);
  EXPECT_EQ(BiasDelta(-3 * kWheelDelta), -3 * kWheelDelta - 1);
}

TEST(BiasDelta, NeverReturnsAWholeNotch) {
  // A whole notch would come back to the window procedure as a new scroll and
  // start an animation on top of this one.
  for (long delta = -10 * kWheelDelta; delta <= 10 * kWheelDelta; ++delta) {
    const long biased = BiasDelta(delta);
    if (delta != 0 && delta % kWheelDelta == 0) {
      EXPECT_NE(biased % kWheelDelta, 0) << delta;
    } else {
      EXPECT_EQ(biased, delta) << delta;
    }
  }
}

TEST(WheelUnitsPerPixel, MatchesChromesNotch) {
  EXPECT_DOUBLE_EQ(100.0 * kWheelUnitsPerPixel, static_cast<double>(kWheelDelta));
}

TEST(NotchPixels, TakesAShareOfTheVisibleScroller) {
  EXPECT_DOUBLE_EQ(NotchPixels(900.0, 0.15, 40.0, 0.85), 135.0);
  // A short scroller gets its floor, a tiny percentage never reaches zero.
  EXPECT_DOUBLE_EQ(NotchPixels(200.0, 0.05, 40.0, 0.85), 40.0);
}

TEST(NotchPixels, CapsAtTheViewRatioAndFallsBackWithoutMetrics) {
  EXPECT_DOUBLE_EQ(NotchPixels(900.0, 0.95, 40.0, 0.85), 765.0);
  EXPECT_DOUBLE_EQ(NotchPixels(0.0, 0.15, 40.0, 0.85), 100.0);
}

TEST(AccumulateDistance, KeepsWhatEarlierNotchesStillOwed) {
  EXPECT_DOUBLE_EQ(AccumulateDistance(162.0, 50.0, 1800.0), 212.0);
  EXPECT_DOUBLE_EQ(AccumulateDistance(162.0, -10.0, 1800.0), 162.0);
  EXPECT_DOUBLE_EQ(AccumulateDistance(162.0, 5000.0, 1800.0), 1800.0);
}

}  // namespace
