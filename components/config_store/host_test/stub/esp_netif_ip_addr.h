/* The part of ESP-IDF's header that config_store.hpp needs. */
#pragma once

#include <stdint.h>

typedef struct {
    uint32_t addr;      /* network byte order */
} esp_ip4_addr_t;
