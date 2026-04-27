#include "AppDataStore.h"

#include <ShlObj.h>
#include <Windows.h>
#include <dpapi.h>
#include <wincrypt.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>

#include "include/cef_parser.h"

namespace {

constexpr char kVersion[] = "0.1.5-cef";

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

std::filesystem::path LocalAppDataPath() {
  wchar_t env_root[MAX_PATH] = {};
  const DWORD env_len = GetEnvironmentVariableW(L"PHANTOM_CEF_DATA_ROOT", env_root, MAX_PATH);
  if (env_len > 0 && env_len < MAX_PATH) {
    return std::filesystem::path(env_root);
  }

  PWSTR folder = nullptr;
  if (SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder) != S_OK || folder == nullptr) {
    return std::filesystem::current_path() / "phantom-browser-cef";
  }
  std::filesystem::path path(folder);
  CoTaskMemFree(folder);
  return path / Utf8ToWide(kVersion);
}

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id, const std::filesystem::path& fallback) {
  PWSTR folder = nullptr;
  if (SHGetKnownFolderPath(id, 0, nullptr, &folder) != S_OK || folder == nullptr) {
    return fallback;
  }
  std::filesystem::path path(folder);
  CoTaskMemFree(folder);
  return path;
}

std::string ReadUtf8File(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

bool WriteUtf8File(const std::filesystem::path& path, const std::string& content) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    return false;
  }
  output.write(content.data(), static_cast<std::streamsize>(content.size()));
  return output.good();
}

std::string ProtectString(const std::string& input) {
  if (input.empty()) {
    return {};
  }

  DATA_BLOB in = {};
  in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(input.data()));
  in.cbData = static_cast<DWORD>(input.size());

  DATA_BLOB out = {};
  if (!CryptProtectData(&in, L"PhantomBrowserCEF", nullptr, nullptr, nullptr, 0, &out)) {
    return {};
  }

  DWORD encoded_size = 0;
  CryptBinaryToStringA(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr,
                       &encoded_size);
  std::string encoded(encoded_size, '\0');
  CryptBinaryToStringA(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                       encoded.data(), &encoded_size);
  LocalFree(out.pbData);
  if (!encoded.empty() && encoded.back() == '\0') {
    encoded.pop_back();
  }
  return encoded;
}

std::string UnprotectString(const std::string& input) {
  if (input.empty()) {
    return {};
  }

  DWORD binary_size = 0;
  if (!CryptStringToBinaryA(input.c_str(), static_cast<DWORD>(input.size()), CRYPT_STRING_BASE64,
                            nullptr, &binary_size, nullptr, nullptr)) {
    return {};
  }

  std::string binary(binary_size, '\0');
  if (!CryptStringToBinaryA(input.c_str(), static_cast<DWORD>(input.size()), CRYPT_STRING_BASE64,
                            reinterpret_cast<BYTE*>(binary.data()), &binary_size, nullptr, nullptr)) {
    return {};
  }

  DATA_BLOB in = {};
  in.pbData = reinterpret_cast<BYTE*>(binary.data());
  in.cbData = binary_size;

  DATA_BLOB out = {};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)) {
    return {};
  }

  std::string result(reinterpret_cast<char*>(out.pbData), reinterpret_cast<char*>(out.pbData) + out.cbData);
  LocalFree(out.pbData);
  return result;
}

std::optional<CefRefPtr<CefDictionaryValue>> LoadJsonDictionary(const std::filesystem::path& path) {
  const std::string content = ReadUtf8File(path);
  if (content.empty()) {
    return std::nullopt;
  }
  CefRefPtr<CefValue> value = CefParseJSON(content, JSON_PARSER_RFC);
  if (!value || value->GetType() != VTYPE_DICTIONARY) {
    return std::nullopt;
  }
  return value->GetDictionary();
}

