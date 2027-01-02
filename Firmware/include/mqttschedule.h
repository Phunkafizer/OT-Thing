#pragma once

#include <cstdint>

namespace MqttSchedule {
inline bool discoveryCheckDue(uint32_t now, uint32_t lastRun, uint32_t lastCheck) {
    return uint32_t(now - lastRun) > 5000 &&
           uint32_t(now - lastCheck) >= 250;
}

inline bool discoveryMayStart(uint32_t now, uint32_t lastRun, bool statusQueued) {
    return statusQueued || uint32_t(now - lastRun) > 30000;
}

inline bool discoveryHasPriority(uint32_t now, uint32_t lastRun,
                                 bool pending, bool statusQueued, bool queueEmpty) {
    return pending && statusQueued && queueEmpty && uint32_t(now - lastRun) > 5000;
}
}
