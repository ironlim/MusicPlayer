#pragma once
#include "AudioTypes.h"
#include "AudioRingBuffer.h"
#include "../miniaudio.h"
#include <atomic>
#include <memory>
#include <cmath>
#include <vector>
#include <array>
#include <complex>
#include <mutex>

namespace Audio {

    struct AudioDeviceInfo {
        std::string id;
        std::string name;
        bool isDefault{ false };
    };

    class AudioEngine {
    public:
        AudioEngine();
        ~AudioEngine();

        AudioEngine(const AudioEngine&) = delete;
        AudioEngine& operator=(const AudioEngine&) = delete;

        bool Initialize(uint32_t sampleRate = DEFAULT_SAMPLE_RATE);
        void Shutdown();
        bool SetSampleRate(uint32_t sampleRate);
        uint32_t GetSampleRate() const { return m_sampleRate.load(std::memory_order_relaxed); }

        std::vector<AudioDeviceInfo> GetPlaybackDevices();
        bool SetPlaybackDevice(const std::string& deviceId);
        std::string GetCurrentDeviceId() const { return m_currentDeviceId; }

        bool Start();
        bool Pause();
        bool Stop();

        void SetMasterVolume(float volume);
        float GetMasterVolume() const;

        void SetOutputMode(int mode);
        int GetOutputMode() const { return m_outputMode.load(std::memory_order_relaxed); }
        bool RestartDevice();

        void SetReplayGainEnabled(bool enabled);
        bool GetReplayGainEnabled() const { return m_replayGainEnabled.load(std::memory_order_relaxed); }
        void SetCurrentTrackReplayGain(float gainDb);

        void EnableLiveStreamRecorder(bool enable);
        bool IsLiveStreamRecorderEnabled() const { return m_liveRecorderEnabled.load(std::memory_order_relaxed); }
        double GetLiveStreamRecordedSeconds() const;
        std::vector<float> ExtractLiveDvrSamples(double secondsToExtract, uint32_t& outSampleRate, uint32_t& outChannels);
        void ClearLiveStreamRecordBuffer();

        void BeginCrossfade(const std::vector<Frame>& outgoingTail, float crossfadeDurationSec);
        void CancelCrossfade();
        bool IsCrossfadeActive() const { return m_crossfadeActive.load(std::memory_order_relaxed); }

        AudioRingBuffer& GetRingBuffer() { return m_ringBuffer; }
        EngineState GetState() const { return m_state.load(std::memory_order_relaxed); }

        void SetEQBand(int index, float gainDB);
        float GetEQBand(int index) const;

        void SetBassBoostEnabled(bool enabled) {
            m_bassBoostEnabled.store(enabled, std::memory_order_relaxed);
            UpdateHeadroomAttenuation();  
        }
        bool GetBassBoostEnabled() const { return m_bassBoostEnabled.load(std::memory_order_relaxed); }

        void SetBassBoostLevel(float level) {
            m_bassBoostLevel.store(level, std::memory_order_relaxed);
            UpdateHeadroomAttenuation();  
        }
        float GetBassBoostLevel() const { return m_bassBoostLevel.load(std::memory_order_relaxed); }

