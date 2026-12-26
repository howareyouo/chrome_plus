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

#endif  // CHROME_PLUS_SRC_SCROLLPERSONALITY_H_
