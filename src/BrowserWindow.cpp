#include "BrowserWindow.h"
#include <CommCtrl.h>
#include <Shlwapi.h>
#include <shellapi.h>
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <thread>

#include "include/cef_app.h"
#include "include/cef_parser.h"
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace {

constexpr COLORREF kBgColor = RGB(12, 17, 24);
constexpr COLORREF kPanelColor = RGB(14, 19, 27);
constexpr COLORREF kPanelHover = RGB(23, 29, 38);
constexpr COLORREF kBorderColor = RGB(40, 48, 58);
constexpr COLORREF kBorderStrongColor = RGB(58, 69, 82);
constexpr COLORREF kTextColor = RGB(230, 230, 230);
constexpr COLORREF kMutedColor = RGB(140, 140, 140);
constexpr COLORREF kDimColor = RGB(66, 66, 66);
constexpr COLORREF kGreenColor = RGB(95, 227, 157);
constexpr COLORREF kRedColor = RGB(255, 122, 122);

struct NewsFeedItem {
  std::string title;
  std::string link;
  std::string source;
  std::string desc;
};

struct NewsFeedSource {
  std::string name;
  std::vector<std::string> urls;
};

const std::vector<std::string> kReleaseNotes = {
    "Moved history and bookmarks fully into Phantom internal pages with the same browser visual language.",
    "Added automatic GitHub release detection so the browser can suggest downloading a newer build.",
    "Expanded customization with news topic, source mix, motion level and safer startup defaults.",
    "Extended first-run setup to cover search safety, news theme and source preferences.",
    "Aligned history and bookmarks with the classic compact Phantom settings design.",
    "Repacked portable and installer artifacts as 0.1.5-cef to force a clean runtime refresh."};

struct NewsCacheEntry {
  std::vector<NewsFeedItem> regional;
  std::vector<NewsFeedItem> world;
  bool loading = false;
  bool ready = false;
  std::string error;
  std::chrono::steady_clock::time_point updated_at{};
};

std::mutex g_news_cache_lock;
std::unordered_map<std::string, NewsCacheEntry> g_news_cache;
constexpr auto kNewsCacheTtl = std::chrono::minutes(10);

struct UpdateStatusEntry {
  bool loading = false;
  bool ready = false;
  bool has_update = false;
  std::string current_version;
  std::string latest_version;
  std::string release_url;
  std::string published_at;
  std::string error;
  std::chrono::steady_clock::time_point checked_at{};
};

std::mutex g_update_cache_lock;
UpdateStatusEntry g_update_cache;
constexpr auto kUpdateCacheTtl = std::chrono::minutes(30);
constexpr char kGithubLatestReleaseApi[] =
    "https://api.github.com/repos/boberchuckkk/Phantom-browser/releases/latest";

std::wstring Utf8ToWide(const std::string& value) {
  if (value.empty()) {
    return {};
  }

  const int size =
      MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
  std::wstring result(size, L'\0');
  MultiByteToWideChar(
      CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
  return result;
}

std::string WideToUtf8(const std::wstring& value) {
  if (value.empty()) {
    return {};
  }

  const int size =
      WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0,
                          nullptr, nullptr);
  std::string result(size, '\0');
  WideCharToMultiByte(
      CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
  return result;
}

std::wstring Trim(const std::wstring& text) {
  const auto first = text.find_first_not_of(L" \t\r\n");
  if (first == std::wstring::npos) {
    return {};
  }

  const auto last = text.find_last_not_of(L" \t\r\n");
  return text.substr(first, last - first + 1);
}

bool StartsWithInsensitive(const std::wstring& value, const std::wstring& prefix) {
  if (value.size() < prefix.size()) {
    return false;
  }

  for (size_t index = 0; index < prefix.size(); ++index) {
    if (towlower(value[index]) != towlower(prefix[index])) {
      return false;
    }
  }

  return true;
}

bool LooksLikeUrl(const std::wstring& text) {
  return text.find(L'.') != std::wstring::npos && text.find(L' ') == std::wstring::npos;
}

bool LooksLikeWindowsPath(const std::wstring& text) {
  return text.size() > 2 && std::iswalpha(text[0]) && text[1] == L':' &&
         (text[2] == L'\\' || text[2] == L'/');
}

bool IsIpv4Address(const std::wstring& host) {
  if (host.empty()) {
    return false;
  }

  int parts = 0;
  size_t start = 0;
  while (start < host.size()) {
    const size_t end = host.find(L'.', start);
    const std::wstring part =
        host.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
    if (part.empty() || part.size() > 3) {
      return false;
    }
    for (wchar_t ch : part) {
      if (!iswdigit(ch)) {
        return false;
      }
    }
    const int value = _wtoi(part.c_str());
    if (value < 0 || value > 255) {
      return false;
    }
    ++parts;
    if (end == std::wstring::npos) {
      break;
    }
    start = end + 1;
  }

  return parts == 4;
}

bool HasKnownScheme(const std::wstring& text) {
  const size_t scheme_pos = text.find(L':');
  if (scheme_pos == std::wstring::npos) {
    return false;
  }

  const size_t slash_pos = text.find(L'/');
  if (slash_pos != std::wstring::npos && slash_pos < scheme_pos) {
    return false;
  }

  if (scheme_pos == 0) {
    return false;
  }

  for (size_t index = 0; index < scheme_pos; ++index) {
    const wchar_t ch = text[index];
    if (!(iswalnum(ch) || ch == L'+' || ch == L'-' || ch == L'.')) {
      return false;
    }
  }

  return true;
}

std::wstring HostPart(const std::wstring& text) {
  const size_t end = text.find_first_of(L"/?#");
  std::wstring host = text.substr(0, end);
  const size_t at = host.rfind(L'@');
  if (at != std::wstring::npos) {
    host = host.substr(at + 1);
  }
  return host;
}

bool LooksLikeResolvableHost(const std::wstring& host) {
  if (host.empty()) {
    return false;
  }

  if (StartsWithInsensitive(host, L"localhost")) {
    return true;
  }

  if (host.front() == L'[' && host.back() == L']') {
    return true;
  }

  const size_t colon = host.find(L':');
  const std::wstring bare_host = colon == std::wstring::npos ? host : host.substr(0, colon);
  if (IsIpv4Address(bare_host)) {
    return true;
  }

  return bare_host.find(L'.') != std::wstring::npos && bare_host.find(L' ') == std::wstring::npos;
}

std::string FilePathToUrl(const std::wstring& path) {
  DWORD length = static_cast<DWORD>(path.size() * 3 + 32);
  std::wstring url(length, L'\0');
  if (UrlCreateFromPathW(path.c_str(), url.data(), &length, 0) != S_OK || length == 0) {
    return {};
  }

  if (!url.empty() && url.back() == L'\0') {
    url.pop_back();
  }

  return WideToUtf8(url);
}

std::wstring TruncateText(HDC hdc, const std::wstring& text, int max_width) {
  if (text.empty()) {
    return L"New Tab";
  }

  SIZE size = {};
  GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &size);
  if (size.cx <= max_width) {
    return text;
  }

  std::wstring truncated = text;
  while (!truncated.empty()) {
    truncated.pop_back();
    const std::wstring attempt = truncated + L"...";
    GetTextExtentPoint32W(hdc, attempt.c_str(), static_cast<int>(attempt.size()), &size);
    if (size.cx <= max_width) {
      return attempt;
    }
  }

  return L"...";
}

std::string EscapeHtml(const std::string& value) {
  std::string escaped;
  escaped.reserve(value.size());
  for (char ch : value) {
    switch (ch) {
      case '&':
        escaped += "&amp;";
        break;
      case '<':
        escaped += "&lt;";
        break;
      case '>':
        escaped += "&gt;";
        break;
      case '"':
        escaped += "&quot;";
        break;
      default:
        escaped.push_back(ch);
        break;
    }
  }
  return escaped;
}

std::string TrimAscii(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    return {};
  }
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

void ReplaceAll(std::string& value, const std::string& from, const std::string& to) {
  size_t start = 0;
  while ((start = value.find(from, start)) != std::string::npos) {
    value.replace(start, from.size(), to);
    start += to.size();
  }
}

std::string DecodeHtmlEntities(std::string value) {
  ReplaceAll(value, "&amp;", "&");
  ReplaceAll(value, "&lt;", "<");
  ReplaceAll(value, "&gt;", ">");
  ReplaceAll(value, "&quot;", "\"");
  ReplaceAll(value, "&#39;", "'");
  ReplaceAll(value, "&apos;", "'");
  ReplaceAll(value, "&nbsp;", " ");
  return value;
}

std::string StripTags(const std::string& value) {
  return std::regex_replace(value, std::regex("<[^>]+>"), "");
}

std::string CollapseWhitespace(const std::string& value) {
  std::string result;
  result.reserve(value.size());
  bool last_was_space = false;
  for (char ch : value) {
    const bool is_space = ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
    if (is_space) {
      if (!last_was_space && !result.empty()) {
        result.push_back(' ');
      }
      last_was_space = true;
    } else {
      result.push_back(ch);
      last_was_space = false;
    }
  }
  return TrimAscii(result);
}

std::string CleanFeedText(const std::string& value) {
  return CollapseWhitespace(StripTags(DecodeHtmlEntities(value)));
}

std::string XmlTagValue(const std::string& block, const std::string& tag) {
  const std::regex cdata_re("<" + tag + R"([^>]*><!\[CDATA\[([\s\S]*?)\]\]></)" + tag + ">",
                            std::regex::icase);
  std::smatch match;
  if (std::regex_search(block, match, cdata_re)) {
    return CleanFeedText(match[1].str());
  }
  const std::regex plain_re("<" + tag + R"([^>]*>([\s\S]*?)</)" + tag + ">", std::regex::icase);
  if (std::regex_search(block, match, plain_re)) {
    return CleanFeedText(match[1].str());
  }
  return {};
}

std::string HttpGetUtf8(const std::string& url) {
  URL_COMPONENTSW parts = {};
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  wchar_t extra[1024] = {};
  parts.dwStructSize = sizeof(parts);
  parts.lpszHostName = host;
  parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
  parts.lpszExtraInfo = extra;
  parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
  std::wstring wide_url = Utf8ToWide(url);
  if (!WinHttpCrackUrl(wide_url.c_str(), 0, 0, &parts)) {
    return {};
  }

  HINTERNET session = WinHttpOpen(L"PhantomBrowserCEF/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    return {};
  }
  HINTERNET connect = WinHttpConnect(session, std::wstring(parts.lpszHostName, parts.dwHostNameLength).c_str(),
                                     parts.nPort, 0);
  if (!connect) {
    WinHttpCloseHandle(session);
    return {};
  }

  std::wstring full_path(parts.lpszUrlPath, parts.dwUrlPathLength);
  full_path += std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET request =
      WinHttpOpenRequest(connect, L"GET", full_path.c_str(), nullptr, WINHTTP_NO_REFERER,
                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!request) {
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return {};
  }

  std::string result;
  if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                         0) &&
      WinHttpReceiveResponse(request, nullptr)) {
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX);
    if (status >= 200 && status < 300) {
      for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available) || available == 0) {
          break;
        }
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) {
          break;
        }
        chunk.resize(read);
        result += chunk;
      }
    }
  }

  WinHttpCloseHandle(request);
  WinHttpCloseHandle(connect);
  WinHttpCloseHandle(session);
  return result;
}

std::string NormalizeVersionString(std::string value) {
  value = TrimAscii(value);
  if (!value.empty() && (value.front() == 'v' || value.front() == 'V')) {
    value.erase(value.begin());
  }
  return value;
}

std::vector<int> ParseVersionNumbers(const std::string& value) {
  std::vector<int> parts;
  std::string current;
  for (char ch : NormalizeVersionString(value)) {
    if (ch >= '0' && ch <= '9') {
      current.push_back(ch);
      continue;
    }
    if (!current.empty()) {
      parts.push_back(std::stoi(current));
      current.clear();
    }
  }
  if (!current.empty()) {
    parts.push_back(std::stoi(current));
  }
  return parts;
}

int CompareVersions(const std::string& left, const std::string& right) {
  const std::vector<int> left_parts = ParseVersionNumbers(left);
  const std::vector<int> right_parts = ParseVersionNumbers(right);
  const size_t size = std::max(left_parts.size(), right_parts.size());
  for (size_t index = 0; index < size; ++index) {
    const int lhs = index < left_parts.size() ? left_parts[index] : 0;
    const int rhs = index < right_parts.size() ? right_parts[index] : 0;
    if (lhs != rhs) {
      return lhs < rhs ? -1 : 1;
    }
  }
  return 0;
}

UpdateStatusEntry SnapshotUpdateCache() {
  std::scoped_lock lock(g_update_cache_lock);
  return g_update_cache;
}

void BeginUpdateCheck(const std::string& current_version, bool force) {
  bool should_start = false;
  {
    std::scoped_lock lock(g_update_cache_lock);
    const auto now = std::chrono::steady_clock::now();
    g_update_cache.current_version = current_version;
    const bool fresh = g_update_cache.ready && !force && (now - g_update_cache.checked_at) < kUpdateCacheTtl;
    if (!g_update_cache.loading && !fresh) {
      g_update_cache.loading = true;
      g_update_cache.error.clear();
      should_start = true;
    }
  }

  if (!should_start) {
    return;
  }

  std::thread([current_version]() {
    UpdateStatusEntry result;
    result.current_version = current_version;
    result.checked_at = std::chrono::steady_clock::now();

    const std::string body = HttpGetUtf8(kGithubLatestReleaseApi);
    if (body.empty()) {
      result.error = "Failed to reach GitHub releases API";
    } else {
      CefRefPtr<CefValue> parsed = CefParseJSON(body, JSON_PARSER_RFC);
      if (!parsed || parsed->GetType() != VTYPE_DICTIONARY) {
        result.error = "Invalid GitHub release response";
      } else {
        CefRefPtr<CefDictionaryValue> dict = parsed->GetDictionary();
        result.latest_version = NormalizeVersionString(dict->GetString("tag_name"));
        if (result.latest_version.empty()) {
          result.latest_version = NormalizeVersionString(dict->GetString("name"));
        }
        result.release_url = dict->GetString("html_url");
        result.published_at = dict->GetString("published_at");
        if (result.latest_version.empty() || result.release_url.empty()) {
          result.error = "GitHub release data is incomplete";
        } else {
          result.has_update = CompareVersions(current_version, result.latest_version) < 0;
          result.ready = true;
        }
      }
    }

    std::scoped_lock lock(g_update_cache_lock);
    g_update_cache = result;
    g_update_cache.loading = false;
  }).detach();
}

std::vector<NewsFeedItem> ParseNewsFeed(const std::string& xml) {
  std::vector<NewsFeedItem> items;
  const std::regex item_re(R"(<item\b[\s\S]*?</item>)", std::regex::icase);
  auto begin = std::sregex_iterator(xml.begin(), xml.end(), item_re);
  auto end = std::sregex_iterator();
  for (auto it = begin; it != end && items.size() < 8; ++it) {
    const std::string block = it->str();
    NewsFeedItem item;
    item.title = XmlTagValue(block, "title");
    item.link = XmlTagValue(block, "link");
    item.source = XmlTagValue(block, "source");
    item.desc = XmlTagValue(block, "description");
    if (!item.title.empty() && !item.link.empty()) {
      if (item.source.empty()) {
        item.source = "Google News";
      }
      items.push_back(std::move(item));
    }
  }
  if (!items.empty()) {
    return items;
  }

  const std::regex entry_re(R"(<entry\b[\s\S]*?</entry>)", std::regex::icase);
  begin = std::sregex_iterator(xml.begin(), xml.end(), entry_re);
  for (auto it = begin; it != end && items.size() < 8; ++it) {
    const std::string block = it->str();
    NewsFeedItem item;
    item.title = XmlTagValue(block, "title");
    item.desc = XmlTagValue(block, "summary");
    if (item.desc.empty()) {
      item.desc = XmlTagValue(block, "content");
    }
    std::smatch link_match;
    if (std::regex_search(block, link_match,
                          std::regex(R"(<link[^>]+href=["']([^"']+)["'])", std::regex::icase))) {
      item.link = CleanFeedText(link_match[1].str());
    }
    if (!item.title.empty() && !item.link.empty()) {
      items.push_back(std::move(item));
    }
  }
  return items;
}

