#pragma once
#include "AudioTypes.h"
#include "AudioRingBuffer.h"
#include <string>
#include <atomic>
#include <thread>
#include <cstdint>
#include <mutex>
#include <SoundTouch/SoundTouch.h>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
}

namespace Audio {

    class FFmpegDecoder {
    public:
        FFmpegDecoder();
        ~FFmpegDecoder();

        FFmpegDecoder(const FFmpegDecoder&) = delete;
        FFmpegDecoder& operator=(const FFmpegDecoder&) = delete;

        bool OpenFile(const std::string& filePath);
        void Close();

        void StartDecoding(AudioRingBuffer* ringBuffer, double startPosition = 0.0);
        void StopDecoding();

        void Seek(double targetSeconds);
        void SetInitialPositionAndDuration(double posSec, double durSec) {
            m_currentPositionSeconds.store(posSec, std::memory_order_relaxed);
            m_durationSeconds.store(durSec, std::memory_order_relaxed);
        }

        std::vector<Frame> ExtractRemainingFrames(double maxSeconds);

        void SetPlaybackSpeed(float speed);
        float GetPlaybackSpeed() const { return m_playbackSpeed.load(std::memory_order_relaxed); }

        void SetPitchShiftEnabled(bool enabled);
        bool GetPitchShiftEnabled() const { return m_pitchShift.load(std::memory_order_relaxed); }

        double GetDurationInSeconds() const { return m_durationSeconds.load(std::memory_order_relaxed); }
        double GetCurrentPositionInSeconds() const;
        bool IsFinished() const { return m_isFinished.load(std::memory_order_relaxed); }
        uint32_t GetSampleRate() const { return m_sourceSampleRate; }
        void SetOutputSampleRate(uint32_t sampleRate);
        uint32_t GetOutputSampleRate() const { return m_outputSampleRate.load(std::memory_order_relaxed); }

    private:
        void DecodeLoop(AudioRingBuffer* ringBuffer);
        void CleanupFFmpegResources();
        bool ReconfigureResampler();

    private:
        soundtouch::SoundTouch m_soundTouch;

        std::atomic<bool> m_pitchShift{ false };
        std::atomic<bool> m_pitchShiftChanged{ false };

        AVFormatContext* m_formatCtx{ nullptr };
        AVCodecContext* m_codecCtx{ nullptr };
        SwrContext* m_swrCtx{ nullptr };
        int m_audioStreamIndex{ -1 };
        uint32_t m_sourceSampleRate{ DEFAULT_SAMPLE_RATE };
        std::atomic<uint32_t> m_outputSampleRate{ DEFAULT_SAMPLE_RATE };
        std::atomic<uint32_t> m_forcedOutputSampleRate{ 0 };

        bool m_isCueTrack{ false };
        double m_cueStartSeconds{ 0.0 };
        double m_cueEndSeconds{ 0.0 };

        std::atomic<double> m_durationSeconds{ 0.0 };
        double m_internalPts{ 0.0 };  
        std::atomic<double> m_currentPositionSeconds{ 0.0 };
        std::atomic<double> m_seekTargetSeconds{ -1.0 };
        std::atomic<double> m_exactSeekTarget{ -1.0 };
        std::atomic<bool> m_isSeeking{ false };

        std::atomic<float> m_playbackSpeed{ 1.0f };
        std::atomic<bool> m_speedChanged{ false };

        std::atomic<bool> m_isRunning{ false };
        std::atomic<bool> m_isFinished{ false };
        bool m_eofFlushed{ false };
        AudioRingBuffer* m_pRingBuffer{ nullptr };
        std::thread m_decodeThread;
        std::mutex m_decoderMutex;
        std::condition_variable m_bufferCv;
        std::mutex m_bufferMutex;
    };

}