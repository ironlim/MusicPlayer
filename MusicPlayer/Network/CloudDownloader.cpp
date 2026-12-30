#include "CloudDownloader.h"
#include "../Core/ConfigManager.h"
#include "../Core/AppConstants.h"
#include "../Core/LocalizationManager.h"
#include <windows.h>
#include <regex>
#include <iostream>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

namespace Audio {

    static bool DownloadThumbnailWithTimeout(const std::wstring& urlStr, const std::wstring& destPath, DWORD timeoutMs = 2500) {
        URL_COMPONENTS urlComp = { sizeof(urlComp) };
        wchar_t hostName[256] = { 0 };
        wchar_t urlPath[2048] = { 0 };
        urlComp.lpszHostName = hostName;
        urlComp.dwHostNameLength = ARRAYSIZE(hostName);
        urlComp.lpszUrlPath = urlPath;
        urlComp.dwUrlPathLength = ARRAYSIZE(urlPath);

        if (!WinHttpCrackUrl(urlStr.c_str(), static_cast<DWORD>(urlStr.length()), 0, &urlComp)) {
            return false;
        }

        HINTERNET hSession = WinHttpOpen(L"IronlimDownloader/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;

        WinHttpSetTimeouts(hSession, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

        HINTERNET hConnect = WinHttpConnect(hSession, hostName, urlComp.nPort, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            return false;
        }

        DWORD flags = (urlComp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", urlPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        bool success = false;
        if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &statusCode, &statusSize, nullptr) &&
                statusCode == 200) {
                HANDLE hFile = CreateFileW(destPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hFile != INVALID_HANDLE_VALUE) {
                    DWORD bytesRead = 0;
                    char buffer[8192];
                    success = true;
                    while (WinHttpReadData(hRequest, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0) {
                        DWORD bytesWritten = 0;
                        WriteFile(hFile, buffer, bytesRead, &bytesWritten, nullptr);
                    }
                    CloseHandle(hFile);
                }
            }
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return success;
    }

    static std::wstring Utf8ToWideDL(const std::string& str) {
        if (str.empty()) return L"";
        int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
        std::wstring wstr(size, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
        if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
        return wstr;
    }

    static inline void TrimString(std::string& s) {
        s.erase(s.begin(), std::find_if(s.begin(), s.end(), [](unsigned char ch) { return !std::isspace(ch); }));
        s.erase(std::find_if(s.rbegin(), s.rend(), [](unsigned char ch) { return !std::isspace(ch); }).base(), s.end());
    }

    CloudDownloader::CloudDownloader() = default;

    CloudDownloader::~CloudDownloader() {
        Cancel();
    }

    bool CloudDownloader::IsPlaylistUrl(const std::string& query) {
        std::string q = query;
        for (char& ch : q) { unsigned char c = static_cast<unsigned char>(ch); if (c >= 'A' && c <= 'Z') ch = static_cast<char>(c + ('a' - 'A')); }
        if (q.find("http://") == std::string::npos && q.find("https://") == std::string::npos) {
            return false;
        }
        if (q.find("list=") != std::string::npos) return true;
        if (q.find("/playlist") != std::string::npos) return true;
        if (q.find("/album") != std::string::npos) return true;
        if (q.find("/sets/") != std::string::npos) return true;
        if (q.find("bilibili.com") != std::string::npos && (q.find("?p=") != std::string::npos || q.find("&p=") != std::string::npos || q.find("/series/") != std::string::npos)) return true;
        return false;
    }

    void CloudDownloader::StartDownload(const std::string& query, int mediaType, int formatIdx, int qualityIdx, bool embedCover, bool embedMetadata, bool embedSubtitles, const std::string& savePath, const std::vector<std::string>& customUrls, const std::string& subfolderName) {
        DownloadOptions opts;
        opts.url = query;
        opts.isVideoMode = (mediaType == 1);
        opts.selectedFormatId = "";
        if (!opts.isVideoMode) {
            if (formatIdx == 0) opts.autoConvertIdx = (qualityIdx == 0) ? 1 : 2;
            else if (formatIdx == 1) opts.autoConvertIdx = 6;
            else if (formatIdx == 2) opts.autoConvertIdx = 8;
            else opts.autoConvertIdx = (std::clamp)(formatIdx, 0, 8);
        }
        else {
            opts.autoConvertIdx = (std::clamp)(formatIdx, 0, 5);
        }
        opts.embedCover = embedCover;
        opts.embedMetadata = embedMetadata;
        opts.embedSubs = embedSubtitles;
        opts.savePath = savePath;
        opts.customUrls = customUrls;
        opts.subfolderName = subfolderName;
        StartDownloadAdvanced(opts);
    }

    void CloudDownloader::StartDownloadAdvanced(const DownloadOptions& opts) {
        Cancel();
        Reset();
        m_state.store(DownloadState::Downloading, std::memory_order_release);
        m_thread = std::thread(&CloudDownloader::WorkerThreadAdvanced, this, opts);
    }

    void CloudDownloader::StartProbe(const std::string& url) {
        Cancel();
        Reset();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_searchQuery = url;
        }
        m_state.store(DownloadState::Probing, std::memory_order_release);
        m_thread = std::thread(&CloudDownloader::ProbeWorker, this, url);
    }

    MediaProbeMetadata CloudDownloader::GetProbeMetadata() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_probeMetadata;
    }

    void CloudDownloader::Cancel() {
        m_cancelFlag.store(true, std::memory_order_release);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            if (m_processHandle) {
                TerminateProcess(static_cast<HANDLE>(m_processHandle), 0);
            }
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }
        m_state.store(DownloadState::Idle, std::memory_order_release);
    }

