#pragma once

#include "include/cef_values.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct PhantomSettings {
  std::string btn_side = "right";
  std::string search_engine = "google";
  std::string lang = "en";
  std::string safe_search = "moderate";
  std::string news_country;
  std::string news_topic = "general";
  std::string news_world_sources = "balanced";
  std::string news_ru_sources = "independent_fontanka";
  std::string motion_level = "full";
  std::string homepage = "phantom://newtab";
  bool block_ads = true;
  bool block_trackers = true;
  bool block_cookies = true;
  bool send_dnt = true;
  bool self_destruct = false;
  bool show_shield = true;
  bool onboarding_done = false;
  std::string last_seen_version;
};

struct BookmarkEntry {
  int id = 0;
  std::string title;
  std::string url;
  int64_t created_at = 0;
};

struct HistoryEntry {
  int id = 0;
  std::string title;
  std::string url;
  int64_t visited_at = 0;
};

struct DownloadEntry {
  int id = 0;
  std::string url;
  std::string file_name;
  std::string file_path;
  std::string mime_type;
  std::string state;
  std::string vt_state;
  std::string vt_message;
  int64_t total_bytes = 0;
  int64_t received_bytes = 0;
  int64_t created_at = 0;
  int64_t updated_at = 0;
  int malicious = 0;
  int suspicious = 0;
  int harmless = 0;
  int total_scans = 0;
};

struct VirusTotalScanResult {
  std::string hash;
  std::string message;
  bool has_result = false;
  bool unknown = false;
  int malicious = 0;
  int suspicious = 0;
  int harmless = 0;
  int total = 0;
};

struct PhantomPathsInfo {
  std::string app;
  std::string user_data;
  std::string config;
  std::string secure;
  std::string downloads;
  std::string logs;
  std::string exe;
  std::string platform;
  std::string arch;
  std::string version;
};

class AppDataStore {
public:
  AppDataStore();

  bool Initialize();

  const PhantomPathsInfo& Paths() const { return paths_; }

  PhantomSettings GetSettings() const;
  std::string GetVirusTotalApiKey() const;
  bool UpdateSettings(const CefRefPtr<CefDictionaryValue>& values, std::string& error);
  bool CompleteOnboarding(const std::string& version);
  bool AcknowledgeVersion(const std::string& version);

  std::vector<BookmarkEntry> GetBookmarks() const;
  std::vector<HistoryEntry> GetHistory() const;
  std::vector<DownloadEntry> GetDownloads() const;

  bool AddBookmark(const std::string& title, const std::string& url);
  bool RemoveBookmark(const std::string& url);
  bool IsBookmarked(const std::string& url) const;
  void ClearBookmarks();

  void RecordHistory(const std::string& title, const std::string& url);
  void ClearHistory();

  void UpsertDownload(const DownloadEntry& entry);
  std::optional<DownloadEntry> FindDownload(int id) const;
  void ClearDownloads();
  void SetVirusTotalResult(int id, const VirusTotalScanResult& result);

  void IncrementBlockedCount();
  int GetBlockedCount() const;
  void ResetBlockedCount();

  void WipeAll();

private:
  bool LoadAll();
  bool SaveSettingsLocked() const;
  bool SaveSecureLocked() const;
  bool SaveBookmarksLocked() const;
  bool SaveHistoryLocked() const;
  bool SaveDownloadsLocked() const;

  void EnsureDirectories();
  void RebuildPaths();
  int64_t NowMs() const;
  int NextIdLocked(const std::vector<BookmarkEntry>& entries) const;
  int NextIdLocked(const std::vector<HistoryEntry>& entries) const;

  std::filesystem::path root_dir_;
  std::filesystem::path config_dir_;
  std::filesystem::path secure_dir_;
  std::filesystem::path logs_dir_;
  std::filesystem::path downloads_dir_;
  std::filesystem::path settings_file_;
  std::filesystem::path secure_file_;
  std::filesystem::path bookmarks_file_;
  std::filesystem::path history_file_;
  std::filesystem::path downloads_file_;

  PhantomPathsInfo paths_;
  mutable std::mutex lock_;
  PhantomSettings settings_;
  std::string vt_api_key_;
  std::vector<BookmarkEntry> bookmarks_;
  std::vector<HistoryEntry> history_;
  std::vector<DownloadEntry> downloads_;
  int blocked_count_ = 0;
};
