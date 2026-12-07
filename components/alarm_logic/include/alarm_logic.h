#pragma once
#include <stdbool.h>

typedef enum { ALARM_NORMAL, ALARM_ACTIVE, ALARM_SILENCED } alarm_mode_t;
typedef struct {
    float temp_min, temp_max, humidity_min, humidity_max;
    float temp_hysteresis, humidity_hysteresis;
} alarm_limits_t;
typedef struct {
    alarm_limits_t limits;
    bool temp_low, temp_high, humidity_low, humidity_high;
    bool sensor_ok, silenced;
} alarm_state_t;

bool alarm_init(alarm_state_t *state, const alarm_limits_t *limits);
void alarm_sample(alarm_state_t *state, bool valid, float temp, float humidity);
void alarm_silence(alarm_state_t *state);
alarm_mode_t alarm_mode(const alarm_state_t *state);
bool alarm_buzzer_requested(const alarm_state_t *state);
const char *alarm_mode_name(alarm_mode_t mode);

/* Remote command: four integer bounds, fixed hysteresis 1 C / 2 pp. */
bool alarm_remote_limits_valid(const alarm_limits_t *limits);
/* Apply only with a valid new sample; keep the silence latch until all causes clear. */
bool alarm_apply_remote_limits(alarm_state_t *state, const alarm_limits_t *limits,
                               bool valid, float temp, float humidity);