std::optional<CefRefPtr<CefListValue>> LoadJsonList(const std::filesystem::path& path) {
  const std::string content = ReadUtf8File(path);
  if (content.empty()) {
    return std::nullopt;
  }
  CefRefPtr<CefValue> value = CefParseJSON(content, JSON_PARSER_RFC);
  if (!value || value->GetType() != VTYPE_LIST) {
    return std::nullopt;
  }
  return value->GetList();
}

bool SaveJsonValue(const std::filesystem::path& path, CefRefPtr<CefValue> value) {
  if (!value) {
    return false;
  }
  return WriteUtf8File(path, CefWriteJSON(value, JSON_WRITER_PRETTY_PRINT));
}

template <typename T>
void SortLatestFirst(std::vector<T>& entries, int64_t T::*field) {
  std::sort(entries.begin(), entries.end(),
            [field](const T& left, const T& right) { return left.*field > right.*field; });
}

}  // namespace

AppDataStore::AppDataStore() {
  root_dir_ = LocalAppDataPath() / "PhantomBrowserCEF";
  config_dir_ = root_dir_ / "config";
  secure_dir_ = root_dir_ / "secure";
  logs_dir_ = root_dir_ / "logs";
  downloads_dir_ = KnownFolder(FOLDERID_Downloads, root_dir_ / "downloads");
  settings_file_ = config_dir_ / "settings.json";
  secure_file_ = secure_dir_ / "secure.json";
  bookmarks_file_ = config_dir_ / "bookmarks.json";
  history_file_ = config_dir_ / "history.json";
  downloads_file_ = config_dir_ / "downloads.json";
  RebuildPaths();
}

bool AppDataStore::Initialize() {
  EnsureDirectories();
  return LoadAll();
}

PhantomSettings AppDataStore::GetSettings() const {
  std::lock_guard<std::mutex> guard(lock_);
  return settings_;
}

std::string AppDataStore::GetVirusTotalApiKey() const {
  std::lock_guard<std::mutex> guard(lock_);
  return vt_api_key_;
}

bool AppDataStore::UpdateSettings(const CefRefPtr<CefDictionaryValue>& values, std::string& error) {
  if (!values) {
    error = "Missing values";
    return false;
  }

  std::lock_guard<std::mutex> guard(lock_);
  if (values->HasKey("btnSide")) {
    const std::string value = values->GetString("btnSide");
    if (value == "left" || value == "right") {
      settings_.btn_side = value;
    }
  }
  if (values->HasKey("searchEngine")) {
    const std::string value = values->GetString("searchEngine");
    if (value == "bing" || value == "duckduckgo") {
      settings_.search_engine = value;
    } else {
      settings_.search_engine = "google";
    }
  }
  if (values->HasKey("lang")) {
    settings_.lang = values->GetString("lang");
  }
  if (values->HasKey("safeSearch")) {
    const std::string value = values->GetString("safeSearch");
    if (value == "strict" || value == "off") {
      settings_.safe_search = value;
    } else {
      settings_.safe_search = "moderate";
    }
  }
  if (values->HasKey("newsCountry")) {
    settings_.news_country = values->GetString("newsCountry");
  }
  if (values->HasKey("newsTopic")) {
    const std::string value = values->GetString("newsTopic");
    if (value == "technology" || value == "business" || value == "sport" || value == "gaming" ||
        value == "science") {
      settings_.news_topic = value;
    } else {
      settings_.news_topic = "general";
    }
  }
  if (values->HasKey("newsWorldSources")) {
    const std::string value = values->GetString("newsWorldSources");
    if (value == "wire" || value == "public") {
      settings_.news_world_sources = value;
    } else {
      settings_.news_world_sources = "balanced";
    }
  }
  if (values->HasKey("newsRuSources")) {
    const std::string value = values->GetString("newsRuSources");
    if (value == "independent" || value == "fontanka_first") {
      settings_.news_ru_sources = value;
    } else {
      settings_.news_ru_sources = "independent_fontanka";
    }
  }
  if (values->HasKey("motionLevel")) {
    const std::string value = values->GetString("motionLevel");
    settings_.motion_level = value == "reduced" ? "reduced" : "full";
  }
  if (values->HasKey("homepage")) {
    settings_.homepage = values->GetString("homepage");
  }
  if (values->HasKey("blockAds")) {
    settings_.block_ads = values->GetBool("blockAds");
  }
  if (values->HasKey("blockTrackers")) {
    settings_.block_trackers = values->GetBool("blockTrackers");
  }
  if (values->HasKey("blockCookies")) {
    settings_.block_cookies = values->GetBool("blockCookies");
  }
  if (values->HasKey("sendDNT")) {
    settings_.send_dnt = values->GetBool("sendDNT");
  }
  if (values->HasKey("selfDestruct")) {
    settings_.self_destruct = values->GetBool("selfDestruct");
  }
  if (values->HasKey("showShield")) {
    settings_.show_shield = values->GetBool("showShield");
  }
  if (values->HasKey("onboardingDone")) {
    settings_.onboarding_done = values->GetBool("onboardingDone");
  }
  if (values->HasKey("lastSeenVersion")) {
    settings_.last_seen_version = values->GetString("lastSeenVersion");
  }
  if (values->HasKey("vtApiKey")) {
    vt_api_key_ = values->GetString("vtApiKey");
  }

  if (!SaveSettingsLocked()) {
    error = "Failed to save settings";
    return false;
  }
  if (!SaveSecureLocked()) {
    error = "Failed to save secure settings";
    return false;
  }
  return true;
}