std::vector<NewsFeedSource> WorldNewsSources(const std::string& preset) {
  if (preset == "wire") {
    return {
        {"Reuters", {"https://feeds.reuters.com/reuters/worldNews"}},
        {"AP", {"https://apnews.com/hub/ap-top-news?output=rss"}},
        {"BBC", {"https://feeds.bbci.co.uk/news/world/rss.xml"}},
    };
  }

  if (preset == "public") {
    return {
        {"BBC", {"https://feeds.bbci.co.uk/news/world/rss.xml"}},
        {"Al Jazeera", {"https://www.aljazeera.com/xml/rss/all.xml"}},
        {"NPR", {"https://feeds.npr.org/1004/rss.xml"}},
    };
  }

  return {
      {"Reuters", {"https://feeds.reuters.com/reuters/worldNews"}},
      {"BBC", {"https://feeds.bbci.co.uk/news/world/rss.xml"}},
      {"AP", {"https://apnews.com/hub/ap-top-news?output=rss"}},
      {"Al Jazeera", {"https://www.aljazeera.com/xml/rss/all.xml"}},
  };
}

std::vector<NewsFeedSource> TopicNewsSources(const std::string& topic) {
  if (topic == "technology") {
    return {
        {"Reuters Tech", {"https://feeds.reuters.com/reuters/technologyNews"}},
        {"Ars Technica", {"https://feeds.arstechnica.com/arstechnica/index"}},
        {"The Verge", {"https://www.theverge.com/rss/index.xml"}},
    };
  }
  if (topic == "business") {
    return {
        {"Reuters Business", {"https://feeds.reuters.com/reuters/businessNews"}},
        {"AP Business", {"https://apnews.com/hub/business?output=rss"}},
        {"CNBC", {"https://www.cnbc.com/id/10001147/device/rss/rss.html"}},
    };
  }
  if (topic == "sport") {
    return {
        {"BBC Sport", {"https://feeds.bbci.co.uk/sport/rss.xml?edition=uk"}},
        {"ESPN", {"https://www.espn.com/espn/rss/news"}},
        {"Sky Sports", {"https://www.skysports.com/rss/12040"}},
    };
  }
  if (topic == "science") {
    return {
        {"ScienceDaily", {"https://www.sciencedaily.com/rss/all.xml"}},
        {"NASA", {"https://www.nasa.gov/rss/dyn/breaking_news.rss"}},
        {"New Scientist", {"https://www.newscientist.com/feed/home/"}},
    };
  }
  if (topic == "gaming") {
    return {
        {"IGN", {"https://feeds.ign.com/ign/games-all"}},
        {"GameSpot", {"https://www.gamespot.com/feeds/mashup/"}},
        {"Polygon", {"https://www.polygon.com/rss/index.xml"}},
    };
  }
  return {};
}

std::vector<NewsFeedSource> RegionalNewsSources(const std::string& country, const std::string& preset) {
  std::string normalized = country;
  std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });

  if (normalized == "RU") {
    if (preset == "independent") {
      return {
          {"Mediazona", {"https://zona.media/rss", "https://en.zona.media/rss"}},
          {"Important Stories", {"https://istories.media/rss/all/", "https://storage.googleapis.com/istories/rss/all.xml"}},
          {"Verstka", {"https://verstka.media/feed", "https://verstka.media/rss"}},
          {"The Moscow Times", {"https://www.themoscowtimes.com/feeds/news"}},
          {"Meduza", {"https://meduza.io/rss2/all", "https://meduza.space/rss2/all", "https://meduza.help/rss2/all"}},
      };
    }
    if (preset == "fontanka_first") {
      return {
          {"Fontanka", {"https://www.fontanka.ru/fontanka.rss"}},
          {"Meduza", {"https://meduza.io/rss2/all", "https://meduza.space/rss2/all", "https://meduza.help/rss2/all"}},
          {"The Moscow Times", {"https://www.themoscowtimes.com/feeds/news"}},
          {"Mediazona", {"https://zona.media/rss", "https://en.zona.media/rss"}},
      };
    }
    return {
        {"Mediazona", {"https://zona.media/rss", "https://en.zona.media/rss"}},
        {"Important Stories", {"https://istories.media/rss/all/", "https://storage.googleapis.com/istories/rss/all.xml"}},
        {"Verstka", {"https://verstka.media/feed", "https://verstka.media/rss"}},
        {"The Moscow Times", {"https://www.themoscowtimes.com/feeds/news"}},
        {"Meduza", {"https://meduza.io/rss2/all", "https://meduza.space/rss2/all", "https://meduza.help/rss2/all"}},
        {"Fontanka", {"https://www.fontanka.ru/fontanka.rss"}},
    };
  }

  if (normalized == "GB") {
    return {
        {"BBC UK", {"https://feeds.bbci.co.uk/news/uk/rss.xml"}},
        {"The Guardian", {"https://www.theguardian.com/uk/rss"}},
        {"Reuters", {"https://feeds.reuters.com/Reuters/worldNews"}},
    };
  }

  if (normalized == "DE") {
    return {
        {"Der Spiegel", {"https://www.spiegel.de/schlagzeilen/index.rss"}},
        {"ZEIT", {"https://newsfeed.zeit.de/index"}},
        {"Reuters", {"https://feeds.reuters.com/Reuters/worldNews"}},
    };
  }

  return {
      {"NPR", {"https://feeds.npr.org/1001/rss.xml"}},
      {"Reuters US", {"https://feeds.reuters.com/reuters/domesticNews"}},
      {"AP US", {"https://apnews.com/hub/us-news?output=rss"}},
  };
}

std::vector<NewsFeedItem> CollectNewsFromSources(const std::vector<NewsFeedSource>& sources,
                                                 size_t limit) {
  std::vector<NewsFeedItem> items;
  std::vector<std::string> seen;

  for (const NewsFeedSource& source : sources) {
    std::string xml;
    for (const std::string& url : source.urls) {
      xml = HttpGetUtf8(url);
      if (!xml.empty()) {
        break;
      }
    }
    if (xml.empty()) {
      continue;
    }

    auto parsed = ParseNewsFeed(xml);
    for (auto& item : parsed) {
      if (item.title.empty() || item.link.empty()) {
        continue;
      }
      const std::string key = item.title + "|" + item.link;
      if (std::find(seen.begin(), seen.end(), key) != seen.end()) {
        continue;
      }
      seen.push_back(key);
      item.source = source.name;
      items.push_back(std::move(item));
      if (items.size() >= limit) {
        return items;
      }
    }
  }

  return items;
}

std::string NormalizeNewsCountry(const std::string& country) {
  std::string normalized;
  normalized.reserve(country.size());
  for (char ch : country) {
    if (!std::isspace(static_cast<unsigned char>(ch))) {
      normalized.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
    }
  }
  if (normalized.empty()) {
    return "US";
  }
  return normalized;
}

CefRefPtr<CefListValue> NewsItemsToList(const std::vector<NewsFeedItem>& items) {
  CefRefPtr<CefListValue> list = CefListValue::Create();
  for (size_t index = 0; index < items.size(); ++index) {
    CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
    item->SetString("title", items[index].title);
    item->SetString("link", items[index].link);
    item->SetString("source", items[index].source);
    item->SetString("desc", items[index].desc);
    list->SetDictionary(index, item);
  }
  return list;
}

std::string BuildNewsCacheKey(const std::string& country, const PhantomSettings& settings);

NewsCacheEntry SnapshotNewsCache(const std::string& country, const PhantomSettings& settings) {
  const std::lock_guard<std::mutex> guard(g_news_cache_lock);
  const auto it = g_news_cache.find(BuildNewsCacheKey(country, settings));
  if (it == g_news_cache.end()) {
    return {};
  }
  return it->second;
}

std::string BuildNewsCacheKey(const std::string& country, const PhantomSettings& settings) {
  return NormalizeNewsCountry(country) + "|" + settings.news_topic + "|" + settings.news_world_sources +
         "|" + settings.news_ru_sources;
}

void BeginNewsFetch(const std::string& country, const PhantomSettings& settings) {
  const std::string normalized = NormalizeNewsCountry(country);
  const std::string cache_key = BuildNewsCacheKey(normalized, settings);
  bool should_fetch = false;

  {
    const std::lock_guard<std::mutex> guard(g_news_cache_lock);
    NewsCacheEntry& entry = g_news_cache[cache_key];
    const auto now = std::chrono::steady_clock::now();
    const bool fresh = entry.ready && (now - entry.updated_at) < kNewsCacheTtl;
    if (!entry.loading && !fresh) {
      entry.loading = true;
      entry.error.clear();
      should_fetch = true;
    }
  }

  if (!should_fetch) {
    return;
  }

  std::thread([normalized, cache_key, settings]() {
    NewsCacheEntry result;
    result.loading = false;
    result.ready = true;
    result.updated_at = std::chrono::steady_clock::now();

    try {
      result.regional = CollectNewsFromSources(RegionalNewsSources(normalized, settings.news_ru_sources), 10);
      const std::vector<NewsFeedSource> topic_sources = TopicNewsSources(settings.news_topic);
      if (!topic_sources.empty()) {
        result.world = CollectNewsFromSources(topic_sources, 10);
      } else {
        result.world = CollectNewsFromSources(WorldNewsSources(settings.news_world_sources), 10);
      }
      if (result.regional.empty()) {
        result.regional = result.world;
      }
      if (result.world.empty() && !result.regional.empty()) {
        result.world = result.regional;
      }
      if (result.regional.empty() && result.world.empty()) {
        result.error = "News sources are temporarily unavailable";
      }
    } catch (...) {
      result.error = "News fetch failed";
    }

    const std::lock_guard<std::mutex> guard(g_news_cache_lock);
    NewsCacheEntry& entry = g_news_cache[cache_key];
    if (!result.regional.empty()) {
      entry.regional = result.regional;
    }
    if (!result.world.empty()) {
      entry.world = result.world;
    }
    entry.loading = false;
    entry.ready = true;
    entry.updated_at = result.updated_at;
    entry.error = result.error;
  }).detach();
}

double ZoomFactorFromLevel(double zoom_level) {
  return std::pow(1.2, zoom_level);
}

int ZoomPercentFromLevel(double zoom_level) {
  return static_cast<int>(std::lround(ZoomFactorFromLevel(zoom_level) * 100.0));
}

std::wstring PermissionTitleFromMediaFlags(uint32_t flags) {
  const bool mic = (flags & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0;
  const bool cam = (flags & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0;
  if (mic && cam) {
    return L"Camera and microphone";
  }
  if (cam) {
    return L"Camera";
  }
  if (mic) {
    return L"Microphone";
  }
  return L"Media access";
}

std::wstring PermissionIconFromMediaFlags(uint32_t flags) {
  const bool mic = (flags & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0;
  const bool cam = (flags & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0;
  if (mic && cam) {
    return L"CM";
  }
  if (cam) {
    return L"CA";
  }
  if (mic) {
    return L"MI";
  }
  return L"PE";
}

std::wstring PermissionDescriptionFromMediaFlags(uint32_t flags) {
  const bool mic = (flags & CEF_MEDIA_PERMISSION_DEVICE_AUDIO_CAPTURE) != 0;
  const bool cam = (flags & CEF_MEDIA_PERMISSION_DEVICE_VIDEO_CAPTURE) != 0;
  if (mic && cam) {
    return L"This site wants access to your camera and microphone.";
  }
  if (cam) {
    return L"This site wants access to your camera.";
  }
  if (mic) {
    return L"This site wants access to your microphone.";
  }
  return L"This site requested media access.";
}

std::wstring PermissionTitleFromRequestFlags(uint32_t flags) {
  if ((flags & CEF_PERMISSION_TYPE_NOTIFICATIONS) != 0) {
    return L"Notifications";
  }
  if ((flags & CEF_PERMISSION_TYPE_GEOLOCATION) != 0) {
    return L"Location";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0 &&
      (flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"Camera and microphone";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0) {
    return L"Camera";
  }
  if ((flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"Microphone";
  }
  if ((flags & CEF_PERMISSION_TYPE_CLIPBOARD) != 0) {
    return L"Clipboard";
  }
  if ((flags & CEF_PERMISSION_TYPE_MULTIPLE_DOWNLOADS) != 0) {
    return L"Multiple downloads";
  }
  return L"Permission request";
}

std::wstring PermissionIconFromRequestFlags(uint32_t flags) {
  if ((flags & CEF_PERMISSION_TYPE_NOTIFICATIONS) != 0) {
    return L"NO";
  }
  if ((flags & CEF_PERMISSION_TYPE_GEOLOCATION) != 0) {
    return L"LO";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0 &&
      (flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"CM";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0) {
    return L"CA";
  }
  if ((flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"MI";
  }
  if ((flags & CEF_PERMISSION_TYPE_CLIPBOARD) != 0) {
    return L"CL";
  }
  if ((flags & CEF_PERMISSION_TYPE_MULTIPLE_DOWNLOADS) != 0) {
    return L"DL";
  }
  return L"PE";
}

std::wstring PermissionDescriptionFromRequestFlags(uint32_t flags) {
  if ((flags & CEF_PERMISSION_TYPE_NOTIFICATIONS) != 0) {
    return L"This site wants to send notifications.";
  }
  if ((flags & CEF_PERMISSION_TYPE_GEOLOCATION) != 0) {
    return L"This site wants access to your location.";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0 &&
      (flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"This site wants access to your camera and microphone.";
  }
  if ((flags & CEF_PERMISSION_TYPE_CAMERA_STREAM) != 0) {
    return L"This site wants access to your camera.";
  }
  if ((flags & CEF_PERMISSION_TYPE_MIC_STREAM) != 0) {
    return L"This site wants access to your microphone.";
  }
  if ((flags & CEF_PERMISSION_TYPE_CLIPBOARD) != 0) {
    return L"This site wants access to your clipboard.";
  }
  if ((flags & CEF_PERMISSION_TYPE_MULTIPLE_DOWNLOADS) != 0) {
    return L"This site wants permission to download multiple files.";
  }
  return L"This site requested a permission.";
}

}  // namespace

BrowserWindow::BrowserWindow(HINSTANCE instance)
    : instance_(instance) {
  INITCOMMONCONTROLSEX controls = {};
  controls.dwSize = sizeof(controls);
  controls.dwICC = ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&controls);
}

BrowserWindow::~BrowserWindow() {
  download_scan_service_.Stop();
  if (edit_brush_ != nullptr) {
    DeleteObject(edit_brush_);
  }
  if (ui_font_ != nullptr) {
    DeleteObject(ui_font_);
  }
  if (small_font_ != nullptr) {
    DeleteObject(small_font_);
  }
}

bool BrowserWindow::Create() {
  const wchar_t* class_name = L"PhantomCefBrowserWindow";

  WNDCLASSW window_class = {};
  window_class.lpfnWndProc = &BrowserWindow::WindowProc;
  window_class.hInstance = instance_;
  window_class.lpszClassName = class_name;
  window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  window_class.hbrBackground = CreateSolidBrush(kBgColor);
  RegisterClassW(&window_class);

  hwnd_ = CreateWindowExW(
      0,
      class_name,
      L"Phantom Browser CEF",
      WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN |
          WS_CLIPSIBLINGS,
      CW_USEDEFAULT,
      CW_USEDEFAULT,
      1440,
      920,
      nullptr,
      nullptr,
      instance_,
      this);

  if (hwnd_ == nullptr) {
    return false;
  }

  data_store_.Initialize();
  download_scan_service_.Start();
  newtab_url_ = "phantom://newtab";
  settings_url_ = "phantom://settings";

  CreateTab(newtab_url_, true);
  ApplySettingsToUi();
  return true;
}

void BrowserWindow::Show(int command_show) {
  ShowWindow(hwnd_, command_show);
  UpdateWindow(hwnd_);
}

void BrowserWindow::OnTabBrowserCreated(int tab_id, CefRefPtr<CefBrowser> browser) {
  BrowserTab* tab = tab_manager_.BindBrowser(tab_id, browser);
  if (tab == nullptr) {
    if (browser) {
      browser->GetHost()->CloseBrowser(false);
    }
    return;
  }

  ResizeBrowser(*tab);
  const HWND browser_hwnd = browser->GetHost()->GetWindowHandle();
  ShowWindow(browser_hwnd, tab->active ? SW_SHOW : SW_HIDE);
  if (tab->active) {
    browser->GetHost()->SetFocus(true);
  }
}

void BrowserWindow::OnTabBrowserClosed(int tab_id) {
  DestroyTabUi(tab_id);
  BrowserTab* next_active = tab_manager_.DetachBrowser(tab_id);
  if (tab_manager_.Empty()) {
    if (window_closing_) {
      PostMessageW(hwnd_, kMessageBrowserClosed, 0, 0);
      return;
    }
    CreateTab(newtab_url_, true);
    return;
  }

  if (next_active != nullptr) {
    ActivateTab(next_active->id);
  }
  LayoutChrome();
}

void BrowserWindow::OnTabAddressChanged(int tab_id, const std::string& url) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr) {
    return;
  }

  if (!tab->error_page_url.empty() && url == tab->error_page_url) {
    if (tab->active) {
      SyncAddressBar();
    }
    return;
  }

  tab->error_page_url.clear();
  tab->url = url;
  if (!IsInternalPage(url)) {
    last_external_tab_id_ = tab_id;
  }
  if (tab->active) {
    SyncAddressBar();
  }
}

void BrowserWindow::OnTabTitleChanged(int tab_id, const std::wstring& title) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr) {
    return;
  }

  tab->title = title.empty() ? L"New Tab" : title;
  if (const TabUi* ui = FindTabUi(tab_id); ui && ui->tab_button != nullptr) {
    InvalidateRect(ui->tab_button, nullptr, TRUE);
  }
  if (tab->active) {
    UpdateWindowTitle();
  }
}

void BrowserWindow::OnTabLoadingStateChanged(
    int tab_id, bool is_loading, bool can_go_back, bool can_go_forward) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr) {
    return;
  }

  tab->loading = is_loading;
  tab->can_go_back = can_go_back;
  tab->can_go_forward = can_go_forward;
  if (const TabUi* ui = FindTabUi(tab_id); ui && ui->tab_button != nullptr) {
    InvalidateRect(ui->tab_button, nullptr, TRUE);
  }
  if (!is_loading) {
    data_store_.RecordHistory(WideToUtf8(tab->title), tab->url);
  }
  if (tab->active) {
    UpdateNavigationButtons();
    InvalidateRect(reload_button_, nullptr, TRUE);
  }
}

void BrowserWindow::OnTabLoadError(
    int tab_id, cef_errorcode_t error_code, const std::string& error_text, const std::string& failed_url) {
  if (error_code == ERR_ABORTED) {
    return;
  }

  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr) {
    return;
  }

  const std::string normalized_failed_url = NormalizeNavigationTarget(failed_url);
  tab->loading = false;
  tab->url = normalized_failed_url;
  tab->title = L"Load Error";
  tab->can_go_back = tab->browser && tab->browser->CanGoBack();
  tab->can_go_forward = tab->browser && tab->browser->CanGoForward();
  tab->error_page_url = BuildLoadErrorPageUrl(normalized_failed_url, error_code, error_text);

  if (tab->browser && !tab->error_page_url.empty()) {
    tab->browser->GetMainFrame()->LoadURL(tab->error_page_url);
  }

  if (const TabUi* ui = FindTabUi(tab_id); ui && ui->tab_button != nullptr) {
    InvalidateRect(ui->tab_button, nullptr, TRUE);
  }
  if (tab->active) {
    SyncAddressBar();
    UpdateWindowTitle();
  }
}

