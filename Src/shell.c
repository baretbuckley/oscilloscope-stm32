#include "shell.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "stream_buffer.h"
#include "task.h"

#include "app.h"
#include "capture.h"
#include "cycles.h"
#include "grab.h"
#include "data.h"
#include "main.h"

extern UART_HandleTypeDef huart2;

static int32_t (*read_mv)(void);
static char line[64];
static size_t len;

/* bytes on their way out. printf fills tx from any task, newlib's stdout
   lock (newlib_lock.c) keeps them one at a time, and USART2's interrupt
   sends it, one stretch up to the end of the array at a time. head and
   tail count up forever, the index is that modulo the size */
static uint8_t tx[1024];
static volatile uint32_t tx_head, tx_tail;
static volatile uint32_t tx_sending; /* bytes in the transfer going, 0 idle */

/* start the next stretch. from the interrupt, or with it off */
static void tx_next(void)
{
  uint32_t tail = tx_tail, n = tx_head - tail, at = tail % sizeof tx;

  if (n > sizeof tx - at)
    n = sizeof tx - at;
  tx_sending = n;
  /* refused, the next putc_raw tries again */
  if (n > 0 && HAL_UART_Transmit_IT(&huart2, &tx[at], (uint16_t)n) != HAL_OK)
    tx_sending = 0;
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart != &huart2)
    return;
  tx_tail += tx_sending;
  tx_next();
}

static uint32_t tx_room(void)
{
  return sizeof tx - (tx_head - tx_tail);
}

/* waits only when tx is full, while the interrupt empties it. a tick is
   11 bytes at 115200 */
static void putc_raw(char c)
{
  while (tx_room() == 0) {
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
      vTaskDelay(1);
  }
  tx[tx_head % sizeof tx] = (uint8_t)c;
  tx_head++;
  /* the interrupt could end the last stretch between the test and the
     start, so neither may run without the other */
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  if (tx_sending == 0)
    tx_next();
  __set_PRIMASK(primask);
}

/* syscalls.c sends printf here */
int __io_putchar(int ch)
{
  if (ch == '\n')
    putc_raw('\r');
  putc_raw((char)ch);
  return ch;
}

/* USART2's interrupt drops each byte in rx and wakes the shell task */
static uint8_t rx_byte;
static StreamBufferHandle_t rx;
static StaticStreamBuffer_t rx_ctl;
static uint8_t rx_mem[256 + 1]; /* a stream buffer keeps one byte free */
static volatile bool rx_lost;   /* a byte came with rx full */
static volatile uint32_t cancels; /* ctrl-c presses */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart != &huart2)
    return;
  BaseType_t woken = pdFALSE;
  /* ctrl-c goes in rx too, so the shell wakes and drops the line */
  if (rx_byte == 0x03)
    cancels++;
  if (xStreamBufferSendFromISR(rx, &rx_byte, 1, &woken) == 0)
    rx_lost = true;
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
  portYIELD_FROM_ISR(woken);
}

/* an overrun or a framing error ends the reception, start it again */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart == &huart2)
    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

uint32_t shell_cancels(void)
{
  return cancels;
}

static void cmd_help(void)
{
  printf("help                 this\n"
         "adc                  read A1 in mV\n"
         "rate [hz]            show or set the sample rate\n"
         "trig [off|mV [rise|fall]]\n"
         "                     show or set the trigger level and edge\n"
         "pre [percent]        how much of a grab comes before the trigger\n"
         "grab [n]             take n samples of A1, %u at most\n"
         "repeat-grab (n d) | off\n"
         "                     take n samples of A1, %u at most, every d ms\n"
         "continuous-mode (on| off)\n"
         "                     Continuously read from ADC\n"
         "period [ms]          Set the display period for use in continuous mode\n"
         "fft [on | off]       Display FFT result of captured data\n"
         "dump                 the last grab in mV, one per line\n"
         "ctrl-c               stop a grab or a dump\n",
         CAPTURE_LEN, CAPTURE_LEN);
}

/* hysteresis either side of the trigger level */
#define HYST_MV 50U

#if SCOPE_GF2
/* gf2's waveform viewer reads float arrays only, capture_buf is raw counts */
float scope_mv[CAPTURE_LEN];
uint32_t scope_len;
#endif

