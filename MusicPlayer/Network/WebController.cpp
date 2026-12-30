#include "WebController.h"
#include "../httplib.h"
#include <nlohmann/json.hpp>
#include "../Audio/AudioEngine.h"
#include "../Audio/FFmpegDecoder.h"
#include "../UI/UIRenderer.h"
#include "../Utils/MetadataReader.h"
#include "../Database/LibraryDatabase.h"
#include "../Core/ConfigManager.h"

namespace Audio {

    WebController::WebController() {}

    WebController::~WebController() {
        Stop();
    }

    void WebController::UpdateSecurity(const std::string& authToken, bool allowShutdown) {
        {
            std::lock_guard<std::mutex> lock(m_authMutex);
            m_authToken = authToken;
        }
        m_allowShutdown.store(allowShutdown, std::memory_order_release);
    }

    void WebController::Start(WebCommandQueue* commandQueue, AudioEngine* engine, FFmpegDecoder* decoder, UIRenderer* ui, LibraryDatabase* db, int port, const std::string& authToken, bool allowShutdown) {
        if (m_isRunning.load()) return;

        m_commandQueue = commandQueue;
        UpdateSecurity(authToken, allowShutdown);
        m_server = new httplib::Server();

        std::string webrootPath = ConfigManager::GetAppDataDirectory() + "\\assets\\webroot";
        m_server->set_mount_point("/", webrootPath.c_str());

        auto checkAuth = [this](const httplib::Request& req, httplib::Response& res) -> bool {
            std::string expected;
            {
                std::lock_guard<std::mutex> lock(m_authMutex);
                expected = m_authToken;
            }
            if (expected.empty()) return true;

            if (req.get_header_value("X-Auth-Token") == expected) return true;
            if (req.has_param("token") && req.get_param_value("token") == expected) return true;

            res.status = 401;
            res.set_content("{\"status\":\"unauthorized\"}", "application/json");
            return false;
            };

        m_server->Get("/api/library/tracks", [db, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (!db) { res.status = 500; return; }
            try {
                auto tracks = db->GetAllTracks();
                nlohmann::json j = nlohmann::json::array();
                for (const auto& t : tracks) {
                    j.push_back({
                        {"filepath", t.filepath},
                        {"title", t.title.empty() ? "Unknown" : t.title},
                        {"artist", t.artist.empty() ? "Unknown" : t.artist},
                        {"album", t.album.empty() ? "Unknown" : t.album},
                        {"duration", t.durationSeconds}
                        });
                }
                res.set_content(j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), "application/json");
            }
            catch (...) {
                res.status = 500;
                res.set_content("[]", "application/json");
            }
            });

