#ifndef GRAB_H
#define GRAB_H

#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdlib.h>
#include <capture.h>


// Initialize grab data mutex
void initGrabData();

struct GrabbedData {
    uint32_t len;
    uint16_t data[CAPTURE_LEN];
};

// Lock grab data mutex and return pointer to data
struct GrabbedData *lockGrabData();

// Release grab data mutex
// any reference to grab data must not be used
// untill next lock call
void releaseGrabData();

int setGrabSize(size_t n);

size_t activeGrabSize();

extern bool grabbing;

void startGrab();

int pollGrabDone();

size_t shell_frame_len();

#endif