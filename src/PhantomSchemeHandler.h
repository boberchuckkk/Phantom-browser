#pragma once

#include "include/cef_scheme.h"

#include <filesystem>

class PhantomSchemeHandlerFactory final : public CefSchemeHandlerFactory {
public:
  explicit PhantomSchemeHandlerFactory(std::filesystem::path assets_root);

  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser> browser,
                                       CefRefPtr<CefFrame> frame,
                                       const CefString& scheme_name,
                                       CefRefPtr<CefRequest> request) override;

private:
  std::filesystem::path assets_root_;

  IMPLEMENT_REFCOUNTING(PhantomSchemeHandlerFactory);
};
