#pragma once
#include <thread>
#include <atomic>
#include <string>
#include <mutex>
#include <queue>

namespace httplib { class Server; }

namespace Audio {
    class AudioEngine;
    class FFmpegDecoder;
    class UIRenderer;
    class LibraryDatabase;

    enum class WebCommandType {
        TogglePlayPause,
        PlayNext,
        PlayPrevious,
        Stop,
        Seek,
        SetVolume,
        PlayTrack,
        SetEQ,
        SetSpeed,
        CloudDownload,
        SetEQPreset,
        TogglePlayMode,
        ToggleFavorite,
        Shutdown
    };

    struct WebCommand {
        WebCommandType type;
        std::string payload;
        double value{ 0.0 };
        int index{ 0 };
    };

    class WebCommandQueue {
    public:
        void Enqueue(const WebCommand& cmd) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_queue.size() < 256) {
                m_queue.push(cmd);
            }
        }

        bool TryDequeue(WebCommand& outCmd) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_queue.empty()) return false;
            outCmd = std::move(m_queue.front());
            m_queue.pop();
            return true;
        }

    private:
        std::mutex m_mutex;
        std::queue<WebCommand> m_queue;
    };

    class WebController {
    public:
        WebController();
        ~WebController();

        WebController(const WebController&) = delete;
        WebController& operator=(const WebController&) = delete;

        void Start(WebCommandQueue* commandQueue, AudioEngine* engine, FFmpegDecoder* decoder, UIRenderer* ui, LibraryDatabase* db, int port = 8080, const std::string& authToken = "", bool allowShutdown = false);
        void Stop();
        bool IsRunning() const { return m_isRunning.load(std::memory_order_relaxed); }
        void UpdateSecurity(const std::string& authToken, bool allowShutdown);

    private:
        httplib::Server* m_server{ nullptr };
        std::thread m_serverThread;
        std::atomic<bool> m_isRunning{ false };
        WebCommandQueue* m_commandQueue{ nullptr };
        std::mutex m_authMutex;
        std::string m_authToken;
        std::atomic<bool> m_allowShutdown{ false };
    };

}