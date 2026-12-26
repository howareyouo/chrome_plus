#ifndef CHROME_PLUS_SRC_SCROLLPERSONALITY_H_
#define CHROME_PLUS_SRC_SCROLLPERSONALITY_H_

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

#endif  // CHROME_PLUS_SRC_SCROLLPERSONALITY_H_
