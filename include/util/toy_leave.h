#ifndef __util__toy_leave_h
#define __util__toy_leave_h

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

/**
 * Before one toy is disconnected its plugin is given speed 0: not every toy stops when its link ends.
 * When may the link go? A plugin may send the 0 only from its next "tick", or from one 100 ms later
 * (the same figures as plugin_driver_wait_sent()), so not before 150 ms and three ticks, and then as soon
 * as its writes are out. After a second in any case: the toy may be out of reach.
 */
#define TOY_LEAVE_LEAST_MS 150u
#define TOY_LEAVE_MOST_MS 1000u

static inline bool toy_leave_due(uint32_t waited_ms, uint32_t ticks, bool writes_waiting) {
    if (waited_ms >= TOY_LEAVE_MOST_MS) return true;
    return waited_ms >= TOY_LEAVE_LEAST_MS && ticks >= 3 && !writes_waiting;
}

#ifdef __cplusplus
}
#endif

#endif