void BrowserWindow::OnDownloadCreated(int, int download_id, const std::string& url, const std::string& file_name) {
  DownloadEntry entry;
  entry.id = download_id;
  entry.url = url;
  entry.file_name = file_name;
  entry.state = "in_progress";
  entry.vt_state = "pending";
  entry.created_at = entry.updated_at =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();
  data_store_.UpsertDownload(entry);
  download_toast_id_ = download_id;
  download_toast_name_ = Utf8ToWide(file_name.empty() ? url : file_name);
  download_toast_status_ = L"Starting";
  download_toast_warn_ = false;
  download_toast_visible_ = true;
  download_toast_deadline_ = 0;
  UpdateDownloadToastLayout();
  ShowWindow(download_panel_, SW_SHOW);
  ShowWindow(download_close_button_, SW_SHOW);
  SetTimer(hwnd_, kTimerDownloadToast, 600, nullptr);
}

void BrowserWindow::OnDownloadUpdated(int,
                                      int download_id,
                                      const std::string& file_path,
                                      const std::string& mime_type,
                                      bool is_complete,
                                      bool is_canceled,
                                      int64_t received_bytes,
                                      int64_t total_bytes) {
  DownloadEntry entry = data_store_.FindDownload(download_id).value_or(DownloadEntry{});
  entry.id = download_id;
  entry.file_path = file_path;
  entry.mime_type = mime_type;
  entry.received_bytes = received_bytes;
  entry.total_bytes = total_bytes;
  entry.updated_at =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();

  if (is_canceled) {
    entry.state = "canceled";
    entry.vt_state = "skipped";
    data_store_.UpsertDownload(entry);
    download_toast_id_ = download_id;
    download_toast_name_ = Utf8ToWide(entry.file_name.empty() ? file_path : entry.file_name);
    download_toast_status_ = L"Canceled";
    download_toast_warn_ = true;
    download_toast_visible_ = true;
    download_toast_deadline_ = GetTickCount64() + 4500;
    UpdateDownloadToastLayout();
    ShowWindow(download_panel_, SW_SHOW);
    ShowWindow(download_close_button_, SW_SHOW);
    SetTimer(hwnd_, kTimerDownloadToast, 600, nullptr);
    return;
  }

  if (!is_complete) {
    entry.state = "in_progress";
    data_store_.UpsertDownload(entry);
    download_toast_id_ = download_id;
    download_toast_name_ = Utf8ToWide(entry.file_name.empty() ? file_path : entry.file_name);
    if (total_bytes > 0) {
      download_toast_status_ =
          std::to_wstring((received_bytes * 100) / std::max<int64_t>(1, total_bytes)) + L"% downloaded";
    } else {
      download_toast_status_ = L"Downloading";
    }
    download_toast_warn_ = false;
    download_toast_visible_ = true;
    download_toast_deadline_ = 0;
    UpdateDownloadToastLayout();
    ShowWindow(download_panel_, SW_SHOW);
    ShowWindow(download_close_button_, SW_SHOW);
    SetTimer(hwnd_, kTimerDownloadToast, 600, nullptr);
    return;
  }

  entry.state = "completed";
  entry.vt_state = "queued";
  data_store_.UpsertDownload(entry);
  download_toast_id_ = download_id;
  download_toast_name_ = Utf8ToWide(entry.file_name.empty() ? file_path : entry.file_name);
  download_toast_status_ = L"Download completed";
  download_toast_warn_ = false;
  download_toast_visible_ = true;
  download_toast_deadline_ = 0;
  UpdateDownloadToastLayout();
  ShowWindow(download_panel_, SW_SHOW);
  ShowWindow(download_close_button_, SW_SHOW);
  SetTimer(hwnd_, kTimerDownloadToast, 600, nullptr);

  const std::string api_key = data_store_.GetVirusTotalApiKey();
  if (api_key.empty() || file_path.empty()) {
    VirusTotalScanResult result;
    result.has_result = false;
    result.message = api_key.empty() ? "VirusTotal API key is not configured" : "Download path unavailable";
    data_store_.SetVirusTotalResult(download_id, result);
    RefreshDownloadToast();
    return;
  }

  download_toast_status_ = L"VirusTotal scanning";
  download_scan_service_.EnqueueVirusTotalScan(download_id, Utf8ToWide(file_path), api_key);
}

void BrowserWindow::OnFindResult(
    int tab_id, int, int count, int active_match_ordinal, bool final_update) {
  const BrowserTab* tab = ActiveTab();
  if (!find_bar_visible_ || tab == nullptr || tab->id != tab_id) {
    return;
  }

  find_total_matches_ = count;
  find_active_ordinal_ = active_match_ordinal;
  if (count <= 0) {
    find_result_text_ = final_update ? L"0 / 0" : L"Searching";
  } else {
    find_result_text_ =
        std::to_wstring(active_match_ordinal) + L" / " + std::to_wstring(count);
  }
  if (find_panel_ != nullptr) {
    InvalidateRect(find_panel_, nullptr, TRUE);
  }
}

void BrowserWindow::OnMediaAccessRequest(
    int tab_id,
    const std::string& origin,
    uint32_t requested_permissions,
    CefRefPtr<CefMediaAccessCallback> callback) {
  ClearPermissionPrompt();
  permission_overlay_visible_ = true;
  permission_is_media_ = true;
  permission_tab_id_ = tab_id;
  permission_prompt_id_ = 0;
  permission_requested_permissions_ = requested_permissions;
  permission_origin_ = Utf8ToWide(origin);
  permission_title_ = PermissionTitleFromMediaFlags(requested_permissions);
  permission_desc_ = PermissionDescriptionFromMediaFlags(requested_permissions);
  permission_icon_ = PermissionIconFromMediaFlags(requested_permissions);
  pending_media_access_callback_ = callback;
  pending_permission_prompt_callback_ = nullptr;
  UpdatePermissionOverlayLayout();
  ShowWindow(permission_panel_, SW_SHOW);
  ShowWindow(permission_allow_button_, SW_SHOW);
  ShowWindow(permission_deny_button_, SW_SHOW);
  InvalidateRect(permission_panel_, nullptr, TRUE);
}

void BrowserWindow::OnPermissionPromptRequest(
    int tab_id,
    uint64_t prompt_id,
    const std::string& origin,
    uint32_t requested_permissions,
    CefRefPtr<CefPermissionPromptCallback> callback) {
  ClearPermissionPrompt();
  permission_overlay_visible_ = true;
  permission_is_media_ = false;
  permission_tab_id_ = tab_id;
  permission_prompt_id_ = prompt_id;
  permission_requested_permissions_ = requested_permissions;
  permission_origin_ = Utf8ToWide(origin);
  permission_title_ = PermissionTitleFromRequestFlags(requested_permissions);
  permission_desc_ = PermissionDescriptionFromRequestFlags(requested_permissions);
  permission_icon_ = PermissionIconFromRequestFlags(requested_permissions);
  pending_media_access_callback_ = nullptr;
  pending_permission_prompt_callback_ = callback;
  UpdatePermissionOverlayLayout();
  ShowWindow(permission_panel_, SW_SHOW);
  ShowWindow(permission_allow_button_, SW_SHOW);
  ShowWindow(permission_deny_button_, SW_SHOW);
  InvalidateRect(permission_panel_, nullptr, TRUE);
}

void BrowserWindow::OnPermissionPromptDismissed(
    int tab_id, uint64_t prompt_id, cef_permission_request_result_t) {
  if (!permission_overlay_visible_) {
    return;
  }
  if (permission_tab_id_ != tab_id) {
    return;
  }
  if (!permission_is_media_ && permission_prompt_id_ != prompt_id) {
    return;
  }
  ClearPermissionPrompt();
}

void BrowserWindow::OpenPopupInNewTab(const std::string& url) {
  CreateTab(NormalizeNavigationTarget(url), true);
}

LRESULT CALLBACK BrowserWindow::WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    const auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(lparam);
    auto* window = static_cast<BrowserWindow*>(create_struct->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    window->hwnd_ = hwnd;
  }

  auto* window = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (window != nullptr) {
    return window->HandleMessage(message, wparam, lparam);
  }

  return DefWindowProcW(hwnd, message, wparam, lparam);
}

LRESULT CALLBACK BrowserWindow::AddressSubclassProc(HWND hwnd,
                                                    UINT message,
                                                    WPARAM wparam,
                                                    LPARAM lparam,
                                                    UINT_PTR subclass_id,
                                                    DWORD_PTR ref_data) {
  auto* window = reinterpret_cast<BrowserWindow*>(ref_data);
  if (message == WM_KEYDOWN && wparam == VK_RETURN && window != nullptr) {
    window->NavigateFromAddressBar();
    return 0;
  }

  if (message == WM_KEYDOWN && wparam == VK_ESCAPE && window != nullptr) {
    window->SyncAddressBar();
    return 0;
  }

  if (message == WM_SETFOCUS && window != nullptr) {
    PostMessageW(hwnd, EM_SETSEL, 0, -1);
  }

  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, AddressSubclassProc, subclass_id);
  }

  return DefSubclassProc(hwnd, message, wparam, lparam);
}

LRESULT CALLBACK BrowserWindow::FindSubclassProc(HWND hwnd,
                                                 UINT message,
                                                 WPARAM wparam,
                                                 LPARAM lparam,
                                                 UINT_PTR subclass_id,
                                                 DWORD_PTR ref_data) {
  auto* window = reinterpret_cast<BrowserWindow*>(ref_data);
  if (window != nullptr && message == WM_KEYDOWN) {
    if (wparam == VK_RETURN) {
      window->RunFind(!(GetKeyState(VK_SHIFT) & 0x8000), true);
      return 0;
    }
    if (wparam == VK_ESCAPE) {
      window->HideFindBar(true);
      return 0;
    }
    if (wparam == VK_F3) {
      window->RunFind(!(GetKeyState(VK_SHIFT) & 0x8000), true);
      return 0;
    }
  }

  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, FindSubclassProc, subclass_id);
  }

  return DefSubclassProc(hwnd, message, wparam, lparam);
}

