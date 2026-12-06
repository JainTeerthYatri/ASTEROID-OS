#ifndef ASTEROID_TIMER_H
#define ASTEROID_TIMER_H

#include <stdint.h>

#define ASTEROID_TIMER_HZ 100U

void asteroid_timer_init(uint32_t frequency);
void asteroid_timer_shutdown(void);
uint64_t asteroid_timer_ticks(void);
void asteroid_timer_interrupt(void);

#endif
