#pragma once
#pragma once
#include <string>
#include <windows.h>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

namespace Audio {
    namespace CommonUtils {

        inline std::wstring Utf8ToWide(const std::string& str) {
            if (str.empty()) return L"";
            int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
            std::wstring wstr(size, 0);
            MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
            if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
            return wstr;
        }

        inline std::string WideToUtf8(const std::wstring& wstr) {
            if (wstr.empty()) return "";
            int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
            std::string str(size, 0);
            WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &str[0], size, nullptr, nullptr);
            if (!str.empty() && str.back() == L'\0') str.pop_back();
            return str;
        }

        inline std::string ToLowerUtf8(std::string s) {
            for (char& ch : s) {
                unsigned char c = static_cast<unsigned char>(ch);
                if (c >= 'A' && c <= 'Z') {
                    ch = static_cast<char>(c + ('a' - 'A'));
                }
            }
            return s;
        }

        inline std::string TrimAsciiWhitespace(const std::string& s) {
            size_t start = 0;
            while (start < s.size()) {
                unsigned char c = static_cast<unsigned char>(s[start]);
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++start;
                else break;
            }
            size_t end = s.size();
            while (end > start) {
                unsigned char c = static_cast<unsigned char>(s[end - 1]);
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') --end;
                else break;
            }
            return s.substr(start, end - start);
        }

        inline bool ContainsIgnoreCaseUtf8(const std::string& haystack, const std::string& needleLower) {
            if (needleLower.empty()) return true;
            return ToLowerUtf8(haystack).find(needleLower) != std::string::npos;
        }

        inline std::string FormatTime(double totalSeconds) {
            if (totalSeconds < 0.0) totalSeconds = 0.0;
            int64_t totalS = static_cast<int64_t>(totalSeconds);
            int h = static_cast<int>(totalS / 3600);
            int m = static_cast<int>((totalS % 3600) / 60);
            int s = static_cast<int>(totalS % 60);
            char buf[64];
            if (h > 0) snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, s);
            else snprintf(buf, sizeof(buf), "%02d:%02d", m, s);
            return std::string(buf);
        }

        inline std::string FormatTimeWithCs(double totalSeconds) {
            if (totalSeconds < 0.0) totalSeconds = 0.0;
            int64_t totalCs = static_cast<int64_t>(std::round(totalSeconds * 100.0));
            int cs = static_cast<int>(totalCs % 100);
            int64_t totalS = totalCs / 100;
            int h = static_cast<int>(totalS / 3600);
            int m = static_cast<int>((totalS % 3600) / 60);
            int s = static_cast<int>(totalS % 60);
            char buf[64];
            if (h > 0) snprintf(buf, sizeof(buf), "%d:%02d:%02d.%02d", h, m, s, cs);
            else snprintf(buf, sizeof(buf), "%02d:%02d.%02d", m, s, cs);
            return std::string(buf);
        }

        inline double ParseTime(const char* str) {
            if (!str || str[0] == '\0') return 0.0;
            std::string cleanStr = str;
            std::string cnColon = "\xef\xbc\x9a";
            size_t cPos = 0;
            while ((cPos = cleanStr.find(cnColon, cPos)) != std::string::npos) {
                cleanStr.replace(cPos, cnColon.length(), ":");
                cPos += 1;
            }

            double h = 0.0, m = 0.0, s = 0.0;
            int count = sscanf_s(cleanStr.c_str(), "%lf:%lf:%lf", &h, &m, &s);
            if (count == 3) return h * 3600.0 + m * 60.0 + s;
            count = sscanf_s(cleanStr.c_str(), "%lf:%lf", &m, &s);
            if (count == 2) return m * 60.0 + s;
            count = sscanf_s(cleanStr.c_str(), "%lf", &s);
            if (count == 1) return s;
            return 0.0;
        }

        inline void SleepComputer() {
            HMODULE hPowrprof = LoadLibraryW(L"powrprof.dll");
            if (hPowrprof) {
                typedef BOOLEAN(WINAPI* PFN_SetSuspendState)(BOOLEAN, BOOLEAN, BOOLEAN);
                PFN_SetSuspendState pfnSetSuspendState = reinterpret_cast<PFN_SetSuspendState>(GetProcAddress(hPowrprof, "SetSuspendState"));
                if (pfnSetSuspendState) {
                    pfnSetSuspendState(FALSE, FALSE, FALSE);
                }
                FreeLibrary(hPowrprof);
            }
        }

        inline void ShutdownComputer() {
            HANDLE hToken = nullptr;
            TOKEN_PRIVILEGES tkp;
            if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
                LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid);
                tkp.PrivilegeCount = 1;
                tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, nullptr, 0);
                CloseHandle(hToken);
            }
            ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_OTHER);
        }

        inline bool DownloadThumbnailWithTimeout(const std::wstring& urlStr, const std::wstring& destPath, DWORD timeoutMs = 2500) {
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

            HINTERNET hSession = WinHttpOpen(L"IronlimPlayer/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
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

    }
}