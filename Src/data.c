#include <data.h>

#include <graph.h>

#include <stdint.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "arm_math.h"


// data.c handles pipelining and processing data from capture buf
// to a state ready for displaying the graph


static uint16_t data_buf[DATA_BUF_SIZE];
static uint16_t circular_idx = 0;
static uint16_t used = 0; // number of samples in data_buf

static uint16_t data_buf_b[DATA_BUF_SIZE];
static uint16_t used_b;

static bool fft_en = true;


static SemaphoreHandle_t data_buf_lock;
static StaticSemaphore_t data_buf_lock_mem;

static SemaphoreHandle_t data_buf_b_lock;
static StaticSemaphore_t data_buf_b_lock_mem;



// Values used for shifting data into buffer

// How many samples per index of data
// value is fixed point with 16 bits of decimal
// Range should be limited to [0.5, 4096] 
//      allows data_buf to span a range of time from 819.2us to ~6.7s
uint32_t data_density = (3051 << 16) + (1 << 15);

uint16_t partial_offset = 0; // fixed point in range [0,1) (16 bits of decimal)
uint16_t terminal_count = 0;
uint32_t terminal_val = 0;

// Values used for FFT

#define FFT_DIV 4

float fft_in[DATA_BUF_SIZE / FFT_DIV];

float fft_out[DATA_BUF_SIZE / FFT_DIV];

arm_rfft_fast_instance_f32 fft_instance;



void init_data_buf(void) {
    data_buf_lock = xSemaphoreCreateMutexStatic(&data_buf_lock_mem);
    data_buf_b_lock = xSemaphoreCreateMutexStatic(&data_buf_b_lock_mem);
    arm_rfft_fast_init_f32(&fft_instance, DATA_BUF_SIZE / FFT_DIV);
    circular_idx = 0;
    partial_offset = 0;
    terminal_count = 0;
    used = DATA_BUF_SIZE;
}

uint16_t *take_data_buf_a() {
    xSemaphoreTake(data_buf_lock, portMAX_DELAY);
    return data_buf;
}

void release_data_buf_a() {
    xSemaphoreGive(data_buf_lock);
}

uint16_t *take_data_buf_b() {
    xSemaphoreTake(data_buf_b_lock, portMAX_DELAY);
    return data_buf_b;
}

void release_data_buf_b() {
    xSemaphoreGive(data_buf_b_lock);
}

uint16_t *take_data_buf() {
    if (!fft_en) {
        return take_data_buf_a();
    } else {
        return take_data_buf_b();       
    }
}

void release_data_buf() {
    if (!fft_en) {
        return release_data_buf_a();
    } else {
        return release_data_buf_b();       
    }
}

uint16_t data_size() {
    if (!fft_en) 
        return used;
    else
        return used_b;
}


uint16_t data_rotation() {
    if (!fft_en)
        return circular_idx;
    else
        return 0;
}

void set_data_density(uint32_t density) {
    if (density <= 1<<15 || density > 4096 << 16) {
        printf("Error: data_density out of range [0.5, 4096]\n");
        return;
    }
    take_data_buf_a();
    data_density = density;
    release_data_buf_a();
}

uint32_t get_data_density() {
    return data_density;
}

void set_fft(bool en) {
    take_data_buf_a();
    take_data_buf_b();
    fft_en = en;
    if (!en) setVoltRange(0, 4000);
    release_data_buf_b();
    release_data_buf_a();
}

enum BufMode buf_mode = BM_Shift;

// Set data process mode to direct copy
void data_buf_set_mode(enum BufMode mode) {
    take_data_buf_a(); // Take data to ensure its not in use while processing
    if (mode == BM_Copy) {
        circular_idx = 0;
        used = 0;
        buf_mode = BM_Copy;
 
    } else if (mode == BM_Shift) {
        circular_idx = 0;
        used = DATA_BUF_SIZE;
        partial_offset = 0;
        buf_mode = BM_Shift;
    } else {
        printf("ERROR: attempt to set data buf mode to unknown mode\n");
    }
    release_data_buf_a();
}

enum BufMode data_buf_get_mode() {
    return buf_mode;
}


