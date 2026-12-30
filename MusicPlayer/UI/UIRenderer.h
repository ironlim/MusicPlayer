#pragma once
#include "../Audio/AudioEngine.h"
#include "../Audio/FFmpegDecoder.h"
#include "../Database/LibraryDatabase.h"
#include "../Utils/LyricsParser.h"
#include "../Audio/WaveformGenerator.h"
#include "../Utils/AlbumArtLoader.h"
#include "../Core/ConfigManager.h"
#include "../Network/CloudDownloader.h"
#include "../Utils/CommonUtils.h"
#include "../Core/AppConstants.h"   
#include "../Core/LocalizationManager.h"
#include "../Network/WebController.h"
#include "../readerwriterqueue.h"
#include "ui/HeaderBar.h"
#include "ui/PlayerCard.h"
#include "ui/SpectrumCard.h"
#include "ui/LyricsCard.h"
#include "ui/LibraryView.h"
#include "ui/MiniPlayerView.h"
#include "ui/FullscreenView.h"
#include "ui/DspStudioWindow.h"
#include "ui/CloudDownloaderModal.h"
#include "ui/ModalsManager.h"
#include <vector>
#include <string>
#include <random>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <windows.h>
#include <d3d11.h>
#include <imgui.h>

namespace Audio {
#pragma pack(push, 1)
    struct IronlimOverlaySharedData {
        uint32_t magic;               
        uint32_t version;            
        uint64_t lastUpdateTick;     
        int32_t  playState;            
        int32_t  playMode;              
        uint8_t  isLiveStream;
        uint8_t  isFavorite;
        uint8_t  volumeBoostEnabled;
        uint8_t  reserved;
        double   currentPosition;
        double   duration;
        float    volumePercent;
        float    playbackSpeed;
        float    bpm;
        float    vuLeft;
        float    vuRight;
        float    spectrum[64];
        float    dominantColor[4];
        char     title[256];
        char     artist[256];
        char     album[256];
        char     formatTag[32];
        char     currentLyric[512];
        float    lyricFillRatio;
        uint32_t coverUpdateId;
        char     coverFilePath[512];
    };
#pragma pack(pop)

    enum class ViewMode {
        Normal,
        Mini,
        Fullscreen
    };

    enum class LibraryViewMode {
        Tracks,
        AlbumGrid,
        AlbumDetail,
        ArtistGrid,
        ArtistDetail,
        FolderGrid,       
        FolderDetail,     
        PlaylistGrid,     
        PlaylistDetail    
    };

    class UIRenderer {
        friend class HeaderBar;
        friend class PlayerCard;
        friend class SpectrumCard;
        friend class LyricsCard;
        friend class LibraryView;
        friend class MiniPlayerView;
        friend class FullscreenView;
        friend class DspStudioWindow;
        friend class CloudDownloaderModal;
        friend class ModalsManager;
    public:
        void Initialize(LibraryDatabase* db, ID3D11Device* device, AudioEngine* engine, FFmpegDecoder* decoder);
        void Shutdown();
        void ApplyDpiScale(float dpiScale);
        float GetDpiScale() const { return m_dpiScale; }
        float Dpi(float px) const { return px * m_dpiScale; }
        void SwitchToMiniMode(HWND hwnd);
        void SwitchToNormalMode(HWND hwnd);
        void SwitchToFullscreenMode(HWND hwnd);
        void SwitchFromFullscreenMode(HWND hwnd);
        void TogglePlayPause(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device);
        bool IsVolumeBoostEnabled() const { return m_volumeBoostEnabled; }
        bool IsToastNotificationEnabled() const { return m_enableToastNotification; }
        ViewMode GetViewMode() const { return m_viewMode; }
        void SaveConfig(AudioEngine* engine, FFmpegDecoder* decoder);
        void Update(AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device);
        void RenderFrame(AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, HWND hwnd, ID3D11Device* device);

