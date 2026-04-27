#pragma once

#include "include/cef_browser.h"

#include <string>

enum class TabLifecycleState {
  Creating,
  Ready,
  Closing
};

struct BrowserTab {
  int id = 0;
  std::wstring title = L"New Tab";
  std::string url;
  std::string initial_url;
  std::string error_page_url;
  bool loading = false;
  bool can_go_back = false;
  bool can_go_forward = false;
  bool active = false;
  TabLifecycleState lifecycle = TabLifecycleState::Creating;
  CefRefPtr<CefBrowser> browser;
};
