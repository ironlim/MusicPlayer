#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace Audio {

    struct TrackMetadata {
        std::string filepath;
        std::string title;
        std::string artist;
        std::string album;
        int durationSeconds{ 0 };
        bool isFavorite{ false };
        int status{ 0 };
        std::string errorMsg;
        float replayGainDb{ 0.0f };
    };

    struct ExtendedTrackProperties {
        std::string title;
        std::string artist;
        std::string album;
        std::string albumArtist;
        std::string genre;
        std::string year;
        std::string trackNumber;
        std::string duration;
        std::string bitrate;
        std::string sampleRate;
        std::string channels;
        std::string fileType;
        std::string fileSize;
        std::string filePath;
    };

    class MetadataReader {
    public:
        static TrackMetadata Read(const std::string& filepath);
        static ExtendedTrackProperties ReadExtendedProperties(const std::string& filepath);
        static std::vector<TrackMetadata> ScanDirectory(const std::string& dirPath, bool recursive = false);
        static std::vector<TrackMetadata> ParseCueFile(const std::string& cuePath);
        static bool IsSupportedAudioFile(const std::string& filepath);
        static std::vector<uint8_t> ExtractAlbumArt(const std::string& filepath);
        static std::vector<uint8_t> ExtractVideoThumbnail(const std::string& filepath);
        static bool EmbedAlbumArt(const std::string& filepath, const std::vector<uint8_t>& imageBytes, const std::string& mimeType = "image/jpeg");
        static bool WriteMetadata(const std::string& filepath, const std::string& title, const std::string& artist, const std::string& album);
    };

}