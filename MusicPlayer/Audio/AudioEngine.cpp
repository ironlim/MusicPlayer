#define NOMINMAX
#define MINIAUDIO_IMPLEMENTATION
#include "AudioEngine.h"
#include "../Core/AppConstants.h"
#include <algorithm>
#include <cstring>
#include <cmath>

namespace Audio {

    AudioEngine::AudioEngine()
        : m_ringBuffer(192000 * 4)
    {
        std::memset(&m_device, 0, sizeof(ma_device));
        for (int i = 0; i < 10; ++i) {
            m_eqGains[i].store(0.0f, std::memory_order_relaxed);
            m_currentEqGains[i] = 0.0f;
        }
        for (size_t i = 0; i < SPECTRUM_BANDS; ++i) {
            m_spectrumBands[i].store(0.0f, std::memory_order_relaxed);
        }
        m_fftInputBuffer.resize(FFT_SIZE, 0.0f);
        m_fftData.resize(FFT_SIZE, std::complex<float>(0.0f, 0.0f));
        m_subFrames.resize(48000, { 0.0f, 0.0f });
    }

    AudioEngine::~AudioEngine() {
        Shutdown();
    }

    void AudioEngine::ResetLimiterState() {
        m_limiterDelayBuf.fill({ 0.0f, 0.0f });
        m_limiterWritePos = 0;
        m_limiterDequeHead = 0;
        m_limiterDequeTail = 0;
        m_limiterSampleCounter = 0;
        m_limiterGain = 1.0f;
        m_limiterDirty = false;
    }

    void AudioEngine::ReinitFilters(uint32_t sampleRate) {
        uint32_t sRate = (sampleRate > 0) ? sampleRate : DEFAULT_SAMPLE_RATE;
        for (int i = 0; i < 10; ++i) {
            ma_peak2_config cfg = ma_peak2_config_init(
                ma_format_f32, DEFAULT_CHANNELS, sRate, m_currentEqGains[i], 1.414, Constants::EQ_FREQUENCIES[i]);
            ma_peak2_init(&cfg, nullptr, &m_eqFilters[i]);
        }
        ma_hpf2_config subsonicCfg = ma_hpf2_config_init(ma_format_f32, DEFAULT_CHANNELS, sRate, 26.0, 0.707);
        ma_hpf2_init(&subsonicCfg, nullptr, &m_subsonicHPF);
        ma_peak2_config bassCfg = ma_peak2_config_init(ma_format_f32, DEFAULT_CHANNELS, sRate, m_currentBassLevel, 0.707, 65.0);
        ma_peak2_init(&bassCfg, nullptr, &m_bassFilter);
        ma_peak2_config deMudCfg = ma_peak2_config_init(ma_format_f32, DEFAULT_CHANNELS, sRate, -3.5, 1.2, 250.0);
        ma_peak2_init(&deMudCfg, nullptr, &m_deMudFilter);
        ma_lpf2_config subCfg = ma_lpf2_config_init(ma_format_f32, DEFAULT_CHANNELS, sRate, 85.0, 0.707);
        ma_lpf2_init(&subCfg, nullptr, &m_subLPF);

        m_limiterDelayLen = (std::clamp)(static_cast<size_t>(sRate / 200), static_cast<size_t>(64), MAX_LIMITER_LOOKAHEAD);
        ResetLimiterState();
    }

    bool AudioEngine::Initialize(uint32_t sampleRate) {
        if (m_isDeviceInitialized) return true;

        uint32_t rate = (sampleRate > 0) ? sampleRate : DEFAULT_SAMPLE_RATE;
        m_sampleRate.store(rate, std::memory_order_release);
        ReinitFilters(rate);

        if (!m_fftRunning.load()) {
            m_fftRunning.store(true);
            m_fftThread = std::thread(&AudioEngine::FFTWorkerThread, this);
        }
        return RestartDevice();
    }

    std::vector<AudioDeviceInfo> AudioEngine::GetPlaybackDevices() {
        std::vector<AudioDeviceInfo> list;
        ma_context context;
        if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS) return list;

