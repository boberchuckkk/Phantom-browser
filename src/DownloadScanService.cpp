#include "DownloadScanService.h"

#include "VirusTotalScanner.h"

DownloadScanService::DownloadScanService(AppDataStore* data_store)
    : data_store_(data_store) {}

DownloadScanService::~DownloadScanService() {
  Stop();
}

void DownloadScanService::Start() {
  std::lock_guard<std::mutex> guard(mutex_);
  if (running_) {
    return;
  }
  stopping_ = false;
  running_ = true;
  worker_ = std::thread(&DownloadScanService::WorkerMain, this);
}

void DownloadScanService::Stop() {
  {
    std::lock_guard<std::mutex> guard(mutex_);
    if (!running_) {
      return;
    }
    stopping_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
  running_ = false;
}

void DownloadScanService::EnqueueVirusTotalScan(int download_id,
                                                std::filesystem::path file_path,
                                                std::string api_key) {
  {
    std::lock_guard<std::mutex> guard(mutex_);
    tasks_.push(ScanTask{download_id, std::move(file_path), std::move(api_key)});
  }
  cv_.notify_one();
}

void DownloadScanService::WorkerMain() {
  for (;;) {
    ScanTask task;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
      if (stopping_ && tasks_.empty()) {
        break;
      }
      task = std::move(tasks_.front());
      tasks_.pop();
    }

    if (data_store_ == nullptr) {
      continue;
    }

    VirusTotalScanResult result = VirusTotalScanner::ScanFile(task.file_path, task.api_key);
    data_store_->SetVirusTotalResult(task.download_id, result);
  }
}
