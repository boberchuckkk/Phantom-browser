#pragma once

#include "AppDataStore.h"

#include <filesystem>
#include <string>

class VirusTotalScanner {
public:
  static VirusTotalScanResult ScanFile(const std::filesystem::path& file_path,
                                       const std::string& api_key);

private:
  static std::string ComputeSha256(const std::filesystem::path& file_path);
  static std::string HttpGet(const std::wstring& host,
                             const std::wstring& path,
                             const std::string& api_key);
};