        ma_device_info* pPlaybackInfos = nullptr;
        ma_uint32 playbackCount = 0;
        if (ma_context_get_devices(&context, &pPlaybackInfos, &playbackCount, nullptr, nullptr) == MA_SUCCESS) {
            for (ma_uint32 i = 0; i < playbackCount; ++i) {
                AudioDeviceInfo info;
                info.name = pPlaybackInfos[i].name;
                info.isDefault = (pPlaybackInfos[i].isDefault != MA_FALSE);
                info.id = std::string(reinterpret_cast<char*>(&pPlaybackInfos[i].id), sizeof(ma_device_id));
                list.push_back(info);
            }
        }
        ma_context_uninit(&context);
        return list;
    }

    bool AudioEngine::SetPlaybackDevice(const std::string& deviceId) {
        m_currentDeviceId = deviceId;
        return RestartDevice();
    }

    bool AudioEngine::SetSampleRate(uint32_t sampleRate) {
        if (sampleRate == 0) sampleRate = DEFAULT_SAMPLE_RATE;
        if (m_outputMode.load(std::memory_order_relaxed) == 0 && m_isDeviceInitialized) {
            return true;
        }
        if (sampleRate == m_sampleRate.load(std::memory_order_relaxed) && m_isDeviceInitialized) {
            return true;
        }
        m_sampleRate.store(sampleRate, std::memory_order_release);
        return RestartDevice();
    }

    void AudioEngine::StopCallback(ma_device* pDevice) {
        auto* self = static_cast<AudioEngine*>(pDevice->pUserData);
        if (self) {
            if (self->m_state.load(std::memory_order_relaxed) == EngineState::Playing) {
                self->Pause();
            }
        }
    }

    void AudioEngine::Shutdown() {
        m_fftRunning.store(false);
        if (m_fftThread.joinable()) {
            m_fftThread.join();
        }
        if (m_isDeviceInitialized) {
            Stop();
            ma_device_uninit(&m_device);
            m_isDeviceInitialized = false;
        }
    }

    bool AudioEngine::Start() {
        if (!m_isDeviceInitialized) return false;
        if (ma_device_start(&m_device) == MA_SUCCESS) {
            m_state.store(EngineState::Playing, std::memory_order_release);
            return true;
        }
        return false;
    }

    bool AudioEngine::Pause() {
        if (!m_isDeviceInitialized) return false;
        m_state.store(EngineState::Paused, std::memory_order_release);
        return true;
    }

    bool AudioEngine::Stop() {
        if (!m_isDeviceInitialized) return false;
        m_state.store(EngineState::Stopped, std::memory_order_release);
        m_ringBuffer.Clear();
        m_loudnessGain.store(1.0f, std::memory_order_relaxed);
        m_smoothPlayGain.store(0.0f, std::memory_order_relaxed);
        m_limiterResetRequested.store(true, std::memory_order_release);

        ClearLiveStreamRecordBuffer();  
        CancelCrossfade();              

        m_vuLeft.store(0.0f, std::memory_order_relaxed);
        m_vuRight.store(0.0f, std::memory_order_relaxed);
        for (size_t i = 0; i < SPECTRUM_BANDS; ++i) {
            m_spectrumBands[i].store(0.0f, std::memory_order_relaxed);
        }
        return true;
    }

    void AudioEngine::SetMasterVolume(float volume) {
        m_masterVolume.store((std::clamp)(volume, 0.0f, 2.0f), std::memory_order_relaxed);
    }

    float AudioEngine::GetMasterVolume() const {
        return m_masterVolume.load(std::memory_order_relaxed);
    }

    bool AudioEngine::RestartDevice() {
        EngineState prevState = m_state.load(std::memory_order_relaxed);
        if (m_isDeviceInitialized) {
            m_isDeviceInitialized = false;
            ma_device_stop(&m_device);
            ma_device_uninit(&m_device);
        }

        uint32_t reqRate = m_sampleRate.load(std::memory_order_relaxed);
        if (reqRate == 0) reqRate = DEFAULT_SAMPLE_RATE;

        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = DEFAULT_CHANNELS;
        config.sampleRate = reqRate;
        config.dataCallback = AudioEngine::DataCallback;
        config.stopCallback = AudioEngine::StopCallback;
        config.pUserData = this;
        config.performanceProfile = ma_performance_profile_low_latency;
        config.playback.shareMode = (m_outputMode.load(std::memory_order_relaxed) == 1) ? ma_share_mode_exclusive : ma_share_mode_shared;

        ma_device_id targetId;
        if (!m_currentDeviceId.empty() && m_currentDeviceId.size() == sizeof(ma_device_id)) {
            std::memcpy(&targetId, m_currentDeviceId.data(), sizeof(ma_device_id));
            config.playback.pDeviceID = &targetId;
        }

        if (ma_device_init(nullptr, &config, &m_device) != MA_SUCCESS) {
            if (m_outputMode.load(std::memory_order_relaxed) == 1) {
                config.playback.shareMode = ma_share_mode_shared;
                m_outputMode.store(0, std::memory_order_release);
            }
            if (ma_device_init(nullptr, &config, &m_device) != MA_SUCCESS) {
                if (config.playback.pDeviceID != nullptr) {
                    config.playback.pDeviceID = nullptr;
                    m_currentDeviceId.clear();
                    if (ma_device_init(nullptr, &config, &m_device) != MA_SUCCESS) {
                        return false;
                    }
                }
                else {
                    return false;
                }
            }
        }

        uint32_t actualRate = (m_device.sampleRate > 0) ? m_device.sampleRate : reqRate;
        m_sampleRate.store(actualRate, std::memory_order_release);
        ReinitFilters(actualRate);

        if (m_liveRecorderEnabled.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(m_dvrMutex);
            size_t targetSize = MAX_DVR_SECONDS * static_cast<size_t>(actualRate) * DEFAULT_CHANNELS;
            if (m_dvrRingBuffer.size() != targetSize) {
                m_dvrRingBuffer.assign(targetSize, 0);
                m_dvrRecordedFrames.store(0, std::memory_order_release);
                m_dvrWriteIndex.store(0, std::memory_order_release);
            }
        }

        m_isDeviceInitialized = true;

        if (prevState == EngineState::Playing) {
            ma_device_start(&m_device);
        }
        return true;
    }

    void AudioEngine::SetOutputMode(int mode) {
        if (m_outputMode.load(std::memory_order_relaxed) == mode) return;
        m_outputMode.store(mode, std::memory_order_release);
        if (m_isDeviceInitialized) {
            RestartDevice();
        }
    }

    void AudioEngine::SetReplayGainEnabled(bool enabled) {
        m_replayGainEnabled.store(enabled, std::memory_order_relaxed);
    }

    void AudioEngine::SetCurrentTrackReplayGain(float gainDb) {
        m_currentReplayGainDb.store(gainDb, std::memory_order_relaxed);
    }

    void AudioEngine::BeginCrossfade(const std::vector<Frame>& outgoingTail, float crossfadeDurationSec) {
        if (outgoingTail.empty() || crossfadeDurationSec <= 0.05f) {
            m_crossfadeActive.store(false, std::memory_order_release);
            m_crossfadeRingBuffer.Clear();
            return;
        }

        m_crossfadeActive.store(false, std::memory_order_release);
        m_crossfadeRingBuffer.Clear();

        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        size_t sRate = (curRate > 0) ? curRate : DEFAULT_SAMPLE_RATE;
        size_t maxFrames = static_cast<size_t>(crossfadeDurationSec * static_cast<float>(sRate));
        size_t framesToWrite = (std::min)(outgoingTail.size(), maxFrames);

        m_crossfadeRingBuffer.Write(outgoingTail.data(), framesToWrite);
        m_crossfadeTotalFrames.store(framesToWrite, std::memory_order_release);
        m_crossfadeElapsedFrames.store(0, std::memory_order_release);
        m_smoothPlayGain.store(1.0f, std::memory_order_relaxed);
        m_currentFadeGain.store(1.0f, std::memory_order_relaxed);
        m_crossfadeActive.store(true, std::memory_order_release);
    }

    void AudioEngine::CancelCrossfade() {
        m_crossfadeActive.store(false, std::memory_order_release);
        m_crossfadeRingBuffer.Clear();
        m_crossfadeTotalFrames.store(0, std::memory_order_release);
        m_crossfadeElapsedFrames.store(0, std::memory_order_release);
    }

    void AudioEngine::EnableLiveStreamRecorder(bool enable) {
        if (enable) {
            std::lock_guard<std::mutex> lock(m_dvrMutex);
            uint32_t sRate = m_sampleRate.load(std::memory_order_relaxed);
            if (sRate == 0) sRate = DEFAULT_SAMPLE_RATE;
            size_t targetSize = MAX_DVR_SECONDS * static_cast<size_t>(sRate) * DEFAULT_CHANNELS;
            if (m_dvrRingBuffer.size() != targetSize) {
                m_dvrRingBuffer.assign(targetSize, 0);
                m_dvrRecordedFrames.store(0, std::memory_order_release);
                m_dvrWriteIndex.store(0, std::memory_order_release);
            }
            m_liveRecorderEnabled.store(true, std::memory_order_release);
        }
        else {
            m_liveRecorderEnabled.store(false, std::memory_order_release);
            std::lock_guard<std::mutex> lock(m_dvrMutex);
            m_dvrRecordedFrames.store(0, std::memory_order_release);
            m_dvrWriteIndex.store(0, std::memory_order_release);
            if (!m_dvrRingBuffer.empty()) {
                m_dvrRingBuffer.clear();
                m_dvrRingBuffer.shrink_to_fit();
            }
        }
    }

    void AudioEngine::ClearLiveStreamRecordBuffer() {
        m_dvrRecordedFrames.store(0, std::memory_order_release);
        m_dvrWriteIndex.store(0, std::memory_order_release);
    }

    double AudioEngine::GetLiveStreamRecordedSeconds() const {
        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        uint32_t sRate = (curRate > 0) ? curRate : DEFAULT_SAMPLE_RATE;
        size_t frames = m_dvrRecordedFrames.load(std::memory_order_relaxed);
        return static_cast<double>(frames) / static_cast<double>(sRate);
    }

    std::vector<float> AudioEngine::ExtractLiveDvrSamples(double secondsToExtract, uint32_t& outSampleRate, uint32_t& outChannels) {
        std::lock_guard<std::mutex> lock(m_dvrMutex);
        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        if (curRate == 0) curRate = DEFAULT_SAMPLE_RATE;
        outSampleRate = curRate;
        outChannels = DEFAULT_CHANNELS;
        std::vector<float> result;

        size_t recordedFrames = m_dvrRecordedFrames.load(std::memory_order_acquire);
        if (recordedFrames == 0 || m_dvrRingBuffer.empty() || secondsToExtract <= 0.0) return result;

        size_t framesToExtract = static_cast<size_t>(secondsToExtract * curRate);
        if (framesToExtract > recordedFrames) framesToExtract = recordedFrames;

        size_t capSamples = m_dvrRingBuffer.size() & ~static_cast<size_t>(1);
        if (capSamples == 0) return result;
        size_t samplesToExtract = (std::min)(framesToExtract * DEFAULT_CHANNELS, capSamples);
        result.resize(samplesToExtract);
        size_t curWriteIdx = m_dvrWriteIndex.load(std::memory_order_acquire);
        size_t startIndex = (curWriteIdx + capSamples - (samplesToExtract % capSamples)) % capSamples;

        for (size_t i = 0; i < samplesToExtract; ++i) {
            size_t idx = (startIndex + i) % capSamples;
            result[i] = static_cast<float>(m_dvrRingBuffer[idx]) / 32767.0f;
        }
        return result;
    }

    void AudioEngine::SetStereoWidth(float width) {
        m_stereoWidth.store((std::clamp)(width, 0.0f, 2.0f), std::memory_order_relaxed);
    }

    float AudioEngine::GetStereoWidth() const {
        return m_stereoWidth.load(std::memory_order_relaxed);
    }

    void AudioEngine::SetChannelMode(int mode) {
        m_channelMode.store((std::clamp)(mode, 0, 4), std::memory_order_relaxed);
    }

    void AudioEngine::SetAutoLoudness(bool enabled) {
        m_autoLoudness.store(enabled, std::memory_order_relaxed);
    }

    bool AudioEngine::GetAutoLoudness() const {
        return m_autoLoudness.load(std::memory_order_relaxed);
    }

    void AudioEngine::SetFadeEnabled(bool enabled) {
        m_fadeEnabled.store(enabled, std::memory_order_relaxed);
        if (!enabled) {
            m_currentFadeGain.store(1.0f, std::memory_order_relaxed);
        }
    }

    bool AudioEngine::GetFadeEnabled() const {
        return m_fadeEnabled.load(std::memory_order_relaxed);
    }

    void AudioEngine::SetFadeInDuration(float sec) {
        m_fadeInDuration.store((std::clamp)(sec, 0.0f, 15.0f), std::memory_order_relaxed);
    }

    float AudioEngine::GetFadeInDuration() const {
        return m_fadeInDuration.load(std::memory_order_relaxed);
    }

    void AudioEngine::SetFadeOutDuration(float sec) {
        m_fadeOutDuration.store((std::clamp)(sec, 0.0f, 20.0f), std::memory_order_relaxed);
    }

    float AudioEngine::GetFadeOutDuration() const {
        return m_fadeOutDuration.load(std::memory_order_relaxed);
    }

    void AudioEngine::UpdatePlaybackTiming(double curPos, double duration, bool isLoop, double loopA, double loopB) {
        m_curPlaybackPos.store(curPos, std::memory_order_relaxed);
        m_trackDuration.store(duration, std::memory_order_relaxed);
        m_isLoopingActive.store(isLoop, std::memory_order_relaxed);
        m_loopPointA.store(loopA, std::memory_order_relaxed);
        m_loopPointB.store(loopB, std::memory_order_relaxed);
    }

    void AudioEngine::UpdateHeadroomAttenuation() {
        float maxBoost = 0.0f;
        for (int i = 0; i < 10; ++i) {
            float g = m_eqGains[i].load(std::memory_order_relaxed);
            if (g > maxBoost) maxBoost = g;
        }

        if (m_bassBoostEnabled.load(std::memory_order_relaxed)) {
            float bassG = m_bassBoostLevel.load(std::memory_order_relaxed);
            if (bassG > maxBoost) maxBoost = bassG;
        }

        if (maxBoost > 0.0f) {
            float cutDb = (std::min)(4.0f, maxBoost * 0.25f);
            float atten = std::pow(10.0f, -cutDb / 20.0f);
            m_headroomGain.store(atten, std::memory_order_relaxed);
        }
        else {
            m_headroomGain.store(1.0f, std::memory_order_relaxed);
        }
    }

    void AudioEngine::SetEQBand(int index, float gainDB) {
        if (index >= 0 && index < 10) {
            m_eqGains[index].store((std::clamp)(gainDB, -24.0f, 24.0f), std::memory_order_relaxed);
            UpdateHeadroomAttenuation();
        }
    }

    float AudioEngine::GetEQBand(int index) const {
        if (index >= 0 && index < 10) return m_eqGains[index].load(std::memory_order_relaxed);
        return 0.0f;
    }

    void AudioEngine::GetSpectrumData(std::array<float, SPECTRUM_BANDS>& outBands) {
        for (size_t i = 0; i < SPECTRUM_BANDS; ++i) {
            outBands[i] = m_spectrumBands[i].load(std::memory_order_relaxed);
        }
    }

    void AudioEngine::ProcessStereoWidener(Frame* frames, size_t frameCount) {
        float width = m_stereoWidth.load(std::memory_order_relaxed);
        bool monoBass = m_monoBassEnabled.load(std::memory_order_relaxed);

        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        float sRate = static_cast<float>(curRate > 0 ? curRate : DEFAULT_SAMPLE_RATE);

        float cutoff = 120.0f;
        float dt = 1.0f / sRate;
        float rc = 1.0f / (2.0f * 3.14159265f * cutoff);
        float alpha = rc / (rc + dt);

        for (size_t i = 0; i < frameCount; ++i) {
            float mid = (frames[i].left + frames[i].right) * 0.5f;
            float side = (frames[i].left - frames[i].right) * 0.5f;

            float effectiveSide = side;
            if (monoBass) {
                float sideHigh = alpha * (m_sideHpfOut + side - m_sideHpfIn);
                m_sideHpfIn = side;
                m_sideHpfOut = sideHigh;
                effectiveSide = sideHigh;
            }

            float wideSide = effectiveSide * width;
            frames[i].left = mid + wideSide;
            frames[i].right = mid - wideSide;
        }
    }

    void AudioEngine::ProcessDeMud(Frame* frames, size_t frameCount) {
        if (!m_deMudEnabled.load(std::memory_order_relaxed) || frameCount == 0) return;
        ma_peak2_process_pcm_frames(&m_deMudFilter, frames, frames, frameCount);
    }

    void AudioEngine::ProcessTransientPunch(Frame* frames, size_t frameCount) {
        if (!m_punchBoosterEnabled.load(std::memory_order_relaxed)) return;
        float punchGain = m_punchAmount.load(std::memory_order_relaxed);
        if (punchGain <= 0.001f) return;

        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        float sRate = static_cast<float>(curRate > 0 ? curRate : DEFAULT_SAMPLE_RATE);
        float fastAtt = std::exp(-1.0f / (0.0015f * sRate));   
        float fastRel = std::exp(-1.0f / (0.015f * sRate));
        float slowAtt = std::exp(-1.0f / (0.020f * sRate));   
        float slowRel = std::exp(-1.0f / (0.070f * sRate));

        for (size_t i = 0; i < frameCount; ++i) {
            float peak = (std::max)(std::abs(frames[i].left), std::abs(frames[i].right));

            if (peak > m_fastEnv) m_fastEnv = fastAtt * m_fastEnv + (1.0f - fastAtt) * peak;
            else m_fastEnv = fastRel * m_fastEnv + (1.0f - fastRel) * peak;

            if (peak > m_slowEnv) m_slowEnv = slowAtt * m_slowEnv + (1.0f - slowAtt) * peak;
            else m_slowEnv = slowRel * m_slowEnv + (1.0f - slowRel) * peak;

            float diff = (std::min)(m_fastEnv - m_slowEnv, 0.5f);
            if (diff > 0.005f) {
                float boost = (std::clamp)(1.0f + (diff * punchGain * 2.2f), 1.0f, 2.1f);
                frames[i].left *= boost;
                frames[i].right *= boost;
            }
        }
    }

    void AudioEngine::ProcessBassExciter(Frame* frames, size_t frameCount) {
        if (!m_bassExciterEnabled.load(std::memory_order_relaxed)) return;
        float amount = m_bassExciterAmount.load(std::memory_order_relaxed);
        if (amount <= 0.001f) return;

        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        float sRate = static_cast<float>(curRate > 0 ? curRate : DEFAULT_SAMPLE_RATE);
        float omega = (2.0f * 3.14159265f * 75.0f) / sRate;
        float lpfAlpha = omega / (1.0f + omega);

        for (size_t i = 0; i < frameCount; ++i) {
            float mono = (frames[i].left + frames[i].right) * 0.5f;

            m_exciterLpf1 += lpfAlpha * (mono - m_exciterLpf1);
            m_exciterLpf2 += lpfAlpha * (m_exciterLpf1 - m_exciterLpf2);
            float subBass = m_exciterLpf2;

            float clampedSub = (std::clamp)(subBass, -1.0f, 1.0f);
            float h2 = clampedSub * clampedSub * (clampedSub > 0.0f ? 1.0f : -1.0f);
            float harmonics = (std::tanh(clampedSub * 2.5f) * 0.6f + h2 * 0.4f) * amount * 0.42f;

            frames[i].left += harmonics;
            frames[i].right += harmonics;
        }
    }

    void AudioEngine::ProcessAirBand(Frame* frames, size_t frameCount) {
        if (!m_airBandEnabled.load(std::memory_order_relaxed)) return;
        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        float sRate = static_cast<float>(curRate > 0 ? curRate : DEFAULT_SAMPLE_RATE);

        float cutoff = 11500.0f;
        float omega = (2.0f * 3.14159265f * cutoff) / sRate;
        float alpha = omega / (1.0f + omega);

        for (size_t i = 0; i < frameCount; ++i) {
            float sampleL = frames[i].left;
            float sampleR = frames[i].right;

            m_airHpfState += alpha * (((sampleL + sampleR) * 0.5f) - m_airHpfState);
            float air = ((sampleL + sampleR) * 0.5f) - m_airHpfState;

            float airBoost = air * 0.28f;
            frames[i].left += airBoost;
            frames[i].right += airBoost;
        }
    }

    void AudioEngine::ProcessChannelMode(Frame* frames, size_t frameCount) {
        int mode = m_channelMode.load(std::memory_order_relaxed);
        if (mode == 0) return;      

        for (size_t i = 0; i < frameCount; ++i) {
            float l = frames[i].left;
            float r = frames[i].right;

            if (mode == 1) {    
                float mono = (l + r) * 0.5f;
                frames[i].left = mono;
                frames[i].right = mono;
            }
            else if (mode == 2) {   
                frames[i].left = l;
                frames[i].right = l;
            }
            else if (mode == 3) {   
                frames[i].left = r;
                frames[i].right = r;
            }
            else if (mode == 4) {       
                frames[i].left = r;
                frames[i].right = l;
            }
        }
    }

    void AudioEngine::ProcessAutoLoudness(Frame* frames, size_t frameCount) {
        if (!m_autoLoudness.load(std::memory_order_relaxed) || frameCount == 0) return;

        float sumSquare = 0.0f;
        for (size_t i = 0; i < frameCount; ++i) {
            float mono = (frames[i].left + frames[i].right) * 0.5f;
            sumSquare += mono * mono;
        }
        float blockRms = std::sqrt(sumSquare / static_cast<float>(frameCount));
        m_currentRms = m_currentRms * 0.95f + blockRms * 0.05f;

        float loudnessGain = m_loudnessGain.load(std::memory_order_relaxed);
        if (m_currentRms > 0.015f) {
            float targetGain = (std::clamp)(m_targetRms / m_currentRms, 0.4f, 2.5f);
            loudnessGain = loudnessGain * 0.99f + targetGain * 0.01f;
            m_loudnessGain.store(loudnessGain, std::memory_order_relaxed);
        }

        for (size_t i = 0; i < frameCount; ++i) {
            frames[i].left *= loudnessGain;
            frames[i].right *= loudnessGain;
        }
    }

    void AudioEngine::ProcessLimiter(Frame* frames, size_t frameCount) {
        if (frameCount == 0) return;

        if (m_limiterResetRequested.exchange(false, std::memory_order_acq_rel)) {
            ResetLimiterState();
        }
        m_limiterDirty = true;

        uint32_t curRate = m_sampleRate.load(std::memory_order_relaxed);
        float sRate = static_cast<float>(curRate > 0 ? curRate : DEFAULT_SAMPLE_RATE);

        constexpr float CEILING = 0.95f;

        const float attackCoeff = std::exp(-1.0f / (0.0010f * sRate));
        const float releaseCoeff = std::exp(-1.0f / (0.0800f * sRate));
        const size_t delayLen = (std::clamp)(m_limiterDelayLen, static_cast<size_t>(16), MAX_LIMITER_LOOKAHEAD);

        auto safetyGuard = [](float x) -> float {
            constexpr float SOFT_START = 0.96f;
            constexpr float HARD_MAX = 0.985f;
            constexpr float SOFT_RANGE = HARD_MAX - SOFT_START;
            if (!std::isfinite(x)) return 0.0f;
            float absX = std::abs(x);
            if (absX <= SOFT_START) return x;
            float sign = (x > 0.0f) ? 1.0f : -1.0f;
            float excess = (absX - SOFT_START) / SOFT_RANGE;
            return sign * (std::min)(HARD_MAX, SOFT_START + SOFT_RANGE * std::tanh(excess));
            };

        for (size_t i = 0; i < frameCount; ++i) {
            Frame inF = frames[i];
            if (!std::isfinite(inF.left)) inF.left = 0.0f;
            if (!std::isfinite(inF.right)) inF.right = 0.0f;

            float inPeak = (std::max)(std::abs(inF.left), std::abs(inF.right));
            uint64_t curIdx = m_limiterSampleCounter++;

            while (m_limiterDequeTail != m_limiterDequeHead) {
                size_t lastPos = (m_limiterDequeTail + LIMITER_DEQUE_CAP - 1) % LIMITER_DEQUE_CAP;
                if (m_limiterDeque[lastPos].peak <= inPeak) {
                    m_limiterDequeTail = lastPos;
                }
                else {
                    break;
                }
            }
            m_limiterDeque[m_limiterDequeTail] = { curIdx, inPeak };
            m_limiterDequeTail = (m_limiterDequeTail + 1) % LIMITER_DEQUE_CAP;

            while (m_limiterDequeHead != m_limiterDequeTail &&
                m_limiterDeque[m_limiterDequeHead].index + delayLen <= curIdx) {
                m_limiterDequeHead = (m_limiterDequeHead + 1) % LIMITER_DEQUE_CAP;
            }

            Frame delayed = m_limiterDelayBuf[m_limiterWritePos];
            m_limiterDelayBuf[m_limiterWritePos] = inF;
            m_limiterWritePos = (m_limiterWritePos + 1) % delayLen;

            float windowMaxPeak = (m_limiterDequeHead != m_limiterDequeTail) ? m_limiterDeque[m_limiterDequeHead].peak : inPeak;
            float targetGain = (windowMaxPeak > CEILING) ? (CEILING / windowMaxPeak) : 1.0f;

            if (targetGain < m_limiterGain) {
                m_limiterGain = attackCoeff * m_limiterGain + (1.0f - attackCoeff) * targetGain;
            }
            else {
                m_limiterGain = releaseCoeff * m_limiterGain + (1.0f - releaseCoeff) * targetGain;
            }

            frames[i].left = safetyGuard(delayed.left * m_limiterGain);
            frames[i].right = safetyGuard(delayed.right * m_limiterGain);
        }
    }

    void AudioEngine::ComputeFFT(std::vector<std::complex<float>>& a) {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) {
                j ^= bit;
            }
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }

        constexpr float PI = 3.14159265358979323846f;
        for (size_t len = 2; len <= n; len <<= 1) {
            float ang = -2.0f * PI / static_cast<float>(len);
            std::complex<float> wlen(std::cos(ang), std::sin(ang));
            for (size_t i = 0; i < n; i += len) {
                std::complex<float> w(1.0f, 0.0f);
                for (size_t j = 0; j < len / 2; ++j) {
                    std::complex<float> u = a[i + j];
                    std::complex<float> v = a[i + j + len / 2] * w;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                    w *= wlen;
                }
            }
        }
    }

    void AudioEngine::FFTWorkerThread() {
        constexpr float PI = 3.14159265358979323846f;
        float monoSample = 0.0f;

        while (m_fftRunning.load()) {
            bool processedAny = false;
            while (m_fftQueue.try_dequeue(monoSample)) {
                processedAny = true;
                m_fftInputBuffer[m_fftInputIndex++] = monoSample;

                if (m_fftInputIndex >= FFT_SIZE) {
                    m_fftInputIndex = 0;

                    for (size_t k = 0; k < FFT_SIZE; ++k) {
                        float multiplier = 0.5f * (1.0f - std::cos(2.0f * PI * static_cast<float>(k) / static_cast<float>(FFT_SIZE - 1)));
                        m_fftData[k] = std::complex<float>(m_fftInputBuffer[k] * multiplier, 0.0f);
                    }

                    ComputeFFT(m_fftData);

                    const size_t numBins = FFT_SIZE / 2;
                    uint32_t fftRate = m_sampleRate.load(std::memory_order_relaxed);
                    float safeFftRate = static_cast<float>(fftRate > 0 ? fftRate : DEFAULT_SAMPLE_RATE);
                    float binFreqRes = safeFftRate / static_cast<float>(FFT_SIZE);

                    for (size_t b = 0; b < SPECTRUM_BANDS; ++b) {
                        float fStart = 20.0f * std::pow(20000.0f / 20.0f, static_cast<float>(b) / static_cast<float>(SPECTRUM_BANDS));
                        float fEnd = 20.0f * std::pow(20000.0f / 20.0f, static_cast<float>(b + 1) / static_cast<float>(SPECTRUM_BANDS));

                        size_t binStart = static_cast<size_t>(fStart / binFreqRes);
                        size_t binEnd = static_cast<size_t>(fEnd / binFreqRes);
                        if (binEnd <= binStart) binEnd = binStart + 1;
                        if (binEnd > numBins) binEnd = numBins;

                        float sumMag = 0.0f;
                        for (size_t k = binStart; k < binEnd; ++k) {
                            sumMag += std::abs(m_fftData[k]);
                        }
                        float avgMag = sumMag / static_cast<float>(binEnd - binStart);

                        float centerFreq = (fStart + fEnd) * 0.5f;
                        float loudnessBoost = 1.0f;
                        if (centerFreq < 260.0f) {
                            loudnessBoost = 1.0f + 1.85f * (1.0f - (centerFreq / 260.0f));
                        }
                        else if (centerFreq > 6500.0f) {
                            loudnessBoost = 1.0f + 0.65f * ((centerFreq - 6500.0f) / 13500.0f);
                        }

                        float scaled = (avgMag / static_cast<float>(FFT_SIZE)) * 36.0f * loudnessBoost;
                        scaled = (std::clamp)(scaled, 0.0f, 1.0f);

                        float current = m_spectrumBands[b].load(std::memory_order_relaxed);
                        float speed = m_playbackSpeed.load(std::memory_order_relaxed);
                        if (speed < 0.1f) speed = 0.1f;

                        float rateRatio = (48000.0f / safeFftRate) * speed;
                        float attack = 1.0f - std::pow(1.0f - 0.78f, rateRatio);
                        float decay = std::pow(0.83f, rateRatio);

                        float updated = (scaled > current) ? (current * (1.0f - attack) + scaled * attack) : (current * decay);
                        m_spectrumBands[b].store(updated, std::memory_order_relaxed);
                    }
                }
            }

            if (!processedAny) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
    }

    void AudioEngine::DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
        (void)pInput;
        auto* self = static_cast<AudioEngine*>(pDevice->pUserData);
        if (!self) return;

        auto* outFrames = static_cast<Frame*>(pOutput);
        EngineState currentState = self->m_state.load(std::memory_order_acquire);

        if (currentState != EngineState::Playing) {
            self->m_ringBuffer.DrainDiscarded();
            self->m_crossfadeRingBuffer.DrainDiscarded();
            if (self->m_limiterDirty || self->m_limiterResetRequested.exchange(false, std::memory_order_acq_rel)) {
                self->ResetLimiterState();
            }
            std::memset(outFrames, 0, frameCount * sizeof(Frame));
            self->m_vuLeft.store(0.0f, std::memory_order_relaxed);
            self->m_vuRight.store(0.0f, std::memory_order_relaxed);
            for (size_t i = 0; i < SPECTRUM_BANDS; ++i) {
                float current = self->m_spectrumBands[i].load(std::memory_order_relaxed);
                self->m_spectrumBands[i].store(current * 0.82f, std::memory_order_relaxed);
            }
            self->m_smoothPlayGain.store(0.0f, std::memory_order_relaxed);
            return;
        }

        size_t readCount = self->m_ringBuffer.Read(outFrames, frameCount);

        if (self->m_crossfadeActive.load(std::memory_order_acquire)) {
            size_t totalFrames = self->m_crossfadeTotalFrames.load(std::memory_order_relaxed);
            size_t elapsed = self->m_crossfadeElapsedFrames.load(std::memory_order_relaxed);
            size_t cfMixedFrames = 0;

            for (size_t i = 0; i < frameCount; ++i) {
                float t = (totalFrames > 0) ? (static_cast<float>(elapsed) / static_cast<float>(totalFrames)) : 1.0f;
                t = (std::clamp)(t, 0.0f, 1.0f);

                float fadeIn = std::sin(t * 1.57079632679f);
                float fadeOut = std::cos(t * 1.57079632679f);

                Frame oldF;
                if (self->m_crossfadeRingBuffer.Read(&oldF, 1) == 1) {
                    if (i < readCount) {
                        outFrames[i].left = outFrames[i].left * fadeIn + oldF.left * fadeOut;
                        outFrames[i].right = outFrames[i].right * fadeIn + oldF.right * fadeOut;
                    }
                    else {
                        outFrames[i].left = oldF.left * fadeOut;
                        outFrames[i].right = oldF.right * fadeOut;
                    }
                    cfMixedFrames = i + 1;
                }
                else {
                    self->m_crossfadeActive.store(false, std::memory_order_release);
                    break;
                }

                elapsed++;
                if (elapsed >= totalFrames) {
                    self->m_crossfadeActive.store(false, std::memory_order_release);
                    break;
                }
            }
            self->m_crossfadeElapsedFrames.store(elapsed, std::memory_order_relaxed);

            if (cfMixedFrames > readCount) {
                readCount = cfMixedFrames;
            }
        }

        float headroom = self->m_headroomGain.load(std::memory_order_relaxed);

        float rgGain = 1.0f;
        if (self->m_replayGainEnabled.load(std::memory_order_relaxed)) {
            float rgDb = self->m_currentReplayGainDb.load(std::memory_order_relaxed);
            rgGain = std::pow(10.0f, rgDb / 20.0f);
        }

        float nominalGain = headroom * rgGain;

        for (size_t i = 0; i < readCount; ++i) {
            outFrames[i].left *= nominalGain;
            outFrames[i].right *= nominalGain;
        }

        for (int i = 0; i < 10; ++i) {
            float targetGain = self->m_eqGains[i].load(std::memory_order_relaxed);
            if (targetGain != self->m_currentEqGains[i]) {
                self->m_currentEqGains[i] = targetGain;
                ma_peak2_config cfg = ma_peak2_config_init(
                    ma_format_f32, DEFAULT_CHANNELS, pDevice->sampleRate, targetGain, 1.414, Constants::EQ_FREQUENCIES[i]);
                ma_peak2_reinit(&cfg, &self->m_eqFilters[i]);
            }
            if (self->m_currentEqGains[i] != 0.0f && readCount > 0) {
                ma_peak2_process_pcm_frames(&self->m_eqFilters[i], outFrames, outFrames, readCount);
            }
        }

        if (self->m_bassBoostEnabled.load(std::memory_order_relaxed)) {
            float targetBass = self->m_bassBoostLevel.load(std::memory_order_relaxed);
            if (targetBass != self->m_currentBassLevel) {
                self->m_currentBassLevel = targetBass;
                ma_peak2_config bassCfg = ma_peak2_config_init(
                    ma_format_f32, DEFAULT_CHANNELS, pDevice->sampleRate, targetBass, 0.707, 65.0);
                ma_peak2_reinit(&bassCfg, &self->m_bassFilter);
            }
            if (self->m_currentBassLevel > 0.0f && readCount > 0) {
                ma_hpf2_process_pcm_frames(&self->m_subsonicHPF, outFrames, outFrames, readCount);
                ma_peak2_process_pcm_frames(&self->m_bassFilter, outFrames, outFrames, readCount);
            }
        }

        if (readCount > 0) {
            float targetFade = 1.0f;
            if (self->m_fadeEnabled.load(std::memory_order_relaxed)) {
                double pos = self->m_curPlaybackPos.load(std::memory_order_relaxed);
                double dur = self->m_trackDuration.load(std::memory_order_relaxed);
                bool isLoop = self->m_isLoopingActive.load(std::memory_order_relaxed);
                double startAnchor = 0.0;
                double endAnchor = dur;
                if (isLoop) {
                    double lA = self->m_loopPointA.load(std::memory_order_relaxed);
                    double lB = self->m_loopPointB.load(std::memory_order_relaxed);
                    if (lB > lA) {
                        startAnchor = lA;
                        endAnchor = lB;
                    }
                }

                float fadeInSec = self->m_fadeInDuration.load(std::memory_order_relaxed);
                float fadeOutSec = self->m_fadeOutDuration.load(std::memory_order_relaxed);

                float inFactor = 1.0f;
                if (fadeInSec > 0.05f) {
                    double elapsed = pos - startAnchor;
                    if (elapsed >= 0.0 && elapsed < static_cast<double>(fadeInSec)) {
                        inFactor = (std::clamp)(static_cast<float>(elapsed / static_cast<double>(fadeInSec)), 0.0f, 1.0f);
                        inFactor = 0.5f * (1.0f - std::cos(3.14159265f * inFactor));
                    }
                }

                float outFactor = 1.0f;
                if (fadeOutSec > 0.05f && endAnchor > 0.0) {
                    double remaining = endAnchor - pos;
                    if (remaining <= 0.0) {
                        outFactor = 0.0f;
                    }
                    else if (remaining < static_cast<double>(fadeOutSec)) {
                        outFactor = (std::clamp)(static_cast<float>(remaining / static_cast<double>(fadeOutSec)), 0.0f, 1.0f);
                        outFactor = 0.5f * (1.0f - std::cos(3.14159265f * outFactor));
                    }
                }

                targetFade = inFactor * outFactor;
            }

            const float rampStep = 1.0f / (static_cast<float>(pDevice->sampleRate) * 0.25f);
            float smoothPlay = self->m_smoothPlayGain.load(std::memory_order_relaxed);
            float fadeGain = self->m_currentFadeGain.load(std::memory_order_relaxed);

            for (size_t i = 0; i < readCount; ++i) {
                if (smoothPlay < 1.0f) {
                    smoothPlay = (std::min)(1.0f, smoothPlay + rampStep);
                }

                float playRamp = 0.5f * (1.0f - std::cos(3.14159265f * smoothPlay));
                fadeGain = fadeGain * 0.9992f + targetFade * 0.0008f;
                float finalGain = fadeGain * playRamp;
                outFrames[i].left *= finalGain;
                outFrames[i].right *= finalGain;
            }
            self->m_smoothPlayGain.store(smoothPlay, std::memory_order_relaxed);
            self->m_currentFadeGain.store(fadeGain, std::memory_order_relaxed);

            self->ProcessDeMud(outFrames, readCount);
            self->ProcessTransientPunch(outFrames, readCount);
            self->ProcessBassExciter(outFrames, readCount);
            self->ProcessAirBand(outFrames, readCount);
            self->ProcessAutoLoudness(outFrames, readCount);
            self->ProcessStereoWidener(outFrames, readCount);
            self->ProcessChannelMode(outFrames, readCount);

            for (size_t i = 0; i < readCount; ++i) {
                float mono = std::tanh((outFrames[i].left + outFrames[i].right) * 0.5f);
                self->m_fftQueue.try_enqueue(mono);
            }

            if (self->m_liveRecorderEnabled.load(std::memory_order_relaxed) && readCount > 0) {
                std::unique_lock<std::mutex> dvrLock(self->m_dvrMutex, std::try_to_lock);
                if (dvrLock.owns_lock() && self->m_dvrRingBuffer.size() >= 2) {
                    size_t capSamples = self->m_dvrRingBuffer.size() & ~static_cast<size_t>(1);
                    size_t curWriteIdx = self->m_dvrWriteIndex.load(std::memory_order_relaxed) % capSamples;

                    for (size_t i = 0; i < readCount; ++i) {
                        float l = std::tanh(outFrames[i].left);
                        float r = std::tanh(outFrames[i].right);
                        self->m_dvrRingBuffer[curWriteIdx] = static_cast<int16_t>(l * 32767.0f);
                        self->m_dvrRingBuffer[curWriteIdx + 1] = static_cast<int16_t>(r * 32767.0f);
                        curWriteIdx = (curWriteIdx + 2) % capSamples;
                    }
                    self->m_dvrWriteIndex.store(curWriteIdx, std::memory_order_release);

                    size_t curFrames = self->m_dvrRecordedFrames.load(std::memory_order_relaxed);
                    size_t maxFrames = capSamples / DEFAULT_CHANNELS;
                    self->m_dvrRecordedFrames.store((std::min)(maxFrames, curFrames + readCount), std::memory_order_release);
                }
            }

            bool subEnabled = self->m_subDirectEnabled.load(std::memory_order_relaxed);
            size_t subProcessCount = (std::min)(readCount, self->m_subFrames.size());
            if (subEnabled && subProcessCount > 0) {
                std::memcpy(self->m_subFrames.data(), outFrames, subProcessCount * sizeof(Frame));
                ma_lpf2_process_pcm_frames(&self->m_subLPF, self->m_subFrames.data(), self->m_subFrames.data(), subProcessCount);
            }

            float finalVol = (std::max)(0.0f, self->m_masterVolume.load(std::memory_order_relaxed));
            for (size_t i = 0; i < readCount; ++i) {
                outFrames[i].left *= finalVol;
                outFrames[i].right *= finalVol;
            }

            if (subEnabled && subProcessCount > 0) {
                float subLevel = self->m_subDirectLevel.load(std::memory_order_relaxed);
                float volFactor = (std::clamp)(finalVol, 0.0f, 1.0f);
                float blend = subLevel * (1.0f - volFactor);

                if (blend > 0.001f) {
                    for (size_t i = 0; i < subProcessCount; ++i) {
                        outFrames[i].left += self->m_subFrames[i].left * blend;
                        outFrames[i].right += self->m_subFrames[i].right * blend;
                    }
                }
            }

            self->ProcessLimiter(outFrames, readCount);
        }

        float maxL = 0.0f, maxR = 0.0f;
        for (size_t i = 0; i < readCount; ++i) {
            maxL = (std::max)(maxL, std::abs(outFrames[i].left));
            maxR = (std::max)(maxR, std::abs(outFrames[i].right));
        }
        self->m_vuLeft.store(maxL, std::memory_order_relaxed);
        self->m_vuRight.store(maxR, std::memory_order_relaxed);

        if (readCount < frameCount) {
            std::memset(outFrames + readCount, 0, (frameCount - readCount) * sizeof(Frame));
            if (readCount == 0) {
                for (size_t i = 0; i < SPECTRUM_BANDS; ++i) {
                    float current = self->m_spectrumBands[i].load(std::memory_order_relaxed);
                    self->m_spectrumBands[i].store(current * 0.85f, std::memory_order_relaxed);
                }
            }
        }
    }
}