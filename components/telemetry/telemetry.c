#include "telemetry.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

static const char *json_bool(bool b) { return b ? "true" : "false"; }

bool telemetry_from_snapshot(const device_snapshot_t *s, telemetry_data_t *out)
{
    if (!s || !out || !s->climate_ready) return false;
    *out = (telemetry_data_t){.device_id=s->device_id, .seq=s->climate_seq,
        .temperature_c=s->temperature_c, .humidity_pct=s->humidity_pct,
        .valid=s->climate.sensor_ok, .sample_uptime_ms=s->attempt_uptime_ms,
        .state_uptime_ms=s->climate_update_uptime_ms,
        .last_valid_available=s->sample_valid, .last_valid_uptime_ms=s->sample_uptime_ms,
        .alarm=s->climate};
    return true;
}

static bool valid_id(const char *id)
{
    if (!id || !*id) return false;
    for (; *id; id++) {
        char c=*id;
        if (!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c==':')) return false;
    }
    return true;
}

esp_err_t telemetry_encode_json(const telemetry_data_t *d, char *buffer, size_t len)
{
    if (!d || !buffer || !len || !valid_id(d->device_id)) return ESP_ERR_INVALID_ARG;
    char t[32]="null", h[32]="null", last[32]="null";
    if (d->valid) {
        if (!isfinite(d->temperature_c)||!isfinite(d->humidity_pct)||d->humidity_pct<0||d->humidity_pct>100) return ESP_ERR_INVALID_ARG;
        int nt=snprintf(t,sizeof(t),"%.1f",(double)d->temperature_c);
        int nh=snprintf(h,sizeof(h),"%.1f",(double)d->humidity_pct);
        if(nt<0||(size_t)nt>=sizeof(t)||nh<0||(size_t)nh>=sizeof(h)) return ESP_ERR_NO_MEM;
    }
    if (d->last_valid_available) snprintf(last,sizeof(last),"%" PRIu64,d->last_valid_uptime_ms);
    const alarm_state_t *a=&d->alarm;
    int n=snprintf(buffer,len,
        "{\"device_id\":\"%s\",\"seq\":%" PRIu32 ",\"temperature_c\":%s,\"humidity_pct\":%s,"
        "\"valid\":%s,\"sample_uptime_ms\":%" PRIu64 ",\"state_uptime_ms\":%" PRIu64 ",\"last_valid_uptime_ms\":%s,"
        "\"alarm_state\":\"%s\",\"buzzer_requested\":%s,"
        "\"causes\":{\"temp_low\":%s,\"temp_high\":%s,\"humidity_low\":%s,\"humidity_high\":%s},"
        "\"limits\":{\"temp_min\":%.1f,\"temp_max\":%.1f,\"humidity_min\":%.1f,\"humidity_max\":%.1f,"
        "\"temp_hysteresis\":%.1f,\"humidity_hysteresis\":%.1f}}",
        d->device_id,d->seq,t,h,json_bool(d->valid),d->sample_uptime_ms,d->state_uptime_ms,last,
        alarm_mode_name(alarm_mode(a)),json_bool(alarm_buzzer_requested(a)),
        json_bool(a->temp_low),json_bool(a->temp_high),json_bool(a->humidity_low),json_bool(a->humidity_high),
        (double)a->limits.temp_min,(double)a->limits.temp_max,(double)a->limits.humidity_min,(double)a->limits.humidity_max,
        (double)a->limits.temp_hysteresis,(double)a->limits.humidity_hysteresis);
    return n<0||(size_t)n>=len ? ESP_ERR_NO_MEM : ESP_OK;
}