LRESULT BrowserWindow::HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_CREATE:
      CreateControls();
      return 0;

    case WM_SIZE:
      LayoutChrome(LOWORD(lparam), HIWORD(lparam));
      return 0;

    case WM_COMMAND: {
      const int control_id = LOWORD(wparam);
      if (control_id == kControlFindEdit && HIWORD(wparam) == EN_CHANGE) {
        RunFind(true, false);
        return 0;
      }

      if (HIWORD(wparam) != BN_CLICKED) {
        break;
      }

      switch (control_id) {
        case kControlBack:
          if (BrowserTab* tab = ActiveTab(); tab && tab->browser && tab->browser->CanGoBack()) {
            tab->browser->GoBack();
          }
          return 0;
        case kControlForward:
          if (BrowserTab* tab = ActiveTab(); tab && tab->browser && tab->browser->CanGoForward()) {
            tab->browser->GoForward();
          }
          return 0;
        case kControlReload:
          if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
            if (tab->browser->IsLoading()) {
              tab->browser->StopLoad();
            } else {
              tab->browser->Reload();
            }
          }
          return 0;
        case kControlSettings:
          OpenSettingsPage();
          return 0;
        case kControlHistory:
          OpenHistoryPage();
          return 0;
        case kControlBookmarks:
          OpenBookmarksPage();
          return 0;
        case kControlDownloads:
          OpenDownloadsPage();
          return 0;
        case kControlBookmarkPage:
          ToggleBookmarkForActivePage();
          return 0;
        case kControlZoomOut:
          AdjustActiveZoom(-1);
          return 0;
        case kControlZoomReset:
          ResetActiveZoom();
          return 0;
        case kControlZoomIn:
          AdjustActiveZoom(1);
          return 0;
        case kControlNewTab:
          CreateTab(newtab_url_, true);
          return 0;
        case kControlFindPrev:
          RunFind(false, true);
          return 0;
        case kControlFindNext:
          RunFind(true, true);
          return 0;
        case kControlFindClose:
          HideFindBar(true);
          return 0;
        case kControlDownloadClose:
          HideDownloadToast();
          return 0;
        case kControlPermissionAllow:
          ResolvePermissionPrompt(true);
          return 0;
        case kControlPermissionDeny:
          ResolvePermissionPrompt(false);
          return 0;
        case kControlCloseWindow:
          PostMessageW(hwnd_, WM_CLOSE, 0, 0);
          return 0;
        case kControlMinimize:
          ShowWindow(hwnd_, SW_MINIMIZE);
          return 0;
        case kControlMaximize:
          ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
          return 0;
        default:
          if (control_id >= kTabButtonBase && control_id < kTabCloseBase) {
            ActivateTab(control_id - kTabButtonBase);
            return 0;
          }
          if (control_id >= kTabCloseBase) {
            CloseTab(control_id - kTabCloseBase);
            return 0;
          }
          break;
      }
      break;
    }

    case WM_NCHITTEST:
      return HandleNcHitTest(lparam);

    case WM_DRAWITEM:
      HandleDrawItem(reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
      return TRUE;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
      return reinterpret_cast<LRESULT>(HandleCtlColor(reinterpret_cast<HDC>(wparam),
                                                      reinterpret_cast<HWND>(lparam)));

    case WM_PAINT: {
      PAINTSTRUCT paint = {};
      HDC hdc = BeginPaint(hwnd_, &paint);
      PaintChrome(hdc);
      EndPaint(hwnd_, &paint);
      return 0;
    }

    case WM_ERASEBKGND:
      return TRUE;

    case WM_SETFOCUS:
      if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
        tab->browser->GetHost()->SetFocus(true);
      }
      return 0;

    case WM_KEYDOWN:
      if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
        if (wparam == 'F') {
          ShowFindBar();
          return 0;
        }
        if (wparam == 'L') {
          SetFocus(address_edit_);
          return 0;
        }
        if (wparam == 'H') {
          OpenHistoryPage();
          return 0;
        }
        if (wparam == 'J') {
          OpenDownloadsPage();
          return 0;
        }
        if (wparam == 'D') {
          ToggleBookmarkForActivePage();
          return 0;
        }
        if (wparam == 'B' && (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
          OpenBookmarksPage();
          return 0;
        }
      }
      if (wparam == VK_ESCAPE && find_bar_visible_) {
        HideFindBar(true);
        return 0;
      }
      if (wparam == VK_ESCAPE && permission_overlay_visible_) {
        ResolvePermissionPrompt(false);
        return 0;
      }
      if (wparam == VK_F3) {
        if (!find_bar_visible_) {
          ShowFindBar();
        } else {
          RunFind((GetKeyState(VK_SHIFT) & 0x8000) == 0, true);
        }
        return 0;
      }
      break;

    case WM_TIMER:
      if (wparam == kTimerDownloadToast) {
        RefreshDownloadToast();
        return 0;
      }
      break;

    case WM_CLOSE:
      if (!window_closing_) {
        window_closing_ = true;
        if (data_store_.GetSettings().self_destruct) {
          data_store_.WipeAll();
        }
        ClearPermissionPrompt();
        CloseAllTabsForShutdown();
        return 0;
      }
      DestroyWindow(hwnd_);
      return 0;

    case kMessageBrowserClosed:
      DestroyWindow(hwnd_);
      return 0;

    case WM_DESTROY:
      CefQuitMessageLoop();
      return 0;

    default:
      break;
  }

  return DefWindowProcW(hwnd_, message, wparam, lparam);
}

LRESULT BrowserWindow::HandleNcHitTest(LPARAM lparam) {
  const LRESULT hit = DefWindowProcW(hwnd_, WM_NCHITTEST, 0, lparam);
  if (hit != HTCLIENT) {
    return hit;
  }

  POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
  ScreenToClient(hwnd_, &point);

  if (point.y >= 0 && point.y < kTopBarHeight) {
    const HWND controls[] = {
        close_window_button_, minimize_button_, maximize_button_, new_tab_button_, back_button_,
        forward_button_, reload_button_, settings_button_, history_button_, bookmarks_button_,
        downloads_button_, bookmark_page_button_, zoom_out_button_, zoom_reset_button_, zoom_in_button_,
        address_edit_};
    for (HWND control : controls) {
      if (control == nullptr) {
        continue;
      }
      RECT rect = {};
      GetWindowRect(control, &rect);
      ScreenToClient(hwnd_, reinterpret_cast<POINT*>(&rect.left));
      ScreenToClient(hwnd_, reinterpret_cast<POINT*>(&rect.right));
      if (PtInRect(&rect, point)) {
        return HTCLIENT;
      }
    }

    for (const auto& entry : tab_ui_) {
      const HWND controls_for_tab[] = {entry.second.tab_button, entry.second.close_button};
      for (HWND control : controls_for_tab) {
        if (control == nullptr) {
          continue;
        }
        RECT rect = {};
        GetWindowRect(control, &rect);
        ScreenToClient(hwnd_, reinterpret_cast<POINT*>(&rect.left));
        ScreenToClient(hwnd_, reinterpret_cast<POINT*>(&rect.right));
        if (PtInRect(&rect, point)) {
          return HTCLIENT;
        }
      }
    }
    return HTCAPTION;
  }

  return HTCLIENT;
}

void BrowserWindow::HandleDrawItem(const DRAWITEMSTRUCT* draw_item) {
  if (draw_item == nullptr) {
    return;
  }

  const UINT control_id = draw_item->CtlID;
  if (control_id == kControlCloseWindow) {
    DrawWindowButton(draw_item, L'X');
    return;
  }
  if (control_id == kControlMinimize) {
    DrawWindowButton(draw_item, L'_');
    return;
  }
  if (control_id == kControlMaximize) {
    DrawWindowButton(draw_item, IsZoomed(hwnd_) ? L'R' : L'M');
    return;
  }
  if (control_id == kControlBack) {
    DrawGlyphButton(draw_item, L"\x2190", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlForward) {
    DrawGlyphButton(draw_item, L"\x2192", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlReload) {
    const BrowserTab* tab = ActiveTab();
    DrawGlyphButton(draw_item, (tab && tab->loading) ? L"\x00D7" : L"\x21BB",
                    IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlSettings) {
    DrawGlyphButton(draw_item, L"\x2699", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlHistory) {
    DrawGlyphButton(draw_item, L"H", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlBookmarks) {
    DrawGlyphButton(draw_item, L"\x2630", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlDownloads) {
    DrawGlyphButton(draw_item, L"\x2193", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlBookmarkPage) {
    const BrowserTab* tab = ActiveTab();
    const bool on =
        tab != nullptr && !tab->url.empty() && !IsInternalPage(tab->url) && data_store_.IsBookmarked(tab->url);
    DrawGlyphButton(draw_item, on ? L"\x2605" : L"\x2606", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlZoomOut) {
    DrawGlyphButton(draw_item, L"\x2212", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlZoomReset) {
    DrawGlyphButton(draw_item, ZoomLabel(), IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlZoomIn) {
    DrawGlyphButton(draw_item, L"+", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlNewTab) {
    DrawGlyphButton(draw_item, L"+", IsWindowEnabled(draw_item->hwndItem));
    return;
  }
  if (control_id == kControlFindPanel) {
    DrawOverlayPanel(draw_item, false);
    return;
  }
  if (control_id == kControlDownloadPanel) {
    DrawOverlayPanel(draw_item, download_toast_warn_);
    return;
  }
  if (control_id == kControlPermissionPanel) {
    DrawOverlayPanel(draw_item, false);
    return;
  }
  if (control_id == kControlFindPrev) {
    DrawGlyphButton(draw_item, L"\x2190", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlFindNext) {
    DrawGlyphButton(draw_item, L"\x2192", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlFindClose || control_id == kControlDownloadClose) {
    DrawGlyphButton(draw_item, L"\x00D7", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlPermissionAllow) {
    DrawGlyphButton(draw_item, L"Allow", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id == kControlPermissionDeny) {
    DrawGlyphButton(draw_item, L"Deny", IsWindowEnabled(draw_item->hwndItem), true);
    return;
  }
  if (control_id >= kTabButtonBase && control_id < kTabCloseBase) {
    if (const BrowserTab* tab = FindTab(control_id - kTabButtonBase)) {
      DrawTabButton(draw_item, *tab);
    }
    return;
  }
  if (control_id >= kTabCloseBase) {
    if (const BrowserTab* tab = FindTab(control_id - kTabCloseBase)) {
      DrawTabCloseButton(draw_item, *tab);
    }
  }
}

HBRUSH BrowserWindow::HandleCtlColor(HDC hdc, HWND control) {
  SetTextColor(hdc, kTextColor);
  SetBkMode(hdc, TRANSPARENT);

  if (control == address_edit_ || control == find_edit_) {
    SetBkColor(hdc, RGB(16, 22, 31));
    return edit_brush_;
  }

  return reinterpret_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
}

void BrowserWindow::CreateControls() {
  ui_font_ = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  small_font_ = CreateFontW(-12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  edit_brush_ = CreateSolidBrush(RGB(16, 22, 31));

  const DWORD button_style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW;
  close_window_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                         reinterpret_cast<HMENU>(kControlCloseWindow), instance_, nullptr);
  minimize_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                     reinterpret_cast<HMENU>(kControlMinimize), instance_, nullptr);
  maximize_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                     reinterpret_cast<HMENU>(kControlMaximize), instance_, nullptr);

  back_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                 reinterpret_cast<HMENU>(kControlBack), instance_, nullptr);
  forward_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                    reinterpret_cast<HMENU>(kControlForward), instance_, nullptr);
  reload_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                   reinterpret_cast<HMENU>(kControlReload), instance_, nullptr);
  settings_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                     reinterpret_cast<HMENU>(kControlSettings), instance_, nullptr);
  history_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                    reinterpret_cast<HMENU>(kControlHistory), instance_, nullptr);
  bookmarks_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                      reinterpret_cast<HMENU>(kControlBookmarks), instance_, nullptr);
  downloads_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                      reinterpret_cast<HMENU>(kControlDownloads), instance_, nullptr);
  bookmark_page_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                          reinterpret_cast<HMENU>(kControlBookmarkPage), instance_, nullptr);
  zoom_out_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                     reinterpret_cast<HMENU>(kControlZoomOut), instance_, nullptr);
  zoom_reset_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                       reinterpret_cast<HMENU>(kControlZoomReset), instance_, nullptr);
  zoom_in_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                    reinterpret_cast<HMENU>(kControlZoomIn), instance_, nullptr);
  new_tab_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                    reinterpret_cast<HMENU>(kControlNewTab), instance_, nullptr);
  find_panel_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                reinterpret_cast<HMENU>(kControlFindPanel), instance_, nullptr);
  find_prev_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                      reinterpret_cast<HMENU>(kControlFindPrev), instance_, nullptr);
  find_next_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                      reinterpret_cast<HMENU>(kControlFindNext), instance_, nullptr);
  find_close_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                       reinterpret_cast<HMENU>(kControlFindClose), instance_, nullptr);
  download_panel_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                    reinterpret_cast<HMENU>(kControlDownloadPanel), instance_, nullptr);
  download_close_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                           reinterpret_cast<HMENU>(kControlDownloadClose), instance_, nullptr);
  permission_panel_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                      reinterpret_cast<HMENU>(kControlPermissionPanel), instance_, nullptr);
  permission_allow_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                             reinterpret_cast<HMENU>(kControlPermissionAllow), instance_, nullptr);
  permission_deny_button_ = CreateWindowExW(0, L"BUTTON", L"", button_style, 0, 0, 0, 0, hwnd_,
                                            reinterpret_cast<HMENU>(kControlPermissionDeny), instance_, nullptr);

  address_edit_ = CreateWindowExW(
      0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd_,
      reinterpret_cast<HMENU>(kControlAddress), instance_, nullptr);
  find_edit_ = CreateWindowExW(
      0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd_,
      reinterpret_cast<HMENU>(kControlFindEdit), instance_, nullptr);

  const HWND controls[] = {
      back_button_,         forward_button_,      reload_button_,       settings_button_,
      history_button_,      bookmarks_button_,    downloads_button_,    bookmark_page_button_, zoom_out_button_,
      zoom_reset_button_,   zoom_in_button_,      new_tab_button_,
      close_window_button_, minimize_button_,     maximize_button_,     address_edit_,
      find_panel_,          find_edit_,           find_prev_button_,    find_next_button_,
      find_close_button_,   download_panel_,      download_close_button_,
      permission_panel_,    permission_allow_button_, permission_deny_button_};
  for (HWND control : controls) {
    SendMessageW(control, WM_SETFONT,
                 reinterpret_cast<WPARAM>(control == address_edit_ ? ui_font_ : small_font_), TRUE);
  }
  SendMessageW(address_edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(2, 10));
  SendMessageW(find_edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(2, 2));

  SetWindowSubclass(address_edit_, AddressSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
  SetWindowSubclass(find_edit_, FindSubclassProc, 2, reinterpret_cast<DWORD_PTR>(this));
  ShowWindow(find_panel_, SW_HIDE);
  ShowWindow(find_edit_, SW_HIDE);
  ShowWindow(find_prev_button_, SW_HIDE);
  ShowWindow(find_next_button_, SW_HIDE);
  ShowWindow(find_close_button_, SW_HIDE);
  ShowWindow(download_panel_, SW_HIDE);
  ShowWindow(download_close_button_, SW_HIDE);
  ShowWindow(permission_panel_, SW_HIDE);
  ShowWindow(permission_allow_button_, SW_HIDE);
  ShowWindow(permission_deny_button_, SW_HIDE);
  UpdateNavigationButtons();
}

