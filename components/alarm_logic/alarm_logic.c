#include "alarm_logic.h"
#include <math.h>
#include <stddef.h>

static bool active(const alarm_state_t *s)
{
    return s->temp_low || s->temp_high || s->humidity_low || s->humidity_high;
}

bool alarm_init(alarm_state_t *s, const alarm_limits_t *l)
{
    if (!s || !l || !isfinite(l->temp_min) || !isfinite(l->temp_max) ||
        !isfinite(l->humidity_min) || !isfinite(l->humidity_max) ||
        !isfinite(l->temp_hysteresis) || !isfinite(l->humidity_hysteresis) ||
        l->temp_min >= l->temp_max || l->humidity_min >= l->humidity_max ||
        l->humidity_min < 0 || l->humidity_max > 100 ||
        l->temp_hysteresis < 0 || l->humidity_hysteresis < 0 ||
        2 * l->temp_hysteresis >= l->temp_max - l->temp_min ||
        2 * l->humidity_hysteresis >= l->humidity_max - l->humidity_min) {
        return false;
    }
    *s = (alarm_state_t){.limits = *l};
    return true;
}

void alarm_sample(alarm_state_t *s, bool valid, float t, float h)
{
    s->sensor_ok = valid && isfinite(t) && isfinite(h) && h >= 0 && h <= 100;
    if (!s->sensor_ok) return; /* Fault is separate; retain the last alarm episode. */
    const alarm_limits_t *l = &s->limits;
    s->temp_low = s->temp_low ? t < l->temp_min + l->temp_hysteresis : t < l->temp_min;
    s->temp_high = s->temp_high ? t > l->temp_max - l->temp_hysteresis : t > l->temp_max;
    s->humidity_low = s->humidity_low ? h < l->humidity_min + l->humidity_hysteresis : h < l->humidity_min;
    s->humidity_high = s->humidity_high ? h > l->humidity_max - l->humidity_hysteresis : h > l->humidity_max;
    if (!active(s)) s->silenced = false; /* Rearm after all causes clear. */
}

void alarm_silence(alarm_state_t *s)
{
    if (active(s)) s->silenced = true;
}

alarm_mode_t alarm_mode(const alarm_state_t *s)
{
    if (!active(s)) return ALARM_NORMAL;
    return s->silenced ? ALARM_SILENCED : ALARM_ACTIVE;
}

bool alarm_buzzer_requested(const alarm_state_t *s)
{
    return alarm_mode(s) == ALARM_ACTIVE;
}

const char *alarm_mode_name(alarm_mode_t mode)
{
    switch (mode) {
    case ALARM_NORMAL: return "NORMAL";
    case ALARM_ACTIVE: return "ACTIVE";
    case ALARM_SILENCED: return "SILENCED";
    default: return "UNKNOWN";
    }
}

bool alarm_remote_limits_valid(const alarm_limits_t *l)
{
    alarm_state_t scratch;
    return l && alarm_init(&scratch, l) &&
        l->temp_min >= 0 && l->temp_max <= 50 &&
        l->temp_min == truncf(l->temp_min) && l->temp_max == truncf(l->temp_max) &&
        l->humidity_min == truncf(l->humidity_min) && l->humidity_max == truncf(l->humidity_max) &&
        l->temp_hysteresis == 1 && l->humidity_hysteresis == 2;
}

bool alarm_apply_remote_limits(alarm_state_t *s, const alarm_limits_t *l,
                               bool valid, float t, float h)
{
    if (!s || !alarm_remote_limits_valid(l) || !valid ||
        !isfinite(t) || !isfinite(h) || h < 0 || h > 100) return false;
    /* A changed threshold starts a fresh comparison for that cause.
       Unchanged thresholds retain hysteresis. Identical commands are idempotent. */
    if (s->limits.temp_min != l->temp_min) s->temp_low = false;
    if (s->limits.temp_max != l->temp_max) s->temp_high = false;
    if (s->limits.humidity_min != l->humidity_min) s->humidity_low = false;
    if (s->limits.humidity_max != l->humidity_max) s->humidity_high = false;
    s->limits = *l;
    alarm_sample(s, true, t, h);
    return true;
}
