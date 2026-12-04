#ifndef DATA_H
#define DATA_H


#define DATA_BUF_SIZE 8192


// Process a run of capture
// It will move the data to an internal data_buf in one of 2 modes:
// - direct copy
// - Shift in data while maintaining correct allignment
void process_capture(uint16_t* data, uint16_t size);


#endif