bool AppDataStore::CompleteOnboarding(const std::string& version) {
  std::lock_guard<std::mutex> guard(lock_);
  settings_.onboarding_done = true;
  settings_.last_seen_version = version;
  return SaveSettingsLocked();
}

bool AppDataStore::AcknowledgeVersion(const std::string& version) {
  std::lock_guard<std::mutex> guard(lock_);
  settings_.last_seen_version = version;
  return SaveSettingsLocked();
}

std::vector<BookmarkEntry> AppDataStore::GetBookmarks() const {
  std::lock_guard<std::mutex> guard(lock_);
  return bookmarks_;
}

std::vector<HistoryEntry> AppDataStore::GetHistory() const {
  std::lock_guard<std::mutex> guard(lock_);
  return history_;
}

std::vector<DownloadEntry> AppDataStore::GetDownloads() const {
  std::lock_guard<std::mutex> guard(lock_);
  return downloads_;
}

bool AppDataStore::AddBookmark(const std::string& title, const std::string& url) {
  if (url.empty()) {
    return false;
  }

  std::lock_guard<std::mutex> guard(lock_);
  auto existing = std::find_if(bookmarks_.begin(), bookmarks_.end(),
                               [&url](const BookmarkEntry& entry) { return entry.url == url; });
  if (existing != bookmarks_.end()) {
    existing->title = title.empty() ? url : title;
    existing->created_at = NowMs();
  } else {
    bookmarks_.push_back({NextIdLocked(bookmarks_), title.empty() ? url : title, url, NowMs()});
  }
  SortLatestFirst(bookmarks_, &BookmarkEntry::created_at);
  return SaveBookmarksLocked();
}

bool AppDataStore::RemoveBookmark(const std::string& url) {
  std::lock_guard<std::mutex> guard(lock_);
  const auto old_size = bookmarks_.size();
  bookmarks_.erase(std::remove_if(bookmarks_.begin(), bookmarks_.end(),
                                  [&url](const BookmarkEntry& entry) { return entry.url == url; }),
                   bookmarks_.end());
  if (bookmarks_.size() == old_size) {
    return false;
  }
  return SaveBookmarksLocked();
}

bool AppDataStore::IsBookmarked(const std::string& url) const {
  std::lock_guard<std::mutex> guard(lock_);
  return std::any_of(bookmarks_.begin(), bookmarks_.end(),
                     [&url](const BookmarkEntry& entry) { return entry.url == url; });
}

