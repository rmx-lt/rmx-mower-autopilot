#pragma once
#include "driver/gpio.h"
extern int GPIO;
#define gpio_ll_set_level(chip, pin, level) ((void)(chip), gpio_set_level(pin, level))