void __attribute__((noinline)) shell_grabbed(void)
{
  __asm volatile("");
}
bool trig_on;
static uint32_t trig_mv = VDDA_APPLI / 2U;
static bool trig_rise = true;
static uint32_t pre_pct = 50;

static uint32_t to_mv(uint32_t raw)
{
  return raw * VDDA_APPLI / 4095U;
}

static uint16_t to_raw(uint32_t mv)
{
  if (mv > VDDA_APPLI)
    mv = VDDA_APPLI;
  return (uint16_t)(mv * 4095U / VDDA_APPLI);
}

static void cmd_rate(const char *arg)
{
  uint32_t hz = (uint32_t)strtoul(arg, NULL, 10);

  /* not under a grab that is running */
  app_capture_lock();
  if (hz > 0)
    capture_set_rate(hz);
  uint32_t rate = capture_rate_hz();
  app_capture_unlock();
  printf("%lu Hz, %lu us for %u samples\n", (unsigned long)rate,
         (unsigned long)((uint64_t)CAPTURE_LEN * 1000000U / rate), CAPTURE_LEN);
}

static void cmd_trig(const char *arg)
{
  while (*arg == ' ')
    arg++;
  if (strcmp(arg, "off") == 0) {
    trig_on = false;
  } else if (*arg != '\0') {
    char *rest;
    trig_mv = (uint32_t)strtoul(arg, &rest, 10);
    if (trig_mv > VDDA_APPLI)
      trig_mv = VDDA_APPLI;
    while (*rest == ' ')
      rest++;
    if (strcmp(rest, "rise") == 0)
      trig_rise = true;
    else if (strcmp(rest, "fall") == 0)
      trig_rise = false;
    trig_on = true;
  }
  if (trig_on)
    printf("trigger %lu mV %s, %u mV hysteresis\n", (unsigned long)trig_mv,
           trig_rise ? "rise" : "fall", HYST_MV);
  else
    printf("trigger off, grabs run free\n");
}

static void cmd_pre(const char *arg)
{
  while (*arg == ' ')
    arg++;
  if (*arg != '\0') {
    pre_pct = (uint32_t)strtoul(arg, NULL, 10);
    if (pre_pct > 100)
      pre_pct = 100;
  }
  printf("%lu%% before the trigger\n", (unsigned long)pre_pct);
}

// /* min, max, mean, and the frequency from rising crossings of the middle.
//    the 1/8 of the swing either side keeps noise from counting twice */
// /* what grab_done needs from cmd_grab */
// static size_t grab_n;
// static uint32_t grab_rate;

static void cmd_grab(const char *arg)
{
  size_t n = (size_t)strtoul(arg, NULL, 10);
  if (app_repeating())
    printf("Unable to start grab while repeat-grab is on\n");
  else if (grabbing || app_grab(n) < 0)
    printf("Unable to start grab, already running\n");
}

/* a whole dump is about 20 KB, near 2 s at 115200. the grab task waits for
   capture_buf meanwhile, and ctrl-c ends it early */
static void cmd_dump(void)
{
  uint32_t c = cancels;

  app_capture_lock();
  size_t n = app_frame_len();
  for (size_t i = 0; i < n && cancels == c; i++)
    printf("%lu\n", (unsigned long)to_mv(capture_buf[i]));
  app_capture_unlock();
}

static void cmd_repeatGrab(const char *arg)
{

  while (*arg == ' ')
    arg++;
  if (strncmp(arg, "off", 3) == 0) {
    app_repeat(0, 0);
    return;
  }

  char *nextArg = NULL;
  size_t n = (size_t)strtoul(arg, &nextArg, 10);

  if (n == 0 || n > CAPTURE_LEN)
    n = CAPTURE_LEN;

  size_t d = (size_t)strtoul(nextArg, NULL, 10);
  if (d == 0) {
    printf("repeat-grab n d, d in ms, or repeat-grab off\n");
    return;
  }

  // if (n == 0 || n > CAPTURE_LEN)
  //   n = CAPTURE_LEN;
  app_repeat(n, (uint32_t)d);
}

static void cmd_continuous_mode(const char *arg) {
  while (*arg == ' ')
    arg++;
  if (strncmp(arg, "on", 2) == 0) {
    app_trigger_cont_capture(true);
  } else if (strncmp(arg, "off", 3) == 0) {
    app_trigger_cont_capture(false);
  }
}

