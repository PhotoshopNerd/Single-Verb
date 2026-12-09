#pragma once
#include <atomic>
#include <array>

class VisualizerFIFO {
public:
    static constexpr int kCapacity = 256;

    void push(float sample) noexcept {
        const int w = writeIndex.load(std::memory_order_relaxed);
        const int next = (w + 1) & (kCapacity - 1);
        if (next != readIndex.load(std::memory_order_acquire)) {
            buffer[static_cast<size_t>(w)] = sample;
            writeIndex.store(next, std::memory_order_release);
        }
    }

    int popAll(float* dest, int maxCount) noexcept {
        int r = readIndex.load(std::memory_order_relaxed);
        const int w = writeIndex.load(std::memory_order_acquire);
        int count = 0;
        while (r != w && count < maxCount) {
            dest[count++] = buffer[static_cast<size_t>(r)];
            r = (r + 1) & (kCapacity - 1);
        }
        readIndex.store(r, std::memory_order_release);
        return count;
    }

private:
    static_assert((kCapacity & (kCapacity - 1)) == 0, "kCapacity must be a power of 2");
    std::array<float, kCapacity> buffer{};
    std::atomic<int> writeIndex{0};
    std::atomic<int> readIndex{0};
};
