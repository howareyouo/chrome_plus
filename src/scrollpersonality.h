#ifndef CHROME_PLUS_SRC_SCROLLPERSONALITY_H_
#define CHROME_PLUS_SRC_SCROLLPERSONALITY_H_

#include <cmath>

// Chromium's "Windows Scrolling Personality" scrolled the mouse wheel by
// a percentage of the scroller instead of a fixed distance, and replaced the
// default scroll animation with an impulse one. Chrome 133 removed it as
// a battery regression, so neither its flag nor its switch exists. This puts
// the wheel half of it back in the browser process: it subclasses the window
// that hands wheel messages to a renderer, asks UI Automation how tall the
// scroller is, and sends the animation in as fractional wheel messages.
//
// Call it once from `ChromePlus`, which runs in the browser process.
void InstallScrollPersonality();

// The units a wheel message carries: one notch, or `WHEEL_DELTA`. Kept here so
// the arithmetic below builds without windows.h.
inline constexpr long kWheelDelta = 120;
// Chrome scrolls 100 pixels for a notch, which turns pixels into those units.
inline constexpr double kWheelUnitsPerPixel = 120.0 / 100.0;

// Chromium's impulse curve: quick at the start, easing out. `progress` runs
// from 0 to 1, and a `power` above 1 makes the last pixels slow enough to read
// as a stop rather than a jump.
inline double ImpulseProgress(double progress, double power) {
  return 1.0 - std::pow(1.0 - progress, power);
}

// An animation step that carries a whole notch would come back to the window
// procedure as a new scroll, so a step that lands on one moves a unit away
// from it. A pixel is about 1.2 units, so the shift is under a pixel.
inline long BiasDelta(long delta) {
  if (delta != 0 && delta % kWheelDelta == 0) {
    return delta + (delta > 0 ? 1 : -1);
  }
  return delta;
}

// The wheel distance of one notch, in pixels: a share of the visible
// scroller height (the viewport), never the whole document, so a notch means
// the same thing on a short page and a long one. `view_height` of 0 means
// UI Automation has not answered yet and falls back to Chrome's 100 pixels.
inline double NotchPixels(double view_height,
                          double percent,
                          double min_pixels,
                          double max_view_ratio) {
  if (view_height <= 0) {
    return 100.0;
  }
  double pixels = percent * view_height;
  if (pixels > view_height * max_view_ratio) {
    pixels = view_height * max_view_ratio;
  }
  if (pixels < min_pixels) {
    pixels = min_pixels;
  }
  return pixels;
}

// A notch that arrives before the last animation finished keeps what the old
// animation still owed, so quick notches add up instead of dropping the tail
// of each one. `max_distance` keeps a long spin from running away.
inline double AccumulateDistance(double fresh,
                                 double unsent_from_before,
                                 double max_distance) {
  double total = fresh + (unsent_from_before > 0 ? unsent_from_before : 0.0);
  if (total > max_distance) {
    total = max_distance;
  }
  return total;
}

#endif  // CHROME_PLUS_SRC_SCROLLPERSONALITY_H_
