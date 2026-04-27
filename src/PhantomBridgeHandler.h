#pragma once

#include "include/wrapper/cef_message_router.h"

class BrowserWindow;

class PhantomBridgeHandler final : public CefMessageRouterBrowserSide::Handler {
public:
  explicit PhantomBridgeHandler(BrowserWindow* window);

  bool OnQuery(CefRefPtr<CefBrowser> browser,
               CefRefPtr<CefFrame> frame,
               int64_t query_id,
               const CefString& request,
               bool persistent,
               CefRefPtr<Callback> callback) override;

private:
  BrowserWindow* window_ = nullptr;
};
