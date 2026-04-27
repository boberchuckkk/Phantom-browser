#pragma once

#include "AppDataStore.h"

#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

class DownloadScanService {
public:
  explicit DownloadScanService(AppDataStore* data_store);
  ~DownloadScanService();

  void Start();
  void Stop();
  void EnqueueVirusTotalScan(int download_id, std::filesystem::path file_path, std::string api_key);

private:
  struct ScanTask {
    int download_id = 0;
    std::filesystem::path file_path;
    std::string api_key;
  };

  void WorkerMain();

  AppDataStore* data_store_ = nullptr;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::queue<ScanTask> tasks_;
  std::thread worker_;
  bool running_ = false;
  bool stopping_ = false;
};
