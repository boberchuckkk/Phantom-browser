#include "VirusTotalScanner.h"

#include <Windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <fstream>
#include <sstream>
#include <vector>

#include "include/cef_parser.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "winhttp.lib")

namespace {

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

std::string HexString(const std::vector<unsigned char>& bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string result;
  result.reserve(bytes.size() * 2);
  for (unsigned char byte : bytes) {
    result.push_back(kHex[(byte >> 4) & 0xF]);
    result.push_back(kHex[byte & 0xF]);
  }
  return result;
}

}  // namespace

VirusTotalScanResult VirusTotalScanner::ScanFile(const std::filesystem::path& file_path,
                                                 const std::string& api_key) {
  VirusTotalScanResult result;
  if (api_key.empty()) {
    result.message = "VirusTotal API key is not configured";
    return result;
  }

  result.hash = ComputeSha256(file_path);
  if (result.hash.empty()) {
    result.message = "Failed to hash file";
    return result;
  }

  const std::wstring path = L"/api/v3/files/" + Utf8ToWide(result.hash);
  const std::string body = HttpGet(L"www.virustotal.com", path, api_key);
  if (body.empty()) {
    result.message = "VirusTotal request failed";
    return result;
  }

  CefRefPtr<CefValue> value = CefParseJSON(body, JSON_PARSER_RFC);
  if (!value || value->GetType() != VTYPE_DICTIONARY) {
    result.message = "Invalid VirusTotal response";
    return result;
  }

  CefRefPtr<CefDictionaryValue> root = value->GetDictionary();
  if (!root->HasKey("data")) {
    result.has_result = true;
    result.unknown = true;
    return result;
  }

  CefRefPtr<CefDictionaryValue> data = root->GetDictionary("data");
  CefRefPtr<CefDictionaryValue> attrs = data ? data->GetDictionary("attributes") : nullptr;
  CefRefPtr<CefDictionaryValue> stats =
      attrs ? attrs->GetDictionary("last_analysis_stats") : nullptr;
  if (!stats) {
    result.has_result = true;
    result.unknown = true;
    return result;
  }

  result.has_result = true;
  result.malicious = stats->GetInt("malicious");
  result.suspicious = stats->GetInt("suspicious");
  result.harmless = stats->GetInt("harmless");
  result.total = stats->GetInt("harmless") + stats->GetInt("malicious") +
                 stats->GetInt("suspicious") + stats->GetInt("undetected") +
                 stats->GetInt("timeout");
  return result;
}

std::string VirusTotalScanner::ComputeSha256(const std::filesystem::path& file_path) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  DWORD object_size = 0;
  DWORD data_size = 0;
  DWORD hash_size = 0;

  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
    return {};
  }
  if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_size),
                        sizeof(object_size), &data_size, 0) != 0) {
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return {};
  }
  if (BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_size),
                        sizeof(hash_size), &data_size, 0) != 0) {
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return {};
  }

  std::vector<unsigned char> hash_object(object_size);
  std::vector<unsigned char> hash_bytes(hash_size);

  if (BCryptCreateHash(algorithm, &hash, hash_object.data(), object_size, nullptr, 0, 0) != 0) {
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return {};
  }

  std::ifstream input(file_path, std::ios::binary);
  if (!input) {
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return {};
  }

  std::vector<char> buffer(64 * 1024);
  while (input) {
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const std::streamsize read = input.gcount();
    if (read > 0 &&
        BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(read), 0) !=
            0) {
      BCryptDestroyHash(hash);
      BCryptCloseAlgorithmProvider(algorithm, 0);
      return {};
    }
  }

  if (BCryptFinishHash(hash, hash_bytes.data(), hash_size, 0) != 0) {
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return {};
  }

  BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(algorithm, 0);
  return HexString(hash_bytes);
}

std::string VirusTotalScanner::HttpGet(const std::wstring& host,
                                       const std::wstring& path,
                                       const std::string& api_key) {
  HINTERNET session = WinHttpOpen(L"PhantomBrowserCEF/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    return {};
  }

  HINTERNET connection = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  if (!connection) {
    WinHttpCloseHandle(session);
    return {};
  }

  HINTERNET request = WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr,
                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         WINHTTP_FLAG_SECURE);
  if (!request) {
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return {};
  }

  const std::wstring headers = L"x-apikey: " + Utf8ToWide(api_key) + L"\r\n";
  const bool sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
                                       WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                    WinHttpReceiveResponse(request, nullptr);
  if (!sent) {
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return {};
  }

  DWORD status_code = 0;
  DWORD status_size = sizeof(status_code);
  WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size,
                      WINHTTP_NO_HEADER_INDEX);
  if (status_code >= 400) {
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return {};
  }

  std::string body;
  do {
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
    body += chunk;
  } while (true);

  WinHttpCloseHandle(request);
  WinHttpCloseHandle(connection);
  WinHttpCloseHandle(session);
  return body;
}
