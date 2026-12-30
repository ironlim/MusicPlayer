#include "LibraryDatabase.h"
#include "../Utils/CommonUtils.h"
#include <sqlite3.h>
#include <fstream>
#include <algorithm>

namespace Audio {
    LibraryDatabase::LibraryDatabase() = default;

    LibraryDatabase::~LibraryDatabase() {
        Close();
    }

    static bool CheckColumnExists(sqlite3* db, const char* tableName, const char* columnName) {
        std::string sql = std::string("PRAGMA table_info(") + tableName + ");";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) return false;
        bool exists = false;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* colName = sqlite3_column_text(stmt, 1);
            if (colName && _stricmp(reinterpret_cast<const char*>(colName), columnName) == 0) {
                exists = true;
                break;
            }
        }
        sqlite3_finalize(stmt);
        return exists;
    }

    bool LibraryDatabase::Initialize(const std::string& dbPath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (sqlite3_open(dbPath.c_str(), &m_db) != SQLITE_OK) {
            return false;
        }

        const char* createTracksSQL =
            "CREATE TABLE IF NOT EXISTS tracks ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "filepath TEXT UNIQUE, "
            "title TEXT, "
            "artist TEXT, "
            "album TEXT, "
            "duration INTEGER, "
            "is_favorite INTEGER DEFAULT 0, "
            "bpm REAL DEFAULT 0, "
            "waveform BLOB);"
            "CREATE TABLE IF NOT EXISTS ignored_tracks ("
            "filepath TEXT PRIMARY KEY);"
            "CREATE TABLE IF NOT EXISTS history ("
            "filepath TEXT PRIMARY KEY, "
            "played_at INTEGER);";

        sqlite3_exec(m_db, createTracksSQL, nullptr, nullptr, nullptr);

        if (!CheckColumnExists(m_db, "tracks", "is_favorite")) {
            sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN is_favorite INTEGER DEFAULT 0;", nullptr, nullptr, nullptr);
        }
        if (!CheckColumnExists(m_db, "tracks", "bpm")) {
            sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN bpm REAL DEFAULT 0;", nullptr, nullptr, nullptr);
        }
        if (!CheckColumnExists(m_db, "tracks", "waveform")) {
            sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN waveform BLOB;", nullptr, nullptr, nullptr);
        }
        if (!CheckColumnExists(m_db, "tracks", "beats")) {
            sqlite3_exec(m_db, "ALTER TABLE tracks ADD COLUMN beats BLOB;", nullptr, nullptr, nullptr);
        }

        const char* createPlaylistsSQL =
            "CREATE TABLE IF NOT EXISTS playlists ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "name TEXT UNIQUE, "
            "color INTEGER DEFAULT 0);"
            "CREATE TABLE IF NOT EXISTS playlist_tracks ("
            "playlist_id INTEGER, "
            "filepath TEXT, "
            "PRIMARY KEY(playlist_id, filepath));";

        sqlite3_exec(m_db, createPlaylistsSQL, nullptr, nullptr, nullptr);

        const char* createIndexesSQL =
            "CREATE INDEX IF NOT EXISTS idx_tracks_album ON tracks(album);"
            "CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist);"
            "CREATE INDEX IF NOT EXISTS idx_tracks_fav ON tracks(is_favorite);"
            "CREATE INDEX IF NOT EXISTS idx_playlist_tracks_pid ON playlist_tracks(playlist_id);";
        sqlite3_exec(m_db, createIndexesSQL, nullptr, nullptr, nullptr);

        if (!CheckColumnExists(m_db, "playlists", "color")) {
            sqlite3_exec(m_db, "ALTER TABLE playlists ADD COLUMN color INTEGER DEFAULT 0;", nullptr, nullptr, nullptr);
        }
        if (!CheckColumnExists(m_db, "playlists", "cover_path")) {
            sqlite3_exec(m_db, "ALTER TABLE playlists ADD COLUMN cover_path TEXT;", nullptr, nullptr, nullptr);
        }
        if (!CheckColumnExists(m_db, "playlist_tracks", "order_index")) {
            sqlite3_exec(m_db, "ALTER TABLE playlist_tracks ADD COLUMN order_index INTEGER DEFAULT 0;", nullptr, nullptr, nullptr);
        }
        return true;
    }

    void LibraryDatabase::Close() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (m_db) {
            sqlite3_close(m_db);
            m_db = nullptr;
        }
    }

    bool LibraryDatabase::AddTrack(const TrackMetadata& metadata) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;

        sqlite3_stmt* stmtDel = nullptr;
        if (sqlite3_prepare_v2(m_db, "DELETE FROM ignored_tracks WHERE filepath = ?;", -1, &stmtDel, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmtDel, 1, metadata.filepath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmtDel);
            sqlite3_finalize(stmtDel);
        }

        const char* insertSQL =
            "INSERT INTO tracks (filepath, title, artist, album, duration, is_favorite) "
            "VALUES (?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(filepath) DO UPDATE SET "
            "title = excluded.title, artist = excluded.artist, album = excluded.album, duration = excluded.duration;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, insertSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }

        sqlite3_bind_text(stmt, 1, metadata.filepath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, metadata.title.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, metadata.artist.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, metadata.album.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 5, metadata.durationSeconds);
        sqlite3_bind_int(stmt, 6, metadata.isFavorite ? 1 : 0);

        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::AddTracksBatch(const std::vector<TrackMetadata>& tracks) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || tracks.empty()) return false;

        sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

        const char* insertSQL =
            "INSERT INTO tracks (filepath, title, artist, album, duration, is_favorite) "
            "VALUES (?, ?, ?, ?, ?, ?) "
            "ON CONFLICT(filepath) DO UPDATE SET "
            "title = excluded.title, artist = excluded.artist, album = excluded.album, duration = excluded.duration;";
        sqlite3_stmt* stmt = nullptr;
        sqlite3_stmt* stmtDel = nullptr;
        sqlite3_prepare_v2(m_db, "DELETE FROM ignored_tracks WHERE filepath = ?;", -1, &stmtDel, nullptr);

        if (sqlite3_prepare_v2(m_db, insertSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            if (stmtDel) sqlite3_finalize(stmtDel);
            sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
            return false;
        }

        for (const auto& metadata : tracks) {
            if (stmtDel) {
                sqlite3_reset(stmtDel);
                sqlite3_bind_text(stmtDel, 1, metadata.filepath.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmtDel);
            }

            sqlite3_reset(stmt);
            sqlite3_bind_text(stmt, 1, metadata.filepath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, metadata.title.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, metadata.artist.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, metadata.album.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 5, metadata.durationSeconds);
            sqlite3_bind_int(stmt, 6, metadata.isFavorite ? 1 : 0);
            sqlite3_step(stmt);
        }

        if (stmtDel) sqlite3_finalize(stmtDel);
        sqlite3_finalize(stmt);
        sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
        return true;
    }

    bool LibraryDatabase::UpdateTrackMetadata(const std::string& filepath, const std::string& title, const std::string& artist, const std::string& album) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* updateSQL = "UPDATE tracks SET title = ?, artist = ?, album = ? WHERE filepath = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, updateSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_text(stmt, 1, title.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, artist.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, album.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, filepath.c_str(), -1, SQLITE_TRANSIENT);

        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::UpdateTrackWaveformAndBpm(const std::string& filepath, const std::vector<float>& waveform, float bpm) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || filepath.empty() || waveform.empty()) return false;
        const char* sql = "UPDATE tracks SET bpm = ?, waveform = ? WHERE filepath = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_double(stmt, 1, static_cast<double>(bpm));
        sqlite3_bind_blob(stmt, 2, waveform.data(), static_cast<int>(waveform.size() * sizeof(float)), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, filepath.c_str(), -1, SQLITE_TRANSIENT);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::GetTrackWaveformAndBpm(const std::string& filepath, std::vector<float>& outWaveform, float& outBpm) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        outWaveform.clear();
        outBpm = 0.0f;
        if (!m_db || filepath.empty()) return false;
        const char* sql = "SELECT bpm, waveform FROM tracks WHERE filepath = ? LIMIT 1;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, filepath.c_str(), -1, SQLITE_TRANSIENT);

        bool found = false;
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            outBpm = static_cast<float>(sqlite3_column_double(stmt, 0));
            const void* blobData = sqlite3_column_blob(stmt, 1);
            int blobBytes = sqlite3_column_bytes(stmt, 1);
            if (blobData && blobBytes > 0 && (blobBytes % sizeof(float) == 0)) {
                size_t count = blobBytes / sizeof(float);
                const float* fPtr = static_cast<const float*>(blobData);
                outWaveform.assign(fPtr, fPtr + count);
                found = (count >= 100);
            }
        }
        sqlite3_finalize(stmt);
        return found;
    }

    bool LibraryDatabase::UpdateTrackFilePath(const std::string& oldPath, const std::string& newPath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || oldPath.empty() || newPath.empty()) return false;

        sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

        sqlite3_stmt* stmt = nullptr;
        const char* sqlTracks = "UPDATE tracks SET filepath = ? WHERE filepath = ?;";
        if (sqlite3_prepare_v2(m_db, sqlTracks, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, newPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, oldPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }

        const char* sqlPl = "UPDATE playlist_tracks SET filepath = ? WHERE filepath = ?;";
        if (sqlite3_prepare_v2(m_db, sqlPl, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, newPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, oldPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }

        const char* sqlHist = "UPDATE history SET filepath = ? WHERE filepath = ?;";
        if (sqlite3_prepare_v2(m_db, sqlHist, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, newPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, oldPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }

        sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
        return true;
    }

    bool LibraryDatabase::SetTrackFavorite(const std::string& filepath, bool isFavorite) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* sql = "UPDATE tracks SET is_favorite = ? WHERE filepath = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int(stmt, 1, isFavorite ? 1 : 0);
        sqlite3_bind_text(stmt, 2, filepath.c_str(), -1, SQLITE_TRANSIENT);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::DeleteTrack(const std::string& filepath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;

        sqlite3_stmt* stmtIgn = nullptr;
        if (sqlite3_prepare_v2(m_db, "INSERT OR REPLACE INTO ignored_tracks (filepath) VALUES (?);", -1, &stmtIgn, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmtIgn, 1, filepath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmtIgn);
            sqlite3_finalize(stmtIgn);
        }

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "DELETE FROM tracks WHERE filepath = ?;", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, filepath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }

        if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE filepath = ?;", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, filepath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        return true;
    }

    std::unordered_set<std::string> LibraryDatabase::GetIgnoredPaths() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::unordered_set<std::string> set;
        if (!m_db) return set;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "SELECT filepath FROM ignored_tracks;", -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const auto* txt = sqlite3_column_text(stmt, 0);
                if (txt) {
                    std::string s = reinterpret_cast<const char*>(txt);
                    std::replace(s.begin(), s.end(), '/', '\\');
                    s = CommonUtils::ToLowerUtf8(std::move(s));
                    set.insert(s);
                }
            }
            sqlite3_finalize(stmt);
        }
        return set;
    }

    bool LibraryDatabase::ClearAll() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        char* errMsg = nullptr;
        if (sqlite3_exec(m_db, "DELETE FROM tracks; DELETE FROM playlist_tracks; DELETE FROM ignored_tracks;", nullptr, nullptr, &errMsg) != SQLITE_OK) {
            sqlite3_free(errMsg);
            return false;
        }
        return true;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetAllTracks() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* selectSQL = "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks ORDER BY id ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, selectSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            return tracks;
        }

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetFavoriteTracks() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* selectSQL = "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks WHERE is_favorite = 1 ORDER BY id ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, selectSQL, -1, &stmt, nullptr) != SQLITE_OK) {
            return tracks;
        }

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = true;
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetRecentlyAddedTracks(int limit) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* sql = "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks ORDER BY id DESC LIMIT ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return tracks;
        sqlite3_bind_int(stmt, 1, limit);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetHiResTracks() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* sql =
            "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks WHERE "
            "filepath LIKE '%.flac' OR filepath LIKE '%.wav' OR filepath LIKE '%.dsf' OR "
            "filepath LIKE '%.dff' OR filepath LIKE '%.ape' OR filepath LIKE '%.alac' OR "
            "filepath LIKE '%.aiff' OR filepath LIKE '%.aif' OR filepath LIKE '%.wv' OR "
            "filepath LIKE '%.tta' ORDER BY id ASC;";

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return tracks;

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    bool LibraryDatabase::AddToHistory(const std::string& filepath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || filepath.empty()) return false;
        const char* sql = "INSERT OR REPLACE INTO history (filepath, played_at) VALUES (?, strftime('%s', 'now'));";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, filepath.c_str(), -1, SQLITE_TRANSIENT);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetHistoryTracks(int limit) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* sql =
            "SELECT t.filepath, t.title, t.artist, t.album, t.duration, t.is_favorite "
            "FROM tracks t INNER JOIN history h ON t.filepath = h.filepath "
            "ORDER BY h.played_at DESC LIMIT ?;";

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return tracks;
        sqlite3_bind_int(stmt, 1, limit);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    bool LibraryDatabase::ClearHistory() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        char* errMsg = nullptr;
        if (sqlite3_exec(m_db, "DELETE FROM history;", nullptr, nullptr, &errMsg) != SQLITE_OK) {
            sqlite3_free(errMsg);
            return false;
        }
        return true;
    }

    bool LibraryDatabase::CreatePlaylist(const std::string& name) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || name.empty()) return false;
        const char* sql = "INSERT OR IGNORE INTO playlists (name) VALUES (?);";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::RenamePlaylist(int playlistId, const std::string& newName) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db || newName.empty()) return false;
        const char* sql = "UPDATE playlists SET name = ? WHERE id = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, newName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, playlistId);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::SetPlaylistColor(int playlistId, uint32_t color) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* sql = "UPDATE playlists SET color = ? WHERE id = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(color));
        sqlite3_bind_int(stmt, 2, playlistId);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::DeletePlaylist(int playlistId) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "DELETE FROM playlists WHERE id = ?;", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, playlistId);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        if (sqlite3_prepare_v2(m_db, "DELETE FROM playlist_tracks WHERE playlist_id = ?;", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_int(stmt, 1, playlistId);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
        return true;
    }

    std::vector<PlaylistInfo> LibraryDatabase::GetAllPlaylists() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<PlaylistInfo> list;
        if (!m_db) return list;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "SELECT id, name, color, cover_path FROM playlists ORDER BY id ASC;", -1, &stmt, nullptr) != SQLITE_OK) return list;

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            PlaylistInfo info;
            info.id = sqlite3_column_int(stmt, 0);
            const auto* txt = sqlite3_column_text(stmt, 1);
            info.name = txt ? reinterpret_cast<const char*>(txt) : "";
            info.color = static_cast<uint32_t>(sqlite3_column_int64(stmt, 2));
            const auto* coverTxt = sqlite3_column_text(stmt, 3);
            info.coverPath = coverTxt ? reinterpret_cast<const char*>(coverTxt) : "";
            list.push_back(info);
        }
        sqlite3_finalize(stmt);
        return list;
    }

    bool LibraryDatabase::SetPlaylistCover(int playlistId, const std::string& coverPath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* sql = "UPDATE playlists SET cover_path = ? WHERE id = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, coverPath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, playlistId);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::AddTrackToPlaylist(int playlistId, const std::string& filepath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* sql = "INSERT OR IGNORE INTO playlist_tracks (playlist_id, filepath, order_index) VALUES (?, ?, (SELECT COALESCE(MAX(order_index), 0) + 1 FROM playlist_tracks WHERE playlist_id = ?));";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int(stmt, 1, playlistId);
        sqlite3_bind_text(stmt, 2, filepath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 3, playlistId);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    bool LibraryDatabase::RemoveTrackFromPlaylist(int playlistId, const std::string& filepath) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        const char* sql = "DELETE FROM playlist_tracks WHERE playlist_id = ? AND filepath = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int(stmt, 1, playlistId);
        sqlite3_bind_text(stmt, 2, filepath.c_str(), -1, SQLITE_TRANSIENT);
        bool success = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
        return success;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetPlaylistTracks(int playlistId) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* selectSQL =
            "SELECT t.filepath, t.title, t.artist, t.album, t.duration, t.is_favorite "
            "FROM tracks t INNER JOIN playlist_tracks pt ON t.filepath = pt.filepath "
            "WHERE pt.playlist_id = ? ORDER BY pt.order_index ASC, t.id ASC;";    

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, selectSQL, -1, &stmt, nullptr) != SQLITE_OK) return tracks;
        sqlite3_bind_int(stmt, 1, playlistId);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    bool LibraryDatabase::ExportPlaylistM3U(int playlistId, const std::string& exportPath) {
        auto tracks = GetPlaylistTracks(playlistId);
        if (tracks.empty()) return false;

        std::ofstream out(CommonUtils::Utf8ToWide(exportPath), std::ios::out | std::ios::trunc);
        if (!out.is_open()) return false;

        out << "#EXTM3U\n";
        for (const auto& t : tracks) {
            out << "#EXTINF:" << t.durationSeconds << "," << t.artist << " - " << t.title << "\n";
            out << t.filepath << "\n";
        }
        out.close();
        return true;
    }

    bool LibraryDatabase::UpdatePlaylistOrder(int playlistId, const std::vector<std::string>& filepaths) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        if (!m_db) return false;
        sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
        const char* sql = "UPDATE playlist_tracks SET order_index = ? WHERE playlist_id = ? AND filepath = ?;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            for (size_t i = 0; i < filepaths.size(); ++i) {
                sqlite3_bind_int(stmt, 1, static_cast<int>(i));
                sqlite3_bind_int(stmt, 2, playlistId);
                sqlite3_bind_text(stmt, 3, filepaths[i].c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(stmt);
                sqlite3_reset(stmt);
            }
            sqlite3_finalize(stmt);
        }
        sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, nullptr);
        return true;
    }

    std::vector<AlbumInfo> LibraryDatabase::GetAlbums() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<AlbumInfo> albums;
        if (!m_db) return albums;

        const char* sql = "SELECT album, MAX(artist), COUNT(id), SUM(duration), MIN(filepath) FROM tracks GROUP BY album ORDER BY album ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return albums;
        }

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            AlbumInfo info;
            const auto* txtAlbum = sqlite3_column_text(stmt, 0);
            info.albumName = txtAlbum ? reinterpret_cast<const char*>(txtAlbum) : "Unknown Album";

            const auto* txtArtist = sqlite3_column_text(stmt, 1);
            info.artist = txtArtist ? reinterpret_cast<const char*>(txtArtist) : "Unknown Artist";

            info.trackCount = sqlite3_column_int(stmt, 2);
            info.totalDuration = sqlite3_column_int(stmt, 3);

            const auto* txtPath = sqlite3_column_text(stmt, 4);
            info.coverTrackPath = txtPath ? reinterpret_cast<const char*>(txtPath) : "";

            albums.push_back(info);
        }

        sqlite3_finalize(stmt);
        return albums;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetTracksByAlbum(const std::string& albumName) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* sql = "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks WHERE album = ? ORDER BY filepath ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return tracks;
        }

        sqlite3_bind_text(stmt, 1, albumName.c_str(), -1, SQLITE_TRANSIENT);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };

            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }

        sqlite3_finalize(stmt);
        return tracks;
    }

    std::vector<ArtistInfo> LibraryDatabase::GetArtists() {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<ArtistInfo> artists;
        if (!m_db) return artists;

        const char* sql = "SELECT artist, COUNT(id), SUM(duration), MIN(filepath) FROM tracks GROUP BY artist ORDER BY artist ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return artists;

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            ArtistInfo info;
            const auto* txtArtist = sqlite3_column_text(stmt, 0);
            info.artistName = txtArtist ? reinterpret_cast<const char*>(txtArtist) : "Unknown Artist";
            info.trackCount = sqlite3_column_int(stmt, 1);
            info.totalDuration = sqlite3_column_int(stmt, 2);
            const auto* txtPath = sqlite3_column_text(stmt, 3);
            info.coverTrackPath = txtPath ? reinterpret_cast<const char*>(txtPath) : "";
            artists.push_back(info);
        }
        sqlite3_finalize(stmt);
        return artists;
    }

    std::vector<TrackMetadata> LibraryDatabase::GetTracksByArtist(const std::string& artistName) {
        std::lock_guard<std::mutex> lock(m_dbMutex);
        std::vector<TrackMetadata> tracks;
        if (!m_db) return tracks;

        const char* sql = "SELECT filepath, title, artist, album, duration, is_favorite FROM tracks WHERE artist = ? ORDER BY album ASC, filepath ASC;";
        sqlite3_stmt* stmt = nullptr;

        if (sqlite3_prepare_v2(m_db, sql, -1, &stmt, nullptr) != SQLITE_OK) return tracks;
        sqlite3_bind_text(stmt, 1, artistName.c_str(), -1, SQLITE_TRANSIENT);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            TrackMetadata track;
            auto extractString = [](sqlite3_stmt* s, int col) -> std::string {
                const auto* txt = sqlite3_column_text(s, col);
                return txt ? reinterpret_cast<const char*>(txt) : "";
                };
            track.filepath = extractString(stmt, 0);
            track.title = extractString(stmt, 1);
            track.artist = extractString(stmt, 2);
            track.album = extractString(stmt, 3);
            track.durationSeconds = sqlite3_column_int(stmt, 4);
            track.isFavorite = (sqlite3_column_int(stmt, 5) == 1);
            tracks.push_back(track);
        }
        sqlite3_finalize(stmt);
        return tracks;
    }
}