#pragma once

#include <cstddef>
#include <cstdint>

namespace MemoryPolicy {
struct Snapshot {
    size_t freeHeap;
    size_t dmaFree;
    size_t dmaLargest;
};

inline bool statusMayBuild(const Snapshot &memory) {
    return memory.freeHeap >= 32 * 1024 &&
           memory.dmaFree >= 24 * 1024 &&
           memory.dmaLargest >= 8 * 1024;
}

inline bool statusMayPublish(const Snapshot &memory, size_t packetBytes) {
    return memory.freeHeap >= 16 * 1024 &&
           packetBytes <= memory.freeHeap - 16 * 1024 &&
           memory.dmaFree >= 12 * 1024 &&
           packetBytes <= memory.dmaFree - 12 * 1024 &&
           memory.dmaLargest >= 4 * 1024;
}

class BleScanGuard {
public:
    bool update(const Snapshot &memory, uint32_t now) {
        if (!paused) {
            if (memory.freeHeap < 20 * 1024 ||
                memory.dmaFree < 12 * 1024 ||
                memory.dmaLargest < 3 * 1024) {
                paused = true;
                recovering = false;
            }
        } else if (memory.freeHeap >= 32 * 1024 &&
                   memory.dmaFree >= 24 * 1024 &&
                   memory.dmaLargest >= 8 * 1024) {
            if (!recovering) {
                recoverySince = now;
                recovering = true;
            } else if (uint32_t(now - recoverySince) >= 10000) {
                paused = false;
                recovering = false;
            }
        } else {
            recovering = false;
        }
        return paused;
    }

private:
    bool paused = false;
    bool recovering = false;
    uint32_t recoverySince = 0;
};
}