        void PlayTrackByIndex(int index, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, double startPosition = 0.0);
        void PlayTrackDirect(const TrackMetadata& track, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, double startPosition = 0.0);
        void PlayNext(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device, bool isAutoNext = false);
        void PlayPrevious(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device);
        void EnqueueCommand(const WebCommand& cmd) { m_webCommandQueue.Enqueue(cmd); }
        bool ConsumeAutoTrackChangeFlag() { bool v = m_isAutoTrackChange; m_isAutoTrackChange = false; return v; }

        void ImportFiles(const std::vector<std::string>& files, LibraryDatabase* db);
        void ImportDirectory(const std::string& dirPath, LibraryDatabase* db, bool recursive = false);
        void StartAsyncDirectoryScan(const std::string& dirPath, LibraryDatabase* db, bool recursive = false);
        void RequestLibraryRefresh() { m_needsLibraryRefresh.store(true, std::memory_order_release); }

        void HandleDroppedFiles(const std::vector<std::string>& files, AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device);
        void PlayFileFromExternal(const std::string& filePath, AudioEngine* engine, FFmpegDecoder* decoder, LibraryDatabase* db, ID3D11Device* device);

        void AddMonitoredFolder(const std::string& folderPath, LibraryDatabase* db);
        void RemoveMonitoredFolder(int folderId);
        void SetFolderColor(int folderId, uint32_t color);
        static bool IsTrackInFolder(const std::string& trackPath, const std::string& folderPath, bool includeSubfolders);
        void StartFolderWatcher(LibraryDatabase* db);
        void StopFolderWatcher();

        std::string GetCurrentPlayingFilePath() const {
            std::lock_guard<std::mutex> lock(m_trackStateMutex);
            return m_currentPlayingFilePath;
        }
        TrackMetadata GetCurrentPlayingTrack() const {
            std::lock_guard<std::mutex> lock(m_trackStateMutex);
            return m_currentPlayingTrack;
        }
        void GetCurrentTrackSnapshot(std::string& outFilePath, TrackMetadata& outTrack) const {
            std::lock_guard<std::mutex> lock(m_trackStateMutex);
            outFilePath = m_currentPlayingFilePath;
            outTrack = m_currentPlayingTrack;
        }
        std::vector<LyricLine> GetCurrentLyrics() const {
            std::lock_guard<std::mutex> lock(m_trackStateMutex);
            return m_lyrics;
        }
        PlayMode GetPlayMode() const { return m_playMode; }
        int GetCurrentEqPreset() const { return m_currentEqPreset; }

    private:
        void RenderMarqueeText(const char* text, ImVec4 color, float maxWidth, float speed = 35.0f);
        void HandleAutoNext(AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device);
        int GetNextTrackIndex() const;

    private:
        LibraryDatabase* m_db{ nullptr };
        std::vector<TrackMetadata> m_trackList;
        int m_selectedTrackIndex{ -1 };
        std::unordered_set<int> m_selectedTrackIndices;
        int m_selectionAnchorIndex{ -1 };

        std::vector<TrackMetadata> m_playbackList;
        int m_playbackIndex{ -1 };
        int m_playbackTabId{ 0 };
        LibraryViewMode m_playbackViewMode{ LibraryViewMode::Tracks };
        std::string m_playbackAlbumName;
        std::string m_playbackArtistName;
        void StartPlaybackFromUI(int index, AudioEngine* engine, FFmpegDecoder* decoder, ID3D11Device* device);
        std::atomic<bool> m_needsLibraryRefresh{ true };
        float m_autoSaveTimer{ 0.0f };
        bool m_showBatchTagEditorModal{ false };
        bool m_batchApplyArtist{ false };
        char m_batchArtist[256]{ 0 };
        bool m_batchApplyAlbum{ false };
        char m_batchAlbum[256]{ 0 };
        bool m_batchApplyGenre{ false };
        char m_batchGenre[256]{ 0 };
        bool m_batchApplyYear{ false };
        char m_batchYear[32]{ 0 };
        bool m_batchAutoRenumber{ false };
        std::string m_lastWaveformCachedPath;

