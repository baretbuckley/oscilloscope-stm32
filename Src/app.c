#include "app.h"

#include <stdio.h>

#include "FreeRTOS.h"
#include "cycles.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "Adafruit_ST7735_API.h"
#include "Adafruit_TFTShield18_API.h"
#include "Adafruit_TFTShield18_Macros.h"
#include "app_freertos.h"
#include "capture.h"
#include "dwt_module.h"
#include "grab.h"
#include "data.h"
#include "graph.h"
#include "main.h"
#include "process_data.h"
#include "shell.h"

/* the average of a short grab, ADC1 belongs to the dma now */
#define ADC_AVERAGE 64U

#define NUM_GRAPH_COLORS 4

extern I2C_HandleTypeDef hi2c1;
extern SPI_HandleTypeDef hspi2;

/* capture_buf, the adc and its dma */
static SemaphoreHandle_t capture_lock;
static StaticSemaphore_t capture_lock_mem;

// Semaphore flag for enabling display to rebuild and redisplay
bool flagBuildGraph = false;
bool flagDisplayGraph = false;

/* grab requests from the shell, the sample count of each */
static QueueHandle_t grab_q;
static StaticQueue_t grab_q_mem;
static uint8_t grab_q_items[sizeof(size_t)];

/* repeat-grab, 0 ms when off */
static volatile size_t repeat_n;
static volatile uint32_t repeat_ms;

/* the longest repeat-grab period, a day, so it fits the tick count */
#define REPEAT_MAX_MS (24U * 60U * 60U * 1000U)
/* the shell and the display get at least this between repeat grabs, even
   when a grab takes longer than the period */
#define REPEAT_GAP_MS 5U

/* false once adc or a failed grab took capture_buf, until the next grab */
static bool frame_ok;

void app_capture_lock(void)
{
  xSemaphoreTake(capture_lock, portMAX_DELAY);
}

void app_capture_unlock(void)
{
  xSemaphoreGive(capture_lock);
}

void app_trigger_input_poll(void)
{
  xTaskNotifyGive((TaskHandle_t)inputHandle);
}

