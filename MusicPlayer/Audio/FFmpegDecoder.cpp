#include "FFmpegDecoder.h"
#include <iostream>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cmath>
#include <thread>

namespace Audio {

    FFmpegDecoder::FFmpegDecoder() {
        avformat_network_init();
    }

    FFmpegDecoder::~FFmpegDecoder() {
        Close();
        avformat_network_deinit();
    }

    void FFmpegDecoder::CleanupFFmpegResources() {
        if (m_swrCtx) {
            swr_free(&m_swrCtx);
            m_swrCtx = nullptr;
        }
        if (m_codecCtx) {
            avcodec_free_context(&m_codecCtx);
            m_codecCtx = nullptr;
        }
        if (m_formatCtx) {
            avformat_close_input(&m_formatCtx);
            m_formatCtx = nullptr;
        }
        m_audioStreamIndex = -1;
        m_durationSeconds.store(0.0, std::memory_order_relaxed);
    }

    bool FFmpegDecoder::ReconfigureResampler() {
        if (!m_codecCtx) return false;
        if (m_swrCtx) {
            swr_free(&m_swrCtx);
            m_swrCtx = nullptr;
        }

        AVChannelLayout outLayout;
        av_channel_layout_default(&outLayout, DEFAULT_CHANNELS);

        int inRate = m_codecCtx->sample_rate > 0 ? m_codecCtx->sample_rate : DEFAULT_SAMPLE_RATE;
        uint32_t targetOut = m_outputSampleRate.load(std::memory_order_relaxed);
        int outRate = targetOut > 0 ? static_cast<int>(targetOut) : (m_sourceSampleRate > 0 ? static_cast<int>(m_sourceSampleRate) : DEFAULT_SAMPLE_RATE);

        int swrInitResult = swr_alloc_set_opts2(
            &m_swrCtx,
            &outLayout,
            AV_SAMPLE_FMT_FLT,
            outRate,
            &m_codecCtx->ch_layout,
            m_codecCtx->sample_fmt,
            inRate,
            0,
            nullptr
        );

        av_channel_layout_uninit(&outLayout);
        if (swrInitResult < 0 || swr_init(m_swrCtx) < 0) return false;

        m_soundTouch.setSampleRate(outRate);
        m_soundTouch.setChannels(DEFAULT_CHANNELS);
        m_soundTouch.setSetting(SETTING_USE_QUICKSEEK, 0);
        m_soundTouch.setSetting(SETTING_USE_AA_FILTER, 1);

        float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
        bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
        if (pitchShift) {
            m_soundTouch.setTempo(1.0f);
            m_soundTouch.setRate(curSpeed);
        }
        else {
            m_soundTouch.setRate(1.0f);
            m_soundTouch.setTempo(curSpeed);
        }
        return true;
    }

    void FFmpegDecoder::SetPlaybackSpeed(float speed) {
        speed = (std::clamp)(speed, 0.5f, 2.0f);
        float oldSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
        if (std::abs(oldSpeed - speed) > 0.001f) {
            m_playbackSpeed.store(speed, std::memory_order_relaxed);
            m_speedChanged.store(true, std::memory_order_release);
        }
    }

    void FFmpegDecoder::SetPitchShiftEnabled(bool enabled) {
        if (m_pitchShift.load(std::memory_order_relaxed) != enabled) {
            m_pitchShift.store(enabled, std::memory_order_relaxed);
            m_pitchShiftChanged.store(true, std::memory_order_release);
        }
    }

    void FFmpegDecoder::SetOutputSampleRate(uint32_t sampleRate) {
        m_forcedOutputSampleRate.store(sampleRate, std::memory_order_release);
        uint32_t target = (sampleRate > 0) ? sampleRate : m_sourceSampleRate;
        if (target == 0) target = DEFAULT_SAMPLE_RATE;
        if (target == m_outputSampleRate.load(std::memory_order_relaxed)) return;

        bool wasRunning = m_isRunning.load(std::memory_order_acquire);
        double resumePos = 0.0;
        AudioRingBuffer* rb = m_pRingBuffer;
        if (wasRunning) {
            resumePos = GetCurrentPositionInSeconds();
            StopDecoding();
        }

        {
            std::lock_guard<std::mutex> lock(m_decoderMutex);
            m_outputSampleRate.store(target, std::memory_order_release);
            if (m_codecCtx) {
                ReconfigureResampler();
                m_soundTouch.clear();
            }
        }

        if (wasRunning && rb) {
            StartDecoding(rb, resumePos);
        }
    }

