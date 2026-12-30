#pragma once
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>

namespace Audio {
    struct SearchResult {
        std::string title;
        std::string uploader;
        std::string url;
        std::string thumbUrl;
        std::string localThumbPath;
        std::string duration;   
        void* textureSRV{ nullptr };
    };

    struct PlaylistTrackItem {
        int index{ 0 };
        std::string title;
        std::string uploader;
        std::string url;
        std::string duration;
        bool selected{ true };
    };

    struct StreamFormatInfo {
        std::string formatId;
        std::string ext;
        std::string resolution;
        std::string vcodec;
        std::string acodec;
        std::string dynamicRange;
        double fps{ 0.0 };
        double tbr{ 0.0 };
        double abr{ 0.0 };
        double vbr{ 0.0 };
        int sampleRate{ 0 };
        int64_t filesize{ 0 };
        bool isAudioOnly{ false };
        bool isVideoOnly{ false };
        std::string displayLabel;
    };

    struct MediaProbeMetadata {
        std::string title;
        std::string uploader;
        std::string durationStr;
        std::string webpageUrl;
        std::string thumbUrl;
        std::string localThumbPath;
        std::vector<StreamFormatInfo> audioStreams;
        std::vector<StreamFormatInfo> videoStreams;
    };

    struct DownloadOptions {
        std::string url;
        bool isVideoMode{ false };
        std::string selectedFormatId;
        int autoConvertIdx{ 0 };
        bool embedCover{ true };
        bool embedMetadata{ true };
        bool embedSubs{ false };
        bool embedChapters{ true };
        bool sponsorBlock{ false };
        std::string savePath;
        std::vector<std::string> customUrls;
        std::string subfolderName;
    };

    struct PlaylistMetadata {
        std::string title;
        std::string uploader;
        std::string url;
        int totalCount{ 0 };
        std::vector<PlaylistTrackItem> items;
    };

    enum class DownloadState {
        Idle,
        Searching,
        SearchDone,
        Probing,
        ProbeDone,
        PlaylistPreviewDone,
        Downloading,
        Converting,
        Finished,
        Error,
        Updating,
        UpdateDone
    };

    class CloudDownloader {
    public:
        CloudDownloader();
        ~CloudDownloader();

        void StartDownload(const std::string& query, int mediaType, int formatIdx, int qualityIdx, bool embedCover, bool embedMetadata, bool embedSubtitles, const std::string& savePath, const std::vector<std::string>& customUrls = {}, const std::string& subfolderName = "");
        void StartDownloadAdvanced(const DownloadOptions& opts);
        void StartProbe(const std::string& url);
        MediaProbeMetadata GetProbeMetadata();
        void Cancel();
        void Reset();

        DownloadState GetState() const { return m_state.load(std::memory_order_relaxed); }
        float GetProgress() const { return m_progress.load(std::memory_order_relaxed); }
        float GetOverallProgress() const { return m_overallProgress.load(std::memory_order_relaxed); }
        int GetPlaylistCurrent() const { return m_playlistCurrent.load(std::memory_order_relaxed); }
        int GetPlaylistTotal() const { return m_playlistTotal.load(std::memory_order_relaxed); }
        bool IsPlaylistMode() const { return m_isPlaylistMode.load(std::memory_order_relaxed); }

        std::string GetSpeed();
        std::string GetETA();
        std::string GetStatusText();
        std::string GetResultFilePath();
        std::string GetDownloadTitle();
        std::string GetPlaylistTitle();
        std::string GetFileSize();
        std::string GetSearchQuery();
        std::vector<std::string> GetDownloadedFiles();

        static bool IsPlaylistUrl(const std::string& query);
        PlaylistMetadata GetPlaylistMetadata();
        void SetPlaylistItemSelection(int index, bool selected);
        void SetAllPlaylistItemsSelected(bool selected);

        void SetCookieBrowser(int browserIdx) { m_cookieBrowserIdx.store(browserIdx, std::memory_order_relaxed); }
        int GetCookieBrowser() const { return m_cookieBrowserIdx.load(std::memory_order_relaxed); }
        void SetCustomCookieFile(const std::string& path) { std::lock_guard<std::mutex> lock(m_mutex); m_customCookieFile = path; }
        std::string GetCustomCookieFile() const { std::lock_guard<std::mutex> lock(m_mutex); return m_customCookieFile; }
        std::string BuildAuthArgs() const;
        static bool IsWebPageStreamUrl(const std::string& url);
        std::string ResolveStreamUrl(const std::string& url) const;

        void StartSearch(const std::string& query, bool downloadThumbs = true);
        void StartUpdateYtDlp();
        std::vector<SearchResult> GetSearchResults();

    private:
        void WorkerThreadAdvanced(DownloadOptions opts);
        void ProbeWorker(std::string url);
        void SearchWorker(std::string query, bool downloadThumbs);
        void UpdateWorker();

    private:
        std::atomic<DownloadState> m_state{ DownloadState::Idle };
        std::atomic<float> m_progress{ 0.0f };         
        std::atomic<float> m_overallProgress{ 0.0f };  
        std::atomic<int> m_playlistCurrent{ 0 };         
        std::atomic<int> m_playlistTotal{ 0 };           
        std::atomic<bool> m_isPlaylistMode{ false };
        std::atomic<bool> m_cancelFlag{ false };
        std::atomic<int> m_cookieBrowserIdx{ 0 };
        std::string m_customCookieFile;

        std::string m_speed;
        std::string m_eta;
        std::string m_statusText;
        std::string m_resultFilePath;
        std::string m_downloadTitle;
        std::string m_playlistTitle;
        std::string m_fileSize;
        std::string m_searchQuery;
        std::vector<std::string> m_downloadedFiles;  
        PlaylistMetadata m_playlistMetadata;
        MediaProbeMetadata m_probeMetadata;
        mutable std::mutex m_mutex;
        std::vector<SearchResult> m_searchResults;

        std::thread m_thread;
        void* m_processHandle{ nullptr };
        std::mutex m_procMutex;
    };
}