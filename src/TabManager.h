#pragma once

#include "TabModel.h"

#include <memory>
#include <vector>

class TabManager {
public:
  BrowserTab& CreateTab(const std::string& initial_url, const std::wstring& initial_title);
  bool CloseTab(int tab_id);
  bool ActivateTab(int tab_id);
  void CloseAllTabs();

  BrowserTab* BindBrowser(int tab_id, CefRefPtr<CefBrowser> browser);
  BrowserTab* DetachBrowser(int tab_id);

  BrowserTab* FindTab(int tab_id);
  const BrowserTab* FindTab(int tab_id) const;
  BrowserTab* ActiveTab();
  const BrowserTab* ActiveTab() const;

  int ActiveTabId() const { return active_tab_id_; }
  bool Empty() const { return tabs_.empty(); }
  const std::vector<std::unique_ptr<BrowserTab>>& Tabs() const { return tabs_; }

private:
  int ChooseNextActiveTabIdAfterClose(size_t closing_index) const;
  void SyncActiveFlags();

  std::vector<std::unique_ptr<BrowserTab>> tabs_;
  int next_tab_id_ = 1;
  int active_tab_id_ = 0;
};
