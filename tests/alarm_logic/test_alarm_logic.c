#include "alarm_logic.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void)
{
    const alarm_limits_t limits = {20, 30, 40, 80, 1, 2};
    alarm_state_t s;
    assert(alarm_init(&s, &limits));
    assert(!s.sensor_ok && !alarm_buzzer_requested(&s));
    alarm_sample(&s, false, 0, 0);
    assert(!s.sensor_ok && alarm_mode(&s) == ALARM_NORMAL);
    alarm_sample(&s, true, 24, 78);
    assert(s.sensor_ok && alarm_mode(&s) == ALARM_NORMAL);
    alarm_silence(&s);
    assert(!s.silenced);
    alarm_sample(&s, true, 30, 80);
    assert(alarm_mode(&s) == ALARM_NORMAL);
    alarm_sample(&s, true, 31, 78);
    assert(s.temp_high && alarm_buzzer_requested(&s));
    alarm_sample(&s, true, 30, 78);
    assert(s.temp_high);
    alarm_sample(&s, false, 0, 0);
    assert(!s.sensor_ok && s.temp_high && alarm_buzzer_requested(&s));
    alarm_silence(&s);
    assert(alarm_mode(&s) == ALARM_SILENCED && !alarm_buzzer_requested(&s));
    alarm_sample(&s, true, 29, 81);
    assert(!s.temp_high && s.humidity_high && s.silenced);
    alarm_sample(&s, true, 24, 79);
    assert(s.humidity_high && s.silenced);
    alarm_sample(&s, true, 24, 78);
    assert(alarm_mode(&s) == ALARM_NORMAL && !s.silenced);
    alarm_sample(&s, true, 19, 39);
    assert(s.temp_low && s.humidity_low && alarm_buzzer_requested(&s));
    alarm_sample(&s, true, 20, 40);
    assert(s.temp_low && s.humidity_low);
    alarm_sample(&s, true, 21, 41);
    assert(!s.temp_low && s.humidity_low);
    alarm_sample(&s, true, 21, 42);
    assert(alarm_mode(&s) == ALARM_NORMAL);
    alarm_sample(&s, true, 24, 81);
    assert(s.humidity_high && alarm_buzzer_requested(&s));
    alarm_sample(&s, true, 24, 101);
    assert(!s.sensor_ok && s.humidity_high);
    alarm_sample(&s, true, NAN, 50);
    assert(!s.sensor_ok && s.humidity_high);
    alarm_sample(&s, true, 24, 60);
    assert(s.sensor_ok && alarm_mode(&s) == ALARM_NORMAL);
    alarm_limits_t invalid = limits;
    invalid.temp_hysteresis = 5;
    assert(!alarm_init(&s, &invalid));
    invalid = limits;
    invalid.humidity_max = NAN;
    assert(!alarm_init(&s, &invalid));
    puts("PASS: alarm_logic (all assertions)");
    return 0;
}
