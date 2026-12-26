#include "scrollpersonality.h"

// windows.h defines `min` and `max` as macros, which would take `std::clamp`
// and `std::min` apart.
#define NOMINMAX

#include <uiautomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

#include "com_initializer.h"
#include "config.h"
#include "debuglog.h"

namespace {

using Microsoft::WRL::ComPtr;

// Chrome's top-level browser window and the child that hosts one renderer.
// A wheel message goes to the child, so the animation has to take it there.
constexpr wchar_t kBrowserWindowClass[] = L"Chrome_WidgetWin_1";
constexpr wchar_t kRenderHostWindowClass[] = L"Chrome_RenderWidgetHostHWND";

// Chrome scrolls 100 pixels for a wheel notch of 120, which is what turns
// pixels into the wheel units the messages below carry.
constexpr double kWheelUnitsPerPixel = 120.0 / 100.0;

// The numbers of a renderer stay fresh this long after its last wheel message.
constexpr ULONGLONG kFreshMs = 3000;
// Renderer hosts appear and vanish as tabs and frames come and go.
constexpr ULONGLONG kScanIntervalMs = 1500;
// UI Automation costs a cross-process call, so one read per scroll is enough.
constexpr ULONGLONG kProbeIntervalMs = 400;

// What UI Automation says about one renderer host.
struct Metrics {
  double view_height = 0;      // pixels of the scroller that show at once
  double scroller_height = 0;  // pixels of the whole scroller
  ULONGLONG read_ticks = 0;
};

struct Host {
  HWND window = nullptr;
  WNDPROC original_proc = nullptr;
  Metrics metrics;
};

// One wheel message turned into an animation. `distance` and `sent` are wheel
// units: 120 of them make a notch, and `carry` holds the fraction of a unit
// that a single message cannot express.
struct Animation {
  HWND window = nullptr;
  LPARAM lparam = 0;
  double distance = 0;
  double sent = 0;
  double carry = 0;
  ULONGLONG start_ticks = 0;
  bool active = false;
};

// The browser's UI thread starts an animation and the worker thread steps it,
// so both go through this lock. It is never held across a call that sends
// a message to a window of this thread, which would deadlock.
std::mutex g_mutex;
std::vector<Host> g_hosts;
std::vector<Animation> g_animations;

// Read by the worker without the lock.
std::atomic<HWND> g_last_window{nullptr};
std::atomic<ULONGLONG> g_last_wheel_ticks{0};

HANDLE g_stop_event = nullptr;

struct Settings {
  bool enabled = false;
  double percent = 0.05;
  double min_pixels = 40;
  double max_view_ratio = 0.85;
  double decay_power = 2.6;
  int duration_ms = 250;
  int frame_ms = 16;
};

Settings LoadSettings() {
  Settings settings;
  settings.enabled = config.scroll_personality;
  settings.percent = std::clamp(config.scroll_percent, 0.01, 0.60);
  settings.min_pixels = std::clamp(config.scroll_min_pixels, 1.0, 2000.0);
  settings.max_view_ratio =
      std::clamp(config.scroll_max_view_ratio, 0.2, 1.0);
  settings.decay_power = std::clamp(config.scroll_decay_power, 1.2, 6.0);
  settings.duration_ms = std::clamp(config.scroll_duration_ms, 60, 1200);
  settings.frame_ms =
      std::max(1, 1000 / std::clamp(config.scroll_fps, 20, 240));
  return settings;
}

// The chrome++.ini values are read once, when the engine starts.
const Settings& GetSettings() {
  static const Settings settings = LoadSettings();
  return settings;
}

// Chromium's impulse curve: quick at the start, easing out. A `power` above 1
// makes the last pixels slow enough to read as a stop rather than a jump.
double ImpulseProgress(double progress, double power) {
  return 1.0 - std::pow(1.0 - progress, power);
}

// Returns the window procedure to pass messages to, and copies what the worker
// last read for `window` into `metrics`.
WNDPROC OriginalProc(HWND window, Metrics* metrics) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Host& host : g_hosts) {
    if (host.window == window) {
      if (metrics) {
        *metrics = host.metrics;
      }
      return host.original_proc;
    }
  }
  return nullptr;
}

