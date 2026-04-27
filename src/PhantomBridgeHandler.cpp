#include "PhantomBridgeHandler.h"

#include "BrowserWindow.h"

PhantomBridgeHandler::PhantomBridgeHandler(BrowserWindow* window)
    : window_(window) {}

bool PhantomBridgeHandler::OnQuery(CefRefPtr<CefBrowser> browser,
                                   CefRefPtr<CefFrame> frame,
                                   int64_t,
                                   const CefString& request,
                                   bool,
                                   CefRefPtr<Callback> callback) {
  if (window_ == nullptr) {
    callback->Failure(-1, "Browser window is unavailable");
    return true;
  }

  std::string response;
  std::string error;
  if (!window_->HandleBridgeRequest(browser, frame, request.ToString(), response, error)) {
    callback->Failure(-1, error.empty() ? "Request failed" : error);
    return true;
  }

  callback->Success(response);
  return true;
}
