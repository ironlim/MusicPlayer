#define TAGLIB_STATIC
#include "MetadataReader.h"
#include "../Core/LocalizationManager.h"  
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/mpegfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4item.h>
#include <taglib/tfilestream.h>
#include <taglib/tfile.h>
#include <taglib/tpropertymap.h>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <windows.h>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
}

namespace Audio {

    static std::wstring Utf8ToWide(const std::string& str) {
        if (str.empty()) return L"";
        int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
        std::wstring wstr(size, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
        if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
        return wstr;
    }

    static std::string WideToUtf8(const std::wstring& wstr) {
        if (wstr.empty()) return "";
        int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string str(size, 0);
        WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &str[0], size, nullptr, nullptr);
        if (!str.empty() && str.back() == L'\0') str.pop_back();
        return str;
    }

    bool MetadataReader::IsSupportedAudioFile(const std::string& filepath) {
        try {
            if (filepath.rfind("http://", 0) == 0 || filepath.rfind("https://", 0) == 0 ||
                filepath.rfind("rtsp://", 0) == 0 || filepath.rfind("rtmp://", 0) == 0) {
                return true;
            }

            std::filesystem::path p(Utf8ToWide(filepath));
            std::string ext = WideToUtf8(p.extension().wstring());
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            return ext == ".mp3" || ext == ".flac" || ext == ".wav" ||
                ext == ".aac" || ext == ".ogg" || ext == ".m4a" ||
                ext == ".wma" || ext == ".opus" || ext == ".ape" || ext == ".cue" ||
                ext == ".alac" || ext == ".aiff" || ext == ".aif" || ext == ".mka" ||
                ext == ".wv" || ext == ".tta" || ext == ".ac3" || ext == ".dts" ||
                ext == ".mp2" || ext == ".m4r" || ext == ".dsf" || ext == ".dff" ||
                ext == ".mp4" || ext == ".mkv" || ext == ".avi" || ext == ".mov" ||
                ext == ".flv" || ext == ".wmv" || ext == ".webm" || ext == ".m4v" || ext == ".ts";
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::IsSupportedAudioFile] Exception: ") + e.what() + "\n").c_str());
            return false;
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::IsSupportedAudioFile] Unknown exception occurred.\n");
            return false;
        }
    }

    std::vector<TrackMetadata> MetadataReader::ParseCueFile(const std::string& cuePath) {
        std::vector<TrackMetadata> tracks;
        try {
            std::ifstream in(Utf8ToWide(cuePath));
            if (!in.is_open()) return tracks;

            std::filesystem::path cueFsPath(Utf8ToWide(cuePath));
            std::filesystem::path cueDir = cueFsPath.parent_path();

            std::string line;
            std::string globalPerformer = Loc::Get("UI_UNKNOWN_ARTIST");
            std::string globalAlbum = Loc::Get("UI_UNKNOWN_ALBUM");
            std::string targetAudioFile;

            struct RawCueTrack {
                int number{ 0 };
                std::string title;
                std::string performer;
                double startTime{ 0.0 };
            };
            std::vector<RawCueTrack> rawTracks;
            RawCueTrack currentTrack;
            bool inTrack = false;

            auto trimQuotes = [](std::string s) -> std::string {
                while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\"')) s.erase(s.begin());
                while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t' || s.back() == '\"')) s.pop_back();
                return s;
                };

            while (std::getline(in, line)) {
                while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.erase(line.begin());
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
                if (line.empty()) continue;

                if (line.rfind("FILE ", 0) == 0) {
                    size_t firstQuote = line.find('\"');
                    size_t lastQuote = line.rfind('\"');
                    if (firstQuote != std::string::npos && lastQuote != std::string::npos && lastQuote > firstQuote) {
                        targetAudioFile = line.substr(firstQuote + 1, lastQuote - firstQuote - 1);
                    }
                    else {
                        size_t space = line.find(' ', 5);
                        targetAudioFile = line.substr(5, space - 5);
                    }
                }
                else if (line.rfind("PERFORMER ", 0) == 0) {
                    std::string perf = trimQuotes(line.substr(10));
                    if (!inTrack) globalPerformer = perf;
                    else currentTrack.performer = perf;
                }
                else if (line.rfind("TITLE ", 0) == 0) {
                    std::string tit = trimQuotes(line.substr(6));
                    if (!inTrack) globalAlbum = tit;
                    else currentTrack.title = tit;
                }
                else if (line.rfind("TRACK ", 0) == 0) {
                    if (inTrack) {
                        rawTracks.push_back(currentTrack);
                    }
                    inTrack = true;
                    currentTrack = RawCueTrack();
                    std::istringstream ss(line.substr(6));
                    ss >> currentTrack.number;
                    currentTrack.performer = globalPerformer;
                }
                else if (line.rfind("INDEX 01 ", 0) == 0 && inTrack) {
                    std::string timeStr = trimQuotes(line.substr(9));
                    int mm = 0, ss = 0, ff = 0;
                    if (sscanf_s(timeStr.c_str(), "%d:%d:%d", &mm, &ss, &ff) == 3) {
                        currentTrack.startTime = mm * 60.0 + ss + (ff / 75.0);
                    }
                }
            }
            if (inTrack) {
                rawTracks.push_back(currentTrack);
            }
            in.close();

            if (rawTracks.empty()) return tracks;

            std::filesystem::path fullAudioPath = cueDir / Utf8ToWide(targetAudioFile);
            std::error_code ec;
            if (!std::filesystem::exists(fullAudioPath, ec) || ec) {
                for (const auto& entry : std::filesystem::directory_iterator(cueDir, ec)) {
                    if (entry.is_regular_file(ec)) {
                        std::string ext = WideToUtf8(entry.path().extension().wstring());
                        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                        if (ext == ".flac" || ext == ".ape" || ext == ".wav" || ext == ".mp3" || ext == ".m4a") {
                            fullAudioPath = entry.path();
                            break;
                        }
                    }
                }
            }

            std::string fullAudioPathUtf8 = WideToUtf8(fullAudioPath.wstring());
            int totalAudioDuration = 0;
            try {
                TagLib::FileName fn(fullAudioPath.c_str());
                TagLib::FileRef f(fn);
                if (!f.isNull() && f.audioProperties()) {
                    totalAudioDuration = f.audioProperties()->lengthInSeconds();
                }
            }
            catch (const std::exception& e) {
                OutputDebugStringA((std::string("[MetadataReader::ParseCueFile AudioProp] Exception: ") + e.what() + "\n").c_str());
            }
            catch (...) {
                OutputDebugStringA("[MetadataReader::ParseCueFile AudioProp] Unknown exception occurred.\n");
            }

            for (size_t i = 0; i < rawTracks.size(); ++i) {
                TrackMetadata meta;
                double start = rawTracks[i].startTime;
                double end = (i + 1 < rawTracks.size()) ? rawTracks[i + 1].startTime : static_cast<double>(totalAudioDuration);
                if (end < start) end = start + 180.0;

                char uri[1024];
                snprintf(uri, sizeof(uri), "%s?cue_start=%.3f&cue_end=%.3f&track=%d", fullAudioPathUtf8.c_str(), start, end, rawTracks[i].number);
                meta.filepath = uri;
                meta.title = rawTracks[i].title.empty() ? ("Track " + std::to_string(rawTracks[i].number)) : rawTracks[i].title;
                meta.artist = rawTracks[i].performer.empty() ? globalPerformer : rawTracks[i].performer;
                meta.album = globalAlbum;
                meta.durationSeconds = static_cast<int>((std::max)(1.0, end - start));
                tracks.push_back(meta);
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::ParseCueFile] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::ParseCueFile] Unknown exception occurred.\n");
        }
        return tracks;
    }

    ExtendedTrackProperties MetadataReader::ReadExtendedProperties(const std::string& filepath) {
        ExtendedTrackProperties props;
        props.filePath = filepath;

        try {
            std::wstring wpath = Utf8ToWide(filepath);
            std::filesystem::path p(wpath);
            std::error_code ec;

            props.fileType = WideToUtf8(p.extension().wstring());
            if (props.fileType.empty()) props.fileType = "Unknown";

            if (std::filesystem::exists(p, ec) && !ec) {
                uintmax_t bytes = std::filesystem::file_size(p, ec);
                if (!ec) {
                    float mb = static_cast<float>(bytes) / (1024.0f * 1024.0f);
                    char szBuf[64];
                    snprintf(szBuf, sizeof(szBuf), "%.2f MB (%ju bytes)", mb, bytes);
                    props.fileSize = szBuf;
                }
            }

            TagLib::FileName fileName(wpath.c_str());
            TagLib::FileRef f(fileName);

            if (!f.isNull() && f.tag()) {
                TagLib::Tag* tag = f.tag();
                props.title = tag->title().toCString(true);
                props.artist = tag->artist().toCString(true);
                props.album = tag->album().toCString(true);
                props.genre = tag->genre().toCString(true);
                if (tag->year() > 0) props.year = std::to_string(tag->year());
                if (tag->track() > 0) props.trackNumber = std::to_string(tag->track());
            }

            if (!f.isNull() && f.audioProperties()) {
                TagLib::AudioProperties* ap = f.audioProperties();
                int sec = ap->lengthInSeconds();
                int h = sec / 3600;
                int m = (sec % 3600) / 60;
                int s = sec % 60;
                char durBuf[64];
                if (h > 0) snprintf(durBuf, sizeof(durBuf), "%d:%02d:%02d", h, m, s);
                else snprintf(durBuf, sizeof(durBuf), "%02d:%02d", m, s);
                props.duration = durBuf;

                if (ap->bitrate() > 0) {
                    props.bitrate = std::to_string(ap->bitrate()) + " kbps";
                }
                if (ap->sampleRate() > 0) {
                    props.sampleRate = std::to_string(ap->sampleRate()) + " Hz";
                }
                props.channels = (ap->channels() == 2) ? "2 (Stereo)" : (ap->channels() == 1 ? "1 (Mono)" : std::to_string(ap->channels()) + " channels");
            }

            if (props.title.empty()) {
                props.title = WideToUtf8(p.stem().wstring());
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::ReadExtendedProperties] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::ReadExtendedProperties] Unknown exception occurred.\n");
        }

        if (props.title.empty()) props.title = "-";
        if (props.artist.empty()) props.artist = "-";
        if (props.album.empty()) props.album = "-";
        if (props.albumArtist.empty()) props.albumArtist = props.artist;
        if (props.genre.empty()) props.genre = "-";
        if (props.year.empty()) props.year = "-";
        if (props.trackNumber.empty()) props.trackNumber = "-";
        if (props.duration.empty()) props.duration = "--:--";
        if (props.bitrate.empty()) props.bitrate = "-";
        if (props.fileSize.empty()) props.fileSize = "-";

        return props;
    }

    TrackMetadata MetadataReader::Read(const std::string& filepath) {
        TrackMetadata data;
        data.filepath = filepath;

        if (filepath.rfind("http://", 0) == 0 || filepath.rfind("https://", 0) == 0 ||
            filepath.rfind("rtsp://", 0) == 0 || filepath.rfind("rtmp://", 0) == 0) {
            data.title = "Network Live Stream";
            data.artist = "Online Audio / WebDAV";
            data.album = "Internet Stream";
            data.durationSeconds = 0;
            return data;
        }

        try {
            std::wstring wpath = Utf8ToWide(filepath);
            std::filesystem::path p(wpath);
            std::string ext = WideToUtf8(p.extension().wstring());
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            if (ext == ".cue") {
                auto cueList = ParseCueFile(filepath);
                if (!cueList.empty()) {
                    return cueList.front();
                }
            }

            TagLib::FileName fileName(wpath.c_str());
            TagLib::FileRef f(fileName);

            if (!f.isNull() && f.tag()) {
                TagLib::Tag* tag = f.tag();
                data.title = tag->title().toCString(true);
                data.artist = tag->artist().toCString(true);
                data.album = tag->album().toCString(true);
            }

            if (!f.isNull() && f.file()) {
                auto properties = f.file()->properties();
                if (properties.contains("REPLAYGAIN_TRACK_GAIN")) {
                    std::string rgStr = properties["REPLAYGAIN_TRACK_GAIN"].front().to8Bit(true);
                    try { data.replayGainDb = std::stof(rgStr); }
                    catch (...) {}
                }
            }

            if (!f.isNull() && f.audioProperties()) {
                data.durationSeconds = f.audioProperties()->lengthInSeconds();
            }

            if (data.title.empty()) {
                data.title = WideToUtf8(p.stem().wstring());
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader] Unknown exception occurred.\n");
        }

        if (data.title.empty()) { data.title = Loc::Get("UI_UNKNOWN_TITLE"); }
        if (data.artist.empty()) { data.artist = Loc::Get("UI_UNKNOWN_ARTIST"); }
        if (data.album.empty()) { data.album = Loc::Get("UI_UNKNOWN_ALBUM"); }

        return data;
    }

    std::vector<TrackMetadata> MetadataReader::ScanDirectory(const std::string& dirPath, bool recursive) {
        std::vector<TrackMetadata> results;
        try {
            std::error_code ec;
            std::filesystem::path rootPath(Utf8ToWide(dirPath));
            if (!std::filesystem::exists(rootPath, ec) || !std::filesystem::is_directory(rootPath, ec) || ec) {
                return results;
            }

            auto processEntry = [&](const std::filesystem::directory_entry& entry) {
                std::error_code fileEc;
                if (entry.is_regular_file(fileEc) && !fileEc) {
                    std::string pathStr = WideToUtf8(entry.path().wstring());
                    std::string ext = WideToUtf8(entry.path().extension().wstring());
                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                    if (ext == ".cue") {
                        auto cueTracks = ParseCueFile(pathStr);
                        results.insert(results.end(), cueTracks.begin(), cueTracks.end());
                    }
                    else if (IsSupportedAudioFile(pathStr)) {
                        results.push_back(Read(pathStr));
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
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::ScanDirectory] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::ScanDirectory] Unknown exception occurred.\n");
        }
        return results;
    }

    std::vector<uint8_t> MetadataReader::ExtractAlbumArt(const std::string& filepath) {
        if (filepath.rfind("http://", 0) == 0 || filepath.rfind("https://", 0) == 0) {
            return {};
        }

        std::wstring wpath = Utf8ToWide(filepath);
        std::filesystem::path p(wpath);
        std::string ext = WideToUtf8(p.extension().wstring());
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        try {
            TagLib::FileName fileName(wpath.c_str());

            if (ext == ".mp3") {
                TagLib::MPEG::File file(fileName);
                if (file.isValid() && file.ID3v2Tag()) {
                    TagLib::ID3v2::Tag* id3v2 = file.ID3v2Tag();
                    auto frameList = id3v2->frameListMap()["APIC"];
                    if (!frameList.isEmpty()) {
                        auto* picFrame = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(frameList.front());
                        if (picFrame) {
                            const TagLib::ByteVector& data = picFrame->picture();
                            return std::vector<uint8_t>(data.data(), data.data() + data.size());
                        }
                    }
                }
            }
            else if (ext == ".flac") {
                TagLib::FLAC::File file(fileName);
                if (file.isValid()) {
                    auto picList = file.pictureList();
                    if (!picList.isEmpty()) {
                        const TagLib::ByteVector& data = picList.front()->data();
                        return std::vector<uint8_t>(data.data(), data.data() + data.size());
                    }
                }
            }
            else if (ext == ".m4a" || ext == ".mp4") {
                TagLib::MP4::File file(fileName);
                if (file.isValid() && file.tag()) {
                    auto items = file.tag()->itemMap();
                    if (items.contains("covr")) {
                        TagLib::MP4::CoverArtList covers = items["covr"].toCoverArtList();
                        if (!covers.isEmpty()) {
                            const TagLib::ByteVector& data = covers.front().data();
                            return std::vector<uint8_t>(data.data(), data.data() + data.size());
                        }
                    }
                }
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::ExtractAlbumArt] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::ExtractAlbumArt] Unknown exception occurred.\n");
        }

        if (ext == ".mp4" || ext == ".mkv" || ext == ".avi" || ext == ".mov" ||
            ext == ".flv" || ext == ".wmv" || ext == ".webm" || ext == ".m4v" || ext == ".ts") {
            return ExtractVideoThumbnail(filepath);
        }

        return {};
    }

    std::vector<uint8_t> MetadataReader::ExtractVideoThumbnail(const std::string& filepath) {
        try {
            AVFormatContext* fmtCtx = nullptr;
            if (avformat_open_input(&fmtCtx, filepath.c_str(), nullptr, nullptr) < 0) {
                return {};
            }
            if (avformat_find_stream_info(fmtCtx, nullptr) < 0) {
                avformat_close_input(&fmtCtx);
                return {};
            }

            const AVCodec* codec = nullptr;
            int videoStreamIdx = av_find_best_stream(fmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
            if (videoStreamIdx < 0 || !codec) {
                avformat_close_input(&fmtCtx);
                return {};
            }

            AVCodecContext* codecCtx = avcodec_alloc_context3(codec);
            if (!codecCtx) {
                avformat_close_input(&fmtCtx);
                return {};
            }
            if (avcodec_parameters_to_context(codecCtx, fmtCtx->streams[videoStreamIdx]->codecpar) < 0 ||
                avcodec_open2(codecCtx, codec, nullptr) < 0) {
                avcodec_free_context(&codecCtx);
                avformat_close_input(&fmtCtx);
                return {};
            }

            int64_t targetTs = (fmtCtx->duration > AV_TIME_BASE) ? (AV_TIME_BASE) : 0;
            av_seek_frame(fmtCtx, -1, targetTs, AVSEEK_FLAG_BACKWARD);

            AVPacket* pkt = av_packet_alloc();
            AVFrame* frame = av_frame_alloc();
            bool gotFrame = false;

            while (av_read_frame(fmtCtx, pkt) >= 0) {
                if (pkt->stream_index == videoStreamIdx) {
                    if (avcodec_send_packet(codecCtx, pkt) == 0) {
                        if (avcodec_receive_frame(codecCtx, frame) == 0) {
                            gotFrame = true;
                            av_packet_unref(pkt);
                            break;
                        }
                    }
                }
                av_packet_unref(pkt);
            }

            av_packet_free(&pkt);

            if (!gotFrame || frame->width <= 0 || frame->height <= 0) {
                av_frame_free(&frame);
                avcodec_free_context(&codecCtx);
                avformat_close_input(&fmtCtx);
                return {};
            }

            int width = frame->width;
            int height = frame->height;
            int rowPitch = (width * 3 + 3) & ~3;
            int imageSize = rowPitch * height;
            int fileSize = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + imageSize;

            std::vector<uint8_t> bmpData(fileSize, 0);
            BITMAPFILEHEADER* bfh = reinterpret_cast<BITMAPFILEHEADER*>(bmpData.data());
            BITMAPINFOHEADER* bih = reinterpret_cast<BITMAPINFOHEADER*>(bmpData.data() + sizeof(BITMAPFILEHEADER));

            bfh->bfType = 0x4D42;  
            bfh->bfSize = fileSize;
            bfh->bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);

            bih->biSize = sizeof(BITMAPINFOHEADER);
            bih->biWidth = width;
            bih->biHeight = height;
            bih->biPlanes = 1;
            bih->biBitCount = 24;
            bih->biCompression = BI_RGB;
            bih->biSizeImage = imageSize;

            if (!frame->data[0] || frame->linesize[0] <= 0) {
                av_frame_free(&frame);
                avcodec_free_context(&codecCtx);
                avformat_close_input(&fmtCtx);
                return {};
            }

            AVPixelFormat pixFmt = static_cast<AVPixelFormat>(frame->format);
            bool isNV12 = (pixFmt == AV_PIX_FMT_NV12 || pixFmt == AV_PIX_FMT_NV21);
            bool isPlanarYUV = (pixFmt == AV_PIX_FMT_YUV420P || pixFmt == AV_PIX_FMT_YUVJ420P ||
                pixFmt == AV_PIX_FMT_YUV422P || pixFmt == AV_PIX_FMT_YUVJ422P ||
                pixFmt == AV_PIX_FMT_YUV444P || pixFmt == AV_PIX_FMT_YUVJ444P);

            uint8_t* pixelDst = bmpData.data() + bfh->bfOffBits;
            uint8_t* yPlane = frame->data[0];
            uint8_t* uPlane = frame->data[1];
            uint8_t* vPlane = frame->data[2];
            int yStride = frame->linesize[0];
            int uStride = frame->linesize[1];
            int vStride = frame->linesize[2];

            int shiftX = (pixFmt == AV_PIX_FMT_YUV444P || pixFmt == AV_PIX_FMT_YUVJ444P) ? 0 : 1;
            int shiftY = (pixFmt == AV_PIX_FMT_YUV420P || pixFmt == AV_PIX_FMT_YUVJ420P || isNV12) ? 1 : 0;

            for (int y = 0; y < height; ++y) {
                int srcY = height - 1 - y;
                uint8_t* rowOut = pixelDst + y * rowPitch;
                for (int x = 0; x < width; ++x) {
                    int yVal = yPlane[srcY * yStride + x];
                    int uVal = 128;
                    int vVal = 128;

                    if (isPlanarYUV && uPlane && vPlane) {
                        uVal = uPlane[(srcY >> shiftY) * uStride + (x >> shiftX)];
                        vVal = vPlane[(srcY >> shiftY) * vStride + (x >> shiftX)];
                    }
                    else if (isNV12 && uPlane) {
                        int uvIdx = (srcY >> 1) * uStride + ((x >> 1) << 1);
                        if (pixFmt == AV_PIX_FMT_NV12) {
                            uVal = uPlane[uvIdx];
                            vVal = uPlane[uvIdx + 1];
                        }
                        else {
                            vVal = uPlane[uvIdx];
                            uVal = uPlane[uvIdx + 1];
                        }
                    }

                    int c = yVal - 16;
                    int d = uVal - 128;
                    int e = vVal - 128;

                    int r = (298 * c + 409 * e + 128) >> 8;
                    int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
                    int b = (298 * c + 516 * d + 128) >> 8;

                    rowOut[x * 3 + 0] = static_cast<uint8_t>((std::clamp)(b, 0, 255));
                    rowOut[x * 3 + 1] = static_cast<uint8_t>((std::clamp)(g, 0, 255));
                    rowOut[x * 3 + 2] = static_cast<uint8_t>((std::clamp)(r, 0, 255));
                }
            }

            av_frame_free(&frame);
            avcodec_free_context(&codecCtx);
            avformat_close_input(&fmtCtx);

            return bmpData;
        }
        catch (...) {
            return {};
        }
    }

    bool MetadataReader::WriteMetadata(const std::string& filepath, const std::string& title, const std::string& artist, const std::string& album) {
        try {
            std::wstring wpath = Utf8ToWide(filepath);
            TagLib::FileName fileName(wpath.c_str());
            TagLib::FileRef f(fileName);
            if (!f.isNull() && f.tag()) {
                TagLib::Tag* tag = f.tag();
                tag->setTitle(TagLib::String(title, TagLib::String::UTF8));
                tag->setArtist(TagLib::String(artist, TagLib::String::UTF8));
                tag->setAlbum(TagLib::String(album, TagLib::String::UTF8));
                return f.save();
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::WriteMetadata] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::WriteMetadata] Unknown exception occurred.\n");
        }
        return false;
    }

    bool MetadataReader::EmbedAlbumArt(const std::string& filepath, const std::vector<uint8_t>& imageBytes, const std::string& mimeType) {
        if (filepath.empty() || imageBytes.empty()) return false;
        try {
            std::wstring wpath = Utf8ToWide(filepath);
            std::filesystem::path p(wpath);
            std::string ext = WideToUtf8(p.extension().wstring());
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            TagLib::FileName fileName(wpath.c_str());

            if (ext == ".mp3") {
                TagLib::MPEG::File file(fileName);
                if (file.isValid()) {
                    TagLib::ID3v2::Tag* tag = file.ID3v2Tag(true);
                    if (tag) {
                        tag->removeFrames("APIC");
                        auto* frame = new TagLib::ID3v2::AttachedPictureFrame();
                        frame->setMimeType(mimeType == "image/png" ? "image/png" : "image/jpeg");
                        frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
                        frame->setPicture(TagLib::ByteVector(reinterpret_cast<const char*>(imageBytes.data()), static_cast<unsigned int>(imageBytes.size())));
                        tag->addFrame(frame);
                        return file.save();
                    }
                }
            }
            else if (ext == ".flac") {
                TagLib::FLAC::File file(fileName);
                if (file.isValid()) {
                    file.removePictures();
                    auto* pic = new TagLib::FLAC::Picture();
                    pic->setMimeType(mimeType == "image/png" ? "image/png" : "image/jpeg");
                    pic->setType(TagLib::FLAC::Picture::FrontCover);
                    pic->setData(TagLib::ByteVector(reinterpret_cast<const char*>(imageBytes.data()), static_cast<unsigned int>(imageBytes.size())));
                    file.addPicture(pic);
                    return file.save();
                }
            }
            else if (ext == ".m4a" || ext == ".mp4") {
                TagLib::MP4::File file(fileName);
                if (file.isValid() && file.tag()) {
                    TagLib::MP4::CoverArt::Format fmt = (mimeType == "image/png") ? TagLib::MP4::CoverArt::PNG : TagLib::MP4::CoverArt::JPEG;
                    TagLib::MP4::CoverArt coverArt(fmt, TagLib::ByteVector(reinterpret_cast<const char*>(imageBytes.data()), static_cast<unsigned int>(imageBytes.size())));
                    TagLib::MP4::CoverArtList list;
                    list.append(coverArt);
                    file.tag()->setItem("covr", TagLib::MP4::Item(list));
                    return file.save();
                }
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[MetadataReader::EmbedAlbumArt] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[MetadataReader::EmbedAlbumArt] Unknown exception occurred.\n");
        }
        return false;
    }

}