void ForgetHost(HWND window) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::erase_if(g_hosts,
                [window](const Host& host) { return host.window == window; });
  std::erase_if(g_animations, [window](const Animation& animation) {
    return animation.window == window;
  });
}

// Sends one frame of `animation`, `units` wheel units, keeping the fraction
// a message cannot carry for the frame after.
void SendStep(Animation& animation, double units) {
  const double carried = animation.carry + units;
  const long whole = static_cast<long>(std::lround(carried));
  animation.carry = carried - static_cast<double>(whole);
  if (whole == 0) {
    return;
  }
  long delta = whole;
  // A message that carries a whole notch would come back to this window
  // procedure as a new scroll; a unit either way keeps it out.
  if (delta % WHEEL_DELTA == 0) {
    delta += delta > 0 ? 1 : -1;
  }
  delta = std::clamp<long>(delta, -32768, 32767);
  ::PostMessageW(animation.window, WM_MOUSEWHEEL,
                 MAKEWPARAM(0, static_cast<WORD>(static_cast<short>(delta))),
                 animation.lparam);
}

// Whether a wheel message is one this module takes over.
bool ShouldStartScroll(int delta) {
  // A touchpad sends less than a notch per message, and Chrome animates those
  // itself already.
  if (delta == 0 || delta % WHEEL_DELTA != 0) {
    return false;
  }
  // Ctrl turns the wheel into zoom, and Shift into sideways scrolling.
  if (::GetKeyState(VK_CONTROL) < 0 || ::GetKeyState(VK_SHIFT) < 0) {
    return false;
  }
  return true;
}

void StartScroll(HWND window,
                 int delta,
                 LPARAM lparam,
                 const Metrics& metrics,
                 const Settings& settings) {
  // Without fresh numbers, keep the 100 pixels a notch Chrome scrolls and
  // animate only the motion.
  double pixels_per_notch = 100.0;
  const ULONGLONG now = ::GetTickCount64();
  const bool fresh = metrics.read_ticks != 0 &&
                     now - metrics.read_ticks < kFreshMs &&
                     metrics.scroller_height > 0;
  if (settings.percent > 0 && fresh) {
    pixels_per_notch = settings.percent * metrics.scroller_height;
    // A notch that jumps most of the page reads as a page down rather than
    // a scroll, so the animation keeps part of the scroller in view.
    pixels_per_notch = std::min(pixels_per_notch,
                                metrics.view_height * settings.max_view_ratio);
    pixels_per_notch = std::max(pixels_per_notch, settings.min_pixels);
  }

  const double notches = static_cast<double>(delta) / WHEEL_DELTA;
  const double distance = notches * pixels_per_notch * kWheelUnitsPerPixel;

  std::lock_guard<std::mutex> lock(g_mutex);
  for (Animation& animation : g_animations) {
    if (animation.window == window) {
      // A new notch replaces the one before it, as a second flick would.
      animation.active = false;
    }
  }
  Animation animation;
  animation.window = window;
  animation.lparam = lparam;
  animation.distance = distance;
  animation.start_ticks = now;
  animation.active = true;
  g_animations.push_back(animation);

  g_last_window.store(window);
  g_last_wheel_ticks.store(now);
}

LRESULT CALLBACK RenderHostProc(HWND window,
                                UINT message,
                                WPARAM wparam,
                                LPARAM lparam);

void SubclassRenderHost(HWND window) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Host& host : g_hosts) {
    if (host.window != window) {
      continue;
    }
    // Chrome puts its own procedure back after a renderer swap, so taking the
    // hook again is what keeps the animation on that tab.
    const LONG_PTR current_proc = ::GetWindowLongPtrW(window, GWLP_WNDPROC);
    if (current_proc == reinterpret_cast<LONG_PTR>(&RenderHostProc)) {
      return;
    }
    ::SetLastError(0);
    if (::SetWindowLongPtrW(window, GWLP_WNDPROC,
                            reinterpret_cast<LONG_PTR>(&RenderHostProc)) == 0 &&
        ::GetLastError() != 0) {
      return;
    }
    host.original_proc = reinterpret_cast<WNDPROC>(current_proc);
    return;
  }

  ::SetLastError(0);
  const LONG_PTR previous_proc =
      ::SetWindowLongPtrW(window, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(&RenderHostProc));
  if (previous_proc == 0 && ::GetLastError() != 0) {
    DebugLog(L"Scroll: can't subclass the renderer host");
    return;
  }
  g_hosts.push_back(
      Host{window, reinterpret_cast<WNDPROC>(previous_proc), Metrics{}});
  DebugLog(L"Scroll: subclassed renderer host {}",
           static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(window)));
}

