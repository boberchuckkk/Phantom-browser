#include "PhantomSchemeHandler.h"

#include "include/wrapper/cef_stream_resource_handler.h"

namespace {

std::filesystem::path NormalizeAssetPath(const std::filesystem::path& assets_root,
                                         const std::string& url) {
  std::string spec = url;
  const std::string prefix = "phantom://";
  if (spec.rfind(prefix, 0) == 0) {
    spec.erase(0, prefix.size());
  }

  const size_t slash = spec.find('/');
  const std::string host = slash == std::string::npos ? spec : spec.substr(0, slash);
  const std::string path = slash == std::string::npos ? "" : spec.substr(slash + 1);

  if (host == "newtab" || host == "settings" || host == "history" || host == "bookmarks" ||
      host == "downloads" || host == "whereis") {
    return assets_root / "internal" / (host + ".html");
  }

  if (host == "assets" && !path.empty()) {
    return assets_root / "internal" / path;
  }

  return assets_root / "internal" / "newtab.html";
}

std::string MimeTypeForPath(const std::filesystem::path& path) {
  const std::string ext = path.extension().string();
  if (ext == ".html") return "text/html";
  if (ext == ".css") return "text/css";
  if (ext == ".js") return "application/javascript";
  if (ext == ".json") return "application/json";
  if (ext == ".svg") return "image/svg+xml";
  if (ext == ".png") return "image/png";
  if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
  return "text/plain";
}

}  // namespace

PhantomSchemeHandlerFactory::PhantomSchemeHandlerFactory(std::filesystem::path assets_root)
    : assets_root_(std::move(assets_root)) {}

CefRefPtr<CefResourceHandler> PhantomSchemeHandlerFactory::Create(
    CefRefPtr<CefBrowser>,
    CefRefPtr<CefFrame>,
    const CefString&,
    CefRefPtr<CefRequest> request) {
  const std::filesystem::path path = NormalizeAssetPath(assets_root_, request->GetURL().ToString());
  if (!std::filesystem::exists(path)) {
    static const std::string fallback =
        "<!doctype html><html><body style='background:#0c1118;color:#eef3fb;"
        "font-family:Segoe UI;padding:32px'>Phantom page not found.</body></html>";
    return new CefStreamResourceHandler(
        404, "Not Found", "text/html", CefResponse::HeaderMap(),
        CefStreamReader::CreateForData(static_cast<void*>(const_cast<char*>(fallback.data())),
                                       fallback.size()));
  }

  return new CefStreamResourceHandler(
      MimeTypeForPath(path), CefStreamReader::CreateForFile(path.wstring()));
}