        void SetSubDirectEnabled(bool enabled) { m_subDirectEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetSubDirectEnabled() const { return m_subDirectEnabled.load(std::memory_order_relaxed); }
        void SetSubDirectLevel(float level) { m_subDirectLevel.store(level, std::memory_order_relaxed); }
        float GetSubDirectLevel() const { return m_subDirectLevel.load(std::memory_order_relaxed); }

        float GetVULeft() const { return m_vuLeft.load(std::memory_order_relaxed); }
        float GetVURight() const { return m_vuRight.load(std::memory_order_relaxed); }

        void GetSpectrumData(std::array<float, SPECTRUM_BANDS>& outBands);

        void SetStereoWidth(float width);
        void SetMonoBassEnabled(bool enabled) { m_monoBassEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetMonoBassEnabled() const { return m_monoBassEnabled.load(std::memory_order_relaxed); }

        void SetBassExciterEnabled(bool enabled) { m_bassExciterEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetBassExciterEnabled() const { return m_bassExciterEnabled.load(std::memory_order_relaxed); }
        void SetBassExciterAmount(float amount) { m_bassExciterAmount.store(amount, std::memory_order_relaxed); }
        float GetBassExciterAmount() const { return m_bassExciterAmount.load(std::memory_order_relaxed); }

        void SetPunchBoosterEnabled(bool enabled) { m_punchBoosterEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetPunchBoosterEnabled() const { return m_punchBoosterEnabled.load(std::memory_order_relaxed); }
        void SetPunchAmount(float amount) { m_punchAmount.store(amount, std::memory_order_relaxed); }
        float GetPunchAmount() const { return m_punchAmount.load(std::memory_order_relaxed); }

        void SetDeMudEnabled(bool enabled) { m_deMudEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetDeMudEnabled() const { return m_deMudEnabled.load(std::memory_order_relaxed); }

        void SetAirBandEnabled(bool enabled) { m_airBandEnabled.store(enabled, std::memory_order_relaxed); }
        bool GetAirBandEnabled() const { return m_airBandEnabled.load(std::memory_order_relaxed); }
        float GetStereoWidth() const;

        void SetChannelMode(int mode);         
        int GetChannelMode() const { return m_channelMode.load(std::memory_order_relaxed); }

        void SetAutoLoudness(bool enabled);
        bool GetAutoLoudness() const;

        void SetFadeEnabled(bool enabled);
        bool GetFadeEnabled() const;
        void SetFadeInDuration(float sec);
        float GetFadeInDuration() const;
        void SetFadeOutDuration(float sec);
        float GetFadeOutDuration() const;
        void UpdatePlaybackTiming(double curPos, double duration, bool isLoop, double loopA, double loopB);
        void SetPlaybackSpeed(float speed) { m_playbackSpeed.store(speed, std::memory_order_relaxed); }



    private:
        static void DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
        static void StopCallback(ma_device* pDevice);
        void FFTWorkerThread();
        static void ComputeFFT(std::vector<std::complex<float>>& a);
        void ProcessLimiter(Frame* frames, size_t frameCount);
        void ProcessStereoWidener(Frame* frames, size_t frameCount);
        void ProcessDeMud(Frame* frames, size_t frameCount);
        void ProcessTransientPunch(Frame* frames, size_t frameCount);
        void ProcessBassExciter(Frame* frames, size_t frameCount);
        void ProcessAirBand(Frame* frames, size_t frameCount);
        void ProcessChannelMode(Frame* frames, size_t frameCount);
        void ProcessAutoLoudness(Frame* frames, size_t frameCount);
        void UpdateHeadroomAttenuation();
        void ReinitFilters(uint32_t sampleRate);
        void ResetLimiterState();

    private:
        ma_device m_device;
        bool m_isDeviceInitialized{ false };
        std::atomic<uint32_t> m_sampleRate{ DEFAULT_SAMPLE_RATE };
        std::string m_currentDeviceId;

        AudioRingBuffer m_ringBuffer;
        std::atomic<EngineState> m_state{ EngineState::Stopped };
        std::atomic<float> m_masterVolume{ 1.0f };

        std::atomic<float> m_vuLeft{ 0.0f };
        std::atomic<float> m_vuRight{ 0.0f };

        std::atomic<float> m_eqGains[10];
        float m_currentEqGains[10];
        std::atomic<float> m_headroomGain{ 1.0f };

        ma_peak2 m_eqFilters[10];

        std::atomic<bool> m_bassBoostEnabled{ false };
        std::atomic<float> m_bassBoostLevel{ 0.0f };
        float m_currentBassLevel{ 0.0f };
        ma_hpf2 m_subsonicHPF;
        ma_peak2 m_bassFilter;
        ma_peak2 m_deMudFilter;
        ma_lpf2 m_subLPF;

        static constexpr size_t MAX_LIMITER_LOOKAHEAD = 1024;
        static constexpr size_t LIMITER_DEQUE_CAP = MAX_LIMITER_LOOKAHEAD + 1;
        struct LimiterPeakNode {
            uint64_t index{ 0 };
            float peak{ 0.0f };
        };
        std::array<Frame, MAX_LIMITER_LOOKAHEAD> m_limiterDelayBuf{};
        std::array<LimiterPeakNode, LIMITER_DEQUE_CAP> m_limiterDeque{};
        size_t m_limiterDelayLen{ LOOKAHEAD_SAMPLES };
        size_t m_limiterWritePos{ 0 };
        size_t m_limiterDequeHead{ 0 };
        size_t m_limiterDequeTail{ 0 };
        uint64_t m_limiterSampleCounter{ 0 };
        float m_limiterGain{ 1.0f };
        bool m_limiterDirty{ false };
        std::atomic<bool> m_limiterResetRequested{ false };
        std::atomic<bool> m_subDirectEnabled{ false };
        std::atomic<float> m_subDirectLevel{ 1.0f };

        std::array<std::atomic<float>, SPECTRUM_BANDS> m_spectrumBands;
        std::vector<float> m_fftInputBuffer;
        std::vector<std::complex<float>> m_fftData;
        size_t m_fftInputIndex{ 0 };

        std::thread m_fftThread;
        std::atomic<bool> m_fftRunning{ false };
        moodycamel::ReaderWriterQueue<float> m_fftQueue{ 8192 };

        std::vector<Frame> m_subFrames;

        std::atomic<float> m_stereoWidth{ 1.0f };
        std::atomic<bool> m_monoBassEnabled{ false };
        std::atomic<bool> m_bassExciterEnabled{ false };
        std::atomic<float> m_bassExciterAmount{ 0.35f };
        std::atomic<bool> m_punchBoosterEnabled{ false };
        std::atomic<float> m_punchAmount{ 0.38f };
        std::atomic<bool> m_deMudEnabled{ false };
        std::atomic<bool> m_airBandEnabled{ false };

        float m_sideHpfIn{ 0.0f };
        float m_sideHpfOut{ 0.0f };
        float m_exciterLpf1{ 0.0f };
        float m_exciterLpf2{ 0.0f };
        float m_fastEnv{ 0.0f };
        float m_slowEnv{ 0.0f };
        float m_airHpfState{ 0.0f };
        std::atomic<int> m_channelMode{ 0 };
        std::atomic<bool> m_autoLoudness{ false };
        float m_currentRms{ 0.15f };
        float m_targetRms{ 0.15f };
        std::atomic<float> m_loudnessGain{ 1.0f };

        std::atomic<int> m_outputMode{ 0 };
        std::atomic<bool> m_replayGainEnabled{ false };
        std::atomic<float> m_currentReplayGainDb{ 0.0f };

        std::atomic<bool> m_fadeEnabled{ true };
        std::atomic<float> m_fadeInDuration{ 3.0f };
        std::atomic<float> m_fadeOutDuration{ 5.0f };
        std::atomic<double> m_curPlaybackPos{ 0.0 };
        std::atomic<double> m_trackDuration{ 0.0 };
        std::atomic<bool> m_isLoopingActive{ false };
        std::atomic<double> m_loopPointA{ 0.0 };
        std::atomic<double> m_loopPointB{ 0.0 };
        std::atomic<float> m_currentFadeGain{ 1.0f };
        std::atomic<float> m_smoothPlayGain{ 0.0f };

        std::atomic<bool> m_liveRecorderEnabled{ false };
        static constexpr size_t MAX_DVR_SECONDS = 600;
        std::vector<int16_t> m_dvrRingBuffer;
        std::mutex m_dvrMutex;
        std::atomic<size_t> m_dvrWriteIndex{ 0 };
        std::atomic<size_t> m_dvrRecordedFrames{ 0 };

        std::atomic<bool> m_crossfadeActive{ false };
        AudioRingBuffer m_crossfadeRingBuffer{ 192000 * 12 };
        std::atomic<size_t> m_crossfadeTotalFrames{ 0 };
        std::atomic<size_t> m_crossfadeElapsedFrames{ 0 };
        std::atomic<float> m_playbackSpeed{ 1.0f };
    };
}