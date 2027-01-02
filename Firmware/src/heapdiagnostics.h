#pragma once

#include <Arduino.h>
#include "memorypolicy.h"

namespace HeapDiagnostics {
struct Failure {
    size_t size;
    uint32_t capabilities;
    char task[configMAX_TASK_NAME_LEN];
};

bool begin();
uint32_t failureCount();
bool firstFailure(Failure &failure);
MemoryPolicy::Snapshot snapshot();
}
