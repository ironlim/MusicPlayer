#include "UIRenderer.h"
#include "DesktopLyrics.h"
#include "../Core/AppConstants.h"
#include "../Core/LocalizationManager.h"
#include <nlohmann/json.hpp>    
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <shlobj.h>
#include <commdlg.h>
#include <filesystem>
#include <unordered_set>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

#define TAGLIB_STATIC
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/tfile.h>
#include <taglib/tstring.h>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    using CommonUtils::Utf8ToWide;
    using CommonUtils::WideToUtf8;
    using CommonUtils::FormatTime;
    using CommonUtils::FormatTimeWithCs;
    using CommonUtils::ParseTime;

    void UIRenderer::StartCoverLoader(ID3D11Device* device) {
        if (m_coverLoaderRunning.load()) return;
        m_coverLoaderRunning.store(true);
        m_coverLoaderThread = std::thread([this, device]() {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            while (m_coverLoaderRunning.load()) {
                bool loadAlbum = false;
                bool loadArtist = false;
                AlbumInfo albumToLoad;
                ArtistInfo artistToLoad;
                {
                    std::unique_lock<std::mutex> lock(m_coverMutex);
                    m_coverCv.wait(lock, [this] { return !m_coverLoadQueue.empty() || !m_artistCoverLoadQueue.empty() || !m_coverLoaderRunning.load(); });
                    if (!m_coverLoaderRunning.load()) break;

                    if (!m_coverLoadQueue.empty()) {
                        albumToLoad = m_coverLoadQueue.back();
                        m_coverLoadQueue.pop_back();
                        loadAlbum = true;
                    }
                    else if (!m_artistCoverLoadQueue.empty()) {
                        artistToLoad = m_artistCoverLoadQueue.back();
                        m_artistCoverLoadQueue.pop_back();
                        loadArtist = true;
                    }
                }

                if (loadAlbum) {
                    ID3D11ShaderResourceView* srv = nullptr;
                    if (!albumToLoad.coverTrackPath.empty()) {
                        std::string actualPath = albumToLoad.coverTrackPath;
                        size_t cuePos = actualPath.find("?cue_start=");
                        if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                        auto rawBytes = MetadataReader::ExtractAlbumArt(actualPath);
                        if (!rawBytes.empty() && device) {
                            srv = AlbumArtLoader::CreateTextureFromMemory(device, rawBytes, 256);
                        }
                    }
                    std::lock_guard<std::mutex> lock(m_coverMutex);
                    auto existing = m_albumCovers.find(albumToLoad.albumName);
                    if (existing != m_albumCovers.end() && existing->second) {
                        m_deferredReleaseSRVs.push_back(existing->second);
                    }
                    m_albumCovers[albumToLoad.albumName] = srv;
                    m_albumCoverLru.push_back(albumToLoad.albumName);
                    while (m_albumCoverLru.size() > MAX_CACHED_GRID_COVERS) {
                        std::string evictKey = m_albumCoverLru.front();
                        m_albumCoverLru.pop_front();
                        auto evIt = m_albumCovers.find(evictKey);
                        if (evIt != m_albumCovers.end()) {
                            if (evIt->second) m_deferredReleaseSRVs.push_back(evIt->second);
                            m_albumCovers.erase(evIt);
                            m_pendingCovers.erase(evictKey);
                        }
                    }
                }
                else if (loadArtist) {
                    ID3D11ShaderResourceView* srv = nullptr;
                    if (!artistToLoad.coverTrackPath.empty()) {
                        std::string actualPath = artistToLoad.coverTrackPath;
                        size_t cuePos = actualPath.find("?cue_start=");
                        if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                        auto rawBytes = MetadataReader::ExtractAlbumArt(actualPath);
                        if (!rawBytes.empty() && device) {
                            srv = AlbumArtLoader::CreateTextureFromMemory(device, rawBytes, 256);
                        }
                    }
                    std::lock_guard<std::mutex> lock(m_coverMutex);
                    auto existing = m_artistCovers.find(artistToLoad.artistName);
                    if (existing != m_artistCovers.end() && existing->second) {
                        m_deferredReleaseSRVs.push_back(existing->second);
                    }
                    m_artistCovers[artistToLoad.artistName] = srv;
                    m_artistCoverLru.push_back(artistToLoad.artistName);
                    while (m_artistCoverLru.size() > MAX_CACHED_GRID_COVERS) {
                        std::string evictKey = m_artistCoverLru.front();
                        m_artistCoverLru.pop_front();
                        auto evIt = m_artistCovers.find(evictKey);
                        if (evIt != m_artistCovers.end()) {
                            if (evIt->second) m_deferredReleaseSRVs.push_back(evIt->second);
                            m_artistCovers.erase(evIt);
                            m_pendingArtistCovers.erase(evictKey);
                        }
                    }
                }
            }
            CoUninitialize();
            });
    }

    void UIRenderer::StopCoverLoader() {
        m_coverLoaderRunning.store(false);
        m_coverCv.notify_all();
        if (m_coverLoaderThread.joinable()) {
            m_coverLoaderThread.join();
        }
        for (auto* srv : m_deferredReleaseSRVs) {
            if (srv) srv->Release();
        }
        m_deferredReleaseSRVs.clear();
        for (auto& pair : m_albumCovers) {
            if (pair.second) pair.second->Release();
        }
        m_albumCovers.clear();
        m_albumCoverLru.clear();
        for (auto& pair : m_artistCovers) {
            if (pair.second) pair.second->Release();
        }
        m_artistCovers.clear();
        m_artistCoverLru.clear();

        for (auto& pair : m_playlistCovers) { if (pair.second) pair.second->Release(); }
        m_playlistCovers.clear();
        for (auto& pair : m_folderCovers) { if (pair.second) pair.second->Release(); }
        m_folderCovers.clear();
    }

    void UIRenderer::LoadRadioPresets() {
        std::string presetDir = ConfigManager::GetAppDataDirectory() + "\\assets\\presets";
        std::filesystem::create_directories(CommonUtils::Utf8ToWide(presetDir));
        std::string presetFile = presetDir + "\\radios.json";
        std::wstring wPresetFile = CommonUtils::Utf8ToWide(presetFile);

        if (!std::filesystem::exists(wPresetFile)) {
            nlohmann::json j = nlohmann::json::array({
                {{"category", "Malaysia [MY]"}, {"name", "988 FM - Chinese Hits & News [MY]"}, {"artist", "988 Radio"}, {"url", "https://playerservices.streamtheworld.com/api/livestream-redirect/988_FMAAC.aac"}},
                {{"category", "Malaysia [MY]"}, {"name", "RTM Ai FM - National Chinese Radio [MY]"}, {"artist", "RTM Malaysia"}, {"url", "https://playerservices.streamtheworld.com/api/livestream-redirect/AI_FMAAC.aac"}},
                {{"category", "Singapore [SG]"}, {"name", "YES 933 - Top Mandarin Pop Hits [SG]"}, {"artist", "Mediacorp"}, {"url", "https://playerservices.streamtheworld.com/api/livestream-redirect/YES933AAC.aac"}},
                {{"category", "Lofi & Chill"}, {"name", "SomaFM Groove Salad - Ambient Chillhop [US]"}, {"artist", "SomaFM"}, {"url", "http://ice1.somafm.com/groovesalad-128-mp3"}},
                {{"category", "Lofi & Chill"}, {"name", "Nightwave Plaza - 24/7 Vaporwave Synth [US]"}, {"artist", "Plaza Radio"}, {"url", "https://radio.plaza.one/mp3"}},
                {{"category", "Classical & Jazz"}, {"name", "Classic FM - UK Symphony & Classical [UK]"}, {"artist", "Global Media"}, {"url", "http://media-ice.musicradio.com/ClassicFMMP3"}},
                {{"category", "Pop & Rock"}, {"name", "Capital FM - UK's No.1 Hit Music Station [UK]"}, {"artist", "Global Media"}, {"url", "http://media-ice.musicradio.com/CapitalMP3"}}
                });
            std::ofstream out(wPresetFile);
            out << j.dump(4);
            out.close();
        }

        m_globalRadioPresets.clear();
        try {
            std::ifstream in(wPresetFile);
            if (in.is_open()) {
                nlohmann::json j;
                in >> j;
                for (const auto& item : j) {
                    Constants::RadioPreset p;
                    p.category = item.value("category", "Unknown");
                    p.name = item.value("name", "Unknown Station");
                    p.artist = item.value("artist", "Unknown Artist");
                    p.url = item.value("url", "");
                    if (!p.url.empty()) {
                        m_globalRadioPresets.push_back(p);
                    }
                }
            }
        }
        catch (...) {}
    }

    void UIRenderer::Initialize(LibraryDatabase* db, ID3D11Device* device, AudioEngine* engine, FFmpegDecoder* decoder) {
        if (!m_hOverlayMapFile) {
            m_hOverlayMapFile = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(IronlimOverlaySharedData), L"Local\\IronlimMusicOverlay_v1");
            if (m_hOverlayMapFile) {
                m_pOverlaySharedData = static_cast<IronlimOverlaySharedData*>(MapViewOfFile(m_hOverlayMapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(IronlimOverlaySharedData)));
                if (m_pOverlaySharedData) {
                    std::memset(m_pOverlaySharedData, 0, sizeof(IronlimOverlaySharedData));
                    m_pOverlaySharedData->magic = 0x49524F4E;
                    m_pOverlaySharedData->version = 1;
                }
            }
        }

        LoadRadioPresets();

        m_db = db;
        if (db) {
            m_playlists = db->GetAllPlaylists();
        }

        if (device) {
            m_appLogoTexture = AlbumArtLoader::CreateTextureFromResourceIcon(device, 107, 40);
            StartCoverLoader(device);  
        }

        float initDpiScale = 1.0f;
        HWND mainHwnd = FindWindowW(Constants::MAIN_WINDOW_CLASS, nullptr);
        if (mainHwnd) {
            UINT dpi = GetDpiForWindow(mainHwnd);
            if (dpi > 0) initDpiScale = static_cast<float>(dpi) / 96.0f;
        }
        ApplyDpiScale(initDpiScale);
        ImGuiStyle& style = ImGui::GetStyle();

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = Constants::Theme::BgPage();
        colors[ImGuiCol_ChildBg] = Constants::Theme::BgCard();
        colors[ImGuiCol_PopupBg] = Constants::Theme::BgCard();
        colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.03f, 0.03f, 0.04f, 0.68f);
        colors[ImGuiCol_Border] = Constants::Theme::Hairline();
        colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        colors[ImGuiCol_FrameBg] = Constants::Theme::BgRaised();
        colors[ImGuiCol_FrameBgHovered] = Constants::Theme::BgHover();
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.204f, 0.204f, 0.216f, 1.0f);
        colors[ImGuiCol_TitleBg] = Constants::Theme::BgDeepest();
        colors[ImGuiCol_TitleBgActive] = Constants::Theme::BgCard();
        colors[ImGuiCol_TitleBgCollapsed] = Constants::Theme::BgDeepest();
        colors[ImGuiCol_MenuBarBg] = Constants::Theme::BgDeepest();
        colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.929f, 0.929f, 0.929f, 0.14f);
        colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.929f, 0.929f, 0.929f, 0.24f);
        colors[ImGuiCol_ScrollbarGrabActive] = Constants::Theme::Accent();
        colors[ImGuiCol_CheckMark] = Constants::Theme::Accent();
        colors[ImGuiCol_SliderGrab] = Constants::Theme::Accent();
        colors[ImGuiCol_SliderGrabActive] = Constants::Theme::AccentHover();
        colors[ImGuiCol_Button] = Constants::Theme::BgRaised();
        colors[ImGuiCol_ButtonHovered] = Constants::Theme::BgHover();
        colors[ImGuiCol_ButtonActive] = ImVec4(0.204f, 0.204f, 0.216f, 1.0f);
        colors[ImGuiCol_Header] = Constants::Theme::BgRaised();
        colors[ImGuiCol_HeaderHovered] = Constants::Theme::BgHover();
        colors[ImGuiCol_HeaderActive] = Constants::Theme::AccentSoft(0.22f);
        colors[ImGuiCol_Separator] = Constants::Theme::Hairline();
        colors[ImGuiCol_SeparatorHovered] = Constants::Theme::HairlineStrong();
        colors[ImGuiCol_SeparatorActive] = Constants::Theme::Accent();
        colors[ImGuiCol_Tab] = Constants::Theme::BgCard();
        colors[ImGuiCol_TabHovered] = Constants::Theme::BgHover();
        colors[ImGuiCol_TabActive] = Constants::Theme::BgRaised();
        colors[ImGuiCol_TabUnfocused] = Constants::Theme::BgCard();
        colors[ImGuiCol_TabUnfocusedActive] = Constants::Theme::BgRaised();
        colors[ImGuiCol_PlotHistogram] = Constants::Theme::Accent();
        colors[ImGuiCol_PlotHistogramHovered] = Constants::Theme::AccentHover();
        colors[ImGuiCol_ResizeGrip] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        colors[ImGuiCol_ResizeGripHovered] = Constants::Theme::HairlineStrong();
        colors[ImGuiCol_ResizeGripActive] = Constants::Theme::Accent();
        colors[ImGuiCol_Text] = Constants::Theme::TextPrimary();
        colors[ImGuiCol_TextDisabled] = Constants::Theme::TextMuted();
        colors[ImGuiCol_TextSelectedBg] = Constants::Theme::AccentSoft(0.28f);
        colors[ImGuiCol_NavHighlight] = Constants::Theme::Accent();
        colors[ImGuiCol_TableHeaderBg] = Constants::Theme::BgDeepest();
        colors[ImGuiCol_TableBorderStrong] = Constants::Theme::Hairline();
        colors[ImGuiCol_TableBorderLight] = ImVec4(0.929f, 0.929f, 0.929f, 0.05f);
        colors[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        colors[ImGuiCol_TableRowBgAlt] = ImVec4(0.929f, 0.929f, 0.929f, 0.02f);

        AppConfig cfg;
        if (ConfigManager::Load(cfg)) {
            m_availableLanguages = Loc::GetAvailableLanguages();
            engine->SetMasterVolume(cfg.masterVolume);
            engine->SetStereoWidth(cfg.stereoWidth);
            engine->SetAutoLoudness(cfg.autoLoudness);
            m_volumeBoostEnabled = cfg.volumeBoostEnabled;
            engine->SetBassBoostEnabled(cfg.bassBoostEnabled);
            engine->SetBassBoostLevel(cfg.bassBoostLevel);
            engine->SetSubDirectEnabled(cfg.subDirectEnabled);
            engine->SetSubDirectLevel(cfg.subDirectLevel);
            engine->SetMonoBassEnabled(cfg.monoBassEnabled);
            engine->SetDeMudEnabled(cfg.deMudEnabled);
            engine->SetPunchBoosterEnabled(cfg.punchBoosterEnabled);
            engine->SetPunchAmount(cfg.punchAmount);
            engine->SetBassExciterEnabled(cfg.bassExciterEnabled);
            engine->SetBassExciterAmount(cfg.bassExciterAmount);
            engine->SetAirBandEnabled(cfg.airBandEnabled);
            m_outputMode = cfg.outputMode;
            m_channelMode = cfg.channelMode;
            m_replayGainEnabled = cfg.replayGainEnabled;
            engine->SetOutputMode(m_outputMode);
            engine->SetChannelMode(m_channelMode);
            engine->SetReplayGainEnabled(m_replayGainEnabled);
            engine->SetFadeEnabled(cfg.fadeEnabled);
            engine->SetFadeInDuration(cfg.fadeInSeconds);
            engine->SetFadeOutDuration(cfg.fadeOutSeconds);
            decoder->SetPlaybackSpeed(cfg.playbackSpeed);
            decoder->SetPitchShiftEnabled(cfg.pitchShift);
            m_playMode = static_cast<PlayMode>(cfg.playMode);
            m_showLyrics = cfg.showLyrics;
            m_showDesktopLyrics = cfg.showDesktopLyrics;
            m_desktopLyricsBgAlpha = cfg.desktopLyricsBgAlpha;
            m_desktopLyricsFontSize = cfg.desktopLyricsFontSize;
            m_desktopLyricsColorTheme = cfg.desktopLyricsColorTheme;
            m_desktopLyricsShowNext = cfg.desktopLyricsShowNext;
            m_desktopLyricsClickThrough = cfg.desktopLyricsClickThrough;
            m_desktopLyricsHideOnFullscreen = cfg.desktopLyricsHideOnFullscreen;

            DesktopLyrics::Instance().Initialize(GetModuleHandle(nullptr));
            DesktopLyrics::Instance().SetVisualConfig(m_desktopLyricsBgAlpha, m_desktopLyricsFontSize, m_desktopLyricsColorTheme, m_desktopLyricsShowNext, m_desktopLyricsClickThrough);
            DesktopLyrics::Instance().SetVisible(m_showDesktopLyrics);
            m_showVisualizer = cfg.showVisualizer;
            m_showEqualizer = cfg.showDsp;
            m_activePlaylistTab = cfg.activeTab;
            m_libraryViewMode = static_cast<LibraryViewMode>(cfg.libraryViewMode);
            m_selectedAlbum.albumName = cfg.selectedAlbumName;
            m_selectedArtist.artistName = cfg.selectedArtistName;
            m_selectedFolderId = cfg.selectedFolderId;
            m_selectedPlaylistId = cfg.selectedPlaylistId;
            m_tabSortModes = cfg.tabSortModes;
            m_playbackTabId = cfg.playbackTabId;
            m_playbackViewMode = static_cast<LibraryViewMode>(cfg.playbackViewMode);
            m_playbackAlbumName = cfg.playbackAlbumName;
            m_playbackArtistName = cfg.playbackArtistName;
            m_currentEqPreset = cfg.eqPreset;
            m_crossfadeEnabled = cfg.crossfadeEnabled;
            m_crossfadeSeconds = cfg.crossfadeSeconds;
            m_enableToastNotification = cfg.enableToastNotification;
            m_webRemoteEnabled = cfg.webRemoteEnabled;
            m_webRemotePort = (cfg.webRemotePort >= 1024 && cfg.webRemotePort <= 65535) ? cfg.webRemotePort : 8080;
            strncpy_s(m_webRemoteToken, cfg.webRemoteToken.c_str(), sizeof(m_webRemoteToken) - 1);
            m_webAllowShutdown = cfg.webAllowShutdown;
            m_visBarCount = cfg.visBarCount;
            m_visColorTheme = cfg.visColorTheme;
            m_visEnablePeaks = cfg.visEnablePeaks;
            m_visEnableShake = cfg.visEnableShake;
            m_visEnableWindowShake = cfg.visEnableWindowShake;
            m_visEnableFlash = cfg.visEnableFlash;
            m_visEnableParticles = cfg.visEnableParticles;
            m_visEnableGlitch = cfg.visEnableGlitch;
            m_visMousePhysics = cfg.visMousePhysics;
            m_visAutoColorCycle = cfg.visAutoColorCycle;
            m_fsFlashEnabled = cfg.fsFlashEnabled;
            m_fsFlashTheme = cfg.fsFlashTheme;
            m_fsFlashMaxBrightness = cfg.fsFlashMaxBrightness;
            m_fsFlashAutoColorCycle = cfg.fsFlashAutoColorCycle;
            if (!cfg.audioDeviceId.empty()) {
                engine->SetPlaybackDevice(cfg.audioDeviceId);
            }

            for (int i = 0; i < 10; ++i) {
                engine->SetEQBand(i, cfg.eqBands[i]);
            }

            m_playQueue.clear();
            for (const auto& qPath : cfg.playQueue) {
                m_playQueue.push_back(MetadataReader::Read(qPath));
            }

            m_activePlaylistTab = cfg.activeTab;
            if (db) {
                if (m_activePlaylistTab == TabAllTracks) m_trackList = db->GetAllTracks();
                else if (m_activePlaylistTab == TabFavorites) m_trackList = db->GetFavoriteTracks();
                else if (m_activePlaylistTab == TabHistory) m_trackList = db->GetHistoryTracks(100);
                else if (m_activePlaylistTab == TabQueue) m_trackList = m_playQueue;
                else if (m_activePlaylistTab == TabRecent) m_trackList = db->GetRecentlyAddedTracks(100);
                else if (m_activePlaylistTab == -8) {
                    m_artistList = db->GetArtists();
                    if (m_libraryViewMode == LibraryViewMode::ArtistDetail && !m_selectedArtist.artistName.empty()) {
                        m_trackList = db->GetTracksByArtist(m_selectedArtist.artistName);
                        for (const auto& artist : m_artistList) {
                            if (artist.artistName == m_selectedArtist.artistName) {
                                m_selectedArtist = artist;
                                break;
                            }
                        }
                    }
                    else {
                        m_libraryViewMode = LibraryViewMode::ArtistGrid;
                    }
                }
                else if (m_activePlaylistTab == -7) {
                    m_albumList = db->GetAlbums();
                    if (m_libraryViewMode == LibraryViewMode::AlbumDetail && !m_selectedAlbum.albumName.empty()) {
                        m_trackList = db->GetTracksByAlbum(m_selectedAlbum.albumName);
                        for (const auto& album : m_albumList) {
                            if (album.albumName == m_selectedAlbum.albumName) {
                                m_selectedAlbum = album;
                                break;
                            }
                        }
                    }
                    else {
                        m_libraryViewMode = LibraryViewMode::AlbumGrid;
                    }
                }
                else if (m_activePlaylistTab == -9) {
                    m_libraryViewMode = m_lastFolderViewMode;
                    m_trackList.clear();
                }
                else if (m_activePlaylistTab == -10) {
                    m_libraryViewMode = m_lastPlaylistViewMode;
                    m_trackList.clear();
                }
                else if (m_activePlaylistTab <= TabMonitoredFolderBase) {
                    std::string targetPath = "";
                    bool incSub = false;
                    for (const auto& f : cfg.monitoredFolders) {
                        if (f.id == m_activePlaylistTab) {
                            targetPath = f.path;
                            incSub = f.includeSubfolders;
                            break;
                        }
                    }
                    if (!targetPath.empty()) {
                        auto allTracks = db->GetAllTracks();
                        std::vector<TrackMetadata> filtered;
                        for (const auto& t : allTracks) {
                            if (IsTrackInFolder(t.filepath, targetPath, incSub)) {
                                filtered.push_back(t);
                            }
                        }
                        m_trackList = filtered;
                    }
                }
                else m_trackList = db->GetPlaylistTracks(m_activePlaylistTab);
            }

            m_abLoopEnabled = false;
            m_loopPointA = 0.0;
            m_loopPointB = 0.0;
            m_bookmarksMap = cfg.bookmarks;

            m_dlMediaType = cfg.dlMediaType;
            m_dlFormat = cfg.dlFormat;
            m_dlQuality = cfg.dlQuality;
            m_dlEmbedCover = cfg.dlEmbedCover;
            m_dlEmbedMetadata = cfg.dlEmbedMetadata;
            m_dlEmbedSubtitles = cfg.dlEmbedSubtitles;
            m_dlSavePath = cfg.dlSavePath;

            m_historyFilterMode = cfg.historyFilterMode;
            m_seekerStyle = cfg.seekerStyle;
            m_dvrFormatIdx = cfg.dvrFormatIdx;
            m_dvrQualityIdx = cfg.dvrQualityIdx;
            m_customTimerMinutes = cfg.customTimerMinutes;
            m_timerAction = cfg.timerAction;
            m_timerFadeOut = cfg.timerFadeOut;
            m_timerStopAfterTrack = cfg.timerStopAfterTrack;
            m_lastAlbumViewMode = static_cast<LibraryViewMode>(cfg.lastAlbumViewMode);
            m_lastArtistViewMode = static_cast<LibraryViewMode>(cfg.lastArtistViewMode);
            m_lastFolderViewMode = static_cast<LibraryViewMode>(cfg.lastFolderViewMode);
            m_lastPlaylistViewMode = static_cast<LibraryViewMode>(cfg.lastPlaylistViewMode);

            if (m_dlSavePath.empty()) {
                char docsPath[MAX_PATH];
                if (SHGetFolderPathA(nullptr, CSIDL_MYMUSIC, nullptr, 0, docsPath) == S_OK) {
                    m_dlSavePath = docsPath;
                }
            }

            m_monitoredFolders = cfg.monitoredFolders;
            m_customRadioStreams = cfg.customRadioStreams;
            StartFolderWatcher(db);

            std::string toolsDir = ConfigManager::GetToolsDirectory();
            std::error_code ec;
            m_hasYtdlp = std::filesystem::exists(CommonUtils::Utf8ToWide(toolsDir + "\\yt-dlp.exe"), ec);
            m_hasFfmpeg = std::filesystem::exists(CommonUtils::Utf8ToWide(toolsDir + "\\ffmpeg.exe"), ec);
            m_hasDemucs = std::filesystem::exists(CommonUtils::Utf8ToWide(toolsDir + "\\Kim_Vocal_2.onnx"), ec);

            if (m_webRemoteEnabled) {
                m_webController.Start(&m_webCommandQueue, engine, decoder, this, db, m_webRemotePort, m_webRemoteToken, m_webAllowShutdown);
            }

            if (!cfg.lastFilePath.empty()) {
                m_currentPlayingFilePath = cfg.lastFilePath;

                bool isNet = (cfg.lastFilePath.rfind("http://", 0) == 0 || cfg.lastFilePath.rfind("https://", 0) == 0 ||
                    cfg.lastFilePath.rfind("rtsp://", 0) == 0 || cfg.lastFilePath.rfind("rtmp://", 0) == 0);
                bool isTrueRadio = isNet;

                {
                    std::lock_guard<std::mutex> lock(m_trackStateMutex);
                    if (isNet) {
                        m_currentPlayingTrack.filepath = cfg.lastFilePath;
                        m_currentPlayingTrack.title = cfg.lastTitle.empty() ? Loc::Get("UI_ONLINE_STREAM") : cfg.lastTitle;
                        m_currentPlayingTrack.artist = cfg.lastArtist.empty() ? Loc::Get("UI_ONLINE_ARTIST") : cfg.lastArtist;
                        m_currentPlayingTrack.album = cfg.lastAlbum.empty() ? Constants::ALBUM_WEB_STREAM : cfg.lastAlbum;
                        m_currentPlayingTrack.durationSeconds = 0;
                    }
                    else {
                        m_currentPlayingTrack = MetadataReader::Read(cfg.lastFilePath);
                        if (db) {
                            auto all = db->GetAllTracks();
                            for (const auto& t : all) {
                                if (t.filepath == cfg.lastFilePath) {
                                    m_currentPlayingTrack = t;
                                    break;
                                }
                            }
                        }
                    }
                }

                if (db) {
                    if (m_playbackTabId == TabAllTracks) m_playbackList = db->GetAllTracks();
                    else if (m_playbackTabId == TabFavorites) m_playbackList = db->GetFavoriteTracks();
                    else if (m_playbackTabId == TabHistory) m_playbackList = db->GetHistoryTracks(100);
                    else if (m_playbackTabId == TabQueue) m_playbackList = m_playQueue;
                    else if (m_playbackTabId == TabRecent) m_playbackList = db->GetRecentlyAddedTracks(100);
                    else if (m_playbackTabId == TabHiRes) m_playbackList = db->GetHiResTracks();
                    else if (m_playbackTabId == -8) {
                        if (m_playbackViewMode == LibraryViewMode::ArtistDetail) {
                            m_playbackList = db->GetTracksByArtist(m_playbackArtistName);
                        }
                    }
                    else if (m_playbackTabId == -7) {
                        if (m_playbackViewMode == LibraryViewMode::AlbumDetail) {
                            m_playbackList = db->GetTracksByAlbum(m_playbackAlbumName);
                        }
                    }
                    else if (m_playbackTabId <= TabMonitoredFolderBase) {
                        std::string targetPath = "";
                        bool incSub = false;
                        for (const auto& f : cfg.monitoredFolders) {
                            if (f.id == m_playbackTabId) {
                                targetPath = f.path;
                                incSub = f.includeSubfolders;
                                break;
                            }
                        }
                        if (!targetPath.empty()) {
                            auto allTracks = db->GetAllTracks();
                            std::vector<TrackMetadata> filtered;
                            for (const auto& t : allTracks) {
                                if (IsTrackInFolder(t.filepath, targetPath, incSub)) filtered.push_back(t);
                            }
                            m_playbackList = filtered;
                        }
                    }
                    else if (m_playbackTabId > 0) {
                        m_playbackList = db->GetPlaylistTracks(m_playbackTabId);
                    }
                }

                int currentSort = GetCurrentSortMode();
                if (currentSort != 4 && !m_playbackList.empty()) {
                    auto toLower = [](const std::string& s) {
                        return CommonUtils::ToLowerUtf8(s);
                        };
                    if (currentSort == 0) {
                        std::stable_sort(m_playbackList.begin(), m_playbackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                            return toLower(a.title) < toLower(b.title);
                            });
                    }
                    else if (currentSort == 1) {
                        std::stable_sort(m_playbackList.begin(), m_playbackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                            std::string aArt = toLower(a.artist), bArt = toLower(b.artist);
                            if (aArt == bArt) return toLower(a.title) < toLower(b.title);
                            return aArt < bArt;
                            });
                    }
                    else if (currentSort == 2) {
                        std::stable_sort(m_playbackList.begin(), m_playbackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                            std::string aAlb = toLower(a.album), bAlb = toLower(b.album);
                            if (aAlb == bAlb) return toLower(a.title) < toLower(b.title);
                            return aAlb < bAlb;
                            });
                    }
                    else if (currentSort == 3) {
                        std::stable_sort(m_playbackList.begin(), m_playbackList.end(), [](const TrackMetadata& a, const TrackMetadata& b) {
                            return a.durationSeconds > b.durationSeconds;
                            });
                    }
                }

                m_playbackIndex = -1;
                for (size_t i = 0; i < m_playbackList.size(); ++i) {
                    if (m_playbackList[i].filepath == cfg.lastFilePath) {
                        m_playbackIndex = static_cast<int>(i);
                        break;
                    }
                }

                if (m_playbackIndex == -1 && db) {
                    auto allTracks = db->GetAllTracks();
                    for (size_t i = 0; i < allTracks.size(); ++i) {
                        if (allTracks[i].filepath == cfg.lastFilePath) {
                            m_playbackList = allTracks;
                            m_playbackIndex = static_cast<int>(i);
                            m_playbackTabId = TabAllTracks;
                            m_playbackViewMode = LibraryViewMode::Tracks;
                            break;
                        }
                    }
                }

                if (m_playbackList.empty()) {
                    m_playbackList.push_back(m_currentPlayingTrack);
                    m_playbackIndex = 0;
                    m_playbackTabId = TabAllTracks;
                    m_playbackViewMode = LibraryViewMode::Tracks;
                }

                m_selectedTrackIndex = -1;
                for (size_t i = 0; i < m_trackList.size(); ++i) {
                    if (m_trackList[i].filepath == cfg.lastFilePath) {
                        m_selectedTrackIndex = static_cast<int>(i);
                        break;
                    }
                }

                if (isTrueRadio) {
                    engine->EnableLiveStreamRecorder(true);
                    engine->ClearLiveStreamRecordBuffer();

                    if (m_streamConnectThread.joinable()) {
                        m_streamConnectThread.join();
                    }
                    std::string streamUrl = cfg.lastFilePath;
                    m_streamConnectThread = std::thread([this, streamUrl, engine, decoder]() {
                        std::string playableUrl = m_cloudDownloader.ResolveStreamUrl(streamUrl);
                        if (!playableUrl.empty() && decoder->OpenFile(playableUrl)) {
                            engine->SetSampleRate(decoder->GetSampleRate());
                            decoder->SetOutputSampleRate(engine->GetSampleRate());
                            decoder->StartDecoding(&engine->GetRingBuffer(), 0.0);
                            engine->Start();
                        }
                        });
                }
                else if (!isNet) {
                    if (decoder->OpenFile(cfg.lastFilePath)) {
                        if (cfg.lastPosition > 0.0) {
                            decoder->Seek(cfg.lastPosition);
                        }
                        auto artData = MetadataReader::ExtractAlbumArt(cfg.lastFilePath);
                        if (!artData.empty() && device) {
                            m_albumArtTexture = AlbumArtLoader::CreateTextureFromMemory(device, artData);
                            m_targetDominantColor = AlbumArtLoader::ExtractDominantColor(artData);
                            m_currentDominantColor = m_targetDominantColor;
                        }
                        auto parsedLyrics = LyricsParser::ParseLrcFile(cfg.lastFilePath);
                        {
                            std::lock_guard<std::mutex> lock(m_trackStateMutex);
                            m_lyrics = std::move(parsedLyrics);
                        }
                        m_waveformGen.GenerateAsync(cfg.lastFilePath, Constants::WAVEFORM_POINTS);
                    }

                    double initDur = (decoder->GetDurationInSeconds() > 0.0) ? decoder->GetDurationInSeconds() : static_cast<double>(m_currentPlayingTrack.durationSeconds);
                    engine->UpdatePlaybackTiming(
                        cfg.lastPosition,
                        initDur,
                        m_abLoopEnabled,
                        m_loopPointA,
                        m_loopPointB
                    );
                }
            }
        }
    }

    void UIRenderer::SaveConfig(AudioEngine* engine, FFmpegDecoder* decoder) {
        AppConfig cfg;
        cfg.language = Loc::GetCurrentLanguage();
        if (!m_currentPlayingFilePath.empty()) {
            cfg.lastFilePath = m_currentPlayingFilePath;
            cfg.lastTitle = m_currentPlayingTrack.title;
            cfg.lastArtist = m_currentPlayingTrack.artist;
            cfg.lastAlbum = m_currentPlayingTrack.album;
            cfg.lastDuration = (decoder->GetDurationInSeconds() > 0.0) ? decoder->GetDurationInSeconds() : static_cast<double>(m_currentPlayingTrack.durationSeconds);
            cfg.lastPosition = decoder->GetCurrentPositionInSeconds();
        }
        for (const auto& qTrack : m_playQueue) {
            cfg.playQueue.push_back(qTrack.filepath);
        }
        cfg.masterVolume = engine->GetMasterVolume();
        cfg.playMode = static_cast<int>(m_playMode);
        cfg.showLyrics = m_showLyrics;
        cfg.showDesktopLyrics = m_showDesktopLyrics;
        cfg.desktopLyricsBgAlpha = m_desktopLyricsBgAlpha;
        cfg.desktopLyricsFontSize = m_desktopLyricsFontSize;
        cfg.desktopLyricsColorTheme = m_desktopLyricsColorTheme;
        cfg.desktopLyricsShowNext = m_desktopLyricsShowNext;
        cfg.desktopLyricsClickThrough = m_desktopLyricsClickThrough;
        cfg.desktopLyricsHideOnFullscreen = m_desktopLyricsHideOnFullscreen;
        cfg.showVisualizer = m_showVisualizer;
        cfg.showDsp = m_showEqualizer;
        cfg.activeTab = m_activePlaylistTab;
        cfg.libraryViewMode = static_cast<int>(m_libraryViewMode);
        cfg.selectedAlbumName = m_selectedAlbum.albumName;
        cfg.selectedArtistName = m_selectedArtist.artistName;
        cfg.selectedFolderId = m_selectedFolderId;
        cfg.selectedPlaylistId = m_selectedPlaylistId;
        cfg.tabSortModes = m_tabSortModes;
        cfg.playbackTabId = m_playbackTabId;
        cfg.playbackViewMode = static_cast<int>(m_playbackViewMode);
        cfg.playbackAlbumName = m_playbackAlbumName;
        cfg.playbackArtistName = m_playbackArtistName;
        cfg.stereoWidth = engine->GetStereoWidth();
        cfg.channelMode = m_channelMode;
        cfg.playbackSpeed = decoder->GetPlaybackSpeed();
        cfg.pitchShift = decoder->GetPitchShiftEnabled();
        cfg.autoLoudness = engine->GetAutoLoudness();
        cfg.volumeBoostEnabled = m_volumeBoostEnabled;
        cfg.bassBoostEnabled = engine->GetBassBoostEnabled();
        cfg.bassBoostLevel = engine->GetBassBoostLevel();
        cfg.subDirectEnabled = engine->GetSubDirectEnabled();
        cfg.subDirectLevel = engine->GetSubDirectLevel();
        cfg.monoBassEnabled = engine->GetMonoBassEnabled();
        cfg.deMudEnabled = engine->GetDeMudEnabled();
        cfg.punchBoosterEnabled = engine->GetPunchBoosterEnabled();
        cfg.punchAmount = engine->GetPunchAmount();
        cfg.bassExciterEnabled = engine->GetBassExciterEnabled();
        cfg.bassExciterAmount = engine->GetBassExciterAmount();
        cfg.airBandEnabled = engine->GetAirBandEnabled();
        cfg.outputMode = m_outputMode;
        cfg.replayGainEnabled = m_replayGainEnabled;
        cfg.fadeEnabled = engine->GetFadeEnabled();
        cfg.fadeInSeconds = engine->GetFadeInDuration();
        cfg.fadeOutSeconds = engine->GetFadeOutDuration();
        cfg.eqPreset = m_currentEqPreset;
        cfg.crossfadeEnabled = m_crossfadeEnabled;
        cfg.crossfadeSeconds = m_crossfadeSeconds;
        cfg.enableToastNotification = m_enableToastNotification;
        cfg.webRemoteEnabled = m_webRemoteEnabled;
        cfg.webRemotePort = m_webRemotePort;
        cfg.webRemoteToken = m_webRemoteToken;
        cfg.webAllowShutdown = m_webAllowShutdown;
        cfg.audioDeviceId = engine->GetCurrentDeviceId();
        cfg.visBarCount = m_visBarCount;
        cfg.visColorTheme = m_visColorTheme;
        cfg.visEnablePeaks = m_visEnablePeaks;
        cfg.visEnableShake = m_visEnableShake;
        cfg.visEnableWindowShake = m_visEnableWindowShake;
        cfg.visEnableFlash = m_visEnableFlash;
        cfg.visEnableParticles = m_visEnableParticles;
        cfg.visEnableGlitch = m_visEnableGlitch;
        cfg.visMousePhysics = m_visMousePhysics;
        cfg.visAutoColorCycle = m_visAutoColorCycle;
        cfg.fsFlashEnabled = m_fsFlashEnabled;
        cfg.fsFlashTheme = m_fsFlashTheme;
        cfg.fsFlashMaxBrightness = m_fsFlashMaxBrightness;
        cfg.fsFlashAutoColorCycle = m_fsFlashAutoColorCycle;

        for (int i = 0; i < 10; ++i) {
            cfg.eqBands[i] = engine->GetEQBand(i);
        }

        cfg.abLoopEnabled = m_abLoopEnabled;
        cfg.loopPointA = m_loopPointA;
        cfg.loopPointB = m_loopPointB;
        cfg.bookmarks = m_bookmarksMap;

        cfg.dlMediaType = m_dlMediaType;
        cfg.dlFormat = m_dlFormat;
        cfg.dlQuality = m_dlQuality;
        cfg.dlEmbedCover = m_dlEmbedCover;
        cfg.dlEmbedMetadata = m_dlEmbedMetadata;
        cfg.dlEmbedSubtitles = m_dlEmbedSubtitles;
        cfg.dlSavePath = m_dlSavePath;

        cfg.historyFilterMode = m_historyFilterMode;
        cfg.seekerStyle = m_seekerStyle;
        cfg.dvrFormatIdx = m_dvrFormatIdx;
        cfg.dvrQualityIdx = m_dvrQualityIdx;
        cfg.customTimerMinutes = m_customTimerMinutes;
        cfg.timerAction = m_timerAction;
        cfg.timerFadeOut = m_timerFadeOut;
        cfg.timerStopAfterTrack = m_timerStopAfterTrack;
        cfg.lastAlbumViewMode = static_cast<int>(m_lastAlbumViewMode);
        cfg.lastArtistViewMode = static_cast<int>(m_lastArtistViewMode);
        cfg.lastFolderViewMode = static_cast<int>(m_lastFolderViewMode);
        cfg.lastPlaylistViewMode = static_cast<int>(m_lastPlaylistViewMode);

        cfg.monitoredFolders = m_monitoredFolders;
        cfg.customRadioStreams = m_customRadioStreams;

        ConfigManager::Save(cfg);
    }

    std::string UIRenderer::GetCurrentSortKey() const {
        if (m_libraryViewMode == LibraryViewMode::AlbumDetail) return "Album_" + m_selectedAlbum.albumName;
        if (m_libraryViewMode == LibraryViewMode::ArtistDetail) return "Artist_" + m_selectedArtist.artistName;
        if (m_activePlaylistTab > 0) return "Playlist_" + std::to_string(m_activePlaylistTab);
        if (m_activePlaylistTab <= TabMonitoredFolderBase) return "Folder_" + std::to_string(m_activePlaylistTab);
        return "Tab_" + std::to_string(m_activePlaylistTab);
    }

    int UIRenderer::GetCurrentSortMode() const {
        if (m_activePlaylistTab == TabRecent || m_activePlaylistTab == TabHistory || m_activePlaylistTab == TabQueue) return 4;
        std::string key = GetCurrentSortKey();
        auto it = m_tabSortModes.find(key);
        if (it != m_tabSortModes.end()) return it->second;
        return 4;    
    }

    void UIRenderer::SetCurrentSortMode(int mode) {
        m_tabSortModes[GetCurrentSortKey()] = mode;
    }

    std::string UIRenderer::GetCurrentTrackSignature() const {
        if (!m_currentPlayingFilePath.empty()) {
            const auto& t = m_currentPlayingTrack;
            try {
                std::filesystem::path p(Utf8ToWide(t.filepath));
                std::string stem = CommonUtils::ToLowerUtf8(WideToUtf8(p.stem().wstring()));
                return stem + "___" + std::to_string(t.durationSeconds);
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[UIRenderer::GetCurrentTrackSignature] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[UIRenderer::GetCurrentTrackSignature] Unknown exception occurred.\n");
            }
            return t.title + "___" + std::to_string(t.durationSeconds);
        }
        return "";
    }

    void UIRenderer::ApplyLibrarySort() {
        int currentSort = GetCurrentSortMode();
        if (m_trackList.empty() || currentSort == 4) return;

        std::string curPlayingPath = m_currentPlayingFilePath;

        auto toLower = [](const std::string& s) {
            return CommonUtils::ToLowerUtf8(s);
            };

        if (currentSort == 0) {
            std::stable_sort(m_trackList.begin(), m_trackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                return toLower(a.title) < toLower(b.title);
                });
        }
        else if (currentSort == 1) {
            std::stable_sort(m_trackList.begin(), m_trackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                std::string aArt = toLower(a.artist), bArt = toLower(b.artist);
                if (aArt == bArt) return toLower(a.title) < toLower(b.title);
                return aArt < bArt;
                });
        }
        else if (currentSort == 2) {
            std::stable_sort(m_trackList.begin(), m_trackList.end(), [&toLower](const TrackMetadata& a, const TrackMetadata& b) {
                std::string aAlb = toLower(a.album), bAlb = toLower(b.album);
                if (aAlb == bAlb) return toLower(a.title) < toLower(b.title);
                return aAlb < bAlb;
                });
        }
        else if (currentSort == 3) {
            std::stable_sort(m_trackList.begin(), m_trackList.end(), [](const TrackMetadata& a, const TrackMetadata& b) {
                return a.durationSeconds > b.durationSeconds;
                });
        }

        m_selectedTrackIndex = -1;
        m_selectedTrackIndices.clear();
        m_selectionAnchorIndex = -1;

        if (!curPlayingPath.empty()) {
            for (size_t j = 0; j < m_trackList.size(); ++j) {
                if (m_trackList[j].filepath == curPlayingPath) {
                    m_selectedTrackIndex = static_cast<int>(j);
                    break;
                }
            }
        }

        bool isSamePlaybackContext = (m_activePlaylistTab == m_playbackTabId) && (m_libraryViewMode == m_playbackViewMode);
        if (m_libraryViewMode == LibraryViewMode::AlbumDetail) {
            isSamePlaybackContext = isSamePlaybackContext && (m_selectedAlbum.albumName == m_playbackAlbumName);
        }
        else if (m_libraryViewMode == LibraryViewMode::ArtistDetail) {
            isSamePlaybackContext = isSamePlaybackContext && (m_selectedArtist.artistName == m_playbackArtistName);
        }
        if (isSamePlaybackContext && m_activePlaylistTab != TabQueue && !m_trackList.empty()) {
            m_playbackList = m_trackList;
            m_playbackIndex = -1;
            for (size_t j = 0; j < m_playbackList.size(); ++j) {
                if (m_playbackList[j].filepath == curPlayingPath) {
                    m_playbackIndex = static_cast<int>(j);
                    break;
                }
            }
        }
    }

    void UIRenderer::Shutdown() {
        if (m_pOverlaySharedData) {
            m_pOverlaySharedData->playState = 0;
            m_pOverlaySharedData->lastUpdateTick = 0;
            UnmapViewOfFile(m_pOverlaySharedData);
            m_pOverlaySharedData = nullptr;
        }
        if (m_hOverlayMapFile) {
            CloseHandle(m_hOverlayMapFile);
            m_hOverlayMapFile = nullptr;
        }
        DesktopLyrics::Instance().Shutdown();
        m_webController.Stop();
        m_fileCheckStop.store(true, std::memory_order_release);
        if (m_fileCheckThread.joinable()) {
            m_fileCheckThread.join();
        }
        StopFolderWatcher();
        if (m_scanThread.joinable()) {
            m_scanThread.join();
        }
        if (m_converterThread.joinable()) {
            m_converterThread.join();
        }
        m_aiSepCancelFlag.store(true);
        {
            std::lock_guard<std::mutex> lock(m_aiSepMutex);
            if (m_aiSepProcessHandle) {
                TerminateProcess(static_cast<HANDLE>(m_aiSepProcessHandle), 0);
            }
        }
        if (m_aiSepThread.joinable()) {
            m_aiSepThread.join();
        }
        if (m_streamConnectThread.joinable()) {
            m_streamConnectThread.join();
        }
        if (m_dvrExportThread.joinable()) {
            m_dvrExportThread.join();
        }
        StopCoverLoader();
        for (auto& res : m_uiSearchResults) {
            if (res.textureSRV) {
                static_cast<ID3D11ShaderResourceView*>(res.textureSRV)->Release();
                res.textureSRV = nullptr;
            }
        }
        m_uiSearchResults.clear();
        if (m_dlProbeThumbSRV) {
            m_dlProbeThumbSRV->Release();
            m_dlProbeThumbSRV = nullptr;
        }
        AlbumArtLoader::ReleaseTexture(m_albumArtTexture);
        AlbumArtLoader::ReleaseTexture(m_appLogoTexture);
        m_waveformGen.Cancel();
    }

    void UIRenderer::StartPlaybackFromUI(int index, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device) {
        if (m_trackList.empty() || index < 0 || index >= static_cast<int>(m_trackList.size())) return;

        if (m_activePlaylistTab == TabQueue) {
            if (index < static_cast<int>(m_playQueue.size())) {
                TrackMetadata queueTrack = m_playQueue[index];
                m_playQueue.erase(m_playQueue.begin() + index);
                m_needsLibraryRefresh.store(true, std::memory_order_release);
                SaveConfig(engine, decoder);
                PlayTrackDirect(queueTrack, engine, decoder, device, 0.0);
                return;
            }
        }

        m_playbackList = m_trackList;
        m_playbackIndex = index;
        m_playbackTabId = m_activePlaylistTab;
        m_playbackViewMode = m_libraryViewMode;
        m_playbackAlbumName = (m_libraryViewMode == LibraryViewMode::AlbumDetail) ? m_selectedAlbum.albumName : "";
        m_playbackArtistName = (m_libraryViewMode == LibraryViewMode::ArtistDetail) ? m_selectedArtist.artistName : "";

        m_shuffleHistory.clear();
        m_shuffleHistory.push_back(index);
        m_shuffleHistoryPos = 0;

        PlayTrackByIndex(index, engine, decoder, device, 0.0);
    }

    void UIRenderer::PlayTrackDirect(const TrackMetadata& track, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, double startPosition) {
        try {
            if (m_streamConnectThread.joinable()) {
                m_streamConnectThread.join();
            }
            if (!m_isAutoTrackChange && engine) {
                engine->CancelCrossfade();
            }

            bool isNetwork = (track.filepath.rfind("http", 0) == 0);
            bool isLive = isNetwork;

            bool isDifferentTrack = (!m_currentPlayingFilePath.empty() && m_currentPlayingFilePath != track.filepath);
            if (isDifferentTrack) {
                m_abLoopEnabled = false;
                m_loopPointA = 0.0;
                m_loopPointB = 0.0;
                m_isLoopSeeking = false;
            }
            engine->Stop();
            decoder->StopDecoding();
            decoder->SetInitialPositionAndDuration(startPosition, static_cast<double>(track.durationSeconds));

            {
                std::lock_guard<std::mutex> lock(m_trackStateMutex);
                m_currentPlayingFilePath = track.filepath;
                m_currentPlayingTrack = track;
            }
            m_playerCardMarqueeTimer = 0.0f;
            m_lastActiveLyricIdx = -1;
            m_lyricsManualScrollOffset = 0.0f;
            m_lastActiveLyricIdxFull = -1;
            m_lyricsManualScrollOffsetFull = 0.0f;

            engine->EnableLiveStreamRecorder(isLive);
            engine->ClearLiveStreamRecordBuffer();

            if (isLive) {
                m_isStreamBuffering.store(true, std::memory_order_release);
                AlbumArtLoader::ReleaseTexture(m_albumArtTexture);
                m_targetDominantColor = ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
                {
                    std::lock_guard<std::mutex> lock(m_trackStateMutex);
                    m_lyrics.clear();
                }
                m_waveformGen.Cancel();

                if (m_streamConnectThread.joinable()) {
                    m_streamConnectThread.join();
                }
                std::string streamUrl = track.filepath;
                m_streamConnectThread = std::thread([this, streamUrl, engine, decoder]() {
                    std::string playableUrl = m_cloudDownloader.ResolveStreamUrl(streamUrl);
                    if (!playableUrl.empty() && decoder->OpenFile(playableUrl)) {
                        engine->SetSampleRate(decoder->GetSampleRate());
                        decoder->SetOutputSampleRate(engine->GetSampleRate());
                        decoder->StartDecoding(&engine->GetRingBuffer(), 0.0);
                        engine->Start();
                    }
                    else {
                        engine->Stop();
                        decoder->StopDecoding();
                    }
                    m_isStreamBuffering.store(false, std::memory_order_release);
                    });
                return;
            }

            if (!decoder->OpenFile(track.filepath)) {
                engine->Stop();
                decoder->StopDecoding();
                m_waveformGen.Cancel();

                if (m_playbackIndex >= 0 && m_playbackIndex < static_cast<int>(m_playbackList.size())) {
                    m_playbackList[m_playbackIndex].status = 2;
                    m_playbackList[m_playbackIndex].errorMsg = Loc::Get("UI_ERR_NETWORK_STREAM");
                }
                m_toastMessage = Loc::Get("UI_ERR_NETWORK_STREAM");
                m_toastTimer = 3.5f;
                return;
            }

            if (decoder->GetDurationInSeconds() <= 0.0 && track.durationSeconds > 0) {
                decoder->SetInitialPositionAndDuration(startPosition, static_cast<double>(track.durationSeconds));
            }
            m_crossfadeTriggered = false;
            engine->SetCurrentTrackReplayGain(track.replayGainDb);
            engine->SetSampleRate(decoder->GetSampleRate());
            decoder->SetOutputSampleRate(engine->GetSampleRate());
            decoder->StartDecoding(&engine->GetRingBuffer(), startPosition);
            engine->Start();

            auto isVideoFormat = [](const std::string& path) -> bool {
                std::string actualPath = path;
                size_t cuePos = actualPath.find("?cue_start=");
                if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                size_t dot = actualPath.find_last_of('.');
                if (dot == std::string::npos) return false;
                std::string ext = actualPath.substr(dot);
                for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return ext == ".mp4" || ext == ".mkv" || ext == ".avi" || ext == ".mov" ||
                    ext == ".flv" || ext == ".wmv" || ext == ".webm" || ext == ".m4v" || ext == ".ts";
                };

            if (isVideoFormat(track.filepath)) {
                m_videoNoticeTimer = 4.5f;
            }

            AlbumArtLoader::ReleaseTexture(m_albumArtTexture);

            if (isLive) {
                m_targetDominantColor = ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
                {
                    std::lock_guard<std::mutex> lock(m_trackStateMutex);
                    m_lyrics.clear();
                }
                m_waveformGen.Cancel();
            }
            else {
                auto artData = MetadataReader::ExtractAlbumArt(track.filepath);
                if (!artData.empty() && device) {
                    m_albumArtTexture = AlbumArtLoader::CreateTextureFromMemory(device, artData);
                    m_targetDominantColor = AlbumArtLoader::ExtractDominantColor(artData);
                }
                else {
                    m_targetDominantColor = ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
                }

                auto parsedLyrics = LyricsParser::ParseLrcFile(track.filepath);
                {
                    std::lock_guard<std::mutex> lock(m_trackStateMutex);
                    m_lyrics = std::move(parsedLyrics);
                }

                std::vector<float> cachedWave;
                float cachedBpm = 0.0f;
                bool hasCachedWave = false;
                if (m_db && m_db->GetTrackWaveformAndBpm(track.filepath, cachedWave, cachedBpm)) {
                    if (cachedWave.size() == Constants::WAVEFORM_POINTS) {
                        m_waveformGen.SetPrecomputedData(cachedWave, cachedBpm);
                        m_lastWaveformCachedPath = track.filepath;
                        hasCachedWave = true;
                    }
                }

                if (!hasCachedWave) {
                    m_waveformGen.GenerateAsync(track.filepath, Constants::WAVEFORM_POINTS);
                }
            }
}
catch (const std::exception& e) {
    {
        std::lock_guard<std::mutex> lock(m_trackStateMutex);
        m_currentPlayingTrack.status = 2;
        m_currentPlayingTrack.errorMsg = e.what();
    }
    m_toastMessage = std::string("Playback Error: ") + e.what();
    m_toastTimer = 4.0f;
    OutputDebugStringA((std::string("[UIRenderer::PlayTrackDirect] Exception: ") + e.what() + "\n").c_str());
}
catch (...) {
    {
        std::lock_guard<std::mutex> lock(m_trackStateMutex);
        m_currentPlayingTrack.status = 2;
        m_currentPlayingTrack.errorMsg = "Unknown fatal error during playback";
    }
    m_toastMessage = "Playback Error: Unknown fatal error";
    m_toastTimer = 4.0f;
    OutputDebugStringA("[UIRenderer::PlayTrackDirect] Unknown exception occurred.\n");
}
    }

    void UIRenderer::PlayTrackByIndex(int index, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, double startPosition) {
        if (m_playbackList.empty() || index < 0 || index >= static_cast<int>(m_playbackList.size())) {
            return;
        }

        m_playbackIndex = index;
        TrackMetadata track = m_playbackList[index];
        PlayTrackDirect(track, engine, decoder, device, startPosition);
    }

    int UIRenderer::GetNextTrackIndex() const {
        if (m_playbackList.empty()) return -1;
        int total = static_cast<int>(m_playbackList.size());
        if (m_playbackIndex < 0) return 0;

        if (m_playMode == PlayMode::Shuffle) {
            if (total == 1) return 0;

            if (m_shuffleHistoryPos >= 0 && m_shuffleHistoryPos + 1 < static_cast<int>(m_shuffleHistory.size())) {
                int candidate = m_shuffleHistory[m_shuffleHistoryPos + 1];
                if (candidate >= 0 && candidate < total) {
                    return candidate;
                }
            }

            std::unordered_set<int> recentlyPlayed;
            int lookback = (std::min)(total - 1, static_cast<int>(m_shuffleHistory.size()));
            for (int i = static_cast<int>(m_shuffleHistory.size()) - lookback; i < static_cast<int>(m_shuffleHistory.size()); ++i) {
                if (i >= 0) recentlyPlayed.insert(m_shuffleHistory[i]);
            }
            recentlyPlayed.insert(m_playbackIndex);

            std::vector<int> candidates;
            for (int i = 0; i < total; ++i) {
                if (recentlyPlayed.find(i) == recentlyPlayed.end()) {
                    candidates.push_back(i);
                }
            }

            if (candidates.empty()) {
                for (int i = 0; i < total; ++i) {
                    if (i != m_playbackIndex) candidates.push_back(i);
                }
            }

            std::uniform_int_distribution<int> dist(0, static_cast<int>(candidates.size()) - 1);
            return candidates[dist(const_cast<std::mt19937&>(m_rng))];
        }
        int curIdx = m_playbackIndex;
        if (curIdx < 0 || curIdx >= total || m_playbackList[curIdx].filepath != m_currentPlayingFilePath) {
            for (int i = 0; i < total; ++i) {
                if (m_playbackList[i].filepath == m_currentPlayingFilePath) {
                    curIdx = i;
                    break;
                }
            }
        }

        if (m_playMode == PlayMode::RepeatOne) {
            return (curIdx >= 0 && curIdx < total) ? curIdx : 0;
        }
        if (m_playMode == PlayMode::Sequential) {
            if (curIdx >= 0 && curIdx + 1 < total) {
                return curIdx + 1;
            }
            return -1;
        }
        return (curIdx >= 0) ? ((curIdx + 1) % total) : 0;
    }

    void UIRenderer::PlayNext(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, bool isAutoNext) {
        m_isAutoTrackChange = isAutoNext;

        if (!m_playQueue.empty()) {
            TrackMetadata queueTrack = m_playQueue.front();
            m_playQueue.erase(m_playQueue.begin());
            if (m_activePlaylistTab == TabQueue) {
                m_needsLibraryRefresh.store(true, std::memory_order_release);
            }
            SaveConfig(engine, decoder);
            PlayTrackDirect(queueTrack, engine, decoder, device);
            return;
        }

        if (m_playMode == PlayMode::RepeatOne && isAutoNext && !m_currentPlayingFilePath.empty()) {
            PlayTrackDirect(m_currentPlayingTrack, engine, decoder, device, 0.0);
            return;
        }

        if (m_playbackList.empty()) {
            engine->Stop();
            decoder->StopDecoding();
            return;
        }

        int next = GetNextTrackIndex();
        if (next != -1) {
            if (m_playMode == PlayMode::Shuffle) {
                if (m_shuffleHistory.empty() && m_playbackIndex >= 0) {
                    m_shuffleHistory.push_back(m_playbackIndex);
                    m_shuffleHistoryPos = 0;
                }
                if (m_shuffleHistoryPos >= 0 && m_shuffleHistoryPos + 1 < static_cast<int>(m_shuffleHistory.size()) && m_shuffleHistory[m_shuffleHistoryPos + 1] == next) {
                    m_shuffleHistoryPos++;
                }
                else {
                    if (m_shuffleHistoryPos >= 0 && m_shuffleHistoryPos + 1 < static_cast<int>(m_shuffleHistory.size())) {
                        m_shuffleHistory.erase(m_shuffleHistory.begin() + m_shuffleHistoryPos + 1, m_shuffleHistory.end());
                    }
                    m_shuffleHistory.push_back(next);
                    m_shuffleHistoryPos = static_cast<int>(m_shuffleHistory.size()) - 1;
                }
            }
            PlayTrackByIndex(next, engine, decoder, device);
        }
        else {
            engine->Stop();
            decoder->StopDecoding();
        }
    }

    void UIRenderer::PlayPrevious(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device) {
        if (m_playbackList.empty()) return;
        int total = static_cast<int>(m_playbackList.size());
        if (m_playbackIndex < 0) {
            PlayTrackByIndex(0, engine, decoder, device, 0.0);
            return;
        }

        if (m_playMode == PlayMode::Shuffle) {
            if (m_shuffleHistoryPos > 0 && m_shuffleHistoryPos < static_cast<int>(m_shuffleHistory.size())) {
                m_shuffleHistoryPos--;
                int prevIdx = m_shuffleHistory[m_shuffleHistoryPos];
                if (prevIdx >= 0 && prevIdx < total) {
                    PlayTrackByIndex(prevIdx, engine, decoder, device);
                    return;
                }
            }
        }

        int curIdx = m_playbackIndex;
        if (curIdx < 0 || curIdx >= total || m_playbackList[curIdx].filepath != m_currentPlayingFilePath) {
            for (int i = 0; i < total; ++i) {
                if (m_playbackList[i].filepath == m_currentPlayingFilePath) {
                    curIdx = i;
                    break;
                }
            }
        }
        if (curIdx < 0) curIdx = 0;

        int prev = (curIdx - 1 + total) % total;
        PlayTrackByIndex(prev, engine, decoder, device);
    }

    void UIRenderer::TogglePlayPause(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device) {
        if (!engine || !decoder) return;

        bool isPlaying = (engine->GetState() == EngineState::Playing);
        if (isPlaying) {
            engine->Pause();
        }
        else {
            if (engine->GetState() == EngineState::Paused) {
                engine->Start();
            }
            else if (!m_currentPlayingFilePath.empty()) {
                bool isNet = (m_currentPlayingFilePath.rfind("http://", 0) == 0 || m_currentPlayingFilePath.rfind("https://", 0) == 0 ||
                    m_currentPlayingFilePath.rfind("rtsp://", 0) == 0 || m_currentPlayingFilePath.rfind("rtmp://", 0) == 0);
                if (isNet) {
                    PlayTrackDirect(m_currentPlayingTrack, engine, decoder, device, 0.0);
                    return;
                }
                double curPos = decoder->GetCurrentPositionInSeconds();
                if (decoder->GetDurationInSeconds() <= 0.0) {
                    decoder->OpenFile(m_currentPlayingFilePath);
                }
                engine->SetSampleRate(decoder->GetSampleRate());
                decoder->SetOutputSampleRate(engine->GetSampleRate());
                decoder->StartDecoding(&engine->GetRingBuffer(), curPos);
                engine->Start();
            }
            else if (!m_trackList.empty()) {
                int idx = (m_selectedTrackIndex >= 0 && m_selectedTrackIndex < static_cast<int>(m_trackList.size())) ? m_selectedTrackIndex : 0;
                StartPlaybackFromUI(idx, engine, decoder, device);
            }
        }
    }

    void UIRenderer::HandleAutoNext(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device) {
        if (m_playbackList.empty() && m_playQueue.empty()) return;

        bool isCurrentLive = (decoder->GetDurationInSeconds() <= 0.0 && !m_currentPlayingFilePath.empty() && (m_currentPlayingFilePath.rfind("http://", 0) == 0 || m_currentPlayingFilePath.rfind("https://", 0) == 0 || m_currentPlayingFilePath.rfind("rtsp://", 0) == 0 || m_currentPlayingFilePath.rfind("rtmp://", 0) == 0));
        if (isCurrentLive) return;

        if (m_abLoopEnabled && m_loopPointB > m_loopPointA + 0.1) {
            double cur = decoder->GetCurrentPositionInSeconds();
            if ((cur >= m_loopPointB || cur < m_loopPointA - 0.25) && !m_isLoopSeeking) {
                m_isLoopSeeking = true;
                decoder->Seek(m_loopPointA);
                return;
            }
            if (cur >= m_loopPointA && cur < m_loopPointB - 0.05) {
                m_isLoopSeeking = false;
            }
        }

        if (m_crossfadeEnabled && m_crossfadeSeconds > 0.5f && !m_abLoopEnabled) {
            double cur = decoder->GetCurrentPositionInSeconds();
            double dur = decoder->GetDurationInSeconds();
            if (dur > (m_crossfadeSeconds + 1.0) && cur >= (dur - m_crossfadeSeconds) && !m_crossfadeTriggered && engine->GetState() == EngineState::Playing) {
                m_crossfadeTriggered = true;

                if (!m_playQueue.empty()) {
                    TrackMetadata queueTrack = m_playQueue.front();
                    m_playQueue.erase(m_playQueue.begin());
                    if (m_activePlaylistTab == TabQueue) {
                        m_needsLibraryRefresh.store(true, std::memory_order_release);
                    }
                    SaveConfig(engine, decoder);

                    uint32_t oldRate = decoder->GetOutputSampleRate();
                    auto tailFrames = decoder->ExtractRemainingFrames(static_cast<double>(m_crossfadeSeconds));

                    m_isAutoTrackChange = true;
                    PlayTrackDirect(queueTrack, engine, decoder, device, 0.0);

                    uint32_t newRate = engine->GetSampleRate();
                    if (oldRate > 0 && newRate > 0 && oldRate != newRate && !tailFrames.empty()) {
                        double ratio = static_cast<double>(oldRate) / static_cast<double>(newRate);
                        size_t newCount = static_cast<size_t>(tailFrames.size() / ratio);
                        std::vector<Frame> resampledTail(newCount);
                        for (size_t i = 0; i < newCount; ++i) {
                            double srcIdx = i * ratio;
                            size_t idx0 = static_cast<size_t>(srcIdx);
                            size_t idx1 = (std::min)(idx0 + 1, tailFrames.size() - 1);
                            float frac = static_cast<float>(srcIdx - idx0);
                            resampledTail[i].left = tailFrames[idx0].left * (1.0f - frac) + tailFrames[idx1].left * frac;
                            resampledTail[i].right = tailFrames[idx0].right * (1.0f - frac) + tailFrames[idx1].right * frac;
                        }
                        tailFrames = std::move(resampledTail);
                    }
                    engine->BeginCrossfade(tailFrames, m_crossfadeSeconds);
                    return;
                }

                int next = GetNextTrackIndex();
                if (next != -1) {
                    if (m_playMode == PlayMode::Shuffle) {
                        if (m_shuffleHistory.empty() && m_playbackIndex >= 0) {
                            m_shuffleHistory.push_back(m_playbackIndex);
                            m_shuffleHistoryPos = 0;
                        }
                        m_shuffleHistory.push_back(next);
                        m_shuffleHistoryPos = static_cast<int>(m_shuffleHistory.size()) - 1;
                    }
                    uint32_t oldRate = decoder->GetOutputSampleRate();
                    auto tailFrames = decoder->ExtractRemainingFrames(static_cast<double>(m_crossfadeSeconds));

                    m_isAutoTrackChange = true;
                    PlayTrackByIndex(next, engine, decoder, device, 0.0);

                    uint32_t newRate = engine->GetSampleRate();
                    if (oldRate > 0 && newRate > 0 && oldRate != newRate && !tailFrames.empty()) {
                        double ratio = static_cast<double>(oldRate) / static_cast<double>(newRate);
                        size_t newCount = static_cast<size_t>(tailFrames.size() / ratio);
                        std::vector<Frame> resampledTail(newCount);
                        for (size_t i = 0; i < newCount; ++i) {
                            double srcIdx = i * ratio;
                            size_t idx0 = static_cast<size_t>(srcIdx);
                            size_t idx1 = (std::min)(idx0 + 1, tailFrames.size() - 1);
                            float frac = static_cast<float>(srcIdx - idx0);
                            resampledTail[i].left = tailFrames[idx0].left * (1.0f - frac) + tailFrames[idx1].left * frac;
                            resampledTail[i].right = tailFrames[idx0].right * (1.0f - frac) + tailFrames[idx1].right * frac;
                        }
                        tailFrames = std::move(resampledTail);
                    }
                    engine->BeginCrossfade(tailFrames, m_crossfadeSeconds);
                    return;
                }
            }
            if (cur < (dur - m_crossfadeSeconds - 1.0)) {
                m_crossfadeTriggered = false;
            }
        }

        if (decoder->IsFinished() && engine->GetState() == EngineState::Playing) {
            if (m_timerEnabled && m_timerStopAfterTrack) {
                m_timerEnabled = false;
                m_timerRemainingSeconds = 0.0f;
                engine->SetMasterVolume(m_preTimerVolume);

                if (m_timerAction == 0) {
                    engine->Stop();
                    decoder->StopDecoding();
                }
                else if (m_timerAction == 1) {
                    PostQuitMessage(0);
                }
                else if (m_timerAction == 2) {
                    engine->Stop();
                    decoder->StopDecoding();
                    CommonUtils::SleepComputer();
                }
                else if (m_timerAction == 3) {
                    engine->Stop();
                    decoder->StopDecoding();
                    CommonUtils::ShutdownComputer();
                }
                return;
            }

            PlayNext(engine, decoder, device, true);  
        }
    }

    void UIRenderer::ImportFiles(const std::vector<std::string>& files, LibraryDatabase* db) {
        if (!db || files.empty()) return;
        std::vector<TrackMetadata> tracks;
        for (const auto& f : files) {
            try {
                std::error_code ec;
                std::filesystem::path p(Utf8ToWide(f));
                if (std::filesystem::is_directory(p, ec) && !ec) {
                    auto dirTracks = MetadataReader::ScanDirectory(f);
                    tracks.insert(tracks.end(), dirTracks.begin(), dirTracks.end());
                }
                else if (MetadataReader::IsSupportedAudioFile(f)) {
                    tracks.push_back(MetadataReader::Read(f));
                }
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[UIRenderer::ImportFiles] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[UIRenderer::ImportFiles] Unknown exception occurred.\n");
            }
        }
        if (!tracks.empty()) {
            db->AddTracksBatch(tracks);
            m_needsLibraryRefresh.store(true, std::memory_order_release);
        }
    }

    bool UIRenderer::IsTrackInFolder(const std::string& trackPath, const std::string& folderPath, bool includeSubfolders) {
        if (folderPath.empty() || trackPath.empty()) return false;
        auto normalizeStr = [](std::string s) {
            size_t cuePos = s.find("?cue_start=");
            if (cuePos != std::string::npos) s = s.substr(0, cuePos);
            std::replace(s.begin(), s.end(), '/', '\\');
            while (s.length() > 3 && s.back() == '\\') s.pop_back();
            return CommonUtils::ToLowerUtf8(s);
            };

        std::string normTarget = normalizeStr(folderPath);
        if (!normTarget.empty() && normTarget.back() != '\\') normTarget += '\\';

        std::string normTrack = normalizeStr(trackPath);
        if (normTrack.rfind(normTarget, 0) != 0) return false;

        if (!includeSubfolders) {
            std::string rel = normTrack.substr(normTarget.length());
            if (rel.find('\\') != std::string::npos) return false;
        }
        return true;
    }

    void UIRenderer::StartAsyncDirectoryScan(const std::string& dirPath, LibraryDatabase* db, bool recursive) {
        if (m_isScanning.load(std::memory_order_relaxed)) return;
        if (m_scanThread.joinable()) m_scanThread.join();

        m_isScanning.store(true, std::memory_order_release);
        m_scanFoundCount.store(0, std::memory_order_relaxed);

        m_scanThread = std::thread([this, dirPath, db, recursive]() {
            try {
                std::vector<TrackMetadata> batch;
                std::error_code ec;
                std::filesystem::path rootPath(Utf8ToWide(dirPath));

                auto processEntry = [&](const std::filesystem::directory_entry& entry) {
                    std::error_code fileEc;
                    if (entry.is_regular_file(fileEc) && !fileEc) {
                        std::string p = WideToUtf8(entry.path().wstring());
                        std::string ext = CommonUtils::ToLowerUtf8(WideToUtf8(entry.path().extension().wstring()));

                        if (ext == ".cue") {
                            auto cueTracks = MetadataReader::ParseCueFile(p);
                            for (const auto& ct : cueTracks) {
                                batch.push_back(ct);
                                m_scanFoundCount.fetch_add(1, std::memory_order_relaxed);
                            }
                        }
                        else if (MetadataReader::IsSupportedAudioFile(p)) {
                            batch.push_back(MetadataReader::Read(p));
                            m_scanFoundCount.fetch_add(1, std::memory_order_relaxed);
                        }

                        if (batch.size() >= 50) {
                            db->AddTracksBatch(batch);
                            batch.clear();
                            m_needsLibraryRefresh.store(true, std::memory_order_release);
                        }
                    }
                    };

                if (recursive) {
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(rootPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                        if (ec) break;
                        processEntry(entry);
                    }
                }
                else {
                    for (const auto& entry : std::filesystem::directory_iterator(rootPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                        if (ec) break;
                        processEntry(entry);
                    }
                }

                if (!batch.empty()) {
                    db->AddTracksBatch(batch);
                }
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[UIRenderer::StartAsyncDirectoryScan] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[UIRenderer::StartAsyncDirectoryScan] Unknown exception occurred.\n");
            }
            m_isScanning.store(false, std::memory_order_release);
            m_needsLibraryRefresh.store(true, std::memory_order_release);
            });
    }

    void UIRenderer::ImportDirectory(const std::string& dirPath, LibraryDatabase* db, bool recursive) {
        StartAsyncDirectoryScan(dirPath, db, recursive);
    }

    static float CalculatePingPongOffset(float textWidth, float maxWidth, float elapsedTime, float speed = 45.0f) {
        float maxScroll = textWidth - maxWidth;
        if (maxScroll <= 0.0f) return 0.0f;

        float scrollDuration = maxScroll / speed;
        float pauseEnd = 0.8f;
        float pauseReturn = 0.3f;
        float totalPeriod = scrollDuration + pauseEnd + scrollDuration + pauseReturn;

        float t = fmodf(elapsedTime, totalPeriod);
        if (t < scrollDuration) {
            float p = t / scrollDuration;
            return maxScroll * p;
        }
        else if (t < scrollDuration + pauseEnd) {
            return maxScroll;
        }
        else if (t < scrollDuration + pauseEnd + scrollDuration) {
            float p = (t - (scrollDuration + pauseEnd)) / scrollDuration;
            return maxScroll * (1.0f - p);
        }
        else {
            return 0.0f;
        }
    }

    void UIRenderer::RenderMarqueeText(const char* text, ImVec4 color, float maxWidth, float speed) {
        if (!text || text[0] == '\0') return;

        float textWidth = ImGui::CalcTextSize(text).x;
        float lineHeight = ImGui::GetTextLineHeight();

        if (textWidth <= maxWidth) {
            ImGui::TextColored(color, "%s", text);
            return;
        }

        ImVec2 pos = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        float offset = CalculatePingPongOffset(textWidth, maxWidth, m_playerCardMarqueeTimer, speed);

        drawList->PushClipRect(pos, ImVec2(pos.x + maxWidth, pos.y + lineHeight + 2.0f), true);
        ImU32 uColor = ImGui::ColorConvertFloat4ToU32(color);
        drawList->AddText(ImVec2(pos.x - offset, pos.y), uColor, text);
        drawList->PopClipRect();

        ImGui::Dummy(ImVec2(maxWidth, lineHeight));
    }

    void UIRenderer::ApplyDpiScale(float dpiScale) {
        m_dpiScale = (std::clamp)(dpiScale, 0.75f, 3.0f);
        ImGuiStyle& style = ImGui::GetStyle();
        ImVec4 savedColors[ImGuiCol_COUNT];
        std::memcpy(savedColors, style.Colors, sizeof(savedColors));

        style = ImGuiStyle();
        ImGui::StyleColorsDark(&style);
        std::memcpy(style.Colors, savedColors, sizeof(savedColors));

        style.WindowRounding = 12.0f;
        style.ChildRounding = 12.0f;
        style.FrameRounding = 8.0f;
        style.PopupRounding = 12.0f;
        style.ScrollbarRounding = 8.0f;
        style.GrabRounding = 4.0f;
        style.TabRounding = 8.0f;

        style.WindowPadding = ImVec2(12.0f, 12.0f);
        style.FramePadding = ImVec2(12.0f, 6.0f);
        style.CellPadding = ImVec2(8.0f, 6.0f);
        style.ItemSpacing = ImVec2(8.0f, 8.0f);
        style.ItemInnerSpacing = ImVec2(8.0f, 4.0f);
        style.ScrollbarSize = 8.0f;

        if (std::abs(m_dpiScale - 1.0f) > 0.02f) {
            style.ScaleAllSizes(m_dpiScale);
        }

        style.WindowBorderSize = 1.0f;
        style.ChildBorderSize = 1.0f;
        style.PopupBorderSize = 1.0f;
        style.FrameBorderSize = 1.0f;
        style.TabBorderSize = 0.0f;
    }

    void UIRenderer::SwitchToMiniMode(HWND hwnd) {
        if (m_viewMode == ViewMode::Mini || !hwnd) return;
        GetWindowRect(hwnd, &m_normalWindowRect);
        m_viewMode = ViewMode::Mini;
        int miniW = static_cast<int>(std::round(340.0f * m_dpiScale));
        int miniH = static_cast<int>(std::round(210.0f * m_dpiScale));
        SetWindowPos(hwnd, HWND_TOPMOST, m_normalWindowRect.left, m_normalWindowRect.top, miniW, miniH, SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    }

    void UIRenderer::SwitchToNormalMode(HWND hwnd) {
        if (m_viewMode == ViewMode::Normal || !hwnd) return;
        m_viewMode = ViewMode::Normal;
        int w = m_normalWindowRect.right - m_normalWindowRect.left;
        int h = m_normalWindowRect.bottom - m_normalWindowRect.top;
        if (w < static_cast<int>(800.0f * m_dpiScale) || h < static_cast<int>(500.0f * m_dpiScale)) {
            w = static_cast<int>(1180.0f * m_dpiScale);
            h = static_cast<int>(820.0f * m_dpiScale);
        }
        SetWindowPos(hwnd, HWND_NOTOPMOST, m_normalWindowRect.left, m_normalWindowRect.top, w, h, SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    }

    void UIRenderer::SwitchToFullscreenMode(HWND hwnd) {
        if (m_viewMode == ViewMode::Fullscreen || !hwnd) return;
        if (m_viewMode == ViewMode::Normal) {
            GetWindowRect(hwnd, &m_normalWindowRect);
        }
        m_viewMode = ViewMode::Fullscreen;
        m_fullscreenMouseIdleTimer = 0.0f;
        m_fullscreenControlsAlpha = 1.0f;

        HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(hMon, &mi)) {
            SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_SHOWWINDOW | SWP_FRAMECHANGED);
        }
    }

    void UIRenderer::SwitchFromFullscreenMode(HWND hwnd) {
        if (m_viewMode != ViewMode::Fullscreen || !hwnd) return;
        m_viewMode = ViewMode::Normal;
        int w = m_normalWindowRect.right - m_normalWindowRect.left;
        int h = m_normalWindowRect.bottom - m_normalWindowRect.top;
        if (w < static_cast<int>(800.0f * m_dpiScale) || h < static_cast<int>(500.0f * m_dpiScale)) {
            w = static_cast<int>(1180.0f * m_dpiScale);
            h = static_cast<int>(820.0f * m_dpiScale);
        }
        SetWindowPos(hwnd, HWND_NOTOPMOST, m_normalWindowRect.left, m_normalWindowRect.top, w, h, SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    }

    void UIRenderer::StartAsyncFileCheck(const std::vector<TrackMetadata>& tracks) {
        uint64_t gen = m_fileCheckGen.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (m_fileCheckThread.joinable()) {
            m_fileCheckThread.join();
        }

        std::vector<std::string> paths;
        paths.reserve(tracks.size());
        for (const auto& t : tracks) {
            bool isNet = (t.filepath.rfind("http://", 0) == 0 || t.filepath.rfind("https://", 0) == 0 ||
                t.filepath.rfind("rtsp://", 0) == 0 || t.filepath.rfind("rtmp://", 0) == 0);
            if (!isNet && !t.filepath.empty()) {
                paths.push_back(t.filepath);
            }
        }

        m_fileCheckThread = std::thread([this, gen, paths = std::move(paths)]() {
            std::unordered_set<std::string> missing;
            for (const auto& fp : paths) {
                if (m_fileCheckStop.load(std::memory_order_relaxed) ||
                    m_fileCheckGen.load(std::memory_order_acquire) != gen) {
                    return;
                }
                std::string actualPath = fp;
                size_t cuePos = actualPath.find("?cue_start=");
                if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                std::wstring wPath = Utf8ToWide(actualPath);
                if (GetFileAttributesW(wPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    missing.insert(fp);
                }
            }

            if (!m_fileCheckStop.load(std::memory_order_relaxed) &&
                m_fileCheckGen.load(std::memory_order_acquire) == gen) {
                    {
                        std::lock_guard<std::mutex> lock(m_missingPathsMutex);
                        m_missingFilePaths = std::move(missing);
                    }
                    m_applyFileCheckResults.store(true, std::memory_order_release);
            }
            });
    }

    void UIRenderer::Update(AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device) {
        if (m_pendingClearAlbumArt.exchange(false, std::memory_order_acq_rel)) {
            AlbumArtLoader::ReleaseTexture(m_albumArtTexture);
        }

        {
            std::vector<ID3D11ShaderResourceView*> toRelease;
            {
                std::lock_guard<std::mutex> lock(m_coverMutex);
                if (!m_deferredReleaseSRVs.empty()) {
                    toRelease.swap(m_deferredReleaseSRVs);
                }
            }
            for (auto* srv : toRelease) {
                if (srv) srv->Release();
            }
        }

        if (m_applyFileCheckResults.exchange(false, std::memory_order_acq_rel)) {
            std::unordered_set<std::string> missingCopy;
            {
                std::lock_guard<std::mutex> lock(m_missingPathsMutex);
                missingCopy = m_missingFilePaths;
            }
            for (auto& t : m_trackList) {
                if (missingCopy.find(t.filepath) != missingCopy.end()) {
                    t.status = 1;
                    t.errorMsg = Loc::Get("UI_ERR_FILE_NOT_FOUND");
                }
                else if (t.status == 1) {
                    t.status = 0;
                    t.errorMsg.clear();
                }
            }
        }

        WebCommand cmd;
        while (m_webCommandQueue.TryDequeue(cmd)) {
            if (cmd.type == WebCommandType::TogglePlayPause) {
                TogglePlayPause(engine, decoder, device);
            }
            else if (cmd.type == WebCommandType::PlayNext) {
                PlayNext(engine, decoder, device);
            }
            else if (cmd.type == WebCommandType::PlayPrevious) {
                PlayPrevious(engine, decoder, device);
            }
            else if (cmd.type == WebCommandType::Stop) {
                if (engine) engine->Stop();
                if (decoder) decoder->StopDecoding();
            }
            else if (cmd.type == WebCommandType::Seek) {
                if (decoder && decoder->GetDurationInSeconds() > 0.0) {
                    if (engine) engine->CancelCrossfade();
                    m_crossfadeTriggered = false;
                    decoder->Seek(cmd.value);
                }
            }
            else if (cmd.type == WebCommandType::SetVolume) {
                if (engine) engine->SetMasterVolume(static_cast<float>(cmd.value));
            }
            else if (cmd.type == WebCommandType::PlayTrack) {
                if (m_db) {
                    auto allTracks = m_db->GetAllTracks();
                    for (const auto& t : allTracks) {
                        if (t.filepath == cmd.payload) {
                            m_playbackList = allTracks;
                            m_playbackTabId = TabAllTracks;
                            m_playbackViewMode = LibraryViewMode::Tracks;
                            for (size_t i = 0; i < m_playbackList.size(); ++i) {
                                if (m_playbackList[i].filepath == cmd.payload) {
                                    m_playbackIndex = static_cast<int>(i);
                                    break;
                                }
                            }
                            PlayTrackDirect(t, engine, decoder, device);
                            break;
                        }
                    }
                }
            }
            else if (cmd.type == WebCommandType::SetEQ) {
                if (engine) engine->SetEQBand(cmd.index, static_cast<float>(cmd.value));
                m_currentEqPreset = -1;
            }
            else if (cmd.type == WebCommandType::SetSpeed) {
                if (decoder) decoder->SetPlaybackSpeed(static_cast<float>(cmd.value));
            }
            else if (cmd.type == WebCommandType::CloudDownload) {
                strncpy_s(m_dlUrlInput, cmd.payload.c_str(), sizeof(m_dlUrlInput) - 1);
                m_cloudDownloader.StartDownload(cmd.payload, m_dlMediaType, m_dlFormat, m_dlQuality, m_dlEmbedCover, m_dlEmbedMetadata, m_dlEmbedSubtitles, m_dlSavePath);
                m_showCloudDownloader = true;
            }
            else if (cmd.type == WebCommandType::SetEQPreset) {
                if (engine && cmd.index >= 0 && cmd.index < 9) {
                    for (int i = 0; i < 10; ++i) {
                        engine->SetEQBand(i, Constants::EQ_PRESETS[cmd.index][i]);
                    }
                    m_currentEqPreset = cmd.index;
                }
            }
            else if (cmd.type == WebCommandType::TogglePlayMode) {
                int nextMode = (static_cast<int>(m_playMode) + 1) % 4;
                m_playMode = static_cast<PlayMode>(nextMode);
            }
            else if (cmd.type == WebCommandType::ToggleFavorite) {
                std::string fp;
                bool fav = false;
                {
                    std::lock_guard<std::mutex> lock(m_trackStateMutex);
                    m_currentPlayingTrack.isFavorite = !m_currentPlayingTrack.isFavorite;
                    fp = m_currentPlayingTrack.filepath;
                    fav = m_currentPlayingTrack.isFavorite;
                }
                if (m_db) {
                    m_db->SetTrackFavorite(fp, fav);
                    m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
            }
            else if (cmd.type == WebCommandType::Shutdown) {
                if (engine) engine->Stop();
                if (decoder) decoder->StopDecoding();
                CommonUtils::ShutdownComputer();
            }
        }

        if (m_needsLibraryRefresh.load(std::memory_order_acquire) && db) {
            if (m_activePlaylistTab == TabAllTracks) {
                m_trackList = db->GetAllTracks();
            }
            else if (m_activePlaylistTab == TabFavorites) {
                m_trackList = db->GetFavoriteTracks();
            }
            else if (m_activePlaylistTab == TabHistory) {
                m_trackList = db->GetHistoryTracks(100);
            }
            else if (m_activePlaylistTab == TabQueue) {
                m_trackList = m_playQueue;
            }
            else if (m_activePlaylistTab == TabRecent) {
                m_trackList = db->GetRecentlyAddedTracks(100);
            }
            else if (m_activePlaylistTab == -8) {
                if (m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                    m_trackList = db->GetTracksByArtist(m_selectedArtist.artistName);
                }
                else {
                    m_artistList = db->GetArtists();
                }
            }
            else if (m_activePlaylistTab == -7) {
                if (m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                    m_trackList = db->GetTracksByAlbum(m_selectedAlbum.albumName);
                }
                else {
                    m_albumList = db->GetAlbums();
                }
            }
            else if (m_activePlaylistTab == -9) {
                if (m_libraryViewMode == LibraryViewMode::FolderDetail && m_selectedFolderId != 0) {
                    std::string targetPath = "";
                    bool incSub = false;
                    {
                        std::lock_guard<std::mutex> lock(m_folderMutex);
                        for (const auto& f : m_monitoredFolders) {
                            if (f.id == m_selectedFolderId) { targetPath = f.path; incSub = f.includeSubfolders; break; }
                        }
                    }
                    auto allTracks = db->GetAllTracks();
                    std::vector<TrackMetadata> filtered;
                    for (const auto& t : allTracks) {
                        if (IsTrackInFolder(t.filepath, targetPath, incSub)) filtered.push_back(t);
                    }
                    m_trackList = filtered;
                }
                else {
                    m_libraryViewMode = LibraryViewMode::FolderGrid;
                    m_trackList.clear();
                }
            }
            else if (m_activePlaylistTab == -10) {
                if (m_libraryViewMode == LibraryViewMode::PlaylistDetail && m_selectedPlaylistId != 0) {
                    m_trackList = db->GetPlaylistTracks(m_selectedPlaylistId);
                }
                else {
                    m_libraryViewMode = LibraryViewMode::PlaylistGrid;
                    m_trackList.clear();
                }
            }
            else if (m_activePlaylistTab <= TabMonitoredFolderBase) {
                std::string targetPath = "";
                bool incSub = false;
                {
                    std::lock_guard<std::mutex> lock(m_folderMutex);
                    for (const auto& f : m_monitoredFolders) {
                        if (f.id == m_activePlaylistTab) {
                            targetPath = f.path;
                            incSub = f.includeSubfolders;
                            break;
                        }
                    }
                }

                auto allTracks = db->GetAllTracks();
                std::vector<TrackMetadata> filtered;
                for (const auto& t : allTracks) {
                    if (IsTrackInFolder(t.filepath, targetPath, incSub)) {
                        filtered.push_back(t);
                    }
                }
                m_trackList = filtered;
            }
            else {
                m_trackList = db->GetPlaylistTracks(m_activePlaylistTab);
            }
            m_playlists = db->GetAllPlaylists();

            m_selectedTrackIndex = -1;
            m_selectedTrackIndices.clear();
            m_selectionAnchorIndex = -1;
            if (!m_currentPlayingFilePath.empty()) {
                for (size_t j = 0; j < m_trackList.size(); ++j) {
                    if (m_trackList[j].filepath == m_currentPlayingFilePath) {
                        m_selectedTrackIndex = static_cast<int>(j);
                        break;
                    }
                }
            }

            for (auto& t : m_trackList) {
                t.status = 0;
                t.errorMsg.clear();
            }
            StartAsyncFileCheck(m_trackList);

            if (GetCurrentSortMode() != 4) {
                ApplyLibrarySort();
            }
            else {
                bool isSamePlaybackContext = (m_activePlaylistTab == m_playbackTabId) && (m_libraryViewMode == m_playbackViewMode);
                if (m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                    isSamePlaybackContext = isSamePlaybackContext && (m_selectedAlbum.albumName == m_playbackAlbumName);
                }
                else if (m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                    isSamePlaybackContext = isSamePlaybackContext && (m_selectedArtist.artistName == m_playbackArtistName);
                }
                if (isSamePlaybackContext && m_activePlaylistTab != TabQueue && !m_trackList.empty()) {
                    m_playbackList = m_trackList;
                    m_playbackIndex = -1;
                    for (size_t j = 0; j < m_playbackList.size(); ++j) {
                        if (m_playbackList[j].filepath == m_currentPlayingFilePath) {
                            m_playbackIndex = static_cast<int>(j);
                            break;
                        }
                    }
                }
            }

            m_needsLibraryRefresh.store(false, std::memory_order_release);
        }

        engine->SetPlaybackSpeed(decoder->GetPlaybackSpeed());
        engine->UpdatePlaybackTiming(
            decoder->GetCurrentPositionInSeconds(),
            decoder->GetDurationInSeconds(),
            m_abLoopEnabled,
            m_loopPointA,
            m_loopPointB
        );

        if (m_timerEnabled) {
            float dt = ImGui::GetIO().DeltaTime;
            m_timerRemainingSeconds -= dt;

            if (m_timerFadeOut && m_timerRemainingSeconds <= 30.0f && m_timerRemainingSeconds > 0.0f) {
                float fadeRatio = m_timerRemainingSeconds / 30.0f;
                engine->SetMasterVolume(m_preTimerVolume * fadeRatio);
            }

            if (m_timerRemainingSeconds <= 0.0f) {
                m_timerEnabled = false;
                m_timerRemainingSeconds = 0.0f;
                engine->SetMasterVolume(m_preTimerVolume);

                if (m_timerAction == 0) {
                    engine->Stop();
                    decoder->StopDecoding();
                }
                else if (m_timerAction == 1) {
                    PostQuitMessage(0);
                }
                else if (m_timerAction == 2) {
                    engine->Stop();
                    decoder->StopDecoding();
                    CommonUtils::SleepComputer();
                }
                else if (m_timerAction == 3) {
                    engine->Stop();
                    decoder->StopDecoding();
                    CommonUtils::ShutdownComputer();
                }
            }
        }

        if (!m_currentPlayingFilePath.empty() && m_lastHistoryRecordedPath != m_currentPlayingFilePath && engine->GetState() == EngineState::Playing && m_db) {
            m_db->AddToHistory(m_currentPlayingFilePath);
            m_lastHistoryRecordedPath = m_currentPlayingFilePath;
        }

        if (db && !m_currentPlayingFilePath.empty() && m_lastWaveformCachedPath != m_currentPlayingFilePath) {
            if (m_waveformGen.IsReady()) {
                auto pts = m_waveformGen.GetWaveformPoints();
                float bpm = m_waveformGen.GetBPM();
                if (!pts.empty() && pts.size() == Constants::WAVEFORM_POINTS) {
                    db->UpdateTrackWaveformAndBpm(m_currentPlayingFilePath, pts, bpm);
                    m_lastWaveformCachedPath = m_currentPlayingFilePath;
                }
            }
        }

        if (m_showDesktopLyrics) {
            bool isNet = (!m_currentPlayingFilePath.empty() && m_currentPlayingFilePath.rfind("http", 0) == 0);
            bool isLive = isNet && (m_currentPlayingTrack.durationSeconds <= 0 || m_currentPlayingTrack.album == "Web Live Stream" || m_currentPlayingTrack.album == "Internet Stream");
            bool isPlaying = (engine->GetState() == EngineState::Playing);

            if (m_lyrics.empty() || isLive || (m_desktopLyricsHideOnFullscreen && m_viewMode == ViewMode::Fullscreen) || !isPlaying) {
                DesktopLyrics::Instance().SetVisible(false);
            }
            else {
                DesktopLyrics::Instance().SetVisible(true);
                double curSec = decoder->GetCurrentPositionInSeconds();
                int actIdx = LyricsParser::GetCurrentIndex(m_lyrics, curSec);
                std::string line1 = " ";
                std::string line2 = " ";
                float fillRatio = 0.0f;

                if (actIdx >= 0 && actIdx < static_cast<int>(m_lyrics.size())) {
                    line1 = m_lyrics[actIdx].text;
                    fillRatio = LyricsParser::CalculateFillRatio(m_lyrics[actIdx], curSec);
                    if (line1.empty()) line1 = " ";
                    if (actIdx + 1 < static_cast<int>(m_lyrics.size())) {
                        line2 = m_lyrics[actIdx + 1].text;
                    }
                }
                else if (!m_currentPlayingTrack.title.empty()) {
                    line1 = m_currentPlayingTrack.title;
                    line2 = m_currentPlayingTrack.artist;
                }
                DesktopLyrics::Instance().UpdateText(line1, line2);
                DesktopLyrics::Instance().UpdateFillRatio(fillRatio);
            }
        }
        else {
            DesktopLyrics::Instance().SetVisible(false);
        }

        float dt = ImGui::GetIO().DeltaTime;
        float colorLerp = Constants::Theme::DampFactor(dt, 6.0f);
        m_currentDominantColor.x += (m_targetDominantColor.x - m_currentDominantColor.x) * colorLerp;
        m_currentDominantColor.y += (m_targetDominantColor.y - m_currentDominantColor.y) * colorLerp;
        m_currentDominantColor.z += (m_targetDominantColor.z - m_currentDominantColor.z) * colorLerp;

        m_autoSaveTimer += dt;
        if (m_autoSaveTimer >= 30.0f) {
            SaveConfig(engine, decoder);
            m_autoSaveTimer = 0.0f;
        }

        UpdateOverlaySharedMemory(engine, decoder);
        HandleAutoNext(engine, decoder, device);
    }

    void UIRenderer::UpdateOverlaySharedMemory(AudioEngine* engine, FFmpegDecoder* decoder) {
        if (!m_pOverlaySharedData || !engine || !decoder) return;

        if (m_currentPlayingFilePath != m_lastOverlayCoverTrackPath) {
            m_lastOverlayCoverTrackPath = m_currentPlayingFilePath;
            m_overlayCoverTempFilePath.clear();

            if (!m_currentPlayingFilePath.empty()) {
                std::string actualPath = m_currentPlayingFilePath;
                size_t cuePos = actualPath.find("?cue_start=");
                if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                auto artData = MetadataReader::ExtractAlbumArt(actualPath);
                if (!artData.empty()) {
                    std::string tempCover = ConfigManager::GetTempDirectory() + "\\overlay_cover.jpg";
                    std::ofstream out(CommonUtils::Utf8ToWide(tempCover), std::ios::binary | std::ios::trunc);
                    if (out.is_open()) {
                        out.write(reinterpret_cast<const char*>(artData.data()), artData.size());
                        out.close();
                        m_overlayCoverTempFilePath = tempCover;
                    }
                }
            }
            m_overlayCoverUpdateId++;
        }

        EngineState st = engine->GetState();
        m_pOverlaySharedData->playState = (st == EngineState::Playing) ? 1 : ((st == EngineState::Paused) ? 2 : 0);
        m_pOverlaySharedData->playMode = static_cast<int32_t>(m_playMode);

        double curPos = decoder->GetCurrentPositionInSeconds();
        double dur = decoder->GetDurationInSeconds();
        if (dur <= 0.0 && m_currentPlayingTrack.durationSeconds > 0) {
            dur = static_cast<double>(m_currentPlayingTrack.durationSeconds);
        }

        bool isNet = (!m_currentPlayingFilePath.empty() && m_currentPlayingFilePath.rfind("http", 0) == 0);
        bool isLive = isNet && (dur <= 0.0 || m_currentPlayingTrack.album == Constants::ALBUM_WEB_STREAM || m_currentPlayingTrack.album == Constants::ALBUM_INTERNET_STREAM);

        m_pOverlaySharedData->isLiveStream = isLive ? 1 : 0;
        m_pOverlaySharedData->isFavorite = m_currentPlayingTrack.isFavorite ? 1 : 0;
        m_pOverlaySharedData->volumeBoostEnabled = m_volumeBoostEnabled ? 1 : 0;
        m_pOverlaySharedData->currentPosition = curPos;
        m_pOverlaySharedData->duration = dur;
        m_pOverlaySharedData->volumePercent = engine->GetMasterVolume() * 100.0f;
        float curPlaySpeed = decoder->GetPlaybackSpeed();
        m_pOverlaySharedData->playbackSpeed = curPlaySpeed;
        m_pOverlaySharedData->bpm = m_waveformGen.GetBPM() * curPlaySpeed;
        m_pOverlaySharedData->vuLeft = engine->GetVULeft();
        m_pOverlaySharedData->vuRight = engine->GetVURight();

        std::array<float, SPECTRUM_BANDS> spec;
        engine->GetSpectrumData(spec);
        for (size_t i = 0; i < 64 && i < SPECTRUM_BANDS; ++i) {
            m_pOverlaySharedData->spectrum[i] = spec[i];
        }

        m_pOverlaySharedData->dominantColor[0] = m_currentDominantColor.x;
        m_pOverlaySharedData->dominantColor[1] = m_currentDominantColor.y;
        m_pOverlaySharedData->dominantColor[2] = m_currentDominantColor.z;
        m_pOverlaySharedData->dominantColor[3] = m_currentDominantColor.w;

        strncpy_s(m_pOverlaySharedData->title, m_currentPlayingTrack.title.c_str(), sizeof(m_pOverlaySharedData->title) - 1);
        strncpy_s(m_pOverlaySharedData->artist, m_currentPlayingTrack.artist.c_str(), sizeof(m_pOverlaySharedData->artist) - 1);
        strncpy_s(m_pOverlaySharedData->album, m_currentPlayingTrack.album.c_str(), sizeof(m_pOverlaySharedData->album) - 1);

        std::string fmtTag = "AUDIO";
        if (isLive || isNet) fmtTag = "LIVE";
        else if (m_currentPlayingFilePath.find("?cue_start=") != std::string::npos) fmtTag = "CUE";
        else {
            size_t dPos = m_currentPlayingFilePath.find_last_of('.');
            if (dPos != std::string::npos && (m_currentPlayingFilePath.length() - dPos - 1) <= 5) {
                fmtTag = m_currentPlayingFilePath.substr(dPos + 1);
                for (auto& c : fmtTag) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
        strncpy_s(m_pOverlaySharedData->formatTag, fmtTag.c_str(), sizeof(m_pOverlaySharedData->formatTag) - 1);

        m_pOverlaySharedData->currentLyric[0] = '\0';
        m_pOverlaySharedData->lyricFillRatio = 0.0f;
        if (!m_lyrics.empty() && !isLive) {
            int actIdx = LyricsParser::GetCurrentIndex(m_lyrics, curPos);
            if (actIdx >= 0 && actIdx < static_cast<int>(m_lyrics.size())) {
                strncpy_s(m_pOverlaySharedData->currentLyric, m_lyrics[actIdx].text.c_str(), sizeof(m_pOverlaySharedData->currentLyric) - 1);
                m_pOverlaySharedData->lyricFillRatio = LyricsParser::CalculateFillRatio(m_lyrics[actIdx], curPos);
            }
        }

        strncpy_s(m_pOverlaySharedData->coverFilePath, m_overlayCoverTempFilePath.c_str(), sizeof(m_pOverlaySharedData->coverFilePath) - 1);
        m_pOverlaySharedData->coverUpdateId = m_overlayCoverUpdateId;
        m_pOverlaySharedData->lastUpdateTick = GetTickCount64();
    }

    void UIRenderer::RenderFrame(AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, HWND hwnd, ID3D11Device* device) {
        if (ImGui::IsKeyPressed(ImGuiKey_F11) && !ImGui::IsAnyItemActive()) {
            if (m_viewMode == ViewMode::Fullscreen) {
                SwitchFromFullscreenMode(hwnd);
            }
            else if (m_viewMode == ViewMode::Normal) {
                SwitchToFullscreenMode(hwnd);
            }
        }

        if (m_viewMode == ViewMode::Mini) {
            UIContext ctx{ engine, decoder, db, device, hwnd, this };
            m_miniPlayerView.Render(ctx);
            return;
        }

        if (m_viewMode == ViewMode::Fullscreen) {
            UIContext ctx{ engine, decoder, db, device, hwnd, this };
            m_fullscreenView.Render(ctx);
            return;
        }

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Dpi(12.0f), Dpi(12.0f)));
        ImGui::Begin("ModernAudioPlayer", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar(2);

        UIContext ctx{ engine, decoder, db, device, hwnd, this };
        m_headerBar.Render(ctx);
        m_playerCard.Render(ctx);

        const float remainY = ImGui::GetContentRegionAvail().y;
        const float minLibraryH = Dpi(168.0f);
        const float maxMidRowH = (std::max)(0.0f, remainY - minLibraryH - ImGui::GetStyle().ItemSpacing.y);

        if (m_showVisualizer && m_showLyrics && maxMidRowH >= Dpi(72.0f)) {
            float midH = (std::min)(Dpi(136.0f), maxMidRowH);
            float halfW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
            m_spectrumCard.Render(ctx, ImVec2(halfW, midH));
            ImGui::SameLine();
            m_lyricsCard.Render(ctx, ImVec2(halfW, midH));
        }
        else if (m_showVisualizer && maxMidRowH >= Dpi(64.0f)) {
            float midH = (std::min)(Dpi(96.0f), maxMidRowH);
            m_spectrumCard.Render(ctx, ImVec2(0, midH));
        }
        else if (m_showLyrics && maxMidRowH >= Dpi(72.0f)) {
            float midH = (std::min)(Dpi(136.0f), maxMidRowH);
            m_lyricsCard.Render(ctx, ImVec2(0, midH));
        }

        m_libraryView.Render(ctx);

        ImGui::End();

        m_dspStudioWindow.Render(ctx);
        m_cloudDownloaderModal.Render(ctx);
        m_modalsManager.Render(ctx);

        if (m_toastTimer > 0.0f) {
            float safeDt = (std::clamp)(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
            m_toastTimer = (std::max)(0.0f, m_toastTimer - safeDt);
            float alpha = Constants::Theme::EaseOutQuint((std::clamp)(m_toastTimer / 0.22f, 0.0f, 1.0f));
            float riseY = Dpi(6.0f) * (1.0f - alpha);

            const char* msgText = m_toastMessage.c_str();
            ImVec2 textSz = ImGui::CalcTextSize(msgText);
            float padX = Dpi(16.0f);
            float boxW = textSz.x + padX * 2.0f + Dpi(6.0f);
            float boxH = Dpi(36.0f);
            float boxX = viewport->WorkPos.x + (viewport->WorkSize.x - boxW) * 0.5f;
            float boxY = viewport->WorkPos.y + Dpi(72.0f) + riseY;

            ImDrawList* fgDrawList = ImGui::GetForegroundDrawList();
            fgDrawList->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.96f * alpha), Dpi(8.0f));
            fgDrawList->AddRect(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), Constants::Theme::ToU32(Constants::Theme::HairlineStrong(), alpha), Dpi(8.0f), 0, 1.0f);
            fgDrawList->AddRectFilled(ImVec2(boxX + Dpi(6.0f), boxY + Dpi(8.0f)), ImVec2(boxX + Dpi(8.0f), boxY + boxH - Dpi(8.0f)), Constants::Theme::ToU32(Constants::Theme::Accent(), alpha), Dpi(1.0f));
            fgDrawList->AddText(ImVec2(boxX + Dpi(16.0f), boxY + (boxH - textSz.y) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextPrimary(), alpha), msgText);
        }

        if (m_videoNoticeTimer > 0.0f) {
            float safeDt = (std::clamp)(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
            m_videoNoticeTimer = (std::max)(0.0f, m_videoNoticeTimer - safeDt);
            constexpr float totalDuration = 4.5f;
            float elapsed = totalDuration - m_videoNoticeTimer;

            float animAlpha = 1.0f;
            if (elapsed < 0.22f) {
                animAlpha = Constants::Theme::EaseOutQuint(elapsed / 0.22f);
            }
            else if (m_videoNoticeTimer < 0.22f) {
                animAlpha = Constants::Theme::EaseOutQuint(m_videoNoticeTimer / 0.22f);
            }

            const char* tagIcon = ICON_FA_FILE_AUDIO;
            const char* msgText = Loc::Get("UI_VIDEO_NOTICE");

            float iconW = ImGui::CalcTextSize(tagIcon).x;
            float textW = ImGui::CalcTextSize(msgText).x;
            float boxW = iconW + textW + Dpi(36.0f);
            float boxH = Dpi(32.0f);

            float slideY = -Dpi(8.0f) * (1.0f - animAlpha);
            float boxX = viewport->WorkPos.x + (viewport->WorkSize.x - boxW) * 0.5f;
            float boxY = viewport->WorkPos.y + Dpi(16.0f) + slideY;

            ImDrawList* fgDrawList = ImGui::GetForegroundDrawList();
            fgDrawList->AddRectFilled(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.96f * animAlpha), Dpi(8.0f));
            fgDrawList->AddRect(ImVec2(boxX, boxY), ImVec2(boxX + boxW, boxY + boxH), Constants::Theme::ToU32(Constants::Theme::HairlineStrong(), animAlpha), Dpi(8.0f), 0, 1.0f);

            float contentX = boxX + Dpi(12.0f);
            float textCenterY = boxY + (boxH - ImGui::GetTextLineHeight()) * 0.5f;

            fgDrawList->AddText(ImVec2(contentX, textCenterY), Constants::Theme::ToU32(Constants::Theme::Accent(), animAlpha), tagIcon);
            fgDrawList->AddText(ImVec2(contentX + iconW + Dpi(8.0f), textCenterY), Constants::Theme::ToU32(Constants::Theme::TextPrimary(), animAlpha), msgText);
        }
    }

    void UIRenderer::AddMonitoredFolder(const std::string& folderPath, LibraryDatabase* db) {
        if (folderPath.empty() || !db) return;

        std::filesystem::path p(Utf8ToWide(folderPath));
        std::string folderName = WideToUtf8(p.filename().wstring());
        if (folderName.empty()) folderName = WideToUtf8(p.root_name().wstring());

        {
            std::lock_guard<std::mutex> lock(m_folderMutex);
            for (const auto& f : m_monitoredFolders) {
                if (f.path == folderPath) {
                    m_activePlaylistTab = f.id;
                    m_needsLibraryRefresh.store(true, std::memory_order_release);
                    return;
                }
            }
            int nextId = TabMonitoredFolderBase;
            for (const auto& f : m_monitoredFolders) {
                if (f.id <= nextId) {
                    nextId = f.id - 1;
                }
            }
            FolderTabInfo newFld;
            newFld.id = nextId;
            newFld.name = folderName;
            newFld.path = folderPath;
            newFld.includeSubfolders = false;
            m_monitoredFolders.push_back(newFld);
            m_activePlaylistTab = newFld.id;
            m_selectedFolderId = newFld.id;
            m_libraryViewMode = LibraryViewMode::FolderDetail;
            m_lastFolderViewMode = LibraryViewMode::FolderDetail;
        }

        ImportDirectory(folderPath, db, false);
    }

    void UIRenderer::RemoveMonitoredFolder(int folderId) {
        std::lock_guard<std::mutex> lock(m_folderMutex);
        m_monitoredFolders.erase(
            std::remove_if(m_monitoredFolders.begin(), m_monitoredFolders.end(),
                [folderId](const FolderTabInfo& f) { return f.id == folderId; }),
            m_monitoredFolders.end());
    }

    void UIRenderer::SetFolderColor(int folderId, uint32_t color) {
        std::lock_guard<std::mutex> lock(m_folderMutex);
        for (auto& f : m_monitoredFolders) {
            if (f.id == folderId) {
                f.color = color;
                break;
            }
        }
    }

    void UIRenderer::StartFolderWatcher(LibraryDatabase* db) {
        if (m_watcherRunning.load(std::memory_order_relaxed)) return;
        m_watcherRunning.store(true, std::memory_order_release);

        m_watcherThread = std::thread([this, db]() {
            auto normalizeStr = [](std::string s) -> std::string {
                std::replace(s.begin(), s.end(), '/', '\\');
                return CommonUtils::ToLowerUtf8(s);
                };

            while (m_watcherRunning.load(std::memory_order_relaxed)) {
                std::vector<FolderTabInfo> foldersToWatch;
                {
                    std::lock_guard<std::mutex> lock(m_folderMutex);
                    foldersToWatch = m_monitoredFolders;
                }

                if (foldersToWatch.empty() || !db) {
                    std::unique_lock<std::mutex> lk(m_watcherCvMutex);
                    m_watcherCv.wait_for(lk, std::chrono::milliseconds(1000), [this] { return !m_watcherRunning.load(std::memory_order_relaxed); });
                    continue;
                }

                std::vector<HANDLE> waitHandles;
                for (const auto& f : foldersToWatch) {
                    HANDLE hDir = FindFirstChangeNotificationW(Utf8ToWide(f.path).c_str(), f.includeSubfolders ? TRUE : FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_DIR_NAME);
                    if (hDir != INVALID_HANDLE_VALUE) {
                        waitHandles.push_back(hDir);
                    }
                }

                if (waitHandles.empty()) {
                    std::unique_lock<std::mutex> lk(m_watcherCvMutex);
                    m_watcherCv.wait_for(lk, std::chrono::milliseconds(2500), [this] { return !m_watcherRunning.load(std::memory_order_relaxed); });
                    continue;
                }

                DWORD waitStatus = WaitForMultipleObjects(static_cast<DWORD>(waitHandles.size()), waitHandles.data(), FALSE, 1500);

                for (HANDLE h : waitHandles) {
                    FindCloseChangeNotification(h);
                }

                if (!m_watcherRunning.load(std::memory_order_relaxed)) break;

                if (waitStatus == WAIT_TIMEOUT) {
                    continue;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(500));

                auto currentTracks = db->GetAllTracks();
                auto ignoredDbPaths = db->GetIgnoredPaths();
                std::unordered_set<std::string> existingDbPaths;
                bool hasChange = false;

                for (const auto& t : currentTracks) {
                    bool isNet = (t.filepath.rfind("http://", 0) == 0 || t.filepath.rfind("https://", 0) == 0 ||
                        t.filepath.rfind("rtsp://", 0) == 0 || t.filepath.rfind("rtmp://", 0) == 0);
                    if (!isNet) {
                        std::string actualPath = t.filepath;
                        size_t cuePos = actualPath.find("?cue_start=");
                        if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                        std::error_code ec;
                        if (!std::filesystem::exists(Utf8ToWide(actualPath), ec)) {
                            db->DeleteTrack(t.filepath);
                            hasChange = true;
                            continue;
                        }
                    }
                    existingDbPaths.insert(normalizeStr(t.filepath));
                }

                std::vector<TrackMetadata> newTracksToAdd;

                for (const auto& f : foldersToWatch) {
                    try {
                        std::error_code ec;
                        std::filesystem::path root(Utf8ToWide(f.path));
                        if (!std::filesystem::exists(root, ec) || ec) continue;

                        auto checkAndQueueFile = [&](const std::filesystem::directory_entry& entry) {
                            std::error_code fileEc;
                            if (entry.is_regular_file(fileEc) && !fileEc) {
                                std::string filePath = WideToUtf8(entry.path().wstring());
                                std::string normPath = normalizeStr(filePath);

                                std::string ext = CommonUtils::ToLowerUtf8(WideToUtf8(entry.path().extension().wstring()));

                                if (ext == ".cue") {
                                    HANDLE hFile = CreateFileW(Utf8ToWide(filePath).c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
                                    if (hFile != INVALID_HANDLE_VALUE) {
                                        CloseHandle(hFile);
                                        auto cueTracks = MetadataReader::ParseCueFile(filePath);
                                        for (const auto& ct : cueTracks) {
                                            std::string normCue = normalizeStr(ct.filepath);
                                            if (existingDbPaths.find(normCue) == existingDbPaths.end() &&
                                                ignoredDbPaths.find(normCue) == ignoredDbPaths.end()) {
                                                newTracksToAdd.push_back(ct);
                                                existingDbPaths.insert(normCue);
                                            }
                                        }
                                    }
                                }
                                else if (existingDbPaths.find(normPath) == existingDbPaths.end() &&
                                    ignoredDbPaths.find(normPath) == ignoredDbPaths.end()) {
                                    if (MetadataReader::IsSupportedAudioFile(filePath)) {
                                        HANDLE hFile = CreateFileW(Utf8ToWide(filePath).c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
                                        if (hFile != INVALID_HANDLE_VALUE) {
                                            CloseHandle(hFile);
                                            newTracksToAdd.push_back(MetadataReader::Read(filePath));
                                            existingDbPaths.insert(normPath);
                                        }
                                    }
                                }
                            }
                            };

                        if (f.includeSubfolders) {
                            for (const auto& entry : std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec)) {
                                if (ec) break;
                                checkAndQueueFile(entry);
                            }
                        }
                        else {
                            for (const auto& entry : std::filesystem::directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec)) {
                                if (ec) break;
                                checkAndQueueFile(entry);
                            }
                        }
                    }
                    catch (const std::exception& e) {
                        OutputDebugStringA((std::string("[UIRenderer::StartFolderWatcher] Exception: ") + e.what() + "\n").c_str());
                    }
                    catch (...) {
                        OutputDebugStringA("[UIRenderer::StartFolderWatcher] Unknown exception occurred.\n");
                    }
                }

                if (!newTracksToAdd.empty()) {
                    db->AddTracksBatch(newTracksToAdd);
                    hasChange = true;
                }

                if (hasChange) {
                    m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
            }
            });
    }

    void UIRenderer::StopFolderWatcher() {
        m_watcherRunning.store(false, std::memory_order_release);
        m_watcherCv.notify_all();
        if (m_watcherThread.joinable()) {
            m_watcherThread.join();
        }
    }

    void UIRenderer::HandleDroppedFiles(const std::vector<std::string>& files, AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device) {
        if (files.empty() || !db || !engine || !decoder) return;

        std::vector<TrackMetadata> newTracks;
        std::string firstTrackPath = "";

        for (const auto& f : files) {
            try {
                std::error_code ec;
                std::filesystem::path p(Utf8ToWide(f));
                if (std::filesystem::is_directory(p, ec) && !ec) {
                    auto dirTracks = MetadataReader::ScanDirectory(f);
                    if (!dirTracks.empty()) {
                        if (firstTrackPath.empty()) firstTrackPath = dirTracks.front().filepath;
                        newTracks.insert(newTracks.end(), dirTracks.begin(), dirTracks.end());
                    }
                }
                else if (MetadataReader::IsSupportedAudioFile(f)) {
                    if (p.extension() == L".cue") {
                        auto cueTracks = MetadataReader::ParseCueFile(f);
                        if (!cueTracks.empty()) {
                            if (firstTrackPath.empty()) firstTrackPath = cueTracks.front().filepath;
                            newTracks.insert(newTracks.end(), cueTracks.begin(), cueTracks.end());
                        }
                    }
                    else {
                        TrackMetadata meta = MetadataReader::Read(f);
                        if (firstTrackPath.empty()) firstTrackPath = meta.filepath;
                        newTracks.push_back(meta);
                    }
                }
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[UIRenderer::HandleDroppedFiles] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[UIRenderer::HandleDroppedFiles] Unknown exception occurred.\n");
            }
        }

        if (!newTracks.empty()) {
            db->AddTracksBatch(newTracks);
        }

        m_activePlaylistTab = 0;
        m_trackList = db->GetAllTracks();
        m_playlists = db->GetAllPlaylists();
        m_needsLibraryRefresh.store(false, std::memory_order_release);

        if (!firstTrackPath.empty()) {
            int targetIdx = -1;
            for (size_t i = 0; i < m_trackList.size(); ++i) {
                if (m_trackList[i].filepath == firstTrackPath) {
                    targetIdx = static_cast<int>(i);
                    break;
                }
            }
            if (targetIdx != -1) {
                StartPlaybackFromUI(targetIdx, engine, decoder, device);
            }
            else if (!m_trackList.empty()) {
                StartPlaybackFromUI(0, engine, decoder, device);
            }
        }
    }

    void UIRenderer::PlayFileFromExternal(const std::string& filePath, AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device) {
        if (filePath.empty() || !db || !engine || !decoder) return;

        try {
            std::error_code ec;
            std::filesystem::path p(Utf8ToWide(filePath));
            if (!std::filesystem::exists(p, ec) || ec) return;

            std::filesystem::path parentDir = p.parent_path();
            std::string parentDirUtf8 = WideToUtf8(parentDir.wstring());
            auto dirTracks = MetadataReader::ScanDirectory(parentDirUtf8);
            if (!dirTracks.empty()) {
                db->AddTracksBatch(dirTracks);
            }
            else if (MetadataReader::IsSupportedAudioFile(filePath)) {
                db->AddTrack(MetadataReader::Read(filePath));
            }

            m_activePlaylistTab = 0;
            m_trackList = db->GetAllTracks();
            m_playlists = db->GetAllPlaylists();
            m_needsLibraryRefresh.store(false, std::memory_order_release);

            int targetIdx = -1;
            for (size_t i = 0; i < m_trackList.size(); ++i) {
                if (m_trackList[i].filepath == filePath) {
                    targetIdx = static_cast<int>(i);
                    break;
                }
            }

            if (targetIdx != -1) {
                StartPlaybackFromUI(targetIdx, engine, decoder, device);
            }
            else if (!m_trackList.empty()) {
                StartPlaybackFromUI(0, engine, decoder, device);
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[UIRenderer::PlayFileFromExternal] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[UIRenderer::PlayFileFromExternal] Unknown exception occurred.\n");
        }
    }
}