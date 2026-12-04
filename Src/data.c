#include <data.h>

#include <stdint.h>


// data.c handles pipelining and processing data from capture buf
// to a state ready for displaying the graph


uint16_t data_buf[DATA_BUF_SIZE];
uint16_t circular_idx = 0;

// Values used for shifting data into buffer

// How many samples per index of data
// value is fixed point with 16 bits of decimal
// Range should be limited to [0.5, 4096] 
//      allows data_buf to span a range of time from 819.2us to ~6.7s
uint32_t data_density = 5 << 16; 
uint16_t partial_offset = 0; // fixed point in range [0,1) (16 bits of decimal)
uint16_t terminal_count = 0;



uint16_t *take_data_buf();
uint16_t data_size();

void release_data_buf();

enum BufMode {
    BM_Copy,
    BM_Shift,
} buf_mode = BM_Copy;





void move_to_data_buf(uint16_t *src, uint16_t size) {
    if (size > DATA_BUF_SIZE) {
        printf("Error: attempting to copy to data_buf, size too large\n");
        return;
    }
    take_data_buf();
    for (int i = 0; i < size; i++) data_buf[i] = src[i];
    release_data_buf();
}

void shift_in_data(uint16_t *src, uint16_t size) {
    if (size == 0) return;
    
    take_data_buf();

    // 
    uint32_t pos = (circular_idx<<16) | partial_offset;

    uint32_t running_count = 0;
    
    if (data_density >> 16) { // If data_density >= 1

        // Handle the values in the first index and average it with the
        // values already there.
        // This is due to maintaining partial index in data_buf
        uint16_t src_idx = 0;
        uint32_t pos_offset;
        uint32_t idx = pos;
        uint32_t last = 0;

        // Iterate through src values mapping to data_buf size
        // until end of data or moved pased the current index of 
        // Then average it with the past values assigned to that idx
        
        // Exact jump between indexes needs to be 1/d
        // jump is in range [0,2) with 31 bits of precission
        // We know density is > 1 so it will be <=1 
        uint32_t jump = ((uint64_t)1<<48 / data_density);

        // get decimal porition of index with 31 bits of precision
        uint32_t idx_dec = (uint32_t)partial_offset << 15;
        while (!(idx_dec >> 31 ) && src_idx < size) { // While idx_dec <= 1
            running_count += src[src_idx++];
            idx_dec += jump;
        }

        // Average with previous values written to idx
        uint32_t old = data_buf[circular_idx] * terminal_count;
        terminal_count += src_idx;
        data_buf[circular_idx] = (old + running_count) / terminal_count;
        running_count = 0;

        // If we exited because we moved to the next idx
        // Then we need to overflow to index
        if (src_idx < size) {
            circular_idx += 1; 
            if (circular_idx == DATA_BUF_SIZE) circular_idx = 0;
            running_count = 0;
            idx_dec &= 0x7FFFFFFF;
        }

        // Iterate through rest of src
        while (src_idx < size) {
            running_count += src[src_idx++];
            idx_dec += jump;
            
            // Same as before if idx_dex >= 1 then overflow
            // But also set average into data_buf
            if ((idx_dec >> 31)) {
                data_buf[circular_idx] = running_count / (src_idx-last);
                running_count = 0;
                last = src_idx;

                circular_idx += 1; 
                if (circular_idx == DATA_BUF_SIZE) circular_idx = 0;
                idx_dec &= 0x7FFFFFFF;
            }
        }

        // Save current idx_dec as partial_offset global
        partial_offset = idx_dec >> 15;

    } else { // If data_density < 1
        printf("Error: currently does not support data_density < 1\n");
    }
 


    release_data_buf();
}



void process_capture(uint16_t* data, uint16_t size) {
    switch (buf_mode) {
        BM_Copy: move_to_data_buf(data, size);
        BM_Shift: shift_in_data(data, size);
    }
}