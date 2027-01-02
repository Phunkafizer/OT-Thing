#include "heapdiagnostics.h"

#include <atomic>
#include <esp_heap_caps.h>

namespace {
std::atomic<uint32_t> failures{0};
std::atomic_flag firstClaimed = ATOMIC_FLAG_INIT;
std::atomic<bool> firstReady{false};
HeapDiagnostics::Failure first{};

void allocationFailed(size_t size, uint32_t caps, const char *) {
    failures.fetch_add(1, std::memory_order_relaxed);
    if (firstClaimed.test_and_set(std::memory_order_relaxed))
        return;

    first.size = size;
    first.capabilities = caps;
    const char *name = xPortInIsrContext() ? "ISR" : pcTaskGetName(nullptr);
    if (name) {
        size_t i = 0;
        while (i + 1 < sizeof(first.task) && name[i]) {
            first.task[i] = name[i];
            ++i;
        }
        first.task[i] = '\0';
    }
    firstReady.store(true, std::memory_order_release);
}
}

bool HeapDiagnostics::begin() {
    return heap_caps_register_failed_alloc_callback(allocationFailed) == ESP_OK;
}

uint32_t HeapDiagnostics::failureCount() {
    return failures.load(std::memory_order_relaxed);
}

bool HeapDiagnostics::firstFailure(Failure &failure) {
    if (!firstReady.load(std::memory_order_acquire))
        return false;
    failure = first;
    return true;
}

MemoryPolicy::Snapshot HeapDiagnostics::snapshot() {
    constexpr uint32_t dmaCaps = MALLOC_CAP_8BIT | MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    return {heap_caps_get_free_size(MALLOC_CAP_8BIT),
            heap_caps_get_free_size(dmaCaps),
            heap_caps_get_largest_free_block(dmaCaps)};
}