        std::vector<LanguageInfo> m_availableLanguages;

        PlayMode m_playMode{ PlayMode::RepeatAll };
        std::mt19937 m_rng{ std::random_device{}() };
        mutable std::vector<int> m_shuffleHistory;
        mutable int m_shuffleHistoryPos{ -1 };

        char m_searchBuffer[256]{ 0 };
        float m_smoothVuL{ 0.0f };
        float m_smoothVuR{ 0.0f };
        int m_currentEqPreset{ 0 };
        bool m_showEqualizer{ false };
        bool m_showSettingsModal{ false };
        std::vector<AudioDeviceInfo> m_cachedAudioDevices;
        bool m_volumeBoostEnabled{ false };
        bool m_showVolumeBoostWarningModal{ false };
        int m_outputMode{ 0 };
        int m_channelMode{ 0 };
        bool m_replayGainEnabled{ false };
        bool m_showLyrics{ true };
        bool m_showDesktopLyrics{ false };
        float m_desktopLyricsBgAlpha{ 0.75f };
        int m_desktopLyricsFontSize{ 26 };
        int m_desktopLyricsColorTheme{ 0 };
        bool m_desktopLyricsShowNext{ true };
        bool m_desktopLyricsClickThrough{ false };
        bool m_desktopLyricsHideOnFullscreen{ false };
        bool m_showVisualizer{ true };
        std::vector<TrackMetadata> m_playQueue;

        int m_seekerStyle{ 1 };
        int m_activePlaylistTab{ 0 };
        int m_historyFilterMode{ 0 };

        std::unordered_map<std::string, int> m_tabSortModes;
        std::string GetCurrentSortKey() const;
        int GetCurrentSortMode() const;
        void SetCurrentSortMode(int mode);
        void ApplyLibrarySort();

        std::vector<PlaylistInfo> m_playlists;

        std::vector<FolderTabInfo> m_monitoredFolders;
        std::atomic<bool> m_watcherRunning{ false };
        std::thread m_watcherThread;
        std::mutex m_folderMutex;
        std::condition_variable m_watcherCv;
        std::mutex m_watcherCvMutex;

        bool m_abLoopEnabled{ false };
        double m_loopPointA{ 0.0 };
        double m_loopPointB{ 0.0 };
        bool m_isLoopSeeking{ false };

        bool m_crossfadeEnabled{ false };
        float m_crossfadeSeconds{ 3.0f };
        bool m_crossfadeTriggered{ false };
        bool m_enableToastNotification{ true };

        int m_visBarCount{ 32 };
        int m_visColorTheme{ 0 };
        bool m_visEnablePeaks{ true };
        bool m_visEnableShake{ true };
        bool m_visEnableWindowShake{ false };
        bool m_visEnableFlash{ true };
        bool m_visEnableParticles{ true };
        bool m_visEnableGlitch{ false };
        bool m_visMousePhysics{ true };
        bool m_visAutoColorCycle{ false };
        float m_visColorCycleCooldown{ 0.0f };

        bool m_fsFlashEnabled{ true };
        int m_fsFlashTheme{ 0 };
        float m_fsFlashMaxBrightness{ 65.0f };
        bool m_fsFlashAutoColorCycle{ false };
        float m_fsFlashColorCycleCooldown{ 0.0f };

        bool m_isWindowShaking{ false };
        POINT m_winBasePos{ 0, 0 };
        int m_currentShakeOffsetX{ 0 };
        int m_currentShakeOffsetY{ 0 };

        std::array<float, 64> m_peakValues{};
        std::array<float, 64> m_peakHoldTimes{};
        std::array<float, 64> m_peakVelocities{};

