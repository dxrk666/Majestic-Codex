#include "core/DatabaseUpdater.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace mcodex {

namespace {

constexpr size_t kMaxDownloadBytes = 16u * 1024u * 1024u;  // 16 MB safety ceiling

struct HttpResult {
    bool ok = false;
    DWORD statusCode = 0;
    std::string body;
    std::wstring etag;
};

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
    }
    return s;
}

bool AtomicWriteFile(const std::filesystem::path& targetPath, const std::string& content) {
    std::error_code ec;
    std::filesystem::create_directories(targetPath.parent_path(), ec);

    const std::wstring tmpPath = targetPath.wstring() + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) return false;
    }
    return MoveFileExW(tmpPath.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

HttpResult WinHttpGet(const std::wstring& url, const std::wstring& ifNoneMatch = {}) {
    HttpResult res;

    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[1024] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        return res;
    }

    HINTERNET hSession = WinHttpOpen(
        L"MajesticCodex/1.0",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (hSession == nullptr) return res;

    // Short non-blocking-friendly timeouts (5s connect, 8s receive)
    WinHttpSetTimeouts(hSession, 5000, 5000, 8000, 8000);

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (hConnect == nullptr) {
        WinHttpCloseHandle(hSession);
        return res;
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        L"GET",
        pathBuf,
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        flags);
    if (hRequest == nullptr) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    if (!ifNoneMatch.empty()) {
        const std::wstring hdr = L"If-None-Match: " + ifNoneMatch + L"\r\n";
        WinHttpAddRequestHeaders(
            hRequest,
            hdr.c_str(),
            static_cast<DWORD>(hdr.size()),
            WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD status = 0;
        DWORD statusLen = sizeof(status);
        if (WinHttpQueryHeaders(
                hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX,
                &status,
                &statusLen,
                WINHTTP_NO_HEADER_INDEX)) {
            res.statusCode = status;
        }

        wchar_t etagBuf[256] = {};
        DWORD etagLen = sizeof(etagBuf);
        if (WinHttpQueryHeaders(
                hRequest,
                WINHTTP_QUERY_ETAG,
                WINHTTP_HEADER_NAME_BY_INDEX,
                etagBuf,
                &etagLen,
                WINHTTP_NO_HEADER_INDEX)) {
            res.etag = etagBuf;
        }

        if (res.statusCode == 304) {
            res.ok = true;
        } else if (res.statusCode == 200) {
            bool exceededLimit = false;
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) {
                    break;
                }
                if (res.body.size() + avail > kMaxDownloadBytes) {
                    exceededLimit = true;
                    break;
                }
                const size_t offset = res.body.size();
                res.body.resize(offset + avail);
                DWORD readBytes = 0;
                if (!WinHttpReadData(hRequest, res.body.data() + offset, avail, &readBytes)) {
                    res.body.resize(offset);
                    exceededLimit = true;
                    break;
                }
                res.body.resize(offset + readBytes);
            }
            res.ok = !exceededLimit;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return res;
}

bool ParseManifest(const std::string& jsonText, ManifestInfo& out) {
    try {
        const auto j = nlohmann::json::parse(jsonText);
        ManifestInfo m;
        m.schemaVersion = j.value("schema_version", 0);
        if (m.schemaVersion != 1) return false;
        m.latestAppVersion = j.value("latest_app_version", "");
        m.releasesUrl = j.value("releases_url", "");
        m.generatedAt = j.value("generated_at", "");
        if (j.contains("servers") && j["servers"].is_array()) {
            for (const auto& js : j["servers"]) {
                ManifestServerEntry e;
                e.id = js.value("id", "");
                e.name = js.value("name", e.id);
                e.file = js.value("file", "");
                e.sha256 = ToLowerAscii(js.value("sha256", ""));
                e.updatedAt = js.value("updated_at", "");
                e.articleCount = js.value("article_count", static_cast<size_t>(0));
                if (!e.id.empty() && !e.file.empty() && e.sha256.size() == 64) {
                    m.servers.push_back(std::move(e));
                }
            }
        }
        out = std::move(m);
        return true;
    } catch (...) {
        return false;
    }
}

std::array<int, 3> ParseSemVer(const std::string& v) {
    std::array<int, 3> nums = {0, 0, 0};
    size_t idx = 0;
    size_t i = 0;
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) i = 1;
    while (i < v.size() && idx < 3) {
        int val = 0;
        bool any = false;
        while (i < v.size() && v[i] >= '0' && v[i] <= '9') {
            val = val * 10 + (v[i] - '0');
            any = true;
            ++i;
        }
        if (any) nums[idx++] = val;
        if (i < v.size() && v[i] == '.') {
            ++i;
        } else {
            break;
        }
    }
    return nums;
}

}  // namespace

