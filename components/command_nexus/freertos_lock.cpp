#include "freertos_lock.hpp"

namespace nexus {

FreeRtosLock::FreeRtosLock() : handle_(xSemaphoreCreateMutexStatic(&storage_)) {}

FreeRtosLock::~FreeRtosLock()
{
    vSemaphoreDelete(handle_);
}

bool FreeRtosLock::try_lock_for(std::chrono::milliseconds timeout)
{
    return xSemaphoreTake(handle_, pdMS_TO_TICKS(timeout.count())) == pdTRUE;
}

void FreeRtosLock::unlock()
{
    xSemaphoreGive(handle_);
}

}  // namespace nexus
