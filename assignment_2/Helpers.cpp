#include "Helpers.h"

void setupPCNT(pcnt_unit_t unit, pcnt_channel_t channel, int pin) {
  pcnt_config_t pcnt_config = {};
  pcnt_config.pulse_gpio_num = pin;
  pcnt_config.ctrl_gpio_num = PCNT_PIN_NOT_USED;

  pcnt_config.unit = unit;
  pcnt_config.channel = channel;

  pcnt_config.pos_mode = PCNT_COUNT_INC;
  pcnt_config.neg_mode = PCNT_COUNT_DIS;
  pcnt_config.lctrl_mode = PCNT_MODE_KEEP;
  pcnt_config.hctrl_mode = PCNT_MODE_KEEP;

  pcnt_config.counter_h_lim = 32767;
  pcnt_config.counter_l_lim = -32768;

  pcnt_unit_config(&pcnt_config);

  pcnt_counter_pause(unit);
  pcnt_counter_clear(unit);
  pcnt_counter_resume(unit);
}