#ifndef SHELL_H
#define SHELL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

extern bool trig_on;

/* a line shell on huart2, the ST-LINK virtual com port CubeMX sets up at
   115200 8N1. printf goes there too, from any task. read_mv returns the ADC
   in mV. shell_init runs before the scheduler starts, shell_task is the
   shell task's body and never returns */
void shell_init(int32_t (*read_mv)(void));
void shell_task(void);

/* ctrl-c presses so far. a grab or a dump notes it when it starts and
   stops when it changes */
uint32_t shell_cancels(void);

/* with SCOPE_GF2 on, the last grab in mV as floats, scope_len of them, for
   gf2's waveform viewer. shell_grabbed() runs after every grab either way:
   break there to look */
#if SCOPE_GF2
extern float scope_mv[];
extern uint32_t scope_len;
#endif
void shell_grabbed(void);

#endif
