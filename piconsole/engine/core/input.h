#ifndef CORE_INPUT_H
#define CORE_INPUT_H
#include "abi.h"

typedef struct {
    uint32_t last_input_data;
} input_data_t;

void input_data_init(input_data_t *t);

// raw = bitmask of buttons currently down this frame (platform supplies it).
// Fills out->held/pressed/released. Leaves out->axis and out->button_count alone.
void input_update(input_data_t *t, uint32_t raw, input_t *out);

#endif