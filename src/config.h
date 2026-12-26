#ifndef CHROME_PLUS_SRC_CONFIG_H_
#define CHROME_PLUS_SRC_CONFIG_H_

#include <optional>
#include <string>
#include <vector>

#include "ini.h"

// What chrome++.ini sets, by the names it uses there.
struct Config {
  std::wstring command_line = ReadCommandLine();
  std::wstring launch_on_startup =
      GetIniString(L"general", L"launch_on_startup");
  std::wstring launch_on_exit = GetIniString(L"general", L"launch_on_exit");
  // Empty for `none`, which leaves the choice to Chrome.
  std::optional<std::wstring> data_dir = ReadDir(L"data_dir", L"data");
  std::optional<std::wstring> cache_dir = ReadDir(L"cache_dir", L"cache");
  std::wstring boss_key = GetIniString(L"general", L"boss_key");
  std::wstring translate_key = GetIniString(L"general", L"translate_key");
  bool win32k = GetIniBool(L"general", L"win32k", false);
  bool ignore_policies = GetIniBool(L"general", L"ignore_policies", false);
  bool suppress_false_upgrade_notification =
      GetIniBool(L"general", L"suppress_false_upgrade_notification", false);
  bool managed_updates = GetIniBool(L"general", L"managed_updates", false);
  bool debug_log = GetIniBool(L"general", L"debug_log", false);

  // Chromium's "Windows Scrolling Personality", which Chrome 133 removed: the
  // wheel scrolls a share of the scroller, with an impulse animation.
  bool scroll_personality = GetIniBool(L"scroll", L"enabled", true);
  double scroll_percent = GetIniDouble(L"scroll", L"percent", 0.05);
  double scroll_min_pixels = GetIniDouble(L"scroll", L"min_pixels", 40);
  double scroll_max_view_ratio =
      GetIniDouble(L"scroll", L"max_view_ratio", 0.85);
  double scroll_decay_power = GetIniDouble(L"scroll", L"decay_power", 2.6);
  int scroll_duration_ms = GetIniInt(L"scroll", L"duration_ms", 250);
  int scroll_fps = GetIniInt(L"scroll", L"fps", 60);

  bool keep_last_tab = GetIniBool(L"tabs", L"keep_last_tab", true);
  bool double_click_close = GetIniBool(L"tabs", L"double_click_close", true);
  bool right_click_close = GetIniBool(L"tabs", L"right_click_close", false);
  bool wheel_tab = GetIniBool(L"tabs", L"wheel_tab", true);
  bool wheel_tab_when_press_rbutton =
      GetIniBool(L"tabs", L"wheel_tab_when_press_rbutton", true);
  bool hover_tab = GetIniBool(L"tabs", L"hover_tab", false);
  int hover_tab_delay = ReadHoverTabDelay();
  int open_url_new_tab = GetIniInt(L"tabs", L"open_url_new_tab", 0);
  int open_bookmark_new_tab = GetIniInt(L"tabs", L"open_bookmark_new_tab", 0);
  bool new_tab_disable = GetIniBool(L"tabs", L"new_tab_disable", true);
  std::vector<std::wstring> new_tab_disable_name = ReadNewTabNames();

  std::vector<IniEntry> keymapping = ReadKeyMappings();

 private:
  static std::wstring ReadCommandLine();
  static std::optional<std::wstring> ReadDir(const wchar_t* key,
                                             const wchar_t* default_name);
  static int ReadHoverTabDelay();
  static std::vector<std::wstring> ReadNewTabNames();
  static std::vector<IniEntry> ReadKeyMappings();
};

extern const Config config;

#endif  // CHROME_PLUS_SRC_CONFIG_H_