void app_wait_input_poll(void)
{
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

// Notify that a change has been made to the display settings 
// and request that it be re displayed next refresh
void app_request_display(void) 
{
  flagDisplayGraph = true;
}

// Trigger a graph rebuild / display 
// if they had been previously requested
void app_trigger_graph_build(void) 
{
  xTaskNotifyGive((TaskHandle_t)displayHandle);
}

// Request that the graph be rebuilt next refresh
// This will also cause it to be re displayed
void app_request_graph_build(void) 
{
  flagBuildGraph = true;
}

void app_wait_display_trigger(void)
{
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}


// Control functions for triggering and operating continuous mode task

static bool start_cont_capture_flag = false;
static bool end_cont_capture_flag = false;
static bool cont_capture_data_ready_flag = false;
static const uint16_t *process_data_ref = NULL;
static uint32_t process_data_size = 0;

void app_clear_cont_capture_trigger(void) 
{

}

void app_trigger_cont_capture(bool on)
{
  if (on)
    start_cont_capture_flag = true;
  else
    end_cont_capture_flag = true;

  xTaskNotifyGive((TaskHandle_t)continuousCaptureHandle);
}

void app_trigger_end_cont_capture(void)
{
  end_cont_capture_flag = true;
  xTaskNotifyGive((TaskHandle_t)continuousCaptureHandle);
}

/* called from the adc dma interrupt, so only FromISR calls in here */
void app_trigger_cont_capture_process_data(const uint16_t *data, size_t size)
{
  BaseType_t woken = pdFALSE;

  process_data_ref = data;
  process_data_size = size;
  cont_capture_data_ready_flag = true;
  vTaskNotifyGiveFromISR((TaskHandle_t)continuousCaptureHandle, &woken);
  portYIELD_FROM_ISR(woken);
}

void app_wait_cont_capture_trigger(void)
{
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}



static int32_t adc_read_mv(void)
{
  uint32_t sum = 0;

  app_capture_lock();
  if (capture_run(NULL, ADC_AVERAGE, NULL, NULL) < 0)
    Error_Handler();
  for (uint32_t i = 0; i < ADC_AVERAGE; i++)
    sum += capture_buf[i];
  frame_ok = false;
  app_capture_unlock();

  return __HAL_ADC_CALC_DATA_TO_VOLTAGE(VDDA_APPLI, sum / ADC_AVERAGE,
                                        ADC_RESOLUTION_12B);
}

void app_init(void)
{
  capture_lock = xSemaphoreCreateMutexStatic(&capture_lock_mem);
  grab_q = xQueueCreateStatic(1, sizeof(size_t), grab_q_items, &grab_q_mem);
  osTimerStart(inputDelayTimerHandle, 100);
  osTimerStart(DisplayRefreshHandle, 200);
  initGrabData();
  shell_init(adc_read_mv);
  init_data_buf();
  DWT_Init();
}

int app_grab(size_t n)
{
  return xQueueSend(grab_q, &n, 0) == pdPASS ? 0 : -1;
}

void app_repeat(size_t n, uint32_t ms)
{
  if (ms > REPEAT_MAX_MS)
    ms = REPEAT_MAX_MS;
  repeat_n = n;
  repeat_ms = ms;
  /* the first one now, the grab task times the rest */
  if (ms > 0)
    xQueueOverwrite(grab_q, &n);
}

bool app_repeating(void)
{
  return repeat_ms > 0;
}

size_t app_frame_len(void)
{
  return frame_ok ? activeGrabSize() : 0;
}

/* one grab, start to printed result. false when it failed or ctrl-c
   stopped it */
static bool grab(size_t n)
{
  int got = 0;



  app_capture_lock();

  if (data_buf_get_mode() != BM_Copy)
    data_buf_set_mode(BM_Copy);

  /* after the lock, so a ctrl-c that ended a dump does not end this too */
  uint32_t cancels = shell_cancels();
  setGrabSize(n);
  startGrab();
  while (grabbing) {
    if (shell_cancels() != cancels)
      capture_abort();
    got = pollGrabDone();
    if (grabbing)
      capture_wait(10);
  }
  frame_ok = got == 0 && shell_cancels() == cancels;
  app_capture_unlock();
  return frame_ok;
}

void app_grab_task(void)
{
  TickType_t last = xTaskGetTickCount();

  for (;;) {
    TickType_t wait = portMAX_DELAY;
    if (repeat_ms > 0) {
      TickType_t due = last + pdMS_TO_TICKS(repeat_ms);
      TickType_t now = xTaskGetTickCount();
      wait = (int32_t)(due - now) > 0 ? due - now : 0;
      /* a grab longer than the period must not leave the lower tasks
         nothing: the mutex goes to whoever takes it first, which would be
         this task again */
      if (wait < pdMS_TO_TICKS(REPEAT_GAP_MS))
        wait = pdMS_TO_TICKS(REPEAT_GAP_MS);
    }

    size_t n;
    if (xQueueReceive(grab_q, &n, wait) != pdPASS) {
      /* repeat-grab went off while this waited */
      if (repeat_ms == 0)
        continue;
      n = repeat_n;
      printf("grabbing\n");
    }
    last = xTaskGetTickCount();
    if (grab(n)) {
      shell_grabbed();
      app_request_graph_build();
    }
  }
}


void app_continuous_capture_task(void)
{
  for (;;) {
    app_clear_cont_capture_trigger();
    app_wait_cont_capture_trigger();
    if (start_cont_capture_flag) {
      // Begin continuous capture and have callback
      // trigger this 
      app_capture_lock();

        if (data_buf_get_mode() != BM_Shift)
          data_buf_set_mode(BM_Shift);

      int ret = start_continuous_capture(
        app_trigger_cont_capture_process_data
      );
      if (ret != 0) {
        printf("Failed to start continuous capture\n");
        app_capture_unlock();
        continue;
      }
  
      start_cont_capture_flag = false;
    } 
    if (end_cont_capture_flag) {
      printf("Ending captures\n");
      end_continuous_capture();
      end_cont_capture_flag = false;
      printf("finished ending capture\n");
      app_capture_unlock();
    }
    if (cont_capture_data_ready_flag) {
      cont_capture_data_ready_flag = false;
      if (process_data_ref == NULL) continue;
      process_capture(process_data_ref, process_data_size);
      process_data_ref = NULL;
      process_data_size = 0;
      app_request_graph_build();
    }
    
  }
}


#if SCOPE_TFT

static const uint16_t GRAPH_COLORS[NUM_GRAPH_COLORS] = {
  0xf986, // R-31, G-12, B-6
  0xe700, // R-31 G 57 B-0
  0xa6ff, // R-31, G-41, B-31 Magenta
  0Xffff, // White
};

/* the display task's, the buttons set them */
// static bool taskBuildGraph = false;
// static bool taskDisplayGraph = false;
static TickType_t inputPollTime;
static uint16_t colorIdx = 0;
static bool buttonHold = false;

/* the shield and the screen. false when the shield does not answer */
static bool display_start(void)
{
  printf("HCLK Frequency: %lu Hz\n\r", HAL_RCC_GetHCLKFreq());

  if (!DWT_CheckInitialized())
    printf("DWT failed to initialize!\n\r");

  TFTShield18_create(&hi2c1);
  if (!TFTShield18_begin()) {
    printf("Failed to initialize TFT shield!\n\r");
    return false;
  }
  printf("TFT shield initialized successfully!\n\r");

  TFTShield18_tftReset(true);
  vTaskDelay(pdMS_TO_TICKS(100));
  Display_create(&hspi2, DISP_CS_Pin, DISP_CS_GPIO_Port, DISP_DCX_SEL_Pin,
                 DISP_DCX_SEL_GPIO_Port);
  Display_init(INITR_BLACKTAB);
  vTaskDelay(pdMS_TO_TICKS(100));
  Display_setRotation(1);
  Display_fillScreen(ST77XX_GREEN);
  TFTShield18_setBacklight(TFTSHIELD_BACKLIGHT_ON);

  setVoltRange(0, 4000);
  setTimeDomain(0.0, 1.0);
  resetDisplay();
  setGraphColor(GRAPH_COLORS[colorIdx]);
  return true;
}
static void read_buttons(void)
{
  uint32_t input = TFTShield18_readButtons();
  bool receivedInput = false;

  if (!(input & TFTSHIELD_BUTTON_UP)) {
    if (zoomDisplay(1.1) < 0)
      printf("zoom out failed\n");
    receivedInput = true;
  }
  if (!(input & TFTSHIELD_BUTTON_DOWN)) {
    if (zoomDisplay(0.91) < 0)
      printf("zoom in failed\n");
    receivedInput = true;
  }
  if (!(input & TFTSHIELD_BUTTON_RIGHT)) {
    if (shiftDisplay(0.004) < 0)
      printf("shift right failed\n");
    receivedInput = true;
  }
  if (!(input & TFTSHIELD_BUTTON_LEFT)) {
    if (shiftDisplay(-0.004) < 0)
      printf("shift left failed\n");
    receivedInput = true;
  }
  if (!(input & TFTSHIELD_BUTTON_1)) {
    if (!buttonHold) {
      setGraphColor(GRAPH_COLORS[(++colorIdx) % NUM_GRAPH_COLORS]);
      app_request_display();
    }
    buttonHold = true;
  } else {
    buttonHold = false;
  }
  if (receivedInput) {
    app_request_graph_build();
    // inputPollTime += pdMS_TO_TICKS(100);
  } else {
    // inputPollTime += pdMS_TO_TICKS(20);
  }
}

static void run_display(void)
{
  inputPollTime = xTaskGetTickCount();

  for (;;) {


    app_wait_display_trigger();

    handle_data();

    if (flagBuildGraph) {

      /* waits for a grab or a dump to finish with capture_buf */
      // struct GrabbedData *grab_data = lockGrabData();

      // app_capture_lock();
      uint32_t start = cycles_now();
      // buildGraph(grab_data->data, grab_data->len);
      uint16_t *data = take_data_buf();
      size_t len = data_size();
      uint16_t rotation = data_rotation();
      buildGraph(data, len, rotation);
      // printf("buildGraph took %lu us\n", 
      //       (unsigned long)(cycles_to_us(cycles_now() - start)));
      // app_capture_unlock();
      release_data_buf();
      flagBuildGraph = false;
      flagDisplayGraph = true;
    }
    if (flagDisplayGraph) {
      uint32_t start = cycles_now();
      displayGraph();
      // printf("displayGraph took %lu cycles\n",
      //        (unsigned long)(cycles_to_us(cycles_now() - start)));
      flagDisplayGraph = false;
    }
  }
}
#endif


/* the buttons every 20 ms, 100 ms after a press, and a redraw after each
   grab. with SCOPE_TFT off or no shield on the board the task stops here
   and the rest runs on. it stays suspended rather than deleted, so the
   grab task's notifications still have somewhere to go */
void app_display_task(void)
{
#if SCOPE_TFT
  if (!display_start())
    printf("no TFT shield, running the shell only\n> ");
  else
    run_display();
#endif
  for (;;)
    vTaskSuspend(NULL);
}

// Read and handle user display input when requested by input_flag
// input_flag is periodically triggered by input_timer
void app_input_task(void)
{
#if SCOPE_TFT
  for (;;) {
    app_wait_input_poll();
    read_buttons();
  }
#else
  for (;;)
    vTaskSuspend(NULL);
#endif
}