        struct VisParticle {
            ImVec2 pos{ 0.0f, 0.0f };
            ImVec2 vel{ 0.0f, 0.0f };
            float life{ 0.0f };
            float maxLife{ 0.0f };
            ImU32 color{ 0 };
            float size{ 0.0f };
        };

        std::vector<VisParticle> m_visParticles;
        float m_visHueOffset{ 0.0f };
        float m_visGlitchPower{ 0.0f };

        bool m_hasYtdlp{ false };
        bool m_hasFfmpeg{ false };
        bool m_hasDemucs{ false };

        bool m_showAboutModal{ false };
        bool m_showTagEditor{ false };
        char m_editTitle[256]{ 0 };
        char m_editArtist[256]{ 0 };
        char m_editAlbum[256]{ 0 };
        std::string m_editFilePath;

        bool m_showRealRenameModal{ false };
        std::string m_renameTargetFilePath;
        char m_newFileNameInput[256]{ 0 };
        std::string m_renameErrorMsg;

        bool m_showRealDeleteModal{ false };
        std::string m_deleteTargetFilePath;
        std::string m_deleteTargetTitle;
        std::string m_deleteErrorMsg;

        bool m_showPropertiesModal{ false };
        ExtendedTrackProperties m_currentProperties;

        bool m_showNewPlaylistModal{ false };
        bool m_showRenamePlaylistModal{ false };
        int m_playlistToRenameId{ -1 };
        char m_playlistNameInput[128]{ 0 };

        bool m_showTabColorModal{ false };
        bool m_isColoringFolder{ false };       
        int m_tabColorTargetId{ 0 };
        char m_tabColorTargetName[128]{ 0 };
        float m_customColorEdit[4]{ 0.0f, 0.70f, 1.0f, 1.0f };
        char m_hexColorInput[16]{ "#00B4FF" };

        std::atomic<bool> m_isScanning{ false };
        std::atomic<int> m_scanFoundCount{ 0 };
        std::thread m_scanThread;

        float m_videoNoticeTimer{ 0.0f };
        bool m_isAutoTrackChange{ false };
        std::string m_lastHistoryRecordedPath;
        std::unordered_map<std::string, std::vector<AudioBookmark>> m_bookmarksMap;
        std::string GetCurrentTrackSignature() const;
        std::string m_currentPlayingFilePath;
        TrackMetadata m_currentPlayingTrack;

        bool m_showEditMarkerModal{ false };
        int m_editingMarkerIndex{ -1 };
        char m_markerNameInput[64]{ 0 };
        uint32_t m_markerColorSelected{ 0xFF20D0FF };

        bool m_showConverterModal{ false };
        std::string m_converterSourcePath;
        int m_converterTargetFormat{ 0 };
        int m_converterQuality{ 0 };
        std::atomic<bool> m_isConverting{ false };
        std::string m_converterStatus;
        std::thread m_converterThread;

        bool m_showAiSeparatorModal{ false };
        std::string m_aiSepSourcePath;
        std::string m_aiSepSourceTitle;
        int m_aiSepMode{ 0 };
        int m_aiSepFormat{ 0 };
        std::atomic<bool> m_isAiSeparating{ false };
        std::atomic<bool> m_aiSepCancelFlag{ false };
        std::atomic<float> m_aiSepProgress{ 0.0f };
        std::string m_aiSepStatus;
        std::vector<std::string> m_aiSepOutputFiles;
        std::mutex m_aiSepMutex;
        void* m_aiSepProcessHandle{ nullptr };
        std::thread m_aiSepThread;

        std::string m_toastMessage;
        float m_toastTimer{ 0.0f };
        mutable std::mutex m_trackStateMutex;
        static constexpr size_t MAX_CACHED_GRID_COVERS = 120;
        std::unordered_map<std::string, ID3D11ShaderResourceView*> m_albumCovers;
        std::unordered_set<std::string> m_pendingCovers;
        std::list<std::string> m_albumCoverLru;
        std::vector<AlbumInfo> m_coverLoadQueue;
        std::vector<ID3D11ShaderResourceView*> m_deferredReleaseSRVs;
        std::mutex m_coverMutex;
        std::condition_variable m_coverCv;
        std::atomic<bool> m_coverLoaderRunning{ false };
        std::thread m_coverLoaderThread;

