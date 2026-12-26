#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "command_types.hpp"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace nexus {

struct QueuedCommand {
    InterfaceId interface_id = 0;
    CommandId command_id = 0;
    std::string arguments;
    CommandHandler handler;
    CompletionHandler completion;
};

class SharedCommandQueue {
public:
    SharedCommandQueue() = default;
    ~SharedCommandQueue() = default;

    SharedCommandQueue(const SharedCommandQueue &) = delete;
    SharedCommandQueue &operator=(const SharedCommandQueue &) = delete;

    /* Start once during application startup, before creating interfaces. */
    esp_err_t start(size_t capacity = 8, uint32_t stack_size = 4096,
                    uint8_t priority = 5);

    /* Returns success on admission, BUSY when full, or an internal/state error. */
    [[nodiscard]] CommandResult enqueue(QueuedCommand command);

    [[nodiscard]] bool started() const noexcept { return queue_ != nullptr; }

private:
    static void worker_entry(void *argument);
    void worker();

    QueueHandle_t queue_ = nullptr;
    TaskHandle_t worker_ = nullptr;
};

}  // namespace nexus
