// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Countdown timer driven by explicit time steps (hang time, TOT, ID interval...). */
typedef struct {
    uint32_t period_ms;
    uint32_t remaining_ms;
    bool running;
} rc_timer_t;

void repeater_core_init(void);

void rc_timer_start(rc_timer_t *t, uint32_t period_ms);
void rc_timer_stop(rc_timer_t *t);
/** Advance the timer. Returns true exactly once, when it expires. */
bool rc_timer_tick(rc_timer_t *t, uint32_t elapsed_ms);

#ifdef __cplusplus
}
#endif
