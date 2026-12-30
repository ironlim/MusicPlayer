#pragma once
#include "AudioTypes.h"
#include "../readerwriterqueue.h"
#include <atomic>
#include <cstdint>
#include <vector>
#include <cstddef>

namespace Audio {
    class AudioRingBuffer {
    public:
        explicit AudioRingBuffer(size_t capacityInFrames = 48000)
            : m_queue(capacityInFrames) {}

        size_t Write(const Frame* data, size_t frameCount) {
            size_t written = 0;
            for (size_t i = 0; i < frameCount; ++i) {
                if (m_queue.try_enqueue(data[i])) {
                    written++;
                }
                else {
                    break;
                }
            }
            if (written > 0) {
                m_totalWritten.fetch_add(written, std::memory_order_release);
            }
            return written;
        }

        void DrainDiscarded() {
            uint64_t discardTarget = m_discardUntil.load(std::memory_order_acquire);
            uint64_t readSoFar = m_totalRead.load(std::memory_order_relaxed);
            if (readSoFar < discardTarget) {
                Frame dummy;
                while (readSoFar < discardTarget && m_queue.try_dequeue(dummy)) {
                    readSoFar++;
                }
                m_totalRead.store(readSoFar, std::memory_order_release);
            }
        }

        size_t Read(Frame* outData, size_t frameCount) {
            DrainDiscarded();
            size_t readCount = 0;
            for (size_t i = 0; i < frameCount; ++i) {
                if (m_queue.try_dequeue(outData[i])) {
                    readCount++;
                }
                else {
                    break;
                }
            }
            if (readCount > 0) {
                m_totalRead.fetch_add(readCount, std::memory_order_release);
            }
            return readCount;
        }

        void Clear() {
            uint64_t target = m_totalWritten.load(std::memory_order_acquire);
            uint64_t prev = m_discardUntil.load(std::memory_order_relaxed);
            while (target > prev && !m_discardUntil.compare_exchange_weak(prev, target, std::memory_order_release, std::memory_order_relaxed)) {}
        }

        size_t SizeApprox() const {
            uint64_t w = m_totalWritten.load(std::memory_order_acquire);
            uint64_t r = m_totalRead.load(std::memory_order_acquire);
            uint64_t d = m_discardUntil.load(std::memory_order_acquire);
            uint64_t effectiveR = (r > d) ? r : d;
            return (w > effectiveR) ? static_cast<size_t>(w - effectiveR) : 0;
        }

    private:
        moodycamel::ReaderWriterQueue<Frame> m_queue;
        std::atomic<uint64_t> m_totalWritten{ 0 };
        std::atomic<uint64_t> m_totalRead{ 0 };
        std::atomic<uint64_t> m_discardUntil{ 0 };
    };
}