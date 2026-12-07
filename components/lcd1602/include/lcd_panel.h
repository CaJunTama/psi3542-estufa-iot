#pragma once
#include "alarm_logic.h"
/* Both output arrays must contain at least 17 bytes. */
void lcd_panel_format(const alarm_state_t *alarm, float temp, float humidity,
                      char line1[17], char line2[17]);