    bool FFmpegDecoder::OpenFile(const std::string& filePath) {
        StopDecoding();
        std::lock_guard<std::mutex> lock(m_decoderMutex);
        CleanupFFmpegResources();

        if (filePath.empty()) return false;

        std::string actualPath = filePath;
        m_isCueTrack = false;
        m_cueStartSeconds = 0.0;
        m_cueEndSeconds = 0.0;

        size_t cuePos = filePath.find("?cue_start=");
        if (cuePos != std::string::npos) {
            actualPath = filePath.substr(0, cuePos);
            std::string q = filePath.substr(cuePos + 1);
            try {
                size_t sPos = q.find("cue_start=");
                if (sPos != std::string::npos) m_cueStartSeconds = std::stod(q.substr(sPos + 10));
                size_t ePos = q.find("cue_end=");
                if (ePos != std::string::npos) m_cueEndSeconds = std::stod(q.substr(ePos + 8));
                m_isCueTrack = true;
            }
            catch (...) {}
        }

        AVDictionary* formatOpts = nullptr;
        bool isNetwork = (actualPath.rfind("http://", 0) == 0 || actualPath.rfind("https://", 0) == 0 ||
            actualPath.rfind("rtsp://", 0) == 0 || actualPath.rfind("rtmp://", 0) == 0);

        if (isNetwork) {
            av_dict_set(&formatOpts, "timeout", "10000000", 0);
            av_dict_set(&formatOpts, "reconnect", "1", 0);
            av_dict_set(&formatOpts, "reconnect_streamed", "1", 0);
            av_dict_set(&formatOpts, "reconnect_delay_max", "5", 0);
        }

        int openResult = avformat_open_input(&m_formatCtx, actualPath.c_str(), nullptr, &formatOpts);
        if (formatOpts) {
            av_dict_free(&formatOpts);
        }

        if (openResult < 0) {
            return false;
        }

        if (avformat_find_stream_info(m_formatCtx, nullptr) < 0) {
            CleanupFFmpegResources();
            return false;
        }

        const AVCodec* codec = nullptr;
        m_audioStreamIndex = av_find_best_stream(m_formatCtx, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
        if (m_audioStreamIndex < 0 || !codec) {
            CleanupFFmpegResources();
            return false;
        }

        m_codecCtx = avcodec_alloc_context3(codec);
        if (!m_codecCtx) {
            CleanupFFmpegResources();
            return false;
        }

        if (avcodec_parameters_to_context(m_codecCtx, m_formatCtx->streams[m_audioStreamIndex]->codecpar) < 0) {
            CleanupFFmpegResources();
            return false;
        }

        if (avcodec_open2(m_codecCtx, codec, nullptr) < 0) {
            CleanupFFmpegResources();
            return false;
        }

        m_sourceSampleRate = (m_codecCtx->sample_rate > 0) ? m_codecCtx->sample_rate : DEFAULT_SAMPLE_RATE;
        uint32_t forcedRate = m_forcedOutputSampleRate.load(std::memory_order_relaxed);
        m_outputSampleRate.store((forcedRate > 0) ? forcedRate : m_sourceSampleRate, std::memory_order_release);

        if (m_isCueTrack && m_cueEndSeconds > m_cueStartSeconds) {
            m_durationSeconds.store(m_cueEndSeconds - m_cueStartSeconds, std::memory_order_relaxed);
        }
        else if (m_formatCtx->duration != AV_NOPTS_VALUE) {
            m_durationSeconds.store(static_cast<double>(m_formatCtx->duration) / AV_TIME_BASE, std::memory_order_relaxed);
        }
        else {
            m_durationSeconds.store(0.0, std::memory_order_relaxed);
        }

        if (!ReconfigureResampler()) {
            CleanupFFmpegResources();
            return false;
        }

        m_soundTouch.clear();

        m_currentPositionSeconds.store(0.0, std::memory_order_relaxed);
        m_isFinished.store(false, std::memory_order_relaxed);
        m_eofFlushed = false;
        return true;
    }

    double FFmpegDecoder::GetCurrentPositionInSeconds() const {
        double pos = m_currentPositionSeconds.load(std::memory_order_relaxed);
        uint32_t outRate = m_outputSampleRate.load(std::memory_order_relaxed);
        if (outRate == 0) outRate = m_sourceSampleRate;
        if (m_pRingBuffer && outRate > 0) {
            float speed = m_playbackSpeed.load(std::memory_order_relaxed);
            if (speed <= 0.01f) speed = 1.0f;
            double bufferedFrames = static_cast<double>(m_pRingBuffer->SizeApprox());
            double bufferedSec = (bufferedFrames / static_cast<double>(outRate)) * static_cast<double>(speed);
            pos -= bufferedSec;
            if (pos < 0.0) pos = 0.0;
        }
        double dur = m_durationSeconds.load(std::memory_order_relaxed);
        if (dur > 0.0 && pos > dur) {
            pos = dur;
        }
        return pos;
    }

    void FFmpegDecoder::Close() {
        StopDecoding();
        std::lock_guard<std::mutex> lock(m_decoderMutex);
        m_pRingBuffer = nullptr;
        CleanupFFmpegResources();
    }

    void FFmpegDecoder::StartDecoding(AudioRingBuffer* ringBuffer, double startPosition) {
        if (!m_formatCtx || !m_codecCtx || !ringBuffer) return;

        StopDecoding();
        m_pRingBuffer = ringBuffer;
        ringBuffer->Clear();
        m_soundTouch.clear();

        double initialPos = m_isCueTrack ? (m_cueStartSeconds + startPosition) : startPosition;
        if (initialPos > 0.0) {
            m_currentPositionSeconds.store(startPosition, std::memory_order_relaxed);
            m_seekTargetSeconds.store(initialPos, std::memory_order_release);
            m_isSeeking.store(true, std::memory_order_release);
        }
        else {
            m_isSeeking.store(false, std::memory_order_release);
        }

        m_eofFlushed = false;
        m_isRunning.store(true, std::memory_order_release);
        m_isFinished.store(false, std::memory_order_release);
        m_decodeThread = std::thread(&FFmpegDecoder::DecodeLoop, this, ringBuffer);
    }

    void FFmpegDecoder::StopDecoding() {
        m_isRunning.store(false, std::memory_order_release);
        m_bufferCv.notify_all();
        if (m_decodeThread.joinable()) {
            m_decodeThread.join();
        }
    }

    void FFmpegDecoder::Seek(double targetSeconds) {
        if (targetSeconds < 0.0) targetSeconds = 0.0;
        double dur = m_durationSeconds.load(std::memory_order_relaxed);
        if (dur > 0.0 && targetSeconds > dur) {
            targetSeconds = dur;
        }
        double actualTarget = m_isCueTrack ? (m_cueStartSeconds + targetSeconds) : targetSeconds;
        m_currentPositionSeconds.store(targetSeconds, std::memory_order_relaxed);
        m_seekTargetSeconds.store(actualTarget, std::memory_order_release);
        m_isFinished.store(false, std::memory_order_release);
        m_isSeeking.store(true, std::memory_order_release);
        m_bufferCv.notify_all();
    }

    std::vector<Frame> FFmpegDecoder::ExtractRemainingFrames(double maxSeconds) {
        std::vector<Frame> tail;
        if (!m_formatCtx || !m_codecCtx || !m_swrCtx || maxSeconds <= 0.0) return tail;

        StopDecoding();
        std::lock_guard<std::mutex> lock(m_decoderMutex);

        uint32_t outRate = m_outputSampleRate.load(std::memory_order_relaxed);
        size_t maxFrames = static_cast<size_t>(maxSeconds * (outRate > 0 ? outRate : DEFAULT_SAMPLE_RATE));
        tail.reserve(maxFrames);

        if (m_pRingBuffer) {
            Frame tempFrame;
            while (tail.size() < maxFrames && m_pRingBuffer->Read(&tempFrame, 1) == 1) {
                tail.push_back(tempFrame);
            }
        }

        AVPacket* pkt = av_packet_alloc();
        AVFrame* frm = av_frame_alloc();
        std::vector<Frame> resampleBuf(8192);
        std::vector<Frame> stretchBuf(8192);

        float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
        bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
        bool useSoundTouch = (std::abs(curSpeed - 1.0f) >= 0.005f || pitchShift);

        if (useSoundTouch) {
            uint numRecv = 0;
            while (tail.size() < maxFrames && (numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchBuf.data()), static_cast<uint>(stretchBuf.size()))) > 0) {
                size_t toCopy = (std::min)(static_cast<size_t>(numRecv), maxFrames - tail.size());
                tail.insert(tail.end(), stretchBuf.begin(), stretchBuf.begin() + toCopy);
            }
        }