        std::thread m_fileCheckThread;
        std::atomic<uint64_t> m_fileCheckGen{ 0 };
        std::atomic<bool> m_fileCheckStop{ false };
        std::atomic<bool> m_applyFileCheckResults{ false };
        std::mutex m_missingPathsMutex;
        std::unordered_set<std::string> m_missingFilePaths;

        void StartCoverLoader(ID3D11Device* device);
        void StopCoverLoader();
        void StartAsyncFileCheck(const std::vector<TrackMetadata>& tracks);
        bool m_showNetworkStreamModal{ false };
        bool m_showAddCustomStreamModal{ false };
        char m_streamUrlInput[2048]{ 0 };
        char m_streamTitleInput[256]{ 0 };
        char m_streamArtistInput[256]{ 0 };

        std::vector<CustomRadioStream> m_customRadioStreams;

        std::vector<Constants::RadioPreset> m_globalRadioPresets;    
        void LoadRadioPresets();    

        bool m_isEditingCustomStream{ false };
        int m_editingCustomStreamIndex{ -1 };
        char m_customStreamUrlInput[2048]{ 0 };
        char m_customStreamTitleInput[256]{ 0 };
        char m_customStreamArtistInput[256]{ 0 };

        std::atomic<bool> m_isStreamConnecting{ false };
        std::atomic<bool> m_isStreamBuffering{ false };
        std::atomic<bool> m_pendingClearAlbumArt{ false };
        std::atomic<bool> m_closeNetworkStreamModal{ false };
        std::mutex m_workerStatusMutex;
        std::string m_streamConnectError;
        std::thread m_streamConnectThread;

        bool m_showLiveDvrModal{ false };
        float m_dvrClipSeconds{ 60.0f };
        int m_dvrFormatIdx{ 0 };    
        int m_dvrQualityIdx{ 0 };
        char m_dvrTitleInput[256]{ 0 };
        char m_dvrArtistInput[256]{ 0 };
        char m_dvrAlbumInput[256]{ 0 };
        std::atomic<bool> m_isDvrExporting{ false };
        std::string m_dvrExportStatus;
        std::thread m_dvrExportThread;

        bool m_showCloudDownloader{ false };
        char m_dlUrlInput[1024]{ 0 };
        char m_dlPlaylistFilter[128]{ 0 };
        int m_dlMediaType{ 0 };
        int m_dlFormat{ 0 };
        int m_dlQuality{ 0 };
        int m_dlSelectedAudioStreamIdx{ 0 };
        int m_dlSelectedVideoStreamIdx{ 0 };
        int m_dlAutoConvertAudioIdx{ 0 };
        int m_dlAutoConvertVideoIdx{ 0 };
        bool m_dlEmbedCover{ true };
        bool m_dlEmbedMetadata{ true };
        bool m_dlEmbedSubtitles{ false };
        bool m_dlEmbedChapters{ true };
        bool m_dlSponsorBlock{ false };
        ID3D11ShaderResourceView* m_dlProbeThumbSRV{ nullptr };
        bool m_dlProbeThumbLoaded{ false };
        std::string m_dlSavePath;

        WebController m_webController;
        WebCommandQueue m_webCommandQueue;
        bool m_webRemoteEnabled{ false };
        int m_webRemotePort{ 8080 };
        char m_webRemoteToken[64]{ 0 };
        bool m_webAllowShutdown{ false };

        CloudDownloader m_cloudDownloader;
        std::vector<SearchResult> m_uiSearchResults;
        bool m_dlImportedToLibrary{ false };
        int m_dlCreatedPlaylistId{ -1 };
        std::string m_dlCreatedPlaylistName;