void BrowserWindow::LayoutChrome(int width, int height) {
  if (hwnd_ == nullptr) {
    return;
  }

  if (width == 0 || height == 0) {
    RECT client = {};
    GetClientRect(hwnd_, &client);
    width = client.right - client.left;
    height = client.bottom - client.top;
  }

  const int control_height = kTopBarHeight;
  const int window_button_width = 46;
  const int right_group_width = window_button_width * 3;
  const int frame_inset = IsZoomed(hwnd_) ? 8 : 0;
  const PhantomSettings settings = data_store_.GetSettings();
  if (settings.btn_side == "left") {
    MoveWindow(close_window_button_, frame_inset, frame_inset, window_button_width, control_height, TRUE);
    MoveWindow(minimize_button_, frame_inset + window_button_width, frame_inset, window_button_width,
               control_height, TRUE);
    MoveWindow(maximize_button_, frame_inset + window_button_width * 2, frame_inset, window_button_width,
               control_height, TRUE);
  } else {
    MoveWindow(minimize_button_, width - right_group_width - frame_inset, frame_inset, window_button_width,
               control_height, TRUE);
    MoveWindow(maximize_button_, width - window_button_width * 2 - frame_inset, frame_inset,
               window_button_width, control_height, TRUE);
    MoveWindow(close_window_button_, width - window_button_width - frame_inset, frame_inset, window_button_width,
               control_height, TRUE);
  }

  UpdateTabLayout(width);

  const RECT nav_rect = NavBarRect();
  const int nav_button = 24;
  int x = 10;
  MoveWindow(back_button_, x, nav_rect.top + 4, nav_button, 22, TRUE);
  x += nav_button + 6;
  MoveWindow(forward_button_, x, nav_rect.top + 4, nav_button, 22, TRUE);
  x += nav_button + 6;
  MoveWindow(reload_button_, x, nav_rect.top + 4, nav_button, 22, TRUE);
  x += nav_button + 10;
  MoveWindow(bookmark_page_button_, x, nav_rect.top + 4, nav_button, 22, TRUE);
  x += nav_button + 10;

  address_frame_rect_ = {x, nav_rect.top + 4, width - 10, nav_rect.bottom - 4};
  const int address_edit_width =
      std::max<int>(120, static_cast<int>(address_frame_rect_.right - address_frame_rect_.left - 46));
  MoveWindow(address_edit_, address_frame_rect_.left + 26, address_frame_rect_.top + 1,
             address_edit_width, 20, TRUE);
  UpdateFindBarLayout();
  UpdateDownloadToastLayout();
  UpdatePermissionOverlayLayout();

  const RECT bottom_rect = BottomBarRect();
  const int footer_button = 22;
  const int footer_y = bottom_rect.top + 4;
  MoveWindow(settings_button_, 10, footer_y, 34, 22, TRUE);
  MoveWindow(history_button_, 50, footer_y, 34, 22, TRUE);
  MoveWindow(bookmarks_button_, 90, footer_y, 34, 22, TRUE);
  MoveWindow(downloads_button_, 130, footer_y, 34, 22, TRUE);

  int zoom_x = width - 10;
  zoom_x -= footer_button;
  MoveWindow(zoom_in_button_, zoom_x, footer_y, footer_button, 22, TRUE);
  zoom_x -= 6;
  zoom_x -= 42;
  MoveWindow(zoom_reset_button_, zoom_x, footer_y, 42, 22, TRUE);
  zoom_x -= 6;
  zoom_x -= footer_button;
  MoveWindow(zoom_out_button_, zoom_x, footer_y, footer_button, 22, TRUE);

  for (const auto& tab : tab_manager_.Tabs()) {
    if (tab->browser) {
      ResizeBrowser(*tab);
    }
  }

  InvalidateRect(hwnd_, nullptr, TRUE);
}

RECT BrowserWindow::ContentBounds() const {
  RECT client = {};
  GetClientRect(hwnd_, &client);
  client.top += kChromeHeight;
  client.bottom -= kBottomBarHeight;
  return client;
}

RECT BrowserWindow::AddressFrameRect() const {
  return address_frame_rect_;
}

RECT BrowserWindow::TopBarRect() const {
  RECT rect = {};
  GetClientRect(hwnd_, &rect);
  rect.bottom = kTopBarHeight;
  return rect;
}

RECT BrowserWindow::NavBarRect() const {
  RECT rect = {};
  GetClientRect(hwnd_, &rect);
  rect.top = kTopBarHeight;
  rect.bottom = kChromeHeight;
  return rect;
}

RECT BrowserWindow::BottomBarRect() const {
  RECT rect = {};
  GetClientRect(hwnd_, &rect);
  rect.top = rect.bottom - kBottomBarHeight;
  return rect;
}

void BrowserWindow::PaintChrome(HDC hdc) {
  RECT client = {};
  GetClientRect(hwnd_, &client);
  HBRUSH bg = CreateSolidBrush(kBgColor);
  FillRect(hdc, &client, bg);
  DeleteObject(bg);

  const RECT top_rect = TopBarRect();
  const RECT nav_rect = NavBarRect();
  const RECT bottom_rect = BottomBarRect();

  HBRUSH top_brush = CreateSolidBrush(kBgColor);
  FillRect(hdc, &top_rect, top_brush);
  DeleteObject(top_brush);

  HBRUSH nav_brush = CreateSolidBrush(RGB(11, 16, 23));
  FillRect(hdc, &nav_rect, nav_brush);
  DeleteObject(nav_brush);

  HBRUSH bottom_brush = CreateSolidBrush(RGB(11, 16, 23));
  FillRect(hdc, &bottom_rect, bottom_brush);
  DeleteObject(bottom_brush);

  HPEN divider_pen = CreatePen(PS_SOLID, 1, kBorderColor);
  HPEN old_pen = static_cast<HPEN>(SelectObject(hdc, divider_pen));
  MoveToEx(hdc, 0, top_rect.bottom - 1, nullptr);
  LineTo(hdc, client.right, top_rect.bottom - 1);
  MoveToEx(hdc, 0, nav_rect.bottom - 1, nullptr);
  LineTo(hdc, client.right, nav_rect.bottom - 1);
  MoveToEx(hdc, 0, bottom_rect.top, nullptr);
  LineTo(hdc, client.right, bottom_rect.top);
  SelectObject(hdc, old_pen);
  DeleteObject(divider_pen);

  DrawRoundRectFill(hdc, address_frame_rect_, RGB(16, 22, 31), RGB(42, 53, 66), 10);

  SetBkMode(hdc, TRANSPARENT);
  const BrowserTab* tab = ActiveTab();
  const std::string visible_url = tab ? (tab->url.empty() ? tab->initial_url : tab->url) : "";
  const wchar_t* lock_glyph = L"\x25CE";
  COLORREF lock_color = kDimColor;
  if (!visible_url.empty()) {
    if (IsInternalPage(visible_url) || visible_url.rfind("https://", 0) == 0) {
      lock_glyph = L"\x25CF";
      lock_color = kGreenColor;
    } else if (visible_url.rfind("http://", 0) == 0) {
      lock_glyph = L"!";
      lock_color = RGB(247, 196, 84);
    }
  }
  SetTextColor(hdc, lock_color);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));
  RECT lock_rect = {address_frame_rect_.left + 7, address_frame_rect_.top + 3,
                    address_frame_rect_.left + 24, address_frame_rect_.bottom};
  DrawTextW(hdc, lock_glyph, -1, &lock_rect, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
  SelectObject(hdc, old_font);

  PaintTopBar(hdc, top_rect);
  PaintBottomBar(hdc, bottom_rect);
}

void BrowserWindow::PaintFindOverlay(HDC hdc, const RECT& bounds) const {
  DrawRoundRectFill(hdc, bounds, RGB(12, 17, 24), kBorderStrongColor, 14);
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, kMutedColor);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));
  RECT title_rect = bounds;
  title_rect.left += 12;
  title_rect.top += 2;
  title_rect.right -= 122;
  title_rect.bottom = bounds.top + 20;
  DrawTextW(hdc, L"Find in page", -1, &title_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
  if (!find_result_text_.empty()) {
    SetTextColor(hdc, kTextColor);
    RECT result_rect = bounds;
    result_rect.right -= 98;
    result_rect.top += 2;
    result_rect.left = result_rect.right - 72;
    DrawTextW(hdc, find_result_text_.c_str(), -1, &result_rect,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
  }
  SelectObject(hdc, old_font);
}

void BrowserWindow::PaintDownloadToast(HDC hdc, const RECT& bounds) const {
  DrawRoundRectFill(hdc, bounds, RGB(12, 17, 24),
                    download_toast_warn_ ? RGB(94, 45, 52) : kBorderStrongColor, 14);
  SetBkMode(hdc, TRANSPARENT);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));
  SetTextColor(hdc, download_toast_warn_ ? kRedColor : kGreenColor);
  RECT icon_rect = {bounds.left + 12, bounds.top + 9, bounds.left + 28, bounds.top + 27};
  DrawTextW(hdc, L"\x2193", -1, &icon_rect, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
  RECT name_rect = {bounds.left + 32, bounds.top + 7, bounds.right - 34, bounds.top + 24};
  SetTextColor(hdc, kTextColor);
  const std::wstring title = TruncateText(hdc, download_toast_name_.empty() ? L"Download" : download_toast_name_,
                                          name_rect.right - name_rect.left);
  DrawTextW(hdc, title.c_str(), -1, &name_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
  RECT status_rect = {bounds.left + 32, bounds.top + 21, bounds.right - 34, bounds.bottom - 6};
  SetTextColor(hdc, download_toast_warn_ ? kRedColor : kTextColor);
  DrawTextW(hdc, download_toast_status_.c_str(), -1, &status_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
  SelectObject(hdc, old_font);
}

void BrowserWindow::PaintPermissionOverlay(HDC hdc, const RECT& bounds) const {
  HBRUSH backdrop = CreateSolidBrush(RGB(7, 11, 17));
  FillRect(hdc, &bounds, backdrop);
  DeleteObject(backdrop);

  const RECT card = permission_panel_rect_;
  DrawRoundRectFill(hdc, card, RGB(12, 17, 24), kBorderStrongColor, 20);
  SetBkMode(hdc, TRANSPARENT);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));

  RECT icon_rect = {card.left + 18, card.top + 18, card.left + 58, card.top + 52};
  DrawRoundRectFill(hdc, icon_rect, RGB(15, 38, 28), RGB(41, 97, 67), 12);
  SetTextColor(hdc, kGreenColor);
  DrawTextW(hdc, permission_icon_.c_str(), -1, &icon_rect, DT_CENTER | DT_SINGLELINE | DT_VCENTER);

  RECT title_rect = {card.left + 18, card.top + 64, card.right - 18, card.top + 92};
  SetTextColor(hdc, kTextColor);
  DrawTextW(hdc, permission_title_.c_str(), -1, &title_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

  RECT origin_rect = {card.left + 18, card.top + 96, card.right - 18, card.top + 118};
  SetTextColor(hdc, kTextColor);
  DrawTextW(hdc, permission_origin_.c_str(), -1, &origin_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

  RECT desc_rect = {card.left + 18, card.top + 126, card.right - 18, card.top + 170};
  DrawTextW(hdc, permission_desc_.c_str(), -1, &desc_rect, DT_LEFT | DT_WORDBREAK);

  SelectObject(hdc, old_font);
}

void BrowserWindow::PaintTopBar(HDC hdc, const RECT& bounds) {
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, kMutedColor);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));
  const PhantomSettings settings = data_store_.GetSettings();
  const int window_buttons_width = 138;
  const int top_right_limit = settings.btn_side == "left" ? bounds.right - 18 : bounds.right - window_buttons_width - 18;
  const int top_left_limit = settings.btn_side == "left" ? 166 : 18;

  if (settings.self_destruct) {
    RECT panic_rect = {settings.btn_side == "left" ? 150 : 14, 7,
                       settings.btn_side == "left" ? 208 : 72, bounds.bottom - 7};
    DrawRoundRectFill(hdc, panic_rect, RGB(42, 22, 26), RGB(96, 45, 52), 11);
    SetTextColor(hdc, kRedColor);
    DrawTextW(hdc, L"SD", -1, &panic_rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
  }

  RECT brand_rect = bounds;
  if (settings.btn_side == "left") {
    brand_rect.left = settings.self_destruct ? 218 : 166;
    brand_rect.right = top_right_limit;
  } else {
    brand_rect.left = 18;
    brand_rect.right = std::max<int>(brand_rect.left + 120,
                                     static_cast<int>(top_right_limit - (settings.self_destruct ? 60 : 0)));
  }
  RECT brand_text_rect = brand_rect;
  brand_text_rect.right -= 196;
  DrawTextW(hdc, L"PHANTOM BROWSER", -1, &brand_text_rect,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);

  RECT stage_rect = {brand_rect.right - 92, 7, brand_rect.right - 8, bounds.bottom - 7};
  DrawRoundRectFill(hdc, stage_rect, RGB(15, 38, 28), RGB(41, 97, 67), 11);
  SetTextColor(hdc, kGreenColor);
  DrawTextW(hdc, L"PRE BETA", -1, &stage_rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

  RECT blocked_rect = {stage_rect.left - 152, 7, stage_rect.left - 8, bounds.bottom - 7};
  if (blocked_rect.left > top_left_limit) {
    DrawRoundRectFill(hdc, blocked_rect, RGB(14, 20, 28), RGB(26, 34, 44), 11);
    RECT dot_rect = {blocked_rect.left + 10, blocked_rect.top + 9, blocked_rect.left + 18, blocked_rect.top + 17};
    HBRUSH dot_brush = CreateSolidBrush(settings.show_shield ? kGreenColor : RGB(78, 90, 102));
    HGDIOBJ old_brush = SelectObject(hdc, dot_brush);
    Ellipse(hdc, dot_rect.left, dot_rect.top, dot_rect.right, dot_rect.bottom);
    SelectObject(hdc, old_brush);
    DeleteObject(dot_brush);
    SetTextColor(hdc, settings.show_shield ? kGreenColor : kMutedColor);
    RECT label_rect = blocked_rect;
    label_rect.left += 24;
    const std::wstring label =
        settings.show_shield ? L"Blocked " + std::to_wstring(data_store_.GetBlockedCount()) : L"Shield off";
    DrawTextW(hdc, label.c_str(), -1, &label_rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
  }

  SelectObject(hdc, old_font);
}

void BrowserWindow::PaintBottomBar(HDC hdc, const RECT& bounds) {
  SetBkMode(hdc, TRANSPARENT);
  HFONT old_font = static_cast<HFONT>(SelectObject(hdc, small_font_));

  RECT center_rect = bounds;
  center_rect.left = bounds.left + 220;
  center_rect.right = bounds.right - 220;
  SetTextColor(hdc, kMutedColor);
  DrawTextW(hdc, L"Phantom Browser", -1, &center_rect,
            DT_SINGLELINE | DT_CENTER | DT_VCENTER);
  RECT stage_rect = {center_rect.right - 104, bounds.top + 5, center_rect.right - 8, bounds.bottom - 5};
  DrawRoundRectFill(hdc, stage_rect, RGB(15, 38, 28), RGB(41, 97, 67), 10);
  SetTextColor(hdc, kGreenColor);
  DrawTextW(hdc, L"PRE BETA", -1, &stage_rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

  SelectObject(hdc, old_font);
}

void BrowserWindow::DrawRoundRectFill(
    HDC hdc, const RECT& rect, COLORREF fill, COLORREF border, int radius) const {
  HBRUSH bg_brush = CreateSolidBrush(kBgColor);
  FillRect(hdc, &rect, bg_brush);
  DeleteObject(bg_brush);
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, border);
  HGDIOBJ old_brush = SelectObject(hdc, brush);
  HGDIOBJ old_pen = SelectObject(hdc, pen);
  RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
  SelectObject(hdc, old_pen);
  SelectObject(hdc, old_brush);
  DeleteObject(brush);
  DeleteObject(pen);
}

void BrowserWindow::DrawWindowButton(const DRAWITEMSTRUCT* draw_item, wchar_t kind) const {
  RECT rect = draw_item->rcItem;
  const bool hot = (draw_item->itemState & ODS_SELECTED) != 0 || (draw_item->itemState & ODS_HOTLIGHT) != 0;
  HBRUSH bg_brush = CreateSolidBrush(kBgColor);
  FillRect(draw_item->hDC, &rect, bg_brush);
  DeleteObject(bg_brush);

  COLORREF fill = kBgColor;
  COLORREF glyph = RGB(222, 228, 235);
  if (kind == L'X' && hot) {
    fill = RGB(232, 17, 35);
    glyph = RGB(255, 255, 255);
  } else if (hot) {
    fill = RGB(35, 43, 54);
  }

  if (hot) {
    HBRUSH hover_brush = CreateSolidBrush(fill);
    FillRect(draw_item->hDC, &rect, hover_brush);
    DeleteObject(hover_brush);
  }

  HPEN pen = CreatePen(PS_SOLID, 1, glyph);
  HPEN old_pen = static_cast<HPEN>(SelectObject(draw_item->hDC, pen));
  HGDIOBJ old_brush = SelectObject(draw_item->hDC, GetStockObject(NULL_BRUSH));
  const int center_x = (rect.left + rect.right) / 2;
  const int center_y = (rect.top + rect.bottom) / 2;

  if (kind == L'_') {
    MoveToEx(draw_item->hDC, center_x - 5, center_y + 4, nullptr);
    LineTo(draw_item->hDC, center_x + 5, center_y + 4);
  } else if (kind == L'M') {
    Rectangle(draw_item->hDC, center_x - 5, center_y - 4, center_x + 5, center_y + 4);
  } else if (kind == L'R') {
    Rectangle(draw_item->hDC, center_x - 3, center_y - 5, center_x + 5, center_y + 3);
    MoveToEx(draw_item->hDC, center_x - 5, center_y - 2, nullptr);
    LineTo(draw_item->hDC, center_x + 3, center_y - 2);
    LineTo(draw_item->hDC, center_x + 3, center_y + 6);
  } else {
    MoveToEx(draw_item->hDC, center_x - 4, center_y - 4, nullptr);
    LineTo(draw_item->hDC, center_x + 4, center_y + 4);
    MoveToEx(draw_item->hDC, center_x + 4, center_y - 4, nullptr);
    LineTo(draw_item->hDC, center_x - 4, center_y + 4);
  }

  SelectObject(draw_item->hDC, old_brush);
  SelectObject(draw_item->hDC, old_pen);
  DeleteObject(pen);
}

void BrowserWindow::DrawGlyphButton(
    const DRAWITEMSTRUCT* draw_item, const std::wstring& glyph, bool enabled, bool accent) const {
  RECT rect = draw_item->rcItem;
  const bool hot = (draw_item->itemState & ODS_SELECTED) != 0 || (draw_item->itemState & ODS_HOTLIGHT) != 0;
  const COLORREF fill = accent ? (hot ? RGB(26, 34, 45) : RGB(16, 22, 31))
                               : hot ? kPanelHover : RGB(11, 16, 23);
  const COLORREF border = accent ? RGB(58, 69, 82) : hot ? kBorderStrongColor : RGB(11, 16, 23);
  DrawRoundRectFill(draw_item->hDC, rect, fill, border, accent ? 10 : 8);
  SetBkMode(draw_item->hDC, TRANSPARENT);
  SetTextColor(draw_item->hDC, enabled ? kTextColor : kDimColor);
  HFONT old_font = static_cast<HFONT>(SelectObject(draw_item->hDC, small_font_));
  DrawTextW(draw_item->hDC, glyph.c_str(), -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
  SelectObject(draw_item->hDC, old_font);
}

void BrowserWindow::DrawOverlayPanel(const DRAWITEMSTRUCT* draw_item, bool warning) const {
  RECT rect = draw_item->rcItem;
  if (draw_item->CtlID == kControlFindPanel) {
    PaintFindOverlay(draw_item->hDC, rect);
  } else if (draw_item->CtlID == kControlDownloadPanel) {
    PaintDownloadToast(draw_item->hDC, rect);
  }
}

void BrowserWindow::DrawTabButton(const DRAWITEMSTRUCT* draw_item, const BrowserTab& tab) const {
  RECT rect = draw_item->rcItem;
  const bool hot = (draw_item->itemState & ODS_SELECTED) != 0 || (draw_item->itemState & ODS_HOTLIGHT) != 0;
  const COLORREF fill = tab.active ? RGB(12, 17, 24) : hot ? RGB(15, 24, 34) : kBgColor;
  const COLORREF border = tab.active ? kBorderColor : hot ? RGB(32, 40, 51) : kBgColor;
  DrawRoundRectFill(draw_item->hDC, rect, fill, border, 10);

  if (tab.active) {
    HPEN accent_pen = CreatePen(PS_SOLID, 1, RGB(66, 81, 98));
    HPEN old_pen = static_cast<HPEN>(SelectObject(draw_item->hDC, accent_pen));
    MoveToEx(draw_item->hDC, rect.left + 9, rect.top + 1, nullptr);
    LineTo(draw_item->hDC, rect.right - 9, rect.top + 1);
    SelectObject(draw_item->hDC, old_pen);
    DeleteObject(accent_pen);
  }

  RECT dot_rect = {rect.left + 10, rect.top + 10, rect.left + 17, rect.top + 17};
  HBRUSH dot_brush = CreateSolidBrush(tab.loading ? RGB(74, 85, 97) : kGreenColor);
  HGDIOBJ old = SelectObject(draw_item->hDC, dot_brush);
  Ellipse(draw_item->hDC, dot_rect.left, dot_rect.top, dot_rect.right, dot_rect.bottom);
  SelectObject(draw_item->hDC, old);
  DeleteObject(dot_brush);

  SetBkMode(draw_item->hDC, TRANSPARENT);
  SetTextColor(draw_item->hDC, tab.active ? kTextColor : hot ? kTextColor : kMutedColor);
  HFONT old_font = static_cast<HFONT>(SelectObject(draw_item->hDC, small_font_));
  RECT text_rect = rect;
  text_rect.left += 23;
  text_rect.right -= 18;
  const std::wstring text = TruncateText(draw_item->hDC, tab.title, text_rect.right - text_rect.left);
  DrawTextW(draw_item->hDC, text.c_str(), -1, &text_rect, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
  SelectObject(draw_item->hDC, old_font);
}

void BrowserWindow::DrawTabCloseButton(const DRAWITEMSTRUCT* draw_item, const BrowserTab& tab) const {
  RECT rect = draw_item->rcItem;
  const bool hot = (draw_item->itemState & ODS_SELECTED) != 0 || (draw_item->itemState & ODS_HOTLIGHT) != 0;
  const COLORREF fill = hot ? RGB(50, 25, 29) : tab.active ? RGB(12, 17, 24) : kBgColor;
  const COLORREF border = hot ? RGB(94, 45, 52) : fill;
  DrawRoundRectFill(draw_item->hDC, rect, fill, border, 6);
  SetBkMode(draw_item->hDC, TRANSPARENT);
  SetTextColor(draw_item->hDC, hot ? kRedColor : kMutedColor);
  HFONT old_font = static_cast<HFONT>(SelectObject(draw_item->hDC, small_font_));
  DrawTextW(draw_item->hDC, L"\x00D7", -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
  SelectObject(draw_item->hDC, old_font);
}

BrowserTab& BrowserWindow::CreateTab(const std::string& url, bool activate) {
  const std::string normalized_url = NormalizeNavigationTarget(url.empty() ? newtab_url_ : url);
  std::wstring initial_title = L"New Tab";
  if (normalized_url == settings_url_) {
    initial_title = L"Settings";
  }

  BrowserTab& tab = tab_manager_.CreateTab(normalized_url, initial_title);
  CreateTabUi(tab.id);
  if (activate) {
    tab_manager_.ActivateTab(tab.id);
  }

  TabUi* ui = FindTabUi(tab.id);
  ui->client = new BrowserClient(this, tab.id);

  RECT bounds = ContentBounds();
  CefWindowInfo window_info;
  window_info.SetAsChild(
      hwnd_, CefRect(bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top));

  CefBrowserSettings settings;
  settings.background_color = CefColorSetARGB(255, 12, 17, 24);
  CefBrowserHost::CreateBrowser(window_info, ui->client, normalized_url, settings, nullptr, nullptr);

  LayoutChrome();
  ActivateTab(tab.id);
  return tab;
}

void BrowserWindow::CreateTabUi(int tab_id) {
  TabUi ui;
  ui.tab_button = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0,
                                  hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTabButtonBase + tab_id)),
                                  instance_, nullptr);
  ui.close_button = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0,
                                    hwnd_,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTabCloseBase + tab_id)),
                                    instance_, nullptr);
  SendMessageW(ui.tab_button, WM_SETFONT, reinterpret_cast<WPARAM>(small_font_), TRUE);
  SendMessageW(ui.close_button, WM_SETFONT, reinterpret_cast<WPARAM>(small_font_), TRUE);
  SetWindowPos(ui.close_button, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
  tab_ui_.emplace(tab_id, ui);
}