bool IsBrowserWindow(HWND window) {
  if (!window) {
    return false;
  }
  DWORD process_id = 0;
  ::GetWindowThreadProcessId(window, &process_id);
  if (process_id != ::GetCurrentProcessId()) {
    return false;
  }
  std::array<wchar_t, 64> class_name{};
  const int length = ::GetClassNameW(window, class_name.data(),
                                     static_cast<int>(class_name.size()));
  if (length <= 0) {
    return false;
  }
  return std::wstring_view(class_name.data(), static_cast<std::size_t>(length)) ==
         kBrowserWindowClass;
}

BOOL CALLBACK SubclassRenderHosts(HWND window, LPARAM) {
  std::array<wchar_t, 64> class_name{};
  const int length = ::GetClassNameW(window, class_name.data(),
                                     static_cast<int>(class_name.size()));
  if (length > 0 &&
      std::wstring_view(class_name.data(),
                        static_cast<std::size_t>(length)) ==
          kRenderHostWindowClass) {
    SubclassRenderHost(window);
  }
  return TRUE;
}

BOOL CALLBACK ScanBrowserWindows(HWND window, LPARAM) {
  if (IsBrowserWindow(window)) {
    ::EnumChildWindows(window, &SubclassRenderHosts, 0);
  }
  return TRUE;
}

ComPtr<IUIAutomationScrollPattern> ScrollPatternOf(IUIAutomationElement* element) {
  ComPtr<IUIAutomationScrollPattern> pattern;
  if (!element ||
      FAILED(element->GetCurrentPatternAs(
          UIA_ScrollPatternId, IID_PPV_ARGS(pattern.GetAddressOf()))) ||
      !pattern) {
    pattern.Reset();
  }
  return pattern;
}

// The renderer host carries no scroll pattern; the document inside it does.
ComPtr<IUIAutomationElement> FindDocument(IUIAutomation* automation,
                                          IUIAutomationElement* parent) {
  VARIANT value;
  ::VariantInit(&value);
  value.vt = VT_I4;
  value.lVal = UIA_DocumentControlTypeId;

  ComPtr<IUIAutomationCondition> condition;
  ComPtr<IUIAutomationElement> document;
  if (SUCCEEDED(automation->CreatePropertyCondition(
          UIA_ControlTypePropertyId, value, condition.GetAddressOf())) &&
      condition) {
    parent->FindFirst(TreeScope_Descendants, condition.Get(),
                      document.GetAddressOf());
  }
  ::VariantClear(&value);
  return document;
}

void ReadMetrics(IUIAutomation* automation, HWND window) {
  ComPtr<IUIAutomationElement> host;
  if (FAILED(automation->ElementFromHandle(window, host.GetAddressOf())) ||
      !host) {
    return;
  }

  ComPtr<IUIAutomationElement> scrolled = host;
  ComPtr<IUIAutomationScrollPattern> pattern = ScrollPatternOf(host.Get());
  if (!pattern) {
    scrolled = FindDocument(automation, host.Get());
    if (!scrolled) {
      return;
    }
    pattern = ScrollPatternOf(scrolled.Get());
    if (!pattern) {
      return;
    }
  }

  // The share of the scroller that is on screen, as Chrome's own scrollbar
  // shows it.
  double view_percent = 0;
  if (FAILED(pattern->get_CurrentVerticalViewSize(&view_percent)) ||
      view_percent <= 0 || view_percent > 100) {
    return;
  }

  RECT rect{};
  if (FAILED(scrolled->get_CurrentBoundingRectangle(&rect))) {
    return;
  }
  const double view_height = static_cast<double>(rect.bottom - rect.top);
  if (view_height < 80) {
    return;
  }
  const double scroller_height = view_height * 100.0 / view_percent;
  if (scroller_height < view_height) {
    return;
  }

  std::lock_guard<std::mutex> lock(g_mutex);
  for (Host& entry : g_hosts) {
    if (entry.window == window) {
      entry.metrics.view_height = view_height;
      entry.metrics.scroller_height = scroller_height;
      entry.metrics.read_ticks = ::GetTickCount64();
      return;
    }
  }
}