        bool m_showTimerModal{ false };
        bool m_timerEnabled{ false };
        float m_timerRemainingSeconds{ 0.0f };
        float m_timerTotalSeconds{ 0.0f };
        int m_timerAction{ 0 };
        bool m_timerFadeOut{ true };
        bool m_timerStopAfterTrack{ false };
        int m_customTimerMinutes{ 30 };
        float m_preTimerVolume{ 1.0f };

        ID3D11ShaderResourceView* m_albumArtTexture{ nullptr };
        ID3D11ShaderResourceView* m_appLogoTexture{ nullptr };

        ImVec4 m_targetDominantColor{ 0.0f, 0.70f, 1.0f, 1.0f };
        ImVec4 m_currentDominantColor{ 0.0f, 0.70f, 1.0f, 1.0f };

        std::vector<LyricLine> m_lyrics;
        float m_smoothLyricsScrollY{ 0.0f };
        int m_lastActiveLyricIdx{ -1 };
        float m_lyricsManualScrollOffset{ 0.0f };
        int m_lastActiveLyricIdxFull{ -1 };
        float m_lyricsManualScrollOffsetFull{ 0.0f };
        float m_playerCardMarqueeTimer{ 0.0f };
        int m_hoveredTrackRow{ -1 };
        float m_hoveredTrackTimer{ 0.0f };
        WaveformGenerator m_waveformGen;

        LibraryViewMode m_libraryViewMode{ LibraryViewMode::Tracks };
        std::vector<AlbumInfo> m_albumList;
        AlbumInfo m_selectedAlbum;

        std::vector<ArtistInfo> m_artistList;
        ArtistInfo m_selectedArtist;
        std::unordered_map<std::string, ID3D11ShaderResourceView*> m_artistCovers;
        std::unordered_set<std::string> m_pendingArtistCovers;
        std::list<std::string> m_artistCoverLru;
        std::vector<ArtistInfo> m_artistCoverLoadQueue;

        std::unordered_map<int, ID3D11ShaderResourceView*> m_playlistCovers;
        std::unordered_map<int, ID3D11ShaderResourceView*> m_folderCovers;

        LibraryViewMode m_lastAlbumViewMode{ LibraryViewMode::AlbumGrid };
        LibraryViewMode m_lastArtistViewMode{ LibraryViewMode::ArtistGrid };
        LibraryViewMode m_lastFolderViewMode{ LibraryViewMode::FolderGrid };
        LibraryViewMode m_lastPlaylistViewMode{ LibraryViewMode::PlaylistGrid };
        int m_selectedFolderId{ 0 };     
        int m_selectedPlaylistId{ 0 };   
        bool m_libraryShowAsList{ false };
        float m_dpiScale{ 1.0f };
        ViewMode m_viewMode{ ViewMode::Normal };
        RECT m_normalWindowRect{ 100, 100, 1380, 980 };
        float m_fullscreenMouseIdleTimer{ 0.0f };
        ImVec2 m_lastFullscreenMousePos{ 0.0f, 0.0f };
        float m_fullscreenControlsAlpha{ 1.0f };

        HeaderBar m_headerBar;
        PlayerCard m_playerCard;
        SpectrumCard m_spectrumCard;
        LyricsCard m_lyricsCard;
        LibraryView m_libraryView;
        MiniPlayerView m_miniPlayerView;
        FullscreenView m_fullscreenView;
        DspStudioWindow m_dspStudioWindow;
        CloudDownloaderModal m_cloudDownloaderModal;
        ModalsManager m_modalsManager;

        HANDLE m_hOverlayMapFile{ nullptr };
        IronlimOverlaySharedData* m_pOverlaySharedData{ nullptr };
        std::string m_lastOverlayCoverTrackPath;
        std::string m_overlayCoverTempFilePath;
        uint32_t m_overlayCoverUpdateId{ 0 };
        void UpdateOverlaySharedMemory(AudioEngine* engine, FFmpegDecoder* decoder);
    };
}