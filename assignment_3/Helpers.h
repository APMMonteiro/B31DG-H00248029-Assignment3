#ifndef HELPERS_H
#define HELPERS_H

#include "driver/pcnt.h"

void setupPCNT(pcnt_unit_t unit, pcnt_channel_t channel,  int pin);
// int16_t get_counter(pcnt_unit_t unit, int16_t &prevValue);

#endif