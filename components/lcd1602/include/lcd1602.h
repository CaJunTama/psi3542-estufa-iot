#pragma once
#include "esp_err.h"
#include "driver/gpio.h"

typedef struct { gpio_num_t rs, en, d4, d5, d6, d7; } lcd1602_pins_t;
/* Write-only HD44780-compatible interface; R/W must be tied to GND. */
esp_err_t lcd1602_init(const lcd1602_pins_t *pins);
esp_err_t lcd1602_show(const char *line1, const char *line2);