        m_server->Post("/api/dsp/eq", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("band") && req.has_param("gain") && m_commandQueue) {
                try {
                    int band = std::stoi(req.get_param_value("band"));
                    double gain = std::stod(req.get_param_value("gain"));
                    m_commandQueue->Enqueue({ WebCommandType::SetEQ, "", gain, band });
                }
                catch (...) {}
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/dsp/speed", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("val") && m_commandQueue) {
                try {
                    double speed = std::stod(req.get_param_value("val"));
                    m_commandQueue->Enqueue({ WebCommandType::SetSpeed, "", speed, 0 });
                }
                catch (...) {}
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/cloud/download", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("url") && m_commandQueue) {
                std::string url = req.get_param_value("url");
                m_commandQueue->Enqueue({ WebCommandType::CloudDownload, url, 0.0, 0 });
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/dsp/preset", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("idx") && m_commandQueue) {
                try {
                    int idx = std::stoi(req.get_param_value("idx"));
                    m_commandQueue->Enqueue({ WebCommandType::SetEQPreset, "", 0.0, idx });
                }
                catch (...) {}
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/mode", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::TogglePlayMode, "", 0.0, 0 });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/favorite", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::ToggleFavorite, "", 0.0, 0 });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/shutdown", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (!m_allowShutdown.load(std::memory_order_acquire)) {
                res.status = 403;
                res.set_content("{\"status\":\"forbidden\",\"error\":\"Remote shutdown disabled\"}", "application/json");
                return;
            }
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::Shutdown, "", 0.0, 0 });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Get("/api/ping", [](const httplib::Request& req, httplib::Response& res) {
            res.set_content("{\"status\":\"ok\", \"message\":\"Ironlim Web Control Active\"}", "application/json");
            });

        m_server->Get("/api/state", [engine, decoder, ui, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            nlohmann::json j;
            j["isPlaying"] = (engine->GetState() == EngineState::Playing);
            j["volume"] = engine->GetMasterVolume();
            j["position"] = decoder->GetCurrentPositionInSeconds();
            j["duration"] = decoder->GetDurationInSeconds();

            auto track = ui->GetCurrentPlayingTrack();
            j["title"] = track.title;
            j["artist"] = track.artist;
            j["album"] = track.album;
            j["filepath"] = track.filepath;
            j["isFavorite"] = track.isFavorite;
            j["playMode"] = static_cast<int>(ui->GetPlayMode());
            j["speed"] = decoder->GetPlaybackSpeed();
            j["eqPreset"] = ui->GetCurrentEqPreset();

            nlohmann::json eqArray = nlohmann::json::array();
            for (int i = 0; i < 10; ++i) {
                eqArray.push_back(engine->GetEQBand(i));
            }
            j["eq"] = eqArray;

            res.set_content(j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), "application/json");
            });

        m_server->Get("/api/art", [ui, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            auto track = ui->GetCurrentPlayingTrack();
            if (track.filepath.empty()) {
                res.status = 404;
                return;
            }
            std::string actualPath = track.filepath;
            size_t cuePos = actualPath.find("?cue_start=");
            if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
            auto imageBytes = MetadataReader::ExtractAlbumArt(actualPath);
            if (!imageBytes.empty()) {
                res.set_content(reinterpret_cast<const char*>(imageBytes.data()), imageBytes.size(), "image/jpeg");
            }
            else {
                res.status = 404;
            }
            });

        m_server->Get("/api/silent.wav", [](const httplib::Request& req, httplib::Response& res) {
            uint32_t sampleRate = 22050;
            uint16_t channels = 1;
            uint16_t bitsPerSample = 16;
            uint32_t durationSec = 5;
            uint32_t dataSize = sampleRate * channels * (bitsPerSample / 8) * durationSec;
            uint32_t fileSize = 36 + dataSize;

            std::vector<uint8_t> wav(44 + dataSize, 0);
            std::memcpy(&wav[0], "RIFF", 4);
            std::memcpy(&wav[4], &fileSize, 4);
            std::memcpy(&wav[8], "WAVEfmt ", 8);
            uint32_t sub1 = 16; uint16_t fmt = 1;
            std::memcpy(&wav[16], &sub1, 4);
            std::memcpy(&wav[20], &fmt, 2);
            std::memcpy(&wav[22], &channels, 2);
            std::memcpy(&wav[24], &sampleRate, 4);
            uint32_t byteRate = sampleRate * channels * (bitsPerSample / 8);
            uint16_t blockAlign = channels * (bitsPerSample / 8);
            std::memcpy(&wav[28], &byteRate, 4);
            std::memcpy(&wav[32], &blockAlign, 2);
            std::memcpy(&wav[34], &bitsPerSample, 2);
            std::memcpy(&wav[36], "data", 4);
            std::memcpy(&wav[40], &dataSize, 4);

            res.set_content(reinterpret_cast<const char*>(wav.data()), wav.size(), "audio/wav");
            });

        m_server->Post("/api/control/playpause", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::TogglePlayPause, "" });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/next", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::PlayNext, "" });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/prev", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (m_commandQueue) m_commandQueue->Enqueue({ WebCommandType::PlayPrevious, "" });
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/seek", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("time") && m_commandQueue) {
                try {
                    double time = std::stod(req.get_param_value("time"));
                    m_commandQueue->Enqueue({ WebCommandType::Seek, "", time });
                }
                catch (...) {}
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/volume", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("val") && m_commandQueue) {
                try {
                    double vol = std::stod(req.get_param_value("val"));
                    m_commandQueue->Enqueue({ WebCommandType::SetVolume, "", vol });
                }
                catch (...) {}
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Post("/api/control/playtrack", [this, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            if (req.has_param("path") && m_commandQueue) {
                std::string path = req.get_param_value("path");
                m_commandQueue->Enqueue({ WebCommandType::PlayTrack, path, 0.0 });
            }
            res.set_content("{\"status\":\"ok\"}", "application/json");
            });

        m_server->Get("/api/lyrics", [ui, checkAuth](const httplib::Request& req, httplib::Response& res) {
            if (!checkAuth(req, res)) return;
            auto lyrics = ui->GetCurrentLyrics();
            nlohmann::json j = nlohmann::json::array();
            for (const auto& line : lyrics) {
                j.push_back({
                    {"time", line.timestampSeconds},
                    {"text", line.text}
                    });
            }
            res.set_content(j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), "application/json");
            });

        int listenPort = (port >= 1024 && port <= 65535) ? port : 8080;
        m_isRunning.store(true);

        m_serverThread = std::thread([this, listenPort]() {
            m_server->listen("0.0.0.0", listenPort);
            });
    }

    void WebController::Stop() {
        if (!m_isRunning.load()) return;
        m_isRunning.store(false);

        if (m_server) {
            m_server->stop();
        }
        if (m_serverThread.joinable()) {
            m_serverThread.join();
        }

        delete m_server;
        m_server = nullptr;
    }

}