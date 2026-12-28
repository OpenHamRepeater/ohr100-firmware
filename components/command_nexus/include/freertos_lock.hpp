#pragma once

#include "execution_lock.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace nexus {

class FreeRtosLock final : public ExecutionLock {
public:
    FreeRtosLock();
    ~FreeRtosLock() override;
    FreeRtosLock(const FreeRtosLock &) = delete;
    FreeRtosLock &operator=(const FreeRtosLock &) = delete;

    bool try_lock_for(std::chrono::milliseconds timeout) override;
    void unlock() override;

private:
    StaticSemaphore_t storage_;
    SemaphoreHandle_t handle_;
};

}  // namespace nexus
