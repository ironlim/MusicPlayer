#include "ConfigManager.h"
#include "AppConstants.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <windows.h>
#include <shlobj.h>

namespace Audio {

    static std::string EscapeIniString(const std::string& input) {
        std::string out;
        for (unsigned char c : input) {
            if (c == '%' || c == ',' || c == ';' || c == '|' || c == '=' || c == '\n' || c == '\r') {
                char hex[4];
                snprintf(hex, sizeof(hex), "%%%02X", c);
                out += hex;
            }
            else {
                out += c;
            }
        }
        return out;
    }

    static std::string UnescapeIniString(const std::string& input) {
        std::string out;
        for (size_t i = 0; i < input.size(); ++i) {
            if (input[i] == '%' && i + 2 < input.size()) {
                char h1 = input[i + 1], h2 = input[i + 2];
                if (isxdigit(static_cast<unsigned char>(h1)) && isxdigit(static_cast<unsigned char>(h2))) {
                    char hexStr[3] = { h1, h2, '\0' };
                    char decoded = static_cast<char>(std::strtol(hexStr, nullptr, 16));
                    out += decoded;
                    i += 2;
                    continue;
                }
            }
            out += input[i];
        }
        return out;
    }

    static std::wstring Utf8ToWideCM(const std::string& str) {
        if (str.empty()) return L"";
        int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
        std::wstring wstr(size, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
        if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
        return wstr;
    }

    static std::string WideToUtf8CM(const std::wstring& wstr) {
        if (wstr.empty()) return "";
        int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string str(size, 0);
        WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &str[0], size, nullptr, nullptr);
        if (!str.empty() && str.back() == L'\0') str.pop_back();
        return str;
    }