std::string ComputeSha256Hex(const uint8_t* data, size_t size) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    std::string hex;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
        return {};
    }

    DWORD hashObjLen = 0;
    DWORD cbData = 0;
    DWORD hashLen = 0;
    if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjLen), sizeof(hashObjLen), &cbData, 0) >= 0 &&
        BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0) >= 0 &&
        hashLen == 32) {
        std::vector<uint8_t> hashObj(hashObjLen);
        std::array<uint8_t, 32> digest = {};
        if (BCryptCreateHash(hAlg, &hHash, hashObj.data(), hashObjLen, nullptr, 0, 0) >= 0) {
            if (size == 0 || BCryptHashData(hHash, const_cast<PUCHAR>(data), static_cast<ULONG>(size), 0) >= 0) {
                if (BCryptFinishHash(hHash, digest.data(), hashLen, 0) >= 0) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    hex.reserve(64);
                    for (uint8_t b : digest) {
                        hex.push_back(kHex[b >> 4]);
                        hex.push_back(kHex[b & 0x0F]);
                    }
                }
            }
            BCryptDestroyHash(hHash);
        }
    }

    BCryptCloseAlgorithmProvider(hAlg, 0);
    return hex;
}

std::string ComputeFileSha256Hex(const std::filesystem::path& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string bytes = oss.str();
    return ComputeSha256Hex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

bool IsNewerSemVer(const std::string& current, const std::string& candidate) {
    const auto cur = ParseSemVer(current);
    const auto cand = ParseSemVer(candidate);
    return cand > cur;
}

bool LoadBestLocalDatabase(
    const std::filesystem::path& cacheDir,
    const std::string& serverId,
    LawDatabase& outDb,
    std::string* outSourceLabel) {
    const auto cachedFile = cacheDir / (Utf8ToWide(serverId) + L".json");
    if (std::filesystem::exists(cachedFile)) {
        if (LoadLawDatabaseFromFile(cachedFile, outDb)) {
            if (outSourceLabel) *outSourceLabel = "локальный кэш";
            return true;
        }
    }
    if (LoadEmbeddedFallbackDatabase(outDb)) {
        if (outSourceLabel) *outSourceLabel = "встроенная база";
        return true;
    }
    return false;
}

DatabaseUpdater::~DatabaseUpdater() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

UpdateStatus DatabaseUpdater::GetStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::optional<LawDatabase> DatabaseUpdater::TakeUpdatedDatabase() {
    std::lock_guard<std::mutex> lock(mutex_);
    auto out = std::move(pendingDb_);
    pendingDb_.reset();
    return out;
}

void DatabaseUpdater::StartAsyncCheck(
    const std::filesystem::path& cacheDir,
    const std::string& serverId,
    const std::string& currentAppVersion,
    HWND notifyHwnd,
    UINT notifyMsg) {
    bool expected = false;
    if (!inFlight_.compare_exchange_strong(expected, true)) {
        return;  // Already checking
    }

    if (worker_.joinable()) {
        worker_.join();
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.state = UpdateState::Checking;
        status_.message = "Проверка обновлений...";
    }

    worker_ = std::thread(
        &DatabaseUpdater::WorkerProc,
        this,
        cacheDir,
        serverId,
        currentAppVersion,
        notifyHwnd,
        notifyMsg);
}

void DatabaseUpdater::WorkerProc(
    std::filesystem::path cacheDir,
    std::string serverId,
    std::string currentAppVersion,
    HWND notifyHwnd,
    UINT notifyMsg) {
    auto finish = [&](UpdateStatus newStatus, std::optional<LawDatabase> newDb = std::nullopt) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = std::move(newStatus);
            if (newDb.has_value()) {
                pendingDb_ = std::move(newDb);
            }
        }
        inFlight_.store(false);
        if (notifyHwnd != nullptr && notifyMsg != 0) {
            PostMessageW(notifyHwnd, notifyMsg, 0, 0);
        }
    };

    const auto manifestPath = cacheDir / L"manifest.json";
    const auto etagPath = cacheDir / L"manifest.etag";

    std::wstring savedEtag;
    if (std::filesystem::exists(etagPath) && std::filesystem::exists(manifestPath)) {
        std::ifstream ifs(etagPath, std::ios::binary);
        std::string et;
        std::getline(ifs, et);
        savedEtag = Utf8ToWide(et);
    }

    const std::wstring manifestUrl = baseUrl_ + L"manifest.json";
    const HttpResult mfRes = WinHttpGet(manifestUrl, savedEtag);

    UpdateStatus st;
    if (!mfRes.ok) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Офлайн (используется локальная база)";
        finish(std::move(st));
        return;
    }

    std::string manifestText;
    if (mfRes.statusCode == 304) {
        std::ifstream ifs(manifestPath, std::ios::binary);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        manifestText = oss.str();
    } else {
        manifestText = mfRes.body;
        AtomicWriteFile(manifestPath, manifestText);
        if (!mfRes.etag.empty()) {
            AtomicWriteFile(etagPath, WideToUtf8(mfRes.etag));
        }
    }

    ManifestInfo manifest;
    if (!ParseManifest(manifestText, manifest)) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Некорректный manifest.json";
        finish(std::move(st));
        return;
    }

    st.availableServers = manifest.servers;
    st.latestAppVersion = manifest.latestAppVersion;
    st.releasesUrl = manifest.releasesUrl;
    st.appUpdateAvailable =
        !manifest.latestAppVersion.empty() && IsNewerSemVer(currentAppVersion, manifest.latestAppVersion);

    const ManifestServerEntry* target = nullptr;
    for (const auto& srv : manifest.servers) {
        if (srv.id == serverId) {
            target = &srv;
            break;
        }
    }
    if (target == nullptr) {
        st.state = UpdateState::UpToDate;
        st.message = "Локальная база актуальна";
        finish(std::move(st));
        return;
    }

    const auto localDbPath = cacheDir / (Utf8ToWide(serverId) + L".json");
    const std::string localSha = std::filesystem::exists(localDbPath) ? ComputeFileSha256Hex(localDbPath) : "";
    if (localSha == target->sha256) {
        st.state = UpdateState::UpToDate;
        st.message = "База актуальна";
        finish(std::move(st));
        return;
    }

    // Download new database JSON, verify BCrypt SHA-256 + schema, and atomically swap
    const std::wstring dbUrl = baseUrl_ + Utf8ToWide(target->file);
    const HttpResult dbRes = WinHttpGet(dbUrl);
    if (!dbRes.ok || dbRes.statusCode != 200) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Не удалось скачать обновление базы";
        finish(std::move(st));
        return;
    }

    const std::string downloadedSha =
        ComputeSha256Hex(reinterpret_cast<const uint8_t*>(dbRes.body.data()), dbRes.body.size());
    if (downloadedSha != target->sha256) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Ошибка проверки SHA-256 базы";
        finish(std::move(st));
        return;
    }

    LawDatabase parsedDb;
    if (!ParseLawDatabaseFromMemory(dbRes.body.data(), dbRes.body.size(), parsedDb)) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Ошибка валидации скачанной базы";
        finish(std::move(st));
        return;
    }

    if (!AtomicWriteFile(localDbPath, dbRes.body)) {
        st.state = UpdateState::OfflineOrFailed;
        st.message = "Не удалось сохранить кэш базы";
        finish(std::move(st));
        return;
    }

    st.state = UpdateState::Updated;
    st.message = "База обновлена";
    finish(std::move(st), std::move(parsedDb));
}

}  // namespace mcodex
