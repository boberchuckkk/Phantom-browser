#include "BrowserClient.h"

#include "BrowserWindow.h"
#include "PhantomBridgeHandler.h"

#include <ShlObj.h>

#include <algorithm>
#include <array>
#include <filesystem>

#include "include/cef_parser.h"
#include "include/wrapper/cef_helpers.h"

namespace {

std::filesystem::path DownloadsFolder() {
  PWSTR folder = nullptr;
  if (SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &folder) != S_OK || folder == nullptr) {
    return std::filesystem::temp_directory_path();
  }
  std::filesystem::path path(folder);
  CoTaskMemFree(folder);
  return path;
}

std::string ToLower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

}  // namespace

BrowserClient::BrowserClient(BrowserWindow* window, int tab_id)
    : window_(window), tab_id_(tab_id) {}

void BrowserClient::OnAfterCreated(CefRefPtr<CefBrowser> browser) {
  CEF_REQUIRE_UI_THREAD();

  if (!message_router_) {
    CefMessageRouterConfig config;
    message_router_ = CefMessageRouterBrowserSide::Create(config);
    bridge_handler_ = new PhantomBridgeHandler(window_);
    message_router_->AddHandler(bridge_handler_, false);
  }

  if (window_ != nullptr) {
    window_->OnTabBrowserCreated(tab_id_, browser);
  }
}

bool BrowserClient::DoClose(CefRefPtr<CefBrowser>) {
  return false;
}

void BrowserClient::OnBeforeClose(CefRefPtr<CefBrowser> browser) {
  CEF_REQUIRE_UI_THREAD();

  if (message_router_) {
    message_router_->OnBeforeClose(browser);
    if (bridge_handler_) {
      message_router_->RemoveHandler(bridge_handler_);
      delete bridge_handler_;
      bridge_handler_ = nullptr;
    }
    message_router_ = nullptr;
  }

  if (window_ != nullptr) {
    window_->OnTabBrowserClosed(tab_id_);
  }
}

bool BrowserClient::OnBeforePopup(CefRefPtr<CefBrowser>,
                                  CefRefPtr<CefFrame>,
                                  int,
                                  const CefString& target_url,
                                  const CefString&,
                                  CefLifeSpanHandler::WindowOpenDisposition,
                                  bool,
                                  const CefPopupFeatures&,
                                  CefWindowInfo&,
                                  CefRefPtr<CefClient>&,
                                  CefBrowserSettings&,
                                  CefRefPtr<CefDictionaryValue>&,
                                  bool*) {
  if (window_ != nullptr && !target_url.empty()) {
    window_->OpenPopupInNewTab(target_url.ToString());
    return true;
  }

  return false;
}

void BrowserClient::OnAddressChange(CefRefPtr<CefBrowser>,
                                    CefRefPtr<CefFrame> frame,
                                    const CefString& url) {
  if (window_ != nullptr && frame && frame->IsMain()) {
    window_->OnTabAddressChanged(tab_id_, url.ToString());
  }
}

void BrowserClient::OnTitleChange(CefRefPtr<CefBrowser>,
                                  const CefString& title) {
  if (window_ != nullptr) {
    window_->OnTabTitleChanged(tab_id_, title.ToWString());
  }
}

void BrowserClient::OnLoadingStateChange(CefRefPtr<CefBrowser>,
                                         bool is_loading,
                                         bool can_go_back,
                                         bool can_go_forward) {
  if (window_ != nullptr) {
    window_->OnTabLoadingStateChanged(tab_id_, is_loading, can_go_back, can_go_forward);
  }
}

void BrowserClient::OnLoadError(CefRefPtr<CefBrowser>,
                                CefRefPtr<CefFrame> frame,
                                ErrorCode error_code,
                                const CefString& error_text,
                                const CefString& failed_url) {
  if (window_ != nullptr && frame && frame->IsMain()) {
    window_->OnTabLoadError(tab_id_, error_code, error_text.ToString(), failed_url.ToString());
  }
}

