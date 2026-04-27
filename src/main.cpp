#include <windows.h>

#include <cstdlib>
#include <filesystem>

#include "BrowserWindow.h"
#include "PhantomApp.h"
#include "PhantomSchemeHandler.h"

#include "include/cef_app.h"
#include "include/cef_scheme.h"

namespace {
constexpr wchar_t kAppVersion[] = L"0.1.5-cef";
}

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int command_show) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  CefMainArgs main_args(instance);
  CefRefPtr<PhantomApp> app(new PhantomApp());

  const int subprocess_exit_code = CefExecuteProcess(main_args, app, nullptr);
  if (subprocess_exit_code >= 0) {
    return subprocess_exit_code;
  }

  CefSettings settings;
  settings.no_sandbox = true;
  settings.persist_session_cookies = true;

  wchar_t portable_root[MAX_PATH] = {};
  std::filesystem::path data_root;
  const DWORD root_len = GetEnvironmentVariableW(L"PHANTOM_CEF_DATA_ROOT", portable_root, MAX_PATH);
  if (root_len > 0 && root_len < MAX_PATH) {
    data_root = std::filesystem::path(portable_root);
  } else {
    data_root =
        std::filesystem::path(std::getenv("LOCALAPPDATA") ? std::getenv("LOCALAPPDATA") : ".") /
        "PhantomBrowserCEF" / kAppVersion;
  }
  const std::filesystem::path cache_path = data_root / "cache";
  std::filesystem::create_directories(cache_path);
  CefString(&settings.cache_path) = cache_path.wstring();

  if (!CefInitialize(main_args, settings, app, nullptr)) {
    return 1;
  }

  wchar_t module_path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, module_path, MAX_PATH);
  std::filesystem::path assets_root(module_path);
  assets_root = assets_root.parent_path() / "assets";
  CefRegisterSchemeHandlerFactory("phantom", "", new PhantomSchemeHandlerFactory(assets_root));

  BrowserWindow window(instance);
  if (!window.Create()) {
    CefShutdown();
    return 1;
  }

  window.Show(command_show);
  CefRunMessageLoop();
  CefShutdown();
  return 0;
}