void BrowserWindow::DestroyTabUi(int tab_id) {
  auto it = tab_ui_.find(tab_id);
  if (it == tab_ui_.end()) {
    return;
  }

  if (it->second.tab_button != nullptr) {
    DestroyWindow(it->second.tab_button);
  }
  if (it->second.close_button != nullptr) {
    DestroyWindow(it->second.close_button);
  }
  tab_ui_.erase(it);
}

void BrowserWindow::ActivateTab(int tab_id) {
  if (!tab_manager_.ActivateTab(tab_id)) {
    return;
  }

  if (const BrowserTab* active = ActiveTab(); active != nullptr && !IsInternalPage(active->url)) {
    last_external_tab_id_ = active->id;
  }

  for (const auto& tab : tab_manager_.Tabs()) {
    if (tab->browser) {
      const HWND browser_hwnd = tab->browser->GetHost()->GetWindowHandle();
      if (browser_hwnd != nullptr) {
        ShowWindow(browser_hwnd, tab->active ? SW_SHOW : SW_HIDE);
      }
    }

    if (const TabUi* ui = FindTabUi(tab->id)) {
      if (ui->tab_button != nullptr) {
        InvalidateRect(ui->tab_button, nullptr, TRUE);
      }
      if (ui->close_button != nullptr) {
        InvalidateRect(ui->close_button, nullptr, TRUE);
      }
    }
  }

  SyncAddressBar();
  UpdateNavigationButtons();
  UpdateWindowTitle();
  InvalidateRect(zoom_reset_button_, nullptr, TRUE);
  if (find_bar_visible_ && !last_find_query_.empty()) {
    RunFind(true, false);
  }
}

void BrowserWindow::CloseTab(int tab_id) {
  BrowserTab* tab = FindTab(tab_id);
  if (tab == nullptr || !tab_manager_.CloseTab(tab_id)) {
    return;
  }

  if (tab->browser) {
    tab->browser->GetHost()->CloseBrowser(false);
  } else {
    OnTabBrowserClosed(tab_id);
  }
}

void BrowserWindow::CloseAllTabsForShutdown() {
  tab_manager_.CloseAllTabs();
  for (const auto& tab : tab_manager_.Tabs()) {
    if (tab->browser) {
      tab->browser->GetHost()->CloseBrowser(false);
    }
  }
  if (tab_manager_.Empty()) {
    PostMessageW(hwnd_, kMessageBrowserClosed, 0, 0);
  }
}

void BrowserWindow::UpdateTabLayout(int width) {
  const PhantomSettings settings = data_store_.GetSettings();
  const int start_x = settings.btn_side == "left" ? 150 : 12;
  const int top = 4;
  const int tab_height = kTopBarHeight - 6;
  const int window_controls_width = 46 * 3;
  const int center_reserved = 166;
  const int right_margin = settings.btn_side == "left" ? 12 : window_controls_width + center_reserved;
  const int add_width = 28;
  const int spacing = 6;
  const int available = std::max(140, width - start_x - right_margin - add_width - spacing);
  const int count = std::max(1, static_cast<int>(tab_manager_.Tabs().size()));
  const int tab_width = std::clamp((available - spacing * std::max(0, count - 1)) / count, 68, 220);

  int x = start_x;
  for (const auto& tab : tab_manager_.Tabs()) {
    if (TabUi* ui = FindTabUi(tab->id)) {
      MoveWindow(ui->tab_button, x, top, tab_width, tab_height, TRUE);
      MoveWindow(ui->close_button, x + tab_width - 22, top + 7, 16, 16, TRUE);
      if (tab_width >= 88) {
        ShowWindow(ui->close_button, SW_SHOW);
        SetWindowPos(ui->close_button, HWND_TOP, x + tab_width - 22, top + 7, 16, 16, SWP_SHOWWINDOW);
      } else {
        ShowWindow(ui->close_button, SW_HIDE);
      }
    }
    x += tab_width + spacing;
  }

  const int max_x = width - right_margin - add_width;
  x = std::min(x, max_x);
  MoveWindow(new_tab_button_, x, top, add_width, tab_height, TRUE);
}

void BrowserWindow::ResizeBrowser(BrowserTab& tab) {
  if (!tab.browser) {
    return;
  }

  const RECT bounds = ContentBounds();
  const HWND browser_hwnd = tab.browser->GetHost()->GetWindowHandle();
  if (browser_hwnd == nullptr) {
    return;
  }

  SetWindowPos(browser_hwnd, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
               bounds.bottom - bounds.top, SWP_NOZORDER);
  tab.browser->GetHost()->WasResized();
}

void BrowserWindow::SyncAddressBar() {
  const BrowserTab* tab = ActiveTab();
  if (tab == nullptr) {
    SetAddressText({});
    return;
  }

  const std::string visible_url = tab->url.empty() ? tab->initial_url : tab->url;
  SetAddressText(IsInternalPage(visible_url) ? "" : visible_url);
}

void BrowserWindow::UpdateNavigationButtons() {
  const BrowserTab* tab = ActiveTab();
  EnableWindow(back_button_, tab && tab->can_go_back);
  EnableWindow(forward_button_, tab && tab->can_go_forward);
  EnableWindow(reload_button_, tab != nullptr);
  EnableWindow(bookmark_page_button_, tab != nullptr && !tab->url.empty() && !IsInternalPage(tab->url));
  EnableWindow(zoom_out_button_, tab != nullptr);
  EnableWindow(zoom_reset_button_, tab != nullptr);
  EnableWindow(zoom_in_button_, tab != nullptr);
  InvalidateRect(bookmark_page_button_, nullptr, TRUE);
}

void BrowserWindow::ShowFindBar() {
  find_bar_visible_ = true;
  UpdateFindBarLayout();
  ShowWindow(find_panel_, SW_SHOW);
  ShowWindow(find_edit_, SW_SHOW);
  ShowWindow(find_prev_button_, SW_SHOW);
  ShowWindow(find_next_button_, SW_SHOW);
  ShowWindow(find_close_button_, SW_SHOW);
  SetFocus(find_edit_);
  PostMessageW(find_edit_, EM_SETSEL, 0, -1);
  if (!last_find_query_.empty()) {
    RunFind(true, false);
  } else if (find_panel_) {
    find_result_text_.clear();
    InvalidateRect(find_panel_, nullptr, TRUE);
  }
}

void BrowserWindow::HideFindBar(bool clear_selection) {
  find_bar_visible_ = false;
  ShowWindow(find_panel_, SW_HIDE);
  ShowWindow(find_edit_, SW_HIDE);
  ShowWindow(find_prev_button_, SW_HIDE);
  ShowWindow(find_next_button_, SW_HIDE);
  ShowWindow(find_close_button_, SW_HIDE);
  find_result_text_.clear();
  find_total_matches_ = 0;
  find_active_ordinal_ = 0;
  if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
    tab->browser->GetHost()->StopFinding(clear_selection);
    tab->browser->GetHost()->SetFocus(true);
  }
}

