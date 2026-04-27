#pragma once

#include "AppDataStore.h"
#include "BrowserClient.h"
#include "DownloadScanService.h"
#include "TabManager.h"

#include <string>
#include <unordered_map>

class BrowserWindow {
public:
  friend class BrowserClient;
  explicit BrowserWindow(HINSTANCE instance);
  ~BrowserWindow();

  bool Create();
  void Show(int command_show);

  void OnTabBrowserCreated(int tab_id, CefRefPtr<CefBrowser> browser);
  void OnTabBrowserClosed(int tab_id);
  void OnTabAddressChanged(int tab_id, const std::string& url);
  void OnTabTitleChanged(int tab_id, const std::wstring& title);
  void OnTabLoadingStateChanged(int tab_id, bool is_loading, bool can_go_back, bool can_go_forward);
  void OnTabLoadError(int tab_id, cef_errorcode_t error_code, const std::string& error_text,
                      const std::string& failed_url);
  void OnDownloadCreated(int tab_id, int download_id, const std::string& url, const std::string& file_name);
  void OnDownloadUpdated(int tab_id, int download_id, const std::string& file_path,
                         const std::string& mime_type, bool is_complete, bool is_canceled,
                         int64_t received_bytes, int64_t total_bytes);
  void OnFindResult(int tab_id, int identifier, int count, int active_match_ordinal, bool final_update);
  void OnMediaAccessRequest(int tab_id, const std::string& origin, uint32_t requested_permissions,
                            CefRefPtr<CefMediaAccessCallback> callback);
  void OnPermissionPromptRequest(int tab_id, uint64_t prompt_id, const std::string& origin,
                                 uint32_t requested_permissions,
                                 CefRefPtr<CefPermissionPromptCallback> callback);
  void OnPermissionPromptDismissed(int tab_id, uint64_t prompt_id,
                                   cef_permission_request_result_t result);
  void OpenPopupInNewTab(const std::string& url);
  bool HandleBridgeRequest(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                           const std::string& request_json, std::string& response_json,
                           std::string& error);
  const AppDataStore& DataStore() const { return data_store_; }
  AppDataStore& DataStore() { return data_store_; }

private:
  struct TabUi {
    HWND tab_button = nullptr;
    HWND close_button = nullptr;
    CefRefPtr<BrowserClient> client;
  };

  static constexpr int kTopBarHeight = 34;
  static constexpr int kNavHeight = 30;
  static constexpr int kBottomBarHeight = 30;
  static constexpr int kChromeHeight = kTopBarHeight + kNavHeight;
  static constexpr UINT kMessageBrowserClosed = WM_APP + 1;
  static constexpr UINT_PTR kTimerDownloadToast = 1;

  enum ControlId : int {
    kControlBack = 1001,
    kControlForward = 1002,
    kControlReload = 1003,
    kControlSettings = 1004,
    kControlHistory = 1005,
    kControlBookmarks = 1006,
    kControlDownloads = 1007,
    kControlBookmarkPage = 1008,
    kControlZoomOut = 1009,
    kControlZoomReset = 1010,
    kControlZoomIn = 1011,
    kControlNewTab = 1012,
    kControlCloseWindow = 1013,
    kControlMinimize = 1014,
    kControlMaximize = 1015,
    kControlAddress = 1016,
    kControlFindPanel = 1017,
    kControlFindEdit = 1018,
    kControlFindPrev = 1019,
    kControlFindNext = 1020,
    kControlFindClose = 1021,
    kControlDownloadPanel = 1022,
    kControlDownloadClose = 1023,
    kControlPermissionPanel = 1024,
    kControlPermissionAllow = 1025,
    kControlPermissionDeny = 1026,
    kTabButtonBase = 2000,
    kTabCloseBase = 3000
  };

  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
  static LRESULT CALLBACK AddressSubclassProc(HWND hwnd,
                                              UINT message,
                                              WPARAM wparam,
                                              LPARAM lparam,
                                              UINT_PTR subclass_id,
                                              DWORD_PTR ref_data);
  static LRESULT CALLBACK FindSubclassProc(HWND hwnd,
                                           UINT message,
                                           WPARAM wparam,
                                           LPARAM lparam,
                                           UINT_PTR subclass_id,
                                           DWORD_PTR ref_data);

