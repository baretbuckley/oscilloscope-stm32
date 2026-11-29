#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stddef.h>

/* the scope on top of what CubeMX sets up. main.c calls these from its
   USER CODE blocks and holds nothing else, so a regenerate never touches
   them */

/* after the MX_*_Init calls. without the tft shield, or with SCOPE_TFT
   off, the shell and grabs run and the display tasks stay off */
void app_init(void);

/* one pass of main's loop */
void app_loop(void);

/* the loop's tasks, the shell sets some of them */
extern bool taskBuildGraph;
extern bool taskDisplayGraph;
extern bool taskReceiveInput;
extern bool taskGrab;

extern bool repeatGrabEnable;
extern size_t repeatGrabDelay;

#endif