void BrowserWindow::UpdateFindBarLayout() {
  RECT content = ContentBounds();
  const int width = 338;
  const int height = 44;
  find_panel_rect_ = {content.right - width - 12, content.top + 10, content.right - 12, content.top + 10 + height};
  MoveWindow(find_panel_, find_panel_rect_.left, find_panel_rect_.top,
             find_panel_rect_.right - find_panel_rect_.left,
             find_panel_rect_.bottom - find_panel_rect_.top, TRUE);
  MoveWindow(find_edit_, find_panel_rect_.left + 10, find_panel_rect_.top + 18, 190, 18, TRUE);
  MoveWindow(find_prev_button_, find_panel_rect_.left + 208, find_panel_rect_.top + 10, 34, 24, TRUE);
  MoveWindow(find_next_button_, find_panel_rect_.left + 246, find_panel_rect_.top + 10, 34, 24, TRUE);
  MoveWindow(find_close_button_, find_panel_rect_.left + 286, find_panel_rect_.top + 10, 34, 24, TRUE);
  const HWND controls[] = {find_panel_, find_edit_, find_prev_button_, find_next_button_, find_close_button_};
  for (HWND control : controls) {
    SetWindowPos(control, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
  }
}

void BrowserWindow::UpdateDownloadToastLayout() {
  RECT content = ContentBounds();
  const int width = 320;
  const int height = 54;
  const int y = content.top + (find_bar_visible_ ? 64 : 12);
  download_toast_rect_ = {content.right - width - 12, y, content.right - 12, y + height};
  MoveWindow(download_panel_, download_toast_rect_.left, download_toast_rect_.top,
             download_toast_rect_.right - download_toast_rect_.left,
             download_toast_rect_.bottom - download_toast_rect_.top, TRUE);
  MoveWindow(download_close_button_, download_toast_rect_.right - 30, download_toast_rect_.top + 10, 20, 20, TRUE);
  SetWindowPos(download_panel_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
  SetWindowPos(download_close_button_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

void BrowserWindow::UpdatePermissionOverlayLayout() {
  RECT client = {};
  GetClientRect(hwnd_, &client);
  const int width = 380;
  const int height = 232;
  permission_panel_rect_ = {(client.right - width) / 2, (client.bottom - height) / 2,
                            (client.right + width) / 2, (client.bottom + height) / 2};
  MoveWindow(permission_panel_, client.left, client.top, client.right - client.left, client.bottom - client.top, TRUE);
  MoveWindow(permission_deny_button_, permission_panel_rect_.right - 184, permission_panel_rect_.bottom - 52,
             78, 30, TRUE);
  MoveWindow(permission_allow_button_, permission_panel_rect_.right - 96, permission_panel_rect_.bottom - 52,
             78, 30, TRUE);
  const HWND controls[] = {permission_panel_, permission_deny_button_, permission_allow_button_};
  for (HWND control : controls) {
    SetWindowPos(control, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
  }
}

void BrowserWindow::RunFind(bool forward, bool find_next) {
  if (!find_bar_visible_) {
    return;
  }
  const int length = GetWindowTextLengthW(find_edit_);
  std::wstring query(length + 1, L'\0');
  GetWindowTextW(find_edit_, query.data(), length + 1);
  query.resize(length);
  last_find_query_ = query;
  if (query.empty()) {
    find_result_text_.clear();
    if (find_panel_ != nullptr) {
      InvalidateRect(find_panel_, nullptr, TRUE);
    }
    if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
      tab->browser->GetHost()->StopFinding(false);
    }
    return;
  }

  BrowserTab* tab = ActiveTab();
  if (tab == nullptr || !tab->browser) {
    return;
  }

  ++find_request_id_;
  find_result_text_ = L"Searching";
  InvalidateRect(find_panel_, nullptr, TRUE);
  tab->browser->GetHost()->Find(WideToUtf8(query), forward, false, find_next);
}

void BrowserWindow::RefreshDownloadToast() {
  if (!download_toast_visible_) {
    KillTimer(hwnd_, kTimerDownloadToast);
    return;
  }

  if (download_toast_id_ != 0) {
    const auto maybe_entry = data_store_.FindDownload(download_toast_id_);
    if (maybe_entry) {
      const DownloadEntry& entry = *maybe_entry;
      download_toast_name_ = Utf8ToWide(entry.file_name.empty() ? entry.file_path : entry.file_name);
      const std::string vt_state = entry.vt_state;
      if (entry.state == "in_progress") {
        if (entry.total_bytes > 0) {
          download_toast_status_ = std::to_wstring((entry.received_bytes * 100) /
                                                   std::max<int64_t>(1, entry.total_bytes)) +
                                   L"% downloaded";
        } else {
          download_toast_status_ = L"Downloading";
        }
        download_toast_warn_ = false;
      } else if (entry.state == "canceled") {
        download_toast_status_ = L"Canceled";
        download_toast_warn_ = true;
      } else if (vt_state == "clean") {
        download_toast_status_ = L"VirusTotal clean";
        download_toast_warn_ = false;
        if (download_toast_deadline_ == 0) {
          download_toast_deadline_ = GetTickCount64() + 5000;
        }
      } else if (vt_state == "flagged" || vt_state == "malicious" || vt_state == "suspicious") {
        download_toast_status_ = L"VirusTotal flagged";
        download_toast_warn_ = true;
        if (download_toast_deadline_ == 0) {
          download_toast_deadline_ = GetTickCount64() + 7000;
        }
      } else if (vt_state == "error" || vt_state == "unknown") {
        download_toast_status_ = L"VirusTotal unavailable";
        download_toast_warn_ = true;
        if (download_toast_deadline_ == 0) {
          download_toast_deadline_ = GetTickCount64() + 5000;
        }
      } else if (vt_state == "queued" || vt_state == "pending") {
        download_toast_status_ = L"VirusTotal scanning";
        download_toast_warn_ = false;
      } else if (entry.state == "completed") {
        download_toast_status_ = L"Download completed";
        download_toast_warn_ = false;
        if (download_toast_deadline_ == 0) {
          download_toast_deadline_ = GetTickCount64() + 5000;
        }
      }
    }
  }

  if (download_panel_ != nullptr) {
    InvalidateRect(download_panel_, nullptr, TRUE);
  }
  if (download_toast_deadline_ != 0 && GetTickCount64() >= download_toast_deadline_) {
    HideDownloadToast();
  }
}

void BrowserWindow::HideDownloadToast() {
  download_toast_visible_ = false;
  download_toast_deadline_ = 0;
  ShowWindow(download_panel_, SW_HIDE);
  ShowWindow(download_close_button_, SW_HIDE);
  KillTimer(hwnd_, kTimerDownloadToast);
}

void BrowserWindow::ResolvePermissionPrompt(bool allow) {
  if (!permission_overlay_visible_) {
    return;
  }
  if (permission_is_media_) {
    if (pending_media_access_callback_) {
      if (allow) {
        pending_media_access_callback_->Continue(permission_requested_permissions_);
      } else {
        pending_media_access_callback_->Cancel();
      }
    }
  } else {
    if (pending_permission_prompt_callback_) {
      pending_permission_prompt_callback_->Continue(
          allow ? CEF_PERMISSION_RESULT_ACCEPT : CEF_PERMISSION_RESULT_DENY);
    }
  }
  ClearPermissionPrompt();
}

void BrowserWindow::ClearPermissionPrompt() {
  permission_overlay_visible_ = false;
  permission_tab_id_ = 0;
  permission_prompt_id_ = 0;
  permission_is_media_ = false;
  permission_requested_permissions_ = 0;
  pending_media_access_callback_ = nullptr;
  pending_permission_prompt_callback_ = nullptr;
  permission_origin_.clear();
  permission_title_.clear();
  permission_desc_.clear();
  permission_icon_.clear();
  ShowWindow(permission_panel_, SW_HIDE);
  ShowWindow(permission_allow_button_, SW_HIDE);
  ShowWindow(permission_deny_button_, SW_HIDE);
  if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
    tab->browser->GetHost()->SetFocus(true);
  }
}

void BrowserWindow::ApplySettingsToUi() {
  if (hwnd_ == nullptr) {
    return;
  }
  LayoutChrome();
  InvalidateRect(hwnd_, nullptr, TRUE);
}

void BrowserWindow::UpdateWindowTitle() {
  const BrowserTab* tab = ActiveTab();
  if (tab == nullptr || tab->title.empty()) {
    SetWindowTextW(hwnd_, L"Phantom Browser CEF");
    return;
  }

  std::wstring title = tab->title + L" - Phantom Browser";
  SetWindowTextW(hwnd_, title.c_str());
}

void BrowserWindow::OpenSettingsPage() {
  CreateTab(settings_url_, true);
}

void BrowserWindow::OpenHistoryPage() {
  CreateTab("phantom://history", true);
}

void BrowserWindow::OpenBookmarksPage() {
  CreateTab("phantom://bookmarks", true);
}

void BrowserWindow::OpenDownloadsPage() {
  CreateTab("phantom://downloads", true);
}

bool BrowserWindow::ToggleBookmarkForActivePage() {
  BrowserTab* tab = ActiveTab();
  if ((tab == nullptr || tab->url.empty() || IsInternalPage(tab->url)) && last_external_tab_id_ != 0) {
    tab = FindTab(last_external_tab_id_);
  }
  if (tab == nullptr || tab->url.empty() || IsInternalPage(tab->url)) {
    return false;
  }

  const std::string url = tab->url;
  if (data_store_.IsBookmarked(url)) {
    data_store_.RemoveBookmark(url);
  } else {
    data_store_.AddBookmark(WideToUtf8(tab->title), url);
  }

  InvalidateRect(bookmark_page_button_, nullptr, TRUE);
  return true;
}

void BrowserWindow::AdjustActiveZoom(int direction) {
  if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
    CefRefPtr<CefBrowserHost> host = tab->browser->GetHost();
    host->SetZoomLevel(host->GetZoomLevel() + (direction > 0 ? 0.5 : -0.5));
    InvalidateRect(zoom_reset_button_, nullptr, TRUE);
  }
}

void BrowserWindow::ResetActiveZoom() {
  if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
    tab->browser->GetHost()->SetZoomLevel(0.0);
    InvalidateRect(zoom_reset_button_, nullptr, TRUE);
  }
}

std::wstring BrowserWindow::ZoomLabel() const {
  const BrowserTab* tab = ActiveTab();
  if (tab == nullptr || !tab->browser) {
    return L"100%";
  }
  return std::to_wstring(ZoomPercentFromLevel(tab->browser->GetHost()->GetZoomLevel())) + L"%";
}

std::string BrowserWindow::ResolveAddressInput(const std::wstring& text) const {
  const std::wstring trimmed = Trim(text);
  const PhantomSettings settings = data_store_.GetSettings();
  if (trimmed.empty()) {
    return newtab_url_;
  }

  if (StartsWithInsensitive(trimmed, L"new tab") || StartsWithInsensitive(trimmed, L"newtab") ||
      StartsWithInsensitive(trimmed, L"start page") || StartsWithInsensitive(trimmed, L"home")) {
    return newtab_url_;
  }

  if (StartsWithInsensitive(trimmed, L"settings")) {
    return settings_url_;
  }

  if (StartsWithInsensitive(trimmed, L"about:blank")) {
    return newtab_url_;
  }

  if (LooksLikeWindowsPath(trimmed)) {
    return FilePathToUrl(trimmed);
  }

  if (HasKnownScheme(trimmed)) {
    return WideToUtf8(trimmed);
  }

  const std::wstring host = HostPart(trimmed);
  if (LooksLikeResolvableHost(host) || LooksLikeUrl(trimmed)) {
    return "https://" + WideToUtf8(trimmed);
  }

  const std::string query = CefURIEncode(trimmed, false).ToString();
  if (settings.search_engine == "bing") {
    return "https://www.bing.com/search?q=" + query;
  }
  if (settings.search_engine == "duckduckgo") {
    return "https://duckduckgo.com/?q=" + query;
  }
  return "https://www.google.com/search?q=" + query;
}

std::string BrowserWindow::NormalizeNavigationTarget(const std::string& raw_url) const {
  if (raw_url.empty()) {
    return newtab_url_;
  }

  if (raw_url == "about:blank" || raw_url == "newtab" || raw_url == "new-tab") {
    return newtab_url_;
  }

  if (raw_url == "settings" || raw_url == "phantom://settings") {
    return settings_url_;
  }
  if (raw_url == "history" || raw_url == "phantom://history") {
    return "phantom://history";
  }
  if (raw_url == "bookmarks" || raw_url == "phantom://bookmarks") {
    return "phantom://bookmarks";
  }
  if (raw_url == "downloads" || raw_url == "phantom://downloads") {
    return "phantom://downloads";
  }
  if (raw_url == "whereis" || raw_url == "phantom://whereis") {
    return "phantom://whereis";
  }

  return raw_url;
}

void BrowserWindow::NavigateActive(const std::string& url) {
  if (BrowserTab* tab = ActiveTab(); tab && tab->browser) {
    const std::string normalized_url = NormalizeNavigationTarget(url);
    if (normalized_url.empty()) {
      return;
    }
    tab->error_page_url.clear();
    tab->initial_url = normalized_url;
    tab->url = normalized_url;
    tab->browser->GetMainFrame()->LoadURL(normalized_url);
  }
}

void BrowserWindow::NavigateFromAddressBar() {
  NavigateActive(ResolveAddressInput(AddressText()));
}

std::wstring BrowserWindow::AddressText() const {
  const int length = GetWindowTextLengthW(address_edit_);
  std::wstring text(length + 1, L'\0');
  GetWindowTextW(address_edit_, text.data(), length + 1);
  text.resize(length);
  return text;
}

void BrowserWindow::SetAddressText(const std::string& text) {
  SetWindowTextW(address_edit_, Utf8ToWide(text).c_str());
}

std::string BrowserWindow::AssetUrl(const std::wstring& file_name) const {
  wchar_t module_path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, module_path, MAX_PATH);

  std::wstring path(module_path);
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos) {
    path.resize(slash);
  }
  path += L"\\assets\\";
  path += file_name;
  return FilePathToUrl(path);
}

bool BrowserWindow::IsInternalPage(const std::string& url) const {
  return url.rfind("phantom://", 0) == 0 || url.find("assets/internal/") != std::string::npos;
}