    std::string ConfigManager::GetAppDataDirectory() {
        wchar_t appDataPath[MAX_PATH];
        if (SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appDataPath) == S_OK) {
            std::filesystem::path p(appDataPath);
            p /= Constants::APP_DATA_FOLDER_NAME;
            std::error_code ec;
            std::filesystem::create_directories(p, ec);
            return WideToUtf8CM(p.wstring());
        }
        return ".";
    }

    std::string ConfigManager::GetTempDirectory() {
        wchar_t tempPath[MAX_PATH];
        if (GetTempPathW(MAX_PATH, tempPath) > 0) {
            std::filesystem::path p(tempPath);
            p /= Constants::APP_DATA_FOLDER_NAME;
            std::error_code ec;
            std::filesystem::create_directories(p, ec);
            return WideToUtf8CM(p.wstring());
        }
        return GetAppDataDirectory();
    }

    std::string ConfigManager::GetConfigPath() {
        return GetAppDataDirectory() + "\\config.ini";
    }

    std::string ConfigManager::GetDatabasePath() {
        return GetAppDataDirectory() + "\\library.db";
    }

    std::string ConfigManager::GetFontPath() {
        std::string appDataFont = GetAppDataDirectory() + "\\assets\\fonts\\fa-solid-900.ttf";
        std::error_code ec;
        if (std::filesystem::exists(Utf8ToWideCM(appDataFont), ec) && !ec) {
            return appDataFont;
        }
        if (std::filesystem::exists("fa-solid-900.ttf", ec) && !ec) {
            return "fa-solid-900.ttf";
        }
        return appDataFont;
    }

    std::string ConfigManager::GetToolsDirectory() {
        std::string appDataTools = GetAppDataDirectory() + "\\tools";
        std::error_code ec;
        if (std::filesystem::exists(Utf8ToWideCM(appDataTools), ec) && !ec) {
            return appDataTools;
        }

        char exePath[MAX_PATH];
        GetModuleFileNameA(NULL, exePath, MAX_PATH);
        std::string appDir = exePath;
        size_t lastSlash = appDir.find_last_of("\\/");
        if (lastSlash != std::string::npos) {
            appDir = appDir.substr(0, lastSlash);
        }
        std::string localTools = appDir + "\\tools";
        if (std::filesystem::exists(Utf8ToWideCM(localTools), ec) && !ec) {
            return localTools;
        }
        return appDataTools;
    }

    bool ConfigManager::Save(const AppConfig& cfg, const std::string& path) {
        std::string finalPath = path.empty() ? GetConfigPath() : path;
        std::ofstream out(Utf8ToWideCM(finalPath), std::ios::out | std::ios::trunc);
        if (!out.is_open()) return false;

        out << "[General]\n";
        out << "language=" << EscapeIniString(cfg.language) << "\n";
        out << "lastFilePath=" << cfg.lastFilePath << "\n";
        out << "lastTitle=" << EscapeIniString(cfg.lastTitle) << "\n";
        out << "lastArtist=" << EscapeIniString(cfg.lastArtist) << "\n";
        out << "lastAlbum=" << EscapeIniString(cfg.lastAlbum) << "\n";
        out << "lastDuration=" << cfg.lastDuration << "\n";
        out << "lastPosition=" << cfg.lastPosition << "\n";
        out << "masterVolume=" << cfg.masterVolume << "\n";
        out << "playMode=" << cfg.playMode << "\n";
        out << "showLyrics=" << (cfg.showLyrics ? 1 : 0) << "\n";
        out << "showDesktopLyrics=" << (cfg.showDesktopLyrics ? 1 : 0) << "\n";
        out << "desktopLyricsBgAlpha=" << cfg.desktopLyricsBgAlpha << "\n";
        out << "desktopLyricsFontSize=" << cfg.desktopLyricsFontSize << "\n";
        out << "desktopLyricsColorTheme=" << cfg.desktopLyricsColorTheme << "\n";
        out << "desktopLyricsShowNext=" << (cfg.desktopLyricsShowNext ? 1 : 0) << "\n";
        out << "desktopLyricsClickThrough=" << (cfg.desktopLyricsClickThrough ? 1 : 0) << "\n";
        out << "desktopLyricsHideOnFullscreen=" << (cfg.desktopLyricsHideOnFullscreen ? 1 : 0) << "\n";
        out << "showVisualizer=" << (cfg.showVisualizer ? 1 : 0) << "\n";
        out << "showDsp=" << (cfg.showDsp ? 1 : 0) << "\n";
        out << "activeTab=" << cfg.activeTab << "\n";
        out << "libraryViewMode=" << cfg.libraryViewMode << "\n";
        out << "selectedAlbumName=" << EscapeIniString(cfg.selectedAlbumName) << "\n";
        out << "selectedArtistName=" << EscapeIniString(cfg.selectedArtistName) << "\n";
        out << "selectedFolderId=" << cfg.selectedFolderId << "\n";
        out << "selectedPlaylistId=" << cfg.selectedPlaylistId << "\n";
        out << "playbackTabId=" << cfg.playbackTabId << "\n";
        out << "playbackViewMode=" << cfg.playbackViewMode << "\n";
        out << "playbackAlbumName=" << EscapeIniString(cfg.playbackAlbumName) << "\n";
        out << "playbackArtistName=" << EscapeIniString(cfg.playbackArtistName) << "\n";

        out << "\n[DSP]\n";
        out << "stereoWidth=" << cfg.stereoWidth << "\n";
        out << "channelMode=" << cfg.channelMode << "\n";
        out << "playbackSpeed=" << cfg.playbackSpeed << "\n";
        out << "pitchShift=" << (cfg.pitchShift ? 1 : 0) << "\n";
        out << "autoLoudness=" << (cfg.autoLoudness ? 1 : 0) << "\n";
        out << "volumeBoostEnabled=" << (cfg.volumeBoostEnabled ? 1 : 0) << "\n";
        out << "bassBoostEnabled=" << (cfg.bassBoostEnabled ? 1 : 0) << "\n";
        out << "bassBoostLevel=" << cfg.bassBoostLevel << "\n";
        out << "subDirectEnabled=" << (cfg.subDirectEnabled ? 1 : 0) << "\n";
        out << "subDirectLevel=" << cfg.subDirectLevel << "\n";
        out << "monoBassEnabled=" << (cfg.monoBassEnabled ? 1 : 0) << "\n";
        out << "deMudEnabled=" << (cfg.deMudEnabled ? 1 : 0) << "\n";
        out << "punchBoosterEnabled=" << (cfg.punchBoosterEnabled ? 1 : 0) << "\n";
        out << "punchAmount=" << cfg.punchAmount << "\n";
        out << "bassExciterEnabled=" << (cfg.bassExciterEnabled ? 1 : 0) << "\n";
        out << "bassExciterAmount=" << cfg.bassExciterAmount << "\n";
        out << "airBandEnabled=" << (cfg.airBandEnabled ? 1 : 0) << "\n";
        out << "outputMode=" << cfg.outputMode << "\n";
        out << "replayGainEnabled=" << (cfg.replayGainEnabled ? 1 : 0) << "\n";
        out << "fadeEnabled=" << (cfg.fadeEnabled ? 1 : 0) << "\n";
        out << "fadeInSeconds=" << cfg.fadeInSeconds << "\n";
        out << "fadeOutSeconds=" << cfg.fadeOutSeconds << "\n";
        out << "crossfadeEnabled=" << (cfg.crossfadeEnabled ? 1 : 0) << "\n";
        out << "crossfadeSeconds=" << cfg.crossfadeSeconds << "\n";
        out << "enableToastNotification=" << (cfg.enableToastNotification ? 1 : 0) << "\n";
        out << "webRemoteEnabled=" << (cfg.webRemoteEnabled ? 1 : 0) << "\n";
        out << "webRemotePort=" << cfg.webRemotePort << "\n";
        out << "webRemoteToken=" << EscapeIniString(cfg.webRemoteToken) << "\n";
        out << "webAllowShutdown=" << (cfg.webAllowShutdown ? 1 : 0) << "\n";
        out << "audioDeviceId=" << cfg.audioDeviceId << "\n";
        out << "visBarCount=" << cfg.visBarCount << "\n";
        out << "visColorTheme=" << cfg.visColorTheme << "\n";
        out << "visEnablePeaks=" << (cfg.visEnablePeaks ? 1 : 0) << "\n";
        out << "visEnableShake=" << (cfg.visEnableShake ? 1 : 0) << "\n";
        out << "visEnableWindowShake=" << (cfg.visEnableWindowShake ? 1 : 0) << "\n";
        out << "visEnableFlash=" << (cfg.visEnableFlash ? 1 : 0) << "\n";
        out << "visEnableParticles=" << (cfg.visEnableParticles ? 1 : 0) << "\n";
        out << "visEnableGlitch=" << (cfg.visEnableGlitch ? 1 : 0) << "\n";
        out << "visMousePhysics=" << (cfg.visMousePhysics ? 1 : 0) << "\n";
        out << "visAutoColorCycle=" << (cfg.visAutoColorCycle ? 1 : 0) << "\n";
        out << "fsFlashEnabled=" << (cfg.fsFlashEnabled ? 1 : 0) << "\n";
        out << "fsFlashTheme=" << cfg.fsFlashTheme << "\n";
        out << "fsFlashMaxBrightness=" << cfg.fsFlashMaxBrightness << "\n";
        out << "fsFlashAutoColorCycle=" << (cfg.fsFlashAutoColorCycle ? 1 : 0) << "\n";
        out << "eqPreset=" << cfg.eqPreset << "\n";
        for (int i = 0; i < 10; ++i) {
            out << "eqBand" << i << "=" << cfg.eqBands[i] << "\n";
        }

        out << "\n[TabSortModes]\n";
        for (const auto& pair : cfg.tabSortModes) {
            out << EscapeIniString(pair.first) << "=" << pair.second << "\n";
        }

        out << "\n[ABLoop]\n";
        out << "abLoopEnabled=" << (cfg.abLoopEnabled ? 1 : 0) << "\n";
        out << "loopPointA=" << cfg.loopPointA << "\n";
        out << "loopPointB=" << cfg.loopPointB << "\n";

        out << "\n[Bookmarks]\n";
        for (const auto& pair : cfg.bookmarks) {
            if (pair.second.empty()) continue;
            out << pair.first << "=";
            for (size_t i = 0; i < pair.second.size(); ++i) {
                out << pair.second[i].timestamp << "," << EscapeIniString(pair.second[i].label) << "," << std::hex << pair.second[i].color << std::dec;
                if (i + 1 < pair.second.size()) out << ";";
            }
            out << "\n";
        }

        out << "\n[Downloader]\n";
        out << "dlMediaType=" << cfg.dlMediaType << "\n";
        out << "dlFormat=" << cfg.dlFormat << "\n";
        out << "dlQuality=" << cfg.dlQuality << "\n";
        out << "dlEmbedCover=" << (cfg.dlEmbedCover ? 1 : 0) << "\n";
        out << "dlEmbedMetadata=" << (cfg.dlEmbedMetadata ? 1 : 0) << "\n";
        out << "dlEmbedSubtitles=" << (cfg.dlEmbedSubtitles ? 1 : 0) << "\n";
        out << "dlSavePath=" << cfg.dlSavePath << "\n";
        out << "historyFilterMode=" << cfg.historyFilterMode << "\n";
        out << "seekerStyle=" << cfg.seekerStyle << "\n";
        out << "dvrFormatIdx=" << cfg.dvrFormatIdx << "\n";
        out << "dvrQualityIdx=" << cfg.dvrQualityIdx << "\n";
        out << "customTimerMinutes=" << cfg.customTimerMinutes << "\n";
        out << "timerAction=" << cfg.timerAction << "\n";
        out << "timerFadeOut=" << (cfg.timerFadeOut ? 1 : 0) << "\n";
        out << "timerStopAfterTrack=" << (cfg.timerStopAfterTrack ? 1 : 0) << "\n";
        out << "lastAlbumViewMode=" << cfg.lastAlbumViewMode << "\n";
        out << "lastArtistViewMode=" << cfg.lastArtistViewMode << "\n";
        out << "lastFolderViewMode=" << cfg.lastFolderViewMode << "\n";
        out << "lastPlaylistViewMode=" << cfg.lastPlaylistViewMode << "\n";

        out << "\n[MonitoredFolders]\n";
        for (const auto& f : cfg.monitoredFolders) {
            out << f.id << "|" << EscapeIniString(f.name) << "|" << std::hex << f.color << std::dec << "|" << EscapeIniString(f.coverPath) << "|" << (f.includeSubfolders ? 1 : 0) << "=" << EscapeIniString(f.path) << "\n";
        }

        out << "\n[CustomStreams]\n";
        for (const auto& s : cfg.customRadioStreams) {
            out << EscapeIniString(s.name) << "|" << EscapeIniString(s.artist) << "=" << EscapeIniString(s.url) << "\n";
        }

        out << "\n[PlayQueue]\n";
        for (const auto& qPath : cfg.playQueue) {
            out << "item=" << qPath << "\n";
        }

        out.close();
        return true;
    }

    bool ConfigManager::Load(AppConfig& cfg, const std::string& path) {
        std::string finalPath = path.empty() ? GetConfigPath() : path;
        std::ifstream in(Utf8ToWideCM(finalPath));
        if (!in.is_open()) return false;

        std::string line;
        std::string currentSection;

        while (std::getline(in, line)) {
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.erase(line.begin());
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();

            if (line.empty() || line.front() == '#') continue;
            if (line.front() == '[' && line.back() == ']') {
                currentSection = line.substr(1, line.length() - 2);
                continue;
            }

            size_t eqPos = line.find('=');
            if (eqPos == std::string::npos) continue;

            std::string key = line.substr(0, eqPos);
            std::string val = line.substr(eqPos + 1);

            try {
                if (currentSection == "TabSortModes") {
                    try { cfg.tabSortModes[UnescapeIniString(key)] = std::stoi(val); }
                    catch (...) {}
                    continue;
                }

                if (currentSection == "Bookmarks") {
                    std::vector<AudioBookmark> marks;
                    std::stringstream ss(val);
                    std::string item;
                    while (std::getline(ss, item, ';')) {
                        std::stringstream itemStream(item);
                        std::string timeStr, labelStr, colorStr;
                        if (std::getline(itemStream, timeStr, ',') && std::getline(itemStream, labelStr, ',')) {
                            AudioBookmark bm;
                            bm.timestamp = std::stod(timeStr);
                            bm.label = UnescapeIniString(labelStr);
                            if (std::getline(itemStream, colorStr, ',')) {
                                bm.color = static_cast<uint32_t>(std::stoul(colorStr, nullptr, 16));
                            }
                            else {
                                bm.color = 0xFF20D0FF;
                            }
                            marks.push_back(bm);
                        }
                    }
                    if (!marks.empty()) {
                        cfg.bookmarks[key] = marks;
                    }
                    continue;
                }

                if (currentSection == "Downloader") {
                    if (key == "dlMediaType") cfg.dlMediaType = std::stoi(val);
                    else if (key == "dlFormat") cfg.dlFormat = std::stoi(val);
                    else if (key == "dlQuality") cfg.dlQuality = std::stoi(val);
                    else if (key == "dlEmbedCover") cfg.dlEmbedCover = (std::stoi(val) == 1);
                    else if (key == "dlEmbedMetadata") cfg.dlEmbedMetadata = (std::stoi(val) == 1);
                    else if (key == "dlEmbedSubtitles") cfg.dlEmbedSubtitles = (std::stoi(val) == 1);
                    else if (key == "dlSavePath") cfg.dlSavePath = val;
                    else if (key == "historyFilterMode") cfg.historyFilterMode = std::stoi(val);
                    else if (key == "seekerStyle") cfg.seekerStyle = std::stoi(val);
                    else if (key == "dvrFormatIdx") cfg.dvrFormatIdx = std::stoi(val);
                    else if (key == "dvrQualityIdx") cfg.dvrQualityIdx = std::stoi(val);
                    else if (key == "customTimerMinutes") cfg.customTimerMinutes = std::stoi(val);
                    else if (key == "timerAction") cfg.timerAction = std::stoi(val);
                    else if (key == "timerFadeOut") cfg.timerFadeOut = (std::stoi(val) == 1);
                    else if (key == "timerStopAfterTrack") cfg.timerStopAfterTrack = (std::stoi(val) == 1);
                    else if (key == "lastAlbumViewMode") cfg.lastAlbumViewMode = std::stoi(val);
                    else if (key == "lastArtistViewMode") cfg.lastArtistViewMode = std::stoi(val);
                    else if (key == "lastFolderViewMode") cfg.lastFolderViewMode = std::stoi(val);
                    else if (key == "lastPlaylistViewMode") cfg.lastPlaylistViewMode = std::stoi(val);
                    continue;
                }

                if (currentSection == "MonitoredFolders") {
                    size_t firstPipe = key.find('|');
                    if (firstPipe != std::string::npos) {
                        FolderTabInfo f;
                        f.id = std::stoi(key.substr(0, firstPipe));
                        size_t secondPipe = key.find('|', firstPipe + 1);
                        if (secondPipe != std::string::npos) {
                            f.name = UnescapeIniString(key.substr(firstPipe + 1, secondPipe - firstPipe - 1));
                            size_t thirdPipe = key.find('|', secondPipe + 1);
                            if (thirdPipe != std::string::npos) {
                                try { f.color = static_cast<uint32_t>(std::stoul(key.substr(secondPipe + 1, thirdPipe - secondPipe - 1), nullptr, 16)); }
                                catch (...) {}
                                size_t fourthPipe = key.find('|', thirdPipe + 1);
                                if (fourthPipe != std::string::npos) {
                                    f.coverPath = UnescapeIniString(key.substr(thirdPipe + 1, fourthPipe - thirdPipe - 1));
                                    try { f.includeSubfolders = (std::stoi(key.substr(fourthPipe + 1)) == 1); }
                                    catch (...) {}
                                }
                                else {
                                    f.coverPath = UnescapeIniString(key.substr(thirdPipe + 1));
                                }
                            }
                            else {
                                try { f.color = static_cast<uint32_t>(std::stoul(key.substr(secondPipe + 1), nullptr, 16)); }
                                catch (...) {}
                            }
                        }
                        else {
                            f.name = UnescapeIniString(key.substr(firstPipe + 1));
                            f.color = 0;
                        }
                        f.path = UnescapeIniString(val);
                        cfg.monitoredFolders.push_back(f);
                    }
                    continue;
                }

                if (currentSection == "CustomStreams") {
                    size_t pipePos = key.find('|');
                    if (pipePos != std::string::npos) {
                        CustomRadioStream s;
                        s.name = UnescapeIniString(key.substr(0, pipePos));
                        s.artist = UnescapeIniString(key.substr(pipePos + 1));
                        s.url = UnescapeIniString(val);
                        cfg.customRadioStreams.push_back(s);
                    }
                    continue;
                }

                if (currentSection == "PlayQueue") {
                    if (key == "item" && !val.empty()) {
                        cfg.playQueue.push_back(val);
                    }
                    continue;
                }

                if (key == "language") cfg.language = UnescapeIniString(val);
                else if (key == "lastFilePath") cfg.lastFilePath = val;
                else if (key == "lastTitle") cfg.lastTitle = UnescapeIniString(val);
                else if (key == "lastArtist") cfg.lastArtist = UnescapeIniString(val);
                else if (key == "lastAlbum") cfg.lastAlbum = UnescapeIniString(val);
                else if (key == "lastDuration") cfg.lastDuration = std::stod(val);
                else if (key == "lastPosition") cfg.lastPosition = std::stod(val);
                else if (key == "masterVolume") cfg.masterVolume = std::stof(val);
                else if (key == "playMode") cfg.playMode = std::stoi(val);
                else if (key == "showLyrics") cfg.showLyrics = (std::stoi(val) == 1);
                else if (key == "showDesktopLyrics") cfg.showDesktopLyrics = (std::stoi(val) == 1);
                else if (key == "desktopLyricsBgAlpha") cfg.desktopLyricsBgAlpha = std::stof(val);
                else if (key == "desktopLyricsFontSize") cfg.desktopLyricsFontSize = std::stoi(val);
                else if (key == "desktopLyricsColorTheme") cfg.desktopLyricsColorTheme = std::stoi(val);
                else if (key == "desktopLyricsShowNext") cfg.desktopLyricsShowNext = (std::stoi(val) == 1);
                else if (key == "desktopLyricsClickThrough") cfg.desktopLyricsClickThrough = (std::stoi(val) == 1);
                else if (key == "desktopLyricsHideOnFullscreen") cfg.desktopLyricsHideOnFullscreen = (std::stoi(val) == 1);
                else if (key == "showVisualizer") cfg.showVisualizer = (std::stoi(val) == 1);
                else if (key == "showDsp") cfg.showDsp = (std::stoi(val) == 1);
                else if (key == "activeTab") cfg.activeTab = std::stoi(val);
                else if (key == "libraryViewMode") cfg.libraryViewMode = std::stoi(val);
                else if (key == "selectedAlbumName") cfg.selectedAlbumName = UnescapeIniString(val);
                else if (key == "selectedArtistName") cfg.selectedArtistName = UnescapeIniString(val);
                else if (key == "selectedFolderId") cfg.selectedFolderId = std::stoi(val);
                else if (key == "selectedPlaylistId") cfg.selectedPlaylistId = std::stoi(val);
                else if (key == "playbackTabId") cfg.playbackTabId = std::stoi(val);
                else if (key == "playbackViewMode") cfg.playbackViewMode = std::stoi(val);
                else if (key == "playbackAlbumName") cfg.playbackAlbumName = UnescapeIniString(val);
                else if (key == "playbackArtistName") cfg.playbackArtistName = UnescapeIniString(val);
                else if (key == "stereoWidth") cfg.stereoWidth = std::stof(val);
                else if (key == "channelMode") cfg.channelMode = std::stoi(val);
                else if (key == "playbackSpeed") cfg.playbackSpeed = std::stof(val);
                else if (key == "pitchShift") cfg.pitchShift = (std::stoi(val) == 1);
                else if (key == "autoLoudness") cfg.autoLoudness = (std::stoi(val) == 1);
                else if (key == "volumeBoostEnabled") cfg.volumeBoostEnabled = (std::stoi(val) == 1);
                else if (key == "bassBoostEnabled") cfg.bassBoostEnabled = (std::stoi(val) == 1);
                else if (key == "bassBoostLevel") cfg.bassBoostLevel = std::stof(val);
                else if (key == "subDirectEnabled") cfg.subDirectEnabled = (std::stoi(val) == 1);
                else if (key == "subDirectLevel") cfg.subDirectLevel = std::stof(val);
                else if (key == "monoBassEnabled") cfg.monoBassEnabled = (std::stoi(val) == 1);
                else if (key == "deMudEnabled") cfg.deMudEnabled = (std::stoi(val) == 1);
                else if (key == "punchBoosterEnabled") cfg.punchBoosterEnabled = (std::stoi(val) == 1);
                else if (key == "punchAmount") cfg.punchAmount = std::stof(val);
                else if (key == "bassExciterEnabled") cfg.bassExciterEnabled = (std::stoi(val) == 1);
                else if (key == "bassExciterAmount") cfg.bassExciterAmount = std::stof(val);
                else if (key == "airBandEnabled") cfg.airBandEnabled = (std::stoi(val) == 1);
                else if (key == "outputMode") cfg.outputMode = std::stoi(val);
                else if (key == "replayGainEnabled") cfg.replayGainEnabled = (std::stoi(val) == 1);
                else if (key == "fadeEnabled") cfg.fadeEnabled = (std::stoi(val) == 1);
                else if (key == "fadeInSeconds") cfg.fadeInSeconds = std::stof(val);
                else if (key == "fadeOutSeconds") cfg.fadeOutSeconds = std::stof(val);
                else if (key == "crossfadeEnabled") cfg.crossfadeEnabled = (std::stoi(val) == 1);
                else if (key == "crossfadeSeconds") cfg.crossfadeSeconds = std::stof(val);
                else if (key == "enableToastNotification") cfg.enableToastNotification = (std::stoi(val) == 1);
                else if (key == "webRemoteEnabled") cfg.webRemoteEnabled = (std::stoi(val) == 1);
                else if (key == "webRemotePort") cfg.webRemotePort = std::stoi(val);
                else if (key == "webRemoteToken") cfg.webRemoteToken = UnescapeIniString(val);
                else if (key == "webAllowShutdown") cfg.webAllowShutdown = (std::stoi(val) == 1);
                else if (key == "audioDeviceId") cfg.audioDeviceId = val;
                else if (key == "visBarCount") cfg.visBarCount = std::stoi(val);
                else if (key == "visColorTheme") cfg.visColorTheme = std::stoi(val);
                else if (key == "visEnablePeaks") cfg.visEnablePeaks = (std::stoi(val) == 1);
                else if (key == "visEnableShake") cfg.visEnableShake = (std::stoi(val) == 1);
                else if (key == "visEnableWindowShake") cfg.visEnableWindowShake = (std::stoi(val) == 1);
                else if (key == "visEnableFlash") cfg.visEnableFlash = (std::stoi(val) == 1);
                else if (key == "visEnableParticles") cfg.visEnableParticles = (std::stoi(val) == 1);
                else if (key == "visEnableGlitch") cfg.visEnableGlitch = (std::stoi(val) == 1);
                else if (key == "visMousePhysics") cfg.visMousePhysics = (std::stoi(val) == 1);
                else if (key == "visAutoColorCycle") cfg.visAutoColorCycle = (std::stoi(val) == 1);
                else if (key == "fsFlashEnabled") cfg.fsFlashEnabled = (std::stoi(val) == 1);
                else if (key == "fsFlashTheme") cfg.fsFlashTheme = std::stoi(val);
                else if (key == "fsFlashMaxBrightness") cfg.fsFlashMaxBrightness = std::stof(val);
                else if (key == "fsFlashAutoColorCycle") cfg.fsFlashAutoColorCycle = (std::stoi(val) == 1);
                else if (key == "eqPreset") cfg.eqPreset = std::stoi(val);
                else if (key == "abLoopEnabled") cfg.abLoopEnabled = (std::stoi(val) == 1);
                else if (key == "loopPointA") cfg.loopPointA = std::stod(val);
                else if (key == "loopPointB") cfg.loopPointB = std::stod(val);
                else if (key.rfind("eqBand", 0) == 0) {
                    int bandIdx = std::stoi(key.substr(6));
                    if (bandIdx >= 0 && bandIdx < 10) {
                        cfg.eqBands[bandIdx] = std::stof(val);
                    }
                }
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[ConfigManager::Load] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[ConfigManager::Load] Unknown exception occurred.\n");
            }
        }
        in.close();
        return true;
    }
}