#pragma once
#include <string>
#include <vector>
#include <unordered_set>
#include <utility>
#include <mutex>
#include "../Utils/MetadataReader.h"

struct sqlite3;

namespace Audio {
    struct PlaylistInfo {
        int id{ 0 };
        std::string name;
        uint32_t color{ 0 };
        std::string coverPath;
    };

    struct AlbumInfo {
        std::string albumName;
        std::string artist;
        int trackCount{ 0 };
        int totalDuration{ 0 };
        std::string coverTrackPath;  
    };

    struct ArtistInfo {
        std::string artistName;
        int trackCount{ 0 };
        int totalDuration{ 0 };
        std::string coverTrackPath;
    };

    class LibraryDatabase {
    public:
        LibraryDatabase();
        ~LibraryDatabase();

        LibraryDatabase(const LibraryDatabase&) = delete;
        LibraryDatabase& operator=(const LibraryDatabase&) = delete;

        bool Initialize(const std::string& dbPath);
        void Close();

        bool AddTrack(const TrackMetadata& metadata);
        bool AddTracksBatch(const std::vector<TrackMetadata>& tracks);
        bool UpdateTrackMetadata(const std::string& filepath, const std::string& title, const std::string& artist, const std::string& album);
        bool UpdateTrackFilePath(const std::string& oldPath, const std::string& newPath);
        bool UpdateTrackWaveformAndBpm(const std::string& filepath, const std::vector<float>& waveform, float bpm);
        bool GetTrackWaveformAndBpm(const std::string& filepath, std::vector<float>& outWaveform, float& outBpm);
        bool DeleteTrack(const std::string& filepath);
        bool ClearAll();

        bool SetTrackFavorite(const std::string& filepath, bool isFavorite);
        std::vector<TrackMetadata> GetAllTracks();
        std::vector<TrackMetadata> GetFavoriteTracks();
        std::vector<TrackMetadata> GetRecentlyAddedTracks(int limit = 100);
        std::vector<TrackMetadata> GetHiResTracks();

        std::vector<AlbumInfo> GetAlbums();
        std::vector<TrackMetadata> GetTracksByAlbum(const std::string& albumName);

        std::vector<ArtistInfo> GetArtists();
        std::vector<TrackMetadata> GetTracksByArtist(const std::string& artistName);

        bool AddToHistory(const std::string& filepath);
        std::vector<TrackMetadata> GetHistoryTracks(int limit = 100);
        bool ClearHistory();

        bool CreatePlaylist(const std::string& name);
        bool RenamePlaylist(int playlistId, const std::string& newName);
        bool SetPlaylistColor(int playlistId, uint32_t color);
        bool SetPlaylistCover(int playlistId, const std::string& coverPath);
        bool DeletePlaylist(int playlistId);
        std::vector<PlaylistInfo> GetAllPlaylists();
        bool AddTrackToPlaylist(int playlistId, const std::string& filepath);
        bool RemoveTrackFromPlaylist(int playlistId, const std::string& filepath);
        std::vector<TrackMetadata> GetPlaylistTracks(int playlistId);
        bool UpdatePlaylistOrder(int playlistId, const std::vector<std::string>& filepaths);
        bool ExportPlaylistM3U(int playlistId, const std::string& exportPath);

        std::unordered_set<std::string> GetIgnoredPaths();

    private:
        sqlite3* m_db{ nullptr };
        mutable std::mutex m_dbMutex;
    };
}