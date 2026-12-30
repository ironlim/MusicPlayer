#include "WaveformGenerator.h"
#include <cmath>
#include <algorithm>
#include <SoundTouch/BPMDetect.h>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <libavutil/channel_layout.h>
}

namespace Audio {

    WaveformGenerator::WaveformGenerator() = default;

    WaveformGenerator::~WaveformGenerator() {
        Cancel();
    }

    void WaveformGenerator::Cancel() {
        m_isRunning.store(false, std::memory_order_release);
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

    void WaveformGenerator::GenerateAsync(const std::string& filePath, size_t targetPoints) {
        Cancel();
        if (filePath.empty()) return;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_points.assign(targetPoints, 0.05f);
            m_detectedBPM.store(0.0f, std::memory_order_release);
            m_isReady.store(false, std::memory_order_release);
        }
        m_isRunning.store(true, std::memory_order_release);
        m_thread = std::thread(&WaveformGenerator::WorkerThread, this, filePath, targetPoints);
    }

    void WaveformGenerator::SetPrecomputedData(const std::vector<float>& points, float bpm) {
        Cancel();
        std::lock_guard<std::mutex> lock(m_mutex);
        m_points = points;
        m_detectedBPM.store(bpm, std::memory_order_release);
        m_isReady.store(true, std::memory_order_release);
    }

    std::vector<float> WaveformGenerator::GetWaveformPoints() {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_points;
    }

    void WaveformGenerator::WorkerThread(std::string filePath, size_t targetPoints) {
        if (filePath.empty()) {
            m_isRunning.store(false, std::memory_order_release);
            return;
        }
        AVDictionary* formatOpts = nullptr;
        bool isNetwork = (filePath.rfind("http://", 0) == 0 || filePath.rfind("https://", 0) == 0 || filePath.rfind("rtsp://", 0) == 0 || filePath.rfind("rtmp://", 0) == 0);
        if (isNetwork) {
            av_dict_set(&formatOpts, "timeout", "8000000", 0);
            av_dict_set(&formatOpts, "reconnect", "1", 0);
        }

        AVFormatContext* formatCtx = nullptr;
        if (avformat_open_input(&formatCtx, filePath.c_str(), nullptr, &formatOpts) < 0) {
            if (formatOpts) av_dict_free(&formatOpts);
            m_isRunning.store(false, std::memory_order_release);
            return;
        }
        if (formatOpts) av_dict_free(&formatOpts);
        if (avformat_find_stream_info(formatCtx, nullptr) < 0) {
            avformat_close_input(&formatCtx);
            m_isRunning.store(false, std::memory_order_release);
            return;
        }

        const AVCodec* codec = nullptr;
        int audioIndex = av_find_best_stream(formatCtx, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
        if (audioIndex < 0 || !codec) {
            avformat_close_input(&formatCtx);
            m_isRunning.store(false, std::memory_order_release);
            return;
        }

        AVCodecContext* codecCtx = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(codecCtx, formatCtx->streams[audioIndex]->codecpar);
        if (avcodec_open2(codecCtx, codec, nullptr) < 0) {
            avcodec_free_context(&codecCtx);
            avformat_close_input(&formatCtx);
            m_isRunning.store(false, std::memory_order_release);
            return;
        }

        SwrContext* swrCtx = nullptr;
        AVChannelLayout outLayout;
        av_channel_layout_default(&outLayout, 2);
        int sampleRate = codecCtx->sample_rate > 0 ? codecCtx->sample_rate : 48000;

        swr_alloc_set_opts2(&swrCtx, &outLayout, AV_SAMPLE_FMT_FLT, sampleRate, &codecCtx->ch_layout, codecCtx->sample_fmt, codecCtx->sample_rate, 0, nullptr);
        swr_init(swrCtx);
        av_channel_layout_uninit(&outLayout);

        soundtouch::BPMDetect bpmDetector(2, sampleRate);
        AVPacket* packet = av_packet_alloc();
        AVFrame* frame = av_frame_alloc();

        int64_t totalDuration = formatCtx->duration;
        std::vector<float> result(targetPoints, 0.05f);
        std::vector<float> resampledBuffer(8192 * 2);

        int64_t accumulatedSamples = 0;
        double durSec = (totalDuration > 0) ? (static_cast<double>(totalDuration) / AV_TIME_BASE) : 0.0;
        float globalMaxWaveform = 0.05f;

        while (m_isRunning.load(std::memory_order_relaxed) && av_read_frame(formatCtx, packet) >= 0) {
            if (packet->stream_index == audioIndex) {
                if (avcodec_send_packet(codecCtx, packet) == 0) {
                    while (avcodec_receive_frame(codecCtx, frame) == 0) {

                        int out_samples = swr_get_out_samples(swrCtx, frame->nb_samples);
                        if (out_samples < 4096) out_samples = 4096;
                        if (out_samples * 2 > resampledBuffer.size()) resampledBuffer.resize(out_samples * 2);
                        uint8_t* outPtr = reinterpret_cast<uint8_t*>(resampledBuffer.data());
                        int converted = swr_convert(swrCtx, &outPtr, out_samples, const_cast<const uint8_t**>(frame->data), frame->nb_samples);

                        if (converted > 0) {
                            double curSampleTime = static_cast<double>(accumulatedSamples) / static_cast<double>(sampleRate);
                            if (curSampleTime <= 75.0) {
                                bpmDetector.inputSamples(resampledBuffer.data(), converted);
                            }

                            float maxSampleForWaveform = 0.05f;
                            for (int i = 0; i < converted * 2; ++i) {
                                float absVal = std::abs(resampledBuffer[i]);
                                if (absVal > maxSampleForWaveform) maxSampleForWaveform = absVal;
                            }
                            if (maxSampleForWaveform > globalMaxWaveform) {
                                globalMaxWaveform = maxSampleForWaveform;
                            }

                            double sec = (frame->pts != AV_NOPTS_VALUE) ?
                                (static_cast<double>(frame->pts) * av_q2d(formatCtx->streams[audioIndex]->time_base)) : curSampleTime;

                            accumulatedSamples += converted;

                            if (durSec > 0.0) {
                                size_t ptIdx = static_cast<size_t>((sec / durSec) * targetPoints);
                                if (ptIdx < targetPoints) {
                                    result[ptIdx] = (std::max)(result[ptIdx], (std::min)(maxSampleForWaveform, 1.0f));
                                }
                            }
                        }
                    }
                }
            }
            av_packet_unref(packet);
        }

        if (globalMaxWaveform > 0.08f && globalMaxWaveform < 0.90f) {
            float normFactor = 0.90f / globalMaxWaveform;
            for (auto& pt : result) {
                pt = (std::clamp)(pt * normFactor, 0.05f, 1.0f);
            }
        }

        float bestBpm = bpmDetector.getBpm();
        if (bestBpm <= 0.0f || std::isnan(bestBpm)) {
            bestBpm = 0.0f;
        }

        if (swrCtx) swr_free(&swrCtx);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codecCtx);
        avformat_close_input(&formatCtx);

        if (m_isRunning.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_points = result;
            m_detectedBPM.store(bestBpm, std::memory_order_release);
            m_isReady.store(true, std::memory_order_release);
        }
        m_isRunning.store(false, std::memory_order_release);
    }
}