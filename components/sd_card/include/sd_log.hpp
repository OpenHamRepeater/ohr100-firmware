/*
 * Persistent log in "logs/system.log", rotated to "system.log.1".
 * Logging only queues the message, so callers never wait for the card.
 */
#pragma once

#include <cstdint>

#include "esp_err.h"

namespace sd {

esp_err_t log_start();

/* Off by default. Messages logged while off are discarded. */
void log_set_enabled(bool enabled);

/* printf-style, without allocating. Not for use in interrupts.
 * Lines over 200 bytes are cut. */
void log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Messages lost to a full queue or a write failure. */
uint32_t log_dropped();

}  // namespace sd