    void CloudDownloader::Reset() {
        if (m_thread.joinable()) {
            m_thread.join();
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        m_state.store(DownloadState::Idle, std::memory_order_release);
        m_progress.store(0.0f, std::memory_order_relaxed);
        m_overallProgress.store(0.0f, std::memory_order_relaxed);
        m_playlistCurrent.store(0, std::memory_order_relaxed);
        m_playlistTotal.store(0, std::memory_order_relaxed);
        m_isPlaylistMode.store(false, std::memory_order_relaxed);
        m_cancelFlag.store(false, std::memory_order_relaxed);
        m_speed.clear();
        m_eta.clear();
        m_statusText = Audio::Loc::Get("UI_CD_INIT");
        m_resultFilePath.clear();
        m_downloadTitle.clear();
        m_playlistTitle.clear();
        m_fileSize.clear();
        m_searchQuery.clear();
        m_downloadedFiles.clear();
        m_playlistMetadata = PlaylistMetadata();
        m_probeMetadata = MediaProbeMetadata();
    }

    PlaylistMetadata CloudDownloader::GetPlaylistMetadata() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_playlistMetadata;
    }

    void CloudDownloader::SetPlaylistItemSelection(int index, bool selected) {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& it : m_playlistMetadata.items) {
            if (it.index == index) {
                it.selected = selected;
                break;
            }
        }
    }

    void CloudDownloader::SetAllPlaylistItemsSelected(bool selected) {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& it : m_playlistMetadata.items) {
            it.selected = selected;
        }
    }

    std::string CloudDownloader::GetSpeed() { std::lock_guard<std::mutex> lock(m_mutex); return m_speed; }
    std::string CloudDownloader::GetETA() { std::lock_guard<std::mutex> lock(m_mutex); return m_eta; }
    std::string CloudDownloader::GetStatusText() { std::lock_guard<std::mutex> lock(m_mutex); return m_statusText; }
    std::string CloudDownloader::GetResultFilePath() { std::lock_guard<std::mutex> lock(m_mutex); return m_resultFilePath; }
    std::string CloudDownloader::GetDownloadTitle() { std::lock_guard<std::mutex> lock(m_mutex); return m_downloadTitle; }
    std::string CloudDownloader::GetPlaylistTitle() { std::lock_guard<std::mutex> lock(m_mutex); return m_playlistTitle; }
    std::string CloudDownloader::GetFileSize() { std::lock_guard<std::mutex> lock(m_mutex); return m_fileSize; }
    std::string CloudDownloader::GetSearchQuery() { std::lock_guard<std::mutex> lock(m_mutex); return m_searchQuery; }
    std::vector<std::string> CloudDownloader::GetDownloadedFiles() { std::lock_guard<std::mutex> lock(m_mutex); return m_downloadedFiles; }

    std::string CloudDownloader::BuildAuthArgs() const {
        std::string customCookie;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            customCookie = m_customCookieFile;
        }
        std::error_code ec;
        std::string toolsDir = ConfigManager::GetToolsDirectory();

        std::string jsRuntimeArg = " --js-runtimes deno --js-runtimes node ";
        std::string localDeno = toolsDir + "\\deno.exe";
        if (std::filesystem::exists(Utf8ToWideDL(localDeno), ec) && !ec) {
            jsRuntimeArg = " --js-runtimes \"deno:" + localDeno + "\" ";
        }

        if (!customCookie.empty() && std::filesystem::exists(Utf8ToWideDL(customCookie), ec) && !ec) {
            return jsRuntimeArg + "--cookies \"" + customCookie + "\" ";
        }

        std::string cookieTxt = toolsDir + "\\cookies.txt";
        if (std::filesystem::exists(Utf8ToWideDL(cookieTxt), ec) && !ec) {
            return jsRuntimeArg + "--cookies \"" + cookieTxt + "\" ";
        }
        std::string appDataCookieTxt = ConfigManager::GetAppDataDirectory() + "\\cookies.txt";
        if (std::filesystem::exists(Utf8ToWideDL(appDataCookieTxt), ec) && !ec) {
            return jsRuntimeArg + "--cookies \"" + appDataCookieTxt + "\" ";
        }

        int idx = m_cookieBrowserIdx.load(std::memory_order_relaxed);
        if (idx == 1) return jsRuntimeArg + "--cookies-from-browser firefox ";
        if (idx == 2) return jsRuntimeArg + "--cookies-from-browser edge ";
        if (idx == 3) return jsRuntimeArg + "--cookies-from-browser chrome ";
        if (idx == 4) return jsRuntimeArg + "--cookies-from-browser brave ";
        return jsRuntimeArg;
    }

    bool CloudDownloader::IsWebPageStreamUrl(const std::string& url) {
        std::string lower = url;
        for (char& ch : lower) { unsigned char c = static_cast<unsigned char>(ch); if (c >= 'A' && c <= 'Z') ch = static_cast<char>(c + ('a' - 'A')); }
        if (lower.rfind("http://", 0) != 0 && lower.rfind("https://", 0) != 0) {
            return false;
        }
        return (lower.find("youtube.com/") != std::string::npos ||
            lower.find("youtu.be/") != std::string::npos ||
            lower.find("bilibili.com/") != std::string::npos ||
            lower.find("b23.tv/") != std::string::npos ||
            lower.find("twitch.tv/") != std::string::npos ||
            lower.find("soundcloud.com/") != std::string::npos ||
            lower.find("bandcamp.com/") != std::string::npos ||
            lower.find("mixcloud.com/") != std::string::npos ||
            lower.find("nicovideo.jp/") != std::string::npos ||
            lower.find("vimeo.com/") != std::string::npos ||
            lower.find("kick.com/") != std::string::npos);
    }

    std::string CloudDownloader::ResolveStreamUrl(const std::string& url) const {
        if (!IsWebPageStreamUrl(url)) {
            return url;
        }

        std::string toolsDir = ConfigManager::GetToolsDirectory();
        std::string ytPath = toolsDir + "\\yt-dlp.exe";
        std::error_code ec;
        if (!std::filesystem::exists(Utf8ToWideDL(ytPath), ec) || ec) {
            return url;
        }

        std::string safeUrl = url;
        safeUrl.erase(std::remove_if(safeUrl.begin(), safeUrl.end(), [](char c) {
            return c == '\"' || c == '\r' || c == '\n';
            }), safeUrl.end());

        std::string cmd = "\"" + ytPath + "\" " + Constants::YTDLP_BASE_ARGS
            + " --remote-components ejs:github "
            + BuildAuthArgs()
            + "--no-playlist --socket-timeout 10 -f \"bestaudio/best\" -g \"" + safeUrl + "\"";
        std::wstring wcmd = Utf8ToWideDL(cmd);

        SECURITY_ATTRIBUTES saAttr = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
        HANDLE hRead = nullptr, hWrite = nullptr;
        if (!CreatePipe(&hRead, &hWrite, &saAttr, 0)) {
            return "";
        }
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si = { sizeof(si) };
        si.hStdOutput = hWrite;
        si.hStdError = hWrite;
        si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION pi = { 0 };
        std::vector<wchar_t> cmdBuffer(wcmd.begin(), wcmd.end());
        cmdBuffer.push_back(L'\0');

        if (!CreateProcessW(NULL, cmdBuffer.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(hRead);
            CloseHandle(hWrite);
            return "";
        }
        CloseHandle(hWrite);

        char buffer[4096];
        DWORD bytesRead = 0;
        std::string outputStr;
        while (ReadFile(hRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            outputStr += buffer;
        }

        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);

        std::istringstream iss(outputStr);
        std::string line;
        while (std::getline(iss, line)) {
            TrimString(line);
            if ((line.rfind("http://", 0) == 0 || line.rfind("https://", 0) == 0) && line.find(' ') == std::string::npos) {
                return line;
            }
        }
        return "";
    }

    void CloudDownloader::ProbeWorker(std::string url) {
        std::string toolsDir = ConfigManager::GetToolsDirectory();
        std::string ytPath = toolsDir + "\\yt-dlp.exe";

        SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
        SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

        std::string safeUrl = url;
        safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), '\"'), safeUrl.end());

        std::string cmd = "\"" + ytPath + "\" " + Constants::YTDLP_BASE_ARGS + " --remote-components ejs:github " + BuildAuthArgs() + "--ignore-no-formats-error -J --no-playlist \"" + safeUrl + "\"";
        std::wstring wcmd = Utf8ToWideDL(cmd);

        SECURITY_ATTRIBUTES saAttr = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
        HANDLE hRead, hWrite;
        if (!CreatePipe(&hRead, &hWrite, &saAttr, 0)) {
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si = { sizeof(si) };
        si.hStdOutput = hWrite; si.hStdError = hWrite;
        si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION pi = { 0 };
        std::vector<wchar_t> cmdBuffer(wcmd.begin(), wcmd.end());
        cmdBuffer.push_back(L'\0');

        if (!CreateProcessW(NULL, cmdBuffer.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(hRead); CloseHandle(hWrite);
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        CloseHandle(hWrite);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            m_processHandle = pi.hProcess;
        }

        char buffer[8192];
        DWORD bytesRead;
        std::string outputStr;
        while (!m_cancelFlag.load(std::memory_order_relaxed) && ReadFile(hRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            outputStr += buffer;
        }

        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            CloseHandle(pi.hProcess);
            m_processHandle = nullptr;
        }
        CloseHandle(pi.hThread);
        if (m_cancelFlag.load(std::memory_order_relaxed)) return;

        size_t jsonStart = outputStr.find('{');
        if (jsonStart == std::string::npos) {
            std::lock_guard<std::mutex> lock(m_mutex);
            TrimString(outputStr);
            m_statusText = outputStr.empty() ? Audio::Loc::Get("UI_CD_ERR_PROBE_FAIL") : outputStr;
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }

        auto safeGetStr = [](const nlohmann::json& obj, const char* key, const std::string& defVal = "") -> std::string {
            if (obj.contains(key) && obj[key].is_string()) {
                return obj[key].get<std::string>();
            }
            return defVal;
            };

        try {
            nlohmann::json j = nlohmann::json::parse(outputStr.substr(jsonStart));
            if (j.is_null()) {
                std::lock_guard<std::mutex> lock(m_mutex);
                TrimString(outputStr);
                m_statusText = outputStr;
                m_state.store(DownloadState::Error, std::memory_order_release);
                return;
            }

            MediaProbeMetadata meta;
            meta.title = safeGetStr(j, "title", "Unknown Title");
            meta.uploader = safeGetStr(j, "uploader", safeGetStr(j, "channel", "Unknown"));
            meta.webpageUrl = safeGetStr(j, "webpage_url", safeUrl);
            meta.thumbUrl = safeGetStr(j, "thumbnail", "");
            meta.durationStr = safeGetStr(j, "duration_string", "");

            if (!meta.thumbUrl.empty()) {
                std::string tempThumb = ConfigManager::GetTempDirectory() + "\\dl_probe_thumb.jpg";
                if (DownloadThumbnailWithTimeout(Utf8ToWideDL(meta.thumbUrl), Utf8ToWideDL(tempThumb), 3500)) {
                    meta.localThumbPath = tempThumb;
                }
            }

            auto formatBytes = [](int64_t bytes) -> std::string {
                if (bytes <= 0) return "Size N/A";
                double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
                char buf[32];
                snprintf(buf, sizeof(buf), "%.1f MB", mb);
                return buf;
                };

            if (j.contains("formats") && j["formats"].is_array()) {
                for (const auto& f : j["formats"]) {
                    if (f.is_null()) continue;
                    std::string fId = safeGetStr(f, "format_id", "");
                    std::string ext = safeGetStr(f, "ext", "");
                    std::string vcodec = safeGetStr(f, "vcodec", "none");
                    std::string acodec = safeGetStr(f, "acodec", "none");
                    std::string proto = safeGetStr(f, "protocol", "");
                    if (ext == "mhtml" || proto.find("mhtml") != std::string::npos) continue;

                    StreamFormatInfo info;
                    info.formatId = fId;
                    info.ext = ext;
                    info.vcodec = vcodec;
                    info.acodec = acodec;
                    info.resolution = safeGetStr(f, "resolution", "");
                    info.dynamicRange = safeGetStr(f, "dynamic_range", "");
                    if (f.contains("fps") && f["fps"].is_number()) info.fps = f["fps"].get<double>();
                    if (f.contains("tbr") && f["tbr"].is_number()) info.tbr = f["tbr"].get<double>();
                    if (f.contains("abr") && f["abr"].is_number()) info.abr = f["abr"].get<double>();
                    if (f.contains("vbr") && f["vbr"].is_number()) info.vbr = f["vbr"].get<double>();
                    if (f.contains("asr") && f["asr"].is_number()) info.sampleRate = f["asr"].get<int>();
                    if (f.contains("filesize") && f["filesize"].is_number()) info.filesize = f["filesize"].get<int64_t>();
                    else if (f.contains("filesize_approx") && f["filesize_approx"].is_number()) info.filesize = f["filesize_approx"].get<int64_t>();

                    bool isExplicitAudioOnly = (info.resolution == "audio only" || safeGetStr(f, "format_note", "").find("audio") != std::string::npos);
                    bool hasVideo = (vcodec != "none" && !vcodec.empty() && !isExplicitAudioOnly);
                    bool hasAudio = (acodec != "none" && !acodec.empty()) || isExplicitAudioOnly;

                    if (hasAudio && !hasVideo) {
                        info.isAudioOnly = true;
                        double br = (info.abr > 0.0) ? info.abr : info.tbr;
                        char labelBuf[256];
                        snprintf(labelBuf, sizeof(labelBuf), "[%s]  Codec: %s  |  %.0f kbps  |  %d Hz  |  %s   (id: %s)",
                            ext.c_str(), acodec.c_str(), br, info.sampleRate > 0 ? info.sampleRate : 44100, formatBytes(info.filesize).c_str(), fId.c_str());
                        info.displayLabel = labelBuf;
                        meta.audioStreams.push_back(info);
                    }
                    else if (hasVideo) {
                        info.isVideoOnly = !hasAudio;
                        double br = (info.vbr > 0.0) ? info.vbr : info.tbr;
                        int height = f.contains("height") && f["height"].is_number() ? f["height"].get<int>() : 0;
                        std::string resTag = height > 0 ? (std::to_string(height) + "p") : info.resolution;
                        if (height >= 2160) resTag += " (4K)";
                        else if (height >= 1440) resTag += " (2K)";
                        else if (height >= 1080) resTag += " (FHD)";
                        else if (height >= 720) resTag += " (HD)";

                        char labelBuf[256];
                        snprintf(labelBuf, sizeof(labelBuf), "[%s]  %s @ %.0ffps %s  |  vcodec: %s  |  %.0f kbps  |  %s   (id: %s)",
                            ext.c_str(), resTag.c_str(), info.fps > 0 ? info.fps : 30.0,
                            (!info.dynamicRange.empty() && info.dynamicRange != "SDR") ? info.dynamicRange.c_str() : "",
                            vcodec.c_str(), br, formatBytes(info.filesize).c_str(), fId.c_str());
                        info.displayLabel = labelBuf;
                        meta.videoStreams.push_back(info);
                    }
                }
            }

            std::sort(meta.audioStreams.begin(), meta.audioStreams.end(), [](const StreamFormatInfo& a, const StreamFormatInfo& b) {
                double brA = a.abr > 0 ? a.abr : a.tbr;
                double brB = b.abr > 0 ? b.abr : b.tbr;
                return brA > brB;
                });

            std::sort(meta.videoStreams.begin(), meta.videoStreams.end(), [](const StreamFormatInfo& a, const StreamFormatInfo& b) {
                auto getHeight = [](const std::string& res) -> int {
                    size_t xPos = res.find('x');
                    if (xPos != std::string::npos) {
                        try { return std::stoi(res.substr(xPos + 1)); }
                        catch (...) {}
                    }
                    return 0;
                    };
                int hA = getHeight(a.resolution);
                int hB = getHeight(b.resolution);
                if (hA != hB) return hA > hB;
                bool hasSizeA = (a.filesize > 0);
                bool hasSizeB = (b.filesize > 0);
                if (hasSizeA != hasSizeB) return hasSizeA > hasSizeB;
                double brA = a.vbr > 0 ? a.vbr : a.tbr;
                double brB = b.vbr > 0 ? b.vbr : b.tbr;
                return brA > brB;
                });

            std::lock_guard<std::mutex> lock(m_mutex);
            m_probeMetadata = meta;
            m_state.store(DownloadState::ProbeDone, std::memory_order_release);
        }
        catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = std::string("JSON Parse Error: ") + e.what();
            m_state.store(DownloadState::Error, std::memory_order_release);
        }
    }

    void CloudDownloader::WorkerThreadAdvanced(DownloadOptions opts) {
        std::string toolsDir = ConfigManager::GetToolsDirectory();
        std::string ytPath = toolsDir + "\\yt-dlp.exe";
        std::string ffmpegPath = toolsDir + "\\ffmpeg.exe";

        std::string safeSavePath = opts.savePath;
        if (!safeSavePath.empty() && (safeSavePath.back() == '\\' || safeSavePath.back() == '/')) safeSavePath.pop_back();

        std::string safeFolder = opts.subfolderName;
        safeFolder.erase(std::remove_if(safeFolder.begin(), safeFolder.end(), [](char c) {
            return c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
            }), safeFolder.end());

        SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
        SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

        std::string cmd = "\"" + ytPath + "\" " + Constants::YTDLP_BASE_ARGS + " --remote-components ejs:github " + BuildAuthArgs() + "--ignore-errors ";

        std::string batchTxtPath;
        if (!opts.customUrls.empty()) {
            batchTxtPath = ConfigManager::GetAppDataDirectory() + "\\dl_batch_list.txt";
            std::ofstream bFile(Utf8ToWideDL(batchTxtPath), std::ios::out | std::ios::trunc);
            if (bFile.is_open()) {
                for (const auto& u : opts.customUrls) {
                    bFile << u << "\n";
                }
                bFile.close();
            }
            cmd += "-a \"" + batchTxtPath + "\" ";
        }
        else {
            std::string safeQuery = opts.url;
            safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), '\"'), safeQuery.end());
            safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), '|'), safeQuery.end());
            safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), ';'), safeQuery.end());
            if (safeQuery.find("http") == std::string::npos) cmd += "\"ytsearch1:" + safeQuery + "\" ";
            else cmd += "\"" + safeQuery + "\" ";
        }

        if (!opts.isVideoMode) {
            if (!opts.selectedFormatId.empty()) {
                cmd += "-f \"" + opts.selectedFormatId + "\" ";
            }
            else {
                cmd += "-f \"bestaudio/best\" ";
            }

            if (opts.autoConvertIdx > 0) {
                cmd += "-x --audio-format ";
                if (opts.autoConvertIdx == 1) cmd += "mp3 --audio-quality 320K ";
                else if (opts.autoConvertIdx == 2) cmd += "mp3 --audio-quality 0 ";
                else if (opts.autoConvertIdx == 3) cmd += "m4a --audio-quality 0 ";
                else if (opts.autoConvertIdx == 4) cmd += "vorbis --audio-quality 0 ";
                else if (opts.autoConvertIdx == 5) cmd += "opus --audio-quality 0 ";
                else if (opts.autoConvertIdx == 6) cmd += "flac ";
                else if (opts.autoConvertIdx == 7) cmd += "alac ";
                else if (opts.autoConvertIdx == 8) cmd += "wav ";
            }
            else {
                cmd += "--remux-video \"aac>m4a/opus>opus/vorbis>ogg\" ";
            }
        }
        else {
            if (!opts.selectedFormatId.empty()) {
                cmd += "-f \"" + opts.selectedFormatId + "+bestaudio/" + opts.selectedFormatId + "/best\" ";
            }
            else {
                cmd += "-f \"bestvideo+bestaudio/best\" ";
            }

            if (opts.autoConvertIdx == 1) cmd += "--remux-video mp4 ";
            else if (opts.autoConvertIdx == 2) cmd += "--merge-output-format mkv ";
            else if (opts.autoConvertIdx == 3) cmd += "--merge-output-format webm ";
            else if (opts.autoConvertIdx == 4) cmd += "--recode-video mov ";
            else if (opts.autoConvertIdx == 5) cmd += "--recode-video avi ";
        }

        if (opts.embedMetadata) cmd += "--add-metadata ";
        if (opts.embedCover) cmd += "--embed-thumbnail ";
        if (opts.embedChapters) cmd += "--embed-chapters ";
        if (opts.embedSubs) cmd += "--embed-subs --write-auto-subs --sub-langs \"all,-live_chat\" ";
        if (opts.sponsorBlock) cmd += "--sponsorblock-remove \"sponsor,intro,outro,selfpromo,interaction,music_offtopic\" ";

        cmd += "--ffmpeg-location \"" + ffmpegPath + "\" ";
        if (!safeFolder.empty()) {
            cmd += "-o \"" + safeSavePath + "/" + safeFolder + "/%(title)s.%(ext)s\"";
        }
        else {
            cmd += "-o \"" + safeSavePath + "/%(playlist_title&{}/|)s%(playlist_index&{:02d} - |)s%(title)s.%(ext)s\"";
        }

        std::wstring wcmd = Utf8ToWideDL(cmd);

        SECURITY_ATTRIBUTES saAttr;
        saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
        saAttr.bInheritHandle = TRUE;
        saAttr.lpSecurityDescriptor = NULL;

        HANDLE hRead, hWrite;
        if (!CreatePipe(&hRead, &hWrite, &saAttr, 0)) {
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.hStdOutput = hWrite;
        si.hStdError = hWrite;
        si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));

        std::vector<wchar_t> cmdBuffer(wcmd.begin(), wcmd.end());
        cmdBuffer.push_back(L'\0');
        if (!CreateProcessW(NULL, cmdBuffer.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(hRead);
            CloseHandle(hWrite);
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }

        CloseHandle(hWrite);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            m_processHandle = pi.hProcess;
        }

        std::regex rxPlaylistItem(R"(\[download\]\s+Downloading\s+(?:item|video)\s+(\d+)\s+of\s+(\d+))");
        std::regex rxPlaylistTitle(R"(\[download\]\s+Downloading\s+playlist:\s+(.*))");
        std::regex rxProgPercent(R"(\[download\]\s+([\d\.]+)%(?:\s+of\s+[~]?([^ ]+))?)");
        std::regex rxProgFrag(R"((?:Frag|Destination).*?(\d+)/(\d+))");
        std::regex rxSpeed(R"(at\s+([^\s]+)\s+ETA\s+([\d:]+))");
        std::regex rxError(R"(ERROR:\s+(.*))");
        std::regex rxAlready(R"(\[download\]\s+(.*)\s+has already been downloaded)");
        std::regex rxMerger(R"(\[Merger\]\s+Merging formats into\s+\"(.*)\")");

        auto extractTitle = [](const std::string& path) {
            size_t slash = path.find_last_of("\\/");
            std::string filename = (slash != std::string::npos) ? path.substr(slash + 1) : path;
            size_t dot = filename.find_last_of(".");
            std::string stem = (dot != std::string::npos) ? filename.substr(0, dot) : filename;
            std::regex rxFragSuffix(R"(\.f[0-9a-zA-Z_-]+$)");
            return std::regex_replace(stem, rxFragSuffix, "");
            };

        auto addOrUpdateFile = [this, &extractTitle](const std::string& path) {
            if (path.empty()) return;
            std::lock_guard<std::mutex> lock(m_mutex);
            m_resultFilePath = path;
            m_downloadTitle = extractTitle(path);

            std::string curTitle = extractTitle(path);
            bool found = false;
            for (auto& f : m_downloadedFiles) {
                if (extractTitle(f) == curTitle) {
                    f = path;
                    found = true;
                    break;
                }
            }
            if (!found) {
                m_downloadedFiles.push_back(path);
            }
            };

        char buffer[4096];
        DWORD bytesRead;
        std::string outputStr;
        bool hasSpecificError = false;
        std::string lastConsoleLine = Loc::Get("UI_DL_FAIL_NETWORK");

        while (!m_cancelFlag.load(std::memory_order_relaxed) && ReadFile(hRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            outputStr += buffer;

            size_t pos;
            while ((pos = outputStr.find_first_of("\r\n")) != std::string::npos) {
                std::string line = outputStr.substr(0, pos);
                outputStr.erase(0, pos + 1);
                if (line.empty()) continue;

                if (line.find(" ETA ") == std::string::npos && line.find("[download]") == std::string::npos) {
                    lastConsoleLine = line;
                }

                std::smatch match;

                if (std::regex_search(line, match, rxPlaylistTitle)) {
                    std::string pTitle = match[1].str();
                    TrimString(pTitle);
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_playlistTitle = pTitle;
                    m_isPlaylistMode.store(true, std::memory_order_release);
                }
                else if (std::regex_search(line, match, rxPlaylistItem)) {
                    int cur = std::stoi(match[1].str());
                    int tot = std::stoi(match[2].str());
                    m_playlistCurrent.store(cur, std::memory_order_relaxed);
                    m_playlistTotal.store(tot, std::memory_order_relaxed);
                    m_isPlaylistMode.store(true, std::memory_order_release);
                    m_progress.store(0.0f, std::memory_order_relaxed);

                    float overall = (tot > 0) ? (static_cast<float>(cur - 1) / static_cast<float>(tot)) : 0.0f;
                    m_overallProgress.store(overall, std::memory_order_relaxed);

                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (!hasSpecificError) {
                        m_statusText = std::string(Audio::Loc::Get("UI_CD_DL_ITEM")) + std::to_string(cur) + Audio::Loc::Get("UI_CD_OF") + std::to_string(tot) + Audio::Loc::Get("UI_CD_ELLIPSIS");
                    }
                }

                if (line.find("Destination: ") != std::string::npos) {
                    size_t destPos = line.find("Destination: ");
                    std::string dest = line.substr(destPos + 13);
                    TrimString(dest);
                    addOrUpdateFile(dest);
                }
                else if (std::regex_search(line, match, rxMerger)) {
                    std::string dest = match[1].str();
                    TrimString(dest);
                    addOrUpdateFile(dest);
                }
                else if (std::regex_search(line, match, rxAlready)) {
                    std::string dest = match[1].str();
                    TrimString(dest);
                    addOrUpdateFile(dest);
                }

                if (std::regex_search(line, match, rxError)) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_statusText = match[1].str();
                    hasSpecificError = true;
                }
                else if (std::regex_search(line, match, rxProgPercent)) {
                    float trackPct = std::stof(match[1].str()) / 100.0f;
                    m_progress.store(trackPct, std::memory_order_relaxed);

                    if (m_isPlaylistMode.load(std::memory_order_relaxed)) {
                        int cur = m_playlistCurrent.load(std::memory_order_relaxed);
                        int tot = m_playlistTotal.load(std::memory_order_relaxed);
                        if (tot > 0 && cur > 0) {
                            float overall = (static_cast<float>(cur - 1) + trackPct) / static_cast<float>(tot);
                            m_overallProgress.store((std::clamp)(overall, 0.0f, 1.0f), std::memory_order_relaxed);
                        }
                    }
                    else {
                        m_overallProgress.store(trackPct, std::memory_order_relaxed);
                    }

                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        if (!hasSpecificError) {
                            if (m_isPlaylistMode.load(std::memory_order_relaxed)) {
                                m_statusText = std::string(Audio::Loc::Get("UI_CD_DL_PL")) + std::to_string(m_playlistCurrent.load()) + "/" + std::to_string(m_playlistTotal.load()) + Audio::Loc::Get("UI_CD_BRACKET_ELLIPSIS");
                            }
                            else {
                                m_statusText = Audio::Loc::Get("UI_CD_DL_AUDIO");
                            }
                        }
                        if (match.size() > 2 && match[2].matched) {
                            m_fileSize = match[2].str();
                        }
                    }
                }
                else if (std::regex_search(line, match, rxProgFrag)) {
                    float cur = std::stof(match[1].str());
                    float tot = std::stof(match[2].str());
                    if (tot > 0) {
                        m_progress.store(cur / tot, std::memory_order_relaxed);
                    }
                }

                if (std::regex_search(line, match, rxSpeed)) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_speed = match[1].str();
                    m_eta = match[2].str();
                }

                if (line.find("[ExtractAudio]") != std::string::npos || line.find("[ThumbnailsConvertor]") != std::string::npos || line.find("[Metadata]") != std::string::npos || line.find("[Merger]") != std::string::npos || line.find("[VideoRemuxer]") != std::string::npos) {
                    m_state.store(DownloadState::Converting, std::memory_order_relaxed);
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (!hasSpecificError) m_statusText = Audio::Loc::Get("UI_CD_CONVERTING");
                }
            }
        }

        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);

        DWORD exitCode;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            CloseHandle(pi.hProcess);
            m_processHandle = nullptr;
        }
        CloseHandle(pi.hThread);

        if (!batchTxtPath.empty()) {
            std::error_code ec;
            std::filesystem::remove(Utf8ToWideDL(batchTxtPath), ec);
        }

        if (!m_cancelFlag.load(std::memory_order_relaxed)) {
            bool hasDownloadedFiles = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                hasDownloadedFiles = !m_downloadedFiles.empty();
            }

            if (exitCode == 0 || hasDownloadedFiles) {
                m_progress.store(1.0f, std::memory_order_release);
                m_overallProgress.store(1.0f, std::memory_order_release);
                m_state.store(DownloadState::Finished, std::memory_order_release);
            }
            else {
                m_state.store(DownloadState::Error, std::memory_order_release);
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!hasSpecificError) {
                    m_statusText = std::string(Audio::Loc::Get("UI_CD_ERROR")) + lastConsoleLine;
                }
            }
        }
    }

    void CloudDownloader::StartSearch(const std::string& query, bool downloadThumbs) {
        Cancel();
        Reset();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_searchQuery = query;
        }
        m_state.store(DownloadState::Searching, std::memory_order_release);
        m_thread = std::thread(&CloudDownloader::SearchWorker, this, query, downloadThumbs);
    }

    void CloudDownloader::StartUpdateYtDlp() {
        Cancel();
        Reset();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = Audio::Loc::Get("UI_CD_CHECK_UPDATE");
        }
        m_state.store(DownloadState::Updating, std::memory_order_release);
        m_thread = std::thread(&CloudDownloader::UpdateWorker, this);
    }

    void CloudDownloader::UpdateWorker() {
        std::string toolsDir = ConfigManager::GetToolsDirectory();
        std::string ytPath = toolsDir + "\\yt-dlp.exe";

        SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
        SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

        std::string cmd = "\"" + ytPath + "\" " + Constants::YTDLP_UPDATE_ARGS + " --no-color";
        std::wstring wcmd = Utf8ToWideDL(cmd);

        SECURITY_ATTRIBUTES saAttr = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
        HANDLE hRead, hWrite;
        if (!CreatePipe(&hRead, &hWrite, &saAttr, 0)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = Audio::Loc::Get("UI_CD_ERR_PIPE");
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si = { sizeof(si) };
        si.hStdOutput = hWrite; si.hStdError = hWrite;
        si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION pi = { 0 };
        std::vector<wchar_t> cmdBuffer(wcmd.begin(), wcmd.end());
        cmdBuffer.push_back(L'\0');

        if (!CreateProcessW(NULL, cmdBuffer.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(hRead); CloseHandle(hWrite);
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = Audio::Loc::Get("UI_CD_ERR_LAUNCH");
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        CloseHandle(hWrite);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            m_processHandle = pi.hProcess;
        }

        char buffer[4096];
        DWORD bytesRead;
        std::string outputStr;
        while (!m_cancelFlag.load(std::memory_order_relaxed) && ReadFile(hRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            outputStr += buffer;
        }

        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);

        DWORD exitCode = 0;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            CloseHandle(pi.hProcess);
            m_processHandle = nullptr;
        }
        CloseHandle(pi.hThread);

        if (!m_cancelFlag.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            TrimString(outputStr);
            if (exitCode == 0) {
                if (outputStr.empty()) outputStr = Audio::Loc::Get("UI_CD_UP_TO_DATE");
                m_statusText = outputStr;
                m_state.store(DownloadState::UpdateDone, std::memory_order_release);
            }
            else {
                m_statusText = outputStr.empty() ? Audio::Loc::Get("UI_CD_UPDATE_FAIL") : outputStr;
                m_state.store(DownloadState::Error, std::memory_order_release);
            }
        }
    }

    std::vector<SearchResult> CloudDownloader::GetSearchResults() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_searchResults;
    }

    void CloudDownloader::SearchWorker(std::string query, bool downloadThumbs) {
        std::string toolsDir = ConfigManager::GetToolsDirectory();
        std::string ytPath = toolsDir + "\\yt-dlp.exe";

        SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
        SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

        std::string safeQuery = query;
        safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), '\"'), safeQuery.end());
        safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), '|'), safeQuery.end());
        safeQuery.erase(std::remove(safeQuery.begin(), safeQuery.end(), ';'), safeQuery.end());

        bool isPlaylist = IsPlaylistUrl(safeQuery);

        std::string cmd = "\"" + ytPath + "\" " + Constants::YTDLP_BASE_ARGS + BuildAuthArgs() + "-J --flat-playlist --ignore-errors ";
        if (isPlaylist) {
            cmd += "\"" + safeQuery + "\"";
        }
        else {
            if (safeQuery.find("http://") == 0 || safeQuery.find("https://") == 0) cmd += "\"" + safeQuery + "\"";
            else cmd += "\"ytsearch10:" + safeQuery + "\"";
        }

        std::wstring wcmd = Utf8ToWideDL(cmd);

        SECURITY_ATTRIBUTES saAttr = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
        HANDLE hRead, hWrite;
        if (!CreatePipe(&hRead, &hWrite, &saAttr, 0)) {
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si = { sizeof(si) };
        si.hStdOutput = hWrite; si.hStdError = hWrite;
        si.dwFlags |= STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        PROCESS_INFORMATION pi = { 0 };
        std::vector<wchar_t> cmdBuffer(wcmd.begin(), wcmd.end());
        cmdBuffer.push_back(L'\0');

        if (!CreateProcessW(NULL, cmdBuffer.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(hRead); CloseHandle(hWrite);
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }
        CloseHandle(hWrite);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            m_processHandle = pi.hProcess;
        }

        char buffer[8192];
        DWORD bytesRead;
        std::string outputStr;
        while (!m_cancelFlag.load(std::memory_order_relaxed) && ReadFile(hRead, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
            buffer[bytesRead] = '\0';
            outputStr += buffer;
        }

        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);
        {
            std::lock_guard<std::mutex> procLock(m_procMutex);
            CloseHandle(pi.hProcess);
            m_processHandle = nullptr;
        }
        CloseHandle(pi.hThread);
        if (m_cancelFlag.load(std::memory_order_relaxed)) return;

        size_t jsonStart = outputStr.find('{');
        if (jsonStart == std::string::npos) {
            std::lock_guard<std::mutex> lock(m_mutex);
            TrimString(outputStr);
            if (outputStr.find("Permission denied") != std::string::npos || outputStr.find("Could not copy Chrome cookie") != std::string::npos || outputStr.find("DPAPI") != std::string::npos) {
                m_statusText = Audio::Loc::Get("UI_CD_ERR_COOKIE_LOCKED");
            }
            else {
                m_statusText = outputStr.empty() ? Audio::Loc::Get("UI_CD_ERR_NO_RES") : outputStr;
            }
            m_state.store(DownloadState::Error, std::memory_order_release);
            return;
        }

        auto formatDurSec = [](int sec) -> std::string {
            if (sec <= 0) return "--:--";
            int m = sec / 60;
            int s = sec % 60;
            char buf[32];
            snprintf(buf, sizeof(buf), "%02d:%02d", m, s);
            return buf;
            };

        try {
            nlohmann::json j = nlohmann::json::parse(outputStr.substr(jsonStart));

            if (isPlaylist) {
                PlaylistMetadata meta;
                meta.url = safeQuery;
                meta.title = (j.contains("title") && j["title"].is_string()) ? j["title"].get<std::string>() : std::string(Audio::Loc::Get("UI_CD_ONLINE_PL"));
                meta.uploader = (j.contains("uploader") && j["uploader"].is_string()) ? j["uploader"].get<std::string>() : ((j.contains("channel") && j["channel"].is_string()) ? j["channel"].get<std::string>() : "Unknown");
                int trackIdx = 1;

                if (j.contains("entries") && j["entries"].is_array()) {
                    for (const auto& entry : j["entries"]) {
                        if (entry.is_null()) continue;
                        PlaylistTrackItem item;
                        item.index = trackIdx++;
                        item.title = entry.contains("title") && entry["title"].is_string() ? entry["title"].get<std::string>() : "Unknown Track";
                        item.uploader = entry.contains("uploader") && entry["uploader"].is_string() ? entry["uploader"].get<std::string>() : (entry.contains("channel") && entry["channel"].is_string() ? entry["channel"].get<std::string>() : meta.uploader);
                        std::string idStr = entry.contains("id") && entry["id"].is_string() ? entry["id"].get<std::string>() : "";
                        item.url = entry.contains("url") && entry["url"].is_string() ? entry["url"].get<std::string>() : (entry.contains("webpage_url") && entry["webpage_url"].is_string() ? entry["webpage_url"].get<std::string>() : "");
                        if (item.url.find("http://") == std::string::npos && item.url.find("https://") == std::string::npos) {
                            if (!idStr.empty()) item.url = "https://www.youtube.com/watch?v=" + idStr;
                        }
                        if (entry.contains("duration") && entry["duration"].is_number()) {
                            item.duration = formatDurSec(static_cast<int>(entry["duration"].get<double>()));
                        }
                        item.selected = true;
                        if (!item.url.empty()) meta.items.push_back(item);
                    }
                }
                meta.totalCount = static_cast<int>(meta.items.size());

                if (meta.items.empty()) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_statusText = Audio::Loc::Get("UI_CD_ERR_NO_TRACKS");
                    m_state.store(DownloadState::Error, std::memory_order_release);
                }
                else {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_playlistMetadata = meta;
                    m_state.store(DownloadState::PlaylistPreviewDone, std::memory_order_release);
                }
            }
            else {
                std::vector<SearchResult> results;
                int index = 0;

                auto parseEntry = [&](const nlohmann::json& entry) {
                    if (entry.is_null()) return;
                    SearchResult res;
                    res.title = entry.contains("title") && entry["title"].is_string() ? entry["title"].get<std::string>() : "Unknown Title";
                    res.uploader = entry.contains("uploader") && entry["uploader"].is_string() ? entry["uploader"].get<std::string>() : (entry.contains("channel") && entry["channel"].is_string() ? entry["channel"].get<std::string>() : "Unknown");
                    std::string idStr = entry.contains("id") && entry["id"].is_string() ? entry["id"].get<std::string>() : "";
                    res.url = entry.contains("webpage_url") && entry["webpage_url"].is_string() ? entry["webpage_url"].get<std::string>() : (entry.contains("url") && entry["url"].is_string() ? entry["url"].get<std::string>() : "");

                    if (res.url.find("http://") == std::string::npos && res.url.find("https://") == std::string::npos) {
                        if (!idStr.empty()) res.url = "https://www.youtube.com/watch?v=" + idStr;
                    }

                    if (entry.contains("duration") && entry["duration"].is_number()) {
                        res.duration = formatDurSec(static_cast<int>(entry["duration"].get<double>()));
                    }
                    else if (entry.contains("duration_string") && entry["duration_string"].is_string()) {
                        res.duration = entry["duration_string"].get<std::string>();
                    }

                    if (entry.contains("thumbnail") && entry["thumbnail"].is_string()) {
                        res.thumbUrl = entry["thumbnail"].get<std::string>();
                    }
                    else if (entry.contains("thumbnails") && entry["thumbnails"].is_array() && !entry["thumbnails"].empty()) {
                        for (const auto& th : entry["thumbnails"]) {
                            if (th.contains("url") && th["url"].is_string()) {
                                res.thumbUrl = th["url"].get<std::string>();
                            }
                        }
                    }

                    if (res.thumbUrl.empty() && !idStr.empty()) {
                        res.thumbUrl = "https://i.ytimg.com/vi/" + idStr + "/mqdefault.jpg";
                    }

                    if (downloadThumbs && !res.thumbUrl.empty() && index < 10) {
                        std::string thumbFile = ConfigManager::GetTempDirectory() + "\\search_thumb_" + std::to_string(index) + ".jpg";
                        if (DownloadThumbnailWithTimeout(Utf8ToWideDL(res.thumbUrl), Utf8ToWideDL(thumbFile), 1800)) {
                            res.localThumbPath = thumbFile;
                        }
                    }
                    index++;
                    if (!res.url.empty()) {
                        results.push_back(res);
                    }
                    };

                if (j.contains("entries") && j["entries"].is_array()) {
                    for (const auto& entry : j["entries"]) {
                        parseEntry(entry);
                    }
                }
                else {
                    parseEntry(j);
                }

                if (results.empty()) {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_statusText = Audio::Loc::Get("UI_CD_ERR_NO_RES");
                    m_state.store(DownloadState::Error, std::memory_order_release);
                }
                else {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_searchResults = results;
                    m_state.store(DownloadState::SearchDone, std::memory_order_release);
                }
            }
        }
        catch (...) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = Audio::Loc::Get("UI_CD_ERR_NO_RES");
            m_state.store(DownloadState::Error, std::memory_order_release);
        }
    }
}