void AppDataStore::ClearBookmarks() {
  std::lock_guard<std::mutex> guard(lock_);
  bookmarks_.clear();
  SaveBookmarksLocked();
}

void AppDataStore::RecordHistory(const std::string& title, const std::string& url) {
  if (url.empty() || url.rfind("phantom://", 0) == 0 || url.rfind("data:", 0) == 0) {
    return;
  }

  std::lock_guard<std::mutex> guard(lock_);
  auto existing = std::find_if(history_.begin(), history_.end(),
                               [&url](const HistoryEntry& entry) { return entry.url == url; });
  if (existing != history_.end()) {
    existing->title = title.empty() ? url : title;
    existing->visited_at = NowMs();
  } else {
    history_.push_back({NextIdLocked(history_), title.empty() ? url : title, url, NowMs()});
  }

  SortLatestFirst(history_, &HistoryEntry::visited_at);
  if (history_.size() > 250) {
    history_.resize(250);
  }
  SaveHistoryLocked();
}

void AppDataStore::ClearHistory() {
  std::lock_guard<std::mutex> guard(lock_);
  history_.clear();
  SaveHistoryLocked();
}

void AppDataStore::UpsertDownload(const DownloadEntry& entry) {
  std::lock_guard<std::mutex> guard(lock_);
  auto it = std::find_if(downloads_.begin(), downloads_.end(),
                         [&entry](const DownloadEntry& item) { return item.id == entry.id; });
  if (it == downloads_.end()) {
    downloads_.push_back(entry);
  } else {
    *it = entry;
  }
  SortLatestFirst(downloads_, &DownloadEntry::updated_at);
  SaveDownloadsLocked();
}

std::optional<DownloadEntry> AppDataStore::FindDownload(int id) const {
  std::lock_guard<std::mutex> guard(lock_);
  auto it = std::find_if(downloads_.begin(), downloads_.end(),
                         [id](const DownloadEntry& item) { return item.id == id; });
  if (it == downloads_.end()) {
    return std::nullopt;
  }
  return *it;
}

void AppDataStore::ClearDownloads() {
  std::lock_guard<std::mutex> guard(lock_);
  downloads_.clear();
  SaveDownloadsLocked();
}

void AppDataStore::SetVirusTotalResult(int id, const VirusTotalScanResult& result) {
  std::lock_guard<std::mutex> guard(lock_);
  auto it = std::find_if(downloads_.begin(), downloads_.end(),
                         [id](const DownloadEntry& item) { return item.id == id; });
  if (it == downloads_.end()) {
    return;
  }

  it->updated_at = NowMs();
  if (!result.has_result) {
    it->vt_state = "error";
    it->vt_message = result.message;
  } else if (result.unknown) {
    it->vt_state = "unknown";
    it->vt_message = "No VirusTotal result";
  } else if (result.malicious > 0 || result.suspicious > 0) {
    it->vt_state = "flagged";
    it->vt_message = "Threats detected";
  } else {
    it->vt_state = "clean";
    it->vt_message = "No threats detected";
  }
  it->malicious = result.malicious;
  it->suspicious = result.suspicious;
  it->harmless = result.harmless;
  it->total_scans = result.total;
  SaveDownloadsLocked();
}

void AppDataStore::IncrementBlockedCount() {
  std::lock_guard<std::mutex> guard(lock_);
  ++blocked_count_;
  SaveSettingsLocked();
}

int AppDataStore::GetBlockedCount() const {
  std::lock_guard<std::mutex> guard(lock_);
  return blocked_count_;
}

void AppDataStore::ResetBlockedCount() {
  std::lock_guard<std::mutex> guard(lock_);
  blocked_count_ = 0;
  SaveSettingsLocked();
}