void StepAnimations(ULONGLONG now, const Settings& settings) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Animation& animation : g_animations) {
    if (!animation.active) {
      continue;
    }
    if (!::IsWindow(animation.window)) {
      animation.active = false;
      continue;
    }
    const double elapsed = static_cast<double>(now - animation.start_ticks);
    const double progress =
        std::clamp(elapsed / settings.duration_ms, 0.0, 1.0);
    const double target =
        animation.distance * ImpulseProgress(progress, settings.decay_power);
    const double step = target - animation.sent;
    animation.sent = target;
    SendStep(animation, step);
    if (progress >= 1.0) {
      animation.active = false;
    }
  }
  std::erase_if(g_animations,
                [](const Animation& animation) { return !animation.active; });
}

void Worker() {
  ComInitializer com_initializer;
  if (!com_initializer.IsInitialized()) {
    DebugLog(L"Scroll: COM initialization failed");
    return;
  }
  ComPtr<IUIAutomation> automation;
  if (FAILED(::CoCreateInstance(CLSID_CUIAutomation, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(automation.GetAddressOf()))) ||
      !automation) {
    DebugLog(L"Scroll: no UI Automation");
    return;
  }

  // An animation frame wants a millisecond, which a plain wait rounds up to
  // the 15.6 ms timer tick; a high resolution timer keeps frames on time
  // without raising the timer resolution of the whole process.
  const HANDLE frame_timer = ::CreateWaitableTimerExW(
      nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

  const Settings& settings = GetSettings();
  ULONGLONG last_scan_ticks = 0;
  ULONGLONG last_probe_ticks = 0;
  DebugLog(L"Scroll: engine started");

  for (;;) {
    if (frame_timer) {
      LARGE_INTEGER due{};
      due.QuadPart = -static_cast<LONGLONG>(settings.frame_ms) * 10000;
      ::SetWaitableTimer(frame_timer, &due, 0, nullptr, nullptr, FALSE);
      const HANDLE waits[] = {g_stop_event, frame_timer};
      if (::WaitForMultipleObjects(2, waits, FALSE, INFINITE) !=
          WAIT_OBJECT_0 + 1) {
        break;
      }
    } else if (::WaitForSingleObject(g_stop_event,
                                     static_cast<DWORD>(settings.frame_ms)) !=
               WAIT_TIMEOUT) {
      break;
    }

    const ULONGLONG now = ::GetTickCount64();
    if (now - last_scan_ticks >= kScanIntervalMs) {
      ::EnumWindows(&ScanBrowserWindows, 0);
      last_scan_ticks = now;
    }
    const HWND window = g_last_window.load();
    if (window && now - g_last_wheel_ticks.load() < kFreshMs &&
        now - last_probe_ticks >= kProbeIntervalMs) {
      ReadMetrics(automation.Get(), window);
      last_probe_ticks = now;
    }
    StepAnimations(now, settings);
  }

  if (frame_timer) {
    ::CloseHandle(frame_timer);
  }
}

LRESULT CALLBACK RenderHostProc(HWND window,
                                UINT message,
                                WPARAM wparam,
                                LPARAM lparam) {
  Metrics metrics;
  const WNDPROC original_proc = OriginalProc(window, &metrics);
  if (!original_proc) {
    return ::DefWindowProcW(window, message, wparam, lparam);
  }

  if (message == WM_MOUSEWHEEL) {
    const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
    if (ShouldStartScroll(delta)) {
      StartScroll(window, delta, lparam, metrics, GetSettings());
      // The animation sends the message's worth of scrolling itself.
      return 0;
    }
  } else if (message == WM_NCDESTROY) {
    ForgetHost(window);
  }

  return ::CallWindowProcW(original_proc, window, message, wparam, lparam);
}

}  // namespace

void InstallScrollPersonality() {
  if (!GetSettings().enabled) {
    return;
  }
  g_stop_event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop_event) {
    return;
  }
  std::thread(Worker).detach();
}