static void cmd_fft(const char *arg) {
  while (*arg == ' ')
    arg++;
  if (strncmp(arg, "on", 2) == 0) {
    set_fft(true);
  } else if (strncmp(arg, "off", 3) == 0) {
    set_fft(false);
  }
}

typedef union {
  double f;
  struct {
    uint64_t mantisa : 52;
    uint64_t exponent : 11;
    uint64_t sign : 1;
  } parts;
  uint64_t int_val;
} double_cast;

static void cmd_period(const char *arg) {
  while (*arg == ' ')
    arg++;
  uint64_t period = (uint32_t)strtoul(arg, NULL, 10);

  if (period != 0) {
    const uint64_t sample_rate = 1250;
    uint32_t density = ((sample_rate * period) << 16) / DATA_BUF_SIZE;
    // if (density < 0.01) density = 0.01; 
    // else if (density > 4096) density = 4096;

    printf("Attempting to val to %lu\n", density);
    set_data_density(density);
  }
}

static void run(char *cmd)
{
  if (strcmp(cmd, "help") == 0)
    cmd_help();
  else if (strcmp(cmd, "adc") == 0)
    printf("adc %ld mV\n", (long)read_mv());
  else if (strcmp(cmd, "rate") == 0 || strncmp(cmd, "rate ", 5) == 0)
    cmd_rate(cmd + 4);
  else if (strcmp(cmd, "trig") == 0 || strncmp(cmd, "trig ", 5) == 0)
    cmd_trig(cmd + 4);
  else if (strcmp(cmd, "pre") == 0 || strncmp(cmd, "pre ", 4) == 0)
    cmd_pre(cmd + 3);
  else if (strcmp(cmd, "grab") == 0 || strncmp(cmd, "grab ", 5) == 0)
    cmd_grab(cmd + 4);
  else if (strcmp(cmd, "dump") == 0)
    cmd_dump();
  else if (strcmp(cmd, "repeat-grab") == 0 ||
           strncmp(cmd, "repeat-grab ", 12) == 0)
    cmd_repeatGrab(cmd + 11);
  else if (strcmp(cmd, "continuous-mode") == 0 ||
           strncmp(cmd, "continuous-mode ", 16) == 0)
    cmd_continuous_mode(cmd + 15);
  else if (strcmp(cmd, "period") == 0 || strncmp(cmd, "period ", 7) == 0)
    cmd_period(cmd + 6);
  else if (strcmp(cmd, "fft") == 0 || strncmp(cmd, "fft ", 4) == 0)
    cmd_fft(cmd + 3);
  else if (cmd[0] != '\0')
    printf("%s? try help\n", cmd);
  printf("> ");
}

void shell_init(int32_t (*read)(void))
{
  read_mv = read;
  rx = xStreamBufferCreateStatic(sizeof rx_mem, 1, rx_mem, &rx_ctl);
  /* newlib holds a line until '\n'. the prompt and the backspace echo have
     none, and putc_raw buffers anyway */
  setvbuf(stdout, NULL, _IONBF, 0);
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

static void take(int c)
{
  if (c == 0x03) {
    /* the grab task and a dump watch cancels, this only drops the line */
    len = 0;
    printf("^C\n> ");
  } else if (c == '\r' || c == '\n') {
    printf("\n");
    line[len] = '\0';
    len = 0;
    run(line);
  } else if ((c == '\b' || c == 0x7F) && len > 0) {
    len--;
    printf("\b \b");
  } else if (c >= ' ' && c < 0x7F && len < sizeof line - 1) {
    line[len++] = (char)c;
    putchar(c);
  }
}

void shell_task(void)
{
  uint8_t in[16];

  printf("\nscope shell, type help\n> ");
  for (;;) {
    size_t n = xStreamBufferReceive(rx, in, sizeof in, portMAX_DELAY);
    if (rx_lost) {
      /* what is in rx is the start of a line with its middle missing */
      rx_lost = false;
      xStreamBufferReset(rx);
      len = 0;
      printf("\ntyped too much while busy, input dropped\n> ");
      continue;
    }
    for (size_t i = 0; i < n; i++)
      take(in[i]);
  }
}
