#include "input.h"

void input_data_init(input_data_t *t) {
    t->last_input_data = 0;
}

void input_update(input_data_t *t, uint32_t raw, input_t *out) {
    uint32_t prev = t->last_input_data;
    out->held     = raw; // down now
    out->pressed  = raw & ~prev;
    out->released = ~raw & prev;
    t->last_input_data  = raw;
}