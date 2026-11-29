#include "app.h"

#include <stdio.h>

#include "Adafruit_ST7735_API.h"
#include "Adafruit_TFTShield18_API.h"
#include "Adafruit_TFTShield18_Macros.h"
#include "capture.h"
#include "cycles.h"
#include "dwt_module.h"
#include "grab.h"
#include "graph.h"
#include "main.h"
#include "process_data.h"
#include "shell.h"

/* the average of a short grab, ADC1 belongs to the dma now */
#define ADC_AVERAGE 64U

#define NUM_GRAPH_COLORS 4

extern I2C_HandleTypeDef hi2c1;
extern SPI_HandleTypeDef hspi2;

bool taskBuildGraph = false;
bool taskDisplayGraph = false;
bool taskReceiveInput = true;
bool taskGrab = false;

bool repeatGrabEnable = false;
size_t repeatGrabDelay = 0;

static const uint16_t GRAPH_COLORS[NUM_GRAPH_COLORS] = {
  0xf986, // R-31, G-12, B-6
  0xe700, // R-31 G 57 B-0
  0xa6ff, // R-31, G-41, B-31 Magenta
  0Xffff, // White
};

static uint32_t inputPollTime;
static uint16_t colorIdx = 0;
static bool buttonHold = false;
static uint32_t lastGrabRepeat;

/* the shield answered. with SCOPE_TFT off, or no shield on the board, the
   loop runs the shell and grabs only */
static bool display_ok;

static int32_t adc_read_mv(void)
{
  uint32_t sum = 0;

  if (capture_run(NULL, ADC_AVERAGE, NULL, NULL) < 0)
    Error_Handler();
  for (uint32_t i = 0; i < ADC_AVERAGE; i++)
    sum += capture_buf[i];

  return __HAL_ADC_CALC_DATA_TO_VOLTAGE(VDDA_APPLI, sum / ADC_AVERAGE,
                                        ADC_RESOLUTION_12B);
}

#if SCOPE_TFT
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
  DWT_delayMs(100);
  Display_create(&hspi2, DISP_CS_Pin, DISP_CS_GPIO_Port, DISP_DCX_SEL_Pin,
                 DISP_DCX_SEL_GPIO_Port);
  Display_init(INITR_BLACKTAB);
  DWT_delayMs(100);
  Display_setRotation(1);
  Display_fillScreen(ST77XX_GREEN);
  TFTShield18_setBacklight(TFTSHIELD_BACKLIGHT_ON);

  setVoltRange(0, 4000);
  setTimeDomain(0.0, 1.0);
  resetDisplay();

  inputPollTime = HAL_GetTick();
  DWT_delayMs(100);

  printf("Time:\n");
  printf("input time: %li %li\n", HAL_GetTick(), inputPollTime);
  setGraphColor(GRAPH_COLORS[colorIdx]);
  return true;
}
#endif

void app_init(void)
{
  shell_init(adc_read_mv);
  DWT_Init();
#if SCOPE_TFT
  display_ok = display_start();
  if (!display_ok)
    printf("no TFT shield, running the shell only\n> ");
#endif
  lastGrabRepeat = HAL_GetTick();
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
      taskDisplayGraph = true;
    }
    buttonHold = true;
  } else {
    buttonHold = false;
  }
  if (receivedInput) {
    taskBuildGraph = true;
    inputPollTime += 100;
  } else {
    inputPollTime += 20;
  }
}

void app_loop(void)
{
  if (grabbing) {
    pollGrabDone();
    if (!grabbing)
      taskBuildGraph = true;
  } else {
    shell_poll();
  }

  /* during a grab or a dump capture_buf is the dma's ring and every pass
     of main counts, so the display tasks wait */
  bool idle = !shell_busy();

  if (repeatGrabEnable && idle) {
    uint32_t curr = cycles_to_us(cycles_now());
    if (curr - lastGrabRepeat > repeatGrabDelay) {
      lastGrabRepeat = curr;
      if (grabbing) {
        printf("Error attempting to repeat grab before previous finished\n");
      } else {
        printf("grabbing\n");
        taskGrab = true;
      }
    }
  }

  if (!grabbing && idle && taskGrab) {
    startGrab();
    taskGrab = false;
  }

  if (display_ok && idle && !grabbing && taskBuildGraph) {
    taskBuildGraph = false;
    buildGraph(capture_buf, grabbedSize());
    taskDisplayGraph = true;
  }
  if (display_ok && idle && !grabbing && taskDisplayGraph) {
    taskDisplayGraph = false;
    displayGraph();
  }
  if (HAL_GetTick() > inputPollTime)
    taskReceiveInput = true;
  if (display_ok && taskReceiveInput) {
    taskReceiveInput = false;
    read_buttons();
  }

#if SCOPE_IRQ
  /* sleep until a byte in or out, the dma or the 1 ms tick wakes it */
  __WFI();
#endif
}
