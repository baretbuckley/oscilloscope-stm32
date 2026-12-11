#ifndef CAPTURE_H
#define CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ADC1 converts on every TIM6 update and GPDMA1 channel 0 writes the
   results round a ring without stopping. A run watches the ring for a
   trigger edge, lets it fill past the edge, stops, and turns the ring so
   the frame starts at capture_buf[0]. CubeMX sets up all three; the
   default rate is the .ioc's 1 MHz */

#define CAPTURE_LEN 4096U  /* longest frame */
/* a power of two. the rest of the ring past the frame is room for the dma
   to run on while the cpu looks. SCOPE_IRQ needs four frames of it
   (ring_for in capture.c), polling two */
#if SCOPE_IRQ
#define CAPTURE_RING (4U * CAPTURE_LEN)
#else
#define CAPTURE_RING (2U * CAPTURE_LEN)
#endif

/* raw 12-bit counts, 0..4095 for 0..VDDA */
extern volatile uint16_t capture_buf[CAPTURE_RING];

struct capture_trig {
  uint16_t level;  /* raw counts */
  uint16_t hyst;   /* raw counts */
  bool rise;
  uint32_t pre;    /* samples kept from before the edge */
};

/* where a run's time went, in HCLK cycles (cycles.h) */
struct capture_time {
  uint32_t total;     /* dma start to the turned frame, wraps past 17 s.
                         SCOPE_IRQ sleeps in between, and the counter may
                         stop while it does */
  uint32_t search;    /* inside edge_find */
  uint32_t searched;  /* samples edge_find went through */
  uint32_t loops;     /* times the cpu read the dma position, or with
                         SCOPE_IRQ the dma interrupts */
  uint32_t rotate;
  uint32_t isr;       /* SCOPE_IRQ: in the dma interrupts, search included */
};

/* fill capture_buf[0..n). with t NULL it takes the next n samples. with a
   trigger it waits for the edge, and if none comes within CAPTURE_AUTO_MS
   it takes what is there, like a scope's auto mode. SCOPE_IRQ only looks
   on half rings, so its auto can come up to half a ring later. 1 when it
   triggered (*at is the edge's index in the frame), 0 without a trigger,
   -1 when the adc or dma stopped or the cpu fell a whole ring behind. tm,
   when not NULL, gets the run's timing */
#define CAPTURE_AUTO_MS 100U
int capture_run(const struct capture_trig *t, size_t n, size_t *at,
                struct capture_time *tm);

/* capture_run in two halves, so a task can do other work meanwhile.
   capture_start starts a run: 0, or -1 when one is already going or the
   dma would not start. capture_poll returns CAPTURE_RUNNING until the run
   is over, then what capture_run would. without SCOPE_IRQ each call is one
   look at the dma, so call it as often as you can. one task at a time:
   app_capture_lock */
#define CAPTURE_RUNNING 2
int capture_start(const struct capture_trig *t, size_t n);
int capture_poll(size_t *at, struct capture_time *tm);
/* between capture_polls. with SCOPE_IRQ the calling task sleeps until the
   dma interrupt has finished the run, or ms passes. without, it sleeps a
   tick at rates up to 1 Msps and returns at once above that, where every
   look at the dma counts and the polling task keeps the cpu */
void capture_wait(uint32_t ms);
/* end a run early, capture_buf holds nothing useful after */
void capture_abort(void);

/* samples per second, rounded to what TIM6 can divide to, and capped at
   what the ADC can convert */
uint32_t capture_set_rate(uint32_t hz);
uint32_t capture_rate_hz(void);


/* Begin ADV DMA in continuous mode. given callback function
   will be used to process capture data at every halfway point of
   DMA's cycle*/
int start_continuous_capture(void (*cb)(const uint16_t *data, size_t len));

/* Stop continuous mode for */
int end_continuous_capture(void);


#endif
