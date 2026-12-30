#pragma once
#include <string>
#include <array>
#include <vector>
#include <unordered_map>

namespace Audio {
    struct AudioBookmark {
        double timestamp{ 0.0 };
        std::string label;
        uint32_t color{ 0xFF20D0FF };
    };

    struct FolderTabInfo {
        int id{ 0 };
        std::string name;
        std::string path;
        uint32_t color{ 0 };
        std::string coverPath;
        bool includeSubfolders{ false };
    };

    struct CustomRadioStream {
        std::string name;
        std::string artist;
        std::string url;
    };

    struct AppConfig {
        std::string language{ "en_US" };
        std::string lastFilePath;
        std::string lastTitle;
        std::string lastArtist;
        std::string lastAlbum;
        double lastDuration{ 0.0 };
        double lastPosition{ 0.0 };
        float masterVolume{ 1.0f };
        int playMode{ 1 };
        int eqPreset{ 0 };
        std::array<float, 10> eqBands{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        float stereoWidth{ 1.0f };
        int channelMode{ 0 };         
        float playbackSpeed{ 1.0f };
        bool pitchShift{ false };
        bool autoLoudness{ false };
        bool volumeBoostEnabled{ false };
        bool bassBoostEnabled{ false };
        float bassBoostLevel{ 0.0f };
        bool subDirectEnabled{ false };
        float subDirectLevel{ 1.0f };
        bool monoBassEnabled{ false };
        bool deMudEnabled{ false };
        bool punchBoosterEnabled{ false };
        float punchAmount{ 0.38f };
        bool bassExciterEnabled{ false };
        float bassExciterAmount{ 0.35f };
        bool airBandEnabled{ false };
        int outputMode{ 0 };
        bool replayGainEnabled{ false };
        bool fadeEnabled{ true };
        float fadeInSeconds{ 3.0f };
        float fadeOutSeconds{ 5.0f };
        bool crossfadeEnabled{ false };
        float crossfadeSeconds{ 3.0f };
        bool enableToastNotification{ true };
        bool webRemoteEnabled{ false };
        int webRemotePort{ 8080 };
        std::string webRemoteToken{ "" };
        bool webAllowShutdown{ false };
        std::string audioDeviceId{ "" };
        int visBarCount{ 32 };
        int visColorTheme{ 0 };
        bool visEnablePeaks{ true };
        bool visEnableShake{ true };
        bool visEnableWindowShake{ false };
        bool visEnableFlash{ true };
        bool visEnableParticles{ true };
        bool visEnableGlitch{ false };
        bool visMousePhysics{ true };
        bool visAutoColorCycle{ false };
        bool fsFlashEnabled{ true };
        int fsFlashTheme{ 0 };
        float fsFlashMaxBrightness{ 65.0f };
        bool fsFlashAutoColorCycle{ false };
        bool showLyrics{ true };
        bool showDesktopLyrics{ false };
        float desktopLyricsBgAlpha{ 0.75f };
        int desktopLyricsFontSize{ 26 };
        int desktopLyricsColorTheme{ 0 };
        bool desktopLyricsShowNext{ true };
        bool desktopLyricsClickThrough{ false };
        bool desktopLyricsHideOnFullscreen{ false };
        bool showVisualizer{ true };
        bool showDsp{ false };
        int activeTab{ 0 };
        int libraryViewMode{ 0 };
        std::string selectedAlbumName;
        std::string selectedArtistName;
        int selectedFolderId{ 0 };
        int selectedPlaylistId{ 0 };
        std::unordered_map<std::string, int> tabSortModes;
        int playbackTabId{ 0 };
        int playbackViewMode{ 0 };
        std::string playbackAlbumName;
        std::string playbackArtistName;
        bool abLoopEnabled{ false };
        double loopPointA{ 0.0 };
        double loopPointB{ 0.0 };

        std::unordered_map<std::string, std::vector<AudioBookmark>> bookmarks;

        int dlMediaType{ 0 };            
        int dlFormat{ 0 };
        int dlQuality{ 0 };
        bool dlEmbedCover{ true };
        bool dlEmbedMetadata{ true };
        bool dlEmbedSubtitles{ false };
        std::string dlSavePath{ "" };

        int seekerStyle{ 1 };
        int historyFilterMode{ 0 };
        int dvrFormatIdx{ 0 };
        int dvrQualityIdx{ 0 };
        int customTimerMinutes{ 30 };
        int timerAction{ 0 };
        bool timerFadeOut{ true };
        bool timerStopAfterTrack{ false };
        int lastAlbumViewMode{ 1 };     
        int lastArtistViewMode{ 3 };    
        int lastFolderViewMode{ 5 };    
        int lastPlaylistViewMode{ 7 };  

        std::vector<FolderTabInfo> monitoredFolders;
        std::vector<std::string> playQueue;
        std::vector<CustomRadioStream> customRadioStreams;
    };

    class ConfigManager {
    public:
        static std::string GetAppDataDirectory();
        static std::string GetConfigPath();
        static std::string GetDatabasePath();
        static std::string GetFontPath();
        static std::string GetToolsDirectory();
        static std::string GetTempDirectory();  

        static bool Save(const AppConfig& cfg, const std::string& path = "");
        static bool Load(AppConfig& cfg, const std::string& path = "");
    };
}