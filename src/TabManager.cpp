#include "TabManager.h"

#include <algorithm>

BrowserTab& TabManager::CreateTab(const std::string& initial_url, const std::wstring& initial_title) {
  auto tab = std::make_unique<BrowserTab>();
  tab->id = next_tab_id_++;
  tab->initial_url = initial_url;
  tab->url = initial_url;
  tab->title = initial_title;
  tab->lifecycle = TabLifecycleState::Creating;

  tabs_.push_back(std::move(tab));
  if (active_tab_id_ == 0) {
    active_tab_id_ = tabs_.back()->id;
  }
  SyncActiveFlags();
  return *tabs_.back();
}

bool TabManager::CloseTab(int tab_id) {
  auto it =
      std::find_if(tabs_.begin(), tabs_.end(), [tab_id](const auto& tab) { return tab->id == tab_id; });
  if (it == tabs_.end() || (*it)->lifecycle == TabLifecycleState::Closing) {
    return false;
  }

  const size_t closing_index = static_cast<size_t>(std::distance(tabs_.begin(), it));
  (*it)->lifecycle = TabLifecycleState::Closing;

  if (active_tab_id_ == tab_id) {
    active_tab_id_ = ChooseNextActiveTabIdAfterClose(closing_index);
  }
  SyncActiveFlags();
  return true;
}

bool TabManager::ActivateTab(int tab_id) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr || tab->lifecycle == TabLifecycleState::Closing) {
    return false;
  }

  active_tab_id_ = tab_id;
  SyncActiveFlags();
  return true;
}

void TabManager::CloseAllTabs() {
  for (auto& tab : tabs_) {
    tab->lifecycle = TabLifecycleState::Closing;
    tab->active = false;
  }
  active_tab_id_ = 0;
}

BrowserTab* TabManager::BindBrowser(int tab_id, CefRefPtr<CefBrowser> browser) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr) {
    return nullptr;
  }

  tab->browser = browser;
  tab->url = tab->initial_url;
  tab->lifecycle = TabLifecycleState::Ready;
  return tab;
}

BrowserTab* TabManager::DetachBrowser(int tab_id) {
  auto it =
      std::find_if(tabs_.begin(), tabs_.end(), [tab_id](const auto& tab) { return tab->id == tab_id; });
  if (it == tabs_.end()) {
    return nullptr;
  }

  const size_t closing_index = static_cast<size_t>(std::distance(tabs_.begin(), it));
  const bool was_active = ((*it)->id == active_tab_id_);
  tabs_.erase(it);

  if (tabs_.empty()) {
    active_tab_id_ = 0;
    return nullptr;
  }

  if (was_active || FindTab(active_tab_id_) == nullptr) {
    active_tab_id_ = ChooseNextActiveTabIdAfterClose(closing_index);
  }
  SyncActiveFlags();
  return ActiveTab();
}

BrowserTab* TabManager::FindTab(int tab_id) {
  const auto it =
      std::find_if(tabs_.begin(), tabs_.end(), [tab_id](const auto& tab) { return tab->id == tab_id; });
  return it == tabs_.end() ? nullptr : it->get();
}

const BrowserTab* TabManager::FindTab(int tab_id) const {
  const auto it =
      std::find_if(tabs_.begin(), tabs_.end(), [tab_id](const auto& tab) { return tab->id == tab_id; });
  return it == tabs_.end() ? nullptr : it->get();
}

BrowserTab* TabManager::ActiveTab() {
  return FindTab(active_tab_id_);
}

const BrowserTab* TabManager::ActiveTab() const {
  return FindTab(active_tab_id_);
}

int TabManager::ChooseNextActiveTabIdAfterClose(size_t closing_index) const {
  if (tabs_.empty()) {
    return 0;
  }

  for (size_t index = closing_index; index-- > 0;) {
    if (tabs_[index]->lifecycle != TabLifecycleState::Closing) {
      return tabs_[index]->id;
    }
  }

  for (size_t index = closing_index + 1; index < tabs_.size(); ++index) {
    if (tabs_[index]->lifecycle != TabLifecycleState::Closing) {
      return tabs_[index]->id;
    }
  }

  return 0;
}

void TabManager::SyncActiveFlags() {
  for (auto& tab : tabs_) {
    tab->active = (tab->id == active_tab_id_);
  }
}
