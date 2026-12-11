/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : app_freertos.c
  * Description        : FreeRTOS applicative file
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "app_freertos.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "app.h"
#include "shell.h"

#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
typedef StaticTimer_t osStaticTimerDef_t;
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* USER CODE END Variables */
/* Definitions for shell */
osThreadId_t shellHandle;
const osThreadAttr_t shell_attributes = {
  .name = "shell",
  .priority = (osPriority_t) osPriorityAboveNormal,
  .stack_size = 1024 * 4
};
/* Definitions for grab */
osThreadId_t grabHandle;
const osThreadAttr_t grab_attributes = {
  .name = "grab",
  .priority = (osPriority_t) osPriorityHigh,
  .stack_size = 1024 * 4
};
/* Definitions for display */
osThreadId_t displayHandle;
const osThreadAttr_t display_attributes = {
  .name = "display",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 1024 * 4
};
/* Definitions for input */
osThreadId_t inputHandle;
const osThreadAttr_t input_attributes = {
  .name = "input",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 128 * 4
};
/* Definitions for continuousCapture */
osThreadId_t continuousCaptureHandle;
const osThreadAttr_t continuousCapture_attributes = {
  .name = "continuousCapture",
  .priority = (osPriority_t) osPriorityAboveNormal,
  .stack_size = 128 * 4
};
/* Definitions for inputDelayTimer */
osTimerId_t inputDelayTimerHandle;
const osTimerAttr_t inputDelayTimer_attributes = {
  .name = "inputDelayTimer"
};
/* Definitions for DisplayRefresh */
osTimerId_t DisplayRefreshHandle;
osStaticTimerDef_t DisplayRefreshControlBlock;
const osTimerAttr_t DisplayRefresh_attributes = {
  .name = "DisplayRefresh",
  .cb_mem = &DisplayRefreshControlBlock,
  .cb_size = sizeof(DisplayRefreshControlBlock),
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

/* USER CODE BEGIN 5 */
void vApplicationMallocFailedHook(void)
{
  /* vApplicationMallocFailedHook() will only be called if
   configUSE_MALLOC_FAILED_HOOK is set to 1 in FreeRTOSConfig.h. It is a hook
   function that will get called if a call to pvPortMalloc() fails.
   pvPortMalloc() is called internally by the kernel whenever a task, queue,
   timer or semaphore is created. It is also called by various parts of the
   demo application. If heap_1.c or heap_2.c are used, then the size of the
   heap available to pvPortMalloc() is defined by configTOTAL_HEAP_SIZE in
   FreeRTOSConfig.h, and the xPortGetFreeHeapSize() API function can be used
   to query the size of free heap space that remains (although it does not
   provide information on how the remaining heap might be fragmented). */
  /* stop here for the debugger, like Error_Handler */
  taskDISABLE_INTERRUPTS();
  for (;;) {
  }
}
/* USER CODE END 5 */

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, char *pcTaskName)
{
  /* Run time stack overflow checking is performed if
   configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2. This hook function is
   called if a stack overflow is detected. */
  /* stop here for the debugger, pcTaskName says whose stack it was */
  taskDISABLE_INTERRUPTS();
  for (;;) {
  }
}
/* USER CODE END 4 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */
  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */
  /* creation of inputDelayTimer */
  inputDelayTimerHandle = osTimerNew(input_timer_callback, osTimerPeriodic, NULL, &inputDelayTimer_attributes);

  /* creation of DisplayRefresh */
  DisplayRefreshHandle = osTimerNew(display_timer_callback, osTimerPeriodic, NULL, &DisplayRefresh_attributes);

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */
  /* creation of shell */
  shellHandle = osThreadNew(StartShell, NULL, &shell_attributes);

  /* creation of grab */
  grabHandle = osThreadNew(StartGrab, NULL, &grab_attributes);

  /* creation of display */
  displayHandle = osThreadNew(StartDisplay, NULL, &display_attributes);

  /* creation of input */
  inputHandle = osThreadNew(StartInput, NULL, &input_attributes);

  /* creation of continuousCapture */
  continuousCaptureHandle = osThreadNew(StartContCaptureTask, NULL, &continuousCapture_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  app_init();

  /* USER CODE END RTOS_EVENTS */

}
/* USER CODE BEGIN Header_StartShell */
/**
* @brief Function implementing the shell thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartShell */
void StartShell(void *argument)
{
  /* USER CODE BEGIN shell */
  shell_task();
  /* USER CODE END shell */
}

/* USER CODE BEGIN Header_StartGrab */
/**
* @brief Function implementing the grab thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartGrab */
void StartGrab(void *argument)
{
  /* USER CODE BEGIN grab */
  app_grab_task();
  /* USER CODE END grab */
}

/* USER CODE BEGIN Header_StartDisplay */
/**
* @brief Function implementing the display thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartDisplay */
void StartDisplay(void *argument)
{
  /* USER CODE BEGIN display */
  app_display_task();
  /* USER CODE END display */
}

/* USER CODE BEGIN Header_StartInput */
/**
* @brief Function implementing the input thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartInput */
void StartInput(void *argument)
{
  /* USER CODE BEGIN input */
  app_input_task();
  /* USER CODE END input */
}

/* USER CODE BEGIN Header_StartContCaptureTask */
/**
* @brief Function implementing the continuousCapture thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartContCaptureTask */
void StartContCaptureTask(void *argument)
{
  /* USER CODE BEGIN continuousCapture */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END continuousCapture */
}

/* input_timer_callback function */
void input_timer_callback(void *argument)
{
  /* USER CODE BEGIN input_timer_callback */
  app_trigger_input_poll();
  /* USER CODE END input_timer_callback */
}

/* display_timer_callback function */
void display_timer_callback(void *argument)
{
  /* USER CODE BEGIN display_timer_callback */
  app_trigger_graph_build();
  /* USER CODE END display_timer_callback */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

