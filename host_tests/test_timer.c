// SPDX-License-Identifier: AGPL-3.0-or-later
#include <assert.h>

#include "repeater_core.h"

int main(void)
{
    rc_timer_t t = {0};

    // Not running: never fires.
    assert(!rc_timer_tick(&t, 1000));

    rc_timer_start(&t, 180);
    assert(!rc_timer_tick(&t, 100));
    assert(rc_timer_tick(&t, 80)); // fires exactly at expiry
    assert(!rc_timer_tick(&t, 100)); // only once

    rc_timer_start(&t, 50);
    rc_timer_stop(&t);
    assert(!rc_timer_tick(&t, 100));

    return 0;
}
