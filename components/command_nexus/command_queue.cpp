#include "command_queue.hpp"

#include <limits>
#include <memory>
#include <new>
#include <utility>

namespace nexus {

esp_err_t SharedCommandQueue::start(size_t capacity, uint32_t stack_size, uint8_t priority)
{
    if (capacity == 0 ||
        capacity > static_cast<size_t>(std::numeric_limits<UBaseType_t>::max()) ||
        stack_size == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (queue_ != nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    QueueHandle_t queue = xQueueCreate(static_cast<UBaseType_t>(capacity),
                                       sizeof(QueuedCommand *));
    if (!queue) {
        return ESP_ERR_NO_MEM;
    }

    queue_ = queue;
    if (xTaskCreate(&SharedCommandQueue::worker_entry, "command_worker",
                    stack_size, this, static_cast<UBaseType_t>(priority),
                    &worker_) != pdPASS) {
        queue_ = nullptr;
        vQueueDelete(queue);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

CommandResult SharedCommandQueue::enqueue(QueuedCommand command)
{
    if (!queue_) {
        return CommandResult::failure(ErrorCode::InvalidState,
                                      "Command queue has not been started");
    }

    auto *pending = new (std::nothrow) QueuedCommand(std::move(command));
    if (!pending) {
        return CommandResult::failure(ErrorCode::InternalError,
                                      "Unable to allocate command queue entry");
    }

    if (xQueueSend(queue_, &pending, 0) != pdTRUE) {
        delete pending;
        return CommandResult::failure(ErrorCode::Busy, "Command queue is busy");
    }
    return CommandResult::success();
}

void SharedCommandQueue::worker_entry(void *argument)
{
    auto *self = static_cast<SharedCommandQueue *>(argument);
    self->worker();
    vTaskDelete(nullptr);
}

void SharedCommandQueue::worker()
{
    while (true) {
        QueuedCommand *raw = nullptr;
        if (xQueueReceive(queue_, &raw, portMAX_DELAY) != pdTRUE || !raw) {
            continue;
        }

        const std::unique_ptr<QueuedCommand> command(raw);
        CommandResult result = command->handler
            ? command->handler(command->interface_id, command->arguments)
            : CommandResult::failure(ErrorCode::InternalError,
                                     "Command handler is not registered");
        if (command->completion) {
            command->completion(command->interface_id, result);
        }
    }
}

}  // namespace nexus