  LRESULT HandleMessage(UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT HandleNcHitTest(LPARAM lparam);
  void HandleDrawItem(const DRAWITEMSTRUCT* draw_item);
  HBRUSH HandleCtlColor(HDC hdc, HWND control);

  void CreateControls();
  void LayoutChrome(int width = 0, int height = 0);
  RECT ContentBounds() const;
  RECT AddressFrameRect() const;
  RECT TopBarRect() const;
  RECT NavBarRect() const;
  RECT BottomBarRect() const;

  void PaintChrome(HDC hdc);
  void PaintTopBar(HDC hdc, const RECT& bounds);
  void PaintBottomBar(HDC hdc, const RECT& bounds);
  void PaintFindOverlay(HDC hdc, const RECT& bounds) const;
  void PaintDownloadToast(HDC hdc, const RECT& bounds) const;
  void PaintPermissionOverlay(HDC hdc, const RECT& bounds) const;
  void DrawRoundRectFill(HDC hdc, const RECT& rect, COLORREF fill, COLORREF border, int radius) const;
  void DrawWindowButton(const DRAWITEMSTRUCT* draw_item, wchar_t kind) const;
  void DrawGlyphButton(const DRAWITEMSTRUCT* draw_item, const std::wstring& glyph, bool enabled,
                       bool accent = false) const;
  void DrawOverlayPanel(const DRAWITEMSTRUCT* draw_item, bool warning) const;
  void DrawTabButton(const DRAWITEMSTRUCT* draw_item, const BrowserTab& tab) const;
  void DrawTabCloseButton(const DRAWITEMSTRUCT* draw_item, const BrowserTab& tab) const;

  BrowserTab& CreateTab(const std::string& url, bool activate);
  void CreateTabUi(int tab_id);
  void DestroyTabUi(int tab_id);
  void ActivateTab(int tab_id);
  void CloseTab(int tab_id);
  void CloseAllTabsForShutdown();
  void UpdateTabLayout(int width);
  void ResizeBrowser(BrowserTab& tab);
  void SyncAddressBar();
  void UpdateNavigationButtons();
  void UpdateWindowTitle();
  void ShowFindBar();
  void HideFindBar(bool clear_selection);
  void UpdateFindBarLayout();
  void UpdateDownloadToastLayout();
  void UpdatePermissionOverlayLayout();
  void RunFind(bool forward, bool find_next);
  void RefreshDownloadToast();
  void HideDownloadToast();
  void ResolvePermissionPrompt(bool allow);
  void ClearPermissionPrompt();
  void OpenSettingsPage();
  void OpenHistoryPage();
  void OpenBookmarksPage();
  void OpenDownloadsPage();
  bool ToggleBookmarkForActivePage();
  void AdjustActiveZoom(int direction);
  void ResetActiveZoom();
  std::wstring ZoomLabel() const;

  std::string ResolveAddressInput(const std::wstring& text) const;
  std::string NormalizeNavigationTarget(const std::string& raw_url) const;
  void NavigateActive(const std::string& url);
  void NavigateFromAddressBar();
  std::wstring AddressText() const;
  void SetAddressText(const std::string& text);
  std::string AssetUrl(const std::wstring& file_name) const;
  bool IsInternalPage(const std::string& url) const;
  std::string BuildLoadErrorPageUrl(const std::string& failed_url, cef_errorcode_t error_code,
                                    const std::string& error_text) const;
  std::string JsonSuccess(CefRefPtr<CefDictionaryValue> payload) const;
  std::string JsonListResponse(CefRefPtr<CefListValue> list) const;
  std::string SettingsJson() const;
  void ApplySettingsToUi();
  int FindTabIdByBrowser(CefRefPtr<CefBrowser> browser) const;

  BrowserTab* FindTab(int tab_id);
  const BrowserTab* FindTab(int tab_id) const;
  BrowserTab* ActiveTab();
  const BrowserTab* ActiveTab() const;
  TabUi* FindTabUi(int tab_id);
  const TabUi* FindTabUi(int tab_id) const;

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND back_button_ = nullptr;
  HWND forward_button_ = nullptr;
  HWND reload_button_ = nullptr;
  HWND settings_button_ = nullptr;
  HWND history_button_ = nullptr;
  HWND bookmarks_button_ = nullptr;
  HWND downloads_button_ = nullptr;
  HWND bookmark_page_button_ = nullptr;
  HWND zoom_out_button_ = nullptr;
  HWND zoom_reset_button_ = nullptr;
  HWND zoom_in_button_ = nullptr;
  HWND new_tab_button_ = nullptr;
  HWND close_window_button_ = nullptr;
  HWND minimize_button_ = nullptr;
  HWND maximize_button_ = nullptr;
  HWND address_edit_ = nullptr;
  HWND find_panel_ = nullptr;
  HWND find_edit_ = nullptr;
  HWND find_prev_button_ = nullptr;
  HWND find_next_button_ = nullptr;
  HWND find_close_button_ = nullptr;
  HWND download_panel_ = nullptr;
  HWND download_close_button_ = nullptr;
  HWND permission_panel_ = nullptr;
  HWND permission_allow_button_ = nullptr;
  HWND permission_deny_button_ = nullptr;

  HFONT ui_font_ = nullptr;
  HFONT small_font_ = nullptr;
  HBRUSH edit_brush_ = nullptr;

  TabManager tab_manager_;
  AppDataStore data_store_;
  DownloadScanService download_scan_service_{&data_store_};
  std::unordered_map<int, TabUi> tab_ui_;
  bool window_closing_ = false;
  bool find_bar_visible_ = false;
  bool download_toast_visible_ = false;
  bool permission_overlay_visible_ = false;
  int find_request_id_ = 0;
  int find_active_ordinal_ = 0;
  int find_total_matches_ = 0;
  int download_toast_id_ = 0;
  ULONGLONG download_toast_deadline_ = 0;
  std::wstring find_result_text_;
  std::wstring last_find_query_;
  std::wstring download_toast_name_;
  std::wstring download_toast_status_;
  bool download_toast_warn_ = false;
  std::wstring permission_origin_;
  std::wstring permission_title_;
  std::wstring permission_desc_;
  std::wstring permission_icon_;
  int permission_tab_id_ = 0;
  uint64_t permission_prompt_id_ = 0;
  bool permission_is_media_ = false;
  uint32_t permission_requested_permissions_ = 0;
  CefRefPtr<CefMediaAccessCallback> pending_media_access_callback_;
  CefRefPtr<CefPermissionPromptCallback> pending_permission_prompt_callback_;
  RECT address_frame_rect_ = {};
  RECT find_panel_rect_ = {};
  RECT download_toast_rect_ = {};
  RECT permission_panel_rect_ = {};
  int last_external_tab_id_ = 0;

  std::string newtab_url_;
  std::string settings_url_;
};