void AppDataStore::WipeAll() {
  std::lock_guard<std::mutex> guard(lock_);
  bookmarks_.clear();
  history_.clear();
  downloads_.clear();
  blocked_count_ = 0;
  vt_api_key_.clear();
  SaveBookmarksLocked();
  SaveHistoryLocked();
  SaveDownloadsLocked();
  SaveSecureLocked();
  SaveSettingsLocked();
}

bool AppDataStore::LoadAll() {
  std::lock_guard<std::mutex> guard(lock_);

  if (auto dict = LoadJsonDictionary(settings_file_)) {
    settings_.btn_side = (*dict)->GetString("btnSide");
    settings_.search_engine = (*dict)->GetString("searchEngine");
    settings_.lang = (*dict)->GetString("lang");
    settings_.safe_search = (*dict)->GetString("safeSearch");
    settings_.news_country = (*dict)->GetString("newsCountry");
    settings_.news_topic = (*dict)->GetString("newsTopic");
    settings_.news_world_sources = (*dict)->GetString("newsWorldSources");
    settings_.news_ru_sources = (*dict)->GetString("newsRuSources");
    settings_.motion_level = (*dict)->GetString("motionLevel");
    settings_.homepage = (*dict)->GetString("homepage");
    settings_.block_ads = !(*dict)->HasKey("blockAds") || (*dict)->GetBool("blockAds");
    settings_.block_trackers = !(*dict)->HasKey("blockTrackers") || (*dict)->GetBool("blockTrackers");
    settings_.block_cookies = !(*dict)->HasKey("blockCookies") || (*dict)->GetBool("blockCookies");
    settings_.send_dnt = !(*dict)->HasKey("sendDNT") || (*dict)->GetBool("sendDNT");
    settings_.self_destruct = (*dict)->GetBool("selfDestruct");
    settings_.show_shield = !(*dict)->HasKey("showShield") || (*dict)->GetBool("showShield");
    settings_.onboarding_done = (*dict)->GetBool("onboardingDone");
    settings_.last_seen_version = (*dict)->GetString("lastSeenVersion");
    blocked_count_ = (*dict)->GetInt("blockedCount");
    if (settings_.search_engine != "google" && settings_.search_engine != "bing" &&
        settings_.search_engine != "duckduckgo") {
      settings_.search_engine = "google";
    }
    if (settings_.safe_search != "strict" && settings_.safe_search != "off") {
      settings_.safe_search = "moderate";
    }
    if (settings_.news_topic != "technology" && settings_.news_topic != "business" &&
        settings_.news_topic != "sport" && settings_.news_topic != "gaming" &&
        settings_.news_topic != "science") {
      settings_.news_topic = "general";
    }
    if (settings_.news_world_sources != "wire" && settings_.news_world_sources != "public") {
      settings_.news_world_sources = "balanced";
    }
    if (settings_.news_ru_sources != "independent" && settings_.news_ru_sources != "fontanka_first") {
      settings_.news_ru_sources = "independent_fontanka";
    }
    if (settings_.motion_level != "reduced") {
      settings_.motion_level = "full";
    }
  }

  if (auto dict = LoadJsonDictionary(secure_file_)) {
    vt_api_key_ = UnprotectString((*dict)->GetString("vtApiKey"));
  }

  if (auto list = LoadJsonList(bookmarks_file_)) {
    bookmarks_.clear();
    for (size_t index = 0; index < (*list)->GetSize(); ++index) {
      CefRefPtr<CefDictionaryValue> item = (*list)->GetDictionary(index);
      if (!item) {
        continue;
      }
      bookmarks_.push_back({item->GetInt("id"), item->GetString("title"), item->GetString("url"),
                            static_cast<int64_t>(item->GetDouble("createdAt"))});
    }
  }

  if (auto list = LoadJsonList(history_file_)) {
    history_.clear();
    for (size_t index = 0; index < (*list)->GetSize(); ++index) {
      CefRefPtr<CefDictionaryValue> item = (*list)->GetDictionary(index);
      if (!item) {
        continue;
      }
      history_.push_back({item->GetInt("id"), item->GetString("title"), item->GetString("url"),
                          static_cast<int64_t>(item->GetDouble("visitedAt"))});
    }
  }

  if (auto list = LoadJsonList(downloads_file_)) {
    downloads_.clear();
    for (size_t index = 0; index < (*list)->GetSize(); ++index) {
      CefRefPtr<CefDictionaryValue> item = (*list)->GetDictionary(index);
      if (!item) {
        continue;
      }
      DownloadEntry entry;
      entry.id = item->GetInt("id");
      entry.url = item->GetString("url");
      entry.file_name = item->GetString("fileName");
      entry.file_path = item->GetString("filePath");
      entry.mime_type = item->GetString("mimeType");
      entry.state = item->GetString("state");
      entry.vt_state = item->GetString("vtState");
      entry.vt_message = item->GetString("vtMessage");
      entry.total_bytes = static_cast<int64_t>(item->GetDouble("totalBytes"));
      entry.received_bytes = static_cast<int64_t>(item->GetDouble("receivedBytes"));
      entry.created_at = static_cast<int64_t>(item->GetDouble("createdAt"));
      entry.updated_at = static_cast<int64_t>(item->GetDouble("updatedAt"));
      entry.malicious = item->GetInt("malicious");
      entry.suspicious = item->GetInt("suspicious");
      entry.harmless = item->GetInt("harmless");
      entry.total_scans = item->GetInt("totalScans");
      downloads_.push_back(entry);
    }
  }

  SortLatestFirst(bookmarks_, &BookmarkEntry::created_at);
  SortLatestFirst(history_, &HistoryEntry::visited_at);
  SortLatestFirst(downloads_, &DownloadEntry::updated_at);
  return true;
}

