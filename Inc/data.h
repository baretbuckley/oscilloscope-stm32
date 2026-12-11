#ifndef DATA_H
#define DATA_H

#include <stdint.h>
#include <stdbool.h>


#define DATA_BUF_SIZE 8192

enum BufMode {
    BM_Copy,
    BM_Shift,
};

// Initialize the data buffer and related resources
void init_data_buf(void);

// Take the data buffer for exclusive access
// This will lock the data buffer and return a pointer to it
uint16_t *take_data_buf();

// Release the data buffer after exclusive access
void release_data_buf();

// Set data process mode to direct copy
void data_buf_set_mode(enum BufMode mode);

enum BufMode data_buf_get_mode();

// void set_period(uint32_t us) {

// }

// Set the data density for the shift in mode
// This is a fixed point number with 16 bits of decimal
// The range is [0.5, 4096) [0x8000, 0x100000)
void set_data_density(uint32_t density);  

uint32_t get_data_density();

void set_fft(bool en);

// Get the current size of the data buffer
uint16_t data_size();

// Get the rotation of the data buffer
uint16_t data_rotation();

// Process a run of capture
// It will move the data to an internal data_buf in one of 2 modes:
// - direct copy
// - Shift in data while maintaining correct allignment
void process_capture(const uint16_t* data, uint16_t size);

void handle_data();
  




#endif