void move_to_data_buf(const uint16_t *src, uint16_t size) {
    if (size > DATA_BUF_SIZE) {
        printf("Error: attempting to copy to data_buf, size too large\n");
        return;
    }
    take_data_buf_a();
    for (int i = 0; i < size; i++) data_buf[i] = src[i];
    used = size;

    release_data_buf_a();
}

void shift_in_data(const uint16_t *src, uint16_t size) {
    if (size == 0) return;
    
    take_data_buf_a();


    uint32_t running_count = 0;
    
    if (data_density > 0x10000) { // If data_density > 1

        // Handle the values in the first index and average it with the
        // values already there.
        // This is due to maintaining partial index in data_buf
        uint16_t src_idx = 0;
        uint32_t last = 0;

        // Iterate through src values mapping to data_buf size
        // until end of data or moved pased the current index of 
        // Then average it with the past values assigned to that idx
        
        // Exact jump between indexes needs to be 1/d
        // jump is in range [0,2) with 32 bits of precission
        // We know density is > 1 so it will be <1 
        uint32_t jump = ((uint64_t)(1)<<48) / data_density;

        // get decimal porition of index with 32 bits of precision
        uint32_t idx_dec = (uint32_t)partial_offset << 16;

        //Get the current index of data_buf to write to
        do {
            running_count += src[src_idx++];
            idx_dec += jump;

            // While idx_dec doesn't overflow and not reached end of src
        } while (idx_dec >= jump && src_idx < size); 

        // Average with previous values written to idx
        terminal_count += src_idx;
        terminal_val += running_count;
        running_count = 0;

        // If we exited because we moved to the next idx
        // Then we need to overflow to index
        if (idx_dec < jump) {
            data_buf[circular_idx] = terminal_val / (terminal_count);
            circular_idx += 1; 
            last = src_idx;
            if (circular_idx == DATA_BUF_SIZE) circular_idx = 0;
        }

        // Iterate through rest of src
        while (src_idx < size) {
            running_count += src[src_idx++];
            idx_dec += jump; 
            
            // Same as before if idx_dex >= 1 then overflow
            // But also set average into data_buf
            if (idx_dec < jump) {
                data_buf[circular_idx] = running_count / (src_idx-last);
                running_count = 0;
                last = src_idx;

                circular_idx += 1; 
                if (circular_idx == DATA_BUF_SIZE) circular_idx = 0;
            }
        }

        if (running_count > 0) {
            terminal_val = running_count;
            terminal_count = src_idx-last;
        } else {
            terminal_count = 0;
            terminal_val = 0;
        }

        // Save current idx_dec as partial_offset global
        partial_offset = idx_dec >> 16;

    } else { // If data_density <= 1
        printf("Error: currently does not support data_density < 1\n");
    }
 


    release_data_buf_a();
}



void process_capture(const uint16_t* data, uint16_t size) {
    switch (buf_mode) {
        case BM_Copy: move_to_data_buf(data, size);
            break;
        case BM_Shift: shift_in_data(data, size);
            break;
    }
}

void run_fft() {
    take_data_buf_a();
    // Copy data into fft_in averaginng every FFT_DIV elements together
    int i;
    for (i = circular_idx; i < DATA_BUF_SIZE; i += FFT_DIV) {
        fft_in[(i - circular_idx) / FFT_DIV] = data_buf[i];
    }
    i -= DATA_BUF_SIZE;
    for (; i < circular_idx; i += FFT_DIV) {
        fft_in[(i + DATA_BUF_SIZE - circular_idx) / FFT_DIV] = data_buf[i];
    }
    release_data_buf_a();


    arm_rfft_fast_f32(&fft_instance, fft_in, fft_out, 0);
    arm_cmplx_mag_f32(fft_out, fft_in, DATA_BUF_SIZE / FFT_DIV);

    take_data_buf_b();
    uint32_t max = 1;
    for (int i = 0; i < DATA_BUF_SIZE / FFT_DIV / 2; i++) {
        data_buf_b[i] = fft_in[i];
        if (data_buf_b[i] > max) max = data_buf_b[i];
    }
    release_data_buf_b();

    setVoltRange(0, max);

    used_b = DATA_BUF_SIZE / FFT_DIV / 2;

}

void handle_data() {
    if (fft_en) run_fft();
}