bool AppDataStore::SaveSettingsLocked() const {
  CefRefPtr<CefDictionaryValue> dict = CefDictionaryValue::Create();
  dict->SetString("btnSide", settings_.btn_side);
  dict->SetString("searchEngine", settings_.search_engine);
  dict->SetString("lang", settings_.lang);
  dict->SetString("safeSearch", settings_.safe_search);
  dict->SetString("newsCountry", settings_.news_country);
  dict->SetString("newsTopic", settings_.news_topic);
  dict->SetString("newsWorldSources", settings_.news_world_sources);
  dict->SetString("newsRuSources", settings_.news_ru_sources);
  dict->SetString("motionLevel", settings_.motion_level);
  dict->SetString("homepage", settings_.homepage);
  dict->SetBool("blockAds", settings_.block_ads);
  dict->SetBool("blockTrackers", settings_.block_trackers);
  dict->SetBool("blockCookies", settings_.block_cookies);
  dict->SetBool("sendDNT", settings_.send_dnt);
  dict->SetBool("selfDestruct", settings_.self_destruct);
  dict->SetBool("showShield", settings_.show_shield);
  dict->SetBool("onboardingDone", settings_.onboarding_done);
  dict->SetString("lastSeenVersion", settings_.last_seen_version);
  dict->SetInt("blockedCount", blocked_count_);

  CefRefPtr<CefValue> root = CefValue::Create();
  root->SetDictionary(dict);
  return SaveJsonValue(settings_file_, root);
}

bool AppDataStore::SaveSecureLocked() const {
  CefRefPtr<CefDictionaryValue> dict = CefDictionaryValue::Create();
  dict->SetString("vtApiKey", ProtectString(vt_api_key_));
  CefRefPtr<CefValue> root = CefValue::Create();
  root->SetDictionary(dict);
  return SaveJsonValue(secure_file_, root);
}

bool AppDataStore::SaveBookmarksLocked() const {
  CefRefPtr<CefListValue> list = CefListValue::Create();
  for (size_t index = 0; index < bookmarks_.size(); ++index) {
    CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
    item->SetInt("id", bookmarks_[index].id);
    item->SetString("title", bookmarks_[index].title);
    item->SetString("url", bookmarks_[index].url);
    item->SetDouble("createdAt", static_cast<double>(bookmarks_[index].created_at));
    list->SetDictionary(index, item);
  }
  CefRefPtr<CefValue> root = CefValue::Create();
  root->SetList(list);
  return SaveJsonValue(bookmarks_file_, root);
}

