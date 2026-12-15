// SPDX-License-Identifier: AGPL-3.0-or-later
#include "repeater_core.h"

void repeater_core_init(void)
{
}

void rc_timer_start(rc_timer_t *t, uint32_t period_ms)
{
    t->period_ms = period_ms;
    t->remaining_ms = period_ms;
    t->running = true;
}

void rc_timer_stop(rc_timer_t *t)
{
    t->running = false;
}

bool rc_timer_tick(rc_timer_t *t, uint32_t elapsed_ms)
{
    if (!t->running) {
        return false;
    }
    if (elapsed_ms >= t->remaining_ms) {
        t->remaining_ms = 0;
        t->running = false;
        return true;
    }
    t->remaining_ms -= elapsed_ms;
    return false;
}
