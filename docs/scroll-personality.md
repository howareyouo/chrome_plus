# Windows Scrolling Personality (`[scroll]`)

This adds Chromium's removed **Windows Scrolling Personality** mouse-wheel
feel to Chrome++'s single `version.dll`, using browser-process message
subclassing and UI Automation rather than modifying Chrome binaries.

Chrome 133 removed the original `WindowsScrollingPersonality` flag and switch.
With this module, a mouse-wheel notch scrolls by a percentage of the visible
scroller height and follows an impulse-style curve instead of Chrome's default
fixed-distance animation.

## Install

1. Download `version.dll` built by `scroll-ci.yml` from either:
   - the `ci-out` branch: `https://github.com/howareyouo/chrome_plus/raw/ci-out/version.dll`
   - the Actions artifact `version-x64-scroll` of a `Scroll Personality CI` run.
2. Put `version.dll` beside `chrome.exe` (or use `setdll` from Chrome++).
   Keep the matching `chrome++.ini` beside `chrome.exe` if you use one.
3. Start normal Google Chrome (x64). No command-line flag for WSP is needed
   because the module is on by default.

## Recommended setting

Chrome's own smooth-scrolling animation still animates the small wheel steps
this module sends. To keep the impulse curve clean, append
`--disable-smooth-scrolling` to `command_line` under `[general]` in
`chrome++.ini`:

```ini
[general]
command_line=--disable-smooth-scrolling
```

If `command_line` already has switches, add `--disable-smooth-scrolling` at
the end of that line. Touchpad two-finger scrolling is left alone.

## `[scroll]` settings

All keys are optional. Add a `[scroll]` section to `chrome++.ini` to tune them:

```ini
[scroll]
; 1 = on (default), 0 = off
enabled=1
; share of the visible scroller height per notch (0.01 - 0.60, default 0.15)
percent=0.15
; minimum pixels per notch, used on small scrollers (default 40)
min_pixels=40
; maximum share of the visible height in one notch (default 0.85)
max_view_ratio=0.85
; impulse curve power, higher settles faster at the end (1.2 - 6.0, default 2.6)
decay_power=2.6
; animation duration in ms (60 - 1200, default 250)
duration_ms=250
; animation frame rate (20 - 240, default 60)
fps=60
```

## What it does and does not touch

- Only whole notches (`WM_MOUSEWHEEL` with `delta` a multiple of 120) without
  Ctrl or Shift are intercepted. Ctrl+wheel zoom, Shift+wheel horizontal
  scrolling, and small touchpad deltas pass straight to Chrome.
- Keyboard scrolling (Space, arrows, Page Up/Down) is left to Chrome on purpose:
  at the browser window level it is not known whether focus is in page text, an
  input box, or a button, and intercepting keys would break those controls.
- Rapid wheel notches carry the unsent remainder of the previous animation into
  the next one, so quick scrolling accumulates distance.
- The scroller's visible height is read over UI Automation once per scroll
  burst (at most every 400 ms, on a worker thread). Before the first reading
  arrives, the notch uses Chrome's 100 px distance and animates it with the
  impulse curve.