bool AppDataStore::SaveHistoryLocked() const {
  CefRefPtr<CefListValue> list = CefListValue::Create();
  for (size_t index = 0; index < history_.size(); ++index) {
    CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
    item->SetInt("id", history_[index].id);
    item->SetString("title", history_[index].title);
    item->SetString("url", history_[index].url);
    item->SetDouble("visitedAt", static_cast<double>(history_[index].visited_at));
    list->SetDictionary(index, item);
  }
  CefRefPtr<CefValue> root = CefValue::Create();
  root->SetList(list);
  return SaveJsonValue(history_file_, root);
}

bool AppDataStore::SaveDownloadsLocked() const {
  CefRefPtr<CefListValue> list = CefListValue::Create();
  for (size_t index = 0; index < downloads_.size(); ++index) {
    const DownloadEntry& entry = downloads_[index];
    CefRefPtr<CefDictionaryValue> item = CefDictionaryValue::Create();
    item->SetInt("id", entry.id);
    item->SetString("url", entry.url);
    item->SetString("fileName", entry.file_name);
    item->SetString("filePath", entry.file_path);
    item->SetString("mimeType", entry.mime_type);
    item->SetString("state", entry.state);
    item->SetString("vtState", entry.vt_state);
    item->SetString("vtMessage", entry.vt_message);
    item->SetDouble("totalBytes", static_cast<double>(entry.total_bytes));
    item->SetDouble("receivedBytes", static_cast<double>(entry.received_bytes));
    item->SetDouble("createdAt", static_cast<double>(entry.created_at));
    item->SetDouble("updatedAt", static_cast<double>(entry.updated_at));
    item->SetInt("malicious", entry.malicious);
    item->SetInt("suspicious", entry.suspicious);
    item->SetInt("harmless", entry.harmless);
    item->SetInt("totalScans", entry.total_scans);
    list->SetDictionary(index, item);
  }
  CefRefPtr<CefValue> root = CefValue::Create();
  root->SetList(list);
  return SaveJsonValue(downloads_file_, root);
}

void AppDataStore::EnsureDirectories() {
  std::filesystem::create_directories(config_dir_);
  std::filesystem::create_directories(secure_dir_);
  std::filesystem::create_directories(logs_dir_);
  std::filesystem::create_directories(downloads_dir_);
}

void AppDataStore::RebuildPaths() {
  wchar_t module_path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, module_path, MAX_PATH);
  paths_.app = WideToUtf8(root_dir_.wstring());
  paths_.user_data = WideToUtf8((root_dir_ / "cache").wstring());
  paths_.config = WideToUtf8(config_dir_.wstring());
  paths_.secure = WideToUtf8(secure_dir_.wstring());
  paths_.downloads = WideToUtf8(downloads_dir_.wstring());
  paths_.logs = WideToUtf8(logs_dir_.wstring());
  paths_.exe = WideToUtf8(std::wstring(module_path));
  paths_.platform = "windows";
#if defined(_M_X64)
  paths_.arch = "x64";
#else
  paths_.arch = "x86";
#endif
  paths_.version = kVersion;
}

int64_t AppDataStore::NowMs() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

int AppDataStore::NextIdLocked(const std::vector<BookmarkEntry>& entries) const {
  int id = 0;
  for (const BookmarkEntry& entry : entries) {
    id = std::max(id, entry.id);
  }
  return id + 1;
}

int AppDataStore::NextIdLocked(const std::vector<HistoryEntry>& entries) const {
  int id = 0;
  for (const HistoryEntry& entry : entries) {
    id = std::max(id, entry.id);
  }
  return id + 1;
}
