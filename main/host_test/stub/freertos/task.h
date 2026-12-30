#pragma once

#include <cstdint>
#include "freertos/FreeRTOS.h"

enum eTaskState {
    eRunning,
    eReady,
    eBlocked,
    eSuspended,
    eDeleted,
    eInvalid,
};

struct TaskStatus_t {
    const char *pcTaskName;
    eTaskState eCurrentState;
    UBaseType_t uxCurrentPriority;
    uint32_t usStackHighWaterMark;
};

UBaseType_t uxTaskGetNumberOfTasks();
UBaseType_t uxTaskGetSystemState(TaskStatus_t *tasks, UBaseType_t capacity,
                                 uint32_t *total_runtime);
