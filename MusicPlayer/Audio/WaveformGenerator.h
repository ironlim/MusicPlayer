#pragma once
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>

namespace Audio {
    class WaveformGenerator {
    public:
        WaveformGenerator();
        ~WaveformGenerator();

        WaveformGenerator(const WaveformGenerator&) = delete;
        WaveformGenerator& operator=(const WaveformGenerator&) = delete;

        void GenerateAsync(const std::string& filePath, size_t targetPoints = 140);
        void SetPrecomputedData(const std::vector<float>& points, float bpm);
        void Cancel();
        bool IsReady() const { return m_isReady.load(std::memory_order_relaxed); }
        std::vector<float> GetWaveformPoints();
        float GetBPM() const { return m_detectedBPM.load(std::memory_order_relaxed); }

    private:
        void WorkerThread(std::string filePath, size_t targetPoints);

    private:
        std::atomic<bool> m_isRunning{ false };
        std::atomic<bool> m_isReady{ false };
        std::atomic<float> m_detectedBPM{ 0.0f };
        std::vector<float> m_points;
        std::mutex m_mutex;
        std::thread m_thread;
    };
}