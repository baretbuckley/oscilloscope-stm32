#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* the scope on top of what CubeMX sets up. CubeMX creates the shell, grab
   and display tasks in app_freertos.c, and their bodies call shell_task,
   app_grab_task and app_display_task from USER CODE blocks, so a
   regenerate never touches them */

/* Trigger input task to poll for user input from TFT shield */
void app_trigger_input_poll(void);

/* Trigger display graph task to rebuild graph and re-display it if requested*/
void app_trigger_graph_build(void);

/* Trigger continuous mode to start (on=true) or stop (on=false)*/
void app_trigger_cont_capture(bool on);

/* the locks and queues, from MX_FREERTOS_Init before the scheduler starts */
void app_init(void);

/* the grab task: one grab per request, or one every repeat-grab period */
void app_grab_task(void);

/* The continuous capture task: continuously run ADC and process data 
   periodically */
void app_continuous_capture_task(void);

/* the display task: operates displaying the graph. it ends when the shield does
   not answer */
void app_display_task(void);

/* Polls input on TFT shiels */
void app_input_task(void);

/* capture_buf, ADC1 and its dma belong to the task holding this */
void app_capture_lock(void);
void app_capture_unlock(void);

/* ask the grab task for a grab of n samples. -1 when one is already
   waiting */
int app_grab(size_t n);

/* grab n samples every ms milliseconds, start to start, with at least a
   few ms between the end of one and the next. ms 0 stops */
void app_repeat(size_t n, uint32_t ms);
bool app_repeating(void);

/* the last grab is capture_buf[0..app_frame_len()). 0 after adc, ctrl-c or
   a failed grab. read it with the capture lock held */
size_t app_frame_len(void);


#endif