        double currentDecodedSec = m_currentPositionSeconds.load(std::memory_order_relaxed);
        if (m_isCueTrack) currentDecodedSec += m_cueStartSeconds;
        AVRational timeBase = m_formatCtx->streams[m_audioStreamIndex]->time_base;

        while (tail.size() < maxFrames && av_read_frame(m_formatCtx, pkt) >= 0) {
            if (pkt->stream_index == m_audioStreamIndex) {
                if (avcodec_send_packet(m_codecCtx, pkt) == 0) {
                    while (avcodec_receive_frame(m_codecCtx, frm) == 0) {
                        double frameDur = static_cast<double>(frm->nb_samples) / static_cast<double>(m_codecCtx->sample_rate > 0 ? m_codecCtx->sample_rate : 48000);
                        if (frm->pts != AV_NOPTS_VALUE) {
                            double ptsSec = static_cast<double>(frm->pts) * av_q2d(timeBase);
                            if (std::abs(ptsSec - currentDecodedSec) > 1.0) currentDecodedSec = ptsSec;
                        }
                        double startPts = currentDecodedSec;
                        currentDecodedSec += frameDur;

                        if (m_isCueTrack && m_cueEndSeconds > m_cueStartSeconds && startPts >= m_cueEndSeconds) {
                            av_packet_unref(pkt);
                            goto finish_extract;
                        }

                        int out_samples = swr_get_out_samples(m_swrCtx, frm->nb_samples);
                        if (out_samples < 4096) out_samples = 4096;
                        if (out_samples > static_cast<int>(resampleBuf.size())) resampleBuf.resize(out_samples);
                        uint8_t* outPtr = reinterpret_cast<uint8_t*>(resampleBuf.data());
                        int converted = swr_convert(
                            m_swrCtx,
                            &outPtr,
                            out_samples,
                            const_cast<const uint8_t**>(frm->data),
                            frm->nb_samples
                        );
                        if (converted > 0) {
                            if (!useSoundTouch) {
                                size_t toCopy = (std::min)(static_cast<size_t>(converted), maxFrames - tail.size());
                                tail.insert(tail.end(), resampleBuf.begin(), resampleBuf.begin() + toCopy);
                            }
                            else {
                                m_soundTouch.putSamples(reinterpret_cast<const float*>(resampleBuf.data()), static_cast<uint>(converted));
                                uint numRecv = 0;
                                while (tail.size() < maxFrames && (numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchBuf.data()), static_cast<uint>(stretchBuf.size()))) > 0) {
                                    size_t toCopy = (std::min)(static_cast<size_t>(numRecv), maxFrames - tail.size());
                                    tail.insert(tail.end(), stretchBuf.begin(), stretchBuf.begin() + toCopy);
                                }
                            }
                            if (tail.size() >= maxFrames) break;
                        }
                    }
                }
            }
            av_packet_unref(pkt);
        }

    finish_extract:
        av_frame_free(&frm);
        av_packet_free(&pkt);
        m_isFinished.store(true, std::memory_order_release);

        return tail;
    }

    void FFmpegDecoder::DecodeLoop(AudioRingBuffer* ringBuffer) {
        AVPacket* packet = av_packet_alloc();
        AVFrame* frame = av_frame_alloc();

        std::vector<Frame> resampledBuffer(8192);
        std::vector<Frame> stretchedFrames(32768);

        AVRational timeBase = m_formatCtx->streams[m_audioStreamIndex]->time_base;
        bool isEOF = false;
        double currentDecodedSeconds = 0.0;

        while (m_isRunning.load(std::memory_order_relaxed)) {
            if (m_isSeeking.load(std::memory_order_acquire)) {
                double seekTime = m_seekTargetSeconds.load(std::memory_order_relaxed);
                int64_t targetTimestamp = static_cast<int64_t>(seekTime / av_q2d(timeBase));

                avcodec_flush_buffers(m_codecCtx);
                if (m_swrCtx) {
                    swr_init(m_swrCtx);        
                }
                if (av_seek_frame(m_formatCtx, m_audioStreamIndex, targetTimestamp, AVSEEK_FLAG_BACKWARD) >= 0 ||
                    av_seek_frame(m_formatCtx, m_audioStreamIndex, targetTimestamp, AVSEEK_FLAG_ANY) >= 0) {
                    double relSeekPos = m_isCueTrack ? (std::max)(0.0, seekTime - m_cueStartSeconds) : seekTime;
                    m_currentPositionSeconds.store(relSeekPos, std::memory_order_relaxed);
                    m_exactSeekTarget.store(seekTime, std::memory_order_release);
                    currentDecodedSeconds = seekTime;
                    m_soundTouch.clear();
                    ringBuffer->Clear();
                }
                m_isSeeking.store(false, std::memory_order_release);
                m_isFinished.store(false, std::memory_order_release);
                isEOF = false;
                m_eofFlushed = false;
            }

            if (m_pitchShiftChanged.load(std::memory_order_acquire) || m_speedChanged.load(std::memory_order_acquire)) {
                float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
                bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
                if (pitchShift) {
                    m_soundTouch.setTempo(1.0f);
                    m_soundTouch.setRate(curSpeed);
                }
                else {
                    m_soundTouch.setRate(1.0f);
                    m_soundTouch.setTempo(curSpeed);
                }
                if (std::abs(curSpeed - 1.0f) < 0.005f && !pitchShift) {
                    m_soundTouch.clear();
                }
                m_pitchShiftChanged.store(false, std::memory_order_release);
                m_speedChanged.store(false, std::memory_order_release);
            }

            uint32_t outRate = m_outputSampleRate.load(std::memory_order_relaxed);
            size_t targetBufferFrames = static_cast<size_t>(outRate > 0 ? outRate : DEFAULT_SAMPLE_RATE) * 2;
            if (ringBuffer->SizeApprox() > targetBufferFrames) {
                std::unique_lock<std::mutex> lock(m_bufferMutex);
                m_bufferCv.wait_for(lock, std::chrono::milliseconds(50), [&]() {
                    return ringBuffer->SizeApprox() <= targetBufferFrames || !m_isRunning.load(std::memory_order_relaxed) || m_isSeeking.load(std::memory_order_acquire);
                    });
                continue;
            }

            if (!isEOF) {
                int ret = av_read_frame(m_formatCtx, packet);
                if (ret < 0) {
                    isEOF = true;
                    avcodec_send_packet(m_codecCtx, nullptr);
                }
            }

            if (isEOF) {
                if (!m_eofFlushed) {
                    while (avcodec_receive_frame(m_codecCtx, frame) == 0 && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                        int out_samples = swr_get_out_samples(m_swrCtx, frame->nb_samples);
                        if (out_samples < 4096) out_samples = 4096;
                        if (out_samples > static_cast<int>(resampledBuffer.size())) resampledBuffer.resize(out_samples);
                        uint8_t* outDataPtr = reinterpret_cast<uint8_t*>(resampledBuffer.data());
                        int convertedSamples = swr_convert(m_swrCtx, &outDataPtr, out_samples, const_cast<const uint8_t**>(frame->data), frame->nb_samples);
                        if (convertedSamples > 0) {
                            float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
                            bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
                            if (std::abs(curSpeed - 1.0f) < 0.005f && !pitchShift) {
                                size_t written = 0;
                                while (written < static_cast<size_t>(convertedSamples) && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                    written += ringBuffer->Write(resampledBuffer.data() + written, convertedSamples - written);
                                    if (written < static_cast<size_t>(convertedSamples)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                }
                            }
                            else {
                                m_soundTouch.putSamples(reinterpret_cast<const float*>(resampledBuffer.data()), static_cast<uint>(convertedSamples));
                                uint numRecv = 0;
                                do {
                                    if (stretchedFrames.size() < 8192) stretchedFrames.resize(8192);
                                    numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchedFrames.data()), static_cast<uint>(stretchedFrames.size()));
                                    if (numRecv > 0) {
                                        size_t written = 0;
                                        while (written < numRecv && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                            written += ringBuffer->Write(stretchedFrames.data() + written, numRecv - written);
                                            if (written < numRecv) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                        }
                                    }
                                } while (numRecv > 0 && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed));
                            }
                        }
                    }

                    if (m_swrCtx && !m_isSeeking.load(std::memory_order_relaxed)) {
                        int out_samples = 4096;
                        if (out_samples > static_cast<int>(resampledBuffer.size())) resampledBuffer.resize(out_samples);
                        uint8_t* outDataPtr = reinterpret_cast<uint8_t*>(resampledBuffer.data());
                        int convertedSamples = swr_convert(m_swrCtx, &outDataPtr, out_samples, nullptr, 0);
                        if (convertedSamples > 0) {
                            float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
                            bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
                            if (std::abs(curSpeed - 1.0f) < 0.005f && !pitchShift) {
                                size_t written = 0;
                                while (written < static_cast<size_t>(convertedSamples) && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                    written += ringBuffer->Write(resampledBuffer.data() + written, convertedSamples - written);
                                    if (written < static_cast<size_t>(convertedSamples)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                }
                            }
                            else {
                                m_soundTouch.putSamples(reinterpret_cast<const float*>(resampledBuffer.data()), static_cast<uint>(convertedSamples));
                                uint numRecv = 0;
                                do {
                                    if (stretchedFrames.size() < 8192) stretchedFrames.resize(8192);
                                    numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchedFrames.data()), static_cast<uint>(stretchedFrames.size()));
                                    if (numRecv > 0) {
                                        size_t written = 0;
                                        while (written < numRecv && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                            written += ringBuffer->Write(stretchedFrames.data() + written, numRecv - written);
                                            if (written < numRecv) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                        }
                                    }
                                } while (numRecv > 0 && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed));
                            }
                        }
                    }

                    float curSpeedEof = m_playbackSpeed.load(std::memory_order_relaxed);
                    bool pitchShiftEof = m_pitchShift.load(std::memory_order_relaxed);
                    if ((std::abs(curSpeedEof - 1.0f) >= 0.005f || pitchShiftEof) && !m_isSeeking.load(std::memory_order_relaxed)) {
                        m_soundTouch.flush();
                        uint numRecv = 0;
                        do {
                            if (stretchedFrames.size() < 8192) stretchedFrames.resize(8192);
                            numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchedFrames.data()), static_cast<uint>(stretchedFrames.size()));
                            if (numRecv > 0) {
                                size_t written = 0;
                                while (written < numRecv && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                    written += ringBuffer->Write(stretchedFrames.data() + written, numRecv - written);
                                    if (written < numRecv) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                }
                            }
                        } while (numRecv > 0 && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed));
                    }

                    if (!m_isSeeking.load(std::memory_order_relaxed)) {
                        double dur = m_durationSeconds.load(std::memory_order_relaxed);
                        if (dur > 0.0) {
                            m_currentPositionSeconds.store(dur, std::memory_order_relaxed);
                        }
                        m_eofFlushed = true;
                    }
                }

                if (m_eofFlushed && !m_isSeeking.load(std::memory_order_relaxed) && ringBuffer->SizeApprox() == 0) {
                    m_isFinished.store(true, std::memory_order_release);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                continue;
            }

            if (packet->stream_index == m_audioStreamIndex) {
                if (avcodec_send_packet(m_codecCtx, packet) == 0) {
                    while (avcodec_receive_frame(m_codecCtx, frame) == 0 && m_isRunning.load(std::memory_order_relaxed)) {
                        double frameDur = static_cast<double>(frame->nb_samples) / static_cast<double>(m_codecCtx->sample_rate > 0 ? m_codecCtx->sample_rate : 48000);

                        if (frame->pts != AV_NOPTS_VALUE) {
                            double ptsSec = static_cast<double>(frame->pts) * av_q2d(timeBase);
                            if (std::abs(ptsSec - currentDecodedSeconds) > 1.0) {
                                currentDecodedSeconds = ptsSec;
                            }
                        }

                        double startPts = currentDecodedSeconds;
                        currentDecodedSeconds += frameDur;

                        if (m_isCueTrack && m_cueEndSeconds > m_cueStartSeconds && startPts >= m_cueEndSeconds) {
                            isEOF = true;
                            avcodec_send_packet(m_codecCtx, nullptr);
                            break;
                        }

                        double exactTarget = m_exactSeekTarget.load(std::memory_order_relaxed);
                        if (exactTarget >= 0.0) {
                            if (startPts + frameDur < exactTarget) {
                                continue;
                            }
                            else {
                                m_exactSeekTarget.store(-1.0, std::memory_order_release);
                            }
                        }

                        int out_samples = swr_get_out_samples(m_swrCtx, frame->nb_samples);
                        if (out_samples < 4096) out_samples = 4096;
                        if (out_samples > resampledBuffer.size()) resampledBuffer.resize(out_samples);
                        uint8_t* outDataPtr = reinterpret_cast<uint8_t*>(resampledBuffer.data());
                        int convertedSamples = swr_convert(m_swrCtx, &outDataPtr, out_samples, const_cast<const uint8_t**>(frame->data), frame->nb_samples);

                        if (convertedSamples > 0) {
                            double relPos = m_isCueTrack ? (startPts + frameDur - m_cueStartSeconds) : (startPts + frameDur);
                            if (relPos < 0.0) relPos = 0.0;
                            m_currentPositionSeconds.store(relPos, std::memory_order_relaxed);

                            float curSpeed = m_playbackSpeed.load(std::memory_order_relaxed);
                            bool pitchShift = m_pitchShift.load(std::memory_order_relaxed);
                            if (std::abs(curSpeed - 1.0f) < 0.005f && !pitchShift) {
                                size_t written = 0;
                                while (written < static_cast<size_t>(convertedSamples) && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                    written += ringBuffer->Write(resampledBuffer.data() + written, convertedSamples - written);
                                    if (written < static_cast<size_t>(convertedSamples)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                }
                            }
                            else {
                                m_soundTouch.putSamples(reinterpret_cast<const float*>(resampledBuffer.data()), static_cast<uint>(convertedSamples));
                                uint numRecv = 0;
                                do {
                                    if (stretchedFrames.size() < 8192) stretchedFrames.resize(8192);
                                    numRecv = m_soundTouch.receiveSamples(reinterpret_cast<float*>(stretchedFrames.data()), stretchedFrames.size());
                                    if (numRecv > 0) {
                                        size_t written = 0;
                                        while (written < numRecv && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed)) {
                                            written += ringBuffer->Write(stretchedFrames.data() + written, numRecv - written);
                                            if (written < numRecv) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                        }
                                    }
                                } while (numRecv > 0 && m_isRunning.load(std::memory_order_relaxed) && !m_isSeeking.load(std::memory_order_relaxed));
                            }
                        }
                        if (m_isSeeking.load(std::memory_order_relaxed)) {
                            break;
                        }
                    }
                }
            }
            av_packet_unref(packet);
        }

        av_frame_free(&frame);
        av_packet_free(&packet);
    }

}