void BrowserClient::OnFindResult(CefRefPtr<CefBrowser>,
                                 int identifier,
                                 int count,
                                 const CefRect&,
                                 int active_match_ordinal,
                                 bool final_update) {
  if (window_ != nullptr) {
    window_->OnFindResult(tab_id_, identifier, count, active_match_ordinal, final_update);
  }
}

bool BrowserClient::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser,
                                             CefRefPtr<CefFrame> frame,
                                             CefProcessId source_process,
                                             CefRefPtr<CefProcessMessage> message) {
  CEF_REQUIRE_UI_THREAD();
  return message_router_ &&
         message_router_->OnProcessMessageReceived(browser, frame, source_process, message);
}

bool BrowserClient::OnPreKeyEvent(CefRefPtr<CefBrowser>,
                                  const CefKeyEvent& event,
                                  CefEventHandle,
                                  bool*) {
  if (window_ == nullptr || (event.type != KEYEVENT_RAWKEYDOWN && event.type != KEYEVENT_KEYDOWN)) {
    return false;
  }

  const bool ctrl = (event.modifiers & EVENTFLAG_CONTROL_DOWN) != 0;
  const bool shift = (event.modifiers & EVENTFLAG_SHIFT_DOWN) != 0;
  if (ctrl && (event.windows_key_code == 'F' || event.windows_key_code == 'f')) {
    window_->ShowFindBar();
    return true;
  }
  if (ctrl && !shift && (event.windows_key_code == 'H' || event.windows_key_code == 'h')) {
    window_->OpenHistoryPage();
    return true;
  }
  if (ctrl && !shift && (event.windows_key_code == 'J' || event.windows_key_code == 'j')) {
    window_->OpenDownloadsPage();
    return true;
  }
  if (ctrl && !shift && (event.windows_key_code == 'D' || event.windows_key_code == 'd')) {
    window_->ToggleBookmarkForActivePage();
    return true;
  }
  if (ctrl && shift && (event.windows_key_code == 'B' || event.windows_key_code == 'b')) {
    window_->OpenBookmarksPage();
    return true;
  }
  if (event.windows_key_code == VK_F3) {
    if (!window_->find_bar_visible_) {
      window_->ShowFindBar();
    } else {
      window_->RunFind(!shift, true);
    }
    return true;
  }
  if (event.windows_key_code == VK_ESCAPE && window_->find_bar_visible_) {
    window_->HideFindBar(true);
    return true;
  }
  return false;
}

bool BrowserClient::OnRequestMediaAccessPermission(CefRefPtr<CefBrowser>,
                                                   CefRefPtr<CefFrame>,
                                                   const CefString& requesting_origin,
                                                   uint32_t requested_permissions,
                                                   CefRefPtr<CefMediaAccessCallback> callback) {
  if (window_ == nullptr || callback == nullptr) {
    return false;
  }
  window_->OnMediaAccessRequest(tab_id_, requesting_origin.ToString(), requested_permissions, callback);
  return true;
}

bool BrowserClient::OnShowPermissionPrompt(CefRefPtr<CefBrowser>,
                                           uint64_t prompt_id,
                                           const CefString& requesting_origin,
                                           uint32_t requested_permissions,
                                           CefRefPtr<CefPermissionPromptCallback> callback) {
  if (window_ == nullptr || callback == nullptr) {
    return false;
  }
  window_->OnPermissionPromptRequest(tab_id_, prompt_id, requesting_origin.ToString(),
                                     requested_permissions, callback);
  return true;
}

void BrowserClient::OnDismissPermissionPrompt(CefRefPtr<CefBrowser>,
                                              uint64_t prompt_id,
                                              cef_permission_request_result_t result) {
  if (window_ != nullptr) {
    window_->OnPermissionPromptDismissed(tab_id_, prompt_id, result);
  }
}

bool BrowserClient::OnBeforeBrowse(CefRefPtr<CefBrowser> browser,
                                   CefRefPtr<CefFrame> frame,
                                   CefRefPtr<CefRequest>,
                                   bool,
                                   bool) {
  CEF_REQUIRE_UI_THREAD();
  if (message_router_) {
    message_router_->OnBeforeBrowse(browser, frame);
  }
  return false;
}

CefRefPtr<CefResourceRequestHandler> BrowserClient::GetResourceRequestHandler(
    CefRefPtr<CefBrowser>,
    CefRefPtr<CefFrame>,
    CefRefPtr<CefRequest>,
    bool,
    bool,
    const CefString&,
    bool&) {
  return this;
}

cef_return_value_t BrowserClient::OnBeforeResourceLoad(CefRefPtr<CefBrowser>,
                                                       CefRefPtr<CefFrame>,
                                                       CefRefPtr<CefRequest> request,
                                                       CefRefPtr<CefCallback>) {
  CEF_REQUIRE_IO_THREAD();

  if (window_ == nullptr) {
    return RV_CONTINUE;
  }

  const PhantomSettings settings = window_->DataStore().GetSettings();
  CefRequest::HeaderMap headers;
  request->GetHeaderMap(headers);

  if (settings.send_dnt) {
    headers.insert(std::make_pair("DNT", "1"));
    headers.insert(std::make_pair("Sec-GPC", "1"));
    request->SetHeaderMap(headers);
  }

  if ((settings.block_ads || settings.block_trackers) && IsBlockedHost(request->GetURL().ToString())) {
    window_->DataStore().IncrementBlockedCount();
    return RV_CANCEL;
  }

  return RV_CONTINUE;
}

void BrowserClient::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser,
                                              TerminationStatus,
                                              int,
                                              const CefString&) {
  CEF_REQUIRE_UI_THREAD();
  if (message_router_) {
    message_router_->OnRenderProcessTerminated(browser);
  }
}

bool BrowserClient::OnBeforeDownload(CefRefPtr<CefBrowser> browser,
                                     CefRefPtr<CefDownloadItem> download_item,
                                     const CefString& suggested_name,
                                     CefRefPtr<CefBeforeDownloadCallback> callback) {
  CEF_REQUIRE_UI_THREAD();

  const std::filesystem::path target = DownloadsFolder() / suggested_name.ToString();
  if (window_ != nullptr) {
    window_->OnDownloadCreated(tab_id_, download_item->GetId(), download_item->GetURL().ToString(),
                               suggested_name.ToString());
  }

  if (callback) {
    callback->Continue(target.wstring(), true);
  }
  return true;
}

void BrowserClient::OnDownloadUpdated(CefRefPtr<CefBrowser>,
                                      CefRefPtr<CefDownloadItem> download_item,
                                      CefRefPtr<CefDownloadItemCallback>) {
  CEF_REQUIRE_UI_THREAD();

  if (window_ == nullptr) {
    return;
  }

  window_->OnDownloadUpdated(tab_id_, download_item->GetId(), download_item->GetFullPath().ToString(),
                             download_item->GetMimeType().ToString(), download_item->IsComplete(),
                             download_item->IsCanceled(), download_item->GetReceivedBytes(),
                             download_item->GetTotalBytes());
}

bool BrowserClient::IsBlockedHost(const std::string& url) const {
  static const std::array<const char*, 28> kBlockedHosts = {
      "doubleclick.net",      "googlesyndication.com", "googletagmanager.com",
      "google-analytics.com", "adservice.google.com",  "connect.facebook.net",
      "fbcdn.net",            "amazon-adsystem.com",   "adnxs.com",
      "pubmatic.com",         "rubiconproject.com",    "criteo.com",
      "hotjar.com",           "mixpanel.com",          "segment.com",
      "amplitude.com",        "mc.yandex.ru",          "top.mail.ru",
      "counter.yadro.ru",     "scorecardresearch.com", "quantserve.com",
      "chartbeat.com",        "newrelic.com",          "nr-data.net",
      "taboola.com",          "outbrain.com",          "mgid.com",
      "adfox.ru"};

  CefURLParts parts;
  CefParseURL(url, parts);
  const std::string host = ToLower(CefString(&parts.host).ToString());
  for (const char* blocked : kBlockedHosts) {
    const std::string domain = blocked;
    if (host == domain || (host.size() > domain.size() &&
                           host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
                           host[host.size() - domain.size() - 1] == '.')) {
      return true;
    }
  }
  return false;
}
