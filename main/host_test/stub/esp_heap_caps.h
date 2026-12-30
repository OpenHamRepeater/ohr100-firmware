#pragma once

#include <cstddef>
#include <cstdint>

inline constexpr uint32_t MALLOC_CAP_INTERNAL = 1u << 0;
inline constexpr uint32_t MALLOC_CAP_SPIRAM = 1u << 1;
inline constexpr uint32_t MALLOC_CAP_8BIT = 1u << 2;

size_t heap_caps_get_total_size(uint32_t capabilities);
size_t heap_caps_get_free_size(uint32_t capabilities);