std::string BrowserWindow::BuildLoadErrorPageUrl(
    const std::string& failed_url, cef_errorcode_t error_code, const std::string& error_text) const {
  std::ostringstream html;
  html << "<!doctype html><html><head><meta charset=\"utf-8\">"
       << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
       << "<title>Phantom Load Error</title>"
       << "<style>"
       << "html,body{margin:0;min-height:100%;font-family:'Segoe UI',system-ui,sans-serif;"
       << "background:radial-gradient(circle at top left,rgba(95,227,157,.10),transparent 26%),"
       << "linear-gradient(180deg,#081018,#0d1621);color:#eef3fb}"
       << "body{display:grid;place-items:center;padding:28px}"
       << ".card{width:min(720px,100%);padding:28px;border-radius:24px;"
       << "border:1px solid rgba(255,255,255,.10);background:rgba(12,18,28,.86);"
       << "box-shadow:0 24px 80px rgba(0,0,0,.38)}"
       << ".eyebrow{display:inline-flex;padding:6px 10px;border-radius:999px;"
       << "background:rgba(255,122,122,.12);border:1px solid rgba(255,122,122,.22);"
       << "color:#ff7a7a;font-size:12px;font-weight:700;letter-spacing:.12em;text-transform:uppercase}"
       << "h1{margin:18px 0 10px;font-size:38px;line-height:1.05}"
       << "p{margin:0 0 14px;color:rgba(238,243,251,.74);line-height:1.6}"
       << ".meta{margin-top:16px;padding:14px 16px;border-radius:16px;background:rgba(255,255,255,.04);"
       << "border:1px solid rgba(255,255,255,.08)}"
       << ".label{font-size:11px;text-transform:uppercase;letter-spacing:.10em;color:rgba(238,243,251,.46);margin-bottom:6px}"
       << ".value{font-family:ui-monospace,Consolas,monospace;font-size:13px;word-break:break-word}"
       << ".actions{display:flex;gap:10px;flex-wrap:wrap;margin-top:18px}"
       << ".btn{display:inline-flex;align-items:center;justify-content:center;padding:10px 14px;border-radius:12px;"
       << "border:1px solid rgba(255,255,255,.10);background:rgba(255,255,255,.04);color:#eef3fb;text-decoration:none}"
       << ".btn.primary{background:rgba(95,227,157,.12);border-color:rgba(95,227,157,.24);color:#62e3a3}"
       << "</style></head><body><section class=\"card\">"
       << "<div class=\"eyebrow\">Load Failed</div>"
       << "<h1>Page could not be opened.</h1>"
       << "<p>Phantom Browser reached the target, but Chromium could not load it successfully.</p>"
       << "<div class=\"meta\"><div class=\"label\">Requested URL</div><div class=\"value\">"
       << EscapeHtml(failed_url.empty() ? std::string("Unknown URL") : failed_url) << "</div></div>"
       << "<div class=\"meta\"><div class=\"label\">Error</div><div class=\"value\">"
       << EscapeHtml(error_text.empty() ? std::string("Unknown error") : error_text)
       << " (" << static_cast<int>(error_code) << ")</div></div>"
       << "<div class=\"actions\"><a class=\"btn primary\" href=\""
       << EscapeHtml(newtab_url_) << "\">Open New Tab</a>"
       << "<a class=\"btn\" href=\"" << EscapeHtml(settings_url_) << "\">Settings</a></div>"
       << "</section></body></html>";

  return "data:text/html;charset=utf-8," + CefURIEncode(html.str(), false).ToString();
}

std::string BrowserWindow::JsonSuccess(CefRefPtr<CefDictionaryValue> payload) const {
  CefRefPtr<CefDictionaryValue> root = CefDictionaryValue::Create();
  root->SetBool("ok", true);
  if (payload) {
    root->SetDictionary("data", payload);
  }
  CefRefPtr<CefValue> value = CefValue::Create();
  value->SetDictionary(root);
  return CefWriteJSON(value, JSON_WRITER_DEFAULT);
}

std::string BrowserWindow::JsonListResponse(CefRefPtr<CefListValue> list) const {
  CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
  payload->SetList("items", list);
  return JsonSuccess(payload);
}

std::string BrowserWindow::SettingsJson() const {
  const PhantomSettings settings = data_store_.GetSettings();
  CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
  payload->SetString("btnSide", settings.btn_side);
  payload->SetString("searchEngine", settings.search_engine);
  payload->SetString("lang", settings.lang);
  payload->SetString("safeSearch", settings.safe_search);
  payload->SetString("newsCountry", settings.news_country);
  payload->SetString("newsTopic", settings.news_topic);
  payload->SetString("newsWorldSources", settings.news_world_sources);
  payload->SetString("newsRuSources", settings.news_ru_sources);
  payload->SetString("motionLevel", settings.motion_level);
  payload->SetString("homepage", settings.homepage);
  payload->SetBool("blockAds", settings.block_ads);
  payload->SetBool("blockTrackers", settings.block_trackers);
  payload->SetBool("blockCookies", settings.block_cookies);
  payload->SetBool("sendDNT", settings.send_dnt);
  payload->SetBool("selfDestruct", settings.self_destruct);
  payload->SetBool("showShield", settings.show_shield);
  payload->SetBool("onboardingDone", settings.onboarding_done);
  payload->SetString("lastSeenVersion", settings.last_seen_version);
  payload->SetString("vtApiKey", data_store_.GetVirusTotalApiKey());
  payload->SetInt("blockedCount", data_store_.GetBlockedCount());
  return JsonSuccess(payload);
}

bool BrowserWindow::HandleBridgeRequest(CefRefPtr<CefBrowser> browser,
                                        CefRefPtr<CefFrame>,
                                        const std::string& request_json,
                                        std::string& response_json,
                                        std::string& error) {
  CefRefPtr<CefValue> request_value = CefParseJSON(request_json, JSON_PARSER_RFC);
  if (!request_value || request_value->GetType() != VTYPE_DICTIONARY) {
    error = "Invalid request";
    return false;
  }

  CefRefPtr<CefDictionaryValue> request = request_value->GetDictionary();
  const std::string command = request->GetString("cmd");

  if (command == "getSettings") {
    response_json = SettingsJson();
    return true;
  }

  if (command == "getMeta") {
    const PhantomSettings settings = data_store_.GetSettings();
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    CefRefPtr<CefListValue> notes = CefListValue::Create();
    for (size_t index = 0; index < kReleaseNotes.size(); ++index) {
      notes->SetString(index, kReleaseNotes[index]);
    }
    payload->SetString("version", data_store_.Paths().version);
    payload->SetBool("firstRun", !settings.onboarding_done);
    payload->SetString("lastVer", settings.last_seen_version);
    payload->SetList("releaseNotes", notes);
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "checkUpdates") {
    const bool force = request->GetBool("force");
    BeginUpdateCheck(data_store_.Paths().version, force);
    const UpdateStatusEntry update = SnapshotUpdateCache();
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    payload->SetString("currentVersion", update.current_version);
    payload->SetString("latestVersion", update.latest_version);
    payload->SetString("releaseUrl", update.release_url);
    payload->SetString("publishedAt", update.published_at);
    payload->SetBool("pending", update.loading || !update.ready);
    payload->SetBool("hasUpdate", update.ready && update.has_update);
    payload->SetBool("checked", update.ready);
    if (!update.error.empty()) {
      payload->SetString("error", update.error);
    }
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "saveSettings") {
    std::string save_error;
    if (!data_store_.UpdateSettings(request->GetDictionary("values"), save_error)) {
      error = save_error;
      return false;
    }
    ApplySettingsToUi();
    response_json = SettingsJson();
    return true;
  }

  if (command == "getBookmarks") {
    CefRefPtr<CefListValue> list = CefListValue::Create();
    const auto entries = data_store_.GetBookmarks();
    for (size_t index = 0; index < entries.size(); ++index) {
      CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
      item->SetInt("id", entries[index].id);
      item->SetString("title", entries[index].title);
      item->SetString("url", entries[index].url);
      item->SetDouble("createdAt", static_cast<double>(entries[index].created_at));
      list->SetDictionary(index, item);
    }
    response_json = JsonListResponse(list);
    return true;
  }

  if (command == "getHistory") {
    CefRefPtr<CefListValue> list = CefListValue::Create();
    const auto entries = data_store_.GetHistory();
    for (size_t index = 0; index < entries.size(); ++index) {
      CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
      item->SetInt("id", entries[index].id);
      item->SetString("title", entries[index].title);
      item->SetString("url", entries[index].url);
      item->SetDouble("visitedAt", static_cast<double>(entries[index].visited_at));
      list->SetDictionary(index, item);
    }
    response_json = JsonListResponse(list);
    return true;
  }

  if (command == "getDownloads") {
    CefRefPtr<CefListValue> list = CefListValue::Create();
    const auto entries = data_store_.GetDownloads();
    for (size_t index = 0; index < entries.size(); ++index) {
      CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
      item->SetInt("id", entries[index].id);
      item->SetString("url", entries[index].url);
      item->SetString("fileName", entries[index].file_name);
      item->SetString("filePath", entries[index].file_path);
      item->SetString("mimeType", entries[index].mime_type);
      item->SetString("state", entries[index].state);
      item->SetString("vtState", entries[index].vt_state);
      item->SetString("vtMessage", entries[index].vt_message);
      item->SetDouble("totalBytes", static_cast<double>(entries[index].total_bytes));
      item->SetDouble("receivedBytes", static_cast<double>(entries[index].received_bytes));
      item->SetDouble("createdAt", static_cast<double>(entries[index].created_at));
      item->SetDouble("updatedAt", static_cast<double>(entries[index].updated_at));
      item->SetInt("malicious", entries[index].malicious);
      item->SetInt("suspicious", entries[index].suspicious);
      item->SetInt("harmless", entries[index].harmless);
      item->SetInt("totalScans", entries[index].total_scans);
      list->SetDictionary(index, item);
    }
    response_json = JsonListResponse(list);
    return true;
  }

  if (command == "getNewTabData") {
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    CefRefPtr<CefListValue> bookmarks = CefListValue::Create();
    const auto bookmark_entries = data_store_.GetBookmarks();
    for (size_t index = 0; index < std::min<size_t>(bookmark_entries.size(), 8); ++index) {
      CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
      item->SetString("title", bookmark_entries[index].title);
      item->SetString("url", bookmark_entries[index].url);
      bookmarks->SetDictionary(index, item);
    }
    CefRefPtr<CefListValue> history = CefListValue::Create();
    const auto history_entries = data_store_.GetHistory();
    for (size_t index = 0; index < std::min<size_t>(history_entries.size(), 8); ++index) {
      CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
      item->SetString("title", history_entries[index].title);
      item->SetString("url", history_entries[index].url);
      history->SetDictionary(index, item);
    }
    payload->SetList("bookmarks", bookmarks);
    payload->SetList("history", history);
    payload->SetString("searchEngine", data_store_.GetSettings().search_engine);
    payload->SetInt("blockedCount", data_store_.GetBlockedCount());
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "getNews") {
    const std::string country = NormalizeNewsCountry(request->GetString("country"));
    const PhantomSettings settings = data_store_.GetSettings();
    BeginNewsFetch(country, settings);
    const NewsCacheEntry cache = SnapshotNewsCache(country, settings);
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    payload->SetString("country", country);
    payload->SetBool("pending", cache.loading || !cache.ready);
    payload->SetBool("stale", cache.ready && cache.loading);
    if (!cache.error.empty()) {
      payload->SetString("error", cache.error);
    }
    payload->SetList("regional", NewsItemsToList(cache.regional));
    payload->SetList("world", NewsItemsToList(cache.world));
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "completeOnboarding") {
    if (!data_store_.CompleteOnboarding(data_store_.Paths().version)) {
      error = "Failed to store onboarding state";
      return false;
    }
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "ackVersion") {
    if (!data_store_.AcknowledgeVersion(data_store_.Paths().version)) {
      error = "Failed to store version state";
      return false;
    }
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "addBookmark") {
    const std::string title = request->GetString("title");
    const std::string url = request->GetString("url");
    if (!data_store_.AddBookmark(title, url)) {
      error = "Bookmark add failed";
      return false;
    }
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "removeBookmark") {
    data_store_.RemoveBookmark(request->GetString("url"));
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "clearBookmarks") {
    data_store_.ClearBookmarks();
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "clearHistory") {
    data_store_.ClearHistory();
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "clearDownloads") {
    data_store_.ClearDownloads();
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "navigate") {
    const std::string url = request->GetString("url");
    if (browser && browser->GetMainFrame()) {
      browser->GetMainFrame()->LoadURL(NormalizeNavigationTarget(url));
      response_json = JsonSuccess(nullptr);
      return true;
    }
    error = "Browser unavailable";
    return false;
  }

  if (command == "openTab") {
    CreateTab(NormalizeNavigationTarget(request->GetString("url")), true);
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "bookmarkCurrent") {
    const BrowserTab* tab = ActiveTab();
    if ((tab == nullptr || tab->url.empty() || IsInternalPage(tab->url)) && last_external_tab_id_ != 0) {
      tab = FindTab(last_external_tab_id_);
    }
    if (tab == nullptr || tab->url.empty() || IsInternalPage(tab->url)) {
      error = "No active page";
      return false;
    }
    data_store_.AddBookmark(WideToUtf8(tab->title), tab->url);
    InvalidateRect(bookmark_page_button_, nullptr, TRUE);
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "panic") {
    int cleared = 0;
    const int active_tab_id = tab_manager_.ActiveTabId();
    std::vector<int> closing_ids;
    for (const auto& tab : tab_manager_.Tabs()) {
      if (tab->id != active_tab_id) {
        closing_ids.push_back(tab->id);
      }
    }
    for (int tab_id : closing_ids) {
      CloseTab(tab_id);
      ++cleared;
    }
    if (BrowserTab* active = ActiveTab()) {
      active->error_page_url.clear();
      active->initial_url = newtab_url_;
      active->url = newtab_url_;
      active->title = L"New Tab";
      if (active->browser && active->browser->GetMainFrame()) {
        active->browser->GetMainFrame()->LoadURL(newtab_url_);
      }
    } else {
      CreateTab(newtab_url_, true);
    }
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    payload->SetInt("cleared", cleared);
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "secTest") {
    const std::filesystem::path secure_dir = data_store_.Paths().secure;
    const std::filesystem::path probe = secure_dir / "cef-secure-probe.tmp";
    bool ok = false;
    std::string message = "Secure store probe failed";
    std::error_code fs_error;
    std::filesystem::create_directories(secure_dir, fs_error);
    {
      std::ofstream stream(probe, std::ios::binary | std::ios::trunc);
      if (stream.good()) {
        stream << "phantom-secure-probe";
        stream.close();
        ok = std::filesystem::exists(probe);
      }
    }
    std::filesystem::remove(probe, fs_error);
    if (ok) {
      message = "Secure store path is writable";
    }
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    payload->SetBool("ok", ok);
    payload->SetString("message", message);
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "getWhereis") {
    const PhantomPathsInfo& info = data_store_.Paths();
    CefRefPtr<CefDictionaryValue> payload = CefDictionaryValue::Create();
    payload->SetString("app", info.app);
    payload->SetString("userData", info.user_data);
    payload->SetString("config", info.config);
    payload->SetString("secure", info.secure);
    payload->SetString("downloads", info.downloads);
    payload->SetString("logs", info.logs);
    payload->SetString("exe", info.exe);
    payload->SetString("platform", info.platform);
    payload->SetString("arch", info.arch);
    payload->SetString("version", info.version);
    response_json = JsonSuccess(payload);
    return true;
  }

  if (command == "openPath") {
    const std::wstring path = Utf8ToWide(request->GetString("path"));
    ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    response_json = JsonSuccess(nullptr);
    return true;
  }

  if (command == "openExternal") {
    const std::wstring url = Utf8ToWide(request->GetString("url"));
    if (url.empty()) {
      error = "URL is required";
      return false;
    }
    ShellExecuteW(hwnd_, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    response_json = JsonSuccess(nullptr);
    return true;
  }

  error = "Unknown command";
  return false;
}

int BrowserWindow::FindTabIdByBrowser(CefRefPtr<CefBrowser> browser) const {
  if (!browser) {
    return 0;
  }
  for (const auto& tab : tab_manager_.Tabs()) {
    if (tab->browser && tab->browser->GetIdentifier() == browser->GetIdentifier()) {
      return tab->id;
    }
  }
  return 0;
}

BrowserTab* BrowserWindow::FindTab(int tab_id) {
  return tab_manager_.FindTab(tab_id);
}

const BrowserTab* BrowserWindow::FindTab(int tab_id) const {
  return tab_manager_.FindTab(tab_id);
}

BrowserTab* BrowserWindow::ActiveTab() {
  return tab_manager_.ActiveTab();
}

const BrowserTab* BrowserWindow::ActiveTab() const {
  return tab_manager_.ActiveTab();
}

BrowserWindow::TabUi* BrowserWindow::FindTabUi(int tab_id) {
  const auto it = tab_ui_.find(tab_id);
  return it == tab_ui_.end() ? nullptr : &it->second;
}

const BrowserWindow::TabUi* BrowserWindow::FindTabUi(int tab_id) const {
  const auto it = tab_ui_.find(tab_id);
  return it == tab_ui_.end() ? nullptr : &it->